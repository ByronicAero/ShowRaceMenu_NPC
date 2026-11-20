// Menu - draws the "ShowRaceMenu NPC" pages in SKSE Menu Framework. Logging (0.4.84): target row (crosshair / console
// pick), the button that opens the real RaceMenu on that NPC, Reset Lazy Follower / Reset NPC, and the Actors table
// (scan by cell / area, search; a row click picks the target). Hotkeys (was "Edit NPC"): the hotkeys. Same look as the
// user's other SMF mods: blue section headings, help text in solid tooltips. Drawing runs on SMF's render thread;
// actions are queued to the main thread (Edit, Logging).
// 0.4.91: Actors has tabs Scan / Modified (every Modified NPC, loaded or not); the last column stretches.
// 0.4.173: Logging page "Plugin status" - every warning / error logged since the game started (Status), e.g. a hook
// another mod took (that feature is off).

#include "Menu.h"

#include "Edit.h"
#include "Hotkey.h"
#include "Logging.h"
#include "RealMenu.h"
#include "Status.h"

using namespace ImGuiMCP;

namespace Menu
{
    namespace
    {
        constexpr ImVec4 kSectionBlue{ 0.40f, 0.70f, 1.00f, 1.0f };
        constexpr ImVec4 kValueBlue{ 0.55f, 0.85f, 1.00f, 1.0f };

        // Every tooltip: a solid background instead of the theme's see-through popup colour.
        void SolidTooltip(const char* a_text)
        {
            ImVec4 bg{ 0.10f, 0.10f, 0.10f, 1.0f };
            if (auto c = GetStyleColorVec4(ImGuiCol_PopupBg)) {
                bg = *c;
            }
            bg.w = 1.0f;
            PushStyleColor(ImGuiCol_PopupBg, bg);
            SetTooltip("%s", a_text);
            PopStyleColor();
        }

        // Blue section heading with a line under it.
        void Section(const char* a_title, bool a_first = false)
        {
            if (!a_first) {
                Spacing();
            }
            TextColored(kSectionBlue, "%s", a_title);
            Separator();
        }

        // Button with a tooltip; true when clicked.
        bool TipButton(const char* a_label, const char* a_tip)
        {
            const bool clicked = Button(a_label);
            if (IsItemHovered()) {
                SolidTooltip(a_tip);
            }
            return clicked;
        }

        // A Hotkeys row (0.4.36): label, the key button (click, then press a key; Esc cancels) and Clear.
        void HotkeyRow(const char* a_label, const char* a_tip, Hotkey::Key a_key)
        {
            const auto key = Hotkey::Get(a_key);
            const bool capturing = Hotkey::Capturing(a_key);
            AlignTextToFramePadding();
            Text("%s", a_label);
            if (IsItemHovered()) {
                SolidTooltip(a_tip);
            }
            SameLine(260.0f);
            const auto label = (capturing ? std::string("Press a key...") : Hotkey::Name(key)) + "###" + a_label;
            if (Button(label.c_str(), ImVec2{ 180.0f, 0.0f })) {
                if (capturing) {
                    Hotkey::CancelCapture();
                } else {
                    Hotkey::BeginCapture(a_key);
                }
            }
            if (IsItemHovered()) {
                SolidTooltip(a_tip);
            }
            SameLine();
            BeginDisabled(!key.IsSet() && !capturing);
            if (Button((std::string("Clear##") + a_label).c_str())) {
                Hotkey::CancelCapture();
                Hotkey::Set(a_key, {});
            }
            EndDisabled();
            if (key.IsSet() && IsItemHovered()) {
                SolidTooltip("No key");
            }
        }

        // Case-insensitive "contains" for the search box ("" matches everything).
        bool Contains(std::string_view a_text, std::string_view a_needle)
        {
            return a_needle.empty() || std::ranges::search(a_text, a_needle, [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            }).begin() != a_text.end();
        }

        int                  g_scanMode = 1;        // 0 By Cell, 1 By Scan Area (Logging::Mode)
        float                g_scanMeters = 30.0f;  // By Scan Area radius
        bool                 g_scannedOnce = false;
        bool                 g_modifiedOnce = false;
        std::array<char, 64> g_logSearch{};

