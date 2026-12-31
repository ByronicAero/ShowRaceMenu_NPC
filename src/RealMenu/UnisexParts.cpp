// UnisexParts - the options Unisex Hair, Unisex Facial Hair and Unisex Scars: the other sex's parts in RaceMenu's own sliders (player + NPC).
//   lists    RaceMenu fills its part lists by race and sex when it opens. Once its panel is filled, the other sex's parts for that race, found by
//            the same rules (race, playable, sorted by editor ID), go behind the own ones: the own parts keep their places.
//   why then  the menu puts the first part of a list on the player for a part it does not find there: with beards in the list from the start,
//            every woman would get one.
//   off      the other sex's part is listed only while it is worn: another one picked, the slider ends before it. The list itself keeps it
//            until RaceMenu closes, for Undo.
// As they are the menu's own lists, RaceMenu's Choose Part, RaceMenu Enhancer's part picker and Undo work with them without anything of ours.

#include "Internal.h"

#include "Hotkey.h"

namespace RealMenu
{
    namespace
    {
        using Part = RE::BGSHeadPart;
        using Parts = std::vector<Part*>;

        // One of the three options and its slider.
        struct Kind
        {
            const char*        name;
            Hotkey::Option     option;
            Part::HeadPartType type;  // also the number of the menu's list
        };
        constexpr std::array<Kind, 3> kKinds{ { { "Hair", Hotkey::Option::kUnisexHair, Part::HeadPartType::kHair },
            { "Facial Hair", Hotkey::Option::kUnisexFacialHair, Part::HeadPartType::kFacialHair }, { "Scars", Hotkey::Option::kUnisexScars, Part::HeadPartType::kScar } } };

        // A list as it was filled last. UI thread. Empty: left as RaceMenu made it.
        struct State
        {
            std::tuple<RE::FormID, RE::FormID, bool> of;  // actor, race, woman
            Parts       parts;           // the own ones, then the other sex's
            std::size_t own = 0;         // how many are own ones
            Part*       seen = nullptr;  // the part worn when it was looked at last
            float       applied = FLT_MAX;  // the game's slider then: a pick in the menu changes it
            std::size_t shown = 0;       // how many places the slider has now
            std::chrono::steady_clock::time_point since{};  // when another part came on
        };
        std::array<State, kKinds.size()> g_states;
        std::array<bool, kKinds.size()>  g_on{};  // the options as RaceMenu opened: a list does not change under Undo's steps

        // The open menu, whom it edits, and the game's sliders for that race + sex.
        struct Open
        {
            RE::GPtr<RE::IMenu>       menu;
            RE::NiPointer<RE::Actor>  actor;
            RE::TESNPC*               base = nullptr;
            RE::BSTArray<Part*>*      lists = nullptr;
            RE::BSTArray<MenuSlider>* sliders = nullptr;
            RE::GFxValue              panels, list, entries;

            // The game's slider of the list a_type; -1: none. The place is also the slider's ID in the panel.
            int GameSlider(Part::HeadPartType a_type) const
            {
                for (std::uint32_t i = 0; i < sliders->size(); ++i) {
                    if (const auto& s = (*sliders)[i];
                        s.index == static_cast<std::uint32_t>(a_type) && std::strncmp(s.callback, "ChangeHeadPart", sizeof(s.callback)) == 0) {
                        return static_cast<int>(i);
                    }
                }
                return -1;
            }

            // The panel's row of the part slider a_type. -1: RaceMenu has none (Facial Hair of most women).
            int Row(Part::HeadPartType a_type) const
            {
                const int id = GameSlider(a_type);
                for (std::uint32_t i = 0; id >= 0 && i < entries.GetArraySize(); ++i) {
                    RE::GFxValue row, value;
                    if (entries.GetElement(i, &row) && row.IsObject() && row.GetMember("callbackName", &value) && value.IsString() &&
                        std::strcmp(value.GetString(), "ChangeHeadPart") == 0 && row.GetMember("sliderID", &value) && value.IsNumber() &&
                        static_cast<int>(value.GetNumber()) == id) {
                        return static_cast<int>(i);
                    }
                }
                return -1;
            }
        };

