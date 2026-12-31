// BeardBrowColours - "Facial Hair Color" (Hair tab) and "Brow Color" (Brow tab) in RaceMenu (player + NPC), and where the picked colours
// are kept. Both follow Hair Color until one is picked. The colouring itself: PartColours.
//   panel   one slider each right below its part: 0 = the hair's colour, 1 and up = the hair colours of the race as in Hair Color's own
//           slider, with RaceMenu's colour square + picker. The panel takes an entry as a
//           coloured one when it answers hasColor / isColorEnabled and has a tint type; ours are numbers RaceMenu does not use, so the
//           picked colour comes back as RSM_TintColorChange with that number (ModEventFilter -> PartColourEvent).
//           Only with the slider that changes the part (Facial Hair, Brow Type); RaceMenu's Hair Color is hidden while there is no other hair to pick.
//   looks   "srmnpcPartColors" in the NPC's look file, race / sex looks, undo steps and presets. A look without it: the hair's colour.
//   player  in the save, a record of its own (RaceSwitch)
//   Hair Color  RaceMenu's own square there waits for its scripts (~0.1 s); while that slider moves it is set with ours, in step

#include "Internal.h"

#include "PlainHair.h"

namespace RealMenu
{
    namespace
    {
        constexpr const char* kPartColours = "srmnpcPartColors";

        // One of the two entries.
        struct Entry
        {
            const char*           label;
            int                   tab;       // RaceMenu's tab: HAIR 256, BROW 64
            const char*           callback;
            const char*           edit;      // name of its undo step
            int                   tintType;  // RaceMenu's own go up to 259
            PartColours::Colour   PartColours::Colours::*colour;
        };

        constexpr std::array<Entry, 2> kEntries{ { { "Facial Hair Color", 256, "SRMNPC_BeardColor", "RSM_BeardColorChange", 300, &PartColours::Colours::beard },
            { "Brow Color", 64, "SRMNPC_BrowColor", "RSM_BrowColorChange", 301, &PartColours::Colours::brows } } };

        std::atomic<bool>    g_entriesShown{ false };
        std::string          g_entriesState;  // UI thread: what the entries show now
        std::string          g_entriesFor;    // UI thread: the race, sex and entries they were made for
        std::uint32_t        g_entriesTried = 0;  // UI thread: the list's length after the last try to add them
        std::array<int, kEntries.size()> g_entryAt{ -1, -1 };  // UI thread: where they are in the list
        constexpr const char* kHairSlider = "ChangeHairColorPreset";
        constexpr std::int64_t kHairSquareMs = 1000;  // RaceMenu's scripts are through by then
        std::int64_t         g_hairSquareUntil = 0;  // UI thread: the Hair Color slider has just moved
        int                  g_hairAt = -1;          // UI thread: where it is in the list
        std::mutex           g_atOpenLock;
        // A hair made with the skin's shader takes the hair colour only once the user has picked one: a preset's author chose the hair as it is.
        struct HairPick
        {
            std::int64_t  until = 0;    // a pick is still going on: RaceMenu's scripts put it on some frames later
            std::int64_t  deaf = 0;     // until then the colours sent are a preset's
            std::int64_t  frame = 0;    // the last frame of RaceMenu
            std::uint32_t first = 0;    // the colour as RaceMenu opened or a look was loaded
            bool          on = false;   // the hair took it then already
        };
        HairPick g_hairPick;  // UI thread

        // Each frame of RaceMenu: PartColours' skinHair of a_actor after a pick. The first colour again (Undo): off again.
        void SkinHairFrame(RE::Actor* a_actor, std::uint32_t a_hair)
        {
            const auto now = NowMs();
            const auto base = a_actor->GetActorBase();
            auto       colours = PartColours::Of(base);
            if (now - g_hairPick.frame > 1000 || now < g_hairPick.deaf) {
                g_hairPick.first = a_hair;
                g_hairPick.on = colours.skinHair;
            }
            g_hairPick.frame = now;
            if (now > g_hairPick.until) {
                return;
            }
            const bool on = g_hairPick.on || a_hair != g_hairPick.first;
            if (colours.skinHair != on && (!on || PlainHair::SkinHairOn(a_actor))) {
                colours.skinHair = on;
                PartColours::Put(base, colours);
                logger::info("RealMenu: {} - its hair is made like skin, it {} the hair colour now", a_actor->GetDisplayFullName(), on ? "takes" : "no longer takes");
            }
        }