        // Right-click menu of one Actors row (0.4.88, user): Reset Lazy Follower for a Lazy Follower, else Reset NPC.
        // Greyed out when she is not loaded, a session is open, or (not a Lazy Follower, 0.4.140) her look is not "Modified". 0.4.91: the lists are
        // scanned again by themselves 3 s later.
        void DrawRowMenu(const Logging::Row& a_row)
        {
            if (!BeginPopupContextItem("##rowmenu")) {
                return;
            }
            TextColored(kValueBlue, "%s", a_row.actor.c_str());
            Separator();
            const RE::FormID id = a_row.ref;
            const bool       lf = a_row.lf;
            // 0.4.140: a Lazy Follower can always be reset (her race can be wrong while her files are "LF Default")
            const bool       can = (lf || a_row.state == "Modified") && id != 0 && !RealMenu::Active();
            if (MenuItem(lf ? "Reset Lazy Follower" : "Reset NPC", nullptr, false, can)) {
                SKSE::GetTaskInterface()->AddTask([id, lf]() {
                    if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                        logger::info("Logging: right-click {} on {:08X}", lf ? "Reset Lazy Follower" : "Reset NPC", id);
                        lf ? RealMenu::RestoreErinSkin(actor) : RealMenu::ResetNpc(actor);
                    }
                });
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                if (id == 0) {
                    SolidTooltip("She is not loaded - go near her first.");
                } else {
                    SolidTooltip(lf ? "Puts her Skin Texture, RaceMenu preset and race back to before REAL RaceMenu first changed\n"
                                      "them, and reloads her."
                                    : "Gives her own look back (as her plugin has her) and rebuilds her where she\n"
                                      "stands. Body sliders and overlays are left alone.");
                }
            }
            EndPopup();
        }

        // The search box (shared by both tabs) and the "N of M" count; returns the rows that match it.
        std::vector<const Logging::Row*> SearchRows(const std::vector<Logging::Row>& a_rows)
        {
            SetNextItemWidth(340.0f);
            InputTextWithHint("##logsearch", "Search actor, race, ID, location...", g_logSearch.data(), g_logSearch.size());
            if (g_logSearch[0]) {
                SameLine();
                if (SmallButton("x##clearlog")) {
                    g_logSearch[0] = '\0';
                }
            }
            const std::string_view           needle = g_logSearch.data();
            std::vector<const Logging::Row*> shown;
            for (const auto& r : a_rows) {
                if (Contains(r.actor, needle) || Contains(r.sex, needle) || Contains(r.race, needle) || Contains(r.baseId, needle) ||
                    Contains(r.refId, needle) || Contains(r.location, needle) || Contains(r.state, needle)) {
                    shown.push_back(&r);
                }
            }
            SameLine();
            AlignTextToFramePadding();
            TextDisabled("%zu of %zu", shown.size(), a_rows.size());
            return shown;
        }

