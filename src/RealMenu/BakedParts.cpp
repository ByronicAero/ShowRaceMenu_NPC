// BakedParts - hair, beards and other parts that only exist in a baked FaceGen head, taken out as meshes of their own.

#include "Internal.h"
#include "NifHairTints.h"

namespace RealMenu
{
    // Main thread, cached: the hair tints in the nif a_nif ("Meshes\\..."), from the file's bytes: loaded with the game, a shape can
    // have the material of a head on screen, painted already. Null: they can't be read.
    static const std::map<std::string, std::uint32_t>* TintsInFile(const std::string& a_nif)
    {
        static std::unordered_map<std::string, std::optional<std::map<std::string, std::uint32_t>>> cache;
        const auto [it, fresh] = cache.try_emplace(Lower(a_nif));
        if (fresh) {
            GameFile inFile(a_nif);
            auto&    in = *inFile;
            if (in.good() && in.stream && in.stream->totalSize > 0) {
                std::string bytes(in.stream->totalSize, '\0');
                if (in.read(bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
                    it->second = NifHairTints::Read(bytes);
                }
            }
            if (!it->second) {
                logger::info("RealMenu: the hair colours in {} are not read from its bytes (not there or another kind of file)", a_nif);
            }
        }
        return it->second ? &*it->second : nullptr;
    }

    // Main thread, cached: the hair coloured shapes (name -> tint, RGB) of an NPC's own baked FaceGen nif. Empty: no nif.
    std::map<std::string, std::uint32_t> BakedNifHairTints(RE::TESNPC* a_base)
    {
        static std::unordered_map<RE::FormID, std::map<std::string, std::uint32_t>> cache;
        auto face = a_base ? TemplateOf(a_base) : nullptr;
        auto source = face ? face : a_base;
        auto file = source && source->GetFormID() < 0xFF000000 ? source->GetFile(0) : nullptr;
        if (!file || !CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
            return {};
        }
        if (const auto it = cache.find(source->GetFormID()); it != cache.end()) {
            return it->second;
        }
        auto&    out = cache[source->GetFormID()];
        const auto nif = std::format("Meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(), source->GetLocalFormID());
        const auto inFileTints = TintsInFile(nif);
        if (inFileTints) {
            out = *inFileTints;
        }
        GameFile inFile(nif);
        auto&    in = *inFile;
        if (!in.good()) {
            return out;
        }
        StreamMem mem;
        auto      load = NewStream(mem);
        if (!inFileTints && load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
            if (auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get())) {
                RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
                    auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                    auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                    auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                    if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint && a_geo->name.c_str()) {
                        out[a_geo->name.c_str()] = TintBytes(static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor);
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;  // its materials stay in the game's pool
            keepAlive.emplace_back(load->topObjects[0]);
        }
        FreeStream(load);
        std::string log;
        for (const auto& [name, tint] : out) {
            log += std::format(" {} {:06X}", name, tint);
        }
        for (const auto& [name, tint] : out) {
            SkinHair::NoteColour(a_base, tint);
        }
        logger::info("RealMenu: {} - hair colours in its baked FaceGen nif:{}", source->GetName() ? source->GetName() : "?", log.empty() ? " none" : log);
        return out;
    }

    // Vertices of the shape a_shape in the baked FaceGen nif a_faceGen (0 = none / not one tri shape). Main thread.
    std::uint32_t BakedShapeVertices(const std::string& a_faceGen, const std::string& a_shape)
    {
        static std::unordered_map<std::string, std::uint32_t> cache;
        const auto key = Lower(a_faceGen + "|" + a_shape);
        if (auto it = cache.find(key); it != cache.end()) {
            return it->second;
        }
        std::uint32_t count = 0;
        if (CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
            GameFile inFile(a_faceGen);
            auto& in = *inFile;
            if (in.good()) {
                StreamMem mem;
                auto      load = NewStream(mem);
                if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
                    auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get());
                    auto found = root ? root->GetObjectByName(RE::BSFixedString(a_shape.c_str())) : nullptr;
                    if (auto tri = found ? netimmerse_cast<RE::BSTriShape*>(found) : nullptr) {
                        count = VerticesWithSkin(tri);
                    }
                    static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;  // its materials stay in the game's pool
                    keepAlive.emplace_back(load->topObjects[0]);
                }
                FreeStream(load);
            }
        }
        cache.emplace(key, count);
        return count;
    }

