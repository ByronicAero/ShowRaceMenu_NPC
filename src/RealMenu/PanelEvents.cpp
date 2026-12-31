// PanelEvents - RaceMenu's panel (its Flash movie and Papyrus scripts): scripts told who their target is, sliders added / hidden,
// events that would change the player dropped, list redraws, tab search.

#include "Internal.h"

namespace RealMenu
{
    // RaceMenu slider labels ErinRace renames (game settings) only while the PLAYER is Erin.
    struct RaceLabel
    {
        const char* setting;          // game setting the menu takes the label from
        const char* erinKey;          // ErinRace's translation key for it
        std::string vanilla;          // value at kDataLoaded (before any save: ErinRace renames on load / new game)
        std::string erin;             // ErinRace's label (translated)
        char*       before = nullptr;  // value the session replaced (put back at its end)
    };

    std::array<RaceLabel, 2> g_raceLabels{ { { "sRSMComplexion", "$Erin_sRSMComplexion" },
        { "sRSMFacialHairPresets", "$Erin_sRSMFacialHair" } } };

    // The race comes from ErinRace.esm (ErinRace and its variants).
    bool IsErinRace(const RE::TESRace* a_race)
    {
        const auto file = a_race ? a_race->GetFile(0) : nullptr;
        return file && _stricmp(file->GetFilename().data(), "ErinRace.esm") == 0;
    }

    // kDataLoaded: the labels' own values and ErinRace's ones.
    void KeepRaceLabels()
    {
        auto gs = RE::GameSettingCollection::GetSingleton();
        for (auto& l : g_raceLabels) {
            if (auto s = gs ? gs->GetSetting(l.setting) : nullptr; s && s->GetString()) {
                l.vanilla = s->GetString();
            }
            if (!SKSE::Translation::Translate(l.erinKey, l.erin) || l.erin.empty()) {
                l.erin = l.erinKey;  // the panel translates "$" keys itself
            }
        }
    }

    // Session start: when only one of her and the player is Erin, the labels follow HER race (ErinRace set them
    // from the player's race: "SkinTexture" / "Eyelash" on a UBE NPC, "Complexion" / "Facial Hair" on an Erin one).
    void SetRaceLabels(RE::Actor* a_npc)
    {
        auto       player = RE::PlayerCharacter::GetSingleton();
        const bool her = IsErinRace(a_npc ? a_npc->GetRace() : nullptr);
        if (!player || her == IsErinRace(player->GetRace())) {
            return;
        }
        auto gs = RE::GameSettingCollection::GetSingleton();
        for (auto& l : g_raceLabels) {
            auto        s = gs ? gs->GetSetting(l.setting) : nullptr;
            const auto& want = her ? l.erin : l.vanilla;
            if (!s || want.empty() || l.before) {
                continue;
            }
            l.before = s->data.s;
            s->data.s = const_cast<char*>(want.c_str());
            logger::info("RealMenu: label {} = '{}' for its race (was '{}')", l.setting, want, l.before ? l.before : "");
        }
    }

    // Session end: the labels the session replaced back.
    void RestoreRaceLabels()
    {
        auto gs = RE::GameSettingCollection::GetSingleton();
        for (auto& l : g_raceLabels) {
            if (auto s = gs ? gs->GetSetting(l.setting) : nullptr; s && l.before) {
                s->data.s = l.before;
            }
            l.before = nullptr;
        }
    }

    // Session: every quest script that extends RaceMenuBase (RaceMenu.psc, RaceMenuPlugin.psc, XPMSE's and other
    // body scale plugins), found once per session (0.4.33).
    std::vector<RE::BSTSmartPointer<RE::BSScript::Object>> g_rmScripts;