        // One actor table (both tabs). The last column stretches to the window's edge (0.4.91: before, the space after
        // the last fixed column looked like an extra empty column). a_empty: text when there are no rows at all.
        void DrawTable(const char* a_id, const std::vector<Logging::Row>& a_rows, const std::vector<const Logging::Row*>& a_shown,
            const char* a_empty)
        {
            auto             target = Edit::Target();
            const RE::FormID picked = target ? target->GetFormID() : 0;
            const float      height = GetTextLineHeightWithSpacing() * 15.0f;
            const auto       flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                               ImGuiTableFlags_SizingFixedFit;
            if (!BeginTable(a_id, 7, flags, ImVec2{ 0.0f, height })) {
                return;
            }
            TableSetupScrollFreeze(0, 1);
            TableSetupColumn("Actor", ImGuiTableColumnFlags_WidthFixed, 200.0f);
            TableSetupColumn("Sex", ImGuiTableColumnFlags_WidthFixed, 60.0f);
            TableSetupColumn("Race", ImGuiTableColumnFlags_WidthFixed, 150.0f);
            TableSetupColumn("Base Form ID", ImGuiTableColumnFlags_WidthFixed, 95.0f);
            TableSetupColumn("Ref Form ID", ImGuiTableColumnFlags_WidthFixed, 95.0f);
            TableSetupColumn("Location", ImGuiTableColumnFlags_WidthFixed, 180.0f);
            TableSetupColumn("Modified", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            TableHeadersRow();
            for (auto* r : a_shown) {
                PushID((r->baseId + r->refId).c_str());
                TableNextRow();
                TableNextColumn();
                if (Selectable(r->actor.c_str(), r->ref != 0 && r->ref == picked, ImGuiSelectableFlags_SpanAllColumns) && r->ref != 0) {
                    const RE::FormID id = r->ref;
                    SKSE::GetTaskInterface()->AddTask([id]() {
                        if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                            Edit::SetTargetNow(actor, "Logging");
                        }
                    });
                }
                if (IsItemHovered()) {
                    SolidTooltip(r->ref != 0 ? "Click: make this actor the target (Target / RaceMenu above).\n"
                                               "Right-click: reset her look."
                                             : "Not loaded: go near her to pick or reset her.");
                }
                DrawRowMenu(*r);
                TableNextColumn();
                TextUnformatted(r->sex.c_str());
                TableNextColumn();
                TextUnformatted(r->race.c_str());
                TableNextColumn();
                TextUnformatted(r->baseId.c_str());
                TableNextColumn();
                TextUnformatted(r->refId.c_str());
                TableNextColumn();
                TextUnformatted(r->location.c_str());
                TableNextColumn();
                if (r->state == "Modified") {
                    TextColored(kValueBlue, "%s", r->state.c_str());
                } else {
                    TextUnformatted(r->state.c_str());
                }
                if (IsItemHovered()) {
                    SolidTooltip("Modified: this mod changed her look (a Lazy Follower: her preset was saved over;\n"
                                 "any other NPC: her head data differs from her plugin's).\n"
                                 "LF Default: a Lazy Follower with her preset as Lazy Followers made it.\n"
                                 "Default: as her plugin has her. ?: not known (an NPC made while playing).");
                }
                PopID();
            }
            if (a_shown.empty()) {
                TableNextRow();
                TableNextColumn();
                if (a_rows.empty()) {
                    TextDisabled("%s", a_empty);
                } else {
                    TextDisabled("No match for \"%s\"", g_logSearch.data());
                }
            }
            EndTable();
        }