        PartColours::Colours g_atOpen;        // as RaceMenu opened

        // Answers "yes" / "no" for the panel (hasColor, isColorEnabled / hasGlow).
        class Answer : public RE::GFxFunctionHandler
        {
        public:
            explicit Answer(bool a_yes) :
                _yes(a_yes) {}

            void Call(Params& a_params) override
            {
                if (a_params.retVal) {
                    a_params.retVal->SetBoolean(_yes);
                }
            }

        private:
            const bool _yes;
        };

        // The hair colour a_actor has now, 0xRRGGBB.
        std::uint32_t HairNow(RE::Actor* a_actor)
        {
            const auto base = a_actor->GetActorBase();
            const auto form = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
            if (form) {
                return static_cast<std::uint32_t>(form->color.red) << 16 | static_cast<std::uint32_t>(form->color.green) << 8 | form->color.blue;
            }
            return ShownHairColor(a_actor).value_or(0);
        }

        // The hair colours of a_actor's race + sex, in the order of the Hair Color slider.
        std::vector<std::uint32_t> RaceHairColours(RE::Actor* a_actor)
        {
            std::vector<std::uint32_t> out;
            const auto                 base = a_actor->GetActorBase();
            const auto                 race = a_actor->GetRace();
            const auto                 face = base && race ? race->faceRelatedData[base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale] : nullptr;
            if (face && face->availableHairColors) {
                for (const auto form : *face->availableHairColors) {
                    if (form) {
                        out.push_back(static_cast<std::uint32_t>(form->color.red) << 16 | static_cast<std::uint32_t>(form->color.green) << 8 | form->color.blue);
                    }
                }
            }
            return out;
        }

        // The slider value of a_colour: its place in a_list, or the nearest one's (from the picker). a_now stays if it is right already.
        int SliderValue(const PartColours::Colour& a_colour, const std::vector<std::uint32_t>& a_list, int a_now)
        {
            if (!a_colour) {
                return 0;
            }
            if (a_now >= 1 && a_now <= static_cast<int>(a_list.size()) && a_list[a_now - 1] == *a_colour) {
                return a_now;
            }
            int best = 1, least = INT_MAX;
            for (std::size_t i = 0; i < a_list.size(); ++i) {
                int away = 0;
                for (const int shift : { 0, 8, 16 }) {
                    const int d = static_cast<int>((a_list[i] >> shift) & 0xFF) - static_cast<int>((*a_colour >> shift) & 0xFF);
                    away += d * d;
                }
                if (away < least) {
                    least = away;
                    best = static_cast<int>(i) + 1;
                }
            }
            return best;
        }

        // The panel's list and its entries. False: no menu.
        bool PanelList(RE::GFxValue& a_list, RE::GFxValue& a_entries)
        {
            const auto ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            const auto movie = menu ? menu->uiMovie : nullptr;
            return movie && movie->GetVariable(&a_list, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance.itemList") && a_list.IsObject() &&
                   a_list.GetMember("entryList", &a_entries) && a_entries.IsArray();
        }

        // Where the slider of the part a_e colours is in the panel's list (-1: none, the part cannot be changed).
        int PartSlider(const Entry& a_e)
        {
            using Type = RE::BGSHeadPart::HeadPartType;
            return PartSliderRow(a_e.colour == &PartColours::Colours::beard ? Type::kFacialHair : Type::kEyebrows);
        }

        // a_actor's slot for facial hair holds that (or nothing), no ears.
        bool FacialHairSlot(RE::Actor* a_actor)
        {
            if (g_active && OnlyEarsInFacialSlot(a_actor)) {
                return false;
            }
            const auto part = a_actor->GetActorBase()->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kFacialHair);
            return !part || PartColours::IsFacialHair(part);
        }

