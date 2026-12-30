// PaintSlotSliders - "Body Paint Slots" at the top of RaceMenu's Body Paint tab, and the same for Hand, Foot and Face Paint (player + NPC):
// how many paints fit there. What a new number does is in RaceMenuOverlayOptions.
//   lowest  RaceMenu's own number (its settings file): a slider only adds slots.
//   place   RaceMenu fills a paint tab by taking its rows out and adding them at the end of the one list it has for all tabs. The slider
//           is put in front of the tab's first row, so it stays on top.
//   rows    made here the way RaceMenu's script makes them (RaceMenu.psc UpdateOverlay), from the actor's paint shapes: the script asks for
//           six values per slot, one after the other. Only where a shape is missing (a part covered by armour) the script is asked.

#include "Internal.h"

#include "Papyrus.h"
#include "RaceMenuOverlayOptions.h"

namespace RealMenu
{
    namespace
    {
        namespace Slots = RaceMenuOverlayOptions;

        // One of the four sliders, in the order of RaceMenuOverlayOptions' numbers.
        struct Slider
        {
            const char* label;
            int         tab;  // RaceMenu's flag of the tab
            const char* callback;
            const char* shape;    // its shapes are "<this> [Ovl0]" ...
            int         tint;     // RaceMenu's number for that kind of paint
            const char* fill;     // the panel's function that takes the tab's rows
        };
        constexpr std::array<Slider, Slots::kParts> kSliders{ { { "Body Paint Slots", 32768, "SRMNPC_BodySlots", "Body", 256, "RSM_AddBodyTints" },
            { "Hand Paint Slots", 65536, "SRMNPC_HandSlots", "Hands", 257, "RSM_AddHandTints" },
            { "Foot Paint Slots", 131072, "SRMNPC_FootSlots", "Feet", 258, "RSM_AddFeetTints" },
            { "Face Paint Slots", 262144, "SRMNPC_FaceSlots", "Face", 259, "RSM_AddFaceTints" } } };

        // UI thread: the panel, its list and the entries in it. False: not RaceMenu's own panel.
        bool PanelList(RE::GFxValue& a_panels, RE::GFxValue& a_list, RE::GFxValue& a_entries)
        {
            const auto ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            const auto movie = menu ? menu->uiMovie : nullptr;
            return movie && movie->GetVariable(&a_panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") && a_panels.IsObject() &&
                   a_panels.GetMember("itemList", &a_list) && a_list.IsObject() && a_list.GetMember("entryList", &a_entries) && a_entries.IsArray();
        }

        // Where a_slider is in the list, and the first row of its tab that is not the slider. -1: not there.
        std::pair<int, int> PlaceOf(RE::GFxValue& a_entries, const Slider& a_slider)
        {
            int own = -1, row = -1;
            for (std::uint32_t i = 0; i < a_entries.GetArraySize() && (own < 0 || row < 0); ++i) {
                RE::GFxValue entry, value;
                if (!a_entries.GetElement(i, &entry) || !entry.IsObject()) {
                    continue;
                }
                if (entry.GetMember("callbackName", &value) && value.IsString() && std::strcmp(value.GetString(), a_slider.callback) == 0) {
                    own = static_cast<int>(i);
                } else if (row < 0 && entry.GetMember("filterFlag", &value) && value.IsNumber() && static_cast<int>(value.GetNumber()) == a_slider.tab) {
                    row = static_cast<int>(i);
                }
            }
            return { own, row };
        }

        // 0xRRGGBB, the way skee makes it.
        std::uint32_t Packed(const RE::NiColor& a_color)
        {
            const auto part = [](float a_value) { return static_cast<std::uint32_t>(std::clamp(a_value, 0.0f, 1.0f) * 255.0f); };
            return part(a_color.red) << 16 | part(a_color.green) << 8 | part(a_color.blue);
        }

        // One row as RaceMenu's script writes it: "kind;;colour;;texture;;glow". None: a_object is no paint shape that can be read.
        std::optional<std::string> Row(RE::NiAVObject* a_object, int a_tint)
        {
            const auto geometry = a_object ? a_object->AsGeometry() : nullptr;
            const auto effect = geometry ? geometry->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
            const auto shader = effect ? netimmerse_cast<RE::BSLightingShaderProperty*>(effect) : nullptr;
            const auto material = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!material || !material->textureSet) {
                return std::nullopt;
            }
            using Feature = RE::BSShaderMaterial::Feature;
            const auto feature = material->GetFeature();
            // Skin tint and hair tint have their colour at the same place
            const std::uint32_t colour = feature == Feature::kFaceGenRGBTint || feature == Feature::kHairTint ?
                                             Packed(static_cast<RE::BSLightingShaderMaterialFacegenTint*>(material)->tintColor) :
                                             0xFFFFFFu;
            const std::uint32_t glow = shader->emissiveColor ? Packed(*shader->emissiveColor) : 0;
            const auto          alpha = static_cast<std::uint32_t>(std::clamp(material->materialAlpha, 0.0f, 1.0f) * 255.0f);
            const auto          strength = static_cast<std::uint32_t>(std::clamp(shader->emissiveMult, 0.0f, 25.5f) * 10.0f);
            const char*         path = material->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse);
            return std::format("{};;{};;{};;{}", a_tint, static_cast<std::int32_t>(alpha << 24 | colour),
                path && *path ? path : "Actors\\Character\\Overlays\\Default.dds", static_cast<std::int32_t>(strength << 24 | glow));
        }

