// UnisexSliders - "Hair Unisex", "Facial Hair Unisex" and "Scars Unisex" in RaceMenu, each right below the slider of its part (player + NPC):
// the other sex's parts for the actor's race. 0 = none of them, the part's own slider counts.
//   lists    RaceMenu fills its part lists by race and sex when it opens. The own list stays that way. The other sex's parts are found by
//            the same rules (race, playable, sorted by editor ID) and kept here.
//   picking  goes through the menu's own ChangeHeadPart, so everything that follows a picked part works as always. It takes a place in the
//            menu's list: the part stands behind the own ones there while it is worn. The part's slider ends before it.
//   back     at 0 the actor gets the part its own slider stands at: the one from before.

#include "Internal.h"

#include "RaceSwitch.h"

namespace RealMenu
{
    namespace
    {
        using Part = RE::BGSHeadPart;
        using Parts = std::vector<Part*>;

        // One of the three sliders.
        struct Slider
        {
            const char*        label;
            const char*        callback;
            Part::HeadPartType type;  // also the number of the menu's list
        };
        constexpr std::array<Slider, 3> kSliders{ { { "Hair Unisex", "SRMNPC_UnisexHair", Part::HeadPartType::kHair },
            { "Facial Hair Unisex", kUnisexBeardCallback, Part::HeadPartType::kFacialHair }, { "Scars Unisex", "SRMNPC_UnisexScars", Part::HeadPartType::kScar } } };

        // What a slider works with, since RaceMenu's panel was filled last. UI thread.
        struct State
        {
            std::tuple<RE::FormID, RE::FormID, bool> of;  // actor, race, woman
            Parts own;                                    // what the part's slider lists
            Parts others;                                 // what the Unisex slider lists, from 1 on
            Part* before = nullptr;                       // the own part worn last
            Part* seen = nullptr;                         // the part worn when the sliders were set last
        };
        std::array<State, kSliders.size()>            g_states;
        std::array<std::atomic<int>, kSliders.size()> g_picked{ -1, -1, -1 };  // where a slider was moved to, not put on yet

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

            // Where the entry a_callback is in the panel (a_id: with that slider ID only). -1: not there.
            int Entry(std::string_view a_callback, int a_id = -1)
            {
                for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
                    RE::GFxValue entry, value;
                    if (entries.GetElement(i, &entry) && entry.IsObject() && entry.GetMember("callbackName", &value) && value.IsString() &&
                        a_callback == value.GetString() &&
                        (a_id < 0 || (entry.GetMember("sliderID", &value) && value.IsNumber() && static_cast<int>(value.GetNumber()) == a_id))) {
                        return static_cast<int>(i);
                    }
                }
                return -1;
            }

            // The panel's entry of the part slider a_type. -1: RaceMenu has none (Facial Hair of a woman).
            int PartEntry(Part::HeadPartType a_type)
            {
                const int id = GameSlider(a_type);
                return id >= 0 ? Entry("ChangeHeadPart", id) : -1;
            }

            // The entry a_at out of the panel's list.
            void TakeOut(int a_at)
            {
                const std::array<RE::GFxValue, 2> out{ RE::GFxValue(static_cast<double>(a_at)), RE::GFxValue(1.0) };
                entries.Invoke("splice", nullptr, out.data(), out.size());
            }

