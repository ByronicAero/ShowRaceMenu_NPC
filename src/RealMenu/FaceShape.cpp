// FaceShape - the face shape: sculpt from the baked head, eyes put where the NPC's own were.

#include "Internal.h"

namespace RealMenu
{
    // a_geo's skin-to-bone transform of the head bone (its first bone if no head bone). False if not skinned.
    bool HeadBind(RE::BSGeometry* a_geo, RE::NiTransform& a_out)
    {
        auto skin = a_geo ? a_geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
        auto data = skin ? skin->skinData.get() : nullptr;
        if (!data || !data->boneData || data->bones == 0 || !skin->bones) {
            return false;
        }
        std::uint32_t pick = 0;
        for (std::uint32_t i = 0; i < data->bones; ++i) {
            if (auto bone = skin->bones[i]; bone && bone->name == "NPC Head [Head]") {
                pick = i;
                break;
            }
        }
        a_out = data->boneData[pick].skinToBone;
        return true;
    }

    std::optional<ShapeKeep> g_shape;  // main thread

    // a_actor is on the race + sex of the kept baked head. On another one its shape does not fit: shared vanilla parts
    // (the mouth, any eyes of the same vertex count) would be pulled to where they sit on the baked face.
    bool ShapeFitsNow(RE::Actor* a_actor)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        auto race = a_actor ? a_actor->GetRace() : nullptr;
        return g_shape && base && race && race->GetFormID() == g_shape->race && base->IsFemale() == g_shape->female;
    }

    // FaceGen base vertices (FOD extra data: vertices +0x18, count +0x24) of every shape of a_actor's face, by name.
    FodMap FodShapes(RE::Actor* a_actor)
    {
        FodMap out;
        auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
        if (!node) {
            return out;
        }
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            auto fod = a_geo->GetExtraData("FOD");
            if (fod && !a_geo->name.empty()) {
                const auto bytes = reinterpret_cast<std::byte*>(fod);
                const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
                const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
                if (verts && count > 0 && count < 500000) {
                    auto& shape = out[a_geo->name.c_str()];
                    shape.verts.assign(verts, verts + count);
                    shape.local = a_geo->local;
                    shape.hasBind = HeadBind(a_geo, shape.bind);
                    shape.fod = fod;
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return out;
    }

    // FodShapes as they would be at another weight (0 - 1): the head's neck follows the weight, so a head made for one weight and
    // a head built for another differ at the neck. Kept as face shape, that difference put the old neck on the new body (a gap).
    // The game's neck morph of the Weight slider runs on the shown head and its vertices are put back at once. Main thread.
    FodMap FodShapesAtWeight(RE::Actor* a_actor, std::optional<float> a_weight)
    {
        auto        now = FodShapes(a_actor);
        auto        base = a_actor ? a_actor->GetActorBase() : nullptr;
        auto        node = a_actor ? a_actor->GetFaceNodeSkinned() : nullptr;
        const float own = g_active ? g_neckWeight : base ? base->weight / 100.0f : 0.0f;
        if (!a_weight || now.empty() || !base || !node || std::abs(own - *a_weight) < 0.001f || !Addr::Mapped(kNeckMorph)) {
            return now;
        }
        reinterpret_cast<void (*)(void*, std::uint32_t, std::uint32_t, float)>(Addr::Game(kNeckMorph))(node, 3, 0, own - *a_weight);
        auto        out = FodShapes(a_actor);
        std::size_t moved = 0;
        for (const auto& [name, shape] : now) {
            const auto bytes = reinterpret_cast<std::byte*>(const_cast<void*>(static_cast<const void*>(shape.fod)));
            const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
            for (std::size_t i = 0; i < shape.verts.size(); ++i) {
                moved += verts[i] == shape.verts[i] ? 0 : 1;
                verts[i] = shape.verts[i];
            }
        }
        logger::info("RealMenu: {} - its face shape is compared at weight {:.0f}, its head is built for {:.0f} ({} neck vertices)",
            a_actor->GetDisplayFullName(), *a_weight * 100.0f, own * 100.0f, moved);
        return out;
    }

    // Main thread, diagnostic: a fingerprint of a_actor's head meshes in the log - per shape its FaceGen base
    // vertices (FOD: block address, count, coordinate sum) and its shown vertices (dynamic data: count, sum). The
    // first fingerprint of each shape in this game run is kept; later ones say how far they moved from it. Shows
    // whether data Skyrim keeps for the whole run is changed in place (same block, other sum after a save load).
    void HeadMeshCheck(RE::Actor* a_actor, std::string_view a_when)
    {
        if (!Hotkey::GetOption(Hotkey::Option::kDetailedLog)) {
            return;
        }
        struct Print
        {
            const void* fod = nullptr;
            std::uint32_t fodCount = 0;
            double        fodSum = 0.0;
            std::uint32_t shownCount = 0;
            double        shownSum = 0.0;
        };
        static std::map<std::pair<RE::FormID, std::string>, Print> first;  // main thread
        auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
        if (!node) {
            logger::info("HeadCheck: {} ({}) - no face node", a_actor ? a_actor->GetDisplayFullName() : "?", a_when);
            return;
        }
        std::string line;
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            if (a_geo->name.empty()) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            Print now;
            if (auto fod = a_geo->GetExtraData("FOD")) {
                const auto bytes = reinterpret_cast<std::byte*>(fod);
                const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
                const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
                now.fod = fod;
                if (verts && count > 0 && count < 500000) {
                    now.fodCount = count;
                    for (std::uint32_t i = 0; i < count; ++i) {
                        now.fodSum += static_cast<double>(verts[i].x) + verts[i].y + verts[i].z;
                    }
                }
            }
            if (auto dyn = a_geo->AsDynamicTriShape()) {
                auto& rd = dyn->GetDynamicTrishapeRuntimeData();
                RE::BSSpinLockGuard guard(rd.lock);
                const auto          verts = static_cast<const float*>(rd.dynamicData);
                const std::uint32_t count = rd.dataSize / 16;  // x y z w per vertex
                if (verts && count > 0 && count < 500000) {
                    now.shownCount = count;
                    for (std::uint32_t i = 0; i < count; ++i) {
                        now.shownSum += static_cast<double>(verts[i * 4]) + verts[i * 4 + 1] + verts[i * 4 + 2];
                    }
                }
            }
            if (!now.fod && now.shownCount == 0) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto key = std::make_pair(a_actor->GetFormID(), std::string(a_geo->name.c_str()));
            auto [it, isFirst] = first.try_emplace(key, now);
            const auto& was = it->second;
            line += std::format(" | {}: FOD {} {} sum {:.2f}, shown {} sum {:.2f}", a_geo->name.c_str(), now.fod, now.fodCount, now.fodSum,
                now.shownCount, now.shownSum);
            if (!isFirst) {
                line += std::format(" (vs first: FOD {}, sum {:+.2f}; shown sum {:+.2f})", now.fod == was.fod ? "same block" : "new block",
                    now.fodSum - was.fodSum, now.shownSum - was.shownSum);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        logger::info("HeadCheck: {} [{:08X}] ({}){}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_when, line.empty() ? " - no head shapes" : line);
    }

    // HeadMeshCheck on a_actor a_ms from now (main thread).
    void HeadMeshCheckLater(RE::ActorHandle a_actor, int a_ms, std::string a_when)
    {
        std::thread([a_actor, a_ms, when = std::move(a_when)]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
            SKSE::GetTaskInterface()->AddTask([a_actor, when]() {
                if (auto actor = a_actor.get(); actor && actor->Is3DLoaded()) {
                    HeadMeshCheck(actor.get(), when);
                }
            });
        }).detach();
    }

    // skee's sculpt host of a part (SculptData::GetHostByPart): its chargen tri, else its morph tri, else its race tri.
    std::string SculptHost(RE::BGSHeadPart* a_part)
    {
        using M = RE::BGSHeadPart::MorphIndices;
        for (auto i : { M::kChargenMorph, M::kDefaultMorph, M::kRaceMorph }) {
            const char* path = a_part ? a_part->morphs[i].GetModel() : nullptr;
            if (path && *path) {
                return path;
            }
        }
        return {};
    }

    // a_from's shape minus a_to's - compared in the head bone's space when both are skinned (0.5.13), else through
    // their local transforms (0.5.32) - turned back into a_to's own axes. a_largest = the biggest move.
    ShapeKeep::Part ShapeDelta(const FodShape& a_from, const FodShape& a_to, const std::string& a_host, int a_type, float& a_largest, bool& a_bound)
    {
        a_bound = a_from.hasBind && a_to.hasBind;
        const auto& fromT = a_bound ? a_from.bind : a_from.local;
        const auto& toT = a_bound ? a_to.bind : a_to.local;
        const auto  back = toT.rotate.Transpose();
        const float scale = toT.scale != 0.0f ? toT.scale : 1.0f;
        ShapeKeep::Part p{ a_host, a_from.verts.size(), {}, a_type };
        a_largest = 0.0f;
        for (std::size_t v = 0; v < a_from.verts.size() && v < a_to.verts.size() && v < 65536; ++v) {
            const auto d = (back * (fromT * a_from.verts[v] - toT * a_to.verts[v])) / scale;
            if (std::abs(d.x) >= 0.0005f || std::abs(d.y) >= 0.0005f || std::abs(d.z) >= 0.0005f) {
                p.deltas.emplace_back(static_cast<std::uint32_t>(v), d);
                a_largest = std::max({ a_largest, std::abs(d.x), std::abs(d.y), std::abs(d.z) });
            }
        }
        return p;
    }

    // An eyes / brows part type
    bool EyesOrBrows(int a_type)
    {
        using HT = RE::BGSHeadPart::HeadPartType;
        return a_type == static_cast<int>(HT::kEyes) || a_type == static_cast<int>(HT::kEyebrows);
    }

    std::mutex       g_hairBuildLock;                      // a head build that swaps meshes or lends lashes

    // The eye placement of a_runtime (a rebuilt eye) -> a_baked (the same mesh, baked) for a_actor's race + sex.
    EyePlacement EyePlacementOf(const FodShape& a_baked, const FodShape& a_runtime, RE::Actor* a_actor)
    {
        EyePlacement out;
        out.bound = a_baked.hasBind && a_runtime.hasBind;
        const auto& bt = out.bound ? a_baked.bind : a_baked.local;
        const auto& rt = out.bound ? a_runtime.bind : a_runtime.local;
        for (std::size_t v = 0; v < a_baked.verts.size() && v < a_runtime.verts.size(); ++v) {
            const auto pos = rt * a_runtime.verts[v];
            out.points.push_back({ pos, bt * a_baked.verts[v] - pos });
        }
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        out.race = a_actor && a_actor->GetRace() ? a_actor->GetRace()->GetFormID() : 0;
        out.female = base && base->IsFemale();
        return out;
    }

    // Names of a_base's eye shapes - its eyes parts and their extra parts.
    std::set<std::string> EyeShapeNames(RE::TESNPC* a_base)
    {
        std::set<std::string> out;
        using HT = RE::BGSHeadPart::HeadPartType;
        for (std::int8_t i = 0; a_base && a_base->headParts && i < a_base->numHeadParts; ++i) {
            auto part = a_base->headParts[i];
            if (!part || part->type.get() != HT::kEyes) {
                continue;
            }
            if (const char* id = part->GetFormEditorID(); id && *id) {
                out.insert(id);
            }
            for (auto extra : part->extraParts) {
                // a fitted head's lashes have their own shape (a sculpt), the eyes' placement is not for them
                if (const char* id = extra && extra != g_fittedLashes ? extra->GetFormEditorID() : nullptr; id && *id) {
                    out.insert(id);
                }
            }
        }
        return out;
    }

    // The face node update (432550): its head morph step casts each shape with face morph data (FMD) to a
    // BSDynamicTriShape without a null check, so a static BSTriShape head (e.g. Anima Nera's Serana) crashes it.
    // The game finds each shape's FMD by name (433EC0 -> 433E40) and skips a shape without one, so a static shape's
    // FMD is taken off just for the call and put back after: the other shapes still update (an SMP hair's static
    // collision shape, e.g. KS Hairdos' VirtualHairCollision, used to stop every live face slider until Done).
    // Returns false if there was no node.
    bool FaceNodeUpdate(void* a_faceNode)
    {
        auto node = static_cast<RE::NiAVObject*>(a_faceNode);
        if (!node) {
            return false;
        }
        std::vector<std::pair<RE::BSGeometry*, RE::NiPointer<RE::NiExtraData>>> parked;
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            if (auto fmd = a_geo->GetExtraData("FMD"); fmd && !a_geo->AsDynamicTriShape()) {
                parked.emplace_back(a_geo, RE::NiPointer<RE::NiExtraData>(fmd));
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        for (auto& [geo, fmd] : parked) {
            geo->RemoveExtraData("FMD");
        }
        if (!parked.empty()) {
            static std::set<const void*> logged;
            if (logged.insert(node).second) {
                std::string names;
                for (auto& [geo, fmd] : parked) {
                    names += std::format(" {}", geo->name.empty() ? "?" : geo->name.c_str());
                }
                logger::info("RealMenu: face shape update leaves out {} static shape(s) (not dynamic meshes - the game's update would crash):{}",
                    parked.size(), names);
            }
        }
        using Update_t = void (*)(void*, bool);
        reinterpret_cast<Update_t>(Addr::Game(kFaceNodeUpdate))(node, true);
        for (auto& [geo, fmd] : parked) {
            geo->AddExtraData(fmd.get());
        }
        return true;
    }

    std::unordered_map<const void*, RE::NiPoint3> g_eyesPlaced;  // FOD block -> its first vertex once placed (main thread)

    // a_actor's eye shapes moved by a_place (the mesh it was measured on: each vertex by its own point, face sliders may
    // have moved the eyes since; another eye mesh: one smooth move per eye), each FOD block once
    // (a_skip: blocks never moved - the baked head's own). Main thread. Returns the shapes moved.
    int PlaceEyes(RE::Actor* a_actor, const EyePlacement& a_place, const std::set<const void*>* a_skip)
    {
        auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!node || !base || a_place.points.empty() ||
            (a_place.race && (!a_actor->GetRace() || a_actor->GetRace()->GetFormID() != a_place.race || base->IsFemale() != a_place.female))) {
            return 0;
        }
        const auto names = EyeShapeNames(base);
        int        shapes = 0;
        std::size_t moved = 0, own = 0;
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            auto fod = a_geo->GetExtraData("FOD");
            if (!fod || a_geo->name.empty() || !names.contains(a_geo->name.c_str()) || (a_skip && a_skip->contains(fod))) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto bytes = reinterpret_cast<std::byte*>(fod);
            const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
            const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
            if (!verts || count == 0 || count > 100000) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            if (const auto done = g_eyesPlaced.find(fod); done != g_eyesPlaced.end() && done->second == verts[0]) {
                return RE::BSVisit::BSVisitControl::kContinue;  // placed already
            }
            RE::NiTransform bind;
            const bool      hasBind = HeadBind(a_geo, bind);
            if (hasBind != a_place.bound) {
                return RE::BSVisit::BSVisitControl::kContinue;  // another space than the points
            }
            const auto& t = hasBind ? bind : a_geo->local;
            const auto  back = t.rotate.Transpose();
            const float scale = t.scale != 0.0f ? t.scale : 1.0f;
            std::vector<EyeMatch::Point> saved, now;
            if (count == a_place.points.size()) {
                for (std::uint32_t v = 0; v < count; ++v) {
                    const auto& s = a_place.points[v].pos;
                    const auto  p = t * verts[v];
                    saved.push_back({ s.x, s.y, s.z });
                    now.push_back({ p.x, p.y, p.z });
                }
            }
            if (EyeMatch::SameMesh(saved, now)) {
                for (std::uint32_t v = 0; v < count; ++v) {
                    verts[v] += (back * a_place.points[v].move) / scale;
                }
                moved += count;
                own += count;
                g_eyesPlaced[fod] = verts[0];
                ++shapes;
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            std::vector<EyeMatch::Point> points, moves;
            for (const auto& e : a_place.points) {
                points.push_back({ e.pos.x, e.pos.y, e.pos.z });
                moves.push_back({ e.move.x, e.move.y, e.move.z });
            }
            const auto fields = EyeMatch::Fit(points, moves);
            for (std::uint32_t v = 0; v < count; ++v) {
                const auto p = t * verts[v];
                const auto m = fields[p.x < 0.0f ? 0 : 1].At({ p.x, p.y, p.z });
                verts[v] += (back * RE::NiPoint3{ m[0], m[1], m[2] }) / scale;
                ++moved;
            }
            g_eyesPlaced[fod] = verts[0];
            ++shapes;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (shapes > 0) {
            FaceNodeUpdate(node);
            logger::info("RealMenu: {} - its baked eye placement put on {} eye shape(s) ({} vertices, {} by their own point)", a_actor->GetDisplayFullName(),
                shapes, moved, own);
        }
        return shapes;
    }

    constexpr RE::FormID kNoRace = 0xFFFFFFFF;  // a placement's race that is not installed now: fits nobody

    // A placement's race as the look file keeps it: "<plugin>|<local id>" (a form ID changes with the load order).
    std::string PlacementRaceKey(RE::FormID a_race)
    {
        return a_race ? FormKey(RE::TESForm::LookupByID<RE::TESRace>(a_race)) : std::string();
    }

    // The race of the look a_look's eye placement (0 = any). Before 1.0.23 it was a form ID of the load order it was made
    // in: then the race its baked textures were measured on (by name) is taken, the ID only without one.
    RE::FormID PlacementRace(const nlohmann::ordered_json& a_look)
    {
        const auto& e = a_look["srmnpcEyePlacement"];
        if (!e.contains("race")) {
            return 0;
        }
        if (e["race"].is_string()) {
            const auto key = e["race"].get<std::string>();
            auto       race = key.empty() ? nullptr : FormOfKey<RE::TESRace>(key);
            return race ? race->GetFormID() : key.empty() ? 0 : kNoRace;
        }
        if (a_look.contains("srmnpcBakedTextures") && a_look["srmnpcBakedTextures"].is_object()) {
            const auto name = a_look["srmnpcBakedTextures"].value("race", std::string());
            if (auto race = name.empty() ? nullptr : RE::TESForm::LookupByEditorID<RE::TESRace>(name)) {
                return race->GetFormID();
            }
        }
        return e["race"].is_number_unsigned() ? e["race"].get<RE::FormID>() : 0;
    }

    // The eye placement as look file JSON.
    nlohmann::ordered_json EyePlacementJson(const EyePlacement& a_place)
    {
        auto points = nlohmann::ordered_json::array();
        for (const auto& e : a_place.points) {
            points.push_back({ e.pos.x, e.pos.y, e.pos.z, e.move.x, e.move.y, e.move.z });
        }
        return { { "bound", a_place.bound }, { "race", PlacementRaceKey(a_place.race) }, { "female", a_place.female }, { "points", std::move(points) } };
    }

    // ... and back (no points: none).
    EyePlacement EyePlacementFrom(const nlohmann::ordered_json& a_look)
    {
        EyePlacement place;
        if (!a_look.is_object() || !a_look.contains("srmnpcEyePlacement") || !a_look["srmnpcEyePlacement"].is_object()) {
            return place;
        }
        const auto& e = a_look["srmnpcEyePlacement"];
        place.bound = e.value("bound", false);
        place.race = PlacementRace(a_look);
        place.female = e.value("female", false);
        if (e.contains("points") && e["points"].is_array()) {
            for (const auto& q : e["points"]) {
                if (q.is_array() && q.size() == 6) {
                    place.points.push_back({ { q[0].get<float>(), q[1].get<float>(), q[2].get<float>() },
                        { q[3].get<float>(), q[4].get<float>(), q[5].get<float>() } });
                }
            }
        }
        return place;
    }

    // a_actor's saved eye placement (its own look file, read again when the file changed). nullptr = none.
    const EyePlacement* SavedEyePlacement(RE::Actor* a_actor)
    {
        struct Saved
        {
            std::filesystem::file_time_type time;
            EyePlacement                    place;
        };
        static std::unordered_map<std::string, Saved> cache;  // look file -> its placement (main thread)
        const auto name = a_actor ? ExtraLookName(a_actor) : std::string();
        if (name.empty()) {
            return nullptr;
        }
        const auto      path = PresetJslot(name);
        std::error_code ec;
        const auto      time = std::filesystem::last_write_time(path, ec);
        if (ec) {
            return nullptr;
        }
        const auto key = PathText(path);
        auto       it = cache.find(key);
        if (it == cache.end() || it->second.time != time) {
            Saved saved{ time, {} };
            try {
                saved.place = EyePlacementFrom(LookCache::Read(path)->root);
            } catch (...) {
                saved.place.points.clear();
            }
            it = cache.insert_or_assign(key, std::move(saved)).first;
        }
        return it->second.place.points.empty() ? nullptr : &it->second.place;
    }

    bool HasFittedEyes(RE::TESNPC* a_npc);
    const EyePlacement* SessionEyePlacement(RE::TESNPC* a_base);

    // Main thread - a_handle's saved eye placement onto its runtime head (a_tries left, 100 ms apart while its
    // eye shapes are not on yet). Never onto the baked head or with its look kept off: the eyes sit right there already. Not while the session keeps its baked head's own placement (InjectShape does it).
    void EyesFromLook(RE::ActorHandle a_handle, int a_tries)
    {
        auto actor = a_handle.get();
        auto base = actor ? actor->GetActorBase() : nullptr;
        if (!actor || !base || !actor->Is3DLoaded() || (g_shape && g_shape->base == base && !g_shape->eyes.points.empty())) {
            return;
        }
        if (BakedShownNow(base) || LookKeptOff(actor.get()) || HasFittedEyes(base)) {
            return;
        }
        const auto* place = SavedEyePlacement(actor.get());
        if (const auto fitted = g_active ? SessionEyePlacement(base) : nullptr) {
            place = fitted;  // measured in this session: newer than the file's
        }
        if (!place) {
            return;
        }
        const auto names = EyeShapeNames(base);
        bool       present = false;
        if (auto node = actor->GetFaceNode()) {
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                if (!a_geo->name.empty() && names.contains(a_geo->name.c_str()) && a_geo->GetExtraData("FOD")) {
                    present = true;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }
        if (!present) {
            if (a_tries > 0) {
                ShapeLater(100, [a_handle, a_tries]() { EyesFromLook(a_handle, a_tries - 1); });
            }
            return;
        }
        PlaceEyes(actor.get(), *place, nullptr);
    }

    // Its head is the baked FaceGen head now (HeadBuild hook).
    bool BakedShownNow(RE::TESNPC* a_base)
    {
        std::lock_guard lock(g_bakedShownLock);
        return a_base && g_bakedShown.contains(a_base);
    }

    FittedEye g_fittedEye;  // main thread

    // How COtR's eyes go into the sockets of a_base's fitted head, measured in this session. nullptr = not measured.
    const EyePlacement* SessionEyePlacement(RE::TESNPC* a_base)
    {
        return a_base && g_fittedEye.part && g_fittedEye.base == a_base->GetFormID() && g_fittedEye.place ? &*g_fittedEye.place : nullptr;
    }

    std::optional<OwnEyeSculpt> g_ownEyeSculpt;  // main thread

    // The fitted eyes and lashes in a_shapes that are still the baked head's own ones.
    void KeepOwnEyeShapes(const FodMap& a_shapes)
    {
        const char* lashes = g_fittedLashes ? g_fittedLashes->GetFormEditorID() : nullptr;
        const auto  eyes = g_shape ? EyesOf(g_shape->base) : nullptr;
        const char* own = eyes && FittedPart(eyes) ? eyes->GetFormEditorID() : g_fittedEye.part ? g_fittedEye.part->GetFormEditorID() : nullptr;
        for (const char* id : { lashes, own }) {
            const auto it = id && g_shape ? a_shapes.find(id) : a_shapes.end();
            if (it != a_shapes.end() && g_shape->bakedFods.contains(it->second.fod)) {
                g_shape->own[id] = it->second;
            }
        }
    }

    // Main thread: a_actor's baked head shape kept (only while its baked head shows and nothing is computed yet).
    // Returns how many vertices moved since the last snapshot (-1 = not taken). a_atDone: the menu is closed.
    long long ShapeSnapshot(RE::Actor* a_actor, bool a_atDone)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base || !BakedShownNow(base)) {
            return -1;
        }
        if (!g_shape || g_shape->base != base) {
            g_shape = ShapeKeep{};
            g_shape->base = base;
        }
        if (g_shape->computed || std::chrono::steady_clock::now() < g_shape->notBefore) {
            return -1;  // notBefore: a preset's shape was just loaded, the head shown is still the old one
        }
        auto shapes = FodShapes(a_actor);
        if (shapes.empty()) {
            static bool logged = false;
            if (!std::exchange(logged, true)) {
                logger::info("RealMenu: {} - its baked FaceGen head has no FaceGen base vertices (FOD) - its shape can't be kept",
                    a_actor->GetDisplayFullName());
            }
            return -1;
        }
        // The baked head was loaded again (sex / race changed and back): other FOD blocks than the kept ones. Taken for picked parts,
        // no eye picked from then on found the baked eyes' place. Kept anew.
        if (!g_shape->bakedFods.empty() && std::ranges::none_of(shapes, [](const auto& a_s) { return g_shape->bakedFods.contains(a_s.second.fod); })) {
            if (a_atDone && !g_shape->baked.empty()) {
                // The menu's closing loaded it, without the Expressions and other extra sliders. Taken now, the sculpt took each of them back
                // out of the head built next: the sliders kept their values, the face did not show them
                for (const auto& [name, shape] : shapes) {  // known as a baked one
                    g_shape->bakedFods.insert(shape.fod);
                    g_shape->held.emplace_back(static_cast<RE::NiExtraData*>(const_cast<void*>(shape.fod)));
                }
                logger::info("RealMenu: {} - its baked FaceGen head was loaded again at the menu's closing, the shape from Done stays", a_actor->GetDisplayFullName());
                return 0;
            }
            g_shape = ShapeKeep{};
            g_shape->base = base;
            logger::info("RealMenu: {} - its baked FaceGen head was loaded again", a_actor->GetDisplayFullName());
        }
        long long changed = 0;
        for (const auto& [name, shape] : shapes) {
            const auto old = g_shape->baked.find(name);
            if (old == g_shape->baked.end() || old->second.verts.size() != shape.verts.size()) {
                changed += static_cast<long long>(shape.verts.size());
                continue;
            }
            for (std::size_t v = 0; v < shape.verts.size(); ++v) {
                const auto d = shape.verts[v] - old->second.verts[v];
                if (std::abs(d.x) >= 0.0005f || std::abs(d.y) >= 0.0005f || std::abs(d.z) >= 0.0005f) {
                    ++changed;
                }
            }
        }
        const bool first = g_shape->baked.empty();
        g_shape->actor = a_actor->GetHandle();
        g_shape->race = a_actor->GetRace() ? a_actor->GetRace()->GetFormID() : 0;
        g_shape->female = base->IsFemale();
        g_shape->baked = std::move(shapes);
        g_shape->weight = g_active ? g_neckWeight : base->weight / 100.0f;
        if (first) {
            for (const auto& [name, shape] : g_shape->baked) {
                g_shape->bakedFods.insert(shape.fod);
                g_shape->held.emplace_back(static_cast<RE::NiExtraData*>(const_cast<void*>(shape.fod)));
            }
        }
        KeepOwnEyeShapes(g_shape->baked);
        for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {  // its baked parts' types
            if (auto part = base->headParts[i]; part && part->GetFormEditorID() && *part->GetFormEditorID()) {
                g_shape->bakedTypes[part->GetFormEditorID()] = static_cast<int>(part->type.underlying());
            }
        }
        if (first) {
            logger::info("RealMenu: {} - its baked FaceGen head shape kept ({} shapes) - becomes a sculpt if its head is rebuilt",
                a_actor->GetDisplayFullName(), g_shape->baked.size());
        }
        return changed;
    }

    // a_fn on the main thread after a_ms.
    void ShapeLater(int a_ms, std::function<void()> a_fn)
    {
        std::thread([a_ms, fn = std::move(a_fn)]() mutable {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
            SKSE::GetTaskInterface()->AddTask(std::move(fn));
        }).detach();
    }

    // The sculpt added onto a_actor's runtime head (each FOD block once), face node refreshed.
    void InjectShape(RE::Actor* a_actor)
    {
        auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
        if (!g_shape || !node || !ShapeFitsNow(a_actor)) {
            return;
        }
        int shapes = 0;
        // Shape name -> head part type of its current parts (an eye picked later gets the eye part's shape)
        std::unordered_map<std::string, int> types;
        if (auto base = a_actor->GetActorBase()) {
            for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
                if (auto part = base->headParts[i]; part && part->GetFormEditorID() && *part->GetFormEditorID()) {
                    types[part->GetFormEditorID()] = static_cast<int>(part->type.underlying());
                }
            }
        }
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            auto fod = a_geo->GetExtraData("FOD");
            auto it = fod && !a_geo->name.empty() ? g_shape->parts.find(a_geo->name.c_str()) : g_shape->parts.end();
            const ShapeKeep::Part* part = it != g_shape->parts.end() ? &it->second : nullptr;
            if (!part && fod && !a_geo->name.empty() && !g_shape->bakedFods.contains(fod)) {  // eyes / brows of any part
                const auto t = types.find(a_geo->name.c_str());
                const auto count = *reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::byte*>(fod) + 0x24);
                if (t != types.end() && EyesOrBrows(t->second)) {
                    if (const auto k = g_shape->typed.find({ t->second, count }); k != g_shape->typed.end()) {
                        part = &k->second;
                    }
                }
            }
            if (!part || g_shape->injected.contains(fod)) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto bytes = reinterpret_cast<std::byte*>(fod);
            const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
            const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
            if (!verts || count != part->vertices) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            for (const auto& [index, delta] : part->deltas) {
                verts[index] += delta;
            }
            g_shape->injected.insert(fod);
            g_shape->held.emplace_back(fod);
            ++shapes;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (shapes > 0) {
            FaceNodeUpdate(node);
            logger::info("RealMenu: {} - its FaceGen head shape put on its rebuilt head ({} shapes)", a_actor->GetDisplayFullName(), shapes);
        }
        PlaceEyes(a_actor, g_shape->eyes, &g_shape->bakedFods);  // any eye shape
    }

    // a_parts (and the eye placement, if any) into a_name's look file, added to the sculpt skee wrote there. False = nothing written.
    bool SculptIntoLook(const std::string& a_name, const std::vector<const ShapeKeep::Part*>& a_parts, const EyePlacement* a_eyes)
    {
        try {
            const auto    path = PresetJslot(a_name);
            std::ifstream in(path);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object()) {
                return false;
            }
            if (!root.contains("morphs") || !root["morphs"].is_object()) {
                root["morphs"] = nlohmann::ordered_json::object();
            }
            auto& morphs = root["morphs"];
            const int div = morphs.value("sculptDivisor", 10000) > 0 ? morphs.value("sculptDivisor", 10000) : 10000;
            // host -> index -> (x, y, z) in 1 / div units; skee's own sculpt (Sculpt tab) first
            std::map<std::string, std::pair<std::size_t, std::map<std::uint32_t, std::array<std::int64_t, 3>>>> hosts;
            if (morphs.contains("sculpt") && morphs["sculpt"].is_array()) {
                for (const auto& h : morphs["sculpt"]) {
                    auto& entry = hosts[h.value("host", std::string())];
                    entry.first = h.value("vertices", std::size_t(0));
                    if (h.contains("data") && h["data"].is_array()) {
                        for (const auto& d : h["data"]) {
                            if (d.is_array() && d.size() >= 4) {
                                entry.second[d[0].get<std::uint32_t>()] = { d[1].get<std::int64_t>(), d[2].get<std::int64_t>(), d[3].get<std::int64_t>() };
                            }
                        }
                    }
                }
            }
            std::size_t moved = 0;
            for (const auto* pp : a_parts) {
                const auto& part = *pp;
                auto&       entry = hosts[part.host];
                entry.first = std::max(entry.first, part.vertices);
                for (const auto& [index, delta] : part.deltas) {
                    auto& v = entry.second[index];
                    v[0] += std::llround(delta.x * div);
                    v[1] += std::llround(delta.y * div);
                    v[2] += std::llround(delta.z * div);
                    ++moved;
                }
            }
            auto sculpt = nlohmann::ordered_json::array();
            for (const auto& [host, entry] : hosts) {
                if (host.empty()) {
                    continue;
                }
                auto data = nlohmann::ordered_json::array();
                for (const auto& [index, v] : entry.second) {
                    data.push_back({ index, v[0], v[1], v[2] });
                }
                sculpt.push_back({ { "host", host }, { "vertices", entry.first }, { "data", std::move(data) } });
            }
            morphs["sculptDivisor"] = div;
            morphs["sculpt"] = std::move(sculpt);
            root["srmnpcSculptFromFaceGen"] = true;
            if (a_eyes && !a_eyes->points.empty()) {
                root["srmnpcEyePlacement"] = EyePlacementJson(*a_eyes);
            }
            const auto text = LookText(root, path);
            std::ofstream out(path, std::ios::trunc);
            out << text;
            logger::info("RealMenu: {} - its FaceGen head shape written as sculpt ({} parts, {} vertices)", a_name, a_parts.size(), moved);
            return true;
        } catch (const std::exception& e) {
            logger::warn("RealMenu: {} - FaceGen shape not written as sculpt ({})", a_name, e.what());
            return false;
        }
    }

    // The kept shape (g_shape) into a_name's look file. False = nothing written.
    bool WriteShape(const std::string& a_name)
    {
        if (!g_shape || (g_shape->parts.empty() && g_shape->typed.empty() && g_shape->eyes.points.empty())) {
            return false;
        }
        std::vector<const ShapeKeep::Part*> all;  // + the eyes / brows shapes
        for (const auto& [name, part] : g_shape->parts) {
            all.push_back(&part);
        }
        std::set<std::string> typedHosts;
        for (const auto& [key, part] : g_shape->typed) {
            if (typedHosts.insert(part.host).second) {
                all.push_back(&part);
            }
        }
        return SculptIntoLook(a_name, all, &g_shape->eyes);
    }

    // Main thread, after a runtime head build of the kept NPC (a_tries left, 300 ms apart): the sculpt computed
    // (first time), then put on the session head / written into the look made at Done.
    void ShapeAfterRuntimeBuild(int a_tries)
    {
        auto actor = g_shape ? g_shape->actor.get() : RE::NiPointer<RE::Actor>();
        auto base = actor ? actor->GetActorBase() : nullptr;
        if (!g_shape || !base || base != g_shape->base || (!g_active && g_shape->donePreset.empty())) {
            return;
        }
        if (!ShapeFitsNow(actor.get())) {
            return;  // another race / sex: its own parts stay where they are; computed when it is back
        }
        if (const auto now = std::chrono::steady_clock::now(); !g_shape->computed && now < g_shape->notBefore) {
            const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(g_shape->notBefore - now).count();
            ShapeLater(static_cast<int>(wait) + 10, [a_tries]() { ShapeAfterRuntimeBuild(a_tries); });
            return;
        }
        auto now = BakedShownNow(base) || !actor->Is3DLoaded() ? decltype(FodShapes(nullptr)){} : FodShapes(actor.get());
        if (now.empty()) {
            if (a_tries > 0) {
                ShapeLater(100, [a_tries]() { ShapeAfterRuntimeBuild(a_tries - 1); });  // was 300 ms
            }
            return;
        }
        // Why: Delphine Breton -> Argonian -> Breton - face distorted after the way back.
        // A runtime head of another race has none of the baked head's parts - 0.5.24 computed '0 vertices differ' on the
        // Argonian head and never again. Computed only on a head that has one of the baked head's shapes - other than a
        // misc part: coming back to its race, the race's default head shows first and shares only the vanilla mouth.
        if (!g_shape->computed && std::ranges::none_of(g_shape->baked, [&](const auto& b) {
                const auto t = g_shape->bakedTypes.find(b.first);
                return t != g_shape->bakedTypes.end() && t->second != static_cast<int>(RE::BGSHeadPart::HeadPartType::kMisc) && now.contains(b.first);
            })) {
            return;
        }
        if (!g_shape->computed) {
            g_shape->computed = true;
            now = FodShapesAtWeight(actor.get(), g_shape->weight);
            std::size_t moved = 0;
            std::string list;
            std::set<std::string> hosts;
            const auto            eyeNames = EyeShapeNames(base);
            for (const auto& [name, shape] : g_shape->own) {
                g_shape->baked.try_emplace(name, shape);  // gone from the face with other eyes, but known
            }
            std::vector<RE::BGSHeadPart*> parts;
            if (base->headParts) {
                parts.assign(base->headParts, base->headParts + std::max<std::int8_t>(base->numHeadParts, 0));
            }
            if (g_fittedLashes && std::ranges::find(parts, g_fittedLashes) == parts.end()) {
                parts.push_back(g_fittedLashes);  // on the face with the eyes, not always on the record
            }
            for (auto part : parts) {
                const char* id = part ? part->GetFormEditorID() : nullptr;
                const auto  host = SculptHost(part);
                if (!id || !*id || host.empty() || hosts.contains(host)) {
                    continue;
                }
                auto       from = g_shape->baked.find(id);
                const auto to = now.find(id);
                if (to == now.end()) {
                    continue;
                }
                // 0.5.89 (live 2026-12-11, Chooey's Eudora: a picked eye sat 0.61 higher / 4 % narrower than its baked eye -
                // Chooey's own eye mesh is not installed, only the baked head has its placement): an eyes / brows part with
                // no baked shape of its own name is compared with the baked shape of the same part type and vertex count
                const auto type = static_cast<int>(part->type.underlying());
                using HT = RE::BGSHeadPart::HeadPartType;
                if (from == g_shape->baked.end() && (type == static_cast<int>(HT::kEyes) || type == static_cast<int>(HT::kEyebrows))) {
                    for (auto b = g_shape->baked.begin(); b != g_shape->baked.end(); ++b) {
                        const auto t = g_shape->bakedTypes.find(b->first);
                        if (t != g_shape->bakedTypes.end() && t->second == type && b->second.verts.size() == to->second.verts.size() && !now.contains(b->first)) {
                            logger::info("RealMenu: part {}: no baked shape of its own - compared with the baked {} ({}, same part type)", id, b->first,
                                b->second.verts.size());
                            from = b;
                            break;
                        }
                    }
                }
                if (from == g_shape->baked.end()) {
                    continue;
                }
                if (from->second.verts.size() != to->second.verts.size()) {
                    logger::info("RealMenu: part {}: FaceGen shape {} vertices, runtime {} - its shape not kept", id, from->second.verts.size(),
                        to->second.verts.size());
                    continue;
                }
                // 0.5.32 (user video 2026-12-05 18-15-24: Adrianne's teeth gone after Done) / 0.5.13: compared on the face node
                // (head bone space when skinned), the difference turned back into the runtime shape's own axes (ShapeDelta)
                float largest = 0.0f;
                bool  bound = false;
                auto  p = ShapeDelta(from->second, to->second, host, type, largest, bound);
                logger::info("RealMenu: part {}: FaceGen shape vs runtime shape up to {:.2f} units ({} vertices moved, {} space)", id, largest,
                    p.deltas.size(), bound ? "head bone" : "local");
                if (largest > 5.0f) {  // a sculpt moves a face a little; more = not the same mesh / placement
                    logger::info("RealMenu: part {}: FaceGen shape moved up to {:.1f} units from its runtime shape - not a sculpt, its shape not kept", id,
                        largest);
                    continue;
                }
                if (p.deltas.empty()) {
                    continue;
                }
                moved += p.deltas.size();
                list += std::format(" {}({})", id, p.deltas.size());
                hosts.insert(host);
                if (FittedPart(part) && (type == static_cast<int>(HT::kEyes) || part == g_fittedLashes)) {  // only this head has them: a sculpt
                    g_shape->parts.emplace(id, std::move(p));
                    continue;
                }
                if (type == static_cast<int>(RE::BGSHeadPart::HeadPartType::kEyes)) {  // as points, for any eye mesh
                    if (g_shape->eyes.points.empty()) {
                        g_shape->eyes = EyePlacementOf(from->second, to->second, actor.get());
                    }
                    continue;
                }
                // Why: eyes wrong after Done ('_GSLeftBlind(88)' in the sculpt).
                // An eye part's EXTRA part (GSPoses' / Hiraya's other eye, TW3 lashes: type misc) is an eye shape too - the
                // placement moves it; in the skee sculpt as well it moved twice after Done
                if (eyeNames.contains(id)) {
                    continue;
                }
                if (EyesOrBrows(type)) {  // kept for any brows part of its vertex count
                    g_shape->typed.try_emplace({ type, p.vertices }, std::move(p));
                    continue;
                }
                g_shape->parts.emplace(id, std::move(p));
            }
            g_shape->baked.clear();
            if (moved < 20) {
                g_shape->parts.clear();
                logger::info("RealMenu: {} - its runtime head has its FaceGen head's shape ({} vertices differ) - no sculpt needed",
                    actor->GetDisplayFullName(), moved);
            } else {
                logger::info("RealMenu: {} - its FaceGen head shape vs its runtime head: {} vertices differ:{}", actor->GetDisplayFullName(), moved, list);
            }
        }
        if (g_shape->parts.empty() && g_shape->typed.empty() && g_shape->eyes.points.empty()) {
            return;
        }
        if (g_active) {
            InjectShape(actor.get());
            Probe::HeapCheck("after InjectShape");
            return;
        }
        InjectShape(actor.get());  // its face shows the shape now, before the look's reload
        const auto name = std::exchange(g_shape->donePreset, std::string());
        if (WriteShape(name)) {
            g_shape.reset();
            ApplyOwnLook(actor.get(), name, "its FaceGen head shape as sculpt");
        }
    }

    bool OwnEyesInPlace(RE::Actor* a_npc);

    // Main thread, before the session NPC's eyes change on the face: its own ones are kept as they are shown. The record can name the new
    // eyes already, so the plugin's parts are looked at too.
    void KeepFittedEye(RE::Actor* a_npc)
    {
        auto                          base = a_npc ? a_npc->GetActorBase() : nullptr;
        std::vector<RE::BGSHeadPart*> parts;
        if (base && base->headParts) {
            parts.assign(base->headParts, base->headParts + std::max<std::int8_t>(base->numHeadParts, 0));
        }
        if (const auto own = base ? OwnPartsOf(base) : nullptr) {
            parts.insert(parts.end(), own->begin(), own->end());
        }
        std::erase_if(parts, [](auto* a_p) {
            return !a_p || a_p->type != RE::BGSHeadPart::HeadPartType::kEyes || !FittedPart(a_p) || !a_p->GetFormEditorID();
        });
        if (parts.empty() || !a_npc->Is3DLoaded()) {
            return;
        }
        OwnEyesInPlace(a_npc);
        const auto shapes = FodShapes(a_npc);
        for (auto part : parts) {
            if (const auto it = shapes.find(part->GetFormEditorID()); it != shapes.end()) {
                const bool baked = BakedShownNow(base) || (g_shape && g_shape->base == base && (g_shape->bakedFods.contains(it->second.fod) || g_shape->injected.contains(it->second.fod)));
                if (!baked && !OwnEyesInPlace(a_npc)) {
                    break;  // on the face, but not in their place yet
                }
                if (g_shape && g_shape->base == base) {
                    KeepOwnEyeShapes(shapes);
                    if (g_fittedEye.part && !g_shape->bakedFods.contains(it->second.fod) && !g_shape->injected.contains(it->second.fod)) {
                        return;  // put back a moment ago, not in its place yet
                    }
                }
                if (!g_fittedEye.part) {
                    logger::info("RealMenu: {} - its own eyes {} kept as the measure for other eyes ({} points)", a_npc->GetDisplayFullName(),
                        part->GetFormEditorID(), it->second.verts.size());
                }
                g_fittedEye.base = base->GetFormID();
                g_fittedEye.part = part;
                g_fittedEye.shape = it->second;
                return;
            }
        }
        // Other eyes are on: its own ones as they are in its baked head
        for (auto part : parts) {
            if (g_fittedEye.part) {
                return;
            }
            if (auto target = OwnEyeTarget(a_npc, part)) {
                g_fittedEye.base = base->GetFormID();
                g_fittedEye.part = part;
                g_fittedEye.shape = std::move(*target);
                logger::info("RealMenu: {} - its own eyes {} taken from its baked head as the measure for other eyes ({} points)", a_npc->GetDisplayFullName(),
                    part->GetFormEditorID(), g_fittedEye.shape.verts.size());
            }
        }
    }

    // The sculpt in a_actor's own look file has a_host. Main thread, read again when the file changed.
    bool SculptSaved(RE::Actor* a_actor, const std::string& a_host)
    {
        const auto name = a_actor ? ExtraLookName(a_actor) : std::string();
        if (name.empty()) {
            return false;
        }
        try {
            const auto  look = LookCache::Read(PresetJslot(name));
            const auto& root = look->root;
            if (!root.is_object() || !root.contains("morphs") || !root["morphs"].is_object() || !root["morphs"].contains("sculpt") ||
                !root["morphs"]["sculpt"].is_array()) {
                return false;
            }
            return std::ranges::any_of(root["morphs"]["sculpt"], [&](const auto& a_h) {
                return a_h.is_object() && a_h.contains("host") && a_h["host"].is_string() && _stricmp(a_h["host"].template get<std::string>().c_str(), a_host.c_str()) == 0 &&
                       a_h.contains("data") && a_h["data"].is_array() && !a_h["data"].empty();
            });
        } catch (...) {
            return false;  // no look file
        }
    }

    // Main thread: a_npc's own fitted eyes on a runtime head go where its baked head has them. Their mesh is the baked shape already and
    // the build moves it by the face sliders once more - they looked at the ground. The sculpt of a look made with the baked head on takes
    // that back; a look made with other eyes on has none for them. False = they are not on the face yet.
    bool OwnEyesInPlace(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto eyes = EyesOf(base);
        if (!eyes || !FittedPart(eyes) || !eyes->GetFormEditorID() || a_npc->IsPlayerRef() || !FittedFaceOn(base) || BakedShownNow(base) ||
            LookKeptOff(a_npc) || !OnPluginRace(a_npc)) {
            return true;
        }
        const std::string id = eyes->GetFormEditorID();
        if (g_shape && g_shape->base == base && (!g_shape->computed || g_shape->own.contains(id) || g_shape->parts.contains(id))) {
            return true;  // the kept shape sees to them
        }
        auto       node = a_npc->Is3DLoaded() ? a_npc->GetFaceNode() : nullptr;
        auto       object = node ? node->GetObjectByName(RE::BSFixedString(id.c_str())) : nullptr;
        auto       fod = object ? object->GetExtraData("FOD") : nullptr;
        const auto verts = fod ? *reinterpret_cast<RE::NiPoint3**>(reinterpret_cast<std::byte*>(fod) + 0x18) : nullptr;
        if (!verts) {
            return false;
        }
        if (const auto done = g_eyesPlaced.find(fod); done != g_eyesPlaced.end() && done->second == verts[0]) {
            return true;
        }
        const auto host = SculptHost(eyes);
        if (SculptSaved(a_npc, host)) {
            g_eyesPlaced[fod] = verts[0];
            return true;
        }
        const auto shapes = FodShapes(a_npc);
        const auto to = shapes.find(id);
        const auto target = to != shapes.end() ? OwnEyeTarget(a_npc, eyes) : std::nullopt;
        if (!target || target->verts.size() != to->second.verts.size() || to->second.fod != fod) {
            return false;
        }
        float largest = 0.0f;
        bool  bound = false;
        auto  part = ShapeDelta(*target, to->second, host, static_cast<int>(eyes->type.underlying()), largest, bound);
        if (largest <= 5.0f) {
            for (const auto& [index, delta] : part.deltas) {
                verts[index] += delta;
            }
        }
        g_eyesPlaced[fod] = verts[0];
        if (largest > 5.0f || part.deltas.empty()) {
            return true;
        }
        FaceNodeUpdate(node);
        logger::info("RealMenu: {} - its own eyes {} put where its baked head has them (up to {:.2f} units)", a_npc->GetDisplayFullName(), id, largest);
        if (g_active) {
            g_ownEyeSculpt = OwnEyeSculpt{ base, std::move(part) };
        }
        return true;
    }

    // a_to (a_part's mesh as it is shown) moved onto its own eyes: each vertex goes where the own eyeball is next to it. Both meshes lie on
    // each other in their morph files (0.06 units apart), that tells which points belong together.
    std::optional<EyePlacement> FitToOwnEyes(const FittedEye& a_own, const FodShape& a_to, RE::BGSHeadPart* a_part, RE::Actor* a_npc)
    {
        using M = RE::BGSHeadPart::MorphIndices;
        const auto& own = a_own.shape;
        const char* ownTri = a_own.part ? a_own.part->morphs[M::kDefaultMorph].GetModel() : nullptr;
        const auto  mine = ownTri ? TriPoints(ownTri) : std::vector<RE::NiPoint3>{};
        const auto  theirs = TriPoints(SculptHost(a_part));
        if (mine.empty() || mine.size() != own.verts.size() || theirs.empty() || theirs.size() != a_to.verts.size() || own.hasBind != a_to.hasBind) {
            logger::info("RealMenu: {} - eyes {} not fitted to its own ({} / {} points, {} / {})", a_npc->GetDisplayFullName(), a_part->GetFormEditorID(), mine.size(),
                own.verts.size(), theirs.size(), a_to.verts.size());
            return std::nullopt;
        }
        const auto& from = own.hasBind ? own.bind : own.local;
        const auto  back = (a_to.hasBind ? a_to.bind : a_to.local).Invert();
        FodShape    target = a_to;
        float       worst = 0.0f;
        for (std::size_t v = 0; v < theirs.size(); ++v) {
            std::array<std::pair<float, std::size_t>, 4> four;
            four.fill({ FLT_MAX, 0 });
            for (std::size_t k = 0; k < mine.size(); ++k) {
                if (const auto dist = theirs[v].GetSquaredDistance(mine[k]); dist < four[3].first) {
                    four[3] = { dist, k };
                    std::ranges::sort(four);
                }
            }
            worst = std::max(worst, std::sqrt(four[0].first));
            RE::NiPoint3 neutral{}, shown{};
            float        all = 0.0f;
            for (const auto& [dist, k] : four) {
                const float share = 1.0f / (dist + 1e-4f);
                neutral += mine[k] * share;
                shown += (from * own.verts[k]) * share;
                all += share;
            }
            const auto rest = theirs[v] - neutral / all;  // what the two meshes differ there
            target.verts[v] = back * (shown / all + (from.rotate * rest) * from.scale);
        }
        if (worst > 0.5f) {
            logger::info("RealMenu: {} - eyes {} are another shape than its own ({:.2f} units): not fitted", a_npc->GetDisplayFullName(), a_part->GetFormEditorID(), worst);
            return std::nullopt;
        }
        auto  place = EyePlacementOf(target, a_to, a_npc);
        float most = 0.0f;
        for (const auto& p : place.points) {
            most = std::max(most, p.move.Length());
        }
        logger::info("RealMenu: {} - eyes {} fitted to its own eyes' place (moved up to {:.2f} units)", a_npc->GetDisplayFullName(), a_part->GetFormEditorID(), most);
        return place;
    }

    // The eyes a_npc has on its record.
    RE::BGSHeadPart* EyesOf(RE::TESNPC* a_npc)
    {
        RE::BGSHeadPart* eyes = nullptr;
        for (std::int8_t i = 0; a_npc && a_npc->headParts && i < a_npc->numHeadParts; ++i) {
            if (auto p = a_npc->headParts[i]; p && p->type == RE::BGSHeadPart::HeadPartType::kEyes && !p->IsExtraPart()) {
                eyes = p;
            }
        }
        return eyes;
    }

    // a_npc has its own fitted eyes on: they are in their place already, a placement saved for other eyes must not move them.
    bool HasFittedEyes(RE::TESNPC* a_npc)
    {
        const auto eyes = EyesOf(a_npc);
        return eyes && FittedPart(eyes);
    }

    // Main thread, after the session NPC's eyes changed (a_tries frames until they are on the face).
    void FittedEyesOnSwap(int a_tries)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = npc ? npc->GetActorBase() : nullptr;
        if (!base || !g_fittedEye.part || g_fittedEye.base != base->GetFormID() || !npc->Is3DLoaded() ||
            (!OnPluginRace(npc.get()) && !FittedFaceOn(base))) {  // on another race a preset can have brought a fitted head
            return;
        }
        const auto part = EyesOf(base);
        if (part && FittedPart(part) && g_shape && g_shape->base == base) {
            g_shape->eyes = {};  // its own again: they are in their place already
        }
        if (part && FittedPart(part) && !OwnEyesInPlace(npc.get()) && a_tries > 0) {
            ShapeLater(16, [a_tries]() { FittedEyesOnSwap(a_tries - 1); });
        }
        if (!part || FittedPart(part) || !part->GetFormEditorID()) {
            return;
        }
        const auto shapes = FodShapes(npc.get());
        const auto to = shapes.find(part->GetFormEditorID());
        if (to == shapes.end()) {
            if (a_tries > 0) {
                ShapeLater(16, [a_tries]() { FittedEyesOnSwap(a_tries - 1); });
            }
            return;
        }
        if (!g_fittedEye.place) {
            g_fittedEye.place = FitToOwnEyes(g_fittedEye, to->second, part, npc.get());
        }
        if (!g_fittedEye.place) {
            return;
        }
        if (g_shape && g_shape->base == base) {
            g_shape->eyes = *g_fittedEye.place;  // for later builds in this session and Done
        }
        PlaceEyes(npc.get(), *g_fittedEye.place, nullptr);
    }

    // The eye placement for the look file at Done: none = nothing to say (the eyes were not changed in this session), null = its own eyes
    // are on, which need no placement.
    std::optional<nlohmann::ordered_json> FittedPlacementJson()
    {
        auto base = g_fittedEye.part ? RE::TESForm::LookupByID<RE::TESNPC>(g_fittedEye.base) : nullptr;
        auto eyes = EyesOf(base);
        if (!eyes || (!FittedPart(eyes) && !g_fittedEye.place)) {
            return std::nullopt;
        }
        return FittedPart(eyes) ? nlohmann::ordered_json() : EyePlacementJson(*g_fittedEye.place);
    }

    // 0.5.90 (user video 2026-12-11 07-55-01: 0.5.89 changed nothing - an Eye Color change swaps only the eye part onto the
    // BAKED head (ChangeHeadPart + the face's part update), the head is not rebuilt, so ShapeAfterRuntimeBuild never ran):
    // main thread, after an eyes / brows part change on the kept NPC in a session (a_tries left, 150 ms apart while the new
    // part's 3D is not on yet). The new part (not one of the baked head's shapes) is compared with the baked shape of the
    // same part type + vertex count once; that shape then goes on every such part (InjectShape).
    void ShapeOnPartSwap(int a_tries)
    {
        auto actor = g_shape ? g_shape->actor.get() : RE::NiPointer<RE::Actor>();
        auto base = actor ? actor->GetActorBase() : nullptr;
        if (!g_active || !g_shape || !base || base != g_shape->base || !actor->Is3DLoaded() || !ShapeFitsNow(actor.get())) {
            return;
        }
        const auto now = FodShapes(actor.get());
        bool       waiting = false;
        for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
            auto        part = base->headParts[i];
            const char* id = part ? part->GetFormEditorID() : nullptr;
            const int   type = part ? static_cast<int>(part->type.underlying()) : -1;
            if (!id || !*id || !EyesOrBrows(type)) {
                continue;
            }
            const auto to = now.find(id);
            if (to == now.end()) {
                waiting = true;  // its 3D is not on the face yet
                continue;
            }
            const bool eyes = type == static_cast<int>(RE::BGSHeadPart::HeadPartType::kEyes);
            if (eyes && FittedPart(part)) {
                continue;  // its own eyes: below
            }
            if (g_shape->bakedFods.contains(to->second.fod) || (eyes && !g_shape->eyes.points.empty()) ||
                (!eyes && g_shape->typed.contains({ type, to->second.verts.size() }))) {
                continue;  // the baked part itself / its shape known already
            }
            const FodShape* from = nullptr;
            std::string     fromName;
            for (const auto& [name, shape] : g_shape->baked) {
                const auto t = g_shape->bakedTypes.find(name);
                if (t != g_shape->bakedTypes.end() && t->second == type && shape.verts.size() == to->second.verts.size() &&
                    g_shape->bakedFods.contains(shape.fod)) {
                    from = &shape;
                    fromName = name;
                    break;
                }
            }
            if (!from) {
                continue;
            }
            float largest = 0.0f;
            bool  bound = false;
            auto  p = ShapeDelta(*from, to->second, SculptHost(part), type, largest, bound);
            logger::info("RealMenu: part {} picked - compared with the baked {}: up to {:.2f} units ({} vertices moved, {} space)", id, fromName,
                largest, p.deltas.size(), bound ? "head bone" : "local");
            if (largest > 5.0f || p.deltas.empty()) {
                continue;
            }
            if (eyes) {  // as points - any eye mesh picked later
                g_shape->eyes = EyePlacementOf(*from, to->second, actor.get());
                continue;
            }
            g_shape->typed.try_emplace({ type, p.vertices }, std::move(p));
        }
        if (waiting && a_tries > 0) {
            ShapeLater(16, [a_tries]() { ShapeOnPartSwap(a_tries - 1); });  // next frame (was 150 ms)
            return;
        }
        // Its own fitted eyes and lashes, loaded anew with the picked eyes: from their part's mesh to the shape the baked head had
        for (auto part : { EyesOf(base), g_fittedLashes }) {
            const char* id = part && FittedPart(part) ? part->GetFormEditorID() : nullptr;
            const auto  to = id ? now.find(id) : now.end();
            const auto  from = id ? g_shape->own.find(id) : g_shape->own.end();
            if (to == now.end() || from == g_shape->own.end() || g_shape->bakedFods.contains(to->second.fod) || g_shape->parts.contains(id) ||
                from->second.verts.size() != to->second.verts.size()) {
                continue;
            }
            float largest = 0.0f;
            bool  bound = false;
            auto  p = ShapeDelta(from->second, to->second, SculptHost(part), static_cast<int>(part->type.underlying()), largest, bound);
            logger::info("RealMenu: {} - {} loaded with the picked eyes: up to {:.2f} units from its own place ({} vertices moved)", actor->GetDisplayFullName(), id,
                largest, p.deltas.size());
            if (largest <= 5.0f && !p.deltas.empty()) {
                g_shape->parts.emplace(id, std::move(p));
            }
        }
        InjectShape(actor.get());
    }

    std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_eyesUntil;  // actor -> its new head is waited for until then. Main thread

    // Main thread, every frame for a moment after a head build: the eyes (and in a session the head's kept shape) go to their place as
    // soon as the new head is on. A tenth of a second later was seen: the eyes jumped, twice at a race change (it builds two heads).
    // What is in its place already is left alone.
    void EyesFollowBuild(RE::ActorHandle a_handle)
    {
        const auto actor = a_handle.get();
        const auto base = actor ? actor->GetActorBase() : nullptr;
        const auto it = actor ? g_eyesUntil.find(actor->GetFormID()) : g_eyesUntil.end();
        if (it == g_eyesUntil.end()) {
            return;
        }
        if (!base || std::chrono::steady_clock::now() > it->second) {
            g_eyesUntil.erase(it);
            return;
        }
        if (actor->Is3DLoaded() && !BakedShownNow(base)) {
            if (g_active && g_shape && g_shape->base == base && g_shape->computed) {
                InjectShape(actor.get());
            } else {
                EyesFromLook(a_handle, 0);
                OwnEyesInPlace(actor.get());
            }
            FitBeards(actor.get());
            FitBrows(actor.get());
        }
        ShapeLater(8, [a_handle]() { EyesFollowBuild(a_handle); });
    }

    // Main thread: a head of a_actor was built, it is on it in the next frames.
    void EyesSoon(RE::Actor* a_actor)
    {
        const auto now = std::chrono::steady_clock::now();
        auto&      until = g_eyesUntil[a_actor->GetFormID()];
        const bool running = now < until;  // one whose actor was gone for a moment is over by then
        until = now + std::chrono::milliseconds(700);
        if (!running) {
            EyesFollowBuild(a_actor->GetHandle());
        }
    }

    // Main thread: a_handle's 3D is loaded again (another cell, a teleport), its look on already. Its head was built before the body was
    // there, and ShapeOnHeadBuild gave up on it: the eyes stood where the bare mesh has them. a_tries left, 250 ms apart.
    void EyesAfterReload(RE::ActorHandle a_handle, int a_tries)
    {
        const auto actor = a_handle.get();
        if (!actor) {
            return;
        }
        if (!actor->IsDisabled() && actor->Is3DLoaded() && actor->GetFaceNode()) {
            EyesSoon(actor.get());
            EyesFromLook(a_handle, 30);
        } else if (a_tries > 0) {
            ShapeLater(250, [a_handle, a_tries]() { EyesAfterReload(a_handle, a_tries - 1); });
        }
    }

    // HeadBuild hook (any thread): a_npc's head was built at runtime / loaded baked.
    void ShapeOnHeadBuild(RE::TESNPC* a_npc, bool a_baked)
    {
        SKSE::GetTaskInterface()->AddTask([a_npc, a_baked]() {
            if (a_baked) {
                if (auto lists = RE::ProcessLists::GetSingleton()) {
                    for (auto& h : lists->highActorHandles) {
                        if (auto a = h.get(); a && a->GetActorBase() == a_npc) {
                            HairOnBakedHead(h, 15);
                        }
                    }
                }
                if (g_active) {  // the session head loaded baked: its shape kept once it is shown
                    ShapeLater(1000, []() {
                        if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                            // baked head back (race look back, undo): a shape computed before is done with, taken anew
                            if (g_shape && g_shape->computed && BakedShownNow(npc->GetActorBase())) {
                                g_shape.reset();
                            }
                            ShapeSnapshot(npc.get());
                            BakedTexturesSnapshot(npc.get());
                        }
                    });
                }
                return;
            }
            if (g_shape && g_shape->base == a_npc && (g_shape->computed || !g_shape->baked.empty())) {
                ShapeLater(100, []() { ShapeAfterRuntimeBuild(30); });  // was 300 ms x 10
            }
            // Its saved eye placement onto the runtime head (after Done, in the world) - every loaded actor of it
            if (auto lists = RE::ProcessLists::GetSingleton()) {
                for (auto& h : lists->highActorHandles) {
                    if (auto a = h.get(); a && a->GetActorBase() == a_npc) {
                        EyesSoon(a.get());
                        ShapeLater(100, [h]() { EyesFromLook(h, 30); });
                    }
                }
            }
        });
    }

    // Done (its new own look written, before it goes on): the sculpt into the look; or, its baked head still on, the
    // look's runtime build computes it. a_bakedStays: its baked head stays (nothing rebuilt).
    void ShapeAtDone(RE::Actor* a_npc, const std::string& a_name, bool a_bakedStays)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (const auto own = std::exchange(g_ownEyeSculpt, std::nullopt); own && own->base == base && !a_bakedStays && HasFittedEyes(base)) {
            SculptIntoLook(a_name, { &own->part }, nullptr);
        }
        if (!g_shape || g_shape->base != base || a_bakedStays || !ShapeFitsNow(a_npc)) {  // not into another race's look
            g_shape.reset();
            return;
        }
        if (g_shape->computed) {
            WriteShape(a_name);
            g_shape.reset();
            return;
        }
        // RaceMenu's extra sliders (Expressions etc.) morph the baked head's
        // FOD through skee (TRIFile::Apply), not the game's face slider push that retakes the snapshot - the snapshot
        // missed them and the sculpt (baked - runtime) held each one negated. Retaken now, its baked head still on.
        const auto moved = ShapeSnapshot(a_npc, true);
        logger::info("RealMenu: {} - baked head shape at Done: {}", a_npc->GetDisplayFullName(),
            moved < 0 ? std::string("not retaken (its head is not the baked one now)") : std::format("retaken, {} vertices moved since the last one", moved));
        if (!g_shape || g_shape->base != base || g_shape->baked.empty()) {
            g_shape.reset();
            return;
        }
        g_shape->actor = a_npc->GetHandle();
        g_shape->donePreset = a_name;  // its look's runtime build computes and writes it
    }

    bool DropShiftedSculpt(const std::filesystem::path& a_jslot, std::string_view a_name)
    {
        try {
            const auto  look = LookCache::Read(a_jslot);
            const auto& file = look->root;
            if (!file.is_object() || !file.contains("morphs") || !file["morphs"].is_object() || !file["morphs"].contains("sculpt")) {
                return false;
            }
            auto  root = file;  // changed below
            auto& morphs = root["morphs"];
            if (!morphs.contains("sculpt") || !morphs["sculpt"].is_array()) {
                return false;
            }
            const auto div = static_cast<double>(morphs.value("sculptDivisor", 10000) > 0 ? morphs.value("sculptDivisor", 10000) : 10000);
            auto        kept = nlohmann::ordered_json::array();
            std::string dropped;
            for (const auto& h : morphs["sculpt"]) {
                bool shifted = false;
                if (h.is_object() && h.contains("data") && h["data"].is_array() && h["data"].size() >= 20) {
                    for (int axis = 1; axis <= 3 && !shifted; ++axis) {
                        double      lo = 0.0, hi = 0.0, sum = 0.0;
                        std::size_t n = 0;
                        for (const auto& d : h["data"]) {
                            if (!d.is_array() || d.size() < 4 || !d[axis].is_number()) {
                                continue;
                            }
                            const double v = d[axis].get<double>() / div;
                            lo = n == 0 ? v : std::min(lo, v);
                            hi = n == 0 ? v : std::max(hi, v);
                            sum += v;
                            ++n;
                        }
                        const double avg = n ? sum / static_cast<double>(n) : 0.0;
                        shifted = n >= 20 && std::abs(avg) > 5.0 && (hi - lo) < 0.25 * std::abs(avg);
                    }
                }
                if (shifted) {
                    dropped += std::format(" '{}'", h.value("host", std::string("?")));
                } else {
                    kept.push_back(h);
                }
            }
            if (dropped.empty()) {
                return false;
            }
            morphs["sculpt"] = std::move(kept);
            std::ofstream out(a_jslot, std::ios::trunc);
            out << LookText(root, a_jslot);
            logger::info("RealMenu: {} - sculpt that only moved a whole part taken out (0.5.24-0.5.31 bug):{}", a_name, dropped);
            return true;
        } catch (const std::exception& e) {
            logger::warn("RealMenu: {} - sculpt not checked ({})", a_name, e.what());
            return false;
        }
    }
}