        // UI thread: the rows of a_slider's tab from the shapes of the actor RaceMenu edits. False: not all could be read, nothing changed.
        bool FillTab(RE::GFxValue& a_panels, const Slider& a_slider, int a_rows)
        {
            const auto actor = MenuActor();
            const auto root = actor ? actor->Get3D(false) : nullptr;
            if (!root) {
                return false;
            }
            std::vector<std::string> rows;
            for (int i = 0; i < a_rows; ++i) {
                auto row = Row(root->GetObjectByName(RE::BSFixedString(std::format("{} [Ovl{}]", a_slider.shape, i))), a_slider.tint);
                if (!row) {
                    return false;
                }
                rows.push_back(std::move(*row));
            }
            std::vector<RE::GFxValue> args;
            for (const auto& row : rows) {
                args.emplace_back(row.c_str());
            }
            return a_panels.Invoke(a_slider.fill, nullptr, args.data(), static_cast<RE::UPInt>(args.size()));
        }

        // UI thread: the sliders stand at the numbers as they are now (one can come later than the slider's own move, or be undone).
        void ShowNumbers()
        {
            RE::GFxValue panels, list, entries, entry;
            if (!PanelList(panels, list, entries)) {
                return;
            }
            const auto shown = Slots::Shown();
            for (std::size_t i = 0; i < kSliders.size(); ++i) {
                if (const int own = PlaceOf(entries, kSliders[i]).first; own >= 0 && entries.GetElement(own, &entry)) {
                    entry.SetMember("position", static_cast<double>(shown[i]));
                }
            }
            list.Invoke("requestUpdate");
        }
    }

    void AddPaintSlotSliders()
    {
        RE::GFxValue panels, list, entries;
        if (!Slots::Available() || !PanelList(panels, list, entries)) {
            return;
        }
        const auto shown = Slots::Shown();
        const auto own = Slots::Own();
        for (std::size_t i = 0; i < kSliders.size(); ++i) {
            const auto& slider = kSliders[i];
            if (own[i] == 0 || own[i] >= Slots::kMost) {
                continue;  // turned off in RaceMenu's settings, or as many as there can be
            }
            if (PlaceOf(entries, slider).first < 0) {
                const auto   text = std::format("{};;{};;{};;{};;{};;1;;{}", slider.label, slider.tab, slider.callback, own[i], Slots::kMost, shown[i]);
                RE::GFxValue line(text.c_str());
                panels.Invoke("RSM_AddSliders", nullptr, &line, 1);
            }
            const auto [at, row] = PlaceOf(entries, slider);
            RE::GFxValue entry;
            if (row >= 0 && at > row && entries.GetElement(at, &entry)) {
                const std::array<RE::GFxValue, 2> out{ RE::GFxValue(static_cast<double>(at)), RE::GFxValue(1.0) };
                entries.Invoke("splice", nullptr, out.data(), out.size());
                const std::array<RE::GFxValue, 3> in{ RE::GFxValue(static_cast<double>(row)), RE::GFxValue(0.0), entry };
                entries.Invoke("splice", nullptr, in.data(), in.size());
            }
        }
        list.Invoke("requestInvalidate");
        static bool logged = false;
        if (!std::exchange(logged, true)) {
            logger::info("RealMenu: slot sliders {} RaceMenu's paint tabs (logged once)", PlaceOf(entries, kSliders[0]).first >= 0 ? "added to" : "could NOT be added to");
        }
    }

    bool PaintSlotEvent(const std::string& a_event, const RE::GFxValue* a_args, std::uint32_t a_count)
    {
        if (a_event != "RSM_SliderChange" || a_count < 3 || !a_args[1].IsString() || !a_args[2].IsNumber()) {
            return false;
        }
        const std::string_view callback = a_args[1].GetString();
        const auto             it = std::ranges::find_if(kSliders, [callback](const Slider& a_slider) { return callback == a_slider.callback; });
        if (it == kSliders.end()) {
            return false;
        }
        Slots::Pick(static_cast<std::size_t>(it - kSliders.begin()), static_cast<int>(a_args[2].GetNumber() + 0.5));
        return true;
    }

    void PaintSlotsChanged(const std::array<bool, 4>& a_parts)
    {
        // One task later: with RaceMenu 0.4.16 the new shapes are made in tasks of their own, which are waiting already
        SKSE::GetTaskInterface()->AddTask([a_parts]() {
            SKSE::GetTaskInterface()->AddUITask([a_parts]() {
                RE::GFxValue panels, list, entries;
                if (!PanelList(panels, list, entries)) {
                    return;
                }
                const auto shown = Slots::Shown();
                bool       all = true;
                for (std::size_t i = 0; i < kSliders.size(); ++i) {
                    all = (!a_parts[i] || FillTab(panels, kSliders[i], shown[i])) && all;
                }
                ShowNumbers();
                if (all) {
                    return;
                }
                const auto data = RE::TESDataHandler::GetSingleton();
                const auto quest = data ? data->LookupForm<RE::TESQuest>(0x800, "RaceMenu.esp") : nullptr;
                if (!quest || !Papyrus::HasFunction("RaceMenu", "UpdateOverlays") || !Papyrus::CallMethod(quest, "RaceMenu", "UpdateOverlays", {})) {
                    logger::warn("RealMenu: RaceMenu's script could not be asked for its paint rows - they are right the next time RaceMenu opens");
                }
            });
        });
    }
}