    // Main thread: the quest scripts that extend RaceMenuBase.
    std::vector<RE::BSTSmartPointer<RE::BSScript::Object>> FindRaceMenuScripts()
    {
        std::vector<RE::BSTSmartPointer<RE::BSScript::Object>> out;
        auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!policy) {
            return out;
        }
        std::vector<std::string> names;
        for (auto quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
            if (!quest) {
                continue;
            }
            const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
            if (handle == policy->EmptyHandle()) {
                continue;
            }
            RE::BSSpinLockGuard lock(vm->attachedScriptsLock);
            const auto          it = vm->attachedScripts.find(handle);
            if (it == vm->attachedScripts.end()) {
                continue;
            }
            for (auto& script : it->second) {
                auto object = script.get();
                for (auto type = object ? object->type.get() : nullptr; type; type = type->GetParent()) {
                    if (type->GetName() && _stricmp(type->GetName(), "RaceMenuBase") == 0) {
                        out.emplace_back(object);
                        names.emplace_back(object->type->GetName());
                        break;
                    }
                }
            }
        }
        std::string list;
        for (const auto& n : names) {
            list += (list.empty() ? "" : ", ") + n;
        }
        logger::info("RealMenu: {} RaceMenu scripts get the session's target: {}", out.size(), list);
        return out;
    }

    // Main thread: _targetActor / _targetActorBase of every RaceMenuBase quest script = a_actor. RaceMenu.psc ignores
    // RSMDT_SendTargetActor and resets it to the player at open (paint, 0.4.25); its plugins (body scales) can get
    // the event late or not at all (0.4.33). Set before every RSM_ event the menu sends.
    void SetRaceMenuTarget(RE::Actor* a_actor)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        if (g_rmScripts.empty()) {
            g_rmScripts = FindRaceMenuScripts();
        }
        int set = 0;
        auto player = RE::PlayerCharacter::GetSingleton();
        for (auto& object : g_rmScripts) {
            auto target = object ? object->GetProperty("_targetActor") : nullptr;
            auto targetBase = object ? object->GetProperty("_targetActorBase") : nullptr;
            if (target && targetBase) {
                // Hair Positioner's own script stays on the player (its sliders only show for "the player"; this
                // plugin swaps its value store and points its DLL at the NPC - HairPos.cpp)
                const bool keep = HairPos::KeepScriptOnPlayer(object.get());
                RE::BSScript::PackValue(target, keep ? player : a_actor);
                RE::BSScript::PackValue(targetBase, keep ? player->GetActorBase() : base);
                ++set;
            }
        }
        static RE::Actor* last = nullptr;  // log changes only
        if (last != a_actor) {
            last = a_actor;
            logger::info("RealMenu: RaceMenu scripts' target = {:08X} ({} scripts)", a_actor->GetFormID(), set);
        }
    }

    // ErinRace's head part
    // position natives (SetHeadPartPositionEx / RotationEx / ScaleEx, GetHeadPart*, UpdateHeadPartPosition - no
    // actor argument) take the player from MuErinRace.dll's own PlayerCharacter::GetSingleton (+0x2C9760, 1.4.28).
    // That getter is hooked: called from those natives (+0x218830 .. +0x219990, Ghidra 2026-11-27, nothing else in
    // that range calls it) during a session, it returns the session NPC. Erin keeps the positions per actor
    // (HeadPartManager::SetHeadPartPosition(Actor*, ...), saved in its co-save).
    namespace ErinPositioner
    {
        constexpr std::uintptr_t kGetPlayer = 0x2C9760;
        constexpr const char*    kGetPlayerBytes = "4053" "4883EC20" "8B0D58E02100";
        constexpr std::uintptr_t kNativesBegin = 0x218830;  // SetHeadPartPositionEx
        constexpr const char*    kNativesBeginBytes = "4053" "4883EC60" "0F29742450";
        constexpr std::uintptr_t kNativesEnd = 0x219990;    // first function after UpdateHeadPartPosition

        std::uintptr_t g_base = 0;
        void* (*g_original)() = nullptr;
        bool           g_on = false;
        void           InstallGlow();

        // ErinRace's GetGlowStrength
        // native (+0x21A630 .. +0x21A7CD) ignores its actor argument and reads the PLAYER's glow (it calls the getter
        // below). Hooked: the actor it was asked about is kept for its call, the getter returns it there.
        constexpr std::uintptr_t kGetGlowStrength = 0x21A630;
        constexpr const char*    kGetGlowStrengthBytes = "4057" "4156" "4157" "4883EC40" "33FF";
        constexpr std::uintptr_t kGetGlowStrengthEnd = 0x21A7CD;
        thread_local RE::Actor*  t_glowActor = nullptr;
        float (*g_getGlowStrength)(void*, RE::Actor*, std::uint32_t, std::uint32_t) = nullptr;

        // Hooked GetGlowStrength(tag, actor, hpSlot, extraSlot).
        float GetGlowStrengthThunk(void* a_tag, RE::Actor* a_actor, std::uint32_t a_hp, std::uint32_t a_extra)
        {
            t_glowActor = a_actor;
            const float result = g_getGlowStrength(a_tag, a_actor, a_hp, a_extra);
            t_glowActor = nullptr;
            return result;
        }

        // Hooked getter: the session NPC for the position natives, the asked actor in GetGlowStrength, else the player.
        void* Thunk()
        {
            const auto ret = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
            if (t_glowActor && ret >= g_base + kGetGlowStrength && ret < g_base + kGetGlowStrengthEnd) {
                return t_glowActor;
            }
            if (ret >= g_base + kNativesBegin && ret < g_base + kNativesEnd) {
                if (auto npc = RealMenu::SessionActor()) {
                    return npc.get();  // the session holds its own reference
                }
            }
            return g_original();
        }

        // Hooks the getter when MuErinRace.dll is the build the addresses are from (bytes checked).
        void Install()
        {
            const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"MuErinRace.dll"));
            if (!module) {
                return;
            }
            const auto same = [module](std::uintptr_t a_rva, std::string_view a_hex) {
                for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
                    const auto b = static_cast<std::uint8_t>(std::stoul(std::string(a_hex.substr(i, 2)), nullptr, 16));
                    if (*reinterpret_cast<const std::uint8_t*>(module + a_rva + i / 2) != b) {
                        return false;
                    }
                }
                return true;
            };
            const auto init = MH_Initialize();
            if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) || !same(kGetPlayer, kGetPlayerBytes) ||
                !same(kNativesBegin, kNativesBeginBytes)) {
                logger::warn("RealMenu: MuErinRace.dll is not ErinRace 1.4.28's - Erin hair / horn / circlet positioner sliders stay player-only");
                return;
            }
            g_base = module;
            auto target = reinterpret_cast<void*>(module + kGetPlayer);
            if (MH_CreateHook(target, reinterpret_cast<void*>(&Thunk), reinterpret_cast<void**>(&g_original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RealMenu: Erin's player lookup could not be hooked - Erin positioner sliders stay player-only");
                return;
            }
            g_on = true;
            logger::info("RealMenu: Erin's head part positioner natives hooked - its hair / horn / circlet sliders edit the session NPC");
            InstallGlow();
            // GetGlowStrength reads the actor it is asked about
            auto glowGet = reinterpret_cast<void*>(module + kGetGlowStrength);
            if (!same(kGetGlowStrength, kGetGlowStrengthBytes) ||
                MH_CreateHook(glowGet, reinterpret_cast<void*>(&GetGlowStrengthThunk), reinterpret_cast<void**>(&g_getGlowStrength)) != MH_OK ||
                MH_EnableHook(glowGet) != MH_OK) {
                logger::warn("RealMenu: Erin's GetGlowStrength not hooked - an NPC's Glow Strength slider shows the player's value");
            } else {
                logger::info("RealMenu: Erin's GetGlowStrength hooked - it reads the actor it is asked about (Erin read the player's)");
            }
        }
    }

    // Erin's
    // GlowHeadPart::ApplyGlowHeadPartOverlay (+0x282BA0, 1.4.28) gives the glow full alpha only for the PLAYER while
    // RaceMenu is open; any other actor's alpha follows the light around her (+0x40 = luminance, measured every update
    // just before this call) - 0 in RaceMenu's bright light. For the session NPC the luminance is set to "dark"
    // before the call, so her glow shows like the player's. Its record: +0x00 form ID, +0x38 actor.
    namespace ErinGlow
    {
        constexpr std::uintptr_t kApplyGlow = 0x282BA0;
        constexpr const char*    kApplyGlowBytes = "488BC4" "48895810" "48897018" "48897820";

        void (*g_original)(std::byte*) = nullptr;

        // Hooked ApplyGlowHeadPartOverlay(glow record).
        void Thunk(std::byte* a_glow)
        {
            if (a_glow) {
                if (auto npc = RealMenu::SessionActor(); npc && *reinterpret_cast<RE::Actor**>(a_glow + 0x38) == npc.get()) {
                    *reinterpret_cast<float*>(a_glow + 0x40) = -1.0e9f;  // below any "dark" threshold -> alpha 1
                }
            }
            g_original(a_glow);
        }
    }

    // Hooks Erin's glow alpha (bytes checked; ErinPositioner::Install already checked the module build).
    void ErinPositioner::InstallGlow()
    {
        const auto target = reinterpret_cast<void*>(g_base + ErinGlow::kApplyGlow);
        std::string_view hex = ErinGlow::kApplyGlowBytes;
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
            if (reinterpret_cast<const std::uint8_t*>(target)[i / 2] != std::stoul(std::string(hex.substr(i, 2)), nullptr, 16)) {
                logger::warn("RealMenu: Erin's glow overlay code differs - Glow Eyes on an NPC shows only in the dark");
                return;
            }
        }
        if (MH_CreateHook(target, reinterpret_cast<void*>(&ErinGlow::Thunk), reinterpret_cast<void**>(&ErinGlow::g_original)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            logger::warn("RealMenu: Erin's glow overlay could not be hooked - Glow Eyes on an NPC shows only in the dark");
            return;
        }
        logger::info("RealMenu: Erin's glow overlay hooked - the session NPC's Glow Eyes show in RaceMenu like the player's");
    }

    // Script slider callbacks whose script edits the player whatever the target (Erin hair / horn / circlet, glow
    // eyes). 0.4.147: moved here from Panel.cpp (cosmetic panel removed). 0.4.208: the positioners only when
    // ErinPositioner is off; Glow Eyes is applied to the NPC by ModEventFilter (dropped here only if that failed).
    constexpr std::array<std::string_view, 4> kPlayerOnlySliders{ "ChangeErinHair", "ChangeErinHorn", "ChangeErinCirclet", "ChangeGlowEyes" };

    // a_callback is one of kPlayerOnlySliders (still player-only in this game).
    bool PlayerOnlyScriptSlider(std::string_view a_callback)
    {
        if (ErinPositioner::g_on && !a_callback.starts_with("ChangeGlowEyes")) {
            return false;
        }
        return std::ranges::any_of(kPlayerOnlySliders, [&](std::string_view a_p) { return a_callback.starts_with(a_p); });
    }

    // Erin's glow
    // script shows its own properties GlowEyesIndex / GlowEyesStrength as the slider values (the strength never
    // read from the actor) - set to a_actor's glow (ErinRace getters; the NPC at session open, the player at its
    // end). a_index / a_strength >= 0: those values instead (a slider change). Main / VM thread.
    void GlowSliderValues(RE::Actor* a_actor, int a_index, double a_strength)
    {
        if (g_rmScripts.empty()) {
            g_rmScripts = FindRaceMenuScripts();
        }
        RE::BSTSmartPointer<RE::BSScript::Object> glow;
        for (auto& object : g_rmScripts) {
            if (object && object->type && object->type->GetName() && _stricmp(object->type->GetName(), "RaceMenuErinGlowHeadPart") == 0) {
                glow = object;
                break;
            }
        }
        if (!glow || !a_actor) {
            return;
        }
        const auto set = [glow](const char* a_property, auto a_value) {
            if (auto p = glow->GetProperty(a_property)) {
                RE::BSScript::PackValue(p, a_value);
            }
        };
        if (a_index >= 0) {
            set("GlowEyesIndex", static_cast<std::int32_t>(a_index));
        }
        if (a_strength >= 0.0) {
            set("GlowEyesStrength", static_cast<float>(a_strength));
        }
        if (a_index >= 0 || a_strength >= 0.0 || !Papyrus::HasFunction("ErinRace", "GetGlowStrength")) {
            return;
        }
        Papyrus::CallStatic("ErinRace", "GetCurrentGlowHeadPartIndex", [set](const Papyrus::Variable& a_v) {
            if (a_v.IsInt()) {
                set("GlowEyesIndex", static_cast<std::int32_t>(a_v.GetSInt()));
            }
        }, a_actor, std::int32_t(2), std::int32_t(0));
        Papyrus::CallStatic("ErinRace", "GetGlowStrength", [set](const Papyrus::Variable& a_v) {
            if (a_v.IsFloat()) {
                set("GlowEyesStrength", a_v.GetFloat());
            }
        }, a_actor, std::int32_t(2), std::int32_t(0));
    }

    // Glow Eyes (RaceMenuErinGlowHeadPart.psc passes Game.GetPlayer(); ErinRace's natives take an actor)
    // set on the session NPC instead. True if the call was made. 0.4.209: the glow script's slider values follow
    // (0.4.210: no 3D rebuild any more - the glow was hidden by Erin's light-based alpha, see ErinGlow).
    bool GlowEyesOnNpc(const std::string& a_callback, double a_value)
    {
        auto npc = SessionNpc();
        if (!npc || (a_callback != "ChangeGlowEyes" && a_callback != "ChangeGlowEyesStrength")) {
            return false;
        }
        const bool index = a_callback == "ChangeGlowEyes";
        if (!Papyrus::HasFunction("ErinRace", index ? "SetGlowHeadPart" : "SetGlowStrength")) {
            return false;
        }
        const bool made = index ?
                              Papyrus::CallStatic("ErinRace", "SetGlowHeadPart", {}, npc.get(), std::int32_t(2), std::int32_t(0),
                                  static_cast<std::int32_t>(std::lround(a_value))) :
                              Papyrus::CallStatic("ErinRace", "SetGlowStrength", {}, npc.get(), std::int32_t(2), std::int32_t(0),
                                  static_cast<float>(a_value));
        static bool logged = false;
        if (made && !std::exchange(logged, true)) {
            logger::info("RealMenu: {} {} on the session NPC (Erin's script would set it on the player)", a_callback, a_value);
        }
        if (made) {
            SKSE::GetTaskInterface()->AddTask([index, a_value]() {
                if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                    GlowSliderValues(npc.get(), index ? static_cast<int>(std::lround(a_value)) : -1, index ? -1.0 : a_value);
                }
            });
        }
        return made;
    }

    // "NPC Horns" in the Hair tab, for an NPC whose body skin brings horns (SkinHorns) and for the player with such an NPC's
    // preset on: 1 = shown, 0 = hidden.
    constexpr const char* kHornsCallback = "SRMNPC_NpcHorns";
    std::atomic<bool>     g_hornsAtOpen{ false };  // hidden when RaceMenu opened

    // Whose RaceMenu is open: the session's NPC, else the player. Any thread.
    RE::NiPointer<RE::Actor> MenuActor()
    {
        return g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
    }

    // UI thread, RaceMenu's scripts are being asked for their sliders: ours goes in the way theirs do
    // ("name;;category;;callback;;min;;max;;interval;;position", RaceMenuBase.psc AddSlider).
    void AddHornsSlider()
    {
        const auto npc = MenuActor();
        const auto base = npc ? npc->GetActorBase() : nullptr;
        const auto ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        const auto movie = menu ? menu->uiMovie.get() : nullptr;
        if (!movie || !SkinHorns::Has(base)) {
            return;
        }
        RE::GFxValue panels;
        if (!movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject()) {
            return;
        }
        constexpr int     kCategoryHair = 256;
        const auto        text = std::format("NPC Horns;;{};;{};;0;;1;;1;;{}", kCategoryHair, kHornsCallback, SkinHorns::Hidden(base) ? 0 : 1);
        RE::GFxValue      line(text.c_str());
        const bool        added = panels.Invoke("RSM_AddSliders", nullptr, &line, 1);
        static bool       logged = false;
        if (!std::exchange(logged, true)) {
            logger::info("RealMenu: {} - its body skin has horns: \"NPC Horns\" {} the Hair tab (logged once)", npc->GetDisplayFullName(),
                added ? "added to" : "could NOT be added to");
        }
    }

    // Stands in for skse.SendModEvent in RaceSexMenu's movie during a session (UI thread). Drops what RaceMenu's
    // scripts can only do to the player: colour picker events (RaceMenu.psc -> Game.SetTintMaskColor /
    // SetTintMaskTexturePath, the player's hair colour) and player-only script sliders (kPlayerOnlySliders).
    class ModEventFilter : public RE::GFxFunctionHandler
    {
    public:
        // skse.SendModEvent(eventName, strArg, numArg [, form]).
        void Call(Params& a_params) override
        {
            const std::string event = a_params.argCount >= 1 && a_params.args[0].IsString() ? a_params.args[0].GetString() : "";
            std::string       what;
            if (event == "RSM_HairColorChange") {
                if (a_params.argCount >= 2 && a_params.args[1].IsString() &&
                    (g_active ? OtherRaceHairEvent(a_params.args[1].GetString()) : OwnLookHairEvent(a_params.args[1].GetString()))) {
                    return;  // the panel after one of this plugin's look loads, not the user
                }
                NoteHairCall("ChangeHairColorPreset");  // picked by the user: no longer held
            }
            if (event.starts_with("RSM_") && event.find("Change") != std::string::npos) {
                MenuTouched();
                RaceSwitch::NoteUndoEdit(event);  // script sliders, makeup, paints, hair colour (player + NPC)
            }
            if (event == "RSM_Initialized" || event == "RSM_Reinitialized") {
                SKSE::GetTaskInterface()->AddUITask([]() {  // once this call is through
                    AddHornsSlider();
                    AddUnisexParts();
                    AddPartColourEntries();
                    AddPaintSlotSliders();
                    NameOwnExpressions();
                    AddExpressionReset();
                });
            }
            if (PartColourEvent(event, a_params.args, a_params.argCount)) {
                return;  // Facial Hair Color / Brow Color
            }
            if (PaintSlotEvent(event, a_params.args, a_params.argCount)) {
                return;  // the slot sliders of the paint tabs
            }
            if (ExpressionResetEvent(event, a_params.args, a_params.argCount)) {
                return;
            }
            const bool horns = event == "RSM_SliderChange" && a_params.argCount >= 3 && a_params.args[1].IsString() && a_params.args[2].IsNumber() &&
                               std::string_view(a_params.args[1].GetString()) == kHornsCallback;
            if (horns && !g_active) {
                SKSE::GetTaskInterface()->AddTask([hide = a_params.args[2].GetNumber() < 0.5]() { PlayerHorns(hide); });
                return;
            }
            if (g_active) {
                if (event.starts_with("RSM_") && event.find("Change") != std::string::npos) {
                    NoteEdit(event);  // slider / paint / makeup / hair colour change
                }
                if ((event == "RSM_TintColorChange" || event == "RSM_TintTextureChange") && a_params.argCount >= 3 &&
                    a_params.args[1].IsString() && a_params.args[2].IsNumber()) {
                    // Makeup tab (0.4.30): applied to her tint list here, not by RaceMenu.psc (player only).
                    const bool        isColor = event == "RSM_TintColorChange";
                    const std::string value = a_params.args[1].GetString();
                    const auto        code = static_cast<std::int32_t>(a_params.args[2].GetNumber());
                    SKSE::GetTaskInterface()->AddTask([isColor, value, code]() { ApplyMakeup(isColor, value, code); });
                    return;
                }
                if (event == "RSM_HairColorChange" && a_params.argCount >= 2 && a_params.args[1].IsString()) {
                    // Hair Color picker (0.4.37): her hair, not the player's (RaceMenu.psc).
                    const std::string value = a_params.args[1].GetString();
                    SKSE::GetTaskInterface()->AddTask([value]() { ApplyHairColor(value); });
                    return;
                }
                if (horns) {
                    if (auto npc = SessionNpc()) {
                        SkinHorns::Hide(npc->GetActorBase(), a_params.args[2].GetNumber() < 0.5);  // shown by the menu's next frame
                    }
                    return;
                }
                if (event == "RSM_SliderChange" && a_params.argCount >= 3 && a_params.args[1].IsString() &&
                    a_params.args[2].IsNumber() && GlowEyesOnNpc(a_params.args[1].GetString(), a_params.args[2].GetNumber())) {
                    return;  // not to Erin's script (it sets the player's)
                }
                if (event == "RSM_HairColorChange" || event == "RSM_TintColorChange" || event == "RSM_TintTextureChange") {
                    what = event;
                } else if (event == "RSM_SliderChange" && a_params.argCount >= 2 && a_params.args[1].IsString() &&
                           PlayerOnlyScriptSlider(a_params.args[1].GetString())) {
                    what = a_params.args[1].GetString();
                }
            }
            if (!what.empty()) {
                static std::set<std::string> logged;  // each logged once per game
                if (logged.insert(what).second) {
                    logger::info("RealMenu: {} dropped (its script only edits the player)", what);
                    RE::DebugNotification("ShowRaceMenu NPC: this only works on your own character for now");
                }
                return;
            }
            if (g_active && event.starts_with("RSM_Overlay")) {
                SkinLogSoon("1 s after a paint edit (" + event + ")");
            }
            if (g_active && event.starts_with("RSM_")) {
                // Queued before the event (same task queue): RaceMenu.psc handles it with her as the target.
                SKSE::GetTaskInterface()->AddTask([]() {
                    if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                        SetRaceMenuTarget(npc.get());
                    }
                });
            }
            RE::GFxValue skse;
            if (a_params.movie && a_params.movie->GetVariable(&skse, "_global.skse") && skse.IsObject()) {
                skse.Invoke(kOriginalModEvent, a_params.retVal, a_params.args, a_params.argCount);
            }
        }
    };

    // Stands in for RaceMenu's BasicList.requestUpdate (its lists redraw once, on the next frame). RaceMenu's own looks at the
    // wrong member to see whether a redraw is already waiting: every further call before that frame leaves a timer nobody
    // stops, each redrawing the whole list every frame until the menu closes (Erin's preset load sends 40 or more).
    // Here a call while one is waiting adds nothing.
    constexpr const char* kOriginalRequestUpdate = "SRMNPC_ListRequestUpdate";

    class RequestUpdateFilter : public RE::GFxFunctionHandler
    {
    public:
        void Call(Params& a_params) override
        {
            if (!a_params.thisPtr) {
                return;
            }
            RE::GFxValue waiting;
            if (a_params.thisPtr->GetMember("_updateRequestID", &waiting) && waiting.IsNumber() && waiting.GetNumber() > 0.0) {
                return;
            }
            a_params.thisPtr->Invoke(kOriginalRequestUpdate, a_params.retVal, a_params.args, a_params.argCount);
        }
    };

    std::atomic<int> g_listFixTries{ 0 };  // frames left to find the open RaceMenu's list class (0 = done / none open)

    // Each frame of RaceMenu, until done: puts RequestUpdateFilter on the class all its lists come from (its movie is
    // new every time the menu opens).
    void FixListRedraws()
    {
        if (g_listFixTries.load() <= 0) {
            return;
        }
        auto         ui = RE::UI::GetSingleton();
        auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        auto         movie = menu ? menu->uiMovie : nullptr;
        RE::GFxValue list, original;
        if (!movie || !movie->GetVariable(&list, "_global.skyui.components.list.BasicList.prototype") || !list.IsObject() ||
            !list.GetMember("requestUpdate", &original) || original.IsUndefined()) {
            if (--g_listFixTries == 0) {
                logger::warn("RealMenu: RaceMenu's list class not found - its redraw timers are not kept to one");
            }
            return;
        }
        g_listFixTries = 0;
        if (list.HasMember(kOriginalRequestUpdate)) {
            return;
        }
        RE::GFxValue fn;
        auto         handler = RE::make_gptr<RequestUpdateFilter>();
        movie->CreateFunction(&fn, handler.get());
        list.SetMember(kOriginalRequestUpdate, original);
        list.SetMember("requestUpdate", fn);
        logger::info("RealMenu: RaceMenu's lists keep one redraw waiting at a time");
    }

    // RaceMenu's search box finds sliders by their name, in the open tab only. Here in all tabs. With the name of a tab typed in ("hair", "paint") that tab's
    // whole list comes up and nothing else, from any tab; with the start of one ("hai") it comes up beside the sliders found by name.
    // Stands in for the two checks each entry of the list goes through: the one for the open tab (_typeFilter) and the one for the typed
    // text (_nameFilter).
    constexpr const char* kOriginalEntryCheck = "SRMNPC_EntryCheck";

    // What the menu shows for a_text: add-ons name their tabs and sliders with a translation key ("$HPOS_Tab" = Positioning), and the search
    // box looks at the key. UI thread only.
    const std::string& ShownText(const std::string& a_text)
    {
        static std::unordered_map<std::string, std::string> known;
        if (!a_text.starts_with('$')) {
            return a_text;
        }
        const auto [it, fresh] = known.try_emplace(a_text);
        if (fresh && (!SKSE::Translation::Translate(a_text, it->second) || it->second.empty())) {
            it->second = a_text;
        }
        return it->second;
    }

    constexpr const char* kTabSymbolSetting = "tabSearchSymbol";
    constexpr const char* kNoTabSymbol = "none";  // cleared: nothing typed means a tab

    std::string TabSymbol()
    {
        const auto kept = Hotkey::GetText(kTabSymbolSetting);
        if (kept == kNoTabSymbol) {
            return {};
        }
        const auto picked = TabSearch::SymbolIn(kept);
        return picked.empty() ? std::string(TabSearch::kSymbol) : picked;
    }

    void PickTabSymbol(const std::string& a_typed)
    {
        if (a_typed.empty()) {
            Hotkey::SetText(kTabSymbolSetting, kNoTabSymbol);
            return;
        }
        const auto picked = TabSearch::SymbolIn(a_typed);
        if (!picked.empty() && picked != TabSymbol()) {
            Hotkey::SetText(kTabSymbolSetting, picked == TabSearch::kSymbol ? "" : picked);
        }
    }

    // A tab: the bits its entries have in filterFlag, or the name they have in textFilters (tabs of add-ons).
    struct Tab
    {
        int           place = -1;  // in the menu's list of tabs
        std::uint32_t flag = 0;
        std::string   key;

        // One of its entries.
        bool Has(RE::GFxValue& a_entry) const
        {
            RE::GFxValue value, keys;
            if (a_entry.GetMember("filterFlag", &value) && value.IsNumber() && (static_cast<std::uint32_t>(value.GetNumber()) & flag) != 0) {
                return true;
            }
            if (key.empty() || !a_entry.GetMember("textFilters", &keys) || !keys.IsArray()) {
                return false;
            }
            for (std::uint32_t i = 0; i < keys.GetArraySize(); ++i) {
                if (keys.GetElement(i, &value) && value.IsString() && key == value.GetString()) {
                    return true;
                }
            }
            return false;
        }
    };

    // The sliders have one for a_tab. A tab without any must not empty the list.
    bool HasEntries(RE::GFxValue& a_panels, const Tab& a_tab)
    {
        RE::GFxValue list, entries, entry;
        if (!a_panels.GetMember("itemList", &list) || !list.IsObject() || !list.GetMember("entryList", &entries) || !entries.IsArray()) {
            return false;
        }
        for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
            if (entries.GetElement(i, &entry) && entry.IsObject() && a_tab.Has(entry)) {
                return true;
            }
        }
        return false;
    }

    // The tabs a_typed names. Not "ALL" (the one tab with bDontHide): every search would find everything. Named by a whole word: only
    // the best such tabs count, and only their entries are shown (`only`).
    struct TypedTabs
    {
        std::vector<Tab> tabs;
        bool             only = false;
    };

    TypedTabs FindTabs(RE::GFxValue& a_panels, const std::string& a_typed)
    {
        TypedTabs    out;
        auto         best = TabSearch::Match::kStart;
        RE::GFxValue list, entries;
        if (!a_panels.GetMember("categoryList", &list) || !list.IsObject() || !list.GetMember("entryList", &entries) || !entries.IsArray()) {
            return out;
        }
        for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
            RE::GFxValue tab, value;
            if (!entries.GetElement(i, &tab) || !tab.IsObject() || (tab.GetMember("bDontHide", &value) && value.IsBool() && value.GetBool()) ||
                !tab.GetMember("text", &value) || !value.IsString()) {
                continue;
            }
            const auto match = TabSearch::Names(a_typed, ShownText(value.GetString()));
            if (match < best) {
                continue;
            }
            Tab found;
            found.place = static_cast<int>(i);
            if (tab.GetMember("flag", &value) && value.IsNumber()) {
                found.flag = static_cast<std::uint32_t>(value.GetNumber());
            }
            if (tab.GetMember("textFilter", &value) && value.IsString()) {
                found.key = value.GetString();
            }
            if (match > TabSearch::Match::kStart && !HasEntries(a_panels, found)) {
                continue;
            }
            if (match > best) {
                best = match;
                out.only = true;
                out.tabs.clear();
            }
            out.tabs.push_back(std::move(found));
        }
        return out;
    }

    class TabSearchCheck : public RE::GFxFunctionHandler
    {
    public:
        // a_names: stands in for the check of the typed text, not the one of the open tab.
        explicit TabSearchCheck(bool a_names) :
            _names(a_names) {}

        void Call(Params& a_params) override
        {
            RE::GFxValue original, result;
            if (a_params.thisPtr && a_params.thisPtr->IsObject()) {
                a_params.thisPtr->Invoke(kOriginalEntryCheck, &result, a_params.args, a_params.argCount);
            }
            bool fits = result.IsBool() && result.GetBool();
            if (a_params.argCount >= 1 && a_params.args[0].IsObject()) {
                bool named = false;
                // Asked for each time: a menu object kept here would be let go only while the movie is being taken down
                RE::GFxValue panels;
                named = a_params.movie && a_params.movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") && panels.IsObject() &&
                        InTypedTab(panels, a_params.args[0]);
                if (_names && !fits && !named && !_only) {
                    RE::GFxValue text;
                    fits = a_params.args[0].GetMember("text", &text) && text.IsString() &&
                           TabSearch::InName(_typed, ShownText(text.GetString()));
                }
                if (!_names && !fits && !named && !_only && _wide) {  // a slider of another tab than the open one, add-ons' too
                    RE::GFxValue type, text;
                    constexpr double kSlider = 2.0;  // RaceMenuDefines.ENTRY_TYPE_SLIDER: no races, no paints
                    fits = a_params.args[0].GetMember("type", &type) && type.IsNumber() && type.GetNumber() == kSlider &&
                           a_params.args[0].GetMember("text", &text) && text.IsString() && TabSearch::InName(_typed, ShownText(text.GetString()));
                }
                fits = _tabMeant ? _names || (result.IsBool() && result.GetBool()) : named || (fits && !_only);  // a tab is meant: the open one as it is
            }
            if (a_params.retVal) {
                a_params.retVal->SetBoolean(fits);
            }
        }

    private:
        bool InTypedTab(RE::GFxValue& a_panels, RE::GFxValue& a_entry)
        {
            RE::GFxValue filter, text;
            if (!a_panels.GetMember("_nameFilter", &filter) || !filter.IsObject() || !filter.GetMember("_filterText", &text) || !text.IsString()) {
                _only = false;
                _wide = false;
                _tabMeant = false;
                _typed.clear();
                return false;
            }
            if (_typed != text.GetString()) {
                _typed = text.GetString();
                _tabMeant = TabSearch::TabMeant(_typed, TabSymbol()).has_value();
                _wide = !_typed.empty() && !_tabMeant;
                auto found = _tabMeant ? TypedTabs{} : FindTabs(a_panels, _typed);
                _tabs = std::move(found.tabs);
                _only = found.only;
            }
            return std::ranges::any_of(_tabs, [&](const Tab& a_tab) { return a_tab.Has(a_entry); });
        }

        std::string      _typed;
        std::vector<Tab> _tabs;
        bool             _only = false;  // nothing but their entries
        bool             _wide = false;  // sliders of all tabs are looked at, not only of the open one
        bool             _tabMeant = false;  // SearchText goes there
        const bool       _names;
    };

    // Stands in for the tab filter's changeFilterData(flag, textFilter): a tab was picked. A text left in the search box keeps its
    // results in every tab (Makeup's rows in Body Paint, and a pick there went to the makeup), so another tab empties the box first.
    // The same tab again does not: RaceMenu does that by itself after a race change.
    constexpr const char* kOriginalChangeTab = "SRMNPC_ChangeFilterData";
    bool                  g_tabByText = false;  // UI thread: the tab is being changed by what is typed: the box keeps its text

    class TabPick : public RE::GFxFunctionHandler
    {
    public:
        void Call(Params& a_params) override
        {
            if (!a_params.thisPtr || !a_params.thisPtr->IsObject()) {
                return;
            }
            RE::GFxValue panels;
            if (!g_tabByText && a_params.argCount >= 2 && OtherTab(*a_params.thisPtr, a_params.args) && a_params.movie &&
                a_params.movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") && panels.IsObject()) {
                ClearSearch(panels);
            }
            a_params.thisPtr->Invoke(kOriginalChangeTab, a_params.retVal, a_params.args, a_params.argCount);
        }

        // As RaceMenu's search box ends without a text: "Filter" in it, nothing searched for.
        static void ClearSearch(RE::GFxValue& a_panels)
        {
            RE::GFxValue names, typed, box, field, active;
            if (!a_panels.GetMember("_nameFilter", &names) || !names.IsObject() || !names.GetMember("_filterText", &typed) || !typed.IsString() ||
                !typed.GetString()[0]) {
                return;
            }
            if (a_panels.GetMember("searchWidget", &box) && box.IsObject()) {
                if (box.GetMember("_bActive", &active) && active.IsBool() && active.GetBool()) {
                    box.Invoke("clearText");
                    box.Invoke("endInput");
                } else if (box.GetMember("textField", &field) && field.IsObject()) {
                    const RE::GFxValue empty("$FILTER");
                    field.Invoke("SetText", nullptr, &empty, 1);
                    box.SetMember("_currentInput", RE::GFxValue());
                }
            }
            const RE::GFxValue none("");
            names.Invoke("__set__filterText", nullptr, &none, 1);
        }

    private:
        // The tab in a_args is not the one a_filter has now.
        static bool OtherTab(RE::GFxValue& a_filter, const RE::GFxValue* a_args)
        {
            RE::GFxValue flag, key;
            a_filter.GetMember("_itemFilter", &flag);
            a_filter.GetMember("_textFilter", &key);
            const auto number = [](const RE::GFxValue& a_value) { return a_value.IsNumber() ? a_value.GetNumber() : 0.0; };
            const auto text = [](const RE::GFxValue& a_value) { return std::string_view(a_value.IsString() ? a_value.GetString() : ""); };
            return number(flag) != number(a_args[0]) || text(key) != text(a_args[1]);
        }
    };

    // The place of the open tab in the menu's list of tabs. -1: not known.
    int OpenTab(RE::GFxValue& a_panels)
    {
        RE::GFxValue filter, flag, key, list, entries, tab, value;
        if (!a_panels.GetMember("_typeFilter", &filter) || !filter.IsObject() || !filter.GetMember("_itemFilter", &flag) || !flag.IsNumber() ||
            !a_panels.GetMember("categoryList", &list) || !list.IsObject() || !list.GetMember("entryList", &entries) || !entries.IsArray()) {
            return -1;
        }
        filter.GetMember("_textFilter", &key);
        const auto text = [](const RE::GFxValue& a_value) { return std::string_view(a_value.IsString() ? a_value.GetString() : ""); };
        for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
            RE::GFxValue name;
            if (entries.GetElement(i, &tab) && tab.IsObject() && tab.GetMember("flag", &value) && value.IsNumber() && value.GetNumber() == flag.GetNumber() &&
                (tab.GetMember("textFilter", &name), text(name) == text(key))) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // The place of the tab a_meant (TabSearch::TabMeant) names best, the one furthest left of them. -1: none.
    int MeantTab(RE::GFxValue& a_panels, const std::string& a_meant)
    {
        RE::GFxValue list, entries, tab, value;
        int          place = -1, best = 0;
        double       left = 0.0;  // how far left that tab is: the list is in another order than the menu shows it
        if (!a_panels.GetMember("categoryList", &list) || !list.IsObject() || !list.GetMember("entryList", &entries) || !entries.IsArray()) {
            return -1;
        }
        for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
            if (!entries.GetElement(i, &tab) || !tab.IsObject() || !tab.GetMember("text", &value) || !value.IsString() ||
                (tab.GetMember("filterFlag", &list) && list.IsNumber() && list.GetNumber() == 0.0)) {  // not shown in the menu
                continue;
            }
            if (const int fits = TabSearch::MeantFits(a_meant, ShownText(value.GetString())); fits > 0 && fits >= best) {
                const double at = tab.GetMember("clipIndex", &value) && value.IsNumber() ? value.GetNumber() : 1000.0 + i;
                if (fits == best && at >= left) {
                    continue;
                }
                best = fits;
                left = at;
                place = static_cast<int>(i);
            }
        }
        return place;
    }

    // To the tab at a_place, the way the menu's own left / right keys do it. The tabs are locked while a text is typed: open for the moment.
    void GoToTab(RE::GFxValue& a_panels, int a_place)
    {
        RE::GFxValue list, selection, input;
        if (!a_panels.GetMember("categoryList", &list) || !list.IsObject()) {
            return;
        }
        list.GetMember("disableSelection", &selection);
        list.GetMember("disableInput", &input);
        list.SetMember("disableSelection", false);
        list.SetMember("disableInput", false);
        const std::array<RE::GFxValue, 2> press{ RE::GFxValue(static_cast<double>(a_place)), RE::GFxValue(0.0) };  // 0: by key
        g_tabByText = true;
        list.Invoke("onItemPress", nullptr, press.data(), press.size());
        g_tabByText = false;
        list.SetMember("disableSelection", selection);
        list.SetMember("disableInput", input);
    }

    // Stand in for RaceSexPanels.onSearchInputChange(event) and onSearchInputEnd(event): the text in the search box changed / the box was
    // left (Enter, a click elsewhere). The user's symbol in front or behind means a tab: "!mak" goes to MAKEUP while it is typed, from any
    // tab. Left like that, the menu stays there and the box is emptied; without it, or when it fits no tab, it is back where the typing began.
    constexpr const char* kOriginalSearchChange = "SRMNPC_SearchInputChange";
    constexpr const char* kOriginalSearchEnd = "SRMNPC_SearchInputEnd";
    int                   g_tabBefore = -1;  // UI thread: where the typing began, -1: the text has not moved the tab

    class SearchText : public RE::GFxFunctionHandler
    {
    public:
        // a_end: stands in for onSearchInputEnd.
        explicit SearchText(bool a_end) :
            _end(a_end) {}

        void Call(Params& a_params) override
        {
            RE::GFxValue panels, typed;
            if (!a_params.movie || !a_params.movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject()) {
                return;
            }
            panels.Invoke(_end ? kOriginalSearchEnd : kOriginalSearchChange, a_params.retVal, a_params.args, a_params.argCount);
            const bool        has = a_params.argCount >= 1 && a_params.args[0].IsObject() && a_params.args[0].GetMember("data", &typed) && typed.IsString();
            const std::string text = has ? typed.GetString() : "";
            const int         open = OpenTab(panels);
            const auto        meant = TabSearch::TabMeant(text, TabSymbol());
            if (const int place = meant ? MeantTab(panels, *meant) : -1; place >= 0) {
                if (place != open) {
                    if (g_tabBefore < 0) {
                        g_tabBefore = open;
                    }
                    GoToTab(panels, place);
                }
            } else if (g_tabBefore >= 0) {
                GoToTab(panels, g_tabBefore);
                g_tabBefore = -1;
            }
            if (_end && meant) {
                TabPick::ClearSearch(panels);
            }
            if (_end) {
                g_tabBefore = -1;
            }
        }

    private:
        const bool _end;
    };

    std::atomic<int> g_searchTries{ 0 };  // frames left to find the open RaceMenu's search (0 = done / none open)

    // Each frame of RaceMenu, until done: the two checks above onto its list.
    void AddTabSearch()
    {
        if (g_searchTries.load() <= 0) {
            return;
        }
        auto         ui = RE::UI::GetSingleton();
        auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        auto         movie = menu ? menu->uiMovie : nullptr;
        RE::GFxValue panels, tabs, names, tabCheck, nameCheck;
        if (!movie || !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
            !panels.GetMember("_typeFilter", &tabs) || !tabs.IsObject() || !panels.GetMember("_nameFilter", &names) || !names.IsObject() ||
            !tabs.GetMember("_matcherFunc", &tabCheck) || tabCheck.IsUndefined() || !names.GetMember("isMatch", &nameCheck) || nameCheck.IsUndefined()) {
            if (--g_searchTries == 0) {
                logger::warn("RealMenu: RaceMenu's search not found - it finds sliders only, no tabs");
            }
            return;
        }
        g_searchTries = 0;
        // The search box filters while typing only when SkyUI's settings file says so, and the menu reads that file for a moment after it
        // opens: with a box clicked before that the list stayed as it was until the box was left. On from the start; the file's own values follow.
        RE::GFxValue box, typing;
        if (panels.GetMember("searchWidget", &box) && box.IsObject() && (!box.GetMember("_bEnableAutoupdate", &typing) || typing.IsUndefined())) {
            box.SetMember("_bEnableAutoupdate", true);
            box.SetMember("_updateDelay", 100.0);  // ms
        }
        if (tabs.HasMember(kOriginalEntryCheck)) {
            return;
        }
        const auto stand = [&](RE::GFxValue& a_filter, const char* a_member, const RE::GFxValue& a_original, bool a_names) {
            RE::GFxValue fn;
            auto         handler = RE::make_gptr<TabSearchCheck>(a_names);
            movie->CreateFunction(&fn, handler.get());
            a_filter.SetMember(kOriginalEntryCheck, a_original);
            a_filter.SetMember(a_member, fn);
        };
        stand(tabs, "_matcherFunc", tabCheck, false);
        stand(names, "isMatch", nameCheck, true);
        if (RE::GFxValue change; tabs.GetMember("changeFilterData", &change) && !change.IsUndefined()) {
            RE::GFxValue fn;
            auto         handler = RE::make_gptr<TabPick>();
            movie->CreateFunction(&fn, handler.get());
            tabs.SetMember(kOriginalChangeTab, change);
            tabs.SetMember("changeFilterData", fn);
        }
        g_tabBefore = -1;
        for (const bool end : { false, true }) {
            const char* const name = end ? "onSearchInputEnd" : "onSearchInputChange";
            RE::GFxValue      original, fn;
            if (panels.GetMember(name, &original) && !original.IsUndefined()) {
                auto handler = RE::make_gptr<SearchText>(end);
                movie->CreateFunction(&fn, handler.get());
                panels.SetMember(end ? kOriginalSearchEnd : kOriginalSearchChange, original);
                panels.SetMember(name, fn);
            }
        }
        const auto symbol = TabSymbol();
        logger::info("RealMenu: RaceMenu's search finds tabs by their name too ({})", symbol.empty() ? "no symbol to go to one" : symbol + " and the start of a name: goes there");
    }

    // UI thread: wraps RaceSexMenu's skse.SendModEvent with ModEventFilter (its movie is new every time the menu
    // opens), and CharGen.LoadPreset (0.4.58).
    void InstallModEventFilter()
    {
        MenuJustOpened();
        UnisexOpened();
        g_listFixTries = 300;
        g_searchTries = 300;
        auto         menu = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME);
        MenuHoldOpened(menu.get());
        auto         movie = menu ? menu->uiMovie.get() : nullptr;
        RE::GFxValue skse;
        if (!movie || !movie->GetVariable(&skse, "_global.skse") || !skse.IsObject()) {
            logger::warn("RealMenu: RaceSex Menu's _global.skse not found - colour events not filtered");
            return;
        }
        InstallLoadPresetFilter(movie);
        RE::GFxValue original;
        if (skse.HasMember(kOriginalModEvent) || !skse.GetMember("SendModEvent", &original) || original.IsUndefined()) {
            return;
        }
        RE::GFxValue fn;
        auto         handler = RE::make_gptr<ModEventFilter>();
        movie->CreateFunction(&fn, handler.get());
        skse.SetMember(kOriginalModEvent, original);
        skse.SetMember("SendModEvent", fn);
        logger::info("RealMenu: skse.SendModEvent wrapped ({})",
            g_active ? "colour events + player-only script sliders dropped" : "player's RaceMenu: only noted for RaceMenu Undo");
    }

    // Chain steps: ModEvent RSMDT_SendTargetActor(a_form) -> RaceMenuBase.OnReceiveTargetActor (RaceMenu's
    // Papyrus plugins then edit a_form).
    void AddTargetActorSteps(Papyrus::Chain& a_chain, RE::TESForm* a_form)
    {
        auto handle = std::make_shared<std::int32_t>(0);
        a_chain.Then([handle](Papyrus::Done a_done) {
            return Papyrus::CallStatic("ModEvent", "Create", [handle, a_done](const Papyrus::Variable& a_v) {
                *handle = a_v.IsInt() ? a_v.GetSInt() : 0;
                a_done(a_v);
            }, RE::BSFixedString("RSMDT_SendTargetActor"));
        });
        a_chain.Then([handle, a_form](Papyrus::Done a_done) {
            return *handle != 0 && Papyrus::CallStatic("ModEvent", "PushForm", a_done, *handle, a_form);
        });
        a_chain.Then([handle](Papyrus::Done a_done) {
            return *handle != 0 && Papyrus::CallStatic("ModEvent", "Send", a_done, *handle);
        });
    }

    RE::BSTSmartPointer<RE::BSScript::Object> RaceMenuScript()
    {
        RE::BSTSmartPointer<RE::BSScript::Object> object;
        auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        auto data = RE::TESDataHandler::GetSingleton();
        auto quest = data ? data->LookupForm<RE::TESQuest>(0x800, "RaceMenu.esp") : nullptr;
        if (!policy || !quest) {
            return object;
        }
        const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
        if (handle == policy->EmptyHandle()) {
            return object;
        }
        RE::BSSpinLockGuard lock(vm->attachedScriptsLock);
        const auto          it = vm->attachedScripts.find(handle);
        if (it == vm->attachedScripts.end()) {
            return object;
        }
        for (auto& script : it->second) {
            auto o = script.get();
            if (o && o->type && o->type->GetName() && _stricmp(o->type->GetName(), "RaceMenu") == 0) {
                object.reset(o);
                break;
            }
        }
        return object;
    }

    void GuardTintTypes(std::string_view a_moment)
    {
        auto object = RaceMenuScript();
        auto types = object ? object->GetVariable("_tintTypes") : nullptr;
        if (!types) {
            logger::warn("RealMenu: RaceMenu's _tintTypes not found ({}, script {}) - pale-face guard skipped", a_moment,
                object ? "found" : "NOT found");
            return;
        }
        const auto raw = static_cast<int>(types->GetType().GetRawType());
        if (types->GetType().GetRawType() != RE::BSScript::TypeInfo::RawType::kIntArray) {
            logger::warn("RealMenu: RaceMenu's _tintTypes has type {} (not int[]) ({}) - pale-face guard skipped", raw, a_moment);
            return;
        }
        auto array = types->GetArray();
        if (!array || array->empty()) {
            // None - LoadDefaults reads 0 from it on every load.
            // Why: the player's Makeup tab was empty after an NPC session until a preset load.
            // [0] alone left every other type 0, so RaceMenu's Makeup list (UpdateColors: type;;colour;;texture per layer)
            // showed nothing - now each entry is the type of the player's layer at that index, as RaceMenu's SaveTints writes it
            std::vector<std::int32_t> fresh(128, 0);
            std::size_t               filled = 0;
            if (auto list = PlayerTints()) {
                for (std::uint32_t i = 0; i < list->size() && i < fresh.size(); ++i) {
                    if (auto tint = (*list)[i]) {
                        fresh[i] = static_cast<std::int32_t>(tint->type);
                        ++filled;
                    }
                }
            }
            if (fresh[0] == 0) {
                fresh[0] = kSkinToneType;
            }
            RE::BSScript::PackValue(types, fresh);
            logger::info("RealMenu: RaceMenu's _tintTypes was {} - now int[128] from the player's {} layer types, [0] = {} ({})",
                array ? "empty" : "None", filled, fresh[0], a_moment);
            return;
        }
        auto&      first = (*array)[0];
        const auto value = first.IsInt() ? first.GetSInt() : -1;
        if (value != 0) {
            logger::info("RealMenu: RaceMenu's _tintTypes ok ({} entries, [0] = {}) ({})", array->size(), value, a_moment);
            return;
        }
        first.SetSInt(kSkinToneType);
        logger::info("RealMenu: RaceMenu's _tintTypes[0] was 0 - set to {} (Skin Tone) so the next load keeps its colour copy ({})",
            kSkinToneType, a_moment);
    }

    NameToClose::NameToClose(RE::Actor* a_actor)
    {
        const auto  base = a_actor ? a_actor->GetActorBase() : nullptr;
        const char* own = base ? base->GetFullName() : nullptr;
        if (!base) {
            return;
        }
        if (own && own[0]) {
            name = own;
            return;
        }
        nameless = base;
        const char* shown = a_actor->GetDisplayFullName();
        name = shown && shown[0] ? shown : "NPC";
    }

    NameToClose::~NameToClose()
    {
        if (const char* now = nameless ? nameless->GetFullName() : nullptr; now && now[0]) {
            nameless->fullName = "";
            nameless->RemoveChange(RE::TESNPC::ChangeFlags::kFullName);  // as its plugin has it: nothing for the save
            logger::info("RealMenu: {:08X} has no name - '{}' was only used to close the menu", nameless->GetFormID(), name);
        }
    }

    void LeaveEnhancerPanel()
    {
        static const bool installed = GetModuleHandleW(L"FUCK-RACE.dll") != nullptr;
        const auto        ui = installed ? RE::UI::GetSingleton() : nullptr;
        const auto        menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        RE::GFxValue      tabs, now;
        if (!menu || !menu->uiMovie || !menu->uiMovie->GetVariable(&tabs, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance.modeSelect") ||
            !tabs.IsObject() || !tabs.Invoke("getMode", &now, nullptr, 0) || !now.IsNumber() || now.GetNumber() != 1.0) {  // 1: Presets
            return;
        }
        const RE::GFxValue sliders(0.0);
        tabs.Invoke("setMode", nullptr, &sliders, 1);
        logger::info("RealMenu: RaceMenu is closing on its Presets tab - to the Sliders tab first (RaceMenu Enhancer's panel must fade before)");
    }

    bool SkipNameEntry(const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_count)
    {
        if (!g_active && a_method && std::strcmp(a_method, "ShowTextEntry") == 0 && a_count >= 1 && a_args[0].IsBool() && a_args[0].GetBool()) {
            SKSE::GetTaskInterface()->AddUITask([]() { LeaveEnhancerPanel(); });  // the player's name box: RaceMenu closes after it
        }
        static std::atomic<bool> skipping{ false };  // ShowTextEntry swallowed, its ShowTextEntryField follows at once
        if (!g_active || !a_method) {
            return false;
        }
        // The field call right after it would open the (virtual) keyboard text input with no box shown.
        if (std::strcmp(a_method, "ShowTextEntryField") == 0) {
            return skipping.load();
        }
        if (std::strcmp(a_method, "ShowTextEntry") != 0 || a_count < 1 || !a_args[0].IsBool() || !a_args[0].GetBool()) {
            return false;
        }
        skipping = true;
        // Next frame (not inside the game's own call). 0.4.95 sent ChangeName() = the box's Cancel: back to the menu,
        // stuck (user). The menu closes only on an accepted name (95A660 writes it to HER base - site 95A690 - and sets
        // the menu's done flag +0x1A1): so her own current name is sent - nothing changes.
        SKSE::GetTaskInterface()->AddTask([]() {
            skipping = false;
            auto        npc = SessionNpc();
            if (npc) {  // its baked head's shape with every edit, still in the menu
                const auto moved = ShapeSnapshot(npc.get());
                if (moved >= 0) {
                    logger::info("RealMenu: {} - baked head shape retaken at Done pressed ({} vertices moved since the last one)", npc->GetDisplayFullName(), moved);
                }
            }
            const NameToClose  close(npc.get());
            const std::string& name = close.name;
            auto         menu = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME);
            auto         movie = menu ? menu->uiMovie.get() : nullptr;
            RE::GFxValue delegate;
            if (name.empty() || !movie || !movie->GetVariable(&delegate, "_global.gfx.io.GameDelegate") || !delegate.IsObject()) {
                logger::warn("RealMenu: name box skip - no name / GameDelegate, the menu may not close");
                return;
            }
            LeaveEnhancerPanel();
            RE::GFxValue args[2];
            args[0] = "ChangeName";
            movie->CreateArray(&args[1]);
            args[1].PushBack(RE::GFxValue(name.c_str()));
            delegate.Invoke("call", nullptr, args, 2);
            logger::info("RealMenu: Done on an NPC - name box skipped, its own name '{}' kept", name);
        });
        return true;
    }

    void HornsAsAtOpen()
    {
        if (auto npc = SessionNpc()) {  // also while the session is being closed
            SkinHorns::Hide(npc->GetActorBase(), g_hornsAtOpen);
            PartColoursAsAtOpen(npc->GetActorBase());
        } else if (!g_active) {
            SKSE::GetTaskInterface()->AddTask([]() {
                PlayerHorns(g_hornsAtOpen);
                PartColoursAsAtOpen(RE::PlayerCharacter::GetSingleton()->GetActorBase());
            });
        }
    }
}
