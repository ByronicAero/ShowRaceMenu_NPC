// BorrowedSliders - face sliders for head parts whose mod made none, in memory only.
//  - A mod's own head (Frieren's): RaceMenu's nose, jaw, eye... sliders did nothing on it. Its points move like those of the Skyrim head
//    that fits it best (BorrowFace.h), and its eyes, brows and mouth with it.
//  - Parts made from COtR's with more points (Redguarddiaspora's mouths and eyes, GiveFittedPartsMorphs): COtR's movements.
// Both used to need files made at each start. The game's morph call never gets to see these parts (MorphCall in MenuHooks.cpp).

#include "Internal.h"

#include "BorrowFace.h"

namespace RealMenu
{
    static BorrowFace::Points PointsOf(const TriFile& a_tri)
    {
        BorrowFace::Points out(a_tri.head[0]);
        std::memcpy(out.data(), a_tri.geometry.data(), out.size() * sizeof(BorrowFace::Point));
        return out;
    }

    std::vector<BorrowFace::Triangle> TrianglesOf(const TriFile& a_tri)
    {
        std::vector<BorrowFace::Triangle> out(a_tri.head[1]);
        std::memcpy(out.data(), a_tri.geometry.data() + static_cast<std::size_t>(a_tri.head[0]) * 12, out.size() * sizeof(BorrowFace::Triangle));
        return out;
    }

    static BorrowFace::Points StepsOf(const TriFile& a_tri, const TriMorph& a_morph)
    {
        BorrowFace::Points out(a_tri.head[0]);
        for (std::size_t v = 0; v < out.size(); ++v) {
            std::int16_t step[3];
            std::memcpy(step, a_morph.data.data() + v * 6, 6);
            for (int i = 0; i < 3; ++i) {
                out[v][i] = static_cast<float>(step[i]) * a_morph.mult;
            }
        }
        return out;
    }

    BorrowFace::Head HeadFrom(const TriFile& a_tri)
    {
        BorrowFace::Head out{ PointsOf(a_tri), {} };
        for (const auto& m : a_tri.morphs) {
            if (_stricmp(m.name.c_str(), "BlinkLeft") == 0 || _stricmp(m.name.c_str(), "BlinkRight") == 0 || _stricmp(m.name.c_str(), "OohQ") == 0) {
                out.talk.push_back({ m.name, StepsOf(a_tri, m) });
            }
        }
        return out;
    }

    namespace
    {
        using M = RE::BGSHeadPart::MorphIndices;
        using T = RE::BGSHeadPart::HeadPartType;
        using Steps = std::vector<float>;  // x, y, z for each point

        // A Skyrim head's part: the file it talks with and the one of its face sliders.
        struct Normal
        {
            std::shared_ptr<const TriFile> talk, sliders;
        };

        // A mod's face laid over the Skyrim one that fits it best.
        struct Fit
        {
            std::optional<BorrowFace::Over> over;
            std::map<int, Normal>           normal;  // by part type; kMisc: the mouth
        };

        struct Source
        {
            RE::BGSHeadPart*                                    part = nullptr;
            RE::BGSHeadPart*                                    face = nullptr;  // the head it goes with; null: made from a COtR part
            std::string                                         carried;         // ... its face slider file's name
            std::map<std::string, std::shared_ptr<const Steps>> moves;           // movement (lower case) -> null: it has none like that
            bool                                                ready = false;
            std::shared_ptr<const TriFile>                      sliders;
            BorrowFace::Ties                                    ties;
            std::unique_ptr<BorrowFace::Skin>                   skin;
            std::vector<float>                                  hold;  // 0 at the neck's edge (the body does not move) .. 1
        };

        std::unordered_map<const RE::TESModelTri*, Source> g_sources;  // by the part's face slider slot. Filled at kDataLoaded
        std::map<RE::BGSHeadPart*, Fit>                    g_fits;
        std::mutex                                         g_borrowLock;  // the two above, once the game runs
        std::atomic<bool>                                  g_on{ false };

        const TriMorph* MorphOf(const TriFile& a_tri, std::string_view a_name)
        {
            const auto it = std::ranges::find_if(a_tri.morphs, [&](const TriMorph& a_m) { return BorrowFace::SameName(a_m.name, a_name); });
            return it != a_tri.morphs.end() ? &*it : nullptr;
        }

