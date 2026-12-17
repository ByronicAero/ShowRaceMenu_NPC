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
// 0.5.49 (user): Actors right-click "Open Inventory" (Inventory::Open once the window closes).
// 0.4.226 (user): Actors right-click "Open RaceMenu" (the row becomes the target, opens when the window closes).
// 0.4.227 (user): "Open RaceMenu (N)" queues several, "Stop RaceMenu Queue"; "Confirm boxes" -> "Options" + "Keep Modified
// NPC into a New Save".
// 0.4.213: the teleports moved to Teleport.cpp (Lazy Followers NG's summon).
// 0.4.217 (user): column "Relations" (rank with the player) next to Race; the pages in their own window (Open Window
// hotkey, like Lazy Followers NG: AddWindow, Esc / X close it, a pending RaceMenu open closes it and runs).
// 0.4.273 (user): right-click menus not see-through; Actors filters Sex / Race / Relations / Location / Mod (replace
// the plugin drop-down); column Mod; columns shown / hidden and moved (header right-click menu, header drag), saved.
// 0.5.102 (user): column NPC Addon next to Mod - the plugin that really changed the NPC's look (PluginLooks).
// 0.5.36 (user): red "Mis." next to Modified when its saved look names parts / textures not installed; right-click
// "Find Missing Part" opens the Missing Parts window (the list is also logged as warnings - Plugin Status).

// 0.5.11 (user): Options "Uninstall Mod" - Reset NPC on every Modified NPC; orange "Processing...", green "Done".

#include "Menu.h"