            // The entry a_at right below the one at a_above.
            void PlaceBelow(int a_at, int a_above)
            {
                RE::GFxValue entry;
                if (a_at < 0 || a_above < 0 || a_at == a_above + 1 || !entries.GetElement(a_at, &entry)) {
                    return;
                }
                TakeOut(a_at);
                const std::array<RE::GFxValue, 3> in{ RE::GFxValue(static_cast<double>(a_at < a_above ? a_above : a_above + 1)), RE::GFxValue(0.0), entry };
                entries.Invoke("splice", nullptr, in.data(), in.size());
            }
        };

        // UI thread. None: no RaceMenu, or its sliders are not there yet.
        std::optional<Open> Find()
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
            // the panel shows these sliders: not in the middle of a race or sex change
            return o.PartEntry(Part::HeadPartType::kHair) >= 0 ? std::optional(std::move(o)) : std::nullopt;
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

        // 'no beard', 'no scar': a part without a mesh.
        bool NoMesh(const Part* a_part)
        {
            return !a_part->GetModel() || !*a_part->GetModel();
        }

        // The parts of a_type for the actor's race: a_state's own ones and those of the other sex.
        void Sort(const Open& a_open, Part::HeadPartType a_type, State& a_state)
        {
            const auto data = RE::TESDataHandler::GetSingleton();
            const auto other = a_open.base->IsFemale() ? Part::Flag::kMale : Part::Flag::kFemale;
            Part*      none = nullptr;
            a_state.own.clear();
            a_state.others.clear();
            for (const auto part : data->GetFormArray<Part>()) {
                if (!part || part->type.get() != a_type || !part->flags.all(Part::Flag::kPlayable) || !MenuListsPart(part, a_open.base->GetRace())) {
                    continue;
                }
                if (!part->flags.all(other)) {
                    a_state.own.push_back(part);
                } else if (a_type != Part::HeadPartType::kHair && NoMesh(part)) {
                    none = none ? none : part;  // 0 does that
                } else {
                    a_state.others.push_back(part);
                }
            }
            if (a_state.own.empty() && none) {
                a_state.own.push_back(none);  // a woman's Facial Hair: what takes a beard off again
            }
            for (auto parts : { &a_state.own, &a_state.others }) {
                std::ranges::sort(*parts, [](const Part* a_a, const Part* a_b) { return std::strcmp(a_a->GetFormEditorID(), a_b->GetFormEditorID()) < 0; });
            }
        }

        // The place in the own list that 0 goes back to.
        int BackPlace(const Open& a_open, Part::HeadPartType a_type, const State& a_state)
        {
            if (const int at = PlaceIn(a_state.own, a_state.before); at >= 0) {
                return at;
            }
            const auto face = a_open.base->GetRace()->faceRelatedData[a_open.base->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale];
            if (face && face->headParts) {
                for (const auto part : *face->headParts) {
                    if (const int at = part && part->type.get() == a_type ? PlaceIn(a_state.own, part) : -1; at >= 0) {
                        return at;  // the race's default one
                    }
                }
            }
            const auto none = std::ranges::find_if(a_state.own, NoMesh);
            return none != a_state.own.end() ? static_cast<int>(none - a_state.own.begin()) : 0;
        }

        // The text at the bottom of the screen: the plugin and ID of a_part, as for RaceMenu's own part sliders.
        void NamePart(Open& a_open, RE::GFxValue& a_entry, const Part* a_part)
        {
            RE::GFxValue data;
            if (a_part) {
                a_open.menu->uiMovie->CreateObject(&data);
                RE::GFxValue name;
                a_open.menu->uiMovie->CreateString(&name, a_part->GetFormEditorID());
                data.SetMember("formId", static_cast<double>(a_part->GetFormID()));
                data.SetMember("partName", name);
            } else {
                data.SetNull();
            }
            a_entry.SetMember("extraData", data);
        }

        // UI thread: the menu's list and both sliders as the part worn now. a_new: they were just made.
        void Show(Open& a_open, std::size_t a_which, bool a_new)
        {
            const auto type = kSliders[a_which].type;
            auto&      state = g_states[a_which];
            const auto worn = WornPart(a_open.base, type);
            const int  own = PlaceIn(state.own, worn);
            const int  other = own < 0 ? PlaceIn(state.others, worn) : -1;
            if (own >= 0) {
                state.before = worn;
            }
            state.seen = worn;

            auto& list = a_open.lists[static_cast<std::uint32_t>(type)];
            list.resize(static_cast<std::uint32_t>(state.own.size() + (other >= 0 ? 1 : 0)));
            std::ranges::copy(state.own, list.begin());
            if (other >= 0) {
                list[static_cast<std::uint32_t>(state.own.size())] = worn;
            }

            const int game = a_open.GameSlider(type);
            if (game < 0) {
                return;
            }
            auto&     s = (*a_open.sliders)[game];
            const int back = own >= 0 ? own : BackPlace(a_open, type, state);
            s.applied = other >= 0 ? static_cast<float>(state.own.size()) : own >= 0 ? static_cast<float>(own) : FLT_MAX;  // FLT_MAX: the game's 'none yet'
            RE::GFxValue row;
            if (a_new) {
                s.max = state.own.empty() ? 0.0f : static_cast<float>(state.own.size() - 1);
                s.value = static_cast<float>(back);
                if (const int at = a_open.PartEntry(type); at >= 0 && a_open.entries.GetElement(at, &row)) {
                    row.SetMember("sliderMax", static_cast<double>(s.max));
                    row.SetMember("position", static_cast<double>(back));
                }
            }
            if (const int at = a_open.Entry(kSliders[a_which].callback); at >= 0 && a_open.entries.GetElement(at, &row)) {
                row.SetMember("position", static_cast<double>(other + 1));
                NamePart(a_open, row, other >= 0 ? worn : nullptr);
            }
        }

        // UI thread, the panel was filled: the lists, the slider a_which and its place.
        void Fill(Open& a_open, std::size_t a_which)
        {
            const auto& slider = kSliders[a_which];
            auto&       state = g_states[a_which];
            const bool  known = state.of == KeyOf(a_open);
            if (!known) {
                state = {};
                state.of = KeyOf(a_open);
            }
            Sort(a_open, slider.type, state);
            if (state.others.empty() || state.own.empty()) {
                state.others.clear();
                if (const int at = a_open.Entry(slider.callback); at >= 0) {
                    a_open.TakeOut(at);
                }
                return;  // nothing of the other sex for this race
            }

            // The menu makes a part's slider with two parts or more: without one it still needs its own record to take a part by
            if (a_open.GameSlider(slider.type) < 0) {
                MenuSlider made = (*a_open.sliders)[a_open.GameSlider(Part::HeadPartType::kHair)];  // a copy: the array can move
                made.index = static_cast<std::uint32_t>(slider.type);
                made.id = a_open.sliders->size();
                a_open.sliders->push_back(made);
            }

            int above = a_open.PartEntry(slider.type);
            if (above < 0 && slider.type == Part::HeadPartType::kFacialHair) {
                above = a_open.Entry(kSliders[0].callback);
                above = above >= 0 ? above : a_open.PartEntry(Part::HeadPartType::kHair);
            }
            RE::GFxValue row, flag;
            if (above < 0 || !a_open.entries.GetElement(above, &row) || !row.GetMember("filterFlag", &flag) || !flag.IsNumber()) {
                state.others.clear();
                return;
            }
            int own = a_open.Entry(slider.callback);
            if (own < 0) {
                // at the end of the panel's list, the way RaceMenu's scripts add theirs
                const auto   text = std::format("{};;{};;{};;0;;{};;1;;0", slider.label, static_cast<int>(flag.GetNumber()), slider.callback, state.others.size());
                RE::GFxValue line(text.c_str());
                a_open.panels.Invoke("RSM_AddSliders", nullptr, &line, 1);
                own = a_open.Entry(slider.callback);
            } else if (a_open.entries.GetElement(own, &row)) {
                row.SetMember("sliderMax", static_cast<double>(state.others.size()));
            }
            a_open.PlaceBelow(own, above);
            Show(a_open, a_which, true);
            if (!known) {
                logger::info("RealMenu: {} {} - {} part(s) of the other sex, {} own", slider.label, own >= 0 ? "added" : "could NOT be added", state.others.size(), state.own.size());
            }
        }

        // UI thread: the part the slider a_which was moved to goes on.
        void PutOn(std::size_t a_which)
        {
            const int  pick = g_picked[a_which].exchange(-1);
            const auto type = kSliders[a_which].type;
            auto&      state = g_states[a_which];
            auto       open = pick >= 0 ? Find() : std::nullopt;
            if (!open || state.of != KeyOf(*open) || pick > static_cast<int>(state.others.size())) {
                return;
            }
            Show(*open, a_which, false);  // the menu's list and old part, whatever put the part on
            const int game = open->GameSlider(type);
            auto&     list = open->lists[static_cast<std::uint32_t>(type)];
            const int now = PlaceIn(state.others, state.seen) + 1;
            if (game < 0 || pick == now) {
                return;
            }
            double place = 0.0;
            if (pick > 0) {
                place = static_cast<double>(list.size());
                list.push_back(state.others[pick - 1]);
            } else {
                RE::GFxValue row, at;
                const int    entry = open->PartEntry(type);
                const bool   shown = entry >= 0 && open->entries.GetElement(entry, &row) && row.GetMember("position", &at) && at.IsNumber();
                place = shown ? std::clamp(at.GetNumber(), 0.0, static_cast<double>(state.own.size() - 1)) : BackPlace(*open, type, state);
            }
            RaceSwitch::PickPart(place, game);
            Show(*open, a_which, false);
            open->list.Invoke("requestUpdate");
            open->panels.Invoke("updateItemDescriptor");
            if (type == Part::HeadPartType::kFacialHair) {
                AddPartColourEntries();  // Facial Hair Color comes and goes with a woman's beard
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

    void AddUnisexSliders()
    {
        auto open = Find();
        if (!open) {
            return;
        }
        for (std::size_t i = 0; i < kSliders.size(); ++i) {
            // that slot holds the NPC's own ears: no beards there
            if (kSliders[i].type == Part::HeadPartType::kFacialHair && g_active && OnlyEarsInFacialSlot(open->actor.get())) {
                g_states[i] = {};
            } else {
                Fill(*open, i);
            }
        }
        open->list.Invoke("requestInvalidate");
    }

    void UnisexFrame()
    {
        const auto actor = MenuActor();
        const auto base = actor ? actor->GetActorBase() : nullptr;
        for (std::size_t i = 0; base && i < kSliders.size(); ++i) {
            auto& state = g_states[i];
            if (state.others.empty() || WornPart(base, kSliders[i].type) == state.seen) {
                continue;
            }
            auto open = Find();
            if (!open || state.of != KeyOf(*open)) {
                return;
            }
            const auto& list = open->lists[static_cast<std::uint32_t>(kSliders[i].type)];
            if (list.size() < state.own.size() || !std::equal(state.own.begin(), state.own.end(), list.begin())) {
                return;  // the menu has made its lists anew: AddUnisexSliders comes
            }
            Show(*open, i, false);
            open->list.Invoke("requestUpdate");
        }
    }

    bool UnisexWorn(int a_slider)
    {
        const auto open = Find();
        for (std::size_t i = 0; open && i < kSliders.size(); ++i) {
            if (open->GameSlider(kSliders[i].type) == a_slider) {
                return g_states[i].of == KeyOf(*open) && PlaceIn(g_states[i].others, WornPart(open->base, kSliders[i].type)) >= 0;
            }
        }
        return false;
    }

    bool UnisexEvent(const std::string& a_event, const RE::GFxValue* a_args, std::uint32_t a_count)
    {
        if (a_event != "RSM_SliderChange" || a_count < 3 || !a_args[1].IsString() || !a_args[2].IsNumber()) {
            return false;
        }
        const std::string_view callback = a_args[1].GetString();
        const auto             it = std::ranges::find_if(kSliders, [callback](const Slider& a_slider) { return callback == a_slider.callback; });
        if (it == kSliders.end()) {
            return false;
        }
        const auto which = static_cast<std::size_t>(it - kSliders.begin());
        g_picked[which] = static_cast<int>(a_args[2].GetNumber() + 0.5);
        SKSE::GetTaskInterface()->AddUITask([which]() { PutOn(which); });  // once the slider's own call is through
        return true;
    }
}