        std::shared_ptr<const TriFile> FileOf(RE::BGSHeadPart* a_part, M::MorphIndex a_slot)
        {
            const char* path = a_part ? a_part->morphs[a_slot].GetModel() : nullptr;
            return path && *path ? TriFileOf(path) : nullptr;
        }

        // The default parts of a Skyrim race that have both files.
        std::map<int, Normal> NormalHead(RE::FormID a_race, bool a_female)
        {
            std::map<int, Normal> out;
            const auto            race = RE::TESForm::LookupByID<RE::TESRace>(a_race);
            const auto            face = race ? race->faceRelatedData[a_female ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
            for (std::uint32_t i = 0; face && face->headParts && i < face->headParts->size(); ++i) {
                const auto part = (*face->headParts)[i];
                Normal     normal{ FileOf(part, M::kDefaultMorph), FileOf(part, M::kChargenMorph) };
                if (normal.talk && normal.sliders && normal.talk->head[0] == normal.sliders->head[0]) {
                    out.try_emplace(static_cast<int>(part->type.underlying()), std::move(normal));
                }
            }
            return out;
        }

        // The caller holds g_borrowLock.
        const Fit& FitOf(RE::BGSHeadPart* a_face)
        {
            const auto [it, fresh] = g_fits.try_emplace(a_face);
            const auto own = fresh ? FileOf(a_face, M::kDefaultMorph) : nullptr;
            if (!own) {
                return it->second;
            }
            const auto head = HeadFrom(*own);
            const auto places = BorrowFace::Places(head);
            const bool female = a_face->flags.all(RE::BGSHeadPart::Flag::kFemale) || !a_face->flags.all(RE::BGSHeadPart::Flag::kMale);
            float      least = FLT_MAX;
            RE::FormID best = 0;
            for (const RE::FormID race : { 0x13746u, 0x13740u, 0x13745u }) {  // Nord, Argonian, Khajiit
                auto       normal = NormalHead(race, female);
                const auto theirs = normal.find(static_cast<int>(T::kFace));
                if (theirs == normal.end()) {
                    continue;
                }
                const auto other = HeadFrom(*theirs->second.talk);
                auto       over = BorrowFace::Lay(places, BorrowFace::Places(other));
                if (!over) {
                    continue;
                }
                if (const float mean = BorrowFace::Tie(head.points, other.points, *over).mean; mean < least) {
                    least = mean;
                    best = race;
                    it->second = { std::move(over), std::move(normal) };
                }
            }
            constexpr float kFar = 2.5f;  // units apart on average: no face like Skyrim's
            const char*     id = a_face->GetFormEditorID();
            if (least > kFar) {
                it->second = {};
            }
            if (it->second.over) {
                const auto& s = it->second.over->scale;
                logger::info("BorrowedSliders: {} [{:08X}] - face sliders of Skyrim's {} head ({:.2f} units apart; it is {:.2f} wide, {:.2f} deep, {:.2f} high of that)",
                    id ? id : "?", a_face->GetFormID(), best == 0x13746 ? "Nord" : best == 0x13740 ? "Argonian" : "Khajiit", least, 1 / s[0], 1 / s[1], 1 / s[2]);
            } else {
                logger::info("BorrowedSliders: {} [{:08X}] - no Skyrim head fits it ({}): its face sliders stay without effect", id ? id : "?", a_face->GetFormID(),
                    places.empty() ? std::string("eyes or lips not found") : std::format("{:.2f} units apart", least));
            }
            return it->second;
        }

        // The caller holds g_borrowLock. The part of the Skyrim head a_source moves like, and which points of it.
        void Prepare(Source& a_source)
        {
            a_source.ready = true;
            const auto& fit = FitOf(a_source.face);
            const auto  own = FileOf(a_source.part, M::kDefaultMorph);
            if (!fit.over || !own) {
                return;
            }
            const char* id = a_source.part->GetFormEditorID();
            const char* mesh = a_source.part->GetModel();
            const auto  type = a_source.part->type.get();
            const bool  mouth = type == T::kMisc && (Lower(id ? id : "").find("mouth") != std::string::npos || Lower(mesh ? mesh : "").find("mouth") != std::string::npos);
            auto        like = fit.normal.find(type == T::kEyes || type == T::kEyebrows ? static_cast<int>(type) : mouth ? static_cast<int>(T::kMisc) : static_cast<int>(T::kFace));
            if (like == fit.normal.end()) {
                like = fit.normal.find(static_cast<int>(T::kFace));
            }
            a_source.sliders = like->second.sliders;
            const auto points = PointsOf(*own);
            a_source.ties = BorrowFace::Tie(points, PointsOf(*a_source.sliders), *fit.over);
            a_source.skin = std::make_unique<BorrowFace::Skin>(points, TrianglesOf(*own));
            a_source.hold.assign(points.size(), 1.0f);
            if (type == T::kFace) {
                float low = FLT_MAX;
                for (const auto& p : points) {
                    low = std::min(low, p[2]);
                }
                for (std::size_t v = 0; v < points.size(); ++v) {
                    a_source.hold[v] = std::clamp((points[v][2] - low - 0.5f) / 1.5f, 0.0f, 1.0f);
                }
            }
        }

        // The caller holds g_borrowLock.
        std::shared_ptr<const Steps> StepsFor(Source& a_source, const std::string& a_name)
        {
            const auto [it, fresh] = a_source.moves.try_emplace(Lower(a_name));
            if (!fresh) {
                return it->second;
            }
            if (!a_source.face) {
                if (auto steps = CarriedSteps(a_source.carried, a_name); !steps.empty()) {
                    it->second = std::make_shared<const Steps>(std::move(steps));
                }
                return it->second;
            }
            if (!a_source.ready) {
                Prepare(a_source);
            }
            const auto morph = a_source.sliders ? MorphOf(*a_source.sliders, a_name) : nullptr;
            if (!morph) {
                return nullptr;
            }
            auto steps = BorrowFace::Carry(StepsOf(*a_source.sliders, *morph), a_source.ties);
            a_source.skin->Smooth(steps, 10);
            Steps flat(steps.size() * 3);
            for (std::size_t v = 0; v < steps.size(); ++v) {
                for (int i = 0; i < 3; ++i) {
                    flat[v * 3 + i] = steps[v][i] * a_source.hold[v];
                }
            }
            it->second = std::make_shared<const Steps>(std::move(flat));
            return it->second;
        }
    }