#include "Edit.h"
#include "Hotkey.h"
#include "Inventory.h"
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
        constexpr ImVec4 kMissingRed{ 1.0f, 0.35f, 0.35f, 1.0f };  // 0.5.36: missing parts
        constexpr ImVec4 kOrange{ 1.0f, 0.65f, 0.20f, 1.0f };      // 0.5.11: Uninstall Mod "Processing..."

        // 0.5.36 (user): the "Missing Parts" window - opened from a row's right-click, drawn by DrawActors.
        bool             g_openMissing = false;
        Logging::Row     g_missingRow;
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
            // 0.5.56 (user: "tooltips shouldn't be one long line"): wrapped at about 40 characters' width
            if (BeginTooltip()) {
                PushTextWrapPos(GetFontSize() * 36.0f);
                TextUnformatted(a_text);
                PopTextWrapPos();
                EndTooltip();
            }
            PopStyleColor();
        }

        // 0.5.15 (user: "references to her / him should follow the actor's sex"): the words for one actor from its Sex
        // column (Female / Male; anything else: it) - several actors: they.
        struct Pron
        {
            const char* subj;  // she / he / it / they
            const char* obj;   // her / him / it / them
            const char* poss;  // her / his / its / their
            const char* Subj;  // She / He / It / They
            const char* Poss;  // Her / His / Its / Their
        };
        Pron PronFor(const std::string& a_sex, bool a_several = false)
        {
            if (a_several) {
                return { "they", "them", "their", "They", "Their" };
            }
            if (a_sex == "Female") {
                return { "she", "her", "her", "She", "Her" };
            }
            if (a_sex == "Male") {
                return { "he", "him", "his", "He", "His" };
            }
            return { "it", "it", "its", "It", "Its" };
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
                SolidTooltip("Remove this key");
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
        std::array<std::array<char, 64>, 4> g_logSearch{};  // 0.5.86 (user): one search text per tab (Scan, Find, Modified, Recent)
        std::set<std::string> g_selected;  // 0.4.212: selected rows (RowKey), shared by the tabs
        std::string           g_anchor;    // the last clicked row (Shift + click range)

        // A row's key for the selection: the same actor has the same key in every tab.
        std::string RowKey(const Logging::Row& a_row)
        {
            return a_row.baseId + "|" + a_row.refId;
        }

        // Right-click menu of one Actors row (0.4.88, user): Reset NPC (0.4.177: one reset - a Lazy Follower gets the Lazy
        // Followers reset, any other NPC her plugin look; RestoreErinSkin picks).
        // Greyed out while a session is open (0.5.21, user: every NPC, not only Modified ones - an NPC replacer added to a
        // running save shows the face the save kept until Reset NPC). 0.4.91: the lists are
        // scanned again by themselves 3 s later.
        void CloseMenus();  // 0.5.53, below

        // 0.4.212 (user): Teleport to Me (every selected row of this list) / Teleport to Actor (the right-clicked one).
        void DrawRowMenu(const Logging::Row& a_row, const std::vector<Logging::Row>& a_rows)
        {
            if (!BeginSolidPopup("##rowmenu", true)) {  // 0.4.273 (user): not see-through
                return;
            }
            std::vector<RE::FormID> refs;
            std::vector<RE::FormID> places;  // 0.5.36: 'not placed' rows - Teleport to Me places one
            std::size_t             count = 0;
            for (const auto& r : a_rows) {
                if (g_selected.contains(RowKey(r))) {
                    ++count;
                    if (r.ref != 0) {
                        refs.push_back(r.ref);
                    } else if (r.base != 0) {
                        places.push_back(r.base);
                    }
                }
            }
            if (count > 1) {
                TextColored(kValueBlue, "%zu NPCs selected", count);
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
                    if (g_selected.contains(RowKey(r)) && r.ref != 0 && r.ref != 0x14 && r.loaded && r.unsupported.empty()) {  // 0.5.55
                        openIds.push_back(r.ref);
                    }
                }
            } else if (a_row.ref != 0 && a_row.ref != 0x14 && a_row.loaded && a_row.unsupported.empty()) {
                openIds.push_back(a_row.ref);
            }
            // 0.4.272 (user: 'add back that function we had before' = 0.4.263's): one actor that is not loaded but placed
            // in the world is brought to you, edited, and sent back when RaceMenu closes (RaceMenu needs her 3D)
            const bool notNear = count <= 1 && openIds.empty() && a_row.ref != 0 && a_row.ref != 0x14 && !a_row.loaded && a_row.unsupported.empty();
            auto       uiOpen = RE::UI::GetSingleton();  // 0.5.7: not from inside RaceMenu (the window opens there now)
            const bool canOpen = (!openIds.empty() || notNear) && !RealMenu::Active() && !Edit::OpenPending() &&
                                 !(uiOpen && uiOpen->IsMenuOpen(RE::RaceSexMenu::MENU_NAME));
            const auto pr = PronFor(a_row.sex, count > 1);  // 0.5.15: he / she / they
            const auto openLabel = count > 1 ? std::format("Open RaceMenu ({})", openIds.size()) :
                                   notNear   ? std::format("Open RaceMenu (brings {} here)", pr.obj) :
                                               std::string("Open RaceMenu");
            if (MenuItem(openLabel.c_str(), nullptr, false, canOpen)) {
                if (notNear) {
                    SKSE::GetTaskInterface()->AddTask([ref = a_row.ref]() { Edit::RequestOpenFar(ref); });
                } else {
                    SKSE::GetTaskInterface()->AddTask([openIds]() { Edit::RequestOpenQueue(openIds); });
                }
                // 0.5.53 (user): the menu closes by itself, RaceMenu opens (after the request above is queued)
                SKSE::GetTaskInterface()->AddTask([]() { CloseMenus(); });
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const auto tip =
                    count <= 1 && a_row.unsupported == RealMenu::kMadeWhilePlaying  // 0.5.73
                        ? std::format("Not supported yet: this NPC was spawned during play,\n"
                                      "so {} look can't be saved.", pr.poss)
                    : count <= 1 && !a_row.unsupported.empty()  // 0.5.55 (user): greyed out, says why
                        ? std::format("Not supported: {} face uses per-NPC head parts from {}.\n"
                                      "RaceMenu can't edit those - sliders, mouth and hair would break.", pr.poss, a_row.unsupported)
                    : notNear && !RealMenu::Active() && !Edit::OpenPending()
                        ? std::format("{0} isn't nearby, so {1} is brought to you first. RaceMenu opens on {2},\n"
                                      "and when you're done {1} goes back to where {1} was. Save your game first.",
                              pr.Subj, pr.subj, pr.obj)
                    : openIds.empty() && !notNear ? (count > 1 ? std::string("None of them are loaded. Go near them first, or open them one at a time.")
                                                               : std::format("This NPC isn't placed in the world yet. Use Teleport to Me to place {0} first.", pr.obj))
                    : RealMenu::Active() ? std::string("RaceMenu is already open on an NPC.")
                    : Edit::OpenPending() ? std::string("RaceMenu is already waiting to open when you close this window.")
                    : openIds.size() > 1 ? std::string("Opens RaceMenu on each selected NPC that's loaded, one after another.\n"
                                                       "The next one opens about 2 seconds after you close the last one.\n"
                                                       "Open this window in between to stop the queue. Save your game first.")
                                         : std::format("Closes this window and opens RaceMenu on {0}.\n"
                                                       "Save your game first.", pr.obj);
                SolidTooltip(tip.c_str());
            }
            // 0.5.49 (user): Open Inventory on the right-clicked actor (its inventory as a trade window, like the Open
            // Inventory hotkey) - opens once this window is closed, so the window is not on top of it
            {
                auto       uiInv = RE::UI::GetSingleton();
                const bool canInv = count <= 1 && a_row.ref != 0 && !RealMenu::Active() && !(uiInv && uiInv->IsMenuOpen(RE::RaceSexMenu::MENU_NAME));
                if (MenuItem("Open Inventory", nullptr, false, canInv)) {
                    logger::info("Logging: right-click Open Inventory on {:08X} - opens when the window closes", a_row.ref);
                    std::thread([ref = a_row.ref]() {
                        for (int i = 0; i < 600 && SKSEMenuFramework::IsAnyBlockingWindowOpened(); ++i) {  // up to 60 s
                            std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        }
                        SKSE::GetTaskInterface()->AddTask([ref]() {
                            if (auto actor = RE::TESForm::LookupByID<RE::Actor>(ref)) {
                                Inventory::Open(actor);
                            }
                        });
                    }).detach();
                    SKSE::GetTaskInterface()->AddTask([]() { CloseMenus(); });  // 0.5.53 (user): the menu closes by itself
                }
                if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    const auto tip = count > 1 ? std::string("Works on one NPC at a time. Right-click a single row.")
                                     : a_row.ref == 0 ? std::string("This NPC isn't placed in the world.")
                                     : RealMenu::Active() || (uiInv && uiInv->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) ? std::string("Not while RaceMenu is open.")
                                     : std::format("Closes this window and opens {} inventory so you can take or give items.", pr.poss);
                    SolidTooltip(tip.c_str());
                }
            }
            Separator();
            // 0.5.7: the window opens in RaceMenu now - no teleports while it is open (the edited actor / camera would move)
            auto       ui = RE::UI::GetSingleton();
            const bool inMenu = RealMenu::Active() || (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME));
            const auto moving = refs.size() + places.size();
            const auto here = moving > 1 ? std::format("Teleport to Me ({})", moving) : std::string("Teleport to Me");
            if (MenuItem(here.c_str(), nullptr, false, moving > 0 && !inMenu)) {
                Teleport::ToPlayer(refs);
                Teleport::PlaceAtPlayer(places);  // 0.5.36
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const auto tip = inMenu         ? std::string("Not while RaceMenu is open.")
                                 : moving == 0  ? std::string("Can't teleport: this NPC isn't placed in the world.")
                                 : places.empty() ? std::string("Brings the selected NPC(s) to you.")
                                                  : std::string("Brings the selected NPC(s) to you. One that isn't in the world yet gets a new\n"
                                                                "copy placed next to you (like the console's placeatme) - a fresh one each time,\n"
                                                                "and leveled NPCs may look different each time.");
                SolidTooltip(tip.c_str());
            }
            // 0.4.214 (user): Send Back - where they stood before Teleport to Me (else their own editor location)
            const auto back = refs.size() > 1 ? std::format("Send Back ({})", refs.size()) : std::string("Send Back");
            if (MenuItem(back.c_str(), nullptr, false, !refs.empty() && !inMenu)) {
                Teleport::SendBack(refs);
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const bool kept = std::ranges::all_of(refs, [](RE::FormID id) { return Teleport::HasSpot(id); });
                const auto tip = refs.empty() ? std::string("Can't teleport: this NPC isn't placed in the world.")
                                 : kept       ? std::string("Sends the selected NPC(s) back to where they stood before Teleport to Me.")
                                              : std::format("Sends the selected NPC(s) back to where they stood before Teleport to Me.\n"
                                                            "One you haven't teleported since starting the game goes to {0} usual spot.", pr.poss);
                SolidTooltip(tip.c_str());
            }
            const auto to = std::format("Teleport to {}", count > 1 ? a_row.actor : std::string("NPC"));
            if (MenuItem(to.c_str(), nullptr, false, a_row.ref != 0 && !inMenu)) {
                Teleport::PlayerTo(a_row.ref);
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const auto tip = inMenu ? std::string("Not while RaceMenu is open.") : a_row.ref == 0 ? std::string("Can't teleport: this NPC isn't placed in the world.")
                                                : std::string("Takes you to the NPC you right-clicked.");
                SolidTooltip(tip.c_str());
            }
            // 0.5.106 (user 2026-12-16): the Freeze NPC Toggle hotkey's hold from the table - every selected NPC that is loaded
            // (frozen ones are let go, the others frozen; main thread)
            {
                std::vector<RE::FormID> loaded;
                for (const auto& r : a_rows) {
                    if ((count > 1 ? g_selected.contains(RowKey(r)) : &r == &a_row) && r.ref != 0 && r.loaded) {
                        loaded.push_back(r.ref);
                    }
                }
                if (count <= 1 && loaded.empty() && a_row.ref != 0 && a_row.loaded) {
                    loaded.push_back(a_row.ref);
                }
                const auto label = count > 1 ? std::format("Freeze NPC Toggle ({})", loaded.size()) : std::string("Freeze NPC Toggle");
                if (MenuItem(label.c_str(), nullptr, false, !loaded.empty())) {
                    SKSE::GetTaskInterface()->AddTask([loaded]() {
                        for (const auto id : loaded) {
                            auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                            if (!actor || !actor->Is3DLoaded()) {
                                logger::info("Logging: Freeze NPC Toggle on {:08X} skipped (not loaded now)", id);
                                continue;
                            }
                            const bool frozen = RealMenu::ToggleFreeze(actor);
                            RE::DebugNotification(std::format("ShowRaceMenu NPC: {} {}", actor->GetDisplayFullName(), frozen ? "frozen" : "unfrozen").c_str());
                        }
                    });
                }
                if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    SolidTooltip(loaded.empty() ? "Only works on NPCs loaded near you."
                                                : "Keeps the NPC standing still (same as the Freeze NPC Toggle hotkey). Use it again to\n"
                                                  "let it go. Frozen NPCs are let go when you change areas.");
                }
            }
            Separator();
            // 0.5.10 (user: "can't reset multiple modified actors"): several selected -> "Reset NPC (N)" for every selected
            // one that can be reset, one after the other (2 s apart; RestoreErinSkin rebuilds each)
            if (count > 1) {
                std::vector<std::pair<RE::FormID, bool>> resets;
                for (const auto& r : a_rows) {
                    if (g_selected.contains(RowKey(r)) && r.ref != 0) {  // 0.5.21: every NPC, not only Modified ones
                        resets.emplace_back(r.ref, r.lf);
                    }
                }
                const auto label = std::format("Reset NPC ({})", resets.size());
                if (MenuItem(label.c_str(), nullptr, false, !resets.empty() && !RealMenu::Active())) {
                    logger::info("Logging: right-click Reset NPC on {} selected actors", resets.size());
                    std::thread([resets]() {
                        for (std::size_t i = 0; i < resets.size(); ++i) {
                            if (i > 0) {
                                std::this_thread::sleep_for(2s);
                            }
                            SKSE::GetTaskInterface()->AddTask([id = resets[i].first, lf = resets[i].second]() {
                                auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                                if (!actor || RealMenu::Active()) {
                                    logger::info("Logging: Reset NPC on {:08X} skipped ({})", id, actor ? "RaceMenu is open" : "not in memory now");
                                    return;
                                }
                                logger::info("Logging: Reset NPC on {:08X} ({}{})", id, lf ? "Lazy Follower" : "NPC", actor->Is3DLoaded() ? "" : ", not loaded");
                                RealMenu::RestoreErinSkin(actor);
                            });
                        }
                    }).detach();
                }
                if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    SolidTooltip(resets.empty() ? "None of the selected NPCs are placed in the world, so there's nothing to reset."
                                                : "Gives each selected NPC its original look back, one every 2 seconds.\n"
                                                  "NPCs that aren't nearby are reset where they are.");
                }
                EndPopup();
                return;
            }
            const RE::FormID id = a_row.ref;
            const bool       lf = a_row.lf;
            // 0.4.140: a Lazy Follower can always be reset (her race can be wrong while her files are "LF Default")
            // 0.4.272 (user 2026-12-03: reset without spawning her): a not-loaded NPC is reset where she is - her saved look
            // (files, record, skee data) goes back now and shows the next time her 3D loads
            // 0.5.21 (user): every NPC, Modified or not (an NPC replacer added to a running save: the face the save kept goes)
            const bool       can = id != 0 && !RealMenu::Active();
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
                const auto  one = PronFor(a_row.sex);  // 0.5.15
                std::string tip;
                if (id == 0) {
                    tip = "This NPC isn't placed in the world, so it can't be reset from here.";
                } else if (!a_row.loaded) {
                    tip = std::format("{0} isn't nearby, so {1} is reset where {1} is. You'll see {2} look\n"
                                      "the next time you meet {3}.", one.Subj, one.subj, one.poss, one.obj);
                } else {
                    tip = lf ? std::format("Puts {0} skin texture, RaceMenu preset and race back to how they were before\n"
                                           "you first edited {1}, and reloads {1}.", one.poss, one.obj)
                             : std::format("Gives {0} original look back (the one from {0} plugin) and reloads {1} in place.\n"
                                           "Body sliders and overlays aren't touched.\n"
                                           "Works on any NPC - handy if you added an NPC replacer mid-save and still see the old face.",
                                   one.poss, one.obj);
                }
                SolidTooltip(tip.c_str());
            }
            // 0.5.36 (user): what of its saved look is not installed (a removed mod) - opens the Missing Parts window
            if (MenuItem("Find Missing Part", nullptr, false, a_row.state == "Modified")) {
                g_missingRow = a_row;
                g_openMissing = true;
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip(a_row.state == "Modified" ? "Shows the head parts and textures in this NPC's saved look that come from a mod or\n"
                                                         "file that isn't installed anymore (also listed under Plugin Status > Warning)."
                                                       : "Only for Modified NPCs, since only they have a saved look to check.");
            }
            EndPopup();
        }

        // 0.5.36 (user): the Missing Parts window for the actor of the last "Find Missing Part" (its last scan's list).
        void DrawMissingWindow()
        {
            constexpr const char* kId = "Missing Parts##srmnpcmissing";
            if (std::exchange(g_openMissing, false)) {
                OpenPopup(kId);
            }
            bool open = true;
            if (!BeginPopupModal(kId, &open, ImGuiWindowFlags_AlwaysAutoResize)) {
                return;
            }
            TextColored(kValueBlue, "%s", g_missingRow.actor.c_str());
            Separator();
            if (g_missingRow.missing.empty()) {
                TextColored(kGreen, "Nothing missing - every head part and texture of its saved look is installed.");
            } else {
                for (const auto& line : g_missingRow.missing) {
                    TextColored(kMissingRed, "%s", line.c_str());
                }
                // 0.5.56 (user): the white explanation text under the list removed
            }
            if (Button("Close")) {
                CloseCurrentPopup();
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
            kColAddon,  // 0.5.102 (user): NPC Addon - the plugin that really changed its look (PluginLooks)
            kColFrozen,  // 0.5.107 (user): Frozen - held with Freeze NPC Toggle (Yes green / No)
            kColCount
        };
        struct ColumnDef
        {
            const char* name;
            float       width;
        };
        constexpr ColumnDef kColumns[kColCount] = { { "NPC", 200.0f }, { "Sex", 60.0f }, { "Race", 150.0f }, { "Relations", 95.0f },
            { "Base Form ID", 95.0f }, { "Ref Form ID", 95.0f }, { "Location", 180.0f }, { "State", 90.0f }, { "Mod", 200.0f }, { "NPC Addon", 200.0f }, { "Frozen", 70.0f } };
        std::vector<int>                  g_colOrder;  // every column, in display order (empty = not read yet)
        std::array<bool, kColCount>       g_colShown{};
        ImGuiID                           g_colMenuId = 0;

        // Every column in the default order, all shown.
        // 0.5.108 (user): Frozen right after State (its id stays the last one - saved settings keep working).
        void FrozenAfterState(std::vector<int>& a_order)
        {
            std::erase(a_order, static_cast<int>(kColFrozen));
            const auto state = std::ranges::find(a_order, static_cast<int>(kColState));
            a_order.insert(state != a_order.end() ? state + 1 : a_order.end(), kColFrozen);
        }

        void DefaultColumns()
        {
            g_colOrder.clear();
            for (int i = 0; i < kColCount; ++i) {
                g_colOrder.push_back(i);
                g_colShown[static_cast<std::size_t>(i)] = true;
            }
            FrozenAfterState(g_colOrder);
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
                    // 0.5.102: NPC Addon (new) goes right after Mod in a saved order; other missing columns at the end
                    const auto mod = std::ranges::find(order, static_cast<int>(kColMod));
                    order.insert(i == kColAddon && mod != order.end() ? mod + 1 : order.end(), i);
                    shown[static_cast<std::size_t>(i)] = true;
                }
            }
            // 0.5.108 (user 2026-12-16): Frozen moved next to State once (0.5.107 added it at the end); a later move is the user's
            const bool moveFrozen = Hotkey::GetText("frozenColumnMoved").empty();
            if (moveFrozen) {
                FrozenAfterState(order);
            }
            std::erase(order, static_cast<int>(kColActor));  // Actor: first, always shown
            order.insert(order.begin(), kColActor);
            shown[kColActor] = true;
            g_colOrder = order;
            g_colShown = shown;
            if (moveFrozen) {
                Hotkey::SetText("frozenColumnMoved", "1");
                SaveColumns();
            }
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
                    SolidTooltip("This column is always shown first. Click or right-click a row here.");
                }
                PopID();
            }
            Separator();
            if (Button("Reset columns")) {
                DefaultColumns();
                SaveColumns();
            }
            if (IsItemHovered()) {
                SolidTooltip("Shows every column again, in the original order.");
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
            kFilterAddon,  // 0.5.104 (user): NPC Addon (the plugin that changed its look; '(none)' = no plugin did)
            kFilterFrozen,  // 0.5.108 (user): Frozen Yes / No (live, like its column)
            kFilterCount
        };
        constexpr const char* kFilterNames[kFilterCount] = { "Sex", "Race", "Relations", "Location", "Mod", "NPC Addon", "Frozen" };
        constexpr float       kFilterWidths[kFilterCount] = { 120.0f, 180.0f, 150.0f, 200.0f, 240.0f, 240.0f, 120.0f };
        // 0.5.11 (user: pick several values - Ctrl / Shift + click like the Actors rows): the picked values per tab / filter
        // (empty = All); a row passes when it has any of them
        std::array<std::array<std::set<std::string>, kFilterCount>, 4> g_filters;  // per tab: Scan, Find, Modified, Recent (0.5.43)
        // 0.5.10 (user): values excluded per tab / filter (right-click a value in the drop-down; several allowed)
        std::array<std::array<std::set<std::string>, kFilterCount>, 4> g_excluded;
        int g_tabNow = 0;  // 0.5.43: the Actors tab being drawn (0 Scan, 1 Find, 2 Modified, 3 Recent)
        // 0.5.86 (user 2026-12-11: keep the filters + excludes, not set them again each game): picked + excluded values of
        // every tab in the settings file ("ui" actorFilters, JSON text). Game text is not always UTF-8 (the JSON writer would
        // throw) - each byte outside printable ASCII, and '%', is stored as %XX.
        constexpr const char* kTabNames[4] = { "Scan", "Find", "Modified", "Recent" };  // g_filters index order

        std::string EscapeValue(const std::string& a_value)
        {
            std::string out;
            for (const unsigned char c : a_value) {
                if (c < 0x20 || c > 0x7E || c == '%') {
                    out += std::format("%{:02X}", c);
                } else {
                    out += static_cast<char>(c);
                }
            }
            return out;
        }

        std::string UnescapeValue(const std::string& a_text)
        {
            std::string out;
            for (std::size_t i = 0; i < a_text.size(); ++i) {
                unsigned int byte = 0;
                if (a_text[i] == '%' && i + 2 < a_text.size() &&
                    std::from_chars(a_text.data() + i + 1, a_text.data() + i + 3, byte, 16).ec == std::errc{}) {
                    out += static_cast<char>(byte);
                    i += 2;
                } else {
                    out += a_text[i];
                }
            }
            return out;
        }

        // The picked + excluded values of every tab as the settings text (only filters that have some).
        std::string FiltersText()
        {
            nlohmann::json root = nlohmann::json::object();
            for (std::size_t t = 0; t < g_filters.size(); ++t) {
                for (std::size_t f = 0; f < static_cast<std::size_t>(kFilterCount); ++f) {
                    for (const auto& [kind, sets] : { std::pair{ "picked", &g_filters }, std::pair{ "excluded", &g_excluded } }) {
                        const auto& values = (*sets)[t][f];
                        if (values.empty()) {
                            continue;
                        }
                        auto& list = root[kind][kTabNames[t]][kFilterNames[f]];
                        for (const auto& v : values) {
                            list.push_back(EscapeValue(v));
                        }
                    }
                }
            }
            return root.dump();
        }

        // Once (first draw): the saved filters back; afterwards each change is saved (the settings file is written only
        // when the text changed).
        void KeepFilters()
        {
            static bool        loaded = false;
            static std::string saved;
            if (!loaded) {
                loaded = true;
                try {
                    const auto root = nlohmann::json::parse(Hotkey::GetText("actorFilters"), nullptr, false);
                    for (std::size_t t = 0; root.is_object() && t < g_filters.size(); ++t) {
                        for (std::size_t f = 0; f < static_cast<std::size_t>(kFilterCount); ++f) {
                            for (const auto& [kind, sets] : { std::pair{ "picked", &g_filters }, std::pair{ "excluded", &g_excluded } }) {
                                const auto k = root.find(kind);
                                if (k == root.end() || !k->is_object() || !k->contains(kTabNames[t]) || !(*k)[kTabNames[t]].contains(kFilterNames[f])) {
                                    continue;
                                }
                                for (const auto& v : (*k)[kTabNames[t]][kFilterNames[f]]) {
                                    if (v.is_string()) {
                                        (*sets)[t][f].insert(UnescapeValue(v.get<std::string>()));
                                    }
                                }
                            }
                        }
                    }
                } catch (const std::exception& e) {
                    logger::warn("Menu: saved Actors filters not read - {}", e.what());
                }
                saved = FiltersText();
                return;
            }
            if (auto now = FiltersText(); now != saved) {
                saved = std::move(now);
                Hotkey::SetText("actorFilters", saved);
            }
        }

        // 0.5.10 (user): the Race filter's "RaceMenu Races" entry (races listed in RaceMenu = playable races)
        const std::string kRaceMenuRaces = "RaceMenu Races";
        const std::string kRaceMenuToken = "\x01RaceMenu";  // its value in g_filters / g_excluded (no race has this name)
        const ImVec4      kExcludedRed{ 1.0f, 0.35f, 0.35f, 1.0f };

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
            case kFilterAddon:
                return a_row.lookAddon;  // 0.5.104
            case kFilterFrozen: {
                static const std::string yes = "Yes", no = "No";  // 0.5.108
                return a_row.ref != 0 && RealMenu::IsFrozen(a_row.ref) ? yes : no;
            }
            default:
                return a_row.plugin;
            }
        }

        // A row matches value a_value of filter a_filter (the RaceMenu Races entry: her race is playable).
        bool Matches(const Logging::Row& a_row, int a_filter, const std::string& a_value)
        {
            if (a_filter == kFilterMod && !a_row.pluginLast.empty() && a_row.pluginLast == a_value) {
                return true;  // 0.5.33: the last plugin changing its record counts too (a replacer)
            }
            return a_filter == kFilterRace && a_value == kRaceMenuToken ? a_row.raceMenu : FilterValue(a_row, a_filter) == a_value;
        }

        // The text a filter value shows (the RaceMenu Races token by its name).
        const std::string& ValueText(const std::string& a_value) { return a_value == kRaceMenuToken ? kRaceMenuRaces : a_value; }

        // The drop-down's text without " .Ex": "Race: All" / "Race: Nord" / "Race: Nord +2".
        std::string FilterPreview(int a_tab, int a_filter)
        {
            const auto& picks = g_filters[static_cast<std::size_t>(a_tab)][static_cast<std::size_t>(a_filter)];
            if (picks.empty()) {
                return std::format("{}: All", kFilterNames[a_filter]);
            }
            const auto& first = ValueText(*picks.begin());
            return picks.size() == 1 ? std::format("{}: {}", kFilterNames[a_filter], first.empty() ? "(none)" : first) :
                                       std::format("{}: {} +{}", kFilterNames[a_filter], first.empty() ? "(none)" : first, picks.size() - 1);
        }

        // 0.5.11 (user: longer texts cut off): the drop-down's width - its default, or wider to fit its text (+ " .Ex").
        float FilterWidth(int a_tab, int a_filter)
        {
            const auto  style = GetStyle();
            const float padX = style ? style->FramePadding.x * 2.0f : 8.0f;
            float       text = CalcTextSize(FilterPreview(a_tab, a_filter).c_str()).x;
            if (!g_excluded[static_cast<std::size_t>(a_tab)][static_cast<std::size_t>(a_filter)].empty()) {
                text += CalcTextSize(" .Ex").x;
            }
            return std::max(kFilterWidths[a_filter], text + padX + GetFrameHeight() + 6.0f);
        }

        // One filter drop-down (0.4.221's searchable list: search box at the top, focus in it, scrolls after 8 entries):
        // "All" + every value its tab's rows have (sorted). 0.5.10 (user): right-click a value = Exclude / Include again
        // (several; a red "Excluded" next to it); " .Ex" (red) when something is excluded; the Race filter has "RaceMenu
        // Races" under All. 0.5.11 (user): click = only that value (closes), Ctrl + click = add / remove it, Shift + click =
        // the values from the last clicked one to it (the list stays open); several picked + right-click = Exclude (N).
        void FilterCombo(const std::vector<Logging::Row>& a_rows, int a_tab, int a_filter)
        {
            constexpr int kComboRows = 8;
            auto&         picks = g_filters[static_cast<std::size_t>(a_tab)][static_cast<std::size_t>(a_filter)];
            auto&         excluded = g_excluded[static_cast<std::size_t>(a_tab)][static_cast<std::size_t>(a_filter)];
            const auto    preview = FilterPreview(a_tab, a_filter);
            const auto    at = GetCursorScreenPos();  // the drop-down's top-left: " .Ex" is drawn after its text
            PushID(a_filter);
            const bool open = BeginSolidCombo("##filter", preview.c_str(), FilterWidth(a_tab, a_filter), ImGuiComboFlags_HeightLargest);
            // 0.5.73 (user 2026-12-11): no tooltip on the closed drop-downs
            if (!excluded.empty()) {  // 0.5.11 (user): " .Ex" in red
                const auto  style = GetStyle();
                const float padX = style ? style->FramePadding.x : 4.0f;
                const float padY = style ? style->FramePadding.y : 3.0f;
                const ImVec2 pos{ at.x + padX + CalcTextSize(preview.c_str()).x, at.y + padY };
                ImDrawListManager::AddText(GetWindowDrawList(), pos, ColorConvertFloat4ToU32(kExcludedRed), " .Ex");
            }
            if (!open) {
                PopID();
                return;
            }
            std::set<std::string, decltype([](const std::string& a_l, const std::string& a_r) {
                return std::ranges::lexicographical_compare(a_l, a_r, [](char a, char b) {
                    return std::tolower(static_cast<unsigned char>(a)) < std::tolower(static_cast<unsigned char>(b));
                });
            })>
                values;
            std::unordered_map<std::string, std::size_t> counts;  // 0.5.10 (user): rows per value, shown as "Ally (4)"
            std::size_t                                  raceMenuCount = 0;
            for (const auto& r : a_rows) {
                values.insert(FilterValue(r, a_filter));
                ++counts[FilterValue(r, a_filter)];
                if (a_filter == kFilterMod && !r.pluginLast.empty()) {  // 0.5.33: a replacer's plugin is listed too
                    values.insert(r.pluginLast);
                    ++counts[r.pluginLast];
                }
                raceMenuCount += r.raceMenu ? 1 : 0;
            }
            static std::array<char, 64> search{};
            static std::string          anchor;  // the last value clicked (Shift + click range start)
            const bool                  appearing = IsWindowAppearing();
            if (appearing) {
                search[0] = '\0';
                anchor.clear();
                SetKeyboardFocusHere();
            }
            SetNextItemWidth(-FLT_MIN);
            InputTextWithHint("##filtersearch", "Search... (.Ex = excluded)", search.data(), search.size());  // 0.5.86 (user): no tooltip
            // 0.5.72 (user 2026-12-11): ".Ex" / "excluded" in the search = only the excluded values
            std::string needle = search.data();
            while (!needle.empty() && needle.back() == ' ') {
                needle.pop_back();
            }
            while (!needle.empty() && needle.front() == ' ') {
                needle.erase(needle.begin());
            }
            std::string low;
            for (const char c : needle) {
                low += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            const bool excludedOnly = low == ".ex" || (low.size() >= 4 && std::string_view("excluded").starts_with(low));
            std::vector<const std::string*> shown;
            const std::string               all = "All";
            if (!excludedOnly && Contains(all, search.data())) {
                shown.push_back(&all);
            }
            if (!excludedOnly && a_filter == kFilterRace && Contains(kRaceMenuRaces, search.data())) {  // 0.5.10
                shown.push_back(&kRaceMenuToken);
            }
            for (const auto& value : values) {
                if (excludedOnly ? excluded.contains(value) : Contains(value, search.data())) {
                    shown.push_back(&value);
                }
            }
            const auto  style = GetStyle();
            const float pad = style ? style->WindowPadding.y * 2.0f : 8.0f;
            const int   rows = std::clamp(static_cast<int>(shown.size()), 1, kComboRows);
            BeginChild("##filterlist", ImVec2{ 0.0f, GetTextLineHeightWithSpacing() * static_cast<float>(rows) + pad }, ImGuiChildFlags_Border);
            if (shown.empty()) {
                TextDisabled(excludedOnly ? "Nothing excluded." : "No match.");
            }
            const auto* io = GetIO();
            const bool  ctrl = io && io->KeyCtrl;
            const bool  shift = io && io->KeyShift;
            for (std::size_t i = 0; i < shown.size(); ++i) {
                const auto* value = shown[i];
                const bool  isAll = value == &all;
                const bool  current = isAll ? picks.empty() : picks.contains(*value);
                const bool  out = !isAll && excluded.contains(*value);
                PushID(value->c_str());
                const auto& text = ValueText(*value);
                const auto  count = isAll ? a_rows.size() : *value == kRaceMenuToken ? raceMenuCount : counts[*value];
                const auto  itemLabel = std::format("{} ({})", text.empty() ? "(none)" : text, count);  // 0.5.10
                const float rowWidth = GetContentRegionAvail().x;  // 0.5.72: the row's room (text past it is cut off)
                const bool  pressed = Selectable(itemLabel.c_str(), current, ImGuiSelectableFlags_DontClosePopups);
                // 0.5.72 (user 2026-12-11): a cut-off value shows its whole text on hover
                if (IsItemHovered() && CalcTextSize(itemLabel.c_str()).x + (out ? CalcTextSize(" Excluded").x : 0.0f) > rowWidth) {
                    SolidTooltip(itemLabel.c_str());
                }
                if (pressed) {
                    if (isAll) {
                        picks.clear();
                        CloseCurrentPopup();
                    } else if (shift && !anchor.empty()) {  // the values from the last clicked one to this one
                        const auto from = std::ranges::find_if(shown, [](const std::string* a_v) { return *a_v == anchor; });
                        if (from != shown.end()) {
                            auto a = static_cast<std::size_t>(from - shown.begin());
                            auto b = i;
                            if (a > b) {
                                std::swap(a, b);
                            }
                            for (auto k = a; k <= b; ++k) {
                                if (shown[k] != &all) {
                                    picks.insert(*shown[k]);
                                    excluded.erase(*shown[k]);
                                }
                            }
                        } else {
                            picks.insert(*value);
                            excluded.erase(*value);
                        }
                    } else if (ctrl) {  // add / remove this one
                        if (current) {
                            picks.erase(*value);
                        } else {
                            picks.insert(*value);
                            excluded.erase(*value);
                        }
                        anchor = *value;
                    } else {  // only this one
                        picks = { *value };
                        excluded.erase(*value);  // picking it = it is wanted
                        anchor = *value;
                        CloseCurrentPopup();
                    }
                }
                // 0.5.10 (user): right-click = exclude / include again (All: include everything again); 0.5.11: on a picked
                // value while several are picked = all of them
                if (BeginPopupContextItem("##exclude")) {
                    if (isAll) {
                        if (MenuItem("Include all again", nullptr, false, !excluded.empty())) {
                            excluded.clear();
                        }
                    } else if (out) {
                        if (MenuItem("Include again")) {
                            excluded.erase(*value);
                        }
                    } else if (current && picks.size() > 1) {
                        const auto label = std::format("Exclude ({})", picks.size());
                        if (MenuItem(label.c_str())) {
                            excluded.insert(picks.begin(), picks.end());
                            picks.clear();
                        }
                    } else if (MenuItem("Exclude")) {
                        excluded.insert(*value);
                        picks.erase(*value);
                    }
                    EndPopup();
                }
                if (out) {
                    SameLine();
                    TextColored(kExcludedRed, "Excluded");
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

        // 0.5.13 (user: many actors with the same name - Planter, Stormcloak Soldier, Blackblood Marauder): "Hide Generic
        // Names" (Actors section, kept in the settings file "ui" hideGeneric). Hidden: a row whose NPC record is not Unique
        // and whose name more rows of this tab have. Modified actors and Lazy Followers are never hidden.
        bool HideGeneric() { return Hotkey::GetText("hideGeneric") == "1"; }

        std::vector<const Logging::Row*> SearchRows(const std::vector<Logging::Row>& a_rows, int a_tab)
        {
            KeepFilters();  // 0.5.86: saved filters back once, then saved on change
            auto& filters = g_filters[static_cast<std::size_t>(a_tab)];
            for (int f = 0; f < kFilterCount; ++f) {  // 0.4.273: one row of filters (wraps in a narrow window)
                if (f > 0) {
                    NextToWidth(FilterWidth(a_tab, f));
                }
                FilterCombo(a_rows, a_tab, f);
            }
            auto& excluded = g_excluded[static_cast<std::size_t>(a_tab)];
            if (std::ranges::any_of(filters, [](const std::set<std::string>& a_f) { return !a_f.empty(); }) ||
                std::ranges::any_of(excluded, [](const std::set<std::string>& a_e) { return !a_e.empty(); })) {
                NextTo("Clear filters");
                if (Button("Clear filters")) {
                    for (auto& f : filters) {
                        f.clear();
                    }
                    for (auto& e : excluded) {  // 0.5.10
                        e.clear();
                    }
                }
            }
            SetNextItemWidth(340.0f);
            auto& search = g_logSearch[static_cast<std::size_t>(a_tab)];
            InputTextWithHint("##logsearch", "Search NPC, race, ID, location, mod...", search.data(), search.size());
            if (search[0]) {
                SameLine();
                if (SmallButton("x##clearlog")) {
                    search[0] = '\0';
                }
            }
            const std::string_view           needle = search.data();
            std::vector<const Logging::Row*> shown;
            std::unordered_map<std::string_view, int> names;  // 0.5.13: rows per name (Hide Generic Names)
            const bool                                hideGeneric = HideGeneric();
            if (hideGeneric) {
                for (const auto& r : a_rows) {
                    ++names[r.actor];
                }
            }
            for (const auto& r : a_rows) {
                if (hideGeneric && !r.unique && !r.lf && r.state != "Modified" && names[r.actor] > 1) {
                    continue;
                }
                bool pass = true;
                for (int f = 0; f < kFilterCount && pass; ++f) {
                    const auto& picks = filters[static_cast<std::size_t>(f)];
                    pass = picks.empty() || std::ranges::any_of(picks, [&](const std::string& a_v) { return Matches(r, f, a_v); });  // 0.5.11
                    for (const auto& ex : excluded[static_cast<std::size_t>(f)]) {  // 0.5.10: excluded values
                        pass = pass && !Matches(r, f, ex);
                    }
                }
                if (!pass) {
                    continue;
                }
                if (Contains(r.actor, needle) || Contains(r.sex, needle) || Contains(r.race, needle) || Contains(r.relation, needle) || Contains(r.baseId, needle) ||
                    Contains(r.refId, needle) || Contains(r.location, needle) || Contains(r.state, needle) || Contains(r.plugin, needle) || Contains(r.pluginLast, needle) || Contains(r.lookAddon, needle)) {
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
            if (g_tabNow == 1) {  // 0.5.43: an actor picked in the Find tab goes to Recent
                Logging::NoteRecent(row.ref, row.base);
            }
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
                // 0.5.36 (user): red "Mis." when its saved look names parts / textures that are not installed
                if (!a_row.missing.empty()) {
                    SameLine();
                    TextColored(kMissingRed, "Mis.");
                    if (IsItemHovered()) {
                        std::string tip = std::format("{} part(s) of its saved look aren't installed (right-click > Find Missing Part):", a_row.missing.size());
                        for (std::size_t i = 0; i < a_row.missing.size() && i < 8; ++i) {
                            tip += "\n- " + a_row.missing[i];
                        }
                        if (a_row.missing.size() > 8) {
                            tip += std::format("\n... and {} more", a_row.missing.size() - 8);
                        }
                        SolidTooltip(tip.c_str());
                    }
                }
                break;
            case kColMod:
                // 0.4.273 (user): where the actor comes from. 0.5.102 (user): only that - the blue "> last plugin" of 0.5.33 /
                // 0.5.44 (any override, e.g. an AI patch) is replaced by the NPC Addon column
                TextUnformatted(a_row.plugin.c_str());
                break;
            case kColAddon:
                // 0.5.102 (user): the plugin that really changed its look (empty: none - or not read yet, see the log)
                TextUnformatted(a_row.lookAddon.c_str());
                break;
            case kColFrozen:
                // 0.5.107 (user): frozen now (Freeze NPC Toggle hotkey / right-click) - read live, not from the scan
                if (a_row.ref != 0 && RealMenu::IsFrozen(a_row.ref)) {
                    TextColored(kGreen, "Yes");
                } else {
                    TextUnformatted("No");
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
                // 0.5.43 (user): no hover tooltips on the actor table
                DrawRowMenu(*r, a_rows);
            }
            PopID();
        }

        // One actor table (every tab). The last column stretches to the window's edge (0.4.91: before, the space after
        // the last fixed column looked like an extra empty column). a_empty: text when there are no rows at all.
        // 0.4.212: only the rows in view are drawn (the Find list has thousands).
        // 0.4.273 (user): the user's columns (shown / order); the header row is drawn here: drag a header to move the
        // column, right-click a header for the column menu (replaces ImGui's own "Size column to fit" menu - user).
        // 0.5.10 (user: the few Ally / Friend actors get lost among hundreds of Acquaintance rows): the table sorted by a
        // column - click its header (again = reverse; Actor = back to by name). -1 = by name (the lists' own order).
        int  g_sortColumn = -1;
        bool g_sortDesc = false;

        // A row's text in column a_column (what the cell shows; for sorting).
        const std::string& ColumnText(const Logging::Row& a_row, int a_column)
        {
            switch (a_column) {
            case kColSex:
                return a_row.sex;
            case kColRace:
                return a_row.race;
            case kColRelations:
                return a_row.relation;
            case kColBaseId:
                return a_row.baseId;
            case kColRefId:
                return a_row.refId;
            case kColLocation:
                return a_row.location;
            case kColState:
                return a_row.state;
            case kColMod:
                return a_row.plugin;
            case kColAddon:
                return a_row.lookAddon;
            case kColFrozen: {
                static const std::string yes = "Yes", no = "No";  // 0.5.107
                return a_row.ref != 0 && RealMenu::IsFrozen(a_row.ref) ? yes : no;
            }
            default:
                return a_row.actor;
            }
        }

        void DrawTable(const char* a_id, const std::vector<Logging::Row>& a_rows, const std::vector<const Logging::Row*>& a_unsorted,
            const char* a_empty)
        {
            // 0.5.10: the shown rows in the picked column's order (ties keep the name order); Shift + click ranges follow it
            std::vector<const Logging::Row*> a_shown = a_unsorted;
            if (g_sortColumn > kColActor && g_sortColumn < kColCount) {
                const int  col = g_sortColumn;
                const bool desc = g_sortDesc;
                std::ranges::stable_sort(a_shown, [col, desc](const Logging::Row* a_l, const Logging::Row* a_r) {
                    const auto& l = ColumnText(*a_l, col);
                    const auto& r = ColumnText(*a_r, col);
                    const auto  less = [](const std::string& a, const std::string& b) {
                        return std::ranges::lexicographical_compare(a, b, [](char x, char y) {
                            return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
                        });
                    };
                    return desc ? less(r, l) : less(l, r);
                });
            } else if (g_sortColumn == kColActor && g_sortDesc) {
                std::ranges::reverse(a_shown);
            }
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
                // 0.5.10: the sorted column shows ^ (A-Z) / v (Z-A); the ### part keeps its ID the same
                const auto header = g_sortColumn == column ? std::format("{} {}###hdr", kColumns[column].name, g_sortDesc ? "v" : "^")
                                                           : std::format("{}###hdr", kColumns[column].name);
                TableHeader(header.c_str());
                // 0.5.10: a click (not a drag - that moves the column) sorts by this column, again = reverse
                const auto* io = GetIO();
                if (IsItemHovered() && IsMouseReleased(ImGuiMouseButton_Left) && io && io->MouseDragMaxDistanceSqr[0] < 25.0f) {
                    if (g_sortColumn == column) {
                        g_sortDesc = !g_sortDesc;
                    } else {
                        g_sortColumn = column;
                        g_sortDesc = false;
                    }
                }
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
                SolidTooltip("How far around you to look for NPCs.");
            }
            NextToWidth(CalcTextSize("Scan radius").x);
            AlignTextToFramePadding();
            TextUnformatted("Scan radius");
            const bool scanning = Logging::Scanning();
            NextTo("Scan nearby NPCs");
            BeginDisabled(scanning);
            if (TipButton(scanning ? "Scanning..." : "Scan nearby NPCs",
                    "Finds loaded NPCs within the radius. It also runs by itself when you load a save,\n"
                    "enter a new area or reset an NPC.")) {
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
                SolidTooltip("Back to the default 20 m.");
            }
            if (!g_scannedOnce) {
                g_scannedOnce = true;
                Logging::Scan(Logging::Mode::kArea, g_scanMeters);
            }
            const auto rows = Logging::Rows();
            const auto shown = SearchRows(rows, 0);
            DrawTable("##actors", rows, shown, scanning ? "Scanning..." : "No NPCs found - press Scan nearby NPCs.");
        }

        // Actors > Find tab (0.4.212, user: find any actor in Skyrim): every actor reference the game holds, loaded or
        // not. Right-click: teleport. 0.5.35 (user: 'why a Find All Actors button - do it when I go to the tab'): made each
        // time the tab is opened (not drawn for 0.5 s before = just switched to it / the menu just opened) - no button.
        void DrawFindTab()
        {
            const bool  scanning = Logging::ScanningAll();
            static auto lastDrawn = std::chrono::steady_clock::time_point{};
            const auto  now = std::chrono::steady_clock::now();
            if (now - lastDrawn > std::chrono::milliseconds(500) && !scanning) {
                Logging::ScanAll();
            }
            lastDrawn = now;
            g_allOnce = true;
            // 0.5.56 (user): the hint line above the filters removed (the table says "Looking..." while it runs)
            const auto rows = Logging::AllRows();
            const auto shown = SearchRows(rows, 1);
            DrawTable("##findall", rows, shown, scanning ? "Looking..." : "No NPCs found.");
        }

        // Actors > Modified tab (0.4.91, user): every Modified NPC in the game, loaded or not (made after a load, a
        // reset, a session, or Refresh - not every frame).
        void DrawModifiedTab()
        {
            const bool scanning = Logging::ScanningModified();
            BeginDisabled(scanning);
            if (TipButton(scanning ? "Looking..." : "Refresh",
                    "Lists every NPC whose look you changed with this mod, wherever they are. It also updates\n"
                    "by itself when you load a save, reset an NPC or close RaceMenu on an NPC.")) {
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

        // Actors > Recent tab (0.5.43, user: 'find their recent NPC they searched for or edited last time'): the last 30 NPCs
        // opened in RaceMenu or picked in the Find tab (kept between game runs), newest first; made each time the tab opens.
        void DrawRecentTab()
        {
            const bool  scanning = Logging::ScanningRecent();
            static auto lastDrawn = std::chrono::steady_clock::time_point{};
            const auto  now = std::chrono::steady_clock::now();
            if (now - lastDrawn > std::chrono::milliseconds(500) && !scanning) {
                Logging::ScanRecent();
            }
            lastDrawn = now;
            // 0.5.56 (user): the hint line above the filters removed
            const auto rows = Logging::RecentRows();
            const auto shown = SearchRows(rows, 3);
            DrawTable("##recent", rows, shown, scanning ? "Looking..." : "No recent NPCs yet.");
        }

        // Logging page, Actors (0.4.84; 0.4.91 tabs Scan / Modified; 0.4.212 Find). A click on a row makes that actor the target.
        void DrawActors()
        {
            Section("NPCs");
            bool hide = HideGeneric();  // 0.5.13 (user)
            if (Checkbox("Hide Generic Names", &hide)) {
                Hotkey::SetText("hideGeneric", hide ? "1" : "0");
            }
            if (IsItemHovered()) {
                SolidTooltip("Hides NPCs with shared, generic names (Planter, Stormcloak Soldier, Blackblood Marauder...).\n"
                             "Named NPCs, Modified NPCs and Lazy Followers are always shown.");
            }
            DrawMissingWindow();  // 0.5.36
            if (!BeginTabBar("##actortabs")) {
                return;
            }
            if (BeginTabItem("Scan")) {
                g_tabNow = 0;
                DrawScanTab();
                EndTabItem();
            }
            if (BeginTabItem("Find")) {
                g_tabNow = 1;
                DrawFindTab();
                EndTabItem();
            }
            if (BeginTabItem("Recent")) {  // 0.5.43 (user)
                g_tabNow = 3;
                DrawRecentTab();
                EndTabItem();
            }
            if (BeginTabItem("Modified")) {
                g_tabNow = 2;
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
            Section("Plugin Status");  // 0.5.12 (user): capital S
            const auto ver = REL::Module::get().version();
            Text("ShowRaceMenu NPC %s - Skyrim %u.%u.%u", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string(".").c_str(), ver.major(),
                ver.minor(), ver.patch());
            // 0.5.56 (user): the warning count first (no tooltip), then Compatible Mods
            const auto rows = Status::Rows();
            if (rows.empty()) {
                TextColored(ImVec4{ 0.45f, 0.85f, 0.45f, 1.0f }, "Everything on - no warnings since the game started.");
            } else {
                const auto errors = std::ranges::count_if(rows, [](const Status::Row& r) { return r.error; });
                TextColored(ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f }, "%zu warning(s), %zu error(s) since the game started - details in SKSE\\ShowRaceMenuNPC.log",
                    rows.size() - static_cast<std::size_t>(errors), static_cast<std::size_t>(errors));
            }
            // 0.4.173: the mods this plugin has its own handling for (green = installed, grey = not: that part does nothing)
            if (TreeNode("##statusmods", "Compatible Mods")) {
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
                        SolidTooltip("ShowRaceMenu NPC doesn't know this RaceMenu add-on. With RaceMenu open on an NPC,\n"
                                     "it might change you instead of the NPC. If it does, please report it.");
                    }
                }
                TreePop();
            }
            if (!rows.empty() && TreeNode("##statusrows", "Warning")) {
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
            // 0.5.2 (user): the Target and RaceMenu sections are gone (Actors list right-click / hotkeys do the same)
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
                if (TipButton("Stop RaceMenu Queue", "Cancels the NPCs still waiting in line. If RaceMenu is open now, it stays open.")) {
                    Edit::StopQueue();
                }
            }

            // 0.4.180 (user): the Yes / No boxes can be turned off
            Section("Options", true);  // 0.4.227 (user): was "Confirm boxes"
            OptionBox("Ask before Loading / Saving a RaceMenu Preset",
                "Asks Yes / No before Load Preset and Save Preset in RaceMenu's Presets tab.", Hotkey::Option::kConfirmPresets);
            OptionBox("Ask before Importing / Exporting a RaceMenu Head (Sculpt)",
                "Asks Yes / No before Import Head and Export Head in RaceMenu's Sculpt tab.", Hotkey::Option::kConfirmSculpt);
            // 0.4.227 (user)
            OptionBox("Keep Modified NPC into a New Save",
                "On: NPCs you've edited keep their new look when you start a new game.\n"
                "Off: a new game starts every NPC with its original look. Your edits come back when you\n"
                "load a save that has them. Lazy Followers presets aren't touched.",
                Hotkey::Option::kKeepLooksNewGame);
            // 0.4.279 (user: from Lazy Followers NG)
            OptionBox("Full Inventory Player",
                "Your inventory (and your side of Open NPC Inventory) shows every item you carry, including\n"
                "hidden ones like skins and mod items. Off: the normal list. Works on Skyrim SE 1.5.97, AE 1.6 and 1.7.104.",
                Hotkey::Option::kFullInvPlayer);
            OptionBox("Full Inventory NPC",
                "The NPC's side of Open NPC Inventory shows every item it carries, including worn outfit pieces\n"
                "and hidden items. Off: the normal list, like trading with a follower. Works on Skyrim SE 1.5.97, AE 1.6 and 1.7.104.",
                Hotkey::Option::kFullInvNpc);
            // 0.5.40 (user): back, after Done only
            OptionBox("Auto Save after Done",
                "On: the game saves after you click Done on an NPC you changed, so the edit isn't lost if you\n"
                "load an older save or the game crashes. Only the mod's last 3 auto saves are kept; your own\n"
                "saves are never touched. No save after Leave, or Done without changes. Off by default.",
                Hotkey::Option::kAutoSave);
            // 0.5.11 (user): every Modified NPC reset before the mod is removed (a removed DLL can't do it)
            {
                const auto state = Logging::UninstallState();
                BeginDisabled(state == Logging::Uninstall::kProcessing || RealMenu::Active());
                if (Button("Uninstall Mod")) {
                    Logging::UninstallAll();
                }
                EndDisabled();
                if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    SolidTooltip("Run this before removing ShowRaceMenu NPC. It gives every Modified NPC its original look\n"
                                 "back (one every 2 seconds), then saves the game when you close this window. After that,\n"
                                 "quit and remove the mod. NPCs that aren't loaded right now are skipped - the text says\n"
                                 "how many, so go near them and press it again.");
                }
                if (state == Logging::Uninstall::kProcessing) {
                    SameLine();
                    TextColored(kOrange, "Processing...");
                } else if (state == Logging::Uninstall::kDone) {
                    SameLine();
                    TextColored(kGreen, "Done");
                    SameLine();  // 0.5.11 (user): then a game save - made once this window is closed
                    if (Logging::UninstallSaved()) {
                        TextColored(kGreen, "- game saved");
                    } else {
                        TextColored(kOrange, "- saving when you close this window...");
                    }
                    if (const auto skipped = Logging::UninstallSkipped(); skipped > 0) {
                        SameLine();
                        TextColored(kOrange, "(%zu not reset - go near them, then press again)", skipped);
                    }
                }
            }

            DrawStatus();  // 0.4.173
            DrawActors();
        }

        // The Hotkeys page (was "Edit NPC"; 0.4.84 Target / RaceMenu moved to Logging).
        void __stdcall RenderHotkeys()
        {
            Section("Hotkeys", true);
            HotkeyRow("Open Window", "Opens or closes this mod's window. Esc or the X closes it too.",
                Hotkey::Key::kOpenWindow);  // 0.4.217
            // 0.5.121 (user): was "Show RaceMenu"
            HotkeyRow("ShowRaceMenu Player", "Opens RaceMenu on your own character (same as the console's showracemenu).", Hotkey::Key::kPlayerMenu);
            HotkeyRow("Open NPC Inventory",  // 0.5.121 (user): was "Open Inventory"
                "Opens the inventory of the NPC you're looking at, so you can take or give items like with\n"
                "a follower. Works on any living NPC nearby. Press again to close it.\n"
                "Full Inventory options are on the Logging page.",
                Hotkey::Key::kOpenInventory);  // 0.4.279
            HotkeyRow("Inventory Equip Toggle",  // 0.5.121 (user): was "Equip / Unequip Key"
                "Hold this and click an item (or press Take / Give) in an NPC's trade window. On the NPC's side,\n"
                "the NPC equips or unequips it; on your side, the item is given to the NPC and equipped.\n"
                "Works for weapons, armor, ammo and torches. Ctrl, Shift or Alt alone can be used.\n"
                "Default: Ctrl. Clear turns it off.",
                Hotkey::Key::kEquipKey);  // 0.5.7
            HotkeyRow("ShowRaceMenu NPC",  // 0.5.121 (user): was "Show RaceMenu on NPC"
                "Opens RaceMenu on the NPC you're looking at.", Hotkey::Key::kNpcMenu);
            // 0.4.177: one reset key (the old 'Reset NPC' key, if set in the file, does the same)
            HotkeyRow("Reset NPC",
                "Gives the NPC you're looking at its original look back (same as Reset NPC on the Logging page).\n"
                "Lazy Followers get the Lazy Followers reset.",
                Hotkey::Key::kRestore);
            HotkeyRow("Stop RaceMenu Queue",
                "Cancels the NPCs still waiting in the RaceMenu queue. If RaceMenu is open now, it stays open.\n"
                "Works any time.",
                Hotkey::Key::kStopQueue);  // 0.5.8 (user)
            HotkeyRow("Freeze NPC Toggle",
                "Keeps the NPC you're looking at (or the closest one in front of you, up to 6 m) standing still,\n"
                "so it's easy to target. Press again on that NPC to let it go. It stays frozen while you edit\n"
                "it in RaceMenu.",
                Hotkey::Key::kFreeze);  // 0.5.39 (user)
            Section("Hotkeys when RaceMenu is Open");  // 0.5.39 (user): the in-menu keys under their own heading
            HotkeyRow("RaceMenu Reset Current Look",  // 0.5.120 (user): was "RaceMenu Reset Look"; Default Race/Sex Reset row removed
                "Only while RaceMenu is open (on you or an NPC). Undoes everything since the menu opened:\n"
                "sex, race and look go back to how they were. The menu stays open (Leave does the same and\n"
                "closes it). After a race or sex change this takes a few seconds, so don't press anything meanwhile.",
                Hotkey::Key::kRaceReset);
            HotkeyRow("RaceMenu Leave",
                "Only while RaceMenu is open (on you or an NPC). Undoes everything since the menu opened and\n"
                "closes it, like Done without the name box. Takes a few seconds, so don't press anything meanwhile.",
                Hotkey::Key::kLeaveUndo);
            HotkeyRow("RaceMenu Undo",
                "Only while RaceMenu is open (on you or an NPC). Goes back one step, up to 100 per session.\n"
                "Each slider value you stop on counts as a step. Race, sex, presets, colours, makeup and paints\n"
                "can be undone too (race and sex take a few seconds). Sculpt edits can't be undone here.",
                Hotkey::Key::kUndo);  // 0.4.191
            HotkeyRow("RaceMenu Redo",
                "Only while RaceMenu is open. Redoes a step you undid. Making a new change clears the redo steps.",
                Hotkey::Key::kRedo);
            HotkeyRow("RaceMenu Outfit Toggle",
                "Only while RaceMenu is open (on you or an NPC). Takes off all worn armor; press again to put it\n"
                "back on. Everything goes back on when the menu closes.",
                Hotkey::Key::kOutfit);  // 0.5.39 (user)
            HotkeyRow("RaceMenu Helmet Toggle",  // 0.5.55 (user): was "Helmet Toggle"
                "Only while RaceMenu is open (on you or an NPC). Takes off the helmet, hood or circlet; press\n"
                "again to put it back on. It goes back on when the menu closes.",
                Hotkey::Key::kHelmet);  // 0.5.45 (user)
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

        // 0.5.53 (user: "Open RaceMenu / Open Inventory ... should open it up, close the SKSE Menu"): our window and SKSE
        // Menu Framework's main window closed; a pending RaceMenu open runs (it waits for the close). Main thread.
        void CloseMenus()
        {
            SetWindowOpen(false);
            if (auto main = SKSEMenuFramework::GetMainWindow(); main && main->IsOpen.exchange(false)) {
                logger::info("Logging: SKSE Menu Framework window closed (an action from the Actors list)");
                Edit::OnFrameworkClosed();  // once: it takes its pending flags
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