        // UI thread. None: no RaceMenu.
        std::optional<Open> FindMenu()
        {
            Open       o;
            const auto ui = RE::UI::GetSingleton();
            o.menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            o.actor = MenuActor();
            o.base = o.actor ? o.actor->GetActorBase() : nullptr;
            const auto movie = o.menu ? o.menu->uiMovie : nullptr;
            if (!movie || !o.base || !o.base->GetRace() || !movie->GetVariable(&o.panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") ||
                !o.panels.IsObject() || !o.panels.GetMember("itemList", &o.list) || !o.list.IsObject() || !o.list.GetMember("entryList", &o.entries) ||
                !o.entries.IsArray()) {
                return std::nullopt;
            }
            const auto at = reinterpret_cast<std::uintptr_t>(o.menu.get());
            o.lists = reinterpret_cast<RE::BSTArray<Part*>*>(at + 0x40);
            auto&      races = reinterpret_cast<RE::BSTArray<MenuRaceSliders>*>(at + 0x140)[o.base->IsFemale() ? 1 : 0];
            const auto race = *reinterpret_cast<const std::uint32_t*>(at + 0x188);
            if (race >= races.size()) {
                return std::nullopt;
            }
            o.sliders = &races[race].sliders;
            return o;
        }

        // UI thread. None: no RaceMenu, or its sliders are not there yet.
        std::optional<Open> Find()
        {
            auto o = FindMenu();
            // the panel shows these sliders: not in the middle of a race or sex change
            return o && o->Row(Part::HeadPartType::kHair) >= 0 ? std::move(o) : std::nullopt;
        }

        // Whom the menu edits, to tell one race and sex from another.
        std::tuple<RE::FormID, RE::FormID, bool> KeyOf(const Open& a_open)
        {
            return { a_open.actor->GetFormID(), a_open.base->GetRace()->GetFormID(), a_open.base->IsFemale() };
        }

        // The place of a_part in a_parts; -1: not in it.
        int PlaceIn(const Parts& a_parts, const Part* a_part)
        {
            const auto it = std::ranges::find(a_parts, a_part);
            return a_part && it != a_parts.end() ? static_cast<int>(it - a_parts.begin()) : -1;
        }

        // The part of a_type on a_base. Some parts bring a second one of their own type (the ruffs of the bird races), and that one can be alone on
        // the record: then the part of a_parts that brings it.
        Part* Worn(RE::TESNPC* a_base, Part::HeadPartType a_type, const Parts& a_parts)
        {
            if (const auto part = WornPart(a_base, a_type)) {
                return part;
            }
            for (std::int8_t i = 0; a_base->headParts && i < a_base->numHeadParts; ++i) {
                const auto second = a_base->headParts[i];
                if (!second || second->type.get() != a_type) {
                    continue;
                }
                const auto it = std::ranges::find_if(a_parts, [second](const Part* a_part) { return std::ranges::find(a_part->extraParts, second) != a_part->extraParts.end(); });
                return it != a_parts.end() ? *it : second;
            }
            return nullptr;
        }

        // 'no beard', 'no scar': a part without a mesh.
        bool NoMesh(const Part* a_part)
        {
            return !a_part->GetModel() || !*a_part->GetModel();
        }

        // Fills a_state for a_type: the parts for the actor's race. False: nothing of the other sex to list.
        bool Sort(const Open& a_open, Part::HeadPartType a_type, bool a_on, State& a_state)
        {
            const auto other = a_open.base->IsFemale() ? Part::Flag::kMale : Part::Flag::kFemale;
            const auto worn = WornPart(a_open.base, a_type);
            Part*      none = nullptr;
            Parts      own, others;
            for (const auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<Part>()) {
                if (!part || part->type.get() != a_type || !part->flags.all(Part::Flag::kPlayable) || !MenuListsPart(part, a_open.base->GetRace())) {
                    continue;
                }
                if (!part->flags.all(other)) {
                    own.push_back(part);
                } else if (a_type != Part::HeadPartType::kHair && NoMesh(part)) {
                    none = none ? none : part;
                } else if (a_on || part == worn) {
                    others.push_back(part);
                }
            }
            for (auto parts : { &own, &others }) {
                std::ranges::sort(*parts, [](const Part* a_a, const Part* a_b) { return std::strcmp(a_a->GetFormEditorID(), a_b->GetFormEditorID()) < 0; });
            }
            if (none && std::ranges::none_of(own, NoMesh)) {  // what takes a beard off again: women have none of their own
                if (own.empty()) {
                    own.push_back(none);
                } else if (!others.empty()) {
                    others.insert(others.begin(), none);
                }
            }
            if (own.empty() || others.empty()) {
                return false;
            }
            a_state.own = own.size();
            a_state.parts = std::move(own);
            a_state.parts.insert(a_state.parts.end(), others.begin(), others.end());
            return true;
        }

        // Where the slider stands while no listed part is worn.
        int PlaceForNone(const Open& a_open, Part::HeadPartType a_type, const Parts& a_parts)
        {
            const auto face = a_open.base->GetRace()->faceRelatedData[a_open.base->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale];
            if (face && face->headParts) {
                for (const auto part : *face->headParts) {
                    if (const int at = part && part->type.get() == a_type ? PlaceIn(a_parts, part) : -1; at >= 0) {
                        return at;  // the race's default one
                    }
                }
            }
            const auto none = std::ranges::find_if(a_parts, NoMesh);
            return none != a_parts.end() ? static_cast<int>(none - a_parts.begin()) : 0;
        }

        // The game's slider for a_type, which it makes for two parts or more only: a copy of another race's or the other sex's. The place of it.
        int AddGameSlider(Open& a_open, Part::HeadPartType a_type)
        {
            auto made = (*a_open.sliders)[a_open.GameSlider(Part::HeadPartType::kHair)];  // a copy: the array can move
            made.name = "Facial Hair";
            const auto both = reinterpret_cast<const RE::BSTArray<MenuRaceSliders>*>(reinterpret_cast<std::uintptr_t>(a_open.menu.get()) + 0x140);
            for (int sex = 0; sex < 2; ++sex) {
                for (const auto& race : both[sex]) {
                    for (const auto& s : race.sliders) {
                        if (s.index == static_cast<std::uint32_t>(a_type) && std::strncmp(s.callback, "ChangeHeadPart", sizeof(s.callback)) == 0) {
                            made.name = s.name;
                        }
                    }
                }
            }
            made.index = static_cast<std::uint32_t>(a_type);
            made.id = a_open.sliders->size();
            a_open.sliders->push_back(made);
            return static_cast<int>(made.id);
        }

        // The panel's row for the game's slider a_id, right below Hair and made like it. False: not added.
        bool AddRow(Open& a_open, int a_id)
        {
            const int    at = a_open.Row(Part::HeadPartType::kHair);
            RE::GFxValue hair, row, name;
            if (at < 0 || !a_open.entries.GetElement(at, &hair)) {
                return false;
            }
            a_open.menu->uiMovie->CreateObject(&row);
            hair.VisitMembers([&row](const char* a_name, const RE::GFxValue& a_value) {
                constexpr std::array kOfTheList{ "itemIndex", "clipIndex", "filteredIndex", "unfilteredIndex", "extraData" };
                if (std::ranges::none_of(kOfTheList, [a_name](const char* a_own) { return std::strcmp(a_own, a_name) == 0; })) {
                    row.SetMember(a_name, a_value);
                }
            });
            const char* text = (*a_open.sliders)[a_id].name;
            a_open.menu->uiMovie->CreateString(&name, text ? text : "Facial Hair");
            row.SetMember("text", name);
            row.SetMember("sliderID", static_cast<double>(a_id));
            const std::array<RE::GFxValue, 3> in{ RE::GFxValue(static_cast<double>(at + 1)), RE::GFxValue(0.0), row };
            return a_open.entries.Invoke("splice", nullptr, in.data(), in.size());
        }

        // The game's slider and the panel's row on the part worn now, with the text at the bottom of the screen for it.
        void Show(Open& a_open, std::size_t a_which)
        {
            const auto type = kKinds[a_which].type;
            auto&      state = g_states[a_which];
            const int  id = a_open.GameSlider(type);
            const int  at = a_open.Row(type);
            state.seen = Worn(a_open.base, type, state.parts);
            if (id < 0) {
                return;
            }
            const int worn = PlaceIn(state.parts, state.seen);
            const int place = worn >= 0 ? worn : PlaceForNone(a_open, type, state.parts);
            auto&     s = (*a_open.sliders)[id];
            s.max = static_cast<float>(state.parts.size() - 1);
            s.value = static_cast<float>(place);
            s.applied = worn >= 0 ? static_cast<float>(worn) : FLT_MAX;  // the game takes the old part off by it; FLT_MAX: 'none yet'
            state.applied = s.applied;
            state.shown = state.parts.size();
            state.since = std::chrono::steady_clock::now();
            RE::GFxValue row, charGen, data;
            if (at < 0 || !a_open.entries.GetElement(at, &row)) {
                return;
            }
            row.SetMember("sliderMax", static_cast<double>(s.max));
            row.SetMember("position", static_cast<double>(place));
            const std::array<RE::GFxValue, 2> args{ RE::GFxValue(static_cast<double>(id)), RE::GFxValue(static_cast<double>(place)) };
            if (a_open.menu->uiMovie->GetVariable(&charGen, "_global.skse.plugins.CharGen") && charGen.IsObject() &&
                charGen.Invoke("GetSliderData", &data, args.data(), args.size()) && data.IsObject()) {
                row.SetMember("extraData", data);
            }
        }

        // The option is off: the slider ends before the other sex's part once another one is worn, and has it again when Undo puts it on. Shorter
        // only after it rested a moment, not under the mouse. 
        void EndSlider(std::size_t a_which)
        {
            auto& state = g_states[a_which];
            if (g_on[a_which] || state.parts.empty() || state.own < 2) {
                return;
            }
            const auto want = std::max(state.own, static_cast<std::size_t>(PlaceIn(state.parts, state.seen) + 1));  // 'no beard' stands between them
            if (want == state.shown || (want < state.shown && std::chrono::steady_clock::now() - state.since < std::chrono::milliseconds(700))) {
                return;
            }
            auto         open = Find();
            RE::GFxValue row;
            const int    at = open ? open->Row(kKinds[a_which].type) : -1;
            if (at < 0 || !open->entries.GetElement(at, &row)) {
                return;
            }
            row.SetMember("sliderMax", static_cast<double>(want - 1));
            state.shown = want;
            open->list.Invoke("requestUpdate");
        }

        // UI thread, the panel was filled: the list of kKinds[a_which], its slider and its row.
        void Fill(Open& a_open, std::size_t a_which)
        {
            const auto type = kKinds[a_which].type;
            auto&      state = g_states[a_which];
            const bool known = state.of == KeyOf(a_open);
            state = {};
            state.of = KeyOf(a_open);
            if (!Sort(a_open, type, g_on[a_which], state)) {
                return;
            }
            // Only Facial Hair is added where RaceMenu has none: its row goes into the tab of Hair
            if (a_open.Row(type) < 0 && type != Part::HeadPartType::kFacialHair) {
                state.parts.clear();
                return;
            }
            const int id = a_open.GameSlider(type) >= 0 ? a_open.GameSlider(type) : AddGameSlider(a_open, type);
            if (a_open.Row(type) < 0 && !AddRow(a_open, id)) {
                logger::warn("RealMenu: RaceMenu's {} slider could not be added", kKinds[a_which].name);
            }
            auto& list = a_open.lists[static_cast<std::uint32_t>(type)];
            list.resize(static_cast<std::uint32_t>(state.parts.size()));
            std::ranges::copy(state.parts, list.begin());
            Show(a_open, a_which);
            if (!known) {
                logger::info("RealMenu: Unisex {} {} - {} own part(s), {} of the other sex behind them", kKinds[a_which].name, g_on[a_which] ? "on" : "off",
                    state.own, state.parts.size() - state.own);
            }
        }
    }

