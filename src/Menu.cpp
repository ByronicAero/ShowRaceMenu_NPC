// Menu - draws the "ShowRaceMenu NPC" pages in SKSE Menu Framework. Logging (0.4.84): target row (crosshair / console
// pick), the button that opens the real RaceMenu on that NPC, Reset Lazy Follower / Reset NPC, and the Actors table
// (scan by cell / area, search; a row click picks the target). Hotkeys (was "Edit NPC"): the hotkeys. Same look as the
// user's other SMF mods: blue section headings, help text in solid tooltips. Drawing runs on SMF's render thread;
// actions are queued to the main thread (Edit, Logging).
// 0.4.91: Actors has tabs Scan / Modified (every Modified NPC, loaded or not); the last column stretches.
// 0.4.173: Logging page "Plugin status" - every warning / error logged since the game started (Status), e.g. a hook
// another mod took (that feature is off).
// 0.4.212 (user): Target name green, "Crosshair Target" / "Console Selection"; RaceMenu: "Open RaceMenu" (the
// player's) + "Open RaceMenu on NPC"; Actors: Scan row like Actor Control (radius bar, Scan nearby NPCs, Reset),
// tab Find (every actor the game holds), column "State", rows multi-select (Ctrl / Shift + click) and right-click
// Teleport to Me / Teleport to Actor in every tab; Hotkeys: the "Test build" section is gone.
// 0.4.226 (user): Actors right-click "Open RaceMenu" (the row becomes the target, opens when the window closes).
// 0.4.227 (user): "Open RaceMenu (N)" queues several, "Stop RaceMenu Queue"; "Confirm boxes" -> "Options" + "Keep Modified
// NPC into a New Save".
// 0.4.213: the teleports moved to Teleport.cpp (Lazy Followers NG's summon).
// 0.4.217 (user): column "Relations" (rank with the player) next to Race; the pages in their own window (Open Window
// hotkey, like Lazy Followers NG: AddWindow, Esc / X close it, a pending RaceMenu open closes it and runs).
// 0.4.273 (user): right-click menus not see-through; Actors filters Sex / Race / Relations / Location / Mod (replace
// the plugin drop-down); column Mod; columns shown / hidden and moved (header right-click menu, header drag), saved.

#include "Menu.h"

#include "Edit.h"
#include "Hotkey.h"
#include "Logging.h"
#include "RealMenu.h"
#include "Status.h"
#include "Teleport.h"

#include <charconv>
#include <set>

using namespace ImGuiMCP;

namespace Menu
{
    namespace
    {
        constexpr ImVec4 kSectionBlue{ 0.40f, 0.70f, 1.00f, 1.0f };
        constexpr ImVec4 kValueBlue{ 0.55f, 0.85f, 1.00f, 1.0f };
        constexpr ImVec4 kGreen{ 0.45f, 0.85f, 0.45f, 1.0f };
        constexpr float  kDefaultMeters = 20.0f;  // 0.4.212: Scan radius default (Reset)
        constexpr float  kResetWidth = 60.0f;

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