        // UI thread: a_do for each of our entries in the open menu's list. False: no menu / none there.
        bool ForEntries(const std::function<void(RE::GFxMovieView*, RE::GFxValue&, const Entry&)>& a_do)
        {
            const auto   ui = RE::UI::GetSingleton();
            const auto   menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            const auto   movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue list, entries;
            if (!movie || !PanelList(list, entries)) {
                return false;
            }
            bool found = false;
            for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
                RE::GFxValue entry, callback;
                if (!entries.GetElement(i, &entry) || !entry.IsObject() || !entry.GetMember("callbackName", &callback) || !callback.IsString()) {
                    continue;
                }
                for (const auto& e : kEntries) {
                    if (std::strcmp(callback.GetString(), e.callback) == 0) {
                        a_do(movie.get(), entry, e);
                        found = true;
                    }
                }
            }
            if (found) {
                list.Invoke("requestUpdate");
            }
            return found;
        }

        // a_entries has the slider a_callback at a_at.
        bool SliderAt(RE::GFxValue& a_entries, int a_at, const char* a_callback)
        {
            RE::GFxValue entry, callback;
            return a_at >= 0 && a_at < static_cast<int>(a_entries.GetArraySize()) && a_entries.GetElement(a_at, &entry) && entry.IsObject() &&
                   entry.GetMember("callbackName", &callback) && callback.IsString() && std::strcmp(callback.GetString(), a_callback) == 0;
        }

        // a_entries has our entry a_e at a_at.
        bool EntryAt(RE::GFxValue& a_entries, int a_at, const Entry& a_e)
        {
            return SliderAt(a_entries, a_at, a_e.callback);
        }

        // Each frame for a moment after a step of the Hair Color slider: its square in a_hair. Again when RaceMenu's scripts, a few steps
        // behind, put an earlier colour on it.
        void HairSquareNow(std::uint32_t a_hair)
        {
            RE::GFxValue list, entries, entry, fill;
            if (NowMs() > g_hairSquareUntil || !PanelList(list, entries)) {
                return;
            }
            if (!SliderAt(entries, g_hairAt, kHairSlider)) {
                g_hairAt = -1;
                for (int i = 0; g_hairAt < 0 && i < static_cast<int>(entries.GetArraySize()); ++i) {
                    if (SliderAt(entries, i, kHairSlider)) {
                        g_hairAt = i;
                    }
                }
            }
            if (g_hairAt < 0 || !entries.GetElement(g_hairAt, &entry)) {
                return;
            }
            const bool same = entry.GetMember("fillColor", &fill) && fill.IsNumber() &&
                              (static_cast<std::uint32_t>(static_cast<std::int64_t>(fill.GetNumber())) & 0xFFFFFF) == a_hair;
            if (!same) {
                entry.SetMember("fillColor", static_cast<double>(0xFF000000u | a_hair));
                list.Invoke("requestUpdate");
            }
        }

        // Where our entries are now, kept in g_entryAt. False: none there.
        bool FindEntries(RE::GFxValue& a_entries)
        {
            g_entryAt.fill(-1);
            bool found = false;
            for (int i = 0; i < static_cast<int>(a_entries.GetArraySize()); ++i) {
                for (std::size_t e = 0; e < kEntries.size(); ++e) {
                    if (EntryAt(a_entries, i, kEntries[e])) {
                        g_entryAt[e] = i;
                        found = true;
                    }
                }
            }
            return found;
        }

        // Our entries out of the list.
        void TakeOutEntries()
        {
            RE::GFxValue list, entries;
            while (PanelList(list, entries) && FindEntries(entries)) {
                const std::array<RE::GFxValue, 2> out{ RE::GFxValue(static_cast<double>(std::ranges::max(g_entryAt))), RE::GFxValue(1.0) };
                if (!entries.Invoke("splice", nullptr, out.data(), out.size())) {
                    return;
                }
            }
        }