    RE::BGSHeadPart* WornPart(RE::TESNPC* a_base, RE::BGSHeadPart::HeadPartType a_type)
    {
        for (std::int8_t i = 0; a_base && a_base->headParts && i < a_base->numHeadParts; ++i) {
            if (const auto part = a_base->headParts[i]; part && part->type.get() == a_type && !part->IsExtraPart()) {
                return part;
            }
        }
        return nullptr;
    }

    int PartSliderRow(RE::BGSHeadPart::HeadPartType a_type)
    {
        const auto open = FindMenu();
        return open ? open->Row(a_type) : -1;
    }

    void UnisexOpened()
    {
        for (std::size_t i = 0; i < kKinds.size(); ++i) {
            g_states[i] = {};
            g_on[i] = Hotkey::GetOption(kKinds[i].option);
        }
    }

    void AddUnisexParts()
    {
        auto open = Find();
        if (!open) {
            return;
        }
        for (std::size_t i = 0; i < kKinds.size(); ++i) {
            // that slot holds the NPC's own ears: no beards there
            if (kKinds[i].type == Part::HeadPartType::kFacialHair && g_active && OnlyEarsInFacialSlot(open->actor.get())) {
                g_states[i] = {};
            } else {
                Fill(*open, i);
            }
        }
        open->list.Invoke("requestInvalidate");
        LendPickerSliders();
    }

    void UnisexFrame()
    {
        const auto actor = MenuActor();
        const auto base = actor ? actor->GetActorBase() : nullptr;
        for (std::size_t i = 0; base && i < kKinds.size(); ++i) {
            auto&      state = g_states[i];
            const auto worn = state.parts.empty() ? nullptr : Worn(base, kKinds[i].type, state.parts);
            if (state.parts.empty() || worn == state.seen) {
                EndSlider(i);
                continue;
            }
            auto open = Find();
            if (!open || state.of != KeyOf(*open)) {
                return;
            }
            const auto& list = open->lists[static_cast<std::uint32_t>(kKinds[i].type)];
            if (!std::ranges::equal(state.parts, list)) {
                return;  // the menu has made its lists anew: AddUnisexParts comes
            }
            const int id = open->GameSlider(kKinds[i].type);
            if (id >= 0 && (*open->sliders)[id].applied != state.applied) {
                state.applied = (*open->sliders)[id].applied;  // picked in the menu: it has set its slider itself
                state.seen = worn;
                state.since = std::chrono::steady_clock::now();
                EndSlider(i);
                continue;
            }
            Show(*open, i);
            open->list.Invoke("requestUpdate");
        }
    }
}