        // Actors > Scan tab (0.4.84; table like Lazy Followers NG's Nearby Actors): scan mode, Scan, search, the table.
        // 0.4.91: also scanned by itself after a load, on entering a cell and after a reset / session.
        void DrawScanTab()
        {
            RadioButton("By Cell", &g_scanMode, 0);
            if (IsItemHovered()) {
                SolidTooltip("Every actor in the cell you are in (outdoors: the one cell of the world you stand in).");
            }
            SameLine();
            RadioButton("By Scan Area", &g_scanMode, 1);
            if (IsItemHovered()) {
                SolidTooltip("Loaded actors within the radius around you.");
            }
            if (g_scanMode == 1) {
                SameLine();
                SetNextItemWidth(180.0f);
                SliderFloat("##radius", &g_scanMeters, 1.0f, 200.0f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                if (IsItemHovered()) {
                    SolidTooltip("How far around you By Scan Area looks.");
                }
            }
            const auto mode = g_scanMode == 0 ? Logging::Mode::kCell : Logging::Mode::kArea;
            const bool scanning = Logging::Scanning();
            SameLine();
            BeginDisabled(scanning);
            if (TipButton(scanning ? "Scanning..." : "Scan",
                    "Scans now. Also done by itself after loading a save, on entering a cell and after a reset.")) {
                Logging::Scan(mode, g_scanMeters);
            }
            EndDisabled();
            if (!g_scannedOnce) {
                g_scannedOnce = true;
                Logging::Scan(mode, g_scanMeters);
            }
            const auto rows = Logging::Rows();
            const auto shown = SearchRows(rows);
            DrawTable("##actors", rows, shown, scanning ? "Scanning..." : "No actors found - press Scan.");
        }

        // Actors > Modified tab (0.4.91, user): every Modified NPC in the game, loaded or not (made after a load, a
        // reset, a session, or Refresh - not every frame).
        void DrawModifiedTab()
        {
            const bool scanning = Logging::ScanningModified();
            BeginDisabled(scanning);
            if (TipButton(scanning ? "Looking..." : "Refresh",
                    "Lists every NPC whose look this mod changed, wherever she is. Also done by itself after loading\n"
                    "a save, after a reset and after closing RaceMenu on an NPC.")) {
                Logging::ScanModified();
            }
            EndDisabled();
            if (!g_modifiedOnce) {
                g_modifiedOnce = true;
                Logging::ScanModified();
            }
            const auto rows = Logging::ModifiedRows();
            const auto shown = SearchRows(rows);
            DrawTable("##modified", rows, shown, scanning ? "Looking..." : "No Modified NPCs.");
        }

        // Logging page, Actors (0.4.84; 0.4.91 tabs Scan / Modified). A click on a row makes that actor the target.
        void DrawActors()
        {
            Section("Actors");
            if (!BeginTabBar("##actortabs")) {
                return;
            }
            if (BeginTabItem("Scan")) {
                DrawScanTab();
                EndTabItem();
            }
            if (BeginTabItem("Modified")) {
                DrawModifiedTab();
                EndTabItem();
            }
            EndTabBar();
        }

        // The Logging page (0.4.84): Target, RaceMenu, Actors.
        // 0.4.173 (user: show which parts are switched off): plugin + game version and every warning / error logged since
        // the game started (Status) - a hook another mod took, a skee / RaceMenu part not found (that feature is off).
        void DrawStatus()
        {
            Section("Plugin status");
            const auto ver = REL::Module::get().version();
            Text("ShowRaceMenu NPC %s - Skyrim %u.%u.%u", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string().c_str(), ver.major(),
                ver.minor(), ver.patch());
            // 0.4.173: the mods this plugin has its own handling for (green = installed, grey = not: that part does nothing)
            if (TreeNode("##statusmods", "Mods it works with")) {
                for (const auto& mod : Status::Mods()) {
                    if (mod.found) {
                        TextColored(ImVec4{ 0.45f, 0.85f, 0.45f, 1.0f }, "%s", mod.name);
                    } else {
                        TextDisabled("%s (not installed)", mod.name);
                    }
                    if (IsItemHovered()) {
                        SolidTooltip(mod.what);
                    }
                }
                TreePop();
            }
            const auto rows = Status::Rows();
            if (rows.empty()) {
                TextColored(ImVec4{ 0.45f, 0.85f, 0.45f, 1.0f }, "Everything on - no warnings since the game started.");
                return;
            }
            const auto errors = std::ranges::count_if(rows, [](const Status::Row& r) { return r.error; });
            TextColored(ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f }, "%zu warning(s), %zu error(s) since the game started - details in SKSE\ShowRaceMenuNPC.log",
                rows.size() - static_cast<std::size_t>(errors), static_cast<std::size_t>(errors));
            if (IsItemHovered()) {
                SolidTooltip("A line saying 'not hooked' / 'not found' / 'not as expected' means that part of the mod is off\n"
                             "(another mod changed the same game code, or a RaceMenu / game version this build doesn't know).\n"
                             "Include ShowRaceMenuNPC.log when you report it.");
            }
            if (TreeNode("##statusrows", "Show them")) {
                for (const auto& row : rows) {
                    const ImVec4 colour = row.error ? ImVec4{ 1.0f, 0.45f, 0.45f, 1.0f } : ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f };
                    PushStyleColor(ImGuiCol_Text, colour);
                    TextWrapped("%s %s%s", row.firstTime.c_str(), row.text.c_str(), row.count > 1 ? std::format(" (x{})", row.count).c_str() : "");
                    PopStyleColor();
                }
                TreePop();
            }
        }

        void __stdcall RenderLogging()
        {
            Logging::PageShown();  // 0.4.146: automatic scans from now on
            const std::string target = Edit::TargetText();

            Section("Target", true);
            if (target.empty()) {
                TextDisabled("No NPC picked");
            } else {
                TextColored(kValueBlue, "%s", target.c_str());
            }
            if (TipButton("Crosshair target", "The NPC you were looking at when you opened this menu.\n"
                                              "Her REAL RaceMenu opens when you close this menu.")) {
                Edit::UseCrosshair();
            }
            SameLine();
            if (TipButton("Console selection", "The NPC selected in the console (click it with the console open).\n"
                                               "Her REAL RaceMenu opens when you close this menu.")) {
                Edit::UseConsole();
            }

            Section("RaceMenu");
            BeginDisabled(target.empty() || Edit::OpenPending());
            if (TipButton("Open REAL RaceMenu on NPC (test)",
                    "Prototype (0.4.173): opens the game's own RaceMenu with its player reads pointed at the NPC.\n"
                    "Save your game first. Colour pickers are ignored for now.\n"
                    "It opens when you close this menu.")) {
                Edit::RequestOpen();
            }
            if (TipButton("Reset Lazy Follower",
                    "For a Lazy Followers follower: puts her Skin Texture (Lazy Followers Erin preset) and her RaceMenu preset\n"
                    "(colours, makeup, paint, body, head parts...) back to before REAL RaceMenu first saved them, and reloads her.")) {
                SKSE::GetTaskInterface()->AddTask([]() { RealMenu::RestoreErinSkin(Edit::Target()); });
            }
            SameLine();
            if (TipButton("Reset NPC",
                    "For any other NPC: gives her own look back (head parts, face, hair colour, weight, skin colour as her\n"
                    "plugin has them) and rebuilds her where she stands. Body sliders and overlays are left alone.")) {
                SKSE::GetTaskInterface()->AddTask([]() { RealMenu::ResetNpc(Edit::Target()); });
            }
            EndDisabled();
            if (Edit::OpenPending()) {
                TextColored(kValueBlue, "Opens when you close this menu.");
            }

            DrawStatus();  // 0.4.173
            DrawActors();
        }

        // The Hotkeys page (was "Edit NPC"; 0.4.84 Target / RaceMenu moved to Logging).
        void __stdcall RenderHotkeys()
        {
            Section("Hotkeys", true);
            HotkeyRow("Show RaceMenu", "Opens RaceMenu on yourself (like the console's showracemenu).", Hotkey::Key::kPlayerMenu);
            HotkeyRow("Show RaceMenu on NPC",
                "Opens the REAL RaceMenu on the NPC under the crosshair (nothing happens if there is none).", Hotkey::Key::kNpcMenu);
            HotkeyRow("Reset Lazy Follower",
                "Reset Lazy Follower (Logging page button) for the NPC under the crosshair (nothing happens if there is none).",
                Hotkey::Key::kRestore);
            HotkeyRow("Reset NPC",
                "Reset NPC (Logging page button) for the NPC under the crosshair (nothing happens if there is none).",
                Hotkey::Key::kResetNpc);
            HotkeyRow("RaceMenu Reset Look",
                "Only while RaceMenu is open (yours or on an NPC): the look for the race you / she are on goes back to how it was when the menu opened on that race (or first got to it) - undoes a wrong preset. Other races keep their changes.",
                Hotkey::Key::kRaceReset);
            HotkeyRow("RaceMenu Leave",
                "Only while RaceMenu is open (yours or on an NPC): sex and race go back to the ones the menu opened on, the look to how it was then, and the menu closes (like Done, no name box). Takes a few seconds - don't press anything meanwhile.",
                Hotkey::Key::kLeaveUndo);
            TextDisabled("Click a key button, then press a key (Ctrl / Shift / Alt count). Esc cancels.");

            Section("Test build");
            TextWrapped("0.4.173 prototype: \"Open REAL RaceMenu on NPC (test)\" opens the game's own RaceMenu redirected to the NPC (face sliders and Weight move her live without a rebuild, RaceMenu's extra sliders, the Enhancer camera and Enhancer's idle buttons too - her own idle keeps playing; her head follows the cursor with neck and upper spine; an Erin follower's Skin Texture is saved into her Lazy Followers Erin preset on close, a Lazy Followers follower's colours (Skin Tone, makeup) into her RaceMenu preset) - save first. Hair Positioner's Positioning tab edits the NPC too with the Hair Positioner patch installed (load it after Hair Positioner). Colour pickers and player-only script sliders are ignored there for now. "
                        "Everything is written to SKSE\\ShowRaceMenuNPC.log.");
        }

        // SKSE Menu Framework window opened / closed: a pending open runs once it is closed.
        void __stdcall OnFrameworkEvent(SKSEMenuFramework::Model::EventType a_type)
        {
            if (a_type == SKSEMenuFramework::Model::EventType::kCloseMenu) {
                Edit::OnFrameworkClosed();
            }
        }
    }

    void Register()
    {
        if (!SKSEMenuFramework::IsInstalled()) {
            logger::warn("SKSE Menu Framework is not installed - no menu page");
            return;
        }
        SKSEMenuFramework::SetSection("ShowRaceMenu NPC");
        SKSEMenuFramework::AddSectionItem("Logging", RenderLogging);  // 0.4.84: Logging first, Hotkeys (was Edit NPC) below
        SKSEMenuFramework::AddSectionItem("Hotkeys", RenderHotkeys);
        static auto* event = new SKSEMenuFramework::Model::Event(OnFrameworkEvent, 0.0f);
        (void)event;
        logger::info("Registered with SKSE Menu Framework {:.2f}", SKSEMenuFramework::GetMenuFrameworkVersion());
    }
}