    // The one shape of a head part mesh taken out of a baked head: its points and its place on the head bone. Main thread.
    std::optional<FodShape> MeshShape(const std::string& a_mesh, const std::string& a_name)
    {
        static std::unordered_map<std::string, FodShape> cache;
        const auto                                       key = Lower(a_mesh) + "|" + a_name;
        if (const auto it = cache.find(key); it != cache.end()) {
            return it->second;
        }
        if (a_mesh.empty() || !CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
            return std::nullopt;
        }
        GameFile inFile("Meshes\\" + LoadableMesh(a_mesh));
        auto&    in = *inFile;
        if (!in.good()) {
            return std::nullopt;
        }
        FodShape  out;
        StreamMem mem;
        auto      load = NewStream(mem);
        if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
            if (auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get())) {
                RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
                    auto dyn = a_geo->AsDynamicTriShape();
                    if (!dyn || (!a_name.empty() && a_name != a_geo->name.c_str())) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto&      rd = dyn->GetDynamicTrishapeRuntimeData();
                    const auto verts = static_cast<const float*>(rd.dynamicData);
                    for (std::uint32_t i = 0; verts && i < rd.dataSize / 16; ++i) {  // x y z w per vertex
                        out.verts.push_back({ verts[i * 4], verts[i * 4 + 1], verts[i * 4 + 2] });
                    }
                    out.local = a_geo->local;
                    out.hasBind = HeadBind(a_geo, out.bind);
                    return RE::BSVisit::BSVisitControl::kStop;
                });
            }
            static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;  // its materials stay in the game's pool
            keepAlive.emplace_back(load->topObjects[0]);
        }
        FreeStream(load);
        if (out.verts.empty() || !out.hasBind) {
            logger::info("RealMenu: {} - its shape can't be read ({} points, {})", a_mesh, out.verts.size(), out.hasBind ? "skinned" : "no head bone");
            return std::nullopt;
        }
        return cache.emplace(key, std::move(out)).first->second;
    }

    // How far an NPC's finished head is from the one its face sliders alone give (the author's hand-made sculpt): places of the slider
    // head and the way from there, in the head bone's space.
    struct HeadSculpt
    {
        std::vector<RE::NiPoint3> at, move;
    };

    bool BeardOrScar(RE::BGSHeadPart* a_part)
    {
        using T = RE::BGSHeadPart::HeadPartType;
        return a_part && (a_part->type.get() == T::kFacialHair || a_part->type.get() == T::kScar);
    }

    // a_npc's plugin head: its mesh + race shape + face sliders + weight as the game builds it, against its FaceGen file. Empty = none
    // to speak of, or not readable. Main thread, worked out once per NPC and game run.
    const HeadSculpt& HeadSculptOf(RE::TESNPC* a_npc)
    {
        using M = RE::BGSHeadPart::MorphIndices;
        static std::unordered_map<RE::FormID, HeadSculpt> known;
        const auto [it, isNew] = known.try_emplace(a_npc->GetFormID());
        auto&      out = it->second;
        const auto own = isNew ? OwnLookOf(a_npc) : nullptr;
        const auto file = own ? a_npc->GetFile(0) : nullptr;
        if (!file || !own->hasFace || !own->race) {
            return out;
        }
        const auto start = std::chrono::steady_clock::now();
        const auto facePart = std::ranges::find_if(own->parts, [](auto* a_p) { return a_p && a_p->type.get() == RE::BGSHeadPart::HeadPartType::kFace; });
        auto       face = facePart != own->parts.end() ? *facePart : nullptr;
        const char* mesh = face ? face->GetModel() : nullptr;
        if (!mesh || !*mesh || !face->GetFormEditorID() || Lower(mesh).starts_with("showracemenunpc")) {
            return out;  // a mesh taken out of the finished head has the sculpt in it
        }
        const auto baked = MeshShape(std::format("actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(), a_npc->GetLocalFormID()),
            face->GetFormEditorID());
        auto       built = baked ? MeshShape(mesh, {}) : std::nullopt;
        if (!built || built->verts.size() != baked->verts.size()) {
            return out;
        }
        const auto add = [&](std::size_t a_file, const std::vector<std::pair<std::string, float>>& a_morphs) {
            const char* path = face->morphs[a_file].GetModel();
            const auto  tri = path && *path ? SliderTri(path) : std::nullopt;
            if (!tri || tri->head[0] != built->verts.size()) {
                return;
            }
            for (const auto& [name, value] : a_morphs) {
                const auto morph = std::ranges::find_if(tri->morphs, [&](const TriMorph& a_m) { return a_m.name == name; });
                for (std::size_t v = 0; morph != tri->morphs.end() && v < built->verts.size(); ++v) {
                    std::int16_t move[3];
                    std::memcpy(move, morph->data.data() + v * 6, 6);
                    built->verts[v] += RE::NiPoint3(move[0], move[1], move[2]) * (value * morph->mult);
                }
            }
        };
        std::array<float, 19>        sliders{};
        std::array<std::uint32_t, 4> types{};
        std::ranges::copy(own->face.morphs, sliders.begin());
        std::ranges::copy(own->face.parts, types.begin());
        add(M::kChargenMorph, FaceSliders::Morphs(sliders, types));
        add(M::kDefaultMorph, { { "SkinnyMorph", 1.0f - std::clamp(own->weight, 0.0f, 100.0f) / 100.0f } });
        for (auto race : { own->race, own->race->morphRace }) {
            const char* id = race ? race->GetFormEditorID() : nullptr;
            const char* path = face->morphs[M::kRaceMorph].GetModel();
            const auto  tri = id && path && *path ? ReadTri(path) : std::nullopt;
            if (tri && std::ranges::any_of(tri->morphs, [&](const TriMorph& a_m) { return a_m.name == id; })) {
                add(M::kRaceMorph, { { id, 1.0f } });
                break;
            }
        }
        float  most = 0.0f;
        double sum = 0.0;
        for (std::size_t v = 0; v < built->verts.size(); ++v) {
            out.at.push_back(built->bind * built->verts[v]);
            out.move.push_back(baked->bind * baked->verts[v] - out.at.back());
            most = std::max(most, out.move.back().Length());
            sum += out.move.back().Length();
        }
        const double mean = sum / static_cast<double>(std::max<std::size_t>(1, out.at.size()));
        const bool   use = most >= 0.05f && most < 5.0f && mean < 1.0;
        logger::info("RealMenu: {} - its finished head is up to {:.2f} units (average {:.2f}) from its face sliders' head: picked beards and scars {} ({:.0f} ms)",
            a_npc->GetName(), most, mean, use ? "go along" : "stay as they are",
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        if (!use) {
            out = {};
        }
        return out;
    }

    // The NPC whose plugin a_face comes with, if its finished head is sculpted (HeadSculptOf). Only a head made for one NPC (or a few
    // records of it) says so: half of Skyrim shares the normal ones. Main thread.
    RE::TESNPC* SculptOwner(RE::BGSHeadPart* a_face)
    {
        static std::unordered_map<RE::BGSHeadPart*, std::vector<RE::TESNPC*>> known;
        if (!a_face) {
            return nullptr;
        }
        const auto [it, isNew] = known.try_emplace(a_face);
        for (auto look = g_ownLooks.begin(); isNew && look != g_ownLooks.end(); ++look) {
            if (std::ranges::find(look->second.parts, a_face) == look->second.parts.end()) {
                continue;
            }
            if (auto npc = RE::TESForm::LookupByID<RE::TESNPC>(look->first)) {
                it->second.push_back(npc);
            }
            if (it->second.size() > 4) {
                it->second.clear();
                break;
            }
        }
        const auto owner = std::ranges::find_if(it->second, [](auto* a_npc) { return !HeadSculptOf(a_npc).at.empty(); });
        return owner != it->second.end() ? *owner : nullptr;
    }

    // A shape's points in the head bone's space.
    std::vector<RE::NiPoint3> HeadPoints(const FodShape& a_shape)
    {
        std::vector<RE::NiPoint3> out;
        for (const auto& point : a_shape.verts) {
            out.push_back(a_shape.bind * point);
        }
        return out;
    }

    // Main thread: a beard or scar picked for a_npc goes where its sculpted head is: Skyrim's and other mods' follow the face sliders, not
    // the sculpt. Each point moves like the head's points next to it. Its own parts have their shape (ShapeKeep, its look's sculpt).
    // Nothing of it is saved: it is done again after every head build. False = a part is not on the face yet.
    // The same for the player or an NPC that wears that head from a preset. What that preset brought has its shape (PlayerShape, ShapeKeep).
    bool FitBeards(RE::Actor* a_npc)
    {
        auto       base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto       node = base && a_npc->Is3DLoaded() ? a_npc->GetFaceNode() : nullptr;
        const bool player = a_npc && a_npc->IsPlayerRef();
        if (!node || !base->headParts || (player && (g_active || !PlayerLookFits(g_playerLook) || !g_playerLook->bakedParts.empty()))) {
            return true;
        }
        RE::BGSHeadPart* face = nullptr;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            if (auto part = base->headParts[i]; part && part->type.get() == RE::BGSHeadPart::HeadPartType::kFace) {
                face = part;
            }
        }
        auto       own = player ? nullptr : OwnLookOf(base);
        const bool itself = own && face && OnPluginRace(a_npc) && std::ranges::find(own->parts, face) != own->parts.end();
        auto       owner = itself ? base : SculptOwner(face);
        own = itself ? own : owner ? OwnLookOf(owner) : nullptr;
        if (!own) {
            return true;
        }
        std::vector<RE::BGSHeadPart*> parts;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            auto part = base->headParts[i];
            if (!BeardOrScar(part) || part->IsExtraPart() || std::ranges::find(own->parts, part) != own->parts.end()) {
                continue;
            }
            parts.push_back(part);
            parts.insert(parts.end(), part->extraParts.begin(), part->extraParts.end());
        }
        if (parts.empty()) {
            return true;
        }
        const bool kept = g_shape && g_shape->base == base;
        if (!itself && kept && !g_shape->computed) {
            return false;  // the preset's shapes are measured first, on parts nobody moved
        }
        if (itself && !BakedShownNow(base) && !(kept && face->GetFormEditorID() && g_shape->parts.contains(face->GetFormEditorID())) && !SculptSaved(a_npc, SculptHost(face))) {
            return true;  // its head does not show the sculpt
        }
        const auto& sculpt = HeadSculptOf(owner);
        if (sculpt.at.empty()) {
            return true;
        }
        // FOD blocks done; held, so that a new one can't get an old one's address
        static std::unordered_map<const void*, RE::NiPointer<RE::NiExtraData>> done;
        std::erase_if(done, [](const auto& a_d) { return a_d.second->GetRefCount() <= 1; });
        const auto shapes = FodShapes(a_npc);
        bool       all = true;
        int        moved = 0;
        // The sorted points of the head fitted last: many beards are tried on one head
        static const HeadSculpt* sortedOf = nullptr;
        static FitsHead::Near    sorted{ std::vector<RE::NiPoint3>{} };
        if (sortedOf != &sculpt) {
            sorted = FitsHead::Near(sculpt.at);
            sortedOf = &sculpt;
        }
        const auto& nearPoints = sorted;
        for (auto part : parts) {
            const char* id = part ? part->GetFormEditorID() : nullptr;
            const char* mesh = part ? part->GetModel() : nullptr;
            if (!id || !*id || !mesh || !*mesh) {
                continue;
            }
            const auto to = shapes.find(id);
            if (to == shapes.end()) {
                all = false;
                continue;
            }
            const auto& shape = to->second;
            if (!shape.hasBind || done.contains(shape.fod) || (kept && g_shape->parts.contains(id)) || (player && g_playerLook->shape.contains(id)) ||
                SculptSaved(a_npc, SculptHost(part))) {
                continue;
            }
            auto       fod = const_cast<RE::NiExtraData*>(static_cast<const RE::NiExtraData*>(shape.fod));
            const auto verts = *reinterpret_cast<RE::NiPoint3**>(reinterpret_cast<std::byte*>(fod) + 0x18);
            done.emplace(shape.fod, RE::NiPointer<RE::NiExtraData>(fod));
            const auto  back = shape.bind.rotate.Transpose();
            const float scale = shape.bind.scale != 0.0f ? shape.bind.scale : 1.0f;
            std::vector<RE::NiPoint3> from, moves;
            for (std::size_t v = 0; v < shape.verts.size(); ++v) {
                const auto                                   at = shape.bind * shape.verts[v];
                const auto four = nearPoints.Nearest<4>(at.x, at.y, at.z);
                RE::NiPoint3 move{};
                float        shares = 0.0f;
                for (const auto& [dist, k] : four) {
                    const float share = 1.0f / (dist + 1e-4f);
                    move += sculpt.move[k] * share;
                    shares += share;
                }
                from.push_back(at);
                moves.push_back(move / shares);
            }
            // Another actor's head may not show the sculpt, or RaceMenu's sculpt has the part in place already: only if it gets closer to the head
            if (!itself) {
                const auto head = face->GetFormEditorID() ? shapes.find(face->GetFormEditorID()) : shapes.end();
                if (head == shapes.end() || !FitsHead::Closer(from, moves, HeadPoints(head->second))) {
                    continue;
                }
            }
            for (std::size_t v = 0; v < moves.size(); ++v) {
                verts[v] += (back * moves[v]) / scale;
            }
            ++moved;
        }
        if (moved) {
            FaceNodeUpdate(node);
            logger::info("RealMenu: {} - {} picked beard / scar shape(s) put on its sculpted head", a_npc->GetDisplayFullName(), moved);
        }
        return all;
    }

    // Picked COtR eyebrows a_brows on a fitted head: a fitted head has expression files of its own, so a frown moved its forehead
    // over eyebrows that followed COtR's file. In RaceMenu the face is calm, outside it they looked cut. The shape gets the
    // expressions of the NPC's own eyebrows (the same mesh, made for that head); other NPCs with these eyebrows keep theirs.
    // False: the eyebrows are not on the face yet. Main thread.
    static bool BrowsFollowFace(RE::Actor* a_npc, RE::BGSHeadPart* a_brows)
    {
        RE::BSGeometry* geo = nullptr;
        RE::BSVisit::TraverseScenegraphGeometries(a_npc->GetFaceNode(), [&](RE::BSGeometry* a_geo) {
            if (a_geo->name == a_brows->GetFormEditorID() && a_geo->AsDynamicTriShape() && a_geo->GetExtraData("FMD")) {
                geo = a_geo;
                return RE::BSVisit::BSVisitControl::kStop;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (!geo) {
            return false;
        }
        // Shapes looked at; held, so that a new one can't get an old one's address
        static std::unordered_map<const void*, RE::NiPointer<RE::NiExtraData>> done;
        std::erase_if(done, [](const auto& a_d) { return a_d.second->GetRefCount() <= 1; });
        const auto data = static_cast<RE::BSFaceGenModelExtraData*>(geo->GetExtraData("FMD"));
        if (!done.try_emplace(data, data).second) {
            return true;
        }
        bool wait = false;
        for (const auto& [part, mesh] : HairSwapsFor(a_npc->GetActorBase(), wait)) {
            if (!FittedPart(part) || part->type != RE::BGSHeadPart::HeadPartType::kEyebrows) {
                continue;
            }
            const char*       file = part->morphs[RE::BGSHeadPart::MorphIndices::kDefaultMorph].GetModel();
            const std::string expressions = file ? file : "";
            const auto        tri = expressions.empty() ? std::nullopt : ReadTri(expressions);
            if (!tri || tri->head[0] != geo->AsDynamicTriShape()->GetTrishapeRuntimeData().vertexCount) {
                return true;  // not the same mesh
            }
            const auto model = KeptPartMesh(LoadableMesh(mesh), expressions);
            if (!model || model.get() == data->m_model) {
                return true;
            }
            // The one it had is kept too: another thread may be reading it
            static std::unordered_map<const void*, RE::NiPointer<RE::BSFaceGenModel>> before;
            before.try_emplace(data->m_model, data->m_model);
            const auto old = data->m_model;
            model->IncRefCount();
            data->m_model = model.get();
            if (old) {
                old->DecRefCount();
            }
            FaceNodeUpdate(a_npc->GetFaceNode());
            static std::set<RE::FormID> logged;
            if (logged.insert(a_npc->GetActorBase()->GetFormID()).second) {
                logger::info("RealMenu: {} - eyebrows {} follow its face with the expressions of its own ones, '{}' (logged once)", a_npc->GetDisplayFullName(),
                    a_brows->GetFormEditorID(), expressions);
            }
            return true;
        }
        return true;
    }

    // Main thread: other eyebrows picked for a fitted head go where its own ones are. COtR's brows are all one mesh with different
    // textures, and the head's own are that mesh too, shaped to its face; a picked one had COtR's plain face and sank into the skin.
    // What the head was changed since (face sliders, sculpt) moves them along. Nothing of it is saved: done again after every head
    // build. False = they are not on the face yet.
    bool FitBrows(RE::Actor* a_npc)
    {
        using T = RE::BGSHeadPart::HeadPartType;
        const auto base = a_npc && a_npc->Is3DLoaded() ? a_npc->GetActorBase() : nullptr;
        const bool player = a_npc && a_npc->IsPlayerRef();
        if (!base || !a_npc->GetFaceNode() || !base->headParts || !FittedFaceOn(base) || BakedShownNow(base) ||
            (player && (g_active || !PlayerLookFits(g_playerLook) || !g_playerLook->bakedParts.empty()))) {
            return true;  // the preset's shapes are measured first
        }
        RE::BGSHeadPart* brows = nullptr;
        RE::BGSHeadPart* face = nullptr;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            const auto part = base->headParts[i];
            if (IsCotrPart(part, T::kEyebrows) && !FittedPart(part)) {
                brows = part;
            } else if (part && part->type == T::kFace && FittedPart(part)) {
                face = part;
            }
        }
        if (!brows || !face || !brows->GetFormEditorID() || !face->GetFormEditorID()) {
            return true;
        }
        const bool follows = BrowsFollowFace(a_npc, brows);
        if (g_shape && g_shape->base == base) {
            return follows;  // the kept shape sees to their place
        }
        const auto shapes = FodShapes(a_npc);
        const auto to = shapes.find(brows->GetFormEditorID());
        const auto head = shapes.find(face->GetFormEditorID());
        if (to == shapes.end() || head == shapes.end()) {
            return false;
        }
        // FOD blocks done; held, so that a new one can't get an old one's address
        static std::unordered_map<const void*, RE::NiPointer<RE::NiExtraData>> done;
        std::erase_if(done, [](const auto& a_d) { return a_d.second->GetRefCount() <= 1; });
        const auto fod = const_cast<RE::NiExtraData*>(static_cast<const RE::NiExtraData*>(to->second.fod));
        if (!done.try_emplace(to->second.fod, fod).second) {
            return true;
        }
        bool        wait = false;
        std::string browMesh, headMesh;
        for (const auto& [part, mesh] : HairSwapsFor(base, wait)) {
            if (part == face) {
                headMesh = mesh;
            } else if (FittedPart(part) && part->type == T::kEyebrows) {
                browMesh = mesh;
            }
        }
        // The head's and the brows' own shapes: read once per head, many brows are tried on it
        struct Own
        {
            std::string             browMesh, headMesh;
            std::optional<FodShape> brow, head;
            FitsHead::Near          sorted{ std::vector<RE::NiPoint3>{} };
        };
        static Own own;
        if (own.browMesh != browMesh || own.headMesh != headMesh) {
            own.browMesh = browMesh;
            own.headMesh = headMesh;
            own.brow = browMesh.empty() ? std::nullopt : MeshShape(browMesh);
            own.head = headMesh.empty() ? std::nullopt : MeshShape(headMesh);
            own.sorted = FitsHead::Near(own.head ? HeadPoints(*own.head) : std::vector<RE::NiPoint3>{});
        }
        const auto& shown = head->second;
        const auto& picked = to->second;
        if (!own.brow || !own.head || !shown.hasBind || !picked.hasBind || own.head->verts.size() != shown.verts.size() ||
            own.brow->verts.size() != picked.verts.size()) {
            return true;
        }
        FodShape target = picked;
        target.bind = own.brow->bind;
        for (std::size_t v = 0; v < target.verts.size(); ++v) {
            const auto   at = own.brow->bind * own.brow->verts[v];
            RE::NiPoint3 move{};
            float        shares = 0.0f;
            for (const auto& [dist, k] : own.sorted.Nearest<4>(at.x, at.y, at.z)) {
                const float share = 1.0f / (dist + 1e-4f);
                move += (shown.bind * shown.verts[k] - own.head->bind * own.head->verts[k]) * share;
                shares += share;
            }
            // as a point of the brows' own mesh
            const float scale = target.bind.scale != 0.0f ? target.bind.scale : 1.0f;
            target.verts[v] = own.brow->verts[v] + (target.bind.rotate.Transpose() * (move / shares)) / scale;
        }
        float      largest = 0.0f;
        bool       bound = false;
        const auto part = ShapeDelta(target, picked, {}, static_cast<int>(T::kEyebrows), largest, bound);
        if (part.deltas.empty() || largest > 5.0f) {  // more = not the same mesh or placement
            return true;
        }
        const auto verts = *reinterpret_cast<RE::NiPoint3**>(reinterpret_cast<std::byte*>(fod) + 0x18);
        for (const auto& [index, move] : part.deltas) {
            verts[index] += move;
        }
        if (player) {
            PlayerShapeIsOn(fod);
        }
        FaceNodeUpdate(a_npc->GetFaceNode());
        static std::set<RE::FormID> logged;
        if (logged.insert(base->GetFormID()).second) {
            logger::info("RealMenu: {} - eyebrows {} put where its own ones are (moved up to {:.2f} units, logged once)", a_npc->GetDisplayFullName(),
                brows->GetFormEditorID(), largest);
        }
        return true;
    }

    // Both after a part change: every frame until the new part is on the face (a_tries left).
    void FitBeardsSoon(RE::ActorHandle a_npc, int a_tries)
    {
        const auto actor = a_npc.get();
        const bool brows = !actor || FitBrows(actor.get());
        if (actor && (!FitBeards(actor.get()) || !brows) && a_tries > 0) {
            ShapeLater(16, [a_npc, a_tries]() { FitBeardsSoon(a_npc, a_tries - 1); });
        }
    }

    // The kind of the shape a_shape in the nif a_path (empty a_shape: its only tri shape) - 2 dynamic
    // (BSDynamicTriShape), 1 static (BSTriShape only), 0 none / can't be read. Main thread, cached.
    int ShapeKind(const std::string& a_path, const std::string& a_shape)
    {
        static std::unordered_map<std::string, int> cache;
        if (a_path.empty()) {
            return 0;
        }
        const std::string path = Lower(a_path).starts_with("meshes\\") ? a_path : "Meshes\\" + a_path;
        const auto        key = Lower(path + "|" + a_shape);
        if (auto it = cache.find(key); it != cache.end()) {
            return it->second;
        }
        int kind = 0;
        if (CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
            GameFile inFile(path);
            auto& in = *inFile;
            if (in.good()) {
                StreamMem mem;
                auto      load = NewStream(mem);
                if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
                    auto            root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get());
                    RE::BSGeometry* geo = nullptr;
                    int             shapes = 0;
                    if (root && !a_shape.empty()) {
                        auto found = root->GetObjectByName(RE::BSFixedString(a_shape.c_str()));
                        geo = found ? found->AsGeometry() : nullptr;
                    } else if (root) {
                        RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
                            if (shapes++ == 0) {
                                geo = a_geo;
                            }
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                        if (shapes != 1) {
                            geo = nullptr;  // more than one shape: not a single head part mesh
                        }
                    }
                    kind = !geo ? 0 : geo->AsDynamicTriShape() ? 2 : geo->AsTriShape() ? 1 : 0;
                    static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;  // its materials stay in the game's pool
                    keepAlive.emplace_back(load->topObjects[0]);
                }
                FreeStream(load);
            }
        }
        cache.emplace(key, kind);
        return kind;
    }

    // The hair tint baked into the shape a_shape of the FaceGen nif a_faceGen, as a hair colour (halved like
    // ShownHairColor: the game draws a hair colour form at twice its value). Main thread.
    std::optional<std::uint32_t> BakedHairTint(const std::string& a_faceGen, const std::string& a_shape)
    {
        static std::unordered_map<std::string, std::optional<std::uint32_t>> cache;
        const auto key = Lower(a_faceGen + "|" + a_shape);
        if (auto it = cache.find(key); it != cache.end()) {
            return it->second;
        }
        std::optional<std::uint32_t> value;
        if (const auto tints = TintsInFile(a_faceGen)) {
            if (const auto it = tints->find(a_shape); it != tints->end()) {
                const auto half = [rgb = it->second](int a_shift) { return ((((rgb >> a_shift) & 0xFF) + 1) / 2) << a_shift; };
                value = half(16) | half(8) | half(0);
            }
        } else if (CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
            GameFile inFile(a_faceGen);
            auto& in = *inFile;
            if (in.good()) {
                StreamMem mem;
                auto      load = NewStream(mem);
                if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
                    auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get());
                    auto found = root ? root->GetObjectByName(RE::BSFixedString(a_shape.c_str())) : nullptr;
                    auto geo = found ? found->AsGeometry() : nullptr;
                    auto prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
                    auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                    auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                    if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                        const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                        auto half = [](float v) { return static_cast<std::uint32_t>(std::clamp(v * 255.0f / 2.0f + 0.5f, 0.0f, 255.0f)); };
                        value = half(c.red) << 16 | half(c.green) << 8 | half(c.blue);
                    }
                    static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;  // its materials stay in the game's pool
                    keepAlive.emplace_back(load->topObjects[0]);
                }
                FreeStream(load);
            }
        }
        cache.emplace(key, value);
        return value;
    }

    // The hair colour its baked FaceGen head shows (its plugin hair part's shape), if its nif has one. Main thread.
    std::optional<std::uint32_t> BakedHairColorOf(RE::TESNPC* a_base, const std::vector<RE::BGSHeadPart*>& a_parts)
    {
        auto face = a_base ? TemplateOf(a_base) : nullptr;
        auto source = face ? face : a_base;
        auto file = source && source->GetFormID() < 0xFF000000 ? source->GetFile(0) : nullptr;
        if (!file) {
            return std::nullopt;
        }
        const auto faceGen = std::format("Meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(), source->GetLocalFormID());
        for (auto part : a_parts) {
            const char* id = part && part->type == RE::BGSHeadPart::HeadPartType::kHair ? part->GetFormEditorID() : nullptr;
            if (id && *id) {
                if (auto rgb = BakedHairTint(faceGen, id)) {
                    return rgb;
                }
            }
        }
        return std::nullopt;
    }

    std::mutex                                                                      g_hairSwapLock;   // the maps below
    std::unordered_map<RE::TESNPC*, std::vector<std::pair<RE::BGSHeadPart*, std::string>>> g_hairSwaps;
    std::unordered_set<RE::BGSHeadPart*>                                            g_hairSwapParts;
    std::unordered_map<RE::TESNPC*, std::vector<RE::BGSHeadPart*>>                  g_hairDone;  // the hair parts looked at (PrepareBakedHair)

    // A head part of a plugin whose parts are fitted to each NPC: no meshes of its own, the real shapes are only in the NPCs'
    // baked FaceGen heads.
    bool FittedPart(RE::BGSHeadPart* a_part)
    {
        const auto file = a_part ? a_part->GetFile(0) : nullptr;
        return file && _stricmp(std::string(file->GetFilename()).c_str(), "RedguarddiasporaRefinedSeries.esp") == 0;
    }

    // 0.5.69 (user 2026-12-10: Delphine's long hair -> Nyr's generic ponytail after any runtime head build - race switch,
    // extra sliders): a hair part (or a hair's extra part) whose own mesh differs from the shape of that name in the NPC's
    // baked FaceGen nif (Nyrified: one shared HDPT 'Nyr\hair\hair.nif', each NPC's real hair only in its FaceGen nif) -
    // the baked shape is saved on its own (ExtractBakedShape, once) and used as the part's mesh during THIS NPC's runtime
    // head builds (HeadBuild). 0.5.25 did this only for parts whose mesh is missing. Main thread.
    void PrepareBakedHair(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base || !base->headParts || !CodeIs(kNiStreamCtor, kNiStreamCtorBytes) || !CodeIs(kNiStreamInsert, kNiStreamInsertBytes)) {
            return;
        }
        auto face = TemplateOf(base);
        auto source = face ? face : base;
        auto file = source->GetFormID() < 0xFF000000 ? source->GetFile(0) : nullptr;
        std::vector<std::pair<RE::BGSHeadPart*, std::string>> swaps;
        if (file) {
            const auto faceGen = std::format("Meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(),
                source->GetLocalFormID());
            using M = RE::BGSHeadPart::MorphIndices;
            std::vector<RE::BGSHeadPart*> hairParts;
            for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                auto part = base->headParts[i];
                // hair parts + their extras; also an extra part the record lists itself (Nyr's hair line)
                if (part && (part->type == RE::BGSHeadPart::HeadPartType::kHair || part->IsExtraPart())) {
                    hairParts.push_back(part);
                    for (auto extra : part->extraParts) {
                        if (extra) {
                            hairParts.push_back(extra);
                        }
                    }
                }
            }
            if (const auto own = OwnPartsOf(base)) {  // its own hair, also while another one is on: it can be picked again
                for (auto part : *own) {
                    if (part && part->type == RE::BGSHeadPart::HeadPartType::kHair) {
                        hairParts.push_back(part);
                        std::ranges::copy_if(part->extraParts, std::back_inserter(hairParts), [](auto* a_e) { return a_e != nullptr; });
                    }
                }
            }
            std::set<RE::BGSHeadPart*> seen;  // a part listed twice (record + extra) swaps once
            // Done again when its hair parts changed (0.5.69 kept the first result for the whole game run)
            std::vector<RE::BGSHeadPart*> sig(hairParts.begin(), hairParts.end());
            std::ranges::sort(sig);
            sig.erase(std::unique(sig.begin(), sig.end()), sig.end());
            {
                std::lock_guard lock(g_hairSwapLock);
                if (auto it = g_hairDone.find(base); it != g_hairDone.end() && it->second == sig) {
                    return;
                }
                g_hairDone[base] = sig;
            }
            std::string checked;
            for (auto part : hairParts) {
                if (part->type != RE::BGSHeadPart::HeadPartType::kHair && FittedPart(part)) {
                    continue;  // lashes: with the face parts below
                }
                if (!seen.insert(part).second) {
                    continue;
                }
                MakePartMesh(part);  // read below
                const auto  plugin = PluginMesh(part);
                const char* model = plugin.c_str();
                const char* id = part->GetFormEditorID();
                auto        partFile = part->GetFile(0);
                if (!*model || !id || !*id || !partFile) {
                    continue;
                }
                bool morphs = false;  // a part with face slider tris needs its own mesh (vertex order)
                for (auto slot : { M::kRaceMorph, M::kChargenMorph }) {
                    const char* tri = part->morphs[slot].GetModel();
                    morphs = morphs || (tri && *tri);
                }
                const auto baked = morphs ? 0u : BakedShapeVertices(faceGen, id);
                const auto own = baked ? MeshVertices(model, true) : 0u;
                checked += std::format(" {} (mesh {}, baked {})", id, morphs ? std::string("face slider tri - kept") : std::to_string(own),
                    baked);
                if (!baked || own == baked) {
                    continue;  // not in its baked nif / its own mesh (same vertex count)
                }
                if (own == 0 && ShapeKind(faceGen, id) != 2) {
                    continue;  // its own mesh has several shapes (hair with physics): stays
                }
                std::string name;
                for (const char c : std::string(id)) {
                    name += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? c : '_';
                }
                const auto rel = std::format("ShowRaceMenuNPC\\Extracted\\{}\\{:08X}_{}.nif", file->GetFilename(), source->GetLocalFormID(), name);
                const auto out = std::filesystem::path("Data/meshes") /
                                 PathOf(std::format("ShowRaceMenuNPC/Extracted/{}/{:08X}_{}.nif", file->GetFilename(), source->GetLocalFormID(), name));
                if (!ExtractedShape(faceGen, id, out)) {
                    logger::warn("RealMenu: {} - hair part {}: its baked FaceGen shape could not be saved - runtime heads use '{}'",
                        a_npc->GetDisplayFullName(), id, model);
                    continue;
                }
                if (!GameCanLoadMesh(rel)) {
                    logger::warn("{}: its hair shows right after you restart the game (ShowRaceMenu NPC made a new mesh file for it, "
                                 "and Skyrim only picks up new mesh files when it starts)", a_npc->GetDisplayFullName());
                    continue;
                }
                logger::info("RealMenu: {} - hair part {}: its mesh '{}' ({} vertices) is not its baked FaceGen hair ({} vertices) - "
                             "runtime head builds of it use {}",
                    a_npc->GetDisplayFullName(), id, model, own, baked, rel);
                swaps.emplace_back(part, rel);
            }
            logger::info("RealMenu: {} - hair parts vs its baked FaceGen nif {}:{}", a_npc->GetDisplayFullName(), faceGen,
                checked.empty() ? std::string(" none") : checked);
            // A part whose own mesh is a static BSTriShape (e.g. Anima Nera's femalehead.nif) can't morph on a runtime
            // head = a plain face. Its baked FaceGen shape (dynamic, face shape built in) becomes its mesh for this
            // NPC's runtime builds; its morph tris stay on (expressions). The build morphs it by its face sliders once
            // more; the FaceGen-shape sculpt (ShapeAfterRuntimeBuild) takes that back out.
            std::vector<RE::BGSHeadPart*> all;
            for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                if (auto part = base->headParts[i]) {
                    all.push_back(part);
                    for (auto extra : part->extraParts) {
                        if (extra) {
                            all.push_back(extra);
                        }
                    }
                }
            }
            if (const auto own = FittedFaceOn(base) ? OwnPartsOf(base) : nullptr) {  // its own eyes + lashes, also while others are on
                for (auto part : *own) {
                    if (part && part->type == RE::BGSHeadPart::HeadPartType::kEyebrows && FittedPart(part)) {
                        all.push_back(part);  // picked ones go where these are (FitBrows)
                    }
                    if (part && part->type == RE::BGSHeadPart::HeadPartType::kMisc && !part->IsExtraPart() && FittedPart(part)) {
                        all.push_back(part);  // its mouth, also while the race's is on the record
                    }
                    if (part && part->type == RE::BGSHeadPart::HeadPartType::kEyes && FittedPart(part)) {
                        all.push_back(part);
                        all.insert(all.end(), part->extraParts.begin(), part->extraParts.end());
                    }
                }
            }
            // A fitted part (FittedPart) gets its own baked shape too: the mesh it has now is another NPC's or none that fits
            // (the orc mouth: a vanilla mesh of 348 vertices with morphs for 8566). Only if its morphs fit the baked shape.
            MeshLookup tris;
            for (auto part : all) {
                MakePartMesh(part);
                const char* model = part->GetModel();
                const char* id = part->GetFormEditorID();
                if (!model || !*model || !id || !*id || !seen.insert(part).second || ShapeKind(faceGen, id) != 2) {
                    continue;
                }
                const auto fitted = FittedPart(part) ? tris.PartVertices(part) : 0u;
                const bool own = fitted && fitted == BakedShapeVertices(faceGen, id);
                if (FittedPart(part)) {
                    logger::info("RealMenu: {} - fitted part {}: mesh '{}' {} vertices, morphs {}, baked {} - {}", a_npc->GetDisplayFullName(), id, model,
                        MeshVertices(model, true), fitted, BakedShapeVertices(faceGen, id), own ? "its baked shape is used" : "left as it is");
                }
                if (!own && ShapeKind(model, "") != 1) {
                    continue;
                }
                std::string name;
                for (const char c : std::string(id)) {
                    name += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? c : '_';
                }
                const auto rel = std::format("ShowRaceMenuNPC\\Extracted\\{}\\{:08X}_{}.nif", file->GetFilename(), source->GetLocalFormID(), name);
                const auto out = std::filesystem::path("Data/meshes") /
                                 PathOf(std::format("ShowRaceMenuNPC/Extracted/{}/{:08X}_{}.nif", file->GetFilename(), source->GetLocalFormID(), name));
                if (!ExtractedShape(faceGen, id, out)) {
                    logger::warn("RealMenu: {} - part {}: its mesh can't change shape and its baked face shape could not be saved - "
                                 "after Done its face may look plain", a_npc->GetDisplayFullName(), id);
                    continue;
                }
                if (!GameCanLoadMesh(rel)) {
                    logger::warn("{}: its face shape shows right after you restart the game (ShowRaceMenu NPC made a new mesh file for "
                                 "its head, and Skyrim only picks up new mesh files when it starts)", a_npc->GetDisplayFullName());
                    continue;
                }
                logger::info("RealMenu: {} - part {}: its mesh '{}' {} - runtime head builds use its baked "
                             "FaceGen shape {}", a_npc->GetDisplayFullName(), id, model, own ? "is not made for it" : "can't change shape (static)", rel);
                swaps.emplace_back(part, rel);
            }
        }
        std::lock_guard lock(g_hairSwapLock);
        for (const auto& [part, model] : swaps) {
            g_hairSwapParts.insert(part);
        }
        g_hairSwaps[base] = std::move(swaps);
    }

    // The mesh files of this mod were deleted (Clean Everything): what was known of them is forgotten, so they are made again when
    // they are needed in this run. Any thread.
    void ForgetMeshFiles()
    {
        ++g_madeFilesRound;
        {
            std::lock_guard lock(g_meshLock);
            g_canLoadMesh.clear();
            for (const auto& mesh : g_partMeshes | std::views::values) {
                if (mesh->state.load() == PartMesh::kReady) {
                    mesh->state = PartMesh::kWaits;
                }
            }
        }
        {
            std::lock_guard lock(g_spareLock);
            g_spareOf.clear();
        }
        std::lock_guard lock(g_hairSwapLock);
        g_hairDone.clear();
        g_hairSwaps.clear();
    }

    // Swaps a preset brought to an NPC (the head parts of the NPC it was saved from), under g_hairSwapLock.
    std::unordered_map<RE::TESNPC*, PartMeshes> g_presetMeshes;

    void ForgetPresetMeshes()
    {
        std::lock_guard lock(g_hairSwapLock);
        g_presetMeshes.clear();
    }

    PartMeshes PresetMeshes(RE::TESNPC* a_npc)
    {
        std::lock_guard lock(g_hairSwapLock);
        const auto      it = g_presetMeshes.find(a_npc);
        return it != g_presetMeshes.end() ? it->second : PartMeshes{};
    }

    // a_meshes instead of the ones it got before. True if that changes its next runtime head build.
    bool SetPresetMeshes(RE::TESNPC* a_npc, PartMeshes a_meshes, std::string_view a_why)
    {
        if (!a_npc) {
            return false;
        }
        std::string names;
        {
            std::lock_guard lock(g_hairSwapLock);
            const auto      it = g_presetMeshes.find(a_npc);
            if (it == g_presetMeshes.end() ? a_meshes.empty() : it->second == a_meshes) {
                return false;
            }
            for (const auto& [part, mesh] : a_meshes) {
                g_hairSwapParts.insert(part);
                names += std::format(" {}", part->GetFormEditorID() ? part->GetFormEditorID() : "?");
            }
            if (a_meshes.empty()) {
                g_presetMeshes.erase(it);
            } else {
                g_presetMeshes[a_npc] = std::move(a_meshes);
            }
        }
        logger::info("RealMenu: {} [{:08X}] - head part meshes of a preset:{} ({})", a_npc->GetName() ? a_npc->GetName() : "?", a_npc->GetFormID(),
            names.empty() ? " none" : names, a_why);
        return true;
    }

    // The swaps a_npc's head uses now, its own and a preset's: parts in its head (extra parts too).
    PartMeshes HeadMeshes(RE::TESNPC* a_npc)
    {
        bool       wait = false;
        const bool fitted = FittedFaceOn(a_npc);
        PartMeshes out;
        for (auto& swap : HairSwapsFor(a_npc, wait)) {
            // with any eyes / brows, also while the record does not list them: the picked ones go where these are
            if (fitted && (swap.first == g_fittedLashes || (FittedPart(swap.first) && swap.first->type == RE::BGSHeadPart::HeadPartType::kEyebrows))) {
                out.push_back(std::move(swap));
                continue;
            }
            for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                auto part = a_npc->headParts[i];
                if (part && (part == swap.first || std::ranges::find(part->extraParts, swap.first) != part->extraParts.end())) {
                    out.push_back(std::move(swap));
                    break;
                }
            }
        }
        return out;
    }

    void MeshesInto(nlohmann::ordered_json& a_root, const PartMeshes& a_meshes)
    {
        auto list = nlohmann::ordered_json::array();
        for (const auto& [part, mesh] : a_meshes) {
            const char* name = part->GetFormEditorID();
            if (const auto key = FormKey(part); !key.empty() && name && *name) {
                list.push_back({ { "part", key }, { "name", name }, { "mesh", mesh } });
            }
        }
        if (list.empty()) {
            a_root.erase(kPartMeshes);
        } else {
            a_root[kPartMeshes] = std::move(list);
        }
    }

    // The meshes of a preset / look file. One that is not there (another PC, Clean Everything) is taken out of its NPC's baked
    // FaceGen head again - "ShowRaceMenuNPC\Extracted\<plugin>\<8 hex local id>_<part>.nif".
    PartMeshes MeshesFrom(const nlohmann::ordered_json& a_look)
    {
        PartMeshes out;
        if (!a_look.is_object() || !a_look.contains(kPartMeshes) || !a_look[kPartMeshes].is_array()) {
            return out;
        }
        constexpr std::string_view kFolder = "ShowRaceMenuNPC\\Extracted\\";
        for (const auto& e : a_look[kPartMeshes]) {
            if (!e.is_object() || !e.contains("part") || !e["part"].is_string() || !e.contains("mesh") || !e["mesh"].is_string()) {
                continue;
            }
            const auto mesh = e["mesh"].get<std::string>();
            const auto name = e.value("name", std::string());
            auto       part = FormOfKey<RE::BGSHeadPart>(e["part"].get<std::string>());
            if (!part || !mesh.starts_with(kFolder) || mesh.find("..") != std::string::npos) {
                logger::info("RealMenu: head part mesh {} of {} not used ({})", mesh, name, part ? "not a file of this mod" : "its plugin is not installed");
                continue;
            }
            const auto rest = mesh.substr(kFolder.size());
            const auto cut = rest.find('\\');
            auto       file = mesh;
            std::ranges::replace(file, '\\', '/');
            const auto path = std::filesystem::path("Data/meshes") / PathOf(file);
            if (cut != std::string::npos && rest.size() > cut + 9 && !name.empty() &&
                CodeIs(kNiStreamCtor, kNiStreamCtorBytes) && CodeIs(kNiStreamInsert, kNiStreamInsertBytes)) {
                ExtractedShape(std::format("Meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{}.nif", rest.substr(0, cut), rest.substr(cut + 1, 8)),
                    name, path);
            }
            if (!GameCanLoadMesh(mesh)) {
                logger::warn("{}: this part of the preset's face shows after you restart the game (ShowRaceMenu NPC made a new mesh file for it, "
                             "and Skyrim only picks up new mesh files when it starts)", name);
                continue;
            }
            out.emplace_back(part, mesh);
        }
        return out;
    }

    // a_npc's swaps (any thread) and whether its build must wait for other swapping builds (it uses a swapped part).
    std::vector<std::pair<RE::BGSHeadPart*, std::string>> HairSwapsFor(RE::TESNPC* a_npc, bool& a_lock)
    {
        std::lock_guard lock(g_hairSwapLock);
        a_lock = false;
        if (g_hairSwapParts.empty() || !a_npc || !a_npc->headParts) {
            return {};
        }
        for (std::int8_t i = 0; i < a_npc->numHeadParts && !a_lock; ++i) {
            if (auto part = a_npc->headParts[i]) {
                a_lock = g_hairSwapParts.contains(part) || std::ranges::any_of(part->extraParts, [](auto* e) { return g_hairSwapParts.contains(e); });
            }
        }
        PartMeshes out;
        if (const auto it = g_presetMeshes.find(a_npc); it != g_presetMeshes.end()) {
            out = it->second;
        }
        if (const auto it = g_hairSwaps.find(a_npc); it != g_hairSwaps.end()) {
            for (const auto& own : it->second) {
                if (std::ranges::none_of(out, [&](const auto& a_o) { return a_o.first == own.first; })) {
                    out.push_back(own);
                }
            }
        }
        if (a_npc->GetFormID() == 0x7) {
            for (const auto& mesh : g_playerMeshes) {
                if (std::ranges::none_of(out, [&](const auto& a_o) { return a_o.first == mesh.first; })) {
                    out.push_back(mesh);
                }
            }
        }
        return out;
    }

    void FindPlayerMeshes()
    {
        const std::filesystem::path                       root = std::filesystem::path("Data") / "meshes" / "ShowRaceMenuNPC" / "Extracted";
        std::unordered_map<std::string, std::string>      files;  // part name as in the file name -> mesh path
        std::error_code                                   ec;
        for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            const auto name = PathText(it->path().stem());
            // "<8 hex local id>_<part>.nif"
            if (it->is_regular_file(ec) && name.size() > 9 && name[8] == '_' && name.find_first_not_of("0123456789ABCDEFabcdef") >= 8) {
                files.try_emplace(name.substr(9), std::format("ShowRaceMenuNPC\\Extracted\\{}\\{}.nif", PathText(it->path().parent_path().filename()), name));
            }
        }
        auto dh = RE::TESDataHandler::GetSingleton();
        if (files.empty() || !dh) {
            return;
        }
        PartMeshes  found;
        std::string names;
        for (auto part : dh->GetFormArray<RE::BGSHeadPart>()) {
            const char* id = part ? part->GetFormEditorID() : nullptr;
            const char* model = part ? part->GetModel() : nullptr;
            if (!id || !*id || !model || !*model) {
                continue;
            }
            std::string name;
            for (const char c : std::string(id)) {
                name += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? c : '_';
            }
            if (const auto it = files.find(name); it != files.end() && ShapeKind(model, "") == 1 && GameCanLoadMesh(it->second)) {
                found.emplace_back(part, it->second);
                names += std::format(" {}", id);
            }
        }
        if (found.empty()) {
            return;
        }
        std::lock_guard lock(g_hairSwapLock);
        for (const auto& mesh : found) {
            g_hairSwapParts.insert(mesh.first);
        }
        g_playerMeshes = std::move(found);
        logger::info("RealMenu: head parts that can't change shape, with an extracted mesh for the player's head too:{}", names);
    }
}