    RE::BGSHeadPart* FaceOfRace(RE::TESRace* a_race, bool a_female)
    {
        const auto face = a_race ? a_race->faceRelatedData[a_female ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
        for (std::uint32_t i = 0; face && face->headParts && i < face->headParts->size(); ++i) {
            if (const auto part = (*face->headParts)[i]; part && part->type.get() == T::kFace) {
                return part;
            }
        }
        return nullptr;
    }

    // The face a_npc has: its record's, else its race's.
    RE::BGSHeadPart* FaceOn(RE::TESNPC* a_npc, RE::TESRace* a_race)
    {
        for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
            if (const auto part = a_npc->headParts[i]; part && part->type.get() == T::kFace && !part->IsExtraPart()) {
                return part;
            }
        }
        return FaceOfRace(a_race, a_npc->IsFemale());
    }

    void BorrowForFace(RE::BGSHeadPart* a_part, RE::BGSHeadPart* a_face)
    {
        Source source;
        source.part = a_part;
        source.face = a_face;
        g_sources.insert_or_assign(&a_part->morphs[M::kChargenMorph], std::move(source));
        g_on = true;
    }

    void BorrowCarried(RE::BGSHeadPart* a_part, const std::string& a_carried)
    {
        Source source;
        source.part = a_part;
        source.carried = a_carried;
        g_sources.insert_or_assign(&a_part->morphs[M::kChargenMorph], std::move(source));
        g_on = true;
    }

