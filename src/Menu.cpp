// Menu - draws the "ShowRaceMenu NPC" pages in SKSE Menu Framework. Logging (0.4.84): target row (crosshair / console
// pick), the button that opens the real RaceMenu on that NPC, Reset Lazy Follower / Reset NPC, and the Actors table
// (scan by cell / area, search; a row click picks the target). Hotkeys (was "Edit NPC"): the hotkeys. Same look as the
// user's other SMF mods: blue section headings, help text in solid tooltips. Drawing runs on SMF's render thread;
// actions are queued to the main thread (Edit, Logging).

#include "Menu.h"

#include "Edit.h"
#include "Hotkey.h"
#include "Inventory.h"
#include "Logging.h"
#include "LookFiles.h"
#include "LookGuard.h"
#include "RealMenu.h"
#include "SharePack.h"
#include "Status.h"
#include "Teleport.h"

#include <charconv>
#include <set>

using namespace ImGuiMCP;

namespace Menu
{
    namespace
    {
        constexpr const char* kNpcSection = "NPCs";  // heading of the table's section on the Logging page
        constexpr ImVec4 kSectionBlue{ 0.40f, 0.70f, 1.00f, 1.0f };
        constexpr ImVec4 kValueBlue{ 0.55f, 0.85f, 1.00f, 1.0f };
        constexpr ImVec4 kGreen{ 0.45f, 0.85f, 0.45f, 1.0f };
        constexpr ImVec4 kMissingRed{ 1.0f, 0.35f, 0.35f, 1.0f };  // missing parts
        constexpr ImVec4 kOrange{ 1.0f, 0.65f, 0.20f, 1.0f };      // Clean Everything "Processing..."

        // The "Export NPCs" box - opened by the Modified tab's button or a row's right-click, drawn by DrawActors.
        bool                    g_openExport = false;
        std::set<std::string>   g_importSelected;        // selected rows of the Import tab (ImportRow::key)
        std::string             g_importAnchor;          // the last clicked one
        // The "Delete Pack" box: the pack it asks about.
        bool                    g_openDeletePack = false;
        std::vector<std::pair<RE::FormID, std::string>> g_removeNpcs;  // Send Back's question: NPCs with no place to go back to, their names
        bool                                            g_openRemove = false;
        std::string             g_deletePack, g_deletePackName;  // path, name
        std::size_t             g_deletePackCount = 0;           // its NPCs
        std::vector<RE::FormID> g_exportNpcs;           // NPC records the "Export NPCs" box saves
        std::string             g_exportFirst;          // name of the first one
        std::size_t             g_exportFollowers = 0;  // Lazy Followers left out
        constexpr float  kDefaultMeters = 20.0f;  // Scan radius default (Reset)
        constexpr float  kResetWidth = 60.0f;

        // Every tooltip: a solid background instead of the theme's see-through popup colour.
        // a_more: drawn under the text, not wrapped.
        void SolidTooltip(const char* a_text, const std::function<void()>& a_more = {})
        {
            ImVec4 bg{ 0.10f, 0.10f, 0.10f, 1.0f };
            if (auto c = GetStyleColorVec4(ImGuiCol_PopupBg)) {
                bg = *c;
            }
            bg.w = 1.0f;
            PushStyleColor(ImGuiCol_PopupBg, bg);
            // Wrapped at about 40 characters' width
            if (BeginTooltip()) {
                PushTextWrapPos(GetFontSize() * 36.0f);
                TextUnformatted(a_text);
                PopTextWrapPos();
                if (a_more) {
                    a_more();
                }
                EndTooltip();
            }
            PopStyleColor();
        }

        // One missing part: "Hair - KSHairdosSMP.esp isn't enabled or missing data", the plugin in red.
        void MissingLine(const MissingPart& a_part)
        {
            Text("%s - ", a_part.kind.c_str());
            SameLine(0.0f, 0.0f);
            if (!a_part.plugin.empty()) {
                TextColored(kMissingRed, "%s", a_part.plugin.c_str());
                SameLine(0.0f, 0.0f);
            }
            TextUnformatted(a_part.text.c_str());
        }

        // A held back look for the orange line: "Cubbi (FE01E80A)", the ID as the list shows it (without its load order digits when
        // the plugin is not there).
        std::string HeldBackName(const std::string& a_look)
        {
            const auto name = LookFiles::NpcName(a_look);
            const auto [plugin, id] = LookFiles::NpcId(a_look);
            if (id.empty()) {
                return name;
            }
            auto       data = RE::TESDataHandler::GetSingleton();
            const auto full = data ? data->LookupFormID(static_cast<RE::FormID>(std::strtoul(id.c_str(), nullptr, 16)), plugin) : 0;
            return full ? std::format("{} ({:08X})", name, full) : std::format("{} ({})", name, id);
        }

        // The words for one actor from its Sex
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

        // right-click menus with a solid background (the theme's popup colour is see-through).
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

        // Where the settings file keeps that a section is closed, and whether it is.
        std::string ClosedKey(std::string_view a_title) { return std::format("closed{}", a_title); }
        bool        SectionClosed(std::string_view a_title) { return Hotkey::GetText(ClosedKey(a_title)) == "1"; }

        // The same heading with an arrow: a click on it hides or shows what is under it. Kept in the settings file, open at first, and
        // the same in the mod's own window and the menu framework's. False: hidden, draw nothing more of the section.
        bool FoldSection(const char* a_title, bool a_first = false, const std::string& a_note = {})
        {
            if (!a_first) {
                Spacing();
            }
            const bool was = !SectionClosed(a_title);
            SetNextItemOpen(was, ImGuiCond_Always);
            PushStyleColor(ImGuiCol_Text, kSectionBlue);
            const bool open = TreeNodeEx(a_title, ImGuiTreeNodeFlags_NoTreePushOnOpen);
            PopStyleColor();
            if (open != was) {
                Hotkey::SetText(ClosedKey(a_title), open ? "0" : "1");
            }
            if (!open && !a_note.empty()) {
                SameLine();
                TextColored(ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f }, "%s", a_note.c_str());
            }
            Separator();
            return open;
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

        // A small box (opened with OpenPopup(a_id), a_id = "Title##id") on a solid background. A plain popup, not a modal one: that
        // greys out the whole window behind it. Closes with a click beside it. True: draw its content, then EndPopup.
        bool BeginBox(const char* a_id)
        {
            ImVec4 bg{ 0.10f, 0.10f, 0.10f, 1.0f };
            if (const auto color = GetStyleColorVec4(ImGuiCol_PopupBg)) {
                bg = *color;
            }
            bg.w = 1.0f;
            PushStyleColor(ImGuiCol_PopupBg, bg);
            const bool open = BeginPopup(a_id, ImGuiWindowFlags_AlwaysAutoResize);
            PopStyleColor();
            if (open) {
                const std::string_view title(a_id);
                TextColored(kValueBlue, "%.*s", static_cast<int>(title.substr(0, title.find("##")).size()), a_id);
                Separator();
            }
            return open;
        }

        // "Yes" and "No" of every box have one size: as wide as the longer one needs.
        ImVec2 YesNoSize()
        {
            const auto* style = GetStyle();
            return ImVec2{ std::max(CalcTextSize("Yes").x, CalcTextSize("No").x) + (style ? style->FramePadding.x : 4.0f) * 2.0f + 12.0f, 0.0f };
        }

        // An on / off option as a checkbox with a tooltip (saved at once).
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

        // A Hotkeys row: label, the key button (click, then press a key; Esc cancels), Clear, and Reset (Safe Mode only).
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
            const auto label = (capturing ? std::string("Press a Key...") : Hotkey::Name(key)) + "###" + a_label;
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
            if (a_key != Hotkey::Key::kSafeMode) {
                return;
            }
            const auto def = Hotkey::Default(a_key);
            SameLine();
            BeginDisabled(!capturing && key.vk == def.vk && key.mods == def.mods);
            if (Button((std::string("Reset##") + a_label).c_str())) {
                Hotkey::CancelCapture();
                Hotkey::Set(a_key, def);
            }
            EndDisabled();
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip(std::format("Back to {}", Hotkey::Name(def)).c_str());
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
        bool                  g_allOnce = false;  // Find
        std::array<std::array<char, 64>, 4> g_logSearch{};  // one search text per tab (Scan, Find, Modified, Recent)
        // Ctrl / Shift as the keyboard has it. The menu framework misses the key's release when its window closes or loses the focus
        // meanwhile, and every click after that counted as one with Ctrl.
        bool KeyHeld(int a_vk) { return (GetAsyncKeyState(a_vk) & 0x8000) != 0; }

        bool g_rowItemPicked = false;  // an item of a row's right-click menu was picked just now

        // An item of a row's right-click menu.
        bool RowItem(const char* a_label, const char* a_shortcut = nullptr, bool a_selected = false, bool a_enabled = true)
        {
            const bool picked = MenuItem(a_label, a_shortcut, a_selected, a_enabled);
            g_rowItemPicked = g_rowItemPicked || picked;
            return picked;
        }

        std::set<std::string> g_selected;  // selected rows (RowKey), shared by the tabs
        std::string           g_anchor;    // the last clicked row (Shift + click range)
        int g_tabNow = 0;  // the Actors tab being drawn (0 Scan, 1 Find, 2 Modified, 3 Recent)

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

        // The selected rows: their placed actors (a_refs) and 'not placed' bases (a_places; Teleport to Me places one).
        std::size_t SelectedRows(const std::vector<Logging::Row>& a_rows, std::vector<RE::FormID>& a_refs, std::vector<RE::FormID>& a_places)
        {
            auto&       refs = a_refs;
            auto&       places = a_places;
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
            return count;
        }

        // The NPC record of a row with no actor in the game, for the items that work on a copy of it (0 = it has one / a Lazy Follower).
        RE::FormID UnplacedOf(const Logging::Row& a_row)
        {
            return a_row.ref == 0 && !a_row.lf ? a_row.base : 0;
        }

        // Open RaceMenu item (one NPC, several in a queue, or one brought here first).
        void OpenRaceMenuItem(const Logging::Row& a_row, const std::vector<Logging::Row>& a_rows, std::size_t a_count)
        {
            const auto count = a_count;
            // Open RaceMenu on the right-clicked actor - she becomes the target, RaceMenu opens on her
            // when this window closes (like the Target section's "Open RaceMenu on NPC")
            // Several selected -> "Open RaceMenu (N)": the loaded ones open one after the other (Edit queue)
            std::vector<RE::FormID> openIds;
            if (count > 1) {
                for (const auto& r : a_rows) {
                    if (g_selected.contains(RowKey(r)) && r.ref != 0 && r.ref != 0x14 && r.loaded && r.unsupported.empty()) {
                        openIds.push_back(r.ref);
                    }
                }
            } else if (a_row.ref != 0 && a_row.ref != 0x14 && a_row.loaded && a_row.unsupported.empty()) {
                openIds.push_back(a_row.ref);
            }
            // One actor that is not loaded but placed
            // in the world is brought to you, edited, and sent back when RaceMenu closes (RaceMenu needs her 3D)
            const bool notNear = count <= 1 && openIds.empty() && a_row.ref != 0 && a_row.ref != 0x14 && !a_row.loaded && a_row.unsupported.empty();
            auto       uiOpen = RE::UI::GetSingleton();  // not from inside RaceMenu (the window opens there now)
            // One with no actor in the game: a copy is placed for it, and taken out again after
            const auto unplaced = count <= 1 && a_row.unsupported.empty() ? UnplacedOf(a_row) : 0;
            const bool canOpen = (!openIds.empty() || notNear || unplaced) && !RealMenu::Active() && !Edit::OpenPending() &&
                                 !(uiOpen && uiOpen->IsMenuOpen(RE::RaceSexMenu::MENU_NAME));
            const auto pr = PronFor(a_row.sex, count > 1);  // he / she / they
            const auto openLabel = count > 1 ? std::format("Open RaceMenu ({})", openIds.size()) :
                                   notNear || unplaced ? std::format("Open RaceMenu (brings {} here)", pr.obj) :
                                               std::string("Open RaceMenu");
            if (RowItem(openLabel.c_str(), nullptr, false, canOpen)) {
                if (notNear || unplaced) {
                    SKSE::GetTaskInterface()->AddTask([ref = notNear ? a_row.ref : unplaced]() { Edit::RequestOpenFar(ref); });
                } else {
                    SKSE::GetTaskInterface()->AddTask([openIds]() { Edit::RequestOpenQueue(openIds); });
                }
                // The menu closes by itself, RaceMenu opens (after the request above is queued)
                SKSE::GetTaskInterface()->AddTask([]() { CloseMenus(); });
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const auto tip =
                    count <= 1 && a_row.unsupported == RealMenu::kMadeWhilePlaying
                        ? std::string("Random NPCs like bandits and guards can't be edited. The game keeps them in your save,\n"
                                      "so an edited look would stay there even without this mod. Reset NPC still works.")
                    : count <= 1 && !a_row.unsupported.empty()  // greyed out, says why
                        ? std::format("Not supported: {} face uses its own head parts from {}.\n"
                                      "RaceMenu can't edit those. The sliders, mouth and hair would break.", pr.poss, a_row.unsupported)
                    : notNear && !RealMenu::Active() && !Edit::OpenPending()
                        ? std::format("{0} isn't nearby, so {1} is brought to you first. RaceMenu opens on {2},\n"
                                      "and when you're done {1} goes back to where {1} was. Save your game first.",
                              pr.Subj, pr.subj, pr.obj)
                    : unplaced && !RealMenu::Active() && !Edit::OpenPending()
                        ? std::format("{0} isn't in the world right now, so a copy of {1} is placed next to you. RaceMenu opens on it,\n"
                                      "and the copy goes away when you're done. {0} keeps the new look. Save your game first.", pr.Subj, pr.obj)
                    : openIds.empty() && !notNear && !unplaced ? (count > 1 ? std::string("None of them are near you. Go to them first, or open them one at a time.")
                                                               : std::format("This NPC isn't placed in the world yet. Use Teleport to Me to place {0} first.", pr.obj))
                    : RealMenu::Active() ? std::string("RaceMenu is already open on an NPC.")
                    : Edit::OpenPending() ? std::string("RaceMenu is already waiting to open when you close this window.")
                    : openIds.size() > 1 ? std::string("Opens RaceMenu on each selected NPC near you, one after another.\n"
                                                       "The next one opens about 2 seconds after you close the last.\n"
                                                       "Open this window in between to stop. Save your game first.")
                                         : std::format("Closes this window and opens RaceMenu on {0}.\n"
                                                       "Save your game first.", pr.obj);
                SolidTooltip(tip.c_str());
            }
        }

