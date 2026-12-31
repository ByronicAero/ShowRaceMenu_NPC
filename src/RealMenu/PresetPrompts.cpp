// PresetPrompts - questions before a preset or sculpt is saved, loaded or replaced, and the calls that wait for the answer.

#include "Internal.h"

namespace RealMenu
{
    // a Yes / No box before a Presets-tab Save Preset / Load Preset (player + NPC). The swf
    // calls CharGen.LoadPreset / SavePreset right after its file dialog and needs the answer at once, so the first
    // call returns "failed" (the swf shows its failed text a moment) and asks; Yes runs the real call again the way
    // the swf does (LoadPreset + 'loadedPreset' event / SavePreset + 'savedPreset' event), No puts "not loaded /
    // saved" in the status line. This plugin's own loads (SRMNPC_* files: race / sex looks, Leave) are
    // not asked.
    bool g_presetPass = false;  // UI thread: the confirmed call goes through
    std::atomic<bool> g_asking{ false };  // a preset / sculpt question is on the screen (or on its way)

    // A second question while one is still open is left out: RaceMenu Enhancer's preset cards ask again with every fast click.
    bool AlreadyAsking(const std::string& a_file)
    {
        if (!g_asking.exchange(true)) {
            return false;
        }
        logger::info("RealMenu: {} - asked again while a question is open: left out", a_file);
        return true;
    }

    // Yes / No message box callback (the game's MessageBoxMenu); a_yes runs on Yes, a_no on anything else.
    class ConfirmCallback : public RE::IMessageBoxCallback
    {
    public:
        ConfirmCallback(std::function<void()> a_yes, std::function<void()> a_no) :
            yes(std::move(a_yes)), no(std::move(a_no))
        {}

        // a_msg = the button's index (0 = the first button, "Yes"); 0.4.178: 0.4.177 took index - 4 (a snippet's
        // offset) and every Yes came out as No (log 2026-11-25 19:58). Both forms accepted, raw value logged.
        void Run(Message a_msg) override
        {
            g_asking = false;
            const auto raw = static_cast<std::int32_t>(a_msg);
            const auto button = raw >= 4 ? raw - 4 : raw;
            logger::info("RealMenu: confirm box answered - button {} (raw {})", button, raw);
            if (button == 0) {
                yes();
            } else {
                no();
            }
        }

        std::function<void()> yes;
        std::function<void()> no;
    };

    // Main thread: shows the box. False if the game's message box could not be made.
    bool AskYesNo(const std::string& a_text, std::function<void()> a_yes, std::function<void()> a_no)
    {
        auto factory = RE::MessageDataFactoryManager::GetSingleton();
        auto strings = RE::InterfaceStrings::GetSingleton();
        auto creator = factory && strings ? factory->GetCreator<RE::MessageBoxData>(strings->messageBoxData) : nullptr;
        auto box = creator ? creator->Create() : nullptr;
        if (!box) {
            return false;
        }
        box->bodyText = a_text.c_str();
        box->buttonText.push_back("Yes");
        box->buttonText.push_back("No");
        box->callback = RE::make_smart<ConfirmCallback>(std::move(a_yes), std::move(a_no));
        box->QueueMessage();
        return true;
    }

    // A look file's text: this mod's own files without indentation (Cubbi: 1281 KB -> 222 KB), a preset of the user or of
    // Lazy Followers laid out like RaceMenu writes it.
    std::string LookText(const nlohmann::ordered_json& a_root, const std::filesystem::path& a_file)
    {
        return a_root.dump(PathText(a_file.filename()).starts_with("SRMNPC_") || LookFiles::IsOwnPath(PathText(a_file)) ? -1 : 3);
    }

    // The file name part of a preset path ("...\\Presets\\Lina.jslot" -> "Lina.jslot").
    std::string PresetFileName(const std::string& a_path)
    {
        const auto cut = a_path.find_last_of("\\/");
        return cut == std::string::npos ? a_path : a_path.substr(cut + 1);
    }

    // A file RaceMenu is about to write is there already (a_path as it gives it: from the game's folder or from Data).
    // A sculpt export writes <name>.nif + <name>.dds; its path comes with or without the .nif.
    bool TargetFileExists(const std::string& a_path)
    {
        const bool nif = a_path.size() > 4 && Lower(a_path.substr(a_path.size() - 4)) == ".nif";
        for (const auto& name : { a_path, a_path + ".nif", (nif ? a_path.substr(0, a_path.size() - 4) : a_path) + ".dds" }) {
            const auto      file = PathOf(name);
            std::error_code ec;
            if (std::filesystem::is_regular_file(file, ec) || std::filesystem::is_regular_file(std::filesystem::path("Data") / file, ec)) {
                return true;
            }
        }
        return false;
    }