        constexpr const char* kHairTab = "srmnpcTab";  // on RaceMenu's Hair Color row: its tabs, once it has been looked at

        // RaceMenu's Hair Color row in a_entries. False: not there.
        bool HairRow(RE::GFxValue& a_entries, RE::GFxValue& a_row)
        {
            for (int i = 0; i < static_cast<int>(a_entries.GetArraySize()); ++i) {
                if (SliderAt(a_entries, i, kHairSlider)) {
                    return a_entries.GetElement(i, &a_row);
                }
            }
            return false;
        }

        // RaceMenu's own Hair Color row is in no tab while there is no other hair to pick: the game makes the Hair slider for one hair or none too,
        // unlike the other two. The row stays in the list: RaceMenu writes the colour on it.
        void HairRowWithItsPart()
        {
            RE::GFxValue list, entries, row, tab;
            if (!PanelList(list, entries) || !HairRow(entries, row)) {
                return;
            }
            if (!row.GetMember(kHairTab, &tab) || !tab.IsNumber()) {
                if (!row.GetMember("filterFlag", &tab) || !tab.IsNumber()) {
                    return;
                }
                row.SetMember(kHairTab, tab.GetNumber());
            }
            RE::GFxValue hair, most;
            const int    at = PartSliderRow(RE::BGSHeadPart::HeadPartType::kHair);
            const bool   choice = at >= 0 && entries.GetElement(at, &hair) && hair.GetMember("sliderMax", &most) && most.IsNumber() && most.GetNumber() >= 1.0;
            row.SetMember("filterFlag", choice ? tab.GetNumber() : 0.0);
            if (!choice) {
                logger::info("RealMenu: no other hair to pick for this race - RaceMenu's Hair Color hidden");
            }
        }

        // Each frame of the menu: the list is there, or the menu has just filled it anew, and ours are not in it yet. RaceMenu asks its
        // scripts for their sliders half a second later; until then the rows below ours jumped down.
        void EntriesSoon()
        {
            RE::GFxValue list, entries, row;
            if (!PanelList(list, entries)) {
                return;
            }
            const auto length = entries.GetArraySize();
            if (length == 0 || length == g_entriesTried) {
                return;
            }
            // not the menu's own sliders yet, or looked at already: another script's sliders came to the end of it
            if (!HairRow(entries, row) || row.HasMember(kHairTab)) {
                g_entriesTried = length;
                return;
            }
            AddUnisexParts();  // first: it can add Facial Hair
            AddPartColourEntries();
        }

        // The entry's square and slider as a_colours says.
        void ShowOn(RE::GFxValue& a_entry, const Entry& a_e, const PartColours::Colours& a_colours, std::uint32_t a_hair, const std::vector<std::uint32_t>& a_list)
        {
            const auto&  own = a_colours.*a_e.colour;
            RE::GFxValue now;
            const int    at = a_entry.GetMember("position", &now) && now.IsNumber() ? static_cast<int>(now.GetNumber()) : 0;
            a_entry.SetMember("fillColor", static_cast<double>(0xFF000000u | own.value_or(a_hair)));
            a_entry.SetMember("position", static_cast<double>(SliderValue(own, a_list, at)));
        }

        // Our entries from the list's end to right below the slider of their part.
        void PlaceEntries()
        {
            RE::GFxValue list, entries;
            if (!PanelList(list, entries)) {
                return;
            }
            for (const auto& e : kEntries) {
                const int target = PartSlider(e);
                for (std::uint32_t i = 0; target >= 0 && i < entries.GetArraySize(); ++i) {
                    RE::GFxValue entry, callback;
                    if (!entries.GetElement(i, &entry) || !entry.IsObject() || !entry.GetMember("callbackName", &callback) || !callback.IsString() ||
                        std::strcmp(callback.GetString(), e.callback) != 0) {
                        continue;
                    }
                    if (static_cast<int>(i) > target + 1) {
                        const std::array<RE::GFxValue, 2> out{ RE::GFxValue(static_cast<double>(i)), RE::GFxValue(1.0) };
                        entries.Invoke("splice", nullptr, out.data(), out.size());
                        const std::array<RE::GFxValue, 3> in{ RE::GFxValue(static_cast<double>(target + 1)), RE::GFxValue(0.0), entry };
                        entries.Invoke("splice", nullptr, in.data(), in.size());
                    }
                    break;
                }
            }
            list.Invoke("requestInvalidate");
        }