        // Open Inventory item.
        void OpenInventoryItem(const Logging::Row& a_row, std::size_t a_count)
        {
            const auto count = a_count;
            const auto pr = PronFor(a_row.sex, count > 1);  // he / she / they
            // Open Inventory on the right-clicked actor (its inventory as a trade window, like the Open
            // Inventory hotkey) - opens once this window is closed, so the window is not on top of it
            {
                auto       uiInv = RE::UI::GetSingleton();
                const auto unplaced = UnplacedOf(a_row);
                const bool canInv = count <= 1 && (a_row.ref != 0 || unplaced) && !RealMenu::Active() && !(uiInv && uiInv->IsMenuOpen(RE::RaceSexMenu::MENU_NAME));
                if (RowItem("Open Inventory", nullptr, false, canInv)) {
                    logger::info("Logging: right-click Open Inventory on {:08X} - opens when the window closes", unplaced ? unplaced : a_row.ref);
                    std::thread([ref = a_row.ref, unplaced]() {
                        for (int i = 0; i < 600 && SKSEMenuFramework::IsAnyBlockingWindowOpened(); ++i) {  // up to 60 s
                            std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        }
                        if (unplaced) {  // the copy stays: what it is given would go with it
                            Teleport::PlaceThen(unplaced, [](RE::Actor* a_actor) { Inventory::Open(a_actor); }, 0, "its inventory");
                            return;
                        }
                        SKSE::GetTaskInterface()->AddTask([ref]() {
                            if (auto actor = RE::TESForm::LookupByID<RE::Actor>(ref)) {
                                Inventory::Open(actor);
                            }
                        });
                    }).detach();
                    SKSE::GetTaskInterface()->AddTask([]() { CloseMenus(); });  // the menu closes by itself
                }
                if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    const auto tip = count > 1 ? std::string("Works on one NPC at a time. Right-click a single row.")
                                     : a_row.ref == 0 && !unplaced ? std::string("This NPC isn't placed in the world.")
                                     : RealMenu::Active() || (uiInv && uiInv->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) ? std::string("Not while RaceMenu is open.")
                                     : unplaced ? std::format("{0} isn't in the world right now, so a copy of {1} is placed next to you and stays there.\n"
                                                              "Closes this window and opens the copy's inventory. Send Back removes the copy and its items.", pr.Subj, pr.obj)
                                     : std::format("Closes this window and opens {} inventory so you can take or give items.", pr.poss);
                    SolidTooltip(tip.c_str());
                }
            }
        }