    // Who the Presets tab acts on now (for the box text).
    std::string PresetTargetName()
    {
        if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
            return npc->GetDisplayFullName();
        }
        return "yourself";
    }

    // UI thread: RaceMenu's status line (RaceSexPanels.setStatusText(text, seconds)).
    void PresetStatus(const char* a_text)
    {
        auto         ui = RE::UI::GetSingleton();
        auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        RE::GFxValue panels;
        if (menu && menu->uiMovie && menu->uiMovie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") &&
            panels.IsObject()) {
            RE::GFxValue args[2];
            args[0] = a_text;
            args[1] = 3;
            panels.Invoke("setStatusText", nullptr, args, 2);
        }
    }

    // Why: "Failed to save preset to ..." showed while the Yes / No box was still open.
    // The swf gets "not done" at once while the box waits and shows its "$Failed to save / load / import ..." text.
    // While a box waits that text is held back (RaceSexPanels.setStatusText wrapped, other texts pass); answering the
    // box ends it, so after Yes a real failure still shows. A 60 s limit in case no answer comes.
    constexpr const char* kOriginalStatusText = "SRMNPC_RealSetStatusText";
    std::atomic<bool>     g_hideFailText{ false };
    std::atomic<int>      g_hideFailGen{ 0 };

    // Stands in for RaceSexPanels.setStatusText(text, seconds) while a Yes / No box waits.
    class StatusTextFilter : public RE::GFxFunctionHandler
    {
    public:
        void Call(Params& a_params) override
        {
            if (g_hideFailText.load() && a_params.argCount >= 1 && a_params.args[0].IsString() &&
                std::string_view(a_params.args[0].GetString()).starts_with("$Failed to")) {
                logger::info("RealMenu: RaceMenu's '{}...' text held back (the Yes / No box is still open)", a_params.args[0].GetString());
                return;
            }
            if (a_params.thisPtr && a_params.thisPtr->IsObject()) {
                a_params.thisPtr->Invoke(kOriginalStatusText, a_params.retVal, a_params.args, a_params.argCount);
            }
        }
    };

    // UI thread: RaceMenu's fail texts held back from now until the box is answered (setStatusText wrapped once per menu).
    void HideFailTextWhileAsking()
    {
        auto         ui = RE::UI::GetSingleton();
        auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        RE::GFxValue panels, original;
        if (!menu || !menu->uiMovie || !menu->uiMovie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") ||
            !panels.IsObject()) {
            return;
        }
        if (!panels.HasMember(kOriginalStatusText)) {
            if (!panels.GetMember("setStatusText", &original) || original.IsUndefined()) {
                return;
            }
            RE::GFxValue fn;
            auto         handler = RE::make_gptr<StatusTextFilter>();
            menu->uiMovie->CreateFunction(&fn, handler.get());
            panels.SetMember(kOriginalStatusText, original);
            panels.SetMember("setStatusText", fn);
        }
        g_hideFailText = true;
        const int gen = ++g_hideFailGen;
        std::thread([gen]() {
            std::this_thread::sleep_for(std::chrono::seconds(60));
            if (gen == g_hideFailGen.load()) {
                g_hideFailText = false;
            }
        }).detach();
    }

    // The box was answered (Yes / No / not shown): RaceMenu's texts show again.
    void ShowFailTextAgain()
    {
        ++g_hideFailGen;
        g_hideFailText = false;
    }

    // UI thread, a preset is about to be loaded on the session NPC or, in the player's own RaceMenu, the player. Option 'Auto Correct Apply Preset': on another race
    // or sex than the preset's, the actor is switched first and the preset loaded after it. True = that runs now (the
    // caller loads nothing).
    bool SwitchForPreset(const std::string& a_path, bool a_json)
    {
        RE::TESRace* race = nullptr;
        bool         female = false;
        if ((g_active && !g_opened) || !a_json || !Hotkey::GetOption(Hotkey::Option::kPresetRaceSex) || IsTempLookFile(a_path) ||
            !PresetNeedsSwitch(a_path, race, female)) {
            return false;
        }
        KeepOwnFace(a_path);  // the player's race and sex before the switch
        HideFailTextWhileAsking();  // the swf gets 'not done' now
        HoldMenuForPreset(true);
        SKSE::GetTaskInterface()->AddUITask([a_path, a_json, id = race->GetFormID(), female]() {
            PresetStatus("Switching to the preset's race and sex...");
            RaceSwitch::SwitchThen(id, female, [a_path, a_json](bool a_ok) {
                if (!a_ok) {
                    logger::warn("RealMenu: preset {} - the switch to its race / sex failed: loaded on the race / sex it has now", PresetFileName(a_path));
                }
                RunConfirmedPreset(a_path, a_json, false, true);
                HoldMenuForPreset(false);
            }, IsErinRace(RE::TESForm::LookupByID<RE::TESRace>(id)) ? RaceSwitch::Pace::kFull :  // ErinRace's own setup needs its time
               g_active                                             ? RaceSwitch::Pace::kShort :
                                                                      RaceSwitch::Pace::kFast);
        });
        return true;
    }

    // UI thread, a preset is about to be loaded while the look of a race / sex change is still on its way (RaceMenu Enhancer loads one
    // under a second after its own switch): that look would go on over the preset. The preset waits for it. True = the caller loads nothing.
    bool WaitForLook(const std::string& a_path, bool a_json)
    {
        if ((g_active && !g_opened) || IsTempLookFile(a_path) || !RaceSwitch::LookOnItsWay()) {
            return false;
        }
        logger::info("RealMenu: preset {} - waits for the look of the race / sex change before it", PresetFileName(a_path));
        HideFailTextWhileAsking();  // the swf gets 'not done' now
        HoldMenuForPreset(true);
        SKSE::GetTaskInterface()->AddUITask([a_path, a_json]() {
            RaceSwitch::WhenLookIsOn([a_path, a_json](bool) {
                RunConfirmedPreset(a_path, a_json, false, true);
                HoldMenuForPreset(false);
            });
        });
        return true;
    }

    // RaceMenu Enhancer's Presets panel loads a preset itself and aims its camera at the new head once RaceMenu has reloaded its sliders. Told
    // "failed" while our question is open it gave up, and the camera stayed where the old head was. So it is told "loaded", RaceMenu does not hear
    // of it, and a reload timer that is not one yet (_reloadInterval) has it wait: 6 seconds at most, then it gives up as before.
    // The player's own RaceMenu only: on an NPC it would put the preset's colours on the player.
    constexpr const char* kReloadTimer = "_reloadInterval";
    constexpr const char* kOriginalDispatch = "SRMNPC_RealDispatchEvent";
    constexpr double      kWaitTimer = -1.0;
    constexpr int         kEnhancerWaits = 7000;  // ms, a bit longer than it does
    int                   g_waitRound = 0;        // UI thread
    bool                  g_dropLoaded = false;   // UI thread: the next 'loadedPreset' is Enhancer's for a preset not loaded yet

    // RaceMenu's panels and its preset editor. False: not open.
    bool PresetEditor(RE::GFxValue& a_panels, RE::GFxValue& a_editor)
    {
        const auto ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        return menu && menu->uiMovie && menu->uiMovie->GetVariable(&a_panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") && a_panels.IsObject() &&
               a_panels.GetMember("presetEditor", &a_editor) && a_editor.IsObject();
    }

    // The preset editor's dispatchEvent: keeps that one 'loadedPreset' from RaceMenu.
    class DispatchFilter : public RE::GFxFunctionHandler
    {
    public:
        void Call(Params& a_params) override
        {
            RE::GFxValue type;
            if (g_dropLoaded && a_params.argCount >= 1 && a_params.args[0].IsObject() && a_params.args[0].GetMember("type", &type) && type.IsString() &&
                std::strcmp(type.GetString(), "loadedPreset") == 0) {
                g_dropLoaded = false;
                return;
            }
            if (a_params.thisPtr) {
                a_params.thisPtr->Invoke(kOriginalDispatch, a_params.retVal, a_params.args, a_params.argCount);
            }
        }
    };

    // UI thread: the wait timer off again. False: none of ours there.
    bool EndEnhancerWait()
    {
        RE::GFxValue panels, editor, timer;
        g_dropLoaded = false;
        if (!PresetEditor(panels, editor) || !panels.GetMember(kReloadTimer, &timer) || !timer.IsNumber() || timer.GetNumber() != kWaitTimer) {
            return false;
        }
        panels.DeleteMember(kReloadTimer);
        return true;
    }

    // UI thread, inside Enhancer's LoadPreset call, the question is on its way: it waits for the answer. False: not its panel.
    bool EnhancerWaits(RE::GFxMovie* a_movie)
    {
        static const bool installed = GetModuleHandleW(L"FUCK-RACE.dll") != nullptr;
        RE::GFxValue      panels, editor, tabs, mode, timer, original;
        if (!installed || g_active || !PresetEditor(panels, editor) || !panels.GetMember("modeSelect", &tabs) || !tabs.IsObject() ||
            !tabs.Invoke("getMode", &mode, nullptr, 0) || !mode.IsNumber() || mode.GetNumber() != 1.0 ||  // 1: Presets
            (panels.GetMember(kReloadTimer, &timer) && timer.IsNumber()) || !editor.GetMember("dispatchEvent", &original) || !original.IsObject()) {
            return false;
        }
        if (!editor.HasMember(kOriginalDispatch)) {
            RE::GFxValue fn;
            const auto   handler = RE::make_gptr<DispatchFilter>();
            a_movie->CreateFunction(&fn, handler.get());
            editor.SetMember(kOriginalDispatch, original);
            editor.SetMember("dispatchEvent", fn);
        }
        g_dropLoaded = true;
        panels.SetMember(kReloadTimer, kWaitTimer);
        std::thread([round = ++g_waitRound]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(kEnhancerWaits));
            SKSE::GetTaskInterface()->AddUITask([round]() {
                if (round == g_waitRound && EndEnhancerWait()) {
                    logger::info("RealMenu: RaceMenu Enhancer no longer waits for that preset");
                }
            });
        }).detach();
        logger::info("RealMenu: RaceMenu Enhancer waits for the answer");
        return true;
    }

    // UI thread, after Yes: the swf's own load / save step again with the confirmed path (a_save: SavePreset).
    // a_switched: SwitchForPreset ran for it already.
    void RunConfirmedPreset(const std::string& a_path, bool a_json, bool a_save, bool a_switched)
    {
        ShowFailTextAgain();
        if (!a_save && !a_switched && (SwitchForPreset(a_path, a_json) || WaitForLook(a_path, a_json))) {
            return;
        }
        auto         ui = RE::UI::GetSingleton();
        auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        auto         movie = menu ? menu->uiMovie : nullptr;
        RE::GFxValue charGen, panels, editor;
        if (!movie || !movie->GetVariable(&charGen, "_global.skse.plugins.CharGen") || !charGen.IsObject() ||
            !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
            !panels.GetMember("presetEditor", &editor) || !editor.IsObject()) {
            logger::warn("RealMenu: preset {} - RaceMenu is closed / its preset editor not found - not {}", a_path, a_save ? "saved" : "loaded");
            return;
        }
        const auto   file = PresetFileName(a_path);
        RE::GFxValue failed, event;
        movie->CreateObject(&event);
        event.SetMember("name", file.c_str());
        g_presetPass = true;
        if (a_save) {
            RE::GFxValue args[2];
            args[0] = a_path.c_str();
            args[1] = a_json;
            charGen.Invoke(kOriginalSavePreset, &failed, args, 2);
            if (!(failed.IsBool() && failed.GetBool()) && a_json) {
                PartColoursIntoFile(SavedPresetPath(a_path), MenuActor().get());
                SessionTintsIntoPreset(a_path.c_str());
            }
            event.SetMember("type", "savedPreset");
        } else {
            RE::GFxValue data;
            movie->CreateObject(&data);
            RE::GFxValue args[3];
            args[0] = a_path.c_str();
            args[1] = data;
            args[2] = a_json;
            charGen.Invoke("LoadPreset", &failed, args, 3);  // LoadPresetFilter: her tints / parts as for any load
            event.SetMember("type", "loadedPreset");
            event.SetMember("data", data);
        }
        g_presetPass = false;
        const bool waited = !a_save && !(failed.IsBool() && failed.GetBool()) && EndEnhancerWait();  // RaceMenu's own timer starts with the event now
        const bool ok = !(failed.IsBool() && failed.GetBool());  // true = error (swf: success = !result)
        event.SetMember("success", ok);
        editor.Invoke("dispatchEvent", nullptr, &event, 1);
        if (a_save && ok) {  // the swf's own step after a save: the list shows the saved file's contents
            RE::GFxValue list, entries;
            if (editor.GetMember("itemList", &list) && list.IsObject() && list.GetMember("entryList", &entries) && entries.IsArray()) {
                RE::GFxValue cut[2];
                cut[0] = 0;
                cut[1] = static_cast<double>(entries.GetArraySize());
                entries.Invoke("splice", nullptr, cut, 2);
                RE::GFxValue read[2];
                read[0] = a_path.c_str();
                read[1] = a_json;
                editor.Invoke("readPreset", nullptr, read, 2);
                list.Invoke("requestInvalidate");
            }
        }
        logger::info("RealMenu: preset {} {} after Yes: {}{}", file, a_save ? "saved" : "loaded", ok ? "ok" : "FAILED", waited ? ", RaceMenu Enhancer goes on from here" : "");
    }

    // UI thread, inside the swf's CharGen call: true = asked (the caller returns "failed" now). a_args[0] = path,
    // a_args[a_jsonArg] = isJson.
    bool AskBeforePreset(const RE::GFxValue* a_args, std::uint32_t a_count, std::uint32_t a_jsonArg, bool a_save)
    {
        // Off with the Logging page option
        if (g_presetPass || !Hotkey::GetOption(Hotkey::Option::kConfirmPresets) || !a_args || a_count <= a_jsonArg ||
            !a_args[0].IsString() || !a_args[a_jsonArg].IsBool()) {
            return false;
        }
        const std::string path = a_args[0].GetString();
        if (IsTempLookFile(path)) {  // own looks are SRMNPC_ too now - only the temporary ones are skipped
            return false;  // this plugin's own files
        }
        if (a_save && !TargetFileExists(path)) {
            return false;  // a new preset: nothing is lost, saved without asking
        }
        const bool json = a_args[a_jsonArg].GetBool();
        const auto file = PresetFileName(path);
        if (AlreadyAsking(file)) {
            return true;
        }
        const auto who = PresetTargetName();
        const auto text = a_save ? std::format("Save the look of {} as '{}'?\n"
                                               "You already have a preset with that name. It will be replaced.", who, file) :
                                   std::format("Load preset '{}' on {}?", file, who);
        SKSE::GetTaskInterface()->AddTask([text, path, json, a_save, file]() {
            const bool shown = AskYesNo(
                text,
                [path, json, a_save]() {
                    SKSE::GetTaskInterface()->AddUITask([path, json, a_save]() { RunConfirmedPreset(path, json, a_save); });
                },
                [a_save, file]() {
                    logger::info("RealMenu: preset {} - {} cancelled (No)", file, a_save ? "save" : "load");
                    SKSE::GetTaskInterface()->AddUITask([a_save]() {
                        ShowFailTextAgain();
                        PresetStatus(a_save ? "Preset not saved" : "Preset not loaded");
                    });
                });
            if (!shown) {  // no box: do what was asked, as before 0.4.177
                g_asking = false;
                logger::warn("RealMenu: preset {} - the confirm box could not be shown: {} without asking", file, a_save ? "saved" : "loaded");
                SKSE::GetTaskInterface()->AddUITask([path, json, a_save]() { RunConfirmedPreset(path, json, a_save); });
            }
        });
        logger::info("RealMenu: preset {} - asking before the {}", file, a_save ? "save" : "load");
        HideFailTextWhileAsking();  // the swf's "Failed to ..." for the answer it gets now
        return true;
    }

    // The same Yes / No box before the Sculpt tab's Export Head / Import Head (player +
    // NPC; off with the Logging page option). racesex_menu.swf VertexEditor: onExportFile -> CharGen.ExportHead(path)
    // writes the file (result unused); onImportFile -> _importData = CharGen.ImportHead(path), then on the file
    // dialog's close onImportDialogClosed opens the part matcher if _importData has entries (its Accept =
    // LoadImportedHead). Asked: ExportHead does nothing, ImportHead returns an empty list (the swf shows its
    // "Failed to import" text a moment). Yes: ExportHead with the path / ImportHead + the swf's own next step again.
    constexpr const char* kOriginalExportHead = "SRMNPC_RealExportHead";
    constexpr const char* kOriginalImportHead = "SRMNPC_RealImportHead";

    // UI thread, after Yes: the sculpt export / import step again (a_import: ImportHead + part matcher).
    void RunConfirmedSculpt(const std::string& a_path, bool a_import)
    {
        ShowFailTextAgain();
        auto         ui = RE::UI::GetSingleton();
        auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        auto         movie = menu ? menu->uiMovie : nullptr;
        RE::GFxValue charGen, panels, editor;
        if (!movie || !movie->GetVariable(&charGen, "_global.skse.plugins.CharGen") || !charGen.IsObject() ||
            !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
            !panels.GetMember("vertexEditor", &editor) || !editor.IsObject()) {
            logger::warn("RealMenu: sculpt {} - RaceMenu is closed / its sculpt editor not found - not {}", a_path, a_import ? "imported" : "exported");
            return;
        }
        const auto   file = PresetFileName(a_path);
        RE::GFxValue arg(a_path.c_str());
        if (!a_import) {
            charGen.Invoke(kOriginalExportHead, nullptr, &arg, 1);
            logger::info("RealMenu: sculpt {} exported after Yes", file);
            return;
        }
        RE::GFxValue data;
        charGen.Invoke(kOriginalImportHead, &data, &arg, 1);
        editor.SetMember("_importPath", arg);
        editor.SetMember("_importName", RE::GFxValue(file.c_str()));
        editor.SetMember("_importData", data);
        RE::GFxValue event;
        movie->CreateObject(&event);
        editor.Invoke("onImportDialogClosed", nullptr, &event, 1);  // the part matcher, as after the file dialog
        logger::info("RealMenu: sculpt {} imported after Yes ({} mesh(es) read) - the part matcher is open",
            file, data.IsArray() ? data.GetArraySize() : 0);
    }

    // UI thread, inside the swf's CharGen call: true = asked (the caller returns "nothing" now).
    bool AskBeforeSculpt(const RE::GFxValue* a_args, std::uint32_t a_count, bool a_import)
    {
        if (!Hotkey::GetOption(Hotkey::Option::kConfirmPresets) || !a_args || a_count < 1 || !a_args[0].IsString()) {
            return false;
        }
        const std::string path = a_args[0].GetString();
        if (!a_import && !TargetFileExists(path)) {
            return false;  // a new file: exported without asking
        }
        const auto        file = PresetFileName(path);
        if (AlreadyAsking(file)) {
            return true;
        }
        const auto        who = PresetTargetName();
        const auto        text = a_import ? std::format("Import the head '{}' onto {}?", file, who) :
                                            std::format("Export the head of {} as '{}'?\n"
                                                        "You already have a file with that name. It will be replaced.", who, file);
        SKSE::GetTaskInterface()->AddTask([text, path, a_import, file]() {
            const bool shown = AskYesNo(
                text,
                [path, a_import]() {
                    SKSE::GetTaskInterface()->AddUITask([path, a_import]() { RunConfirmedSculpt(path, a_import); });
                },
                [a_import, file]() {
                    logger::info("RealMenu: sculpt {} - {} cancelled (No)", file, a_import ? "import" : "export");
                    SKSE::GetTaskInterface()->AddUITask([a_import]() {
                        ShowFailTextAgain();
                        PresetStatus(a_import ? "Head not imported" : "Head not exported");
                    });
                });
            if (!shown) {  // no box: do what was asked
                g_asking = false;
                logger::warn("RealMenu: sculpt {} - the confirm box could not be shown: {} without asking", file, a_import ? "imported" : "exported");
                SKSE::GetTaskInterface()->AddUITask([path, a_import]() { RunConfirmedSculpt(path, a_import); });
            }
        });
        logger::info("RealMenu: sculpt {} - asking before the {}", file, a_import ? "import" : "export");
        HideFailTextWhileAsking();
        return true;
    }

    // Stands in for skse.plugins.CharGen.ExportHead / ImportHead in RaceSexMenu's movie (0.4.180: asks first).
    class SculptFilter : public RE::GFxFunctionHandler
    {
    public:
        explicit SculptFilter(bool a_import) :
            isImport(a_import)
        {}

        // ExportHead(path) / ImportHead(path) -> array of meshes.
        void Call(Params& a_params) override
        {
            RE::GFxValue chargen;
            if (!a_params.movie || !a_params.movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
                return;
            }
            // skee's ExportHead always adds
            // ".nif" / ".dds" to the name - a name that already ends in ".nif" (typed, or a file clicked in the list)
            // loses that end first. Player and NPC.
            std::vector<RE::GFxValue> args(a_params.args, a_params.args + a_params.argCount);
            std::string               trimmed;
            if (!isImport && !args.empty() && args[0].IsString()) {
                trimmed = args[0].GetString();
                if (trimmed.size() > 4 && Lower(trimmed.substr(trimmed.size() - 4)) == ".nif") {
                    logger::info("RealMenu: sculpt export name '{}' ends in .nif - '.nif' taken off (skee adds .nif / .dds)", trimmed);
                    trimmed.resize(trimmed.size() - 4);
                    args[0] = RE::GFxValue(trimmed.c_str());
                }
            }
            if (AskBeforeSculpt(args.data(), static_cast<std::uint32_t>(args.size()), isImport)) {
                if (isImport && a_params.retVal) {
                    a_params.movie->CreateArray(a_params.retVal);  // empty: the swf opens no part matcher now
                }
                return;
            }
            chargen.Invoke(isImport ? kOriginalImportHead : kOriginalExportHead, a_params.retVal, args.data(),
                static_cast<std::uint32_t>(args.size()));
        }

        bool isImport;
    };

    // UI thread: CharGen.<a_name> wrapped with SculptFilter (once per movie).
    void WrapSculpt(RE::GFxMovieView* a_movie, RE::GFxValue& a_chargen, const char* a_name, const char* a_kept, bool a_import)
    {
        RE::GFxValue original;
        if (a_chargen.HasMember(a_kept) || !a_chargen.GetMember(a_name, &original) || original.IsUndefined()) {
            return;
        }
        RE::GFxValue fn;
        auto         handler = RE::make_gptr<SculptFilter>(a_import);
        a_movie->CreateFunction(&fn, handler.get());
        a_chargen.SetMember(a_kept, original);
        a_chargen.SetMember(a_name, fn);
    }

    // Stands in for skse.plugins.CharGen.SavePreset in RaceSexMenu's movie (Presets tab Save Preset; 0.4.177: asks first).
    class SavePresetFilter : public RE::GFxFunctionHandler
    {
    public:
        // CharGen.SavePreset(path, isJson) -> true on error.
        void Call(Params& a_params) override
        {
            RE::GFxValue chargen;
            if (!a_params.movie || !a_params.movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
                return;
            }
            if (AskBeforePreset(a_params.args, a_params.argCount, 1, true)) {
                if (a_params.retVal) {
                    *a_params.retVal = true;
                }
                return;
            }
            chargen.Invoke(kOriginalSavePreset, a_params.retVal, a_params.args, a_params.argCount);
            const bool failed = !a_params.retVal || !a_params.retVal->IsBool() || a_params.retVal->GetBool();
            if (!failed && a_params.argCount >= 2 && a_params.args[0].IsString() && a_params.args[1].IsBool() && a_params.args[1].GetBool()) {
                PartColoursIntoFile(SavedPresetPath(a_params.args[0].GetString()), MenuActor().get());
                SessionTintsIntoPreset(a_params.args[0].GetString());
            }
        }
    };

    // Stands in for skse.plugins.CharGen.LoadPreset in RaceSexMenu's movie (Presets tab, UI thread). skee applies the
    // preset to her but its tints only to a player tint list (branch jumped in a session, 0.4.49): after the real
    // call the preset's tints (the object it filled: tints[] {color, index, texture}) go onto her tint list (0.4.58).
    class LoadPresetFilter : public RE::GFxFunctionHandler
    {
    public:
        // CharGen.LoadPreset(path, object, isJson) -> true on error.
        void Call(Params& a_params) override
        {
            RE::GFxValue chargen;
            if (!a_params.movie || !a_params.movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
                return;
            }
            const bool already = g_asking.load();
            if (AskBeforePreset(a_params.args, a_params.argCount, 2, false)) {
                if (a_params.retVal) {
                    *a_params.retVal = already || !EnhancerWaits(a_params.movie);  // true: not loaded
                }
                return;
            }
            if (!g_presetPass && a_params.argCount >= 3 && a_params.args[0].IsString() && a_params.args[2].IsBool() &&
                (SwitchForPreset(a_params.args[0].GetString(), a_params.args[2].GetBool()) ||
                    WaitForLook(a_params.args[0].GetString(), a_params.args[2].GetBool()))) {
                if (a_params.retVal) {
                    *a_params.retVal = true;
                }
                return;
            }
            RaceSwitch::NoteUndoEdit("preset loaded");  // before the load (her look before it is kept)
            if (a_params.argCount < 1 || !a_params.args[0].IsString() || !IsTempLookFile(a_params.args[0].GetString())) {
                g_reloadColours.reset();  // a preset the user loads: its slider reload must keep the preset's colours
            }
            if (!g_active && a_params.argCount >= 1 && a_params.args[0].IsString()) {
                KeepOwnFace(a_params.args[0].GetString());
                HoldHairOfLook(a_params.args[0].GetString());
            }
            if (a_params.argCount >= 1 && a_params.args[0].IsString()) {
                RaceSwitch::BeforePresetLoad(a_params.args[0].GetString());  // bones without keys after it
            }
            Probe::HeapCheck("before CharGen.LoadPreset");
            const auto resets = g_npcResets.load();
            chargen.Invoke(kOriginalLoadPreset, a_params.retVal, a_params.args, a_params.argCount);
            Probe::HeapCheck("after CharGen.LoadPreset (skee)");
            const bool failed = !a_params.retVal || !a_params.retVal->IsBool() || a_params.retVal->GetBool();
            if (!failed) {
                MenuTouched();
                HairNotPicked();
                HoldMenu(1200, "a preset");  // RaceMenu's slider reload 0.5 s later and what is put right after it
                if (a_params.argCount >= 1 && a_params.args[0].IsString()) {
                    PartColoursFromPreset(a_params.args[0].GetString());
                }
            }
            if (!g_active) {
                if (a_params.argCount >= 1 && a_params.args[0].IsString()) {
                    OwnFaceAfterLoad(a_params.args[0].GetString(), !failed);
                }
                if (!failed && a_params.argCount >= 2 && a_params.args[0].IsString() && IsTempLookFile(a_params.args[0].GetString())) {
                    NoteOwnLookHair(a_params.args[1]);
                }
                if (!failed && a_params.argCount >= 1 && a_params.args[0].IsString()) {
                    SKSE::GetTaskInterface()->AddTask([path = std::string(a_params.args[0].GetString())]() { PlayerLookFrom(path); });
                }
                // Only the
                // head parts are put back (her tints are skee's own). 0.4.137: not now (the hair is still there) but
                // right after the menu's slider reload 0.5 s later, whose ChangeHeadPart drops it (PlayerPresetParts).
                // RaceSwitch's own look loads (SRMNPC_Switch_*) too, else an NPC mod's head or the other sex's hair is lost on the way
                // back to a race. Not on ErinRace: MuErinRace puts the hair back there itself
                const auto now = RE::PlayerCharacter::GetSingleton();
                const bool switches = now && !IsErinRace(now->GetRace());
                if (!failed && a_params.argCount >= 3 && a_params.args[0].IsString() && a_params.args[2].IsBool() &&
                    a_params.args[2].GetBool() &&
                    (switches || std::string_view(a_params.args[0].GetString()).find("SRMNPC_Switch_") == std::string_view::npos)) {
                    std::lock_guard lock(g_playerPresetLock);
                    g_playerPresetPath = a_params.args[0].GetString();
                    g_playerPresetAt = std::chrono::steady_clock::now();
                }
                return;
            }
            if (failed || a_params.argCount < 2 || !a_params.args[1].IsObject()) {
                return;
            }
            if (a_params.args[0].IsString() && IsTempLookFile(a_params.args[0].GetString())) {
                NoteOwnLookHair(a_params.args[1]);
            }
            RE::GFxValue tints;
            if (!a_params.args[1].GetMember("tints", &tints) || !tints.IsArray()) {
                return;
            }
            std::vector<PresetTint> list;
            for (std::uint32_t i = 0; i < tints.GetArraySize(); ++i) {
                RE::GFxValue tint, color, texture, index;
                if (tints.GetElement(i, &tint) && tint.IsObject() && tint.GetMember("color", &color) && color.IsNumber() &&
                    tint.GetMember("texture", &texture) && texture.IsString()) {
                    PresetTint entry{ static_cast<std::uint32_t>(static_cast<std::int64_t>(color.GetNumber())), texture.GetString() };
                    if (tint.GetMember("index", &index) && index.IsNumber()) {
                        entry.index = static_cast<int>(index.GetNumber());
                    }
                    list.push_back(std::move(entry));
                }
            }
            std::string path;  // the preset's head parts skee skipped are put back (RestorePresetParts)
            if (a_params.args[0].IsString() && a_params.argCount >= 3 && a_params.args[2].IsBool() && a_params.args[2].GetBool()) {
                path = a_params.args[0].GetString();
            }
            NoteEdit("preset loaded");
            SKSE::GetTaskInterface()->AddTask([list = std::move(list), path = std::move(path), resets]() {
                Probe::HeapCheck("before ApplyPresetTints");
                ApplyPresetTints(list);
                Probe::HeapCheck("after ApplyPresetTints");
                if (!path.empty()) {
                    ApplySwitchTextures(path);  // after the colours (they match by the original texture)
                    Probe::HeapCheck("after ApplySwitchTextures");
                    ReplacerLookFrom(path);  // baked textures, glow, face shape, makeup saved with the preset
                    RestorePresetParts(path);
                    Probe::HeapCheck("after RestorePresetParts");
                }
                // skee's head build copies her MAPPED preset's
                // face morphs back onto her (UsePreprocessedHead, skee source) - the loaded preset's went at the
                // rebuild 0.5 s later and Done saved her old ones. Her new face morphs / parts / weight go into it.
                g_presetLoaded = true;
                if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                    ClearRaceOverlay(npc->GetActorBase(), "preset loaded");  // before skee's rebuild 0.5 s later
                    if (!SyncMappedFace(npc->GetActorBase())) {
                        // 0.4.177 diagnostic (user: Face Part / brows not the preset's on a default NPC): with no skee
                        // preset her rebuild uses her pre-baked FaceGen head (skee UsePreprocessedHead) until Done
                        logger::info("RealMenu: preset loaded - it has no skee preset yet: its head may show its baked FaceGen head (old Face Part / brows) until Done");
                    }
                    // skee's rebuild builds her neck for the preset's
                    // weight - the first Weight step's delta must start there, not at the weight she had at open.
                    if (auto nb = npc->GetActorBase()) {
                        g_neckWeight = nb->weight / 100.0f;
                    }
                    logger::info("RealMenu: preset loaded - its face morphs / weight copied into skee's preset in memory (neck weight {:.2f})",
                        g_neckWeight);
                    // skee does one rebuild for all loads close together. After two quick race changes the one waiting for the
                    // first came right after the second load, before the overlay went: the race's default head stayed (no hair).
                    if (g_npcResets.load() != resets) {
                        logger::info("RealMenu: preset loaded - RaceMenu's rebuild came before its own head parts were in use, once more");
                        RebuildLater("Preset", false);
                    }
                }
            });
        }
    };

    // UI thread: wraps RaceSexMenu's skse.plugins.CharGen.LoadPreset with LoadPresetFilter.
    void InstallLoadPresetFilter(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue chargen, original;
        if (!a_movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
            logger::warn("RealMenu: RaceSex Menu's skse.plugins.CharGen not found - preset tints not put on it");
            return;
        }
        if (chargen.HasMember(kOriginalLoadPreset) || !chargen.GetMember("LoadPreset", &original) || original.IsUndefined()) {
            return;
        }
        RE::GFxValue fn;
        auto         handler = RE::make_gptr<LoadPresetFilter>();
        a_movie->CreateFunction(&fn, handler.get());
        chargen.SetMember(kOriginalLoadPreset, original);
        chargen.SetMember("LoadPreset", fn);
        // SavePreset too (Yes / No box before a save)
        RE::GFxValue originalSave;
        if (!chargen.HasMember(kOriginalSavePreset) && chargen.GetMember("SavePreset", &originalSave) && !originalSave.IsUndefined()) {
            RE::GFxValue saveFn;
            auto         saveHandler = RE::make_gptr<SavePresetFilter>();
            a_movie->CreateFunction(&saveFn, saveHandler.get());
            chargen.SetMember(kOriginalSavePreset, originalSave);
            chargen.SetMember("SavePreset", saveFn);
        }
        WrapPresetPreview(a_movie, chargen);
        WrapSculpt(a_movie, chargen, "ExportHead", kOriginalExportHead, false);
        WrapSculpt(a_movie, chargen, "ImportHead", kOriginalImportHead, true);
        g_asking = false;  // a box that went away without an answer
        logger::info("RealMenu: CharGen.LoadPreset / SavePreset wrapped (preset colours go onto it; Yes / No box first)");
    }
}