        // 0.4.273 (user): right-click menus with a solid background (the theme's popup colour is see-through).
        bool BeginSolidPopup(const char* a_id, bool a_contextItem)
        {
            ImVec4 bg{ 0.10f, 0.10f, 0.10f, 1.0f };
            if (auto c = GetStyleColorVec4(ImGuiCol_PopupBg)) {
                bg = *c;
            }
            bg.w = 1.0f;
            PushStyleColor(ImGuiCol_PopupBg, bg);
            const bool open = a_contextItem ? BeginPopupContextItem(a_id) : BeginPopup(a_id);
            PopStyleColor();
            return open;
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

        // Puts the next item on the same line if a_width still fits there, else on a new line (narrow windows).
        void NextToWidth(float a_width)
        {
            SameLine();
            if (GetContentRegionAvail().x < a_width) {
                NewLine();
            }
        }

        // NextToWidth for a button with this label.
        void NextTo(const char* a_label)
        {
            const auto style = GetStyle();
            NextToWidth(CalcTextSize(a_label, nullptr, true).x + (style ? style->FramePadding.x * 2.0f : 8.0f));
        }

        // 0.4.180: an on / off option as a checkbox with a tooltip (saved at once).
        void OptionBox(const char* a_label, const char* a_tip, Hotkey::Option a_option)
        {
            bool on = Hotkey::GetOption(a_option);
            if (Checkbox(a_label, &on)) {
                Hotkey::SetOption(a_option, on);
            }
            if (IsItemHovered()) {
                SolidTooltip(a_tip);
            }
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

        float                 g_scanMeters = kDefaultMeters;  // Scan radius (0.4.212: By Cell is gone, user)
        bool                  g_scannedOnce = false;
        bool                  g_modifiedOnce = false;
        bool                  g_allOnce = false;  // 0.4.212: Find
        std::array<char, 64>  g_logSearch{};
        std::set<std::string> g_selected;  // 0.4.212: selected rows (RowKey), shared by the tabs
        std::string           g_anchor;    // the last clicked row (Shift + click range)

        // A row's key for the selection: the same actor has the same key in every tab.
        std::string RowKey(const Logging::Row& a_row)
        {
            return a_row.baseId + "|" + a_row.refId;
        }

        // Right-click menu of one Actors row (0.4.88, user): Reset NPC (0.4.177: one reset - a Lazy Follower gets the Lazy
        // Followers reset, any other NPC her plugin look; RestoreErinSkin picks).
        // Greyed out when she is not loaded, a session is open, or (not a Lazy Follower, 0.4.140) her look is not "Modified". 0.4.91: the lists are
        // scanned again by themselves 3 s later.
        // 0.4.212 (user): Teleport to Me (every selected row of this list) / Teleport to Actor (the right-clicked one).
        void DrawRowMenu(const Logging::Row& a_row, const std::vector<Logging::Row>& a_rows)
        {
            if (!BeginSolidPopup("##rowmenu", true)) {  // 0.4.273 (user): not see-through
                return;
            }
            std::vector<RE::FormID> refs;
            std::size_t             count = 0;
            for (const auto& r : a_rows) {
                if (g_selected.contains(RowKey(r))) {
                    ++count;
                    if (r.ref != 0) {
                        refs.push_back(r.ref);
                    }
                }
            }
            if (count > 1) {
                TextColored(kValueBlue, "%zu actors selected", count);
            } else {
                TextColored(kValueBlue, "%s", a_row.actor.c_str());
            }
            Separator();
            // 0.4.226 (user): Open RaceMenu on the right-clicked actor - she becomes the target, RaceMenu opens on her
            // when this window closes (like the Target section's "Open RaceMenu on NPC")
            // 0.4.227 (user): several selected -> "Open RaceMenu (N)": the loaded ones open one after the other (Edit queue)
            std::vector<RE::FormID> openIds;
            if (count > 1) {
                for (const auto& r : a_rows) {
                    if (g_selected.contains(RowKey(r)) && r.ref != 0 && r.ref != 0x14 && r.loaded) {
                        openIds.push_back(r.ref);
                    }
                }
            } else if (a_row.ref != 0 && a_row.ref != 0x14 && a_row.loaded) {
                openIds.push_back(a_row.ref);
            }
            // 0.4.272 (user: 'add back that function we had before' = 0.4.263's): one actor that is not loaded but placed
            // in the world is brought to you, edited, and sent back when RaceMenu closes (RaceMenu needs her 3D)
            const bool notNear = count <= 1 && openIds.empty() && a_row.ref != 0 && a_row.ref != 0x14 && !a_row.loaded;
            const bool canOpen = (!openIds.empty() || notNear) && !RealMenu::Active() && !Edit::OpenPending();
            const auto openLabel = count > 1 ? std::format("Open RaceMenu ({})", openIds.size()) :
                                   notNear   ? std::string("Open RaceMenu (brings her here)") :
                                               std::string("Open RaceMenu");
            if (MenuItem(openLabel.c_str(), nullptr, false, canOpen)) {
                if (notNear) {
                    SKSE::GetTaskInterface()->AddTask([ref = a_row.ref]() { Edit::RequestOpenFar(ref); });
                } else {
                    SKSE::GetTaskInterface()->AddTask([openIds]() { Edit::RequestOpenQueue(openIds); });
                }
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip(notNear && !RealMenu::Active() && !Edit::OpenPending()
                                 ? "She is not near you: when this window closes she is brought to you (Teleport to Me), RaceMenu\n"
                                   "opens on her, and after Done / Leave she is sent back where she was. Save your game first."
                             : openIds.empty() && !notNear ? (count > 1 ? "None of them is loaded - go near them first, or open them one at a time."
                                                               : "The game holds no reference of her (not placed in the world) - can't bring her here.")
                             : RealMenu::Active() ? "RaceMenu is already open on an NPC."
                             : Edit::OpenPending() ? "A RaceMenu already opens when you close this menu."
                             : openIds.size() > 1 ? "Opens the game's own RaceMenu on each selected actor that is loaded, one after the other:\n"
                                                    "the next one opens about 2 s after you leave RaceMenu on the one before.\n"
                                                    "Open this window between them to stop the queue (RaceMenu section). Save your game first."
                                                  : "Makes her the target and opens the game's own RaceMenu on her.\n"
                                                    "Save your game first. It opens when you close this menu.");
            }
            Separator();
            const auto here = refs.size() > 1 ? std::format("Teleport to Me ({})", refs.size()) : std::string("Teleport to Me");
            if (MenuItem(here.c_str(), nullptr, false, !refs.empty())) {
                Teleport::ToPlayer(refs);
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip(refs.empty() ? "The game holds no reference of her (not placed in the world) - can't teleport."
                                          : "Brings the selected actor(s) to you.");
            }
            // 0.4.214 (user): Send Back - where they stood before Teleport to Me (else their own editor location)
            const auto back = refs.size() > 1 ? std::format("Send Back ({})", refs.size()) : std::string("Send Back");
            if (MenuItem(back.c_str(), nullptr, false, !refs.empty())) {
                Teleport::SendBack(refs);
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const bool kept = std::ranges::all_of(refs, [](RE::FormID id) { return Teleport::HasSpot(id); });
                SolidTooltip(refs.empty() ? "The game holds no reference of her (not placed in the world) - can't teleport."
                             : kept       ? "Sends the selected actor(s) back where they stood before Teleport to Me."
                                          : "Sends the selected actor(s) back where they stood before Teleport to Me.\n"
                                            "One not brought here with Teleport to Me since the game started goes to her own\n"
                                            "place (where her plugin put her).");
            }
            const auto to = std::format("Teleport to {}", count > 1 ? a_row.actor : std::string("Actor"));
            if (MenuItem(to.c_str(), nullptr, false, a_row.ref != 0)) {
                Teleport::PlayerTo(a_row.ref);
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip(a_row.ref == 0 ? "The game holds no reference of her (not placed in the world) - can't teleport."
                                            : "Takes you to the actor you right-clicked.");
            }
            Separator();
            const RE::FormID id = a_row.ref;
            const bool       lf = a_row.lf;
            // 0.4.140: a Lazy Follower can always be reset (her race can be wrong while her files are "LF Default")
            // 0.4.272 (user 2026-12-03: reset without spawning her): a not-loaded NPC is reset where she is - her saved look
            // (files, record, skee data) goes back now and shows the next time her 3D loads
            const bool       can = (lf || a_row.state == "Modified") && id != 0 && !RealMenu::Active();
            if (MenuItem("Reset NPC", nullptr, false, can)) {
                SKSE::GetTaskInterface()->AddTask([id, lf]() {
                    auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                    if (!actor) {
                        logger::info("Logging: right-click Reset NPC on {:08X} - the game holds no actor for it now (cell not in memory)", id);
                        RE::DebugNotification("ShowRaceMenu NPC: it is not in memory now - go near it first");
                        return;
                    }
                    logger::info("Logging: right-click Reset NPC on {:08X} ({}{})", id, lf ? "Lazy Follower" : "NPC",
                        actor->Is3DLoaded() ? "" : ", not loaded - reset without spawning");
                    RealMenu::RestoreErinSkin(actor);
                });
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                if (id == 0) {
                    SolidTooltip("The game holds no reference of her (not placed in the world) - can't reset her here.");
                } else if (!a_row.loaded) {
                    SolidTooltip("She is not near you: she is reset where she is (not brought here). Her look shows\n"
                                 "the next time she loads (when you meet her).");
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
        // 0.4.221 (user: like Lazy Followers NG's drop-downs): a drop-down with a fully opaque list.
        bool BeginSolidCombo(const char* a_id, const char* a_preview, float a_width, ImGuiComboFlags a_flags)
        {
            ImVec4 bg{ 0.10f, 0.10f, 0.10f, 1.0f };
            if (auto c = GetStyleColorVec4(ImGuiCol_PopupBg)) {
                bg = *c;
            }
            bg.w = 1.0f;
            PushStyleColor(ImGuiCol_PopupBg, bg);
            SetNextItemWidth(a_width);
            const bool open = BeginCombo(a_id, a_preview, a_flags);
            PopStyleColor();
            return open;
        }

        // 0.4.273 (user 2026-12-03): the Actors table's columns - Mod (her plugin) added right of State; the user hides
        // columns (right-click a header: checkboxes) and moves them (drag a header, or the arrows in that menu). Actor
        // stays first and shown (the row is picked / right-clicked there). Kept in the settings file ("ui" actorColumns).
        enum Column : int
        {
            kColActor,
            kColSex,
            kColRace,
            kColRelations,
            kColBaseId,
            kColRefId,
            kColLocation,
            kColState,
            kColMod,
            kColCount
        };
        struct ColumnDef
        {
            const char* name;
            float       width;
        };
        constexpr ColumnDef kColumns[kColCount] = { { "Actor", 200.0f }, { "Sex", 60.0f }, { "Race", 150.0f }, { "Relations", 95.0f },
            { "Base Form ID", 95.0f }, { "Ref Form ID", 95.0f }, { "Location", 180.0f }, { "State", 90.0f }, { "Mod", 200.0f } };
        std::vector<int>                  g_colOrder;  // every column, in display order (empty = not read yet)
        std::array<bool, kColCount>       g_colShown{};
        ImGuiID                           g_colMenuId = 0;

        // Every column in the default order, all shown.
        void DefaultColumns()
        {
            g_colOrder.clear();
            for (int i = 0; i < kColCount; ++i) {
                g_colOrder.push_back(i);
                g_colShown[static_cast<std::size_t>(i)] = true;
            }
        }

        // Writes the column order / shown state: "id:shown,id:shown,..." (e.g. "0:1,2:1,1:0,...").
        void SaveColumns()
        {
            std::string text;
            for (const int id : g_colOrder) {
                text += std::format("{}{}:{}", text.empty() ? "" : ",", id, g_colShown[static_cast<std::size_t>(id)] ? 1 : 0);
            }
            Hotkey::SetText("actorColumns", text);
        }

        // Reads the column settings once (a bad / old text = the default; a column missing from it is added at the end).
        void LoadColumns()
        {
            if (!g_colOrder.empty()) {
                return;
            }
            DefaultColumns();
            const auto text = Hotkey::GetText("actorColumns");
            if (text.empty()) {
                return;
            }
            std::vector<int>            order;
            std::array<bool, kColCount> shown{};
            std::size_t                 pos = 0;
            while (pos < text.size()) {
                const auto end = std::min(text.find(',', pos), text.size());
                const auto part = text.substr(pos, end - pos);
                pos = end + 1;
                const auto colon = part.find(':');
                int        id = -1;
                std::from_chars(part.data(), part.data() + (colon == std::string::npos ? part.size() : colon), id);
                if (id < 0 || id >= kColCount || std::ranges::find(order, id) != order.end()) {
                    continue;
                }
                order.push_back(id);
                shown[static_cast<std::size_t>(id)] = colon == std::string::npos || part.substr(colon + 1) != "0";
            }
            for (int i = 0; i < kColCount; ++i) {
                if (std::ranges::find(order, i) == order.end()) {
                    order.push_back(i);
                    shown[static_cast<std::size_t>(i)] = true;
                }
            }
            std::erase(order, static_cast<int>(kColActor));  // Actor: first, always shown
            order.insert(order.begin(), kColActor);
            shown[kColActor] = true;
            g_colOrder = order;
            g_colShown = shown;
        }

        // Moves column a_from to the place of column a_to (Actor stays first).
        void MoveColumn(int a_from, int a_to)
        {
            if (a_from == a_to || a_from == kColActor || a_to == kColActor) {
                return;
            }
            const auto to = std::ranges::find(g_colOrder, a_to) - g_colOrder.begin();
            std::erase(g_colOrder, a_from);
            g_colOrder.insert(g_colOrder.begin() + std::min<std::ptrdiff_t>(to, static_cast<std::ptrdiff_t>(g_colOrder.size())), a_from);
            SaveColumns();
        }

        // The shown columns in display order.
        std::vector<int> ShownColumns()
        {
            std::vector<int> out;
            for (const int id : g_colOrder) {
                if (g_colShown[static_cast<std::size_t>(id)]) {
                    out.push_back(id);
                }
            }
            return out;
        }

        // The column menu (right-click on a header): a checkbox per column, Reset.
        void DrawColumnMenu()
        {
            if (!BeginSolidPopup("##actorcolumns", false)) {
                return;
            }
            TextColored(kSectionBlue, "Columns");
            Separator();
            for (std::size_t i = 0; i < g_colOrder.size(); ++i) {
                const int id = g_colOrder[i];
                PushID(id);
                bool shown = g_colShown[static_cast<std::size_t>(id)];
                BeginDisabled(id == kColActor);
                if (Checkbox("##shown", &shown)) {
                    g_colShown[static_cast<std::size_t>(id)] = shown;
                    SaveColumns();
                }
                EndDisabled();
                SameLine();  // 0.4.274 (user): no up / down arrows - columns move by dragging their header
                AlignTextToFramePadding();
                TextUnformatted(kColumns[id].name);
                if (id == kColActor && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    SolidTooltip("Always shown and first: click / right-click a row here.");
                }
                PopID();
            }
            Separator();
            if (Button("Reset columns")) {
                DefaultColumns();
                SaveColumns();
            }
            if (IsItemHovered()) {
                SolidTooltip("Every column shown, in the first order.");
            }
            TextDisabled("Tip: drag a column header to move it.");
            EndPopup();
        }

        // 0.4.273 (user): filters of the Actors tabs (per tab: Scan, Find, Modified) - Sex, Race, Relations, Location, Mod
        // ("" = All). Mod replaces the 0.4.219 plugin drop-down.
        enum Filter : int
        {
            kFilterSex,
            kFilterRace,
            kFilterRelations,
            kFilterLocation,
            kFilterMod,
            kFilterCount
        };
        constexpr const char* kFilterNames[kFilterCount] = { "Sex", "Race", "Relations", "Location", "Mod" };
        constexpr float       kFilterWidths[kFilterCount] = { 120.0f, 180.0f, 150.0f, 200.0f, 240.0f };
        std::array<std::array<std::string, kFilterCount>, 3> g_filters;

        // A row's value for filter a_filter.
        const std::string& FilterValue(const Logging::Row& a_row, int a_filter)
        {
            switch (a_filter) {
            case kFilterSex:
                return a_row.sex;
            case kFilterRace:
                return a_row.race;
            case kFilterRelations:
                return a_row.relation;
            case kFilterLocation:
                return a_row.location;
            default:
                return a_row.plugin;
            }
        }

        // One filter drop-down (0.4.221's searchable list: search box at the top, focus in it, scrolls after 8 entries):
        // "All" + every value its tab's rows have (sorted).
        void FilterCombo(const std::vector<Logging::Row>& a_rows, int a_tab, int a_filter)
        {
            constexpr int kComboRows = 8;
            auto&         pick = g_filters[static_cast<std::size_t>(a_tab)][static_cast<std::size_t>(a_filter)];
            const auto    preview = std::format("{}: {}", kFilterNames[a_filter], pick.empty() ? "All" : pick);
            PushID(a_filter);
            if (!BeginSolidCombo("##filter", preview.c_str(), kFilterWidths[a_filter], ImGuiComboFlags_HeightLargest)) {
                if (IsItemHovered()) {
                    SolidTooltip(a_filter == kFilterMod ? "Only the actors of one mod: the plugin that has her NPC record (a leveled NPC made while\n"
                                                          "playing: the plugin that placed her). All = every mod."
                                                        : "Only the actors with this value. All = no filter.");
                }
                PopID();
                return;
            }
            std::set<std::string, decltype([](const std::string& a_l, const std::string& a_r) {
                return std::ranges::lexicographical_compare(a_l, a_r, [](char a, char b) {
                    return std::tolower(static_cast<unsigned char>(a)) < std::tolower(static_cast<unsigned char>(b));
                });
            })>
                values;
            for (const auto& r : a_rows) {
                values.insert(FilterValue(r, a_filter));
            }
            static std::array<char, 64> search{};
            const bool                  appearing = IsWindowAppearing();
            if (appearing) {
                search[0] = '\0';
                SetKeyboardFocusHere();
            }
            SetNextItemWidth(-FLT_MIN);
            InputTextWithHint("##filtersearch", "Search...", search.data(), search.size());
            std::vector<const std::string*> shown;
            const std::string               all = "All";
            if (Contains(all, search.data())) {
                shown.push_back(&all);
            }
            for (const auto& value : values) {
                if (Contains(value, search.data())) {
                    shown.push_back(&value);
                }
            }
            const auto  style = GetStyle();
            const float pad = style ? style->WindowPadding.y * 2.0f : 8.0f;
            const int   rows = std::clamp(static_cast<int>(shown.size()), 1, kComboRows);
            BeginChild("##filterlist", ImVec2{ 0.0f, GetTextLineHeightWithSpacing() * static_cast<float>(rows) + pad }, ImGuiChildFlags_Border);
            if (shown.empty()) {
                TextDisabled("No match.");
            }
            for (const auto* value : shown) {
                const bool isAll = value == &all;
                const bool current = isAll ? pick.empty() : *value == pick;
                PushID(value->c_str());
                if (Selectable(value->empty() ? "(none)" : value->c_str(), current)) {
                    pick = isAll ? std::string() : *value;
                    CloseCurrentPopup();
                }
                if (current && appearing) {
                    SetScrollHereY();
                }
                PopID();
            }
            EndChild();
            EndCombo();
            PopID();
        }

        std::vector<const Logging::Row*> SearchRows(const std::vector<Logging::Row>& a_rows, int a_tab)
        {
            auto& filters = g_filters[static_cast<std::size_t>(a_tab)];
            for (int f = 0; f < kFilterCount; ++f) {  // 0.4.273: one row of filters (wraps in a narrow window)
                if (f > 0) {
                    NextToWidth(kFilterWidths[f]);
                }
                FilterCombo(a_rows, a_tab, f);
            }
            if (std::ranges::any_of(filters, [](const std::string& a_f) { return !a_f.empty(); })) {
                NextTo("Clear filters");
                if (Button("Clear filters")) {
                    for (auto& f : filters) {
                        f.clear();
                    }
                }
            }
            SetNextItemWidth(340.0f);
            InputTextWithHint("##logsearch", "Search actor, race, ID, location, mod...", g_logSearch.data(), g_logSearch.size());
            if (g_logSearch[0]) {
                SameLine();
                if (SmallButton("x##clearlog")) {
                    g_logSearch[0] = '\0';
                }
            }
            const std::string_view           needle = g_logSearch.data();
            std::vector<const Logging::Row*> shown;
            for (const auto& r : a_rows) {
                bool pass = true;
                for (int f = 0; f < kFilterCount && pass; ++f) {
                    const auto& pick = filters[static_cast<std::size_t>(f)];
                    pass = pick.empty() || FilterValue(r, f) == pick;
                }
                if (!pass) {
                    continue;
                }
                if (Contains(r.actor, needle) || Contains(r.sex, needle) || Contains(r.race, needle) || Contains(r.relation, needle) || Contains(r.baseId, needle) ||
                    Contains(r.refId, needle) || Contains(r.location, needle) || Contains(r.state, needle) || Contains(r.plugin, needle)) {
                    shown.push_back(&r);
                }
            }
            const auto picked = std::ranges::count_if(a_rows, [](const Logging::Row& r) { return g_selected.contains(RowKey(r)); });
            SameLine();
            AlignTextToFramePadding();
            TextDisabled("%zu of %zu, %zu selected", shown.size(), a_rows.size(), static_cast<std::size_t>(picked));
            return shown;
        }

        // A click on row a_index of a_shown (0.4.212, user: multi-select): Ctrl = add / remove it, Shift = the rows from
        // the last clicked one to it, plain = only it (and it becomes the target when loaded).
        void ClickRow(const std::vector<const Logging::Row*>& a_shown, std::size_t a_index)
        {
            const auto&       row = *a_shown[a_index];
            const std::string key = RowKey(row);
            const auto        io = GetIO();
            if (io && io->KeyCtrl) {
                if (!g_selected.erase(key)) {
                    g_selected.insert(key);
                }
                g_anchor = key;
                return;
            }
            if (io && io->KeyShift && !g_anchor.empty()) {
                const auto it = std::ranges::find_if(a_shown, [](const Logging::Row* r) { return RowKey(*r) == g_anchor; });
                if (it != a_shown.end()) {
                    const auto from = std::min(static_cast<std::size_t>(it - a_shown.begin()), a_index);
                    const auto to = std::max(static_cast<std::size_t>(it - a_shown.begin()), a_index);
                    g_selected.clear();
                    for (auto i = from; i <= to; ++i) {
                        g_selected.insert(RowKey(*a_shown[i]));
                    }
                    return;
                }
            }
            g_selected = { key };
            g_anchor = key;
            if (row.ref != 0 && row.loaded) {
                const RE::FormID id = row.ref;
                SKSE::GetTaskInterface()->AddTask([id]() {
                    if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                        Edit::SetTargetNow(actor, "Logging");
                    }
                });
            }
        }

        // One cell of a row (every column but Actor).
        void DrawCell(const Logging::Row& a_row, int a_column)
        {
            switch (a_column) {
            case kColSex:
                TextUnformatted(a_row.sex.c_str());
                break;
            case kColRace:
                TextUnformatted(a_row.race.c_str());
                break;
            case kColRelations:
                TextUnformatted(a_row.relation.c_str());  // 0.4.217
                if (IsItemHovered()) {
                    SolidTooltip("Her relationship rank with you (the game's GetRelationshipRank):\n"
                                 "Lover, Ally, Confidant, Friend, Acquaintance, Rival, Foe, Enemy, Archnemesis.\n"
                                 "Acquaintance is also what the game uses when she has no relationship with you.\n"
                                 "Hostile: she would attack you (her factions / crime / combat - the game's own check).");
                }
                break;
            case kColBaseId:
                TextUnformatted(a_row.baseId.c_str());
                break;
            case kColRefId:
                TextUnformatted(a_row.refId.c_str());
                break;
            case kColLocation:
                TextUnformatted(a_row.location.c_str());
                break;
            case kColState:
                if (a_row.state == "Modified") {
                    TextColored(kValueBlue, "%s", a_row.state.c_str());
                } else {
                    TextUnformatted(a_row.state.c_str());
                }
                if (IsItemHovered()) {
                    SolidTooltip("Modified: her look was edited and saved with Done here (a Lazy Follower: her preset was\n"
                                 "saved over; any other NPC: this mod keeps her own look file).\n"
                                 "LF Default: a Lazy Follower with her preset as Lazy Followers made it.\n"
                                 "Default: as her plugin has her. ?: not known (an NPC made while playing).");
                }
                break;
            case kColMod:
                TextUnformatted(a_row.plugin.c_str());  // 0.4.273 (user): where the actor comes from
                if (IsItemHovered()) {
                    SolidTooltip("The mod (plugin) that has her NPC record (a leveled NPC made while playing: the plugin\n"
                                 "that placed her).");
                }
                break;
            default:
                break;
            }
        }

        // One actor row of the table (a_index into a_shown); a_columns = the shown columns in order (Actor first).
        void DrawRow(const std::vector<Logging::Row>& a_rows, const std::vector<const Logging::Row*>& a_shown, std::size_t a_index,
            const std::vector<int>& a_columns)
        {
            const auto*       r = a_shown[a_index];
            const std::string key = RowKey(*r);
            const bool        selected = g_selected.contains(key);
            PushID(key.c_str());
            TableNextRow();
            for (const int column : a_columns) {
                TableNextColumn();
                if (column != kColActor) {
                    DrawCell(*r, column);
                    continue;
                }
                if (Selectable(r->actor.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns)) {
                    ClickRow(a_shown, a_index);
                }
                if (IsItemClicked(ImGuiMouseButton_Right) && !selected) {  // right-click on an unselected row: only it
                    g_selected = { key };
                    g_anchor = key;
                }
                if (IsItemHovered()) {
                    SolidTooltip(r->loaded ? "Click: make this actor the target (Target / RaceMenu above).\n"
                                             "Ctrl + click: add / remove her, Shift + click: select a range.\n"
                                             "Right-click: teleport, reset her look."
                                           : "Not loaded: go near her to pick her.\n"
                                             "Ctrl + click: add / remove her, Shift + click: select a range.\n"
                                             "Right-click: RaceMenu (brings her here), teleport, reset her look.");
                }
                DrawRowMenu(*r, a_rows);
            }
            PopID();
        }

        // One actor table (every tab). The last column stretches to the window's edge (0.4.91: before, the space after
        // the last fixed column looked like an extra empty column). a_empty: text when there are no rows at all.
        // 0.4.212: only the rows in view are drawn (the Find list has thousands).
        // 0.4.273 (user): the user's columns (shown / order); the header row is drawn here: drag a header to move the
        // column, right-click a header for the column menu (replaces ImGui's own "Size column to fit" menu - user).
        void DrawTable(const char* a_id, const std::vector<Logging::Row>& a_rows, const std::vector<const Logging::Row*>& a_shown,
            const char* a_empty)
        {
            LoadColumns();
            g_colMenuId = GetID("##actorcolumns");  // outside the table: DrawColumnMenu's BeginPopup has the same ID stack
            const auto columns = ShownColumns();
            // 0.4.218 (user picture: like Actor Control's Animation Folders): down to the window's bottom edge (it grows and
            // shrinks with the window), never taller than the window, at least 6 rows
            const auto  style = GetStyle();
            const float padY = style ? style->WindowPadding.y : 8.0f;
            const float bottom = GetWindowPos().y + GetWindowHeight() - padY;
            const float height = std::max(std::min(bottom - GetCursorScreenPos().y, GetWindowHeight() - padY * 4.0f),
                GetTextLineHeightWithSpacing() * 6.0f);
            const auto       flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                               ImGuiTableFlags_SizingFixedFit;
            // the ID carries the column set: ImGui keeps widths per column index, a new set starts with fresh widths
            std::string tableId = a_id;
            for (const int column : columns) {
                tableId += std::format("_{}", column);
            }
            if (!BeginTable(tableId.c_str(), static_cast<int>(columns.size()), flags, ImVec2{ 0.0f, height })) {
                DrawColumnMenu();
                return;
            }
            TableSetupScrollFreeze(0, 1);
            for (std::size_t i = 0; i < columns.size(); ++i) {
                const auto& def = kColumns[columns[i]];
                if (i + 1 == columns.size()) {
                    TableSetupColumn(def.name, ImGuiTableColumnFlags_WidthStretch, 1.0f);
                } else {
                    TableSetupColumn(def.name, ImGuiTableColumnFlags_WidthFixed, def.width);
                }
            }
            TableNextRow(ImGuiTableRowFlags_Headers);
            for (std::size_t i = 0; i < columns.size(); ++i) {
                const int column = columns[i];
                TableSetColumnIndex(static_cast<int>(i));
                PushID(column);
                TableHeader(kColumns[column].name);
                if (IsItemHovered() && IsMouseReleased(ImGuiMouseButton_Right)) {
                    OpenPopup(g_colMenuId);  // after ImGui's own header menu opened: this one takes its place
                }
                if (column != kColActor) {
                    if (BeginDragDropSource(0)) {
                        SetDragDropPayload("SRMNPC_COLUMN", &column, sizeof(column));
                        Text("Move column: %s", kColumns[column].name);
                        EndDragDropSource();
                    }
                    if (BeginDragDropTarget()) {
                        if (const auto payload = AcceptDragDropPayload("SRMNPC_COLUMN"); payload && payload->Data && payload->DataSize == sizeof(int)) {
                            MoveColumn(*static_cast<const int*>(payload->Data), column);
                        }
                        EndDragDropTarget();
                    }
                }
                if (IsItemHovered() && !IsMouseDown(ImGuiMouseButton_Left)) {
                    SolidTooltip("Drag to move this column. Right-click: show / hide / move columns.");
                }
                PopID();
            }
            auto clipper = ImGuiListClipperManager::Create();
            ImGuiListClipperManager::Begin(clipper, static_cast<int>(a_shown.size()), -1.0f);
            while (ImGuiListClipperManager::Step(clipper)) {
                for (int i = clipper->DisplayStart; i < clipper->DisplayEnd; ++i) {
                    DrawRow(a_rows, a_shown, static_cast<std::size_t>(i), columns);
                }
            }
            ImGuiListClipperManager::End(clipper);
            ImGuiListClipperManager::Destroy(clipper);
            if (a_shown.empty()) {
                TableNextRow();
                TableNextColumn();
                if (a_rows.empty()) {
                    TextDisabled("%s", a_empty);
                } else {
                    TextDisabled("No match for the search / filters");
                }
            }
            EndTable();
            DrawColumnMenu();
        }

        // Actors > Scan tab (0.4.84; table like Lazy Followers NG's Nearby Actors): scan row, search, the table.
        // 0.4.91: also scanned by itself after a load, on entering a cell and after a reset / session.
        // 0.4.212 (user picture): the row as in Actor Control - radius bar, "Scan radius", Scan nearby NPCs, Reset
        // (back to 20 m); By Cell is gone.
        void DrawScanTab()
        {
            const float barWidth = std::clamp(GetContentRegionAvail().x - 8.0f - kResetWidth, 60.0f, 360.0f);
            SetNextItemWidth(barWidth);
            SliderFloat("##radius", &g_scanMeters, 1.0f, 200.0f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
            if (IsItemHovered()) {
                SolidTooltip("How far around you Scan nearby NPCs looks.");
            }
            NextToWidth(CalcTextSize("Scan radius").x);
            AlignTextToFramePadding();
            TextUnformatted("Scan radius");
            const bool scanning = Logging::Scanning();
            NextTo("Scan nearby NPCs");
            BeginDisabled(scanning);
            if (TipButton(scanning ? "Scanning..." : "Scan nearby NPCs",
                    "Loaded actors within the radius around you. Also done by itself after loading a save, on entering\n"
                    "a cell and after a reset.")) {
                Logging::Scan(Logging::Mode::kArea, g_scanMeters);
            }
            EndDisabled();
            const bool isDefault = g_scanMeters == kDefaultMeters;
            NextToWidth(kResetWidth);
            BeginDisabled(isDefault);
            if (Button("Reset##radius", ImVec2{ kResetWidth, 0.0f })) {
                g_scanMeters = kDefaultMeters;
            }
            EndDisabled();
            if (!isDefault && IsItemHovered()) {
                SolidTooltip("Back to the default (20 m)");
            }
            if (!g_scannedOnce) {
                g_scannedOnce = true;
                Logging::Scan(Logging::Mode::kArea, g_scanMeters);
            }
            const auto rows = Logging::Rows();
            const auto shown = SearchRows(rows, 0);
            DrawTable("##actors", rows, shown, scanning ? "Scanning..." : "No actors found - press Scan nearby NPCs.");
        }

        // Actors > Find tab (0.4.212, user: find any actor in Skyrim): every actor reference the game holds, loaded or
        // not (made on its first view and with the button - not every frame). Right-click: teleport.
        void DrawFindTab()
        {
            const bool scanning = Logging::ScanningAll();
            BeginDisabled(scanning);
            if (TipButton(scanning ? "Looking..." : "Find all actors",
                    "Lists every actor the game holds: everyone in the loaded cells and every persistent NPC anywhere\n"
                    "(named NPCs, followers...), loaded or not. Generic NPCs of cells far away are not in memory.\n"
                    "Type in the search box to find one; right-click a row to teleport.")) {
                Logging::ScanAll();
            }
            EndDisabled();
            if (!g_allOnce) {
                g_allOnce = true;
                Logging::ScanAll();
            }
            const auto rows = Logging::AllRows();
            const auto shown = SearchRows(rows, 1);
            DrawTable("##findall", rows, shown, scanning ? "Looking..." : "No actors found.");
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
            const auto shown = SearchRows(rows, 2);
            DrawTable("##modified", rows, shown, scanning ? "Looking..." : "No Modified NPCs.");
        }

        // Logging page, Actors (0.4.84; 0.4.91 tabs Scan / Modified; 0.4.212 Find). A click on a row makes that actor the target.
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
            if (BeginTabItem("Find")) {
                DrawFindTab();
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
                // 0.4.233: RaceMenu add-ons this plugin does not know (Status::ScanAddons)
                for (const auto& dll : Status::UnknownAddons()) {
                    TextColored(ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f }, "%s (unknown RaceMenu add-on)", dll.c_str());
                    if (IsItemHovered()) {
                        SolidTooltip("This DLL works with RaceMenu itself and ShowRaceMenu NPC has no handling for it.\n"
                                     "With RaceMenu open on an NPC it may change you instead of her - if it does, report it.");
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
            TextColored(ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f }, "%zu warning(s), %zu error(s) since the game started - details in SKSE\\ShowRaceMenuNPC.log",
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
            Logging::RefreshLocations();  // 0.5.1: Location column follows the actors (once a second)
            const std::string target = Edit::TargetText();

            Section("Target", true);
            if (target.empty()) {
                TextDisabled("No NPC picked");
            } else {
                TextColored(kGreen, "%s", target.c_str());  // 0.4.212: green (user)
            }
            if (TipButton("Crosshair Target", "The NPC you were looking at when you opened this menu.\n"
                                              "Her REAL RaceMenu opens when you close this menu.")) {
                Edit::UseCrosshair();
            }
            // 0.4.222 (user): the Console Selection button is gone

            Section("RaceMenu");
            // 0.4.212 (user): "Open RaceMenu" = your own, "Open RaceMenu on NPC" under it
            BeginDisabled(Edit::OpenPending());
            if (TipButton("Open RaceMenu", "Opens RaceMenu on yourself (like the console's showracemenu).\n"
                                           "It opens when you close this menu.")) {
                Edit::RequestOpenPlayer();
            }
            EndDisabled();
            BeginDisabled(target.empty() || Edit::OpenPending());
            if (TipButton("Open RaceMenu on NPC",
                    "Opens the game's own RaceMenu on the target NPC (its player reads pointed at her).\n"
                    "Save your game first. It opens when you close this menu.")) {
                Edit::RequestOpen();
            }
            // 0.4.177 (user 2026-11-23): one button for both resets (RestoreErinSkin picks: Lazy Follower or any NPC)
            if (TipButton("Reset NPC",
                    "A Lazy Followers follower: puts her Skin Texture (Lazy Followers Erin preset) and her RaceMenu preset\n"
                    "(colours, makeup, paint, body, head parts...) back to before REAL RaceMenu first saved them, and reloads her.\n"
                    "Any other NPC: gives her own look back (head parts, face, hair colour, weight, skin colour as her plugin\n"
                    "has them) and rebuilds her where she stands. Body sliders and overlays are left alone.")) {
                SKSE::GetTaskInterface()->AddTask([]() { RealMenu::RestoreErinSkin(Edit::Target()); });
            }
            EndDisabled();
            if (Edit::OpenPending()) {
                TextColored(kValueBlue, "Opens when you close this menu.");
            }
            // 0.4.227 (user): the RaceMenu queue (Actors right-click "Open RaceMenu (N)") and its stop
            if (const auto queued = Edit::QueueNames(); !queued.empty()) {
                std::string names;
                for (const auto& n : queued) {
                    names += (names.empty() ? "" : ", ") + n;
                }
                TextColored(kValueBlue, "RaceMenu queue (%zu): %s", queued.size(), names.c_str());
                if (TipButton("Stop RaceMenu Queue", "Drops the actors still waiting. RaceMenu that is open now stays open.")) {
                    Edit::StopQueue();
                }
            }

            // 0.4.180 (user): the Yes / No boxes can be turned off
            Section("Options");  // 0.4.227 (user): was "Confirm boxes"
            OptionBox("Ask before loading / saving a RaceMenu preset",
                "RaceMenu's Presets tab (yours and an NPC's): a Yes / No box before Load Preset and Save Preset.", Hotkey::Option::kConfirmPresets);
            OptionBox("Ask before importing / exporting a head (Sculpt)",
                "RaceMenu's Sculpt tab (yours and an NPC's): a Yes / No box before Import Head and Export Head.", Hotkey::Option::kConfirmSculpt);
            // 0.4.227 (user)
            OptionBox("Keep Modified NPC into a New Save",
                "On: NPCs you edited keep their look in a new game too (their look files are used in every new game).\n"
                "Off: a new game starts every NPC with her plugin look - the look files are set aside, and loading a\n"
                "save made with them puts them back. Lazy Followers' own presets are not touched.",
                Hotkey::Option::kKeepLooksNewGame);
            // 0.4.279 (user: from Lazy Followers NG)
            OptionBox("Full Inventory Player",
                "Your inventory (Tab / I, and your side of Open Inventory) lists every item you carry,\n"
                "also non-playable ones (skins, mod items). Off: the game's normal list. Game 1.6.1170 only.",
                Hotkey::Option::kFullInvPlayer);
            OptionBox("Full Inventory NPC",
                "The NPC's side of Open Inventory (Hotkeys page) lists every item it carries, also its worn outfit pieces\n"
                "and non-playable items. Off: the game's normal list (like a follower's trade). Game 1.6.1170 only.",
                Hotkey::Option::kFullInvNpc);

            DrawStatus();  // 0.4.173
            DrawActors();
        }

        // The Hotkeys page (was "Edit NPC"; 0.4.84 Target / RaceMenu moved to Logging).
        void __stdcall RenderHotkeys()
        {
            Section("Hotkeys", true);
            HotkeyRow("Open Window", "Opens / closes this mod's pages in their own window (Esc or its X closes it too).",
                Hotkey::Key::kOpenWindow);  // 0.4.217
            HotkeyRow("Show RaceMenu", "Opens RaceMenu on yourself (like the console's showracemenu).", Hotkey::Key::kPlayerMenu);
            HotkeyRow("Open Inventory",
                "Opens the inventory of the NPC under the crosshair (take / give items, like a follower's trade window - any\n"
                "living NPC near you). Press it again to close it. Full Inventory options: Logging page.",
                Hotkey::Key::kOpenInventory);  // 0.4.279
            HotkeyRow("Show RaceMenu on NPC",
                "Opens the REAL RaceMenu on the NPC under the crosshair (nothing happens if there is none).", Hotkey::Key::kNpcMenu);
            // 0.4.177: one reset key (the old 'Reset NPC' key, if set in the file, does the same)
            HotkeyRow("Reset NPC",
                "Reset NPC (Logging page button; a Lazy Follower gets the Lazy Followers reset) for the NPC under the crosshair\n"
                "(nothing happens if there is none).",
                Hotkey::Key::kRestore);
            HotkeyRow("RaceMenu Reset Look",
                "Only while RaceMenu is open (yours or on an NPC): back to the look the menu opened with - sex and race go back to the ones it opened on, then the look to how it was then. The menu stays open (Leave does the same and closes it). Takes a few seconds after a race / sex change - don't press anything meanwhile.",
                Hotkey::Key::kRaceReset);
            HotkeyRow("RaceMenu Leave",
                "Only while RaceMenu is open (yours or on an NPC): sex and race go back to the ones the menu opened on, the look to how it was then, and the menu closes (like Done, no name box). Takes a few seconds - don't press anything meanwhile.",
                Hotkey::Key::kLeaveUndo);
            HotkeyRow("RaceMenu Default Race/Sex Reset",
                "Only while RaceMenu is open (yours or on an NPC): the race + sex you / she are on now goes back to that race's defaults - its own head parts, face sliders at 0, race colours, no sculpt, paints or RaceMenu body scales. Other races keep their changes; weight and hair colour stay.",
                Hotkey::Key::kDefaultReset);  // 0.4.180
            HotkeyRow("RaceMenu Undo",
                "Only while RaceMenu is open (yours or on an NPC): one step back. Each slider value you pause on (about a quarter second, also while dragging) is one step and goes back smoothly. Race, sex, presets, colour pickers, makeup and paints go back to the look before them (the model reloads; a race / sex step switches back first, a few seconds). Up to 100 steps per menu session. Sculpt-tab edits are not steps.",
                Hotkey::Key::kUndo);  // 0.4.191
            HotkeyRow("RaceMenu Redo",
                "Only while RaceMenu is open: one step forward again after an Undo. A new change after an Undo drops the steps you could redo.",
                Hotkey::Key::kRedo);
            TextDisabled("Click a key button, then press a key (Ctrl / Shift / Alt count). Esc cancels.");
        }

        SKSEMenuFramework::Model::WindowInterface* g_window = nullptr;  // 0.4.217: our own window (AddWindow)

        // 0.4.217: opens / closes our window. Closed: a hotkey press can reach the game as Toggle POV and the window takes
        // its release (Lazy Followers NG, Frida) - the game's "Toggle POV held" is cleared; a pending RaceMenu open runs.
        void SetWindowOpen(bool a_open)
        {
            if (!g_window) {
                return;
            }
            if (g_window->IsOpen.exchange(a_open) && !a_open) {
                SKSE::GetTaskInterface()->AddTask([]() {
                    auto pc = RE::PlayerControls::GetSingleton();
                    if (pc && pc->data.fovSlideMode) {
                        pc->data.fovSlideMode = false;
                        logger::info("Toggle POV was still held after our window closed - released");
                    }
                });
                Edit::OnFrameworkClosed();
            }
        }

        // 0.4.217: our window, drawn every frame by SKSE Menu Framework while open - the two pages as tabs.
        void __stdcall RenderWindow()
        {
            if (!g_window || !g_window->IsOpen.load()) {
                return;
            }
            if (IsKeyPressed(ImGuiKey_Escape, false) && !Hotkey::CapturingAny()) {
                SetWindowOpen(false);
                return;
            }
            SetNextWindowPos(ImVec2{ 80.0f, 60.0f }, ImGuiCond_FirstUseEver);
            SetNextWindowSize(ImVec2{ 1000.0f, 760.0f }, ImGuiCond_FirstUseEver);
            bool open = true;
            if (Begin("ShowRaceMenu NPC###SRMNPCWindow", &open, ImGuiWindowFlags_NoCollapse)) {
                static int page = 0;
                if (BeginTabBar("##srmnpctabs")) {
                    if (BeginTabItem("Logging")) {
                        page = 0;
                        EndTabItem();
                    }
                    if (BeginTabItem("Hotkeys")) {
                        page = 1;
                        EndTabItem();
                    }
                    EndTabBar();
                }
                BeginChild("##srmnpcpage", ImVec2{ 0.0f, 0.0f });
                if (page == 0) {
                    RenderLogging();
                } else {
                    RenderHotkeys();
                }
                EndChild();
            }
            End();
            if (!open || Edit::OpenPending()) {  // a RaceMenu open waits for this window to close
                SetWindowOpen(false);
            }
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
        g_window = SKSEMenuFramework::AddWindow(RenderWindow);  // 0.4.217: opened by the Open Window hotkey
        logger::info("Registered with SKSE Menu Framework {:.2f}", SKSEMenuFramework::GetMenuFrameworkVersion());
    }

    void ToggleWindow(bool a_mayOpen)
    {
        if (!g_window) {
            return;
        }
        if (g_window->IsOpen.load()) {
            SetWindowOpen(false);
        } else if (a_mayOpen) {
            SetWindowOpen(true);
        }
    }
}