    std::optional<bool> BorrowedMove(const RE::BSFixedString* a_name, RE::TESModelTri* a_tri, void** a_shape, float a_weight)
    {
        if (!g_on.load() || !a_tri) {
            return std::nullopt;
        }
        std::shared_ptr<const Steps> steps;
        {
            std::lock_guard lock(g_borrowLock);
            const auto      it = g_sources.find(a_tri);
            if (it == g_sources.end()) {
                return std::nullopt;
            }
            const char* name = a_name && a_name->c_str() ? a_name->c_str() : "";
            if (!*name || a_weight == 0.0f) {
                return false;
            }
            steps = StepsFor(it->second, name);
        }
        return steps && MoveFace(a_shape ? static_cast<RE::BSGeometry*>(*a_shape) : nullptr, *steps, a_weight);
    }

    bool BorrowsFace(RE::BGSHeadPart* a_face)
    {
        if (!g_on.load() || !a_face) {
            return false;
        }
        std::lock_guard lock(g_borrowLock);
        const auto      it = g_sources.find(&a_face->morphs[M::kChargenMorph]);
        return it != g_sources.end() && it->second.face;
    }

    void ClearFace(RE::TESNPC::FaceData& a_face)
    {
        std::fill(std::begin(a_face.morphs), std::end(a_face.morphs), 0.0f);
        std::fill(std::begin(a_face.parts), std::end(a_face.parts), 0u);
        a_face.parts[RE::TESNPC::FaceData::Parts::kUnknown] = static_cast<std::uint32_t>(-1);
    }

    bool ClearBorrowedFace(RE::Actor* a_actor, std::string_view a_why)
    {
        const auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        // right after a race change its record can still name the old race's head
        if (!base || !base->faceData || !(BorrowsFace(FaceOn(base, a_actor->GetRace())) || BorrowsFace(FaceOfRace(a_actor->GetRace(), base->IsFemale())))) {
            return false;
        }
        OwnFaceData(base);
        ClearFace(*base->faceData);
        SyncMappedFace(base);
        logger::info("BorrowedSliders: {} - face sliders at 0 ({}): their old values were never seen on this head", a_actor->GetDisplayFullName(), a_why);
        return true;
    }

    // Main thread, kDataLoaded, after the faces are known: until now face sliders did nothing on these heads. Values that are there all the
    // same - on records, in look files - would bend the faces now.
    void ClearUnseenSliders()
    {
        if (!g_on.load()) {
            return;
        }
        int records = 0, files = 0;
        for (auto npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
            if (!npc || npc->GetFormID() == 0x7 || !npc->faceData || !BorrowsFace(FaceOn(npc, npc->race)) ||
                std::ranges::all_of(npc->faceData->morphs, [](float a_v) { return a_v == 0.0f; })) {
                continue;
            }
            OwnFaceData(npc);
            ClearFace(*npc->faceData);
            if (const auto own = g_ownLooks.find(npc->GetFormID()); own != g_ownLooks.end() && own->second.hasFace) {
                own->second.face = *npc->faceData;
            }
            ++records;
        }
        for (const auto& name : LookFiles::Names()) {
            try {
                const auto path = PresetJslot(name);
                const auto look = LookCache::Read(path);
                const auto& was = look->root;
                if (!was.is_object() || was.contains(kSeenSliders) || !was.contains("headParts") || !was["headParts"].is_array() || !was.contains("morphs") ||
                    !was["morphs"].is_object() || !was["morphs"].contains("default") ||
                    std::ranges::none_of(was["headParts"], [](const auto& a_entry) { return BorrowsFace(PresetPart(a_entry)); })) {
                    continue;
                }
                auto  root = was;
                auto& face = root["morphs"]["default"];
                if (face.contains("morphs") && face["morphs"].is_array()) {
                    for (auto& value : face["morphs"]) {
                        value = 0.0;
                    }
                }
                face["presets"] = { 0u, 4294967295u, 0u, 0u };
                root[kSeenSliders] = true;
                std::ofstream out(path, std::ios::trunc);
                out << LookText(root, path);
                ++files;
            } catch (const std::exception& e) {
                logger::warn("BorrowedSliders: {} not looked at - {}", name, e.what());
            }
        }
        if (records || files) {
            logger::info("BorrowedSliders: old face slider values that never showed set to 0 on {} NPC record(s) and in {} look file(s)", records, files);
        }
    }
}