        // Main thread, in RaceMenu: a_actor's part of a_e gets a_colour (none: the hair's again).
        void Pick(RE::Actor* a_actor, const Entry& a_e, const PartColours::Colour& a_colour)
        {
            const auto base = a_actor->GetActorBase();
            auto       colours = PartColours::Of(base);
            if (colours.*a_e.colour == a_colour) {
                return;
            }
            colours.*a_e.colour = a_colour;
            PartColours::Put(base, colours);
            PartColours::Follow(a_actor);
        }
    }

    PartColours::Colours PartColoursOf(const nlohmann::ordered_json& a_look)
    {
        return a_look.is_object() && a_look.contains(kPartColours) && a_look[kPartColours].is_string() ?
                   PartColours::FromLine(a_look[kPartColours].get_ref<const std::string&>()) :
                   PartColours::Colours{};
    }

    void PartColoursInto(nlohmann::ordered_json& a_look, RE::TESNPC* a_npc)
    {
        if (const auto colours = PartColours::Of(a_npc); colours.any()) {
            a_look[kPartColours] = PartColours::Line(colours);
        } else {
            a_look.erase(kPartColours);
        }
    }

    void ColoursIntoLook(nlohmann::ordered_json& a_look, RE::TESNPC* a_npc) { PartColoursInto(a_look, a_npc); }

    void PartColoursFromLook(RE::TESNPC* a_npc, const nlohmann::ordered_json& a_look)
    {
        PartColours::Put(a_npc, PartColoursOf(a_look));
    }

    void PartColoursIntoFile(const std::filesystem::path& a_file, RE::Actor* a_actor)
    {
        const auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!PartColours::Of(base).any()) {
            return;  // skee has just written the file new: nothing old in it
        }
        try {
            std::ifstream in(a_file);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object()) {
                logger::warn("RealMenu: beard / eyebrow colour not written into {} - not readable", PathText(a_file));
                return;
            }
            PartColoursInto(root, base);
            std::ofstream out(a_file, std::ios::trunc);
            out << LookText(root, a_file);
        } catch (const std::exception& e) {
            logger::warn("RealMenu: beard / eyebrow colour not written into {} - {}", PathText(a_file), e.what());
        }
    }

    void PartColoursFromPreset(const std::string& a_path)
    {
        const auto actor = MenuActor();
        const auto base = actor ? actor->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        std::ifstream     in(SavedPresetPath(a_path), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        nlohmann::ordered_json look;
        if (text.find(kPartColours) != std::string::npos) {  // most have none: not parsed
            look = nlohmann::ordered_json::parse(text, nullptr, false);
        }
        PartColoursFromLook(base, look);
    }

    void PartColoursOpened(RE::TESNPC* a_npc)
    {
        std::lock_guard lock(g_atOpenLock);
        g_atOpen = PartColours::Of(a_npc);
    }

    void PartColoursAsAtOpen(RE::TESNPC* a_npc)
    {
        std::lock_guard lock(g_atOpenLock);
        PartColours::Put(a_npc, g_atOpen);
    }

    std::string PlayerPartColoursForSave()
    {
        const auto colours = PartColours::Of(RE::PlayerCharacter::GetSingleton()->GetActorBase());
        return colours.any() ? PartColours::Line(colours) : std::string();
    }

    void PlayerPartColoursFromSave(const std::string& a_line)
    {
        PartColours::Put(RE::PlayerCharacter::GetSingleton()->GetActorBase(), PartColours::FromLine(a_line));
    }

    void AddPartColourEntries()
    {
        const auto actor = MenuActor();
        const auto base = actor ? actor->GetActorBase() : nullptr;
        const auto ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        const auto movie = menu ? menu->uiMovie : nullptr;
        RE::GFxValue panels;
        g_entriesShown = false;
        if (!base || !movie || !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject()) {
            return;
        }
        constexpr int kColoursTab = 8192;  // the panel's colour code works only on entries that are in it too
        const auto    colours = PartColours::Of(base);
        const auto    choices = RaceHairColours(actor.get());
        // Only for a part that can be changed: a colour alone, without Facial Hair / Brow Type above it, looks like a mistake
        std::array<bool, kEntries.size()> wanted{};
        for (std::size_t i = 0; i < kEntries.size(); ++i) {
            wanted[i] = PartSlider(kEntries[i]) >= 0 && (kEntries[i].colour != &PartColours::Colours::beard || FacialHairSlot(actor.get()));
        }
        HairRowWithItsPart();
        // Already there from EntriesSoon: made anew only when they are another race's
        auto made = std::format("{:X} {} {} {} {}", actor->GetRace() ? actor->GetRace()->GetFormID() : 0, base->IsFemale(), wanted[0], wanted[1], choices.size());
        RE::GFxValue list, entries;
        const bool   there = PanelList(list, entries) && FindEntries(entries) && made == g_entriesFor;
        if (!there) {
            TakeOutEntries();
        }
        g_entriesFor = std::move(made);
        for (std::size_t i = 0; i < kEntries.size(); ++i) {
            const auto& e = kEntries[i];
            if (there || !wanted[i]) {
                continue;
            }
            // Erin's race: RaceMenu calls that slot Eyelash there
            const bool lashes = e.colour == &PartColours::Colours::beard && IsErinRace(actor->GetRace());
            const auto text = std::format("{};;{};;{};;0;;{};;1;;{}", lashes ? "Eyelash Color" : e.label, e.tab | kColoursTab, e.callback,
                std::max<std::size_t>(choices.size(), 1), SliderValue(colours.*e.colour, choices, 0));
            RE::GFxValue line(text.c_str());
            panels.Invoke("RSM_AddSliders", nullptr, &line, 1);
        }
        const auto hair = HairNow(actor.get());
        const bool found = ForEntries([&](RE::GFxMovieView* a_movie, RE::GFxValue& a_entry, const Entry& a_e) {
            RE::GFxValue yes, no;
            a_movie->CreateFunction(&yes, RE::make_gptr<Answer>(true).get());
            a_movie->CreateFunction(&no, RE::make_gptr<Answer>(false).get());
            a_entry.SetMember("hasColor", yes);
            a_entry.SetMember("isColorEnabled", yes);
            a_entry.SetMember("hasGlow", no);
            a_entry.SetMember("tintType", static_cast<double>(a_e.tintType));
            ShowOn(a_entry, a_e, colours, hair, choices);
        });
        PlaceEntries();
        if (PanelList(list, entries)) {
            FindEntries(entries);
            g_entriesTried = entries.GetArraySize();
        }
        g_entriesState = std::format("{} {:06X}", PartColours::Line(colours), hair);
        g_entriesShown = found;
        static bool logged = false;
        if ((wanted[0] || wanted[1]) && !std::exchange(logged, true)) {
            logger::info("RealMenu: Facial Hair Color / Brow Color {} RaceMenu, {} hair colour(s) of the race on their sliders (logged once)",
                found ? "added to" : "could NOT be added to", choices.size());
        }
    }

    bool HairColourOnSlider(double a_position)
    {
        const auto actor = MenuActor();
        if (!actor || !actor->GetActorBase() || a_position < 0.0) {
            return true;
        }
        const auto choices = RaceHairColours(actor.get());
        const auto at = static_cast<std::size_t>(a_position + 0.5);
        return at < choices.size() && choices[at] == HairNow(actor.get());
    }

    void HairPicked()
    {
        if (NowMs() >= g_hairPick.deaf) {
            g_hairPick.until = NowMs() + 3000;
        }
    }

    void HairNotPicked()
    {
        g_hairPick.until = 0;
        g_hairPick.deaf = NowMs() + 3000;
    }

    void PartColoursFrame()
    {
        const auto actor = MenuActor();
        const auto base = actor ? actor->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        PartColours::Follow(actor.get());
        PlainHair::Now(actor.get());
        EntriesSoon();
        const auto hair = HairNow(actor.get());
        SkinHairFrame(actor.get(), hair);
        HairSquareNow(hair);
        if (!g_entriesShown) {
            return;
        }
        // another hair colour, a preset, undo: the squares follow
        const auto colours = PartColours::Of(base);
        auto       state = std::format("{} {:06X}", PartColours::Line(colours), hair);
        if (state != g_entriesState) {
            g_entriesState = std::move(state);
            const auto choices = RaceHairColours(actor.get());
            ForEntries([&](RE::GFxMovieView*, RE::GFxValue& a_entry, const Entry& a_e) { ShowOn(a_entry, a_e, colours, hair, choices); });
        }
    }

    bool PartColourEvent(const std::string& a_event, const RE::GFxValue* a_args, std::uint32_t a_count)
    {
        if (a_event == "RSM_HairColorChange") {
            g_hairSquareUntil = 0;  // the picker has set the square itself, the hair comes after
        }
        if (a_count < 3 || !a_args[1].IsString() || !a_args[2].IsNumber()) {
            return false;
        }
        if (a_event == "RSM_SliderChange" && std::strcmp(a_args[1].GetString(), kHairSlider) == 0) {
            g_hairSquareUntil = NowMs() + kHairSquareMs;
            return false;  // RaceMenu's scripts need it too
        }
        const Entry*        entry = nullptr;
        PartColours::Colour colour;
        const auto          actor = MenuActor();
        if (a_event == "RSM_TintColorChange") {
            const int type = static_cast<int>(a_args[2].GetNumber()) / 1000;
            const auto it = std::ranges::find(kEntries, type, &Entry::tintType);
            if (it == kEntries.end()) {
                return false;
            }
            entry = &*it;
            const auto argb = static_cast<std::uint32_t>(static_cast<std::int64_t>(std::strtod(a_args[1].GetString(), nullptr)));
            if ((argb >> 24) != 0) {  // nothing left of it: the hair's colour
                colour = argb & 0xFFFFFF;
            }
        } else if (a_event == "RSM_SliderChange") {
            const std::string_view callback = a_args[1].GetString();
            const auto             it = std::ranges::find_if(kEntries, [callback](const Entry& a_e) { return callback == a_e.callback; });
            if (it == kEntries.end()) {
                return false;
            }
            entry = &*it;
            if (const auto value = static_cast<std::size_t>(std::max(a_args[2].GetNumber(), 0.0) + 0.5); value >= 1 && actor) {
                const auto choices = RaceHairColours(actor.get());
                colour = value <= choices.size() ? choices[value - 1] : HairNow(actor.get());  // a race without a list: stays when the hair changes
            }
        } else {
            return false;
        }
        if (actor) {
            // The slider's own step is in RaceMenu Undo already, and the picker's (ModEventFilter). Kept whole only when a picked colour goes:
            // the slider cannot name it. Writing the look at each step made the slider stutter.
            const auto old = PartColours::Of(actor->GetActorBase()).*entry->colour;
            if (a_event == "RSM_SliderChange" && old && std::ranges::count(RaceHairColours(actor.get()), *old) == 0) {
                RaceSwitch::NoteUndoEdit(entry->edit);
            }
            if (g_active) {
                NoteEdit(entry->edit);
            }
            SKSE::GetTaskInterface()->AddTask([handle = actor->GetHandle(), entry, colour]() {
                const auto now = MenuActor();
                if (now && now->GetHandle() == handle) {
                    Pick(now.get(), *entry, colour);
                }
            });
        }
        return true;
    }
}