        // Teleport to Me / Send Back / Teleport to NPC items.
        // a_alive: a_refs without the dead ones (Teleport to Me leaves bodies where they are).
        void TeleportItems(const Logging::Row& a_row, const std::vector<Logging::Row>& a_rows, std::size_t a_count, const std::vector<RE::FormID>& a_refs, const std::vector<RE::FormID>& a_alive,
            const std::vector<RE::FormID>& a_places)
        {
            const auto  count = a_count;
            const auto& refs = a_refs;
            const auto& places = a_places;
            const auto  pr = PronFor(a_row.sex, count > 1);  // he / she / they
            // The window opens in RaceMenu now - no teleports while it is open (the edited actor / camera would move)
            auto       ui = RE::UI::GetSingleton();
            const bool inMenu = RealMenu::Active() || (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME));
            const auto moving = a_alive.size() + places.size();
            const auto here = moving > 1 ? std::format("Teleport to Me ({})", moving) : std::string("Teleport to Me");
            if (RowItem(here.c_str(), nullptr, false, moving > 0 && !inMenu)) {
                Teleport::ToPlayer(a_alive);
                Teleport::PlaceAtPlayer(places);
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const auto tip = inMenu         ? std::string("Not while RaceMenu is open.")
                                 : moving == 0 && !refs.empty() ? std::string(count > 1 ? "Can't teleport: they're all dead." : "Can't teleport: this NPC is dead.")
                                 : moving == 0  ? std::string("Can't teleport: this NPC isn't placed in the world.")
                                 : places.empty() ? std::string("Brings the selected NPC(s) to you.")
                                                  : std::string("Brings the selected NPC(s) to you. If one isn't in the world yet, a new copy is placed\n"
                                                                "next to you, like the console's placeatme. You get a new copy every time, and\n"
                                                                "leveled NPCs may look different each time.");
                SolidTooltip(tip.c_str());
            }
            // Send Back - where they stood before Teleport to Me (else their own editor location)
            const auto back = refs.size() > 1 ? std::format("Send Back ({})", refs.size()) : std::string("Send Back");
            if (RowItem(back.c_str(), nullptr, false, !refs.empty() && !inMenu)) {
                std::vector<RE::FormID> home;
                g_removeNpcs.clear();
                for (const auto id : refs) {
                    if (!Teleport::HasNoPlace(id)) {
                        home.push_back(id);
                        continue;
                    }
                    const auto row = std::ranges::find(a_rows, id, &Logging::Row::ref);
                    g_removeNpcs.emplace_back(id, row != a_rows.end() ? row->actor : std::string("?"));
                }
                if (!home.empty()) {
                    Teleport::SendBack(home);
                }
                g_openRemove = !g_removeNpcs.empty();
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const bool kept = std::ranges::all_of(refs, [](RE::FormID id) { return Teleport::HasSpot(id); });
                const auto tip = refs.empty() ? std::string("This NPC isn't in the world right now, so there's nobody to send back.")
                                 : kept       ? std::string("Sends the selected NPC(s) back to where they stood before Teleport to Me.")
                                              : std::format("Sends the selected NPC(s) back to where they stood before Teleport to Me.\n"
                                                            "One you haven't teleported since starting the game goes to {0} usual spot.", pr.poss);
                SolidTooltip(tip.c_str());
            }
            const auto to = std::format("Teleport to {}", count > 1 ? a_row.actor : std::string("NPC"));
            if (RowItem(to.c_str(), nullptr, false, a_row.ref != 0 && !inMenu)) {
                Teleport::PlayerTo(a_row.ref);
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const auto tip = inMenu ? std::string("Not while RaceMenu is open.") : a_row.ref == 0 ? std::string("This NPC isn't in the world right now, so there's no place to go to. Teleport to Me works.")
                                                : std::string("Takes you to the NPC you right-clicked.");
                SolidTooltip(tip.c_str());
            }
        }

        // Freeze NPC Toggle item.
        void FreezeItem(const Logging::Row& a_row, const std::vector<Logging::Row>& a_rows, std::size_t a_count)
        {
            const auto count = a_count;
            // The Freeze NPC Toggle hotkey's hold from the table - every selected NPC that is loaded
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
                if (RowItem(label.c_str(), nullptr, false, !loaded.empty())) {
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
                                                : "Stops the NPC and its animations, like the Freeze NPC Toggle hotkey. Use it again to let it go.\n"
                                                  "NPCs also unfreeze when you go to another area.");
                }
            }
        }

        // A row "Export" can take: edited, a record of a plugin, not a Lazy Follower (its look is a preset of that mod).
        bool CanExport(const Logging::Row& a_row)
        {
            return a_row.state == "Modified" && !a_row.lf && a_row.record != 0 && a_row.record < 0xFF000000;
        }

        // Opens the "Export NPCs" box for the rows of a_rows that can be exported.
        void AskExport(const std::vector<const Logging::Row*>& a_rows)
        {
            g_exportNpcs.clear();
            g_exportFollowers = 0;
            std::set<RE::FormID> listed;  // several placed copies share one record
            for (const auto* r : a_rows) {
                if (!listed.insert(r->record).second) {
                    continue;
                }
                if (CanExport(*r)) {
                    if (g_exportNpcs.empty()) {
                        g_exportFirst = r->actor;
                    }
                    g_exportNpcs.push_back(r->record);
                } else if (r->lf && r->state == "Modified") {
                    ++g_exportFollowers;
                }
            }
            g_openExport = !g_exportNpcs.empty();
        }

        // Right-click "Export": the clicked NPC, or the selected ones. Not there when none of them is edited.
        void ExportItem(const Logging::Row& a_row, const std::vector<Logging::Row>& a_rows, std::size_t a_count)
        {
            std::vector<const Logging::Row*> rows;
            for (const auto& r : a_rows) {
                if (a_count > 1 && g_selected.contains(RowKey(r))) {
                    rows.push_back(&r);
                }
            }
            if (a_count <= 1) {
                rows.push_back(&a_row);
            }
            if (std::ranges::none_of(rows, [](const Logging::Row* r) { return r->state == "Modified"; })) {
                return;
            }
            const auto count = std::ranges::count_if(rows, [](const Logging::Row* r) { return CanExport(*r); });
            const auto label = a_count > 1 ? std::format("Export ({})", count) : std::string("Export");
            if (RowItem(label.c_str(), nullptr, false, count > 0 && !SharePack::Now().busy)) {
                AskExport(rows);
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip(count > 0 ? "Saves this look as a pack you can share or keep as a backup." :
                                         "Lazy Followers can't be exported. Their look belongs to that mod.");
            }
        }

        // Several selected -> "Reset NPC (N)" for every selected
        // one that can be reset, one after the other (2 s apart; RestoreErinSkin rebuilds each)
        void ResetSelectedItem(const std::vector<Logging::Row>& a_rows)
        {
            std::vector<std::pair<RE::FormID, bool>> resets;  // its actor, or its record when it has none
            for (const auto& r : a_rows) {
                if (g_selected.contains(RowKey(r)) && r.ref != 0) {  // every NPC, not only Modified ones
                    resets.emplace_back(r.ref, r.lf);
                } else if (g_selected.contains(RowKey(r)) && UnplacedOf(r)) {
                    resets.emplace_back(UnplacedOf(r), false);
                }
            }
            const auto label = std::format("Reset NPC ({})", resets.size());
            if (RowItem(label.c_str(), nullptr, false, !resets.empty() && !RealMenu::Active())) {
                logger::info("Logging: right-click Reset NPC on {} selected actors", resets.size());
                std::thread([resets]() {
                    for (std::size_t i = 0; i < resets.size(); ++i) {
                        if (i > 0) {
                            std::this_thread::sleep_for(2s);
                        }
                        SKSE::GetTaskInterface()->AddTask([id = resets[i].first, lf = resets[i].second]() {
                            if (!RealMenu::Active() && RE::TESForm::LookupByID<RE::TESNPC>(id)) {
                                Logging::ResetUnplaced(id, "Reset NPC");
                                return;
                            }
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
        }

        // Reset NPC item for the right-clicked NPC.
        void ResetOneItem(const Logging::Row& a_row)
        {
            const RE::FormID id = a_row.ref;
            const bool       lf = a_row.lf;
            // a Lazy Follower can always be reset (her race can be wrong while her files are "LF Default")
            // a not-loaded NPC is reset where she is - her saved look
            // (files, record, skee data) goes back now and shows the next time her 3D loads
            // Every NPC, Modified or not (an NPC replacer added to a running save: the face the save kept goes)
            const auto       unplaced = UnplacedOf(a_row);
            const bool       can = (id != 0 || unplaced) && !RealMenu::Active();
            const bool       picked = RowItem("Reset NPC", nullptr, false, can);
            if (picked && unplaced) {
                logger::info("Logging: right-click Reset NPC on the record {:08X} (no actor in the game)", unplaced);
                SKSE::GetTaskInterface()->AddTask([unplaced]() { Logging::ResetUnplaced(unplaced, "Reset NPC"); });
            } else if (picked) {
                SKSE::GetTaskInterface()->AddTask([id, lf]() {
                    auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                    if (!actor) {
                        logger::info("Logging: right-click Reset NPC on {:08X} - the game holds no actor for it now (cell not in memory)", id);
                        RE::DebugNotification("ShowRaceMenu NPC: go near that NPC first");
                        return;
                    }
                    logger::info("Logging: right-click Reset NPC on {:08X} ({}{})", id, lf ? "Lazy Follower" : "NPC",
                        actor->Is3DLoaded() ? "" : ", not loaded - reset without spawning");
                    RealMenu::RestoreErinSkin(actor);
                });
            }
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                const auto  one = PronFor(a_row.sex);
                std::string tip;
                if (unplaced) {
                    tip = std::format("{0} isn't in the world right now. {1} original look comes back anyway,\n"
                                      "you'll see it the next time you meet {2}.", one.Subj, one.Poss, one.obj);
                } else if (id == 0) {
                    tip = "This NPC isn't placed in the world, so it can't be reset from here.";
                } else if (!a_row.loaded) {
                    tip = std::format("{0} isn't nearby, so {1} is reset where {1} is. You'll see {2} look\n"
                                      "the next time you meet {3}.", one.Subj, one.subj, one.poss, one.obj);
                } else {
                    tip = lf ? std::format("Puts {0} skin, RaceMenu preset and race back to how they were\n"
                                           "before you first edited {1}, then reloads {1}.", one.poss, one.obj)
                             : std::format("Gives {0} original look back, the one from {0} mod, and reloads {1}.\n"
                                           "RaceMenu body sliders and body paint are removed too.\n"
                                           "Also helps if you added an NPC replacer mid-save and still see the old face.",
                                   one.poss, one.obj);
                }
                SolidTooltip(tip.c_str());
            }
        }

        // Recent tab: takes the selected NPCs (or the right-clicked one) off the list.
        void ClearRecentItem(const Logging::Row& a_row, const std::vector<Logging::Row>& a_rows, std::size_t a_count)
        {
            if (g_tabNow != 3) {
                return;
            }
            Separator();
            const auto label = a_count > 1 ? std::format("Clear Recent ({})", a_count) : std::string("Clear Recent");
            if (RowItem(label.c_str())) {
                std::vector<std::pair<RE::FormID, RE::FormID>> npcs;
                if (a_count > 1) {
                    for (const auto& r : a_rows) {
                        if (g_selected.contains(RowKey(r))) {
                            npcs.emplace_back(r.ref, r.base);
                        }
                    }
                } else {
                    npcs.emplace_back(a_row.ref, a_row.base);
                }
                Logging::ClearRecent(std::move(npcs));
            }
            if (IsItemHovered()) {
                SolidTooltip(a_count > 1 ? "Takes the selected NPCs off this list. Their looks stay as they are." :
                                           "Takes this NPC off the list. Its look stays as it is.");
            }
        }

        // The right-click menu of a row: Open RaceMenu / Inventory, teleports, Freeze, Reset NPC, Export, Clear Recent (items above).
        void DrawRowMenu(const Logging::Row& a_row, const std::vector<Logging::Row>& a_rows)
        {
            if (!BeginSolidPopup("##rowmenu", true)) {  // not see-through
                return;
            }
            std::vector<RE::FormID> refs;
            std::vector<RE::FormID> places;  // 'not placed' rows - Teleport to Me places one
            const std::size_t       count = SelectedRows(a_rows, refs, places);
            if (count > 1) {
                TextColored(kValueBlue, "%zu NPCs Selected", count);
            } else {
                TextColored(kValueBlue, "%s", a_row.actor.c_str());
            }
            Separator();
            OpenRaceMenuItem(a_row, a_rows, count);
            OpenInventoryItem(a_row, count);
            Separator();
            std::vector<RE::FormID> alive;
            for (const auto& r : a_rows) {
                if (r.ref != 0 && !r.dead && g_selected.contains(RowKey(r))) {
                    alive.push_back(r.ref);
                }
            }
            TeleportItems(a_row, a_rows, count, refs, alive, places);
            FreezeItem(a_row, a_rows, count);
            Separator();
            if (count > 1) {
                ResetSelectedItem(a_rows);
            } else {
                ResetOneItem(a_row);
            }
            ExportItem(a_row, a_rows, count);
            ClearRecentItem(a_row, a_rows, count);
            if (std::exchange(g_rowItemPicked, false)) {  // done with them: marked NPCs don't stay marked for the next click
                g_selected.clear();
                g_anchor.clear();
            }
            EndPopup();
        }

        // The search box (shared by both tabs) and the "N of M" count; returns the rows that match it.
        // a drop-down with a fully opaque list.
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

        // The Actors table's columns - Mod (her plugin) added right of State; the user hides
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
            kColAddon,  // NPC Addon - the plugin that really changed its look (PluginLooks)
            kColFrozen,  // Frozen - held with Freeze NPC Toggle (Yes green / No)
            kColCount
        };
        struct ColumnDef
        {
            const char* name;
            float       width;
        };
        constexpr ColumnDef kColumns[kColCount] = { { "NPC", 200.0f }, { "Sex", 60.0f }, { "Race", 150.0f }, { "Relations", 95.0f },
            { "Base Form ID", 95.0f }, { "Ref Form ID", 95.0f }, { "Location", 180.0f }, { "State", 90.0f }, { "Mod", 200.0f }, { "NPC Addon", 200.0f }, { "Frozen", 70.0f } };
        // The Import tab's columns.
        enum ImportColumn : int
        {
            kImportPack,
            kImportNpc,
            kImportSex,
            kImportRace,
            kImportRelations,
            kImportBaseId,
            kImportRefId,
            kImportMod,
            kImportStatus,
            kImportCount
        };
        constexpr ColumnDef kImportColumns[kImportCount] = { { "NPC Pack", 180.0f }, { "NPC", 200.0f }, { "Sex", 60.0f }, { "Race", 150.0f },
            { "Relations", 95.0f }, { "Base Form ID", 95.0f }, { "Ref Form ID", 95.0f }, { "Mod", 200.0f }, { "Import Status", 240.0f } };

        // A table's columns: which are shown, in which order. Column 0 (NPC; NPC Pack) is always the first and shown.
        struct ColumnSet
        {
            std::span<const ColumnDef> defs;
            const char*                setting;  // its key in the settings file ("ui")
            const char*                popup;    // ID of its column menu
            std::vector<int>           order;    // every column, in display order (empty = not read yet)
            std::vector<bool>          shown;
            ImGuiID                    menuId = 0;
        };
        ColumnSet g_actorColumns{ kColumns, "actorColumns", "##actorcolumns", {}, {} };
        ColumnSet g_importColumns{ kImportColumns, "importTabColumns", "##importcolumns", {}, {} };

        // Frozen right after State (its id stays the last one - saved settings keep working).
        void FrozenAfterState(std::vector<int>& a_order)
        {
            std::erase(a_order, static_cast<int>(kColFrozen));
            const auto state = std::ranges::find(a_order, static_cast<int>(kColState));
            a_order.insert(state != a_order.end() ? state + 1 : a_order.end(), kColFrozen);
        }

        // Every column in the default order, all shown.
        void DefaultColumns(ColumnSet& a_set)
        {
            a_set.order.clear();
            for (int i = 0; i < static_cast<int>(a_set.defs.size()); ++i) {
                a_set.order.push_back(i);
            }
            a_set.shown.assign(a_set.defs.size(), true);
            if (&a_set == &g_actorColumns) {
                FrozenAfterState(a_set.order);
            }
        }

        // Writes the column order / shown state: "id:shown,id:shown,..." (e.g. "0:1,2:1,1:0,...").
        void SaveColumns(const ColumnSet& a_set)
        {
            std::string text;
            for (const int id : a_set.order) {
                text += std::format("{}{}:{}", text.empty() ? "" : ",", id, a_set.shown[static_cast<std::size_t>(id)] ? 1 : 0);
            }
            Hotkey::SetText(a_set.setting, text);
        }

        // Reads the column settings once (a bad / old text = the default; a column missing from it is added at the end).
        void LoadColumns(ColumnSet& a_set)
        {
            if (!a_set.order.empty()) {
                return;
            }
            DefaultColumns(a_set);
            const auto text = Hotkey::GetText(a_set.setting);
            if (text.empty()) {
                return;
            }
            const bool        actors = &a_set == &g_actorColumns;
            const int         count = static_cast<int>(a_set.defs.size());
            std::vector<int>  order;
            std::vector<bool> shown(a_set.defs.size(), false);
            std::size_t       pos = 0;
            while (pos < text.size()) {
                const auto end = std::min(text.find(',', pos), text.size());
                const auto part = text.substr(pos, end - pos);
                pos = end + 1;
                const auto colon = part.find(':');
                int        id = -1;
                std::from_chars(part.data(), part.data() + (colon == std::string::npos ? part.size() : colon), id);
                if (id < 0 || id >= count || std::ranges::find(order, id) != order.end()) {
                    continue;
                }
                order.push_back(id);
                shown[static_cast<std::size_t>(id)] = colon == std::string::npos || part.substr(colon + 1) != "0";
            }
            for (int i = 0; i < count; ++i) {
                if (std::ranges::find(order, i) == order.end()) {
                    // NPC Addon (new) goes right after Mod in a saved order; other missing columns at the end
                    const auto mod = std::ranges::find(order, static_cast<int>(kColMod));
                    order.insert(actors && i == kColAddon && mod != order.end() ? mod + 1 : order.end(), i);
                    shown[static_cast<std::size_t>(i)] = true;
                }
            }
            // Frozen moved next to State once (it was added at the end); a later move is the user's
            const bool moveFrozen = actors && Hotkey::GetText("frozenColumnMoved").empty();
            if (moveFrozen) {
                FrozenAfterState(order);
            }
            std::erase(order, 0);  // NPC: first, always shown
            order.insert(order.begin(), 0);
            shown[0] = true;
            a_set.order = order;
            a_set.shown = shown;
            if (moveFrozen) {
                Hotkey::SetText("frozenColumnMoved", "1");
                SaveColumns(a_set);
            }
        }

        // Moves column a_from to the place of column a_to (NPC stays first).
        void MoveColumn(ColumnSet& a_set, int a_from, int a_to)
        {
            if (a_from == a_to || a_from <= 0 || a_to <= 0 || a_from >= static_cast<int>(a_set.defs.size())) {
                return;
            }
            const auto to = std::ranges::find(a_set.order, a_to) - a_set.order.begin();
            std::erase(a_set.order, a_from);
            a_set.order.insert(a_set.order.begin() + std::min<std::ptrdiff_t>(to, static_cast<std::ptrdiff_t>(a_set.order.size())), a_from);
            SaveColumns(a_set);
        }

        // The shown columns in display order.
        std::vector<int> ShownColumns(const ColumnSet& a_set)
        {
            std::vector<int> out;
            for (const int id : a_set.order) {
                if (a_set.shown[static_cast<std::size_t>(id)]) {
                    out.push_back(id);
                }
            }
            return out;
        }

        // The column menu (right-click on a header): a checkbox per column, Reset.
        void DrawColumnMenu(ColumnSet& a_set)
        {
            if (!BeginSolidPopup(a_set.popup, false)) {
                return;
            }
            TextColored(kSectionBlue, "Columns");
            Separator();
            for (std::size_t i = 0; i < a_set.order.size(); ++i) {
                const int id = a_set.order[i];
                PushID(id);
                bool shown = a_set.shown[static_cast<std::size_t>(id)];
                BeginDisabled(id == 0);
                if (Checkbox("##shown", &shown)) {
                    a_set.shown[static_cast<std::size_t>(id)] = shown;
                    SaveColumns(a_set);
                }
                EndDisabled();
                SameLine();  // no up / down arrows - columns move by dragging their header
                AlignTextToFramePadding();
                TextUnformatted(a_set.defs[static_cast<std::size_t>(id)].name);
                if (id == 0 && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    SolidTooltip("This column is always shown first. Click or right-click a row here.");
                }
                PopID();
            }
            Separator();
            if (Button("Reset Columns")) {
                DefaultColumns(a_set);
                SaveColumns(a_set);
            }
            if (IsItemHovered()) {
                SolidTooltip("Shows every column again, in the original order.");
            }
            TextDisabled("Tip: drag a column header to move it.");
            EndPopup();
        }

        // Starts a table of these columns down to the window's bottom edge, its header row included: click = sort by it (again =
        // reverse), right-click = the column menu, drag = move it. a_sort: the sorted column (-1 = none). False: nothing to draw.
        // True: draw the rows (one TableNextColumn per a_columns entry), then EndTable + DrawColumnMenu.
        bool BeginColumnTable(const char* a_id, ColumnSet& a_set, const std::vector<int>& a_columns, int& a_sort, bool& a_desc)
        {
            a_set.menuId = GetID(a_set.popup);  // outside the table: DrawColumnMenu's BeginPopup has the same ID stack
            // It grows and shrinks with the window, never taller than the window, at least 6 rows
            const auto  style = GetStyle();
            const float padY = style ? style->WindowPadding.y : 8.0f;
            const float bottom = GetWindowPos().y + GetWindowHeight() - padY;
            const float height = std::max(std::min(bottom - GetCursorScreenPos().y, GetWindowHeight() - padY * 4.0f),
                GetTextLineHeightWithSpacing() * 6.0f);
            const auto       flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                               ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit;
            const auto def = [&](int a_column) -> const ColumnDef& { return a_set.defs[static_cast<std::size_t>(a_column)]; };
            // the ID carries the column set: ImGui keeps widths per column index, a new set starts with fresh widths
            std::string tableId = a_id;
            for (const int column : a_columns) {
                tableId += std::format("_{}", column);
            }
            // As wide as its columns need (their widths of the last frame, the last column at least its normal width): wider than the
            // window = a horizontal scroll bar, narrower = the last column fills the rest
            static std::unordered_map<std::string, float> neededWidth;
            const float                                   cellPad = (style ? style->CellPadding.x : 4.0f) * 2.0f + 1.0f;
            const float                                   lastWidth = a_columns.empty() ? 0.0f : def(a_columns.back()).width + cellPad;
            auto&                                         needed = neededWidth[tableId];
            if (needed <= 0.0f) {
                for (const int column : a_columns) {
                    needed += def(column).width + cellPad;
                }
            }
            const float inner = std::max(needed, GetContentRegionAvail().x - (style ? style->ScrollbarSize : 14.0f) - 2.0f);
            if (!BeginTable(tableId.c_str(), static_cast<int>(a_columns.size()), flags, ImVec2{ 0.0f, height }, inner)) {
                DrawColumnMenu(a_set);
                return false;
            }
            TableSetupScrollFreeze(1, 1);  // the header row and the NPC column (it holds the rows' click area) stay in view
            for (std::size_t i = 0; i < a_columns.size(); ++i) {
                if (i + 1 == a_columns.size()) {
                    TableSetupColumn(def(a_columns[i]).name, ImGuiTableColumnFlags_WidthStretch, 1.0f);
                } else {
                    TableSetupColumn(def(a_columns[i]).name, ImGuiTableColumnFlags_WidthFixed, def(a_columns[i]).width);
                }
            }
            TableNextRow(ImGuiTableRowFlags_Headers);
            needed = lastWidth;
            for (std::size_t i = 0; i < a_columns.size(); ++i) {
                const int column = a_columns[i];
                TableSetColumnIndex(static_cast<int>(i));
                if (i + 1 < a_columns.size()) {
                    needed += GetContentRegionAvail().x + cellPad;  // this column as wide as it is now
                }
                PushID(column);
                // The sorted column shows ^ (A-Z) / v (Z-A); the ### part keeps its ID the same
                const auto header = a_sort == column ? std::format("{} {}###hdr", def(column).name, a_desc ? "v" : "^") : std::format("{}###hdr", def(column).name);
                TableHeader(header.c_str());
                // a click (not a drag - that moves the column)
                const auto* io = GetIO();
                if (IsItemHovered() && IsMouseReleased(ImGuiMouseButton_Left) && io && io->MouseDragMaxDistanceSqr[0] < 25.0f) {
                    if (a_sort == column) {
                        a_desc = !a_desc;
                    } else {
                        a_sort = column;
                        a_desc = false;
                    }
                }
                if (IsItemHovered() && IsMouseReleased(ImGuiMouseButton_Right)) {
                    OpenPopup(a_set.menuId);  // after ImGui's own header menu opened: this one takes its place
                }
                if (column != 0) {
                    if (BeginDragDropSource(0)) {
                        SetDragDropPayload("SRMNPC_COLUMN", &column, sizeof(column));
                        Text("Move Column: %s", def(column).name);
                        EndDragDropSource();
                    }
                    if (BeginDragDropTarget()) {
                        if (const auto payload = AcceptDragDropPayload("SRMNPC_COLUMN"); payload && payload->Data && payload->DataSize == sizeof(int)) {
                            MoveColumn(a_set, *static_cast<const int*>(payload->Data), column);
                        }
                        EndDragDropTarget();
                    }
                }
                PopID();
            }
            return true;
        }

        // Filters of the Actors tabs (per tab: Scan, Find, Modified) - Sex, Race, Relations, Location, Mod
        // ("" = All). Mod replaces the 0.4.219 plugin drop-down.
        enum Filter : int
        {
            kFilterSex,
            kFilterRace,
            kFilterRelations,
            kFilterLocation,
            kFilterMod,
            kFilterAddon,  // NPC Addon (the plugin that changed its look; '(none)' = no plugin did)
            kFilterFrozen,  // Frozen Yes / No (live, like its column)
            kFilterCount
        };
        constexpr const char* kFilterNames[kFilterCount] = { "Sex", "Race", "Relations", "Location", "Mod", "NPC Addon", "Frozen" };
        constexpr float       kFilterWidths[kFilterCount] = { 120.0f, 180.0f, 150.0f, 200.0f, 240.0f, 240.0f, 120.0f };
        // The picked values per tab / filter
        // (empty = All); a row passes when it has any of them
        std::array<std::array<std::set<std::string>, kFilterCount>, 4> g_filters;  // per tab: Scan, Find, Modified, Recent (0.5.43)
        // Values excluded per tab / filter (right-click a value in the drop-down; several allowed)
        std::array<std::array<std::set<std::string>, kFilterCount>, 4> g_excluded;
        // Picked + excluded values of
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
                                        auto value = UnescapeValue(v.get<std::string>());
                                        if (f == kFilterLocation && (value == "not placed" || value == "not loaded")) {
                                            value = value == "not placed" ? "Not Placed" : "Not Loaded";  // saved before these had capitals
                                        }
                                        (*sets)[t][f].insert(std::move(value));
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

        // The Race filter's "RaceMenu Races" entry (races listed in RaceMenu = playable races)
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
                return a_row.lookAddon;
            case kFilterFrozen: {
                static const std::string yes = "Yes", no = "No";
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
                return true;  // the last plugin changing its record counts too (a replacer)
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

        // The drop-down's width - its default, or wider to fit its text (+ " .Ex").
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
            // No tooltip on the closed drop-downs
            if (!excluded.empty()) {  // " .Ex" in red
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
            std::unordered_map<std::string, std::size_t> counts;  // rows per value, shown as "Ally (4)"
            std::size_t                                  raceMenuCount = 0;
            for (const auto& r : a_rows) {
                values.insert(FilterValue(r, a_filter));
                ++counts[FilterValue(r, a_filter)];
                if (a_filter == kFilterMod && !r.pluginLast.empty()) {  // a replacer's plugin is listed too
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
            InputText("##filtersearch", search.data(), search.size());  // no hint text, no tooltip
            // ".Ex" / "excluded" in the search = only the excluded values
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
            if (!excludedOnly && a_filter == kFilterRace && Contains(kRaceMenuRaces, search.data())) {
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
            const bool  ctrl = KeyHeld(VK_CONTROL);
            const bool  shift = KeyHeld(VK_SHIFT);
            for (std::size_t i = 0; i < shown.size(); ++i) {
                const auto* value = shown[i];
                const bool  isAll = value == &all;
                const bool  current = isAll ? picks.empty() : picks.contains(*value);
                const bool  out = !isAll && excluded.contains(*value);
                PushID(value->c_str());
                const auto& text = ValueText(*value);
                const auto  count = isAll ? a_rows.size() : *value == kRaceMenuToken ? raceMenuCount : counts[*value];
                const auto  itemLabel = std::format("{} ({})", text.empty() ? "(none)" : text, count);
                const float rowWidth = GetContentRegionAvail().x;  // the row's room (text past it is cut off)
                const bool  pressed = Selectable(itemLabel.c_str(), current, ImGuiSelectableFlags_DontClosePopups);
                // a cut-off value shows its whole text on hover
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
                // right-click = exclude / include again (All: include everything again); 0.5.11: on a picked
                // value while several are picked = all of them
                if (BeginPopupContextItem("##exclude")) {
                    if (isAll) {
                        if (MenuItem("Include All Again", nullptr, false, !excluded.empty())) {
                            excluded.clear();
                        }
                    } else if (out) {
                        if (MenuItem("Include Again")) {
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

        // "Hide Generic
        // Names" (Actors section, kept in the settings file "ui" hideGeneric). Hidden: a row whose NPC record is not Unique
        // and whose name more rows of this tab have. Modified actors and Lazy Followers are never hidden.
        bool HideGeneric() { return Hotkey::GetText("hideGeneric") == "1"; }

        std::vector<const Logging::Row*> SearchRows(const std::vector<Logging::Row>& a_rows, int a_tab)
        {
            KeepFilters();  // saved filters back once, then saved on change
            auto& filters = g_filters[static_cast<std::size_t>(a_tab)];
            for (int f = 0; f < kFilterCount; ++f) {  // one row of filters (wraps in a narrow window)
                if (f > 0) {
                    NextToWidth(FilterWidth(a_tab, f));
                }
                FilterCombo(a_rows, a_tab, f);
            }
            auto& excluded = g_excluded[static_cast<std::size_t>(a_tab)];
            if (std::ranges::any_of(filters, [](const std::set<std::string>& a_f) { return !a_f.empty(); }) ||
                std::ranges::any_of(excluded, [](const std::set<std::string>& a_e) { return !a_e.empty(); })) {
                NextTo("Clear Filters");
                if (Button("Clear Filters")) {
                    for (auto& f : filters) {
                        f.clear();
                    }
                    for (auto& e : excluded) {
                        e.clear();
                    }
                }
            }
            SetNextItemWidth(340.0f);
            auto& search = g_logSearch[static_cast<std::size_t>(a_tab)];
            InputTextWithHint("##logsearch", "Search NPC, Race, ID, Location, Mod...", search.data(), search.size());
            if (search[0]) {
                SameLine();
                if (Button("X##clearlog", ImVec2{ GetFrameHeight(), GetFrameHeight() })) {
                    search[0] = '\0';
                }
            }
            const std::string_view           needle = search.data();
            std::vector<const Logging::Row*> shown;
            std::unordered_map<std::string_view, int> names;  // rows per name (Hide Generic Names)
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
                    pass = picks.empty() || std::ranges::any_of(picks, [&](const std::string& a_v) { return Matches(r, f, a_v); });
                    for (const auto& ex : excluded[static_cast<std::size_t>(f)]) {  // excluded values
                        pass = pass && !Matches(r, f, ex);
                    }
                }
                if (!pass) {
                    continue;
                }
                if (Contains(r.actor, needle) || Contains(r.ownName, needle) || Contains(r.sex, needle) || Contains(r.race, needle) || Contains(r.relation, needle) || Contains(r.baseId, needle) ||
                    Contains(r.refId, needle) || Contains(r.location, needle) || Contains(r.state, needle) || Contains(r.plugin, needle) || Contains(r.pluginLast, needle) || Contains(r.lookAddon, needle)) {
                    shown.push_back(&r);
                }
            }
            const auto picked = std::ranges::count_if(a_rows, [](const Logging::Row& r) { return g_selected.contains(RowKey(r)); });
            SameLine();
            AlignTextToFramePadding();
            TextDisabled("%zu of %zu, %zu Selected", shown.size(), a_rows.size(), static_cast<std::size_t>(picked));
            return shown;
        }

        // A click on row a_index of a_shown (0.4.212, user: multi-select): Ctrl = add / remove it, Shift = the rows from
        // the last clicked one to it, plain = only it (and it becomes the target when loaded).
        void ClickRow(const std::vector<const Logging::Row*>& a_shown, std::size_t a_index)
        {
            const auto&       row = *a_shown[a_index];
            const std::string key = RowKey(row);
            if (KeyHeld(VK_CONTROL)) {
                if (!g_selected.erase(key)) {
                    g_selected.insert(key);
                }
                g_anchor = key;
                return;
            }
            if (KeyHeld(VK_SHIFT) && !g_anchor.empty()) {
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
            if (g_tabNow == 1) {  // an actor picked in the Find tab goes to Recent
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
                TextUnformatted(a_row.relation.c_str());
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
                // Orange when its saved look is held back after crashes, red when it names parts / textures that are not installed
                if (a_row.state == "Modified") {
                    TextColored(a_row.heldBack ? kOrange : a_row.missing.empty() ? kValueBlue : kMissingRed, "%s", a_row.state.c_str());
                } else {
                    TextUnformatted(a_row.state.c_str());
                }
                if (a_row.heldBack || !a_row.missing.empty()) {
                    if (IsItemHovered()) {
                        std::string tip;
                        if (a_row.heldBack) {
                            tip = "The game crashed twice in a row while loading this look, so it's off for now.\n"
                                  "The NPC shows its normal look. Click Allow Again under Options to try it again,\n"
                                  "or Reset NPC to remove the look.";
                        }
                        if (!a_row.missing.empty()) {
                            tip += (tip.empty() ? "" : "\n\n");
                        }
                        tip += a_row.missing.empty() ? std::string() : std::format("{} part(s) of this look are missing.", a_row.missing.size());
                        SolidTooltip(tip.c_str(), [&a_row]() {
                            for (std::size_t i = 0; i < a_row.missing.size() && i < 8; ++i) {
                                MissingLine(a_row.missing[i]);
                            }
                            if (a_row.missing.size() > 8) {
                                Text("... and %zu more", a_row.missing.size() - 8);
                            }
                        });
                    }
                }
                break;
            case kColMod:
                // Where the actor comes from. 0.5.102 (user): only that - the blue "> last plugin" of 0.5.33 /
                // 0.5.44 (any override, e.g. an AI patch) is replaced by the NPC Addon column
                TextUnformatted(a_row.plugin.c_str());
                break;
            case kColAddon:
                // The plugin that really changed its look (empty: none - or not read yet, see the log)
                TextUnformatted(a_row.lookAddon.c_str());
                break;
            case kColFrozen:
                // Frozen now (Freeze NPC Toggle hotkey / right-click) - read live, not from the scan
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
                if (Selectable((r->dead ? r->actor + " (Dead)" : r->actor).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns)) {
                    ClickRow(a_shown, a_index);
                }
                if (IsItemClicked(ImGuiMouseButton_Right) && !selected) {  // right-click on an unselected row: only it
                    g_selected = { key };
                    g_anchor = key;
                }
                // No hover tooltips on the actor table
                DrawRowMenu(*r, a_rows);
            }
            PopID();
        }

        // One actor table (every tab). The last column stretches to the window's edge (0.4.91: before, the space after
        // the last fixed column looked like an extra empty column). a_empty: text when there are no rows at all.
        // Only the rows in view are drawn (the Find list has thousands).
        // The user's columns (shown / order); the header row is drawn here: drag a header to move the
        // column, right-click a header for the column menu (replaces ImGui's own "Size column to fit" menu - user).
        // The table sorted by a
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
                static const std::string yes = "Yes", no = "No";
                return a_row.ref != 0 && RealMenu::IsFrozen(a_row.ref) ? yes : no;
            }
            default:
                return a_row.actor;
            }
        }

        void DrawTable(const char* a_id, const std::vector<Logging::Row>& a_rows, const std::vector<const Logging::Row*>& a_unsorted,
            const char* a_empty)
        {
            // The shown rows in the picked column's order (ties keep the name order); Shift + click ranges follow it
            std::vector<const Logging::Row*> a_shown = a_unsorted;
            if (g_sortColumn > kColActor && g_sortColumn < kColCount) {
                const int  col = g_sortColumn;
                const bool desc = g_sortDesc;
                // State: orange 'Modified' first, then red, then blue, then the other states by name
                const auto rank = [col](const Logging::Row* a_row) {
                    return col != kColState ? 0 : a_row->state != "Modified" ? 3 : a_row->heldBack ? 0 : a_row->missing.empty() ? 2 : 1;
                };
                std::ranges::stable_sort(a_shown, [col, desc, rank](const Logging::Row* a_l, const Logging::Row* a_r) {
                    if (const int l = rank(a_l), r = rank(a_r); l != r) {
                        return desc ? r < l : l < r;
                    }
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
            LoadColumns(g_actorColumns);
            const auto columns = ShownColumns(g_actorColumns);
            if (!BeginColumnTable(a_id, g_actorColumns, columns, g_sortColumn, g_sortDesc)) {
                return;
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
                    TextDisabled("Nothing matches your search or filters");
                }
            }
            EndTable();
            DrawColumnMenu(g_actorColumns);
        }

        // Actors > Scan tab (0.4.84; table like Lazy Followers NG's Nearby Actors): scan row, search, the table.
        // Also scanned by itself after a load, on entering a cell and after a reset / session.
        // The row as in Actor Control - radius bar, "Scan Radius", Scan Nearby NPCs, Reset
        // (back to 20 m); By Cell is gone.
        void DrawScanTab()
        {
            const float barWidth = std::clamp(GetContentRegionAvail().x - 8.0f - kResetWidth, 60.0f, 360.0f);
            SetNextItemWidth(barWidth);
            SliderFloat("##radius", &g_scanMeters, 1.0f, 200.0f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
            if (IsItemHovered()) {
                SolidTooltip("How far around you to look for NPCs.");
            }
            NextToWidth(CalcTextSize("Scan Radius").x);
            AlignTextToFramePadding();
            TextUnformatted("Scan Radius");
            const bool scanning = Logging::Scanning();
            NextTo("Scan Nearby NPCs");
            BeginDisabled(scanning);
            if (TipButton(scanning ? "Scanning..." : "Scan Nearby NPCs",
                    "Finds NPCs around you. It also runs by itself when you load a save,\n"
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
            DrawTable("##actors", rows, shown, scanning ? "Scanning..." : "No NPCs found. Try Scan Nearby NPCs.");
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
            // The hint line above the filters removed (the table says "Looking..." while it runs)
            const auto rows = Logging::AllRows();
            const auto shown = SearchRows(rows, 1);
            DrawTable("##findall", rows, shown, scanning ? "Looking..." : "No NPCs found.");
        }

        // The Modified tab's "Reset All" + its Yes / No box and state text. a_count = NPCs on the list.
        void RevertAllButton(std::size_t a_count)
        {
            constexpr const char* kId = "Reset All##srmnpcresetall";
            const bool            running = Logging::Reverting();
            BeginDisabled(running || a_count == 0 || RealMenu::Active() || Logging::UninstallState() == Logging::Uninstall::kProcessing);
            if (Button(running ? "Resetting..." : "Reset All")) {
                OpenPopup(kId);
            }
            EndDisabled();
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip("Gives every NPC on this list its original look back, wherever they are.\n"
                             "NPCs near you change one at a time, every 2 seconds.\n"
                             "This is always the whole list, even when you're using the search or filters.");
            }
            if (const auto skipped = Logging::RevertSkipped(); !running && skipped > 0) {
                SameLine();
                TextColored(kOrange, "%zu couldn't be reset. Go near them and press again.", skipped);
            }
            if (const auto unplaced = Logging::RevertUnplaced(); !running && unplaced > 0) {
                SameLine();
                TextColored(kOrange, "%zu skipped because they aren't in the world", unplaced);
            }
            if (!BeginBox(kId)) {
                return;
            }
            Text("Give all %zu Modified NPCs their original look back?", a_count);
            Text("You'll lose these edits in all your saves. This can't be undone.");
            if (Button("Yes", YesNoSize())) {
                Logging::RevertAll();
                CloseCurrentPopup();
            }
            SameLine();
            if (Button("No", YesNoSize())) {
                CloseCurrentPopup();
            }
            EndPopup();
        }

        // The Modified tab's "Export": the selected NPCs, all of the list when none is.
        void ExportButton(const std::vector<Logging::Row>& a_rows)
        {
            const bool                       picked = std::ranges::any_of(a_rows, [](const Logging::Row& r) { return g_selected.contains(RowKey(r)); });
            std::vector<const Logging::Row*> rows;
            for (const auto& r : a_rows) {
                if (!picked || g_selected.contains(RowKey(r))) {
                    rows.push_back(&r);
                }
            }
            const auto count = std::ranges::count_if(rows, [](const Logging::Row* r) { return CanExport(*r); });
            BeginDisabled(count == 0 || SharePack::Now().busy);
            if (Button(picked ? std::format("Export ({})###srmnpcexportbutton", count).c_str() : "Export All###srmnpcexportbutton")) {
                AskExport(rows);
            }
            EndDisabled();
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip("Saves your edited NPCs as a pack you can share or keep as a backup.\n"
                             "Select NPCs on the list to export only those. Lazy Followers aren't included.\n"
                             "You'll find it in Data\\SKSE\\Plugins\\ShowRaceMenuNPC\\Shared. With MO2 it's in Overwrite,\n"
                             "and you can turn it into a mod from there.");
            }
        }

        // The "Export NPCs" box: a name for the pack. Which NPCs: the ones selected on the list behind it.
        void DrawExportBox()
        {
            constexpr const char*       kId = "Export NPCs##srmnpcexport";
            static std::array<char, 64> name{};
            static std::string          checked, saved;  // the typed name, and the name the pack gets (another one when it is taken)
            if (std::exchange(g_openExport, false)) {
                const auto text = g_exportNpcs.size() == 1 ? g_exportFirst : std::string("My NPCs");
                name.fill('\0');
                text.copy(name.data(), name.size() - 1);
                checked.clear();
                saved.clear();
                OpenPopup(kId);
            }
            if (!BeginBox(kId)) {
                return;
            }
            Text("%s", g_exportNpcs.size() == 1 ? g_exportFirst.c_str() : std::format("{} NPCs", g_exportNpcs.size()).c_str());
            if (g_exportFollowers > 0) {
                SameLine();
                TextDisabled("(%zu Lazy Follower%s can't be exported)", g_exportFollowers, g_exportFollowers == 1 ? "" : "s");
            }
            AlignTextToFramePadding();
            Text("Pack Name");
            SameLine();
            SetNextItemWidth(300.0f);
            InputTextWithHint("##exportname", "My NPCs", name.data(), name.size());
            if (saved.empty() || checked != name.data()) {
                checked = name.data();
                saved = SharePack::NameFor(checked);
            }
            if (Button("Export")) {
                SharePack::Export(g_exportNpcs, name.data());
                CloseCurrentPopup();
            }
            SameLine();
            if (Button("Cancel")) {
                CloseCurrentPopup();
            }
            if (saved.ends_with(')') && saved != name.data()) {
                SameLine();
                AlignTextToFramePadding();
                TextColored(kOrange, "%s", std::format("You already have that name, so it'll be saved as \"{}\"", saved).c_str());
            }
            EndPopup();
        }

        // The last export / import in one line; gone a few seconds after it is done (longer when something went wrong).
        void DrawPackState()
        {
            const auto state = SharePack::Now();
            const auto age = std::chrono::steady_clock::now() - state.at;
            if (!state.text.empty() && (state.busy || age < std::chrono::seconds(state.ok ? 6 : 20))) {
                PushStyleColor(ImGuiCol_Text, state.busy || !state.ok ? kOrange : kGreen);
                TextWrapped("%s", state.text.c_str());
                PopStyleColor();
            }
        }

        // An NPC of a pack as a row of the Import tab.
        struct ImportRow
        {
            const SharePack::PackInfo* pack = nullptr;
            const SharePack::Entry*    npc = nullptr;
            int                        place = 0;  // in the pack's npcs
            std::string                key;

            // Its Status text without the part in brackets.
            const char* Status() const { return !npc->can ? npc->note.c_str() : npc->edited ? "Replaces Your Edit" : "Ready"; }

            // A column's text.
            const char* Text(int a_column) const
            {
                switch (a_column) {
                case kImportPack:
                    return pack->name.c_str();
                case kImportNpc:
                    return npc->name.c_str();
                case kImportSex:
                    return npc->sex.c_str();
                case kImportRace:
                    return npc->race.c_str();
                case kImportRelations:
                    return npc->relation.c_str();
                case kImportBaseId:
                    return npc->baseId.c_str();
                case kImportRefId:
                    return npc->refId.c_str();
                case kImportMod:
                    return npc->mod.c_str();
                default:
                    return Status();
                }
            }
        };

        // A click on a row of the Import tab: plain = only it, Ctrl = add / remove, Shift = up to it (like ClickRow).
        void ClickImportRow(const std::vector<ImportRow>& a_shown, std::size_t a_index)
        {
            const auto& key = a_shown[a_index].key;
            if (KeyHeld(VK_CONTROL)) {
                if (!g_importSelected.erase(key)) {
                    g_importSelected.insert(key);
                }
                g_importAnchor = key;
                return;
            }
            if (KeyHeld(VK_SHIFT)) {
                const auto it = std::ranges::find(a_shown, g_importAnchor, &ImportRow::key);
                if (it != a_shown.end()) {
                    const auto anchor = static_cast<std::size_t>(it - a_shown.begin());
                    g_importSelected.clear();
                    for (auto i = std::min(anchor, a_index); i <= std::max(anchor, a_index); ++i) {
                        g_importSelected.insert(a_shown[i].key);
                    }
                    return;
                }
            }
            g_importSelected = { key };
            g_importAnchor = key;
        }

        // Imports the rows of a_rows that can be.
        void ImportRows(const std::vector<ImportRow>& a_rows)
        {
            SharePack::Picked picked;
            for (const auto& r : a_rows) {
                if (!r.npc->can) {
                    continue;
                }
                auto it = std::ranges::find_if(picked, [&](const auto& a_p) { return a_p.first.path == r.pack->path; });
                if (it == picked.end()) {
                    it = picked.insert(picked.end(), { *r.pack, {} });
                }
                it->second.push_back(r.place);
            }
            SharePack::Import(picked);
            g_importSelected.clear();
        }

        // Right-click on a row of the Import tab: import it / the selected ones, or delete the pack it is in.
        void DrawImportRowMenu(const ImportRow& a_row, const std::vector<ImportRow>& a_rows, bool a_busy)
        {
            if (!BeginSolidPopup("##importrowmenu", true)) {
                return;
            }
            std::vector<ImportRow> picked;
            std::ranges::copy_if(a_rows, std::back_inserter(picked), [](const ImportRow& a_r) { return g_importSelected.contains(a_r.key); });
            const auto count = std::ranges::count_if(picked, [](const ImportRow& a_r) { return a_r.npc->can; });
            if (picked.size() > 1) {
                TextColored(kValueBlue, "%zu NPCs Selected", picked.size());
            } else {
                TextColored(kValueBlue, "%s", a_row.npc->name.c_str());
            }
            Separator();
            if (RowItem((picked.size() > 1 ? std::format("Import ({})", count) : std::string("Import")).c_str(), nullptr, false,
                    count > 0 && !a_busy && !RealMenu::Active())) {
                ImportRows(picked);
            }
            Separator();
            if (RowItem(std::format("Delete Pack \"{}\"", a_row.pack->name).c_str(), nullptr, false, !a_busy)) {
                g_deletePack = a_row.pack->path;
                g_deletePackName = a_row.pack->name;
                g_deletePackCount = a_row.pack->npcs.size();
                g_openDeletePack = true;
            }
            if (std::exchange(g_rowItemPicked, false)) {
                g_importSelected.clear();
                g_importAnchor.clear();
            }
            EndPopup();
        }

        // Send Back's Yes / No box for NPCs with no place to go back to.
        void DrawRemoveBox()
        {
            constexpr const char* kId = "Send Back##srmnpcremove";
            if (std::exchange(g_openRemove, false)) {
                OpenPopup(kId);
            }
            if (!BeginBox(kId)) {
                return;
            }
            const bool one = g_removeNpcs.size() == 1;
            if (one) {
                Text("%s has no place to go back to. Remove this NPC from the game?", g_removeNpcs.front().second.c_str());
            } else {
                std::vector<std::string> names;
                for (const auto& npc : g_removeNpcs) {
                    names.push_back(npc.second);
                }
                Text("These %zu NPCs have no place to go back to: %s", g_removeNpcs.size(), util::FirstNames(names, 5).c_str());
                Text("Remove them from the game?");
            }
            Text(one ? "It's probably a copy from Teleport to Me. If a quest or another mod placed this NPC, pick No." :
                       "They're probably copies from Teleport to Me. If a quest or another mod placed one of them, pick No.");
            Text("Any items they carry are gone too. This can't be undone.");
            if (Button("Yes", YesNoSize())) {
                std::vector<RE::FormID> refs;
                for (const auto& npc : g_removeNpcs) {
                    refs.push_back(npc.first);
                }
                Teleport::Remove(refs);
                CloseCurrentPopup();
            }
            SameLine();
            if (Button("No", YesNoSize())) {
                CloseCurrentPopup();
            }
            EndPopup();
        }

        // The Yes / No box of "Delete Pack".
        void DrawDeletePackBox()
        {
            constexpr const char* kId = "Delete Pack##srmnpcdeletepack";
            if (std::exchange(g_openDeletePack, false)) {
                OpenPopup(kId);
            }
            if (!BeginBox(kId)) {
                return;
            }
            Text("%s", std::format("Delete the pack \"{}\" ({} NPC{})?", g_deletePackName, g_deletePackCount, g_deletePackCount == 1 ? "" : "s").c_str());
            Text("This can't be undone.");
            Text("NPCs using a look from it go back to their original look after you restart the game.");
            if (Button("Yes", YesNoSize())) {
                SharePack::Delete(g_deletePack);
                CloseCurrentPopup();
            }
            SameLine();
            if (Button("No", YesNoSize())) {
                CloseCurrentPopup();
            }
            EndPopup();
        }

        // Actors > Import tab: every NPC of every installed pack. The packs are listed each time the tab is opened and after an
        // export / import / delete.
        void DrawImportTab()
        {
            static auto                 lastDrawn = std::chrono::steady_clock::time_point{};
            static auto                 lastDone = std::chrono::steady_clock::time_point{};  // the last export / import / delete it knows
            static std::string          packShown;  // the pack picked in the filter (its path), "" = all
            static std::array<char, 96> search{};
            static int                  sortColumn = -1;  // -1: by pack, as listed
            static bool                 sortDesc = false;
            const auto                  now = std::chrono::steady_clock::now();
            const auto                  state = SharePack::Now();
            const bool                  busy = state.busy;
            const bool                  opened = now - lastDrawn > std::chrono::milliseconds(500);
            if (opened || (!busy && state.at != lastDone)) {
                SharePack::ScanPacks();
                lastDone = state.at;
            }
            lastDrawn = now;

            const auto             packs = SharePack::Packs();
            const bool             scanning = SharePack::Scanning();
            std::vector<ImportRow> rows;
            for (const auto& p : packs) {
                for (std::size_t i = 0; i < p.npcs.size(); ++i) {
                    rows.push_back({ &p, &p.npcs[i], static_cast<int>(i), std::format("{}|{}", p.path, i) });
                }
            }
            if (!scanning && !packShown.empty() && std::ranges::find(packs, packShown, &SharePack::PackInfo::path) == packs.end()) {
                packShown.clear();
            }

            std::vector<ImportRow> shown;
            for (const auto& r : rows) {
                const std::string_view needle = search.data();
                bool                   found = false;
                for (int column = 0; column < kImportCount && !found; ++column) {
                    found = Contains(r.Text(column), needle);
                }
                if (found && (packShown.empty() || r.pack->path == packShown)) {
                    shown.push_back(r);
                }
            }
            if (sortColumn >= 0) {
                const auto text = [](const ImportRow& a_r) {
                    return util::Lower(a_r.Text(sortColumn));
                };
                std::ranges::stable_sort(shown, [&](const ImportRow& a_l, const ImportRow& a_r) { return sortDesc ? text(a_r) < text(a_l) : text(a_l) < text(a_r); });
            }

            // What the button takes: the selected rows, else every shown one that replaces nothing
            std::vector<ImportRow> picked;
            std::ranges::copy_if(rows, std::back_inserter(picked), [](const ImportRow& a_r) { return g_importSelected.contains(a_r.key); });
            const auto selected = picked.size();
            if (picked.empty()) {
                std::ranges::copy_if(shown, std::back_inserter(picked), [](const ImportRow& a_r) { return !a_r.npc->edited; });
            }
            const auto count = std::ranges::count_if(picked, [](const ImportRow& a_r) { return a_r.npc->can; });
            const bool blocked = count == 0 || busy || RealMenu::Active();
            BeginDisabled(blocked);
            if (Button(selected ? std::format("Import ({})###srmnpcimportgo", count).c_str() : "Import All###srmnpcimportgo")) {
                ImportRows(picked);
            }
            EndDisabled();
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip("Puts these looks on your NPCs. Select NPCs on the list to import only those.\n"
                             "Import All skips NPCs you've edited yourself. To replace one of those, select it.\n"
                             "If you turn a pack off in your mod manager, its NPCs get their original look back.");
            }
            const auto  current = std::ranges::find(packs, packShown, &SharePack::PackInfo::path);
            const auto  preview = std::format("Pack: {}", current == packs.end() ? std::string("All") : current->name);
            if (BeginSolidCombo("##importpack", preview.c_str(), 220.0f, 0)) {
                if (Selectable("All", packShown.empty())) {
                    packShown.clear();
                }
                for (const auto& p : packs) {
                    PushID(p.path.c_str());
                    if (Selectable(std::format("{} ({})", p.name, p.npcs.size()).c_str(), p.path == packShown)) {
                        packShown = p.path;
                    }
                    PopID();
                }
                EndCombo();
            }
            SetNextItemWidth(340.0f);
            InputTextWithHint("##importsearch", "Search Pack, NPC, Race, ID, Mod...", search.data(), search.size());
            if (search[0]) {
                SameLine();
                if (Button("X##clearimport", ImVec2{ GetFrameHeight(), GetFrameHeight() })) {
                    search[0] = '\0';
                }
            }
            SameLine();
            AlignTextToFramePadding();
            TextDisabled("%zu of %zu, %zu Selected", shown.size(), rows.size(), selected);

            LoadColumns(g_importColumns);
            const auto columns = ShownColumns(g_importColumns);
            if (!BeginColumnTable("##importtable", g_importColumns, columns, sortColumn, sortDesc)) {
                return;
            }
            auto clipper = ImGuiListClipperManager::Create();
            ImGuiListClipperManager::Begin(clipper, static_cast<int>(shown.size()), -1.0f);
            while (ImGuiListClipperManager::Step(clipper)) {
                for (int i = clipper->DisplayStart; i < clipper->DisplayEnd; ++i) {
                    const auto& r = shown[static_cast<std::size_t>(i)];
                    PushID(r.key.c_str());
                    TableNextRow();
                    for (const int column : columns) {
                        TableNextColumn();
                        if (column == kImportPack) {
                            const bool on = g_importSelected.contains(r.key);
                            if (Selectable(r.pack->name.c_str(), on, ImGuiSelectableFlags_SpanAllColumns)) {
                                ClickImportRow(shown, static_cast<std::size_t>(i));
                            }
                            if (IsItemClicked(ImGuiMouseButton_Right) && !on) {  // right-click on an unselected row: only it
                                g_importSelected = { r.key };
                                g_importAnchor = r.key;
                            }
                            DrawImportRowMenu(r, rows, busy);
                        } else if (column == kImportStatus) {
                            TextColored(!r.npc->can ? (r.npc->missing ? kMissingRed : kOrange) : r.npc->edited ? kOrange : kGreen, "%s", r.Status());
                            if (r.npc->can && !r.npc->note.empty()) {  // made with another replacer than the one here: it can look different
                                SameLine();
                                TextDisabled("(%s)", r.npc->note.c_str());
                            }
                        } else {
                            TextUnformatted(r.Text(column));
                        }
                    }
                    PopID();
                }
            }
            ImGuiListClipperManager::End(clipper);
            ImGuiListClipperManager::Destroy(clipper);
            if (shown.empty()) {
                TableNextRow();
                TableSetColumnIndex(0);
                TextDisabled("%s", scanning                               ? "Looking..." :
                                   packs.empty()                          ? "No packs installed." :
                                                                            "Nothing matches your search or filters");
            }
            EndTable();
            DrawColumnMenu(g_importColumns);
        }

        // "Reset Player" and "Clean Everything" have one size: as wide as the longer text needs.
        ImVec2 ResetButtonSize()
        {
            const auto* style = GetStyle();
            return ImVec2{ CalcTextSize("Clean Everything").x + (style ? style->FramePadding.x : 4.0f) * 2.0f, 0.0f };
        }

        // Logging page: the "Reset Player" button + its Yes / No box.
        void ResetPlayerButton()
        {
            constexpr const char* kId = "Reset Player##srmnpcresetplayer";
            const auto            state = RealMenu::PlayerResetState();
            const bool            running = RealMenu::PlayerResetting();
            BeginDisabled(running || state == RealMenu::PlayerReset::kNothing || RealMenu::Active() ||
                          Logging::UninstallState() == Logging::Uninstall::kProcessing);
            if (Button("Reset Player", ResetButtonSize())) {
                OpenPopup(kId);
            }
            EndDisabled();
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip("Loaded a preset or changed race and don't like it? This gives your character the look from before.\n"
                             "This window closes, then RaceMenu opens and closes by itself for a few seconds.\n"
                             "You can only use it after you've loaded a preset or changed race or sex in RaceMenu.\n"
                             "Wearing an NPC's preset? Use this before you turn the mod off, or your face will look wrong.");
            }
            if (running) {
                SameLine();
                TextColored(kOrange, "Close this window to get your own look back...");
            }
            if (!BeginBox(kId)) {
                return;
            }
            Text(state == RealMenu::PlayerReset::kOwnFace ? "Give your character their earlier look back?" :
                                                            "Take the NPC's look off your character?");
            if (state == RealMenu::PlayerReset::kOwnFace) {
                Text("You'll lose any changes you made since then.");
            } else {
                Text("The preset was loaded with an older version that didn't keep your own look,\n"
                     "so you'll get a normal head for your race.");
            }
            if (Button("Yes", YesNoSize())) {
                logger::info("Logging: Reset Player");
                SKSE::GetTaskInterface()->AddTask([]() {
                    CloseMenus();  // RaceMenu opens once no window is in the way
                    RealMenu::ResetPlayer();
                });
                CloseCurrentPopup();
            }
            SameLine();
            if (Button("No", YesNoSize())) {
                CloseCurrentPopup();
            }
            EndPopup();
        }

        // Actors > Modified tab: every Modified NPC in the game, loaded or not; made each time the tab is opened (like Find),
        // and after a load, a reset or a session.
        void DrawModifiedTab()
        {
            const bool  scanning = Logging::ScanningModified();
            static auto lastDrawn = std::chrono::steady_clock::time_point{};
            const auto  now = std::chrono::steady_clock::now();
            if (now - lastDrawn > std::chrono::milliseconds(500) && !scanning) {
                Logging::ScanModified();
            }
            lastDrawn = now;
            const auto rows = Logging::ModifiedRows();
            ExportButton(rows);
            SameLine();
            RevertAllButton(rows.size());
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
            const auto rows = Logging::RecentRows();
            BeginDisabled(rows.empty());
            if (Button("Clear Recent")) {
                Logging::ClearRecent();
            }
            EndDisabled();
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip("Empties this list. Your NPCs and their looks stay as they are.");
            }
            const auto shown = SearchRows(rows, 3);
            DrawTable("##recent", rows, shown, scanning ? "Looking..." : "No recent NPCs yet.");
        }

        // Logging page, Actors (0.4.84; 0.4.91 tabs Scan / Modified; 0.4.212 Find). A click on a row makes that actor the target.
        void DrawActors()
        {
            if (!FoldSection(kNpcSection)) {
                return;
            }
            bool hide = HideGeneric();
            if (Checkbox("Hide Generic Names", &hide)) {
                Hotkey::SetText("hideGeneric", hide ? "1" : "0");
            }
            if (IsItemHovered()) {
                SolidTooltip("Hides NPCs with common names like Planter or Stormcloak Soldier.\n"
                             "Named NPCs, Lazy Followers and NPCs you've edited always show.");
            }
            DrawExportBox();
            DrawDeletePackBox();
            DrawRemoveBox();
            DrawPackState();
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
            if (BeginTabItem("Recent")) {
                g_tabNow = 3;
                DrawRecentTab();
                EndTabItem();
            }
            if (BeginTabItem("Modified")) {
                g_tabNow = 2;
                DrawModifiedTab();
                EndTabItem();
            }
            if (BeginTabItem("Import")) {
                g_tabNow = 4;
                DrawImportTab();
                EndTabItem();
            }
            EndTabBar();
            // A click on an empty spot of the page: nothing is selected any more. With Ctrl / Shift it was meant for a row
            constexpr auto kHere = ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy | ImGuiHoveredFlags_AllowWhenBlockedByPopup;
            if (IsMouseClicked(ImGuiMouseButton_Left) && IsWindowHovered(kHere) && !IsAnyItemHovered() && !KeyHeld(VK_CONTROL) && !KeyHeld(VK_SHIFT)) {
                g_selected.clear();
                g_anchor.clear();
                g_importSelected.clear();
                g_importAnchor.clear();
            }
        }

        // A list of the Plugin Status in a box of 5 lines at most with a scroll bar of its own: the NPC table below keeps its room.
        // With the NPCs section closed there is no table, and the box shows all of its lines (the page scrolls if they are too many).
        // a_height: how high all of its lines are. EndStatusBox() after the lines.
        void BeginStatusBox(const char* a_id, float a_height)
        {
            const auto* style = GetStyle();
            const float pad = (style ? style->WindowPadding.y : 8.0f) * 2.0f;
            const float most = SectionClosed(kNpcSection) ? a_height : GetTextLineHeightWithSpacing() * 5.0f;
            BeginChild(a_id, ImVec2{ 0.0f, std::min(a_height, most) + pad }, ImGuiChildFlags_Border);
            SetWindowFontScale(1.0f);
        }

        // One click of the mouse wheel moves the box one line. ImGui moves a window by 5 times its text size, read between two frames, and that
        // was most of the box: the size left behind here is a small one, BeginStatusBox sets the real one before anything is drawn.
        void EndStatusBox()
        {
            SetWindowFontScale(0.25f);
            EndChild();
        }

        // The Logging page (0.4.84): Target, RaceMenu, Actors.
        // Plugin + game version and every warning / error logged since
        // the game started (Status) - a hook another mod took, a skee / RaceMenu part not found (that feature is off).
        void DrawStatus()
        {
            const auto rows = Status::Rows();
            const auto errors = static_cast<std::size_t>(std::ranges::count_if(rows, [](const Status::Row& r) { return r.error; }));
            const auto warnings = rows.size() - errors;
            // Closed: the warnings still show beside the heading
            std::string note = warnings > 0 ? std::format("{} Warning(s)", warnings) : std::string();
            if (errors > 0) {
                note += std::format("{}{} Error(s)", note.empty() ? "" : " and ", errors);
            }
            if (!FoldSection("Plugin Status", false, note)) {
                return;
            }
            const auto ver = REL::Module::get().version();
            Text("ShowRaceMenu NPC %s - Skyrim %u.%u.%u", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string(".").c_str(), ver.major(),
                ver.minor(), ver.patch());
            // The warning count first (no tooltip), then Compatible Mods
            if (rows.empty()) {
                TextColored(ImVec4{ 0.45f, 0.85f, 0.45f, 1.0f }, "Everything is working. No warnings so far.");
            } else {
                TextColored(ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f }, "%zu Warning(s) and %zu Error(s) so far. See SKSE\\ShowRaceMenuNPC.log for details.",
                    warnings, errors);
            }
            // The mods this plugin has its own handling for (green = installed, grey = not: that part does nothing)
            if (TreeNode("##statusmods", "Compatible Mods")) {
                BeginStatusBox("##statusmodsbox", GetTextLineHeightWithSpacing() * static_cast<float>(std::size(Status::Mods()) + std::size(Status::UnknownAddons())));
                for (const auto& mod : Status::Mods()) {
                    if (mod.found) {
                        TextColored(ImVec4{ 0.45f, 0.85f, 0.45f, 1.0f }, "%s", mod.name);
                    } else {
                        TextDisabled("%s (Not Installed)", mod.name);
                    }
                    if (IsItemHovered()) {
                        SolidTooltip(mod.what);
                    }
                }
                // RaceMenu add-ons this plugin does not know (Status::ScanAddons)
                for (const auto& dll : Status::UnknownAddons()) {
                    TextColored(ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f }, "%s (Unknown RaceMenu Add-on)", dll.c_str());
                    if (IsItemHovered()) {
                        SolidTooltip("This RaceMenu add-on is new to ShowRaceMenu NPC. When you edit an NPC, it might\n"
                                     "change your own character instead. If it does, please report it.");
                    }
                }
                EndStatusBox();
                TreePop();
            }
            if (!rows.empty() && TreeNode("##statusrows", "Warning")) {
                std::vector<std::string> lines;
                for (const auto& row : rows) {
                    lines.push_back(std::format("{} {}{}", row.firstTime, row.text, row.count > 1 ? std::format(" (x{})", row.count) : std::string()));
                }
                const auto* style = GetStyle();
                const float bar = (style ? style->WindowPadding.x * 2.0f + style->ScrollbarSize : 32.0f);
                const float room = GetContentRegionAvail().x - bar;
                float       height = 0.0f;
                for (const auto& line : lines) {
                    height += CalcTextSize(line.c_str(), nullptr, false, std::max(room, 100.0f)).y + (style ? style->ItemSpacing.y : 4.0f);
                }
                BeginStatusBox("##statusrowsbox", height);
                for (std::size_t i = 0; i < rows.size(); ++i) {
                    const ImVec4 colour = rows[i].error ? ImVec4{ 1.0f, 0.45f, 0.45f, 1.0f } : ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f };
                    PushStyleColor(ImGuiCol_Text, colour);
                    TextWrapped("%s", lines[i].c_str());
                    PopStyleColor();
                }
                EndStatusBox();
                TreePop();
            }
        }

        // The symbol that means a tab in RaceMenu's search (RealMenu::TabSymbol): the box, Clear (no symbol: the search
        // finds sliders only) and Reset.
        void TabSymbolRow()
        {
            const auto now = RealMenu::TabSymbol();
            const auto tip = std::format("In RaceMenu's search, type this and the start of a tab's name to go to that tab.\n"
                                         "{}mak goes to Makeup, for example. Press Enter to stay there.\n"
                                         "\n"
                                         "Click the box and type the symbol you want. Letters and numbers don't work.",
                now.empty() ? RealMenu::kDefaultTabSymbol : now);
            std::array<char, 16> text{};
            now.copy(text.data(), text.size() - 1);
            AlignTextToFramePadding();
            Text("Tab Search Symbol:");
            if (IsItemHovered()) {
                SolidTooltip(tip.c_str());
            }
            SameLine();
            SetNextItemWidth(CalcTextSize("(none)").x + GetFontSize());
            if (InputTextWithHint("##tabsymbol", "(none)", text.data(), text.size(), ImGuiInputTextFlags_AutoSelectAll)) {
                RealMenu::PickTabSymbol(text.data());  // the last one typed counts
            }
            if (IsItemHovered()) {
                SolidTooltip(tip.c_str());
            }
            SameLine();
            BeginDisabled(now.empty());
            if (Button("Clear##tabsymbol")) {
                RealMenu::PickTabSymbol("");
            }
            EndDisabled();
            if (!now.empty() && IsItemHovered()) {
                SolidTooltip("Turn this off. The search still finds sliders.");
            }
            SameLine();
            BeginDisabled(now == RealMenu::kDefaultTabSymbol);
            if (Button("Reset##tabsymbol")) {
                RealMenu::PickTabSymbol(RealMenu::kDefaultTabSymbol);
            }
            EndDisabled();
            if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SolidTooltip(std::format("Back to {}", RealMenu::kDefaultTabSymbol).c_str());
            }
        }

        // The Logging page's Options: the checkboxes, Reset Player and Clean Everything.
        void DrawOptions()
        {
            if (!FoldSection("Options", true)) {
                return;
            }
            OptionBox("Confirm Presets and Sculpts",
                "Asks first before you load a preset or import a head,\n"
                "and before a save or export replaces a file you already have.", Hotkey::Option::kConfirmPresets);
            // Greyed out while RaceMenu Enhancer does the same: two switches before each load, and its own waits long on an NPC
            const bool enhancer = Status::EnhancerSwitchesRace();
            BeginDisabled(enhancer);
            OptionBox("Auto Correct Apply Preset",
                "When you load a preset, this switches to the race and sex it was made for first.\n"
                "Works on NPCs and your own character, and can take a few seconds.\n"
                "If the preset doesn't say its race, nothing is switched.",
                Hotkey::Option::kPresetRaceSex);
            EndDisabled();
            if (enhancer) {
                if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    SolidTooltip("RaceMenu Enhancer is set to do this too, and on an NPC it's slow: it waits 6 seconds for each switch.\n"
                                 "To use this one instead, turn off Switch Race/Sex at the bottom of Enhancer's Presets panel.\n"
                                 "While greyed out, this keeps working the way you last set it.");
                }
                SameLine();
                TextColored(ImVec4{ 1.0f, 0.75f, 0.30f, 1.0f }, "Turn off Switch Race/Sex in RaceMenu Enhancer to use this.");
            }
            OptionBox("Dynamic Head Hair",
                "Makes normal hairs fit custom races with a bigger or smaller head, like Frieren.\n"
                "Works on NPCs and your own character. Hair that came with the race stays as it is.\n"
                "Hair Positioner still works on top of it. If you moved a hair by hand before, set it back to 0.",
                Hotkey::Option::kHairFit);
            OptionBox("Unisex Hair",
                "Adds the other sex's hairs to the Hair slider in RaceMenu, after the normal ones.\n"
                "Works on NPCs and your own character. Counts the next time you open RaceMenu.",
                Hotkey::Option::kUnisexHair);
            OptionBox("Unisex Facial Hair",
                "Adds the other sex's facial hair to the Facial Hair slider in RaceMenu, so women can have beards.\n"
                "Works on NPCs and your own character. Counts the next time you open RaceMenu.",
                Hotkey::Option::kUnisexFacialHair);
            OptionBox("Unisex Scars",
                "Adds the other sex's scars to the Scars slider in RaceMenu, after the normal ones.\n"
                "Works on NPCs and your own character. Counts the next time you open RaceMenu.",
                Hotkey::Option::kUnisexScars);
            // 0.4.279 (user: from Lazy Followers NG)
            OptionBox("Full Inventory Player",
                "Shows everything you carry, even hidden items like skins and mod items.",
                Hotkey::Option::kFullInvPlayer);
            OptionBox("Full Inventory NPC",
                "Shows everything an NPC carries in Open NPC Inventory, even what it's wearing\n"
                "and hidden items.",
                Hotkey::Option::kFullInvNpc);
            // Saved NPC looks going on by themselves, and the ones held back after crashes (LookGuard)
            constexpr const char* kSafeTip = "Turn this on if the game keeps crashing right after you load a save.\n"
                                             "NPCs you've edited show their normal look, so you can see if one of them is the cause.\n"
                                             "If your own character has an NPC's preset on, its skin, colors and eyes stay off too.\n"
                                             "Your edits are safe and come back when you turn this off.";
            if (LookGuard::SafeLoad() && !Hotkey::GetOption(Hotkey::Option::kSafetyMode)) {
                // On by its hotkey, for this load only: shown checked, the option itself stays off
                bool on = true;
                BeginDisabled(true);
                Checkbox("Safe Mode", &on);
                EndDisabled();
                if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    SolidTooltip(kSafeTip);
                }
                SameLine();
                TextColored(kOrange, "Forced Safe Mode is on for this save because you held its hotkey. Load again to turn it off.");
            } else {
                OptionBox("Safe Mode", kSafeTip, Hotkey::Option::kSafetyMode);
            }
            OptionBox("Logging",
                "Writes more details to ShowRaceMenuNPC.log.\n"
                "Found a bug? Turn this on, make it happen again, then send the log.",
                Hotkey::Option::kDetailedLog);
            TabSymbolRow();
            if (const auto held = LookGuard::HeldBack(); !held.empty()) {
                std::vector<std::string> names;
                for (const auto& n : held) {
                    names.push_back(HeldBackName(n));
                }
                TextColored(kOrange, "Held Back After Crashes: %s", util::FirstNames(names, 3).c_str());
                if (TipButton("Allow Again", "The game crashed twice in a row while loading these looks, so they're off for now.\n"
                                             "Click to try them again. They come back the next time those NPCs load.\n"
                                             "For your own character, load your save again.\n"
                                             "If the game crashes again, please send the log.")) {
                    LookGuard::AllowAll();
                    Logging::RescanSoon(0);  // the orange 'Modified' goes
                    Logging::ScanRecent();
                }
            }
            ResetPlayerButton();
            // Every edit gone: NPCs, Lazy Followers, the player's NPC preset, this mod's files
            {
                const auto state = Logging::UninstallState();
                BeginDisabled(state == Logging::Uninstall::kProcessing || RealMenu::Active());
                constexpr const char* kUninstallId = "Clean Everything##srmnpcuninstall";
                if (Button("Clean Everything", ResetButtonSize())) {
                    OpenPopup(kUninstallId);
                }
                EndDisabled();
                if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    SolidTooltip("Removes every edit you made with this mod and deletes its files.\n"
                                 "Presets you saved yourself are kept. The game saves when you close this window.\n"
                                 "\n"
                                 "You only need this before uninstalling if:\n"
                                 "- your own character has an NPC's preset on\n"
                                 "- you edited Lazy Followers and use Lazy Followers NG older than 1.5.9\n"
                                 "\n"
                                 "NPCs near you are reset one at a time, every 2 seconds. If some are left, go near them\n"
                                 "and press it again.");
                }
                if (BeginBox(kUninstallId)) {
                    Text("Remove every edit you made with ShowRaceMenu NPC?");
                    Text("All NPCs and Lazy Followers get their original look back, in all your saves.\n"
                         "This can't be undone. To keep a look, save it as a RaceMenu preset first.");
                    if (RealMenu::NpcLookOnPlayer()) {
                        Text("The NPC's preset on your own character comes off too.");
                    }
                    if (Button("Yes", YesNoSize())) {
                        Logging::UninstallAll();
                        CloseCurrentPopup();
                    }
                    SameLine();
                    if (Button("No", YesNoSize())) {
                        CloseCurrentPopup();
                    }
                    EndPopup();
                }
                if (state == Logging::Uninstall::kProcessing) {
                    SameLine();
                    TextColored(kOrange, "Processing...");
                } else if (state == Logging::Uninstall::kDone) {
                    SameLine();
                    TextColored(kGreen, "Done");
                    SameLine();  // then a game save - made once this window is closed
                    if (Logging::UninstallSaved()) {
                        TextColored(kGreen, "- Game Saved");
                    } else {
                        TextColored(kOrange, "- Saves when you close this window...");
                    }
                    if (const auto [files, bytes] = Logging::UninstallDeleted(); files > 0) {
                        SameLine();
                        TextColored(kGreen, "- %zu Files Deleted, %.1f MB Freed", files, static_cast<double>(bytes) / (1024.0 * 1024.0));
                        if (IsItemHovered()) {
                            SolidTooltip("This is the space the files really took up. Windows compresses them,\n"
                                         "so the size shown in a folder can be much bigger.\n"
                                         "Most of it is slider files for your head mods, not your edits. They're made again when you start the game.");
                        }
                    }
                    if (const auto skipped = Logging::UninstallSkipped(); skipped > 0) {
                        SameLine();
                        TextColored(kOrange, "(%zu couldn't be reset. Go near them and press again.)", skipped);
                    }
                }
            }
        }

        void __stdcall RenderLogging()
        {
            Logging::PageShown();  // automatic scans from now on
            Logging::RefreshLocations();  // Location column follows the actors (once a second)
            // The Target and RaceMenu sections are gone (Actors list right-click / hotkeys do the same)
            if (Edit::OpenPending()) {
                TextColored(kValueBlue, "Opens when you close this menu.");
            }
            // The RaceMenu queue (Actors right-click "Open RaceMenu (N)") and its stop
            if (const auto queued = Edit::QueueNames(); !queued.empty()) {
                std::string names;
                for (const auto& n : queued) {
                    names += (names.empty() ? "" : ", ") + n;
                }
                TextColored(kValueBlue, "RaceMenu Queue (%zu): %s", queued.size(), names.c_str());
                if (TipButton("Stop RaceMenu Queue", "Skips the NPCs still waiting. If RaceMenu is open now, it stays open.")) {
                    Edit::StopQueue();
                }
            }

            DrawOptions();
            DrawStatus();
            DrawActors();
        }

        // The Hotkeys page (was "Edit NPC"; 0.4.84 Target / RaceMenu moved to Logging).
        void __stdcall RenderHotkeys()
        {
            Section("Hotkeys", true);
            HotkeyRow("Open Window", "Opens or closes this mod's window. Esc or the X closes it too.",
                Hotkey::Key::kOpenWindow);
            // Was "Show RaceMenu"
            HotkeyRow("ShowRaceMenu Player", "Opens RaceMenu on your own character (same as the console's showracemenu).", Hotkey::Key::kPlayerMenu);
            HotkeyRow("Open NPC Inventory",  // was "Open Inventory"
                "Opens the inventory of the NPC you're looking at, so you can take or give items\n"
                "like with a follower. Works on any living NPC nearby. Press it again to close.",
                Hotkey::Key::kOpenInventory);
            HotkeyRow("Inventory Equip Toggle",  // was "Equip / Unequip Key"
                "Hold this and click an item in an NPC's inventory to make the NPC equip or unequip it.\n"
                "Click one of your own items to give it to the NPC and equip it.\n"
                "Works with weapons, armor, ammo and torches.",
                Hotkey::Key::kEquipKey);
            HotkeyRow("ShowRaceMenu NPC",  // was "Show RaceMenu on NPC"
                "Opens RaceMenu on the NPC you're looking at.", Hotkey::Key::kNpcMenu);
            // One reset key (the old 'Reset NPC' key, if set in the file, does the same)
            HotkeyRow("Reset NPC",
                "Gives the NPC you're looking at its original look back.\n"
                "Works on Lazy Followers too.\n"
                "In RaceMenu it resets the NPC you're editing: it asks first, then RaceMenu closes and opens again.",
                Hotkey::Key::kRestore);
            HotkeyRow("Reset Player",
                "Loaded a preset or changed race and don't like it? This gives your character the look from before.\n"
                "RaceMenu opens and closes by itself for a few seconds, so don't press anything until it's done.\n"
                "Works in your own RaceMenu too: it asks first, and RaceMenu opens again after.",
                Hotkey::Key::kResetPlayer);
            HotkeyRow("Safe Mode",
                "Can't load a save? Hold this, then load it. Keep holding until the loading screen shows.\n"
                "Edited NPCs show their normal look until you load again. Your edits are kept.",
                Hotkey::Key::kSafeMode);
            HotkeyRow("Stop RaceMenu Queue",
                "Skips the NPCs still waiting for RaceMenu. If RaceMenu is open now, it stays open.",
                Hotkey::Key::kStopQueue);
            HotkeyRow("Freeze NPC Toggle",
                "Stops the NPC you're looking at, animations too, so it's easier to pick.\n"
                "If you're not looking right at one, it takes the closest NPC in front of you.\n"
                "Press it again to let the NPC go.",
                Hotkey::Key::kFreeze);
            Section("Hotkeys When RaceMenu Is Open");  // the in-menu keys under their own heading
            HotkeyRow("RaceMenu Leave",
                "Undoes everything since you opened RaceMenu, then closes it.\n"
                "Give it a few seconds and don't press anything until it's done.",
                Hotkey::Key::kLeaveUndo);
            HotkeyRow("RaceMenu Undo",
                "Goes back one step, up to 100 steps. Works for sliders, race, sex, presets, colors,\n"
                "makeup and paints. Race and sex take a few seconds. Sculpt edits can't be undone here.",
                Hotkey::Key::kUndo);
            HotkeyRow("RaceMenu Redo",
                "Brings back a step you undid. Once you change something new, there's nothing left to redo.",
                Hotkey::Key::kRedo);
            HotkeyRow("RaceMenu Outfit Toggle",
                "Takes off all armor. Press it again to put it back on.\n"
                "Everything goes back on when RaceMenu closes.",
                Hotkey::Key::kOutfit);
            HotkeyRow("RaceMenu Helmet Toggle",  // was "Helmet Toggle"
                "Takes off the helmet, hood or circlet. Press it again to put it back on.\n"
                "It goes back on when RaceMenu closes.",
                Hotkey::Key::kHelmet);
            TextDisabled("Click a button, then press the key you want. Ctrl, Shift and Alt work too. Esc cancels.");
            TextDisabled("Enter alone doesn't work for the RaceMenu keys, because RaceMenu uses it. Ctrl + Enter is fine.");
        }

        SKSEMenuFramework::Model::WindowInterface* g_window = nullptr;  // our own window (AddWindow)

        // Opens / closes our window. Closed: a hotkey press can reach the game as Toggle POV and the window takes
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

        // Our window and SKSE
        // Menu Framework's main window closed; a pending RaceMenu open runs (it waits for the close). Main thread.
        void CloseMenus()
        {
            SetWindowOpen(false);
            if (auto main = SKSEMenuFramework::GetMainWindow(); main && main->IsOpen.exchange(false)) {
                logger::info("Logging: SKSE Menu Framework window closed (an action from the Actors list)");
                Edit::OnFrameworkClosed();  // once: it takes its pending flags
            }
        }

        // Our window, drawn every frame by SKSE Menu Framework while open - the two pages as tabs.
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
        SKSEMenuFramework::AddSectionItem("Logging", RenderLogging);  // Logging first, Hotkeys (was Edit NPC) below
        SKSEMenuFramework::AddSectionItem("Hotkeys", RenderHotkeys);
        static auto* event = new SKSEMenuFramework::Model::Event(OnFrameworkEvent, 0.0f);
        (void)event;
        g_window = SKSEMenuFramework::AddWindow(RenderWindow);  // opened by the Open Window hotkey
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
