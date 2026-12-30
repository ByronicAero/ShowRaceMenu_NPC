// PartMeshes - head parts whose mesh is missing or has no slider files: found, extracted, made, and shown to the game.

#include "Internal.h"

namespace RealMenu
{
    // The bytes at a 1.6.1170 RVA (mapped to this build) are a_hex (no other mod hooked / another build).
    bool CodeIs(std::uintptr_t a_rva, std::string_view a_hex)
    {
        const auto addr = Addr::Game(a_rva);
        a_hex = Addr::Expect(a_rva, a_hex);  // the 1.5.97 bytes on SE
        for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
            const auto want = static_cast<std::uint8_t>(std::stoi(std::string(a_hex.substr(i, 2)), nullptr, 16));
            if (reinterpret_cast<const std::uint8_t*>(addr)[i / 2] != want) {
                return false;
            }
        }
        return true;
    }

    RE::NiStream* NewStream(StreamMem& a_mem)
    {
        reinterpret_cast<void (*)(void*)>(Addr::Game(kNiStreamCtor))(a_mem.mem);
        return reinterpret_cast<RE::NiStream*>(a_mem.mem);
    }

    void FreeStream(RE::NiStream* a_stream)
    {
        auto vtbl = *reinterpret_cast<void***>(a_stream);
        reinterpret_cast<void (*)(RE::NiStream*, std::uint32_t)>(vtbl[0])(a_stream, 0);
    }

    // The shape a_shape of the baked
    // FaceGen nif a_faceGen ("Meshes\..." - loose or archive) is saved on its own as a head part nif at a_out: a new root
    // with the shape and its skin bones (taken out of the loaded file, as skee's ExportHead builds its root). Any thread.
    std::recursive_mutex g_meshLock;  // mesh files being made / asked for: head parts also load on the game's loading threads

    // Bones stay under the bones they hang on (a hair's physics bones on the head), and such a hair keeps the physics file its head
    // names: without them its strands hung in the wrong place and did not move.
    constexpr const char* kExtractedRoot = "SRMNPC_Shape2";  // name of the root in files made this way; an older one is made again

    // a_change: called with the shape before it is saved.
    bool ExtractBakedShape(const std::string& a_faceGen, const std::string& a_shape, const std::filesystem::path& a_out,
        const std::function<void(RE::BSGeometry*)>& a_change)
    {
        std::lock_guard lock(g_meshLock);
        GameFile inFile(a_faceGen);
        auto& in = *inFile;
        if (!in.good()) {
            return false;
        }
        StreamMem loadMem;
        auto      load = NewStream(loadMem);
        bool      ok = false;
        if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
            auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get());
            auto found = root ? root->GetObjectByName(RE::BSFixedString(a_shape.c_str())) : nullptr;
            auto geo = found ? found->AsGeometry() : nullptr;
            if (geo) {
                if (a_change) {
                    a_change(geo);
                }
                RE::NiPointer<RE::NiNode>     out(RE::NiNode::Create(4));
                RE::NiPointer<RE::NiAVObject> keep(geo);
                out->name = RE::BSFixedString(kExtractedRoot);
                auto skin = geo->GetGeometryRuntimeData().skinInstance.get();
                const auto bones = skin && skin->skinData ? skin->skinData->bones : 0u;
                std::set<RE::NiAVObject*> moved, needed, tops;  // the skin's bones / with what they hang on / those right under the root
                bool                      physics = false;      // a bone the skeleton does not have
                for (std::uint32_t i = 0; skin && skin->bones && i < bones; ++i) {
                    auto bone = skin->bones[i];
                    if (!bone || bone == root || !moved.insert(bone).second) {
                        continue;
                    }
                    physics = physics || !std::string_view(bone->name.c_str() ? bone->name.c_str() : "").starts_with("NPC ");
                    RE::NiAVObject* top = bone;
                    needed.insert(top);
                    while (top->parent && top->parent != root) {
                        top = top->parent;
                        needed.insert(top);
                    }
                    tops.insert(top);
                }
                const std::function<void(RE::NiAVObject*)> prune = [&](RE::NiAVObject* a_bone) {
                    auto node = a_bone->AsNode();
                    if (!node) {
                        return;
                    }
                    std::vector<RE::NiPointer<RE::NiAVObject>> children;
                    for (auto& child : node->GetChildren()) {
                        if (child) {
                            children.push_back(child);
                        }
                    }
                    for (auto& child : children) {
                        if (needed.contains(child.get())) {
                            prune(child.get());
                        } else {
                            node->DetachChild(child.get());
                        }
                    }
                };
                for (auto top : tops) {
                    RE::NiPointer<RE::NiAVObject> hold(top);
                    if (top->parent) {
                        top->parent->DetachChild(top);
                    }
                    prune(top);
                    out->AttachChild(top, true);
                }
                if (auto data = physics ? root->GetExtraData("HDT Skinned Mesh Physics Object") : nullptr) {
                    out->AddExtraData(data);
                }
                if (geo->parent) {
                    geo->parent->DetachChild(geo);
                }
                out->AttachChild(geo, true);
                if (skin) {
                    skin->rootParent = out.get();
                }
                std::error_code ec;
                std::filesystem::create_directories(a_out.parent_path(), ec);
                StreamMem saveMem;
                auto      save = NewStream(saveMem);
                reinterpret_cast<void (*)(RE::NiStream*, RE::NiObject*)>(Addr::Game(kNiStreamInsert))(save, out.get());
                ok = save->Save3(PathText(a_out).c_str());
                // 0.5.26 (user crash 2026-12-09 19:52: Serana's head build 15 s later, BSLightingShaderProperty dtor on a
                // FaceGen material with a null vtable): the loaded file's shaders / materials go into the game's shared
                // material pool - freeing them here left the pool pointing at freed memory. Everything loaded or built
                // here is kept for the game run (only in a run that extracts: once per part file).
                static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;
                keepAlive.emplace_back(load->topObjects[0]);
                keepAlive.emplace_back(out.get());
                FreeStream(save);
                logger::info("RealMenu: shape '{}' of {} saved on its own as {} ({} bone(s)): {}", a_shape, a_faceGen, PathText(a_out), moved.size(),
                    ok ? "ok" : "FAILED");
            }
        }
        FreeStream(load);
        return ok && std::filesystem::exists(a_out);
    }

    // The shape a_shape of a_faceGen is at a_out: made when it is not there, or an older kind (kExtractedRoot). Any thread.
    bool ExtractedShape(const std::string& a_faceGen, const std::string& a_shape, const std::filesystem::path& a_out)
    {
        std::lock_guard lock(g_meshLock);
        std::error_code ec;
        const bool      there = std::filesystem::exists(a_out, ec);
        if (there) {
            std::ifstream in(a_out, std::ios::binary);
            std::string   head(16384, '\0');  // the names are at the start
            in.read(head.data(), static_cast<std::streamsize>(head.size()));
            head.resize(static_cast<std::size_t>(in.gcount()));
            if (head.find(kExtractedRoot) != std::string::npos) {
                return true;
            }
        }
        auto part = a_out;
        part += ".new";
        if (ExtractBakedShape(a_faceGen, a_shape, part)) {
            std::filesystem::rename(part, a_out, ec);
            if (!ec) {
                return true;
            }
            std::filesystem::remove(part, ec);
        }
        return there;  // the older one is better than none
    }

    // The vertices of a_tri. A skinned shape that is not dynamic (many hair mods) says 0 itself: they are in its skin partition.
    std::uint32_t VerticesWithSkin(RE::BSTriShape* a_tri)
    {
        if (const std::uint32_t own = a_tri->GetTrishapeRuntimeData().vertexCount) {
            return own;
        }
        const auto skin = a_tri->GetGeometryRuntimeData().skinInstance.get();
        return skin && skin->skinPartition ? skin->skinPartition->vertexCount : 0;
    }

    // The tri shapes under a_obj - how many, and the vertices of the first one (a_skin: VerticesWithSkin).
    void CountShapes(RE::NiAVObject* a_obj, int& a_shapes, std::uint32_t& a_first, bool a_skin)
    {
        if (!a_obj) {
            return;
        }
        if (auto tri = netimmerse_cast<RE::BSTriShape*>(a_obj)) {
            if (a_shapes++ == 0) {
                a_first = a_skin ? VerticesWithSkin(tri) : tri->GetTrishapeRuntimeData().vertexCount;
            }
            return;
        }
        if (auto node = a_obj->AsNode()) {
            for (auto& child : node->GetChildren()) {
                CountShapes(child.get(), a_shapes, a_first, a_skin);
            }
        }
    }

    // 0.5.42 (user video 2026-12-10 05-40-42, Bagrak: FemaleMouthOrc names the vanilla MouthOrcFemale.nif, 348 vertices, but
    // a COtR tri of 8566): the REAL vertex count of a mesh ("Meshes\..." or relative), read by loading it with the game's
    // NiStream (as ExtractBakedShape; what it loads is kept for the game run, 0.5.26). Main thread; 0 = can't be read.
    // a_skin: the ones in a skin partition count too (VerticesWithSkin).
    std::uint32_t MeshVertices(const std::string& a_path, bool a_skin)
    {
        static std::unordered_map<std::string, std::uint32_t> cache;  // lower-case path -> vertices
        if (a_path.empty()) {
            return 0;
        }
        const std::string path = Lower(a_path).starts_with("meshes\\") ? a_path : "Meshes\\" + a_path;
        const auto        key = Lower(path) + (a_skin ? "|skin" : "");
        if (auto it = cache.find(key); it != cache.end()) {
            return it->second;
        }
        std::uint32_t count = 0;
        if (CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
            GameFile inFile(path);
            auto& in = *inFile;
            if (in.good()) {
                StreamMem mem;
                auto      load = NewStream(mem);
                if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
                    // 0.5.46 (crash 2026-12-10 06:42:59: a Tullius hairline mesh has several shapes - its first one's 897 vertices
                    // are not its part's): a mesh with more than one shape counts as unknown (0)
                    int           shapes = 0;
                    std::uint32_t first = 0;
                    CountShapes(netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get()), shapes, first, a_skin);
                    count = shapes == 1 ? first : 0;
                    static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;
                    keepAlive.emplace_back(load->topObjects[0]);
                }
                FreeStream(load);
            }
        }
        cache.emplace(key, count);
        return count;
    }

    std::unordered_map<RE::BGSHeadPart*, std::unique_ptr<PartMesh>> g_partMeshes;  // filled once at data load, only read after it
    std::atomic<bool>                                               g_partMeshesReady{ false };
    constexpr const char* kPartFolder = "Data/meshes/ShowRaceMenuNPC/Parts";

    // a_part's entry, null for a part with a mesh of its own. Any thread.
    PartMesh* PartMeshOf(RE::BGSHeadPart* a_part)
    {
        if (!a_part || !g_partMeshesReady.load(std::memory_order_acquire)) {
            return nullptr;
        }
        const auto it = g_partMeshes.find(a_part);
        return it != g_partMeshes.end() ? it->second.get() : nullptr;
    }

    // The baked shape a_geo of a_part without the face sliders a_sliders: the game puts them on again when it builds the head.
    void WithoutSliders(RE::BGSHeadPart* a_part, RE::BSGeometry* a_geo, const std::vector<std::pair<std::string, float>>& a_sliders)
    {
        const char* path = a_part->morphs[RE::BGSHeadPart::MorphIndices::kChargenMorph].GetModel();
        const auto  dyn = a_geo ? a_geo->AsDynamicTriShape() : nullptr;
        const auto  verts = dyn ? static_cast<float*>(dyn->GetDynamicTrishapeRuntimeData().dynamicData) : nullptr;  // x, y, z, w each
        const auto  tri = verts && path && *path ? SliderTri(path) : std::nullopt;
        const auto  count = verts ? static_cast<std::size_t>(dyn->GetTrishapeRuntimeData().vertexCount) : 0;
        const auto& turn = a_geo->local.rotate;
        const bool  straight = turn.entry[0][0] > 0.999f && turn.entry[1][1] > 0.999f && turn.entry[2][2] > 0.999f && std::abs(a_geo->local.scale - 1.0f) < 0.001f;
        if (!tri || tri->head[0] != count || !straight) {
            logger::info("RealMenu: head part {} - its NPC's face sliders stay in its shape (morph file or place not as expected)", a_part->GetFormEditorID());
            return;
        }
        int used = 0;
        for (const auto& [name, value] : a_sliders) {
            const auto morph = std::ranges::find_if(tri->morphs, [&](const TriMorph& a_m) { return a_m.name == name; });
            if (morph == tri->morphs.end()) {
                continue;
            }
            ++used;
            for (std::size_t v = 0; v < count; ++v) {
                std::int16_t move[3];
                std::memcpy(move, morph->data.data() + v * 6, 6);
                for (std::size_t k = 0; k < 3; ++k) {
                    verts[v * 4 + k] -= value * morph->mult * static_cast<float>(move[k]);
                }
            }
        }
        logger::info("RealMenu: head part {} - {} face slider(s) of its NPC taken out of its shape", a_part->GetFormEditorID(), used);
    }

    // a_part is about to be loaded or read: its mesh file is made if it still waits for that. Any thread.
    void MakePartMesh(RE::BGSHeadPart* a_part)
    {
        auto mesh = PartMeshOf(a_part);
        if (!mesh || mesh->state.load() != PartMesh::kWaits) {
            return;
        }
        std::lock_guard lock(g_meshLock);
        if (mesh->state.load() != PartMesh::kWaits) {
            return;  // another thread made it
        }
        const auto start = std::chrono::steady_clock::now();
        auto       part = mesh->file;  // under another name first: a half written file never counts as made
        part += ".new";
        bool            ok = ExtractBakedShape(mesh->faceGen, a_part->GetFormEditorID(), part, [&](RE::BSGeometry* a_geo) {
            if (!mesh->sliders.empty()) {
                WithoutSliders(a_part, a_geo, mesh->sliders);
            }
        });
        std::error_code ec;
        if (ok) {
            std::filesystem::rename(part, mesh->file, ec);
            ok = !ec;
        }
        mesh->madeNow = ok;
        if (ok && GameCanLoadMesh(mesh->model)) {
            if (const auto path = LoadableMesh(mesh->model); path != mesh->model) {
                a_part->SetModel(path.c_str());
            }
        }
        mesh->state = ok ? PartMesh::kReady : PartMesh::kFailed;
        logger::info("RealMenu: head part {} [{:08X}] - its mesh is not installed: {} ({:.0f} ms)", a_part->GetFormEditorID(), a_part->GetFormID(),
            ok ? "made from " + mesh->faceGen : "its shape could not be taken out of " + mesh->faceGen + ", it does not show",
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }

    // The same for a_part and the parts that come with it (a hair's hair line).
    void MakePartMeshes(RE::BGSHeadPart* a_part)
    {
        if (!a_part) {
            return;
        }
        constexpr auto kSliders = RE::BGSHeadPart::MorphIndices::kChargenMorph;
        MakePartMesh(a_part);
        MakeCarriedTri(a_part->morphs[kSliders].GetModel());
        for (auto extra : a_part->extraParts) {
            MakePartMesh(extra);
            if (extra) {
                MakeCarriedTri(extra->morphs[kSliders].GetModel());
            }
        }
    }

    using PartsWhy = std::vector<std::pair<RE::BGSHeadPart*, std::string>>;  // head part + why it has no mesh

    // The old folders go (extracted parts are made again in the new one; the face tint copies are temporary).
    void RemoveOldMeshFolders()
    {
        for (const char* old : { "Data/meshes/SRMNPC", "Data/Textures/CharGen/Exported/SRMNPC" }) {
            std::error_code ec;
            if (std::filesystem::exists(old, ec)) {
                const auto gone = std::filesystem::remove_all(old, ec);
                logger::info("RealMenu: old folder {} removed ({} file(s) / folder(s){}) - now ShowRaceMenuNPC", old, gone,
                    ec ? ", " + ec.message() : std::string());
            }
        }
    }

    // Each part whose mesh is not installed gets the mesh of an installed part of its type with the same vertex count.
    // Parts with no donor go to a_toExtract. Returns how many were filled in.
    int FillFromDonors(MeshLookup& a_look, RE::BSTArray<RE::BGSHeadPart*>& a_parts, int& a_checked, int& a_missing, PartsWhy& a_toExtract)
    {
        auto& parts = a_parts;
        auto& checked = a_checked;
        auto& missing = a_missing;
        auto& toExtract = a_toExtract;
        int   fixed = 0;
        for (auto part : parts) {
            const char* model = part ? part->GetModel() : nullptr;
            if (!model || !*model) {
                continue;
            }
            ++checked;
            if (a_look.Installed(model)) {
                continue;
            }
            ++missing;
            const auto count = a_look.PartVertices(part);
            if (!count) {
                toExtract.emplace_back(part, std::format("{} ({}, no morph file)", part->GetFormEditorID(), model));
                continue;
            }
            // donor: same type, installed mesh, same vertex count; best: same mesh file name (femalehead.nif -> High Poly
            // Head's femaleHead.nif), same sex flags, same extra-part flag
            const auto       want = MeshLookup::FileName(model);
            const bool       female = part->flags.all(RE::BGSHeadPart::Flag::kFemale);
            const bool       male = part->flags.all(RE::BGSHeadPart::Flag::kMale);
            const bool       extra = part->IsExtraPart();
            RE::BGSHeadPart* best = nullptr;
            int              bestScore = -1;
            for (auto other : parts) {
                const char* path = other && other != part ? other->GetModel() : nullptr;
                if (!path || !*path || other->type.get() != part->type.get() || a_look.PartVertices(other) != count || !a_look.Installed(path)) {
                    continue;
                }
                // The donor's REAL mesh must have that count (its morph files may be for another mesh)
                if (const auto real = MeshVertices(path); real && real != count) {
                    continue;
                }
                int score = MeshLookup::FileName(path) == want ? 4 : 0;
                score += other->flags.all(RE::BGSHeadPart::Flag::kFemale) == female && other->flags.all(RE::BGSHeadPart::Flag::kMale) == male ? 2 : 0;
                score += other->IsExtraPart() == extra ? 1 : 0;
                if (score > bestScore) {
                    best = other;
                    bestScore = score;
                }
            }
            if (!best) {
                toExtract.emplace_back(part, std::format("{} ({}, no installed part of its type with {} vertices)", part->GetFormEditorID(), model, count));
                continue;
            }
            const std::string was = model;
            part->SetModel(best->GetModel());
            ++fixed;
            logger::info("RealMenu: head part {} [{:08X}] - its mesh '{}' is not installed - '{}' of {} [{:08X}] used ({} vertices, same "
                         "as its morph files)",
                part->GetFormEditorID(), part->GetFormID(), was, best->GetModel(), best->GetFormEditorID(), best->GetFormID(), count);
        }
        return fixed;
    }

    // a part with no donor gets its shape out of the baked FaceGen nif of an NPC that uses it (the nif has every head part
    // as its own shape, named after the part): Data\meshes\ShowRaceMenuNPC\Parts\<plugin>\<part>_<number>.nif. Not made here but when
    // the part is first loaded (MakePartMesh) - an NPC mod can bring hundreds of such parts, and most are never looked at.
    // The number stands for the baked head and its date: another head or an updated mod = another file (the game does not
    // take a changed file under a name it knows). Returns how many there are; parts still without a mesh go to a_unresolved,
    // the files in use to a_inUse.
    int ExtractFromBakedHeads(MeshLookup& a_look, RE::TESDataHandler* a_dh, const PartsWhy& a_toExtract, bool a_streamOk, PartsWhy& a_unresolved,
        std::set<std::filesystem::path>& a_inUse, int& a_ready)
    {
        auto        dh = a_dh;
        const auto& toExtract = a_toExtract;
        auto&       unresolved = a_unresolved;
        auto&       extractedInUse = a_inUse;
        int extracted = 0;
        if (!toExtract.empty() && a_streamOk) {
            std::unordered_map<RE::BGSHeadPart*, std::string> source;  // part -> a baked nif that has it
            // Part -> its NPC's face sliders, for lashes and the like that use the eyes' morph file. RaceMenu keeps a shape change per
            // morph file: with the sliders in the shape twice, taking them out once moved the eyes too
            std::unordered_map<RE::BGSHeadPart*, std::vector<std::pair<std::string, float>>> slidersOf;
            const auto triOf = [](RE::BGSHeadPart* a_part) {
                const char* tri = a_part ? a_part->morphs[RE::BGSHeadPart::MorphIndices::kChargenMorph].GetModel() : nullptr;
                return std::string(tri ? tri : "");
            };
            std::unordered_set<RE::BGSHeadPart*>              want;
            for (const auto& [part, why] : toExtract) {
                want.insert(part);
            }
            for (auto npc : dh->GetFormArray<RE::TESNPC>()) {
                auto file = npc && npc->headParts ? npc->GetFile(0) : nullptr;
                if (!file || source.size() == want.size()) {
                    continue;
                }
                std::string faceGen;
                auto        consider = [&](RE::BGSHeadPart* a_part) {
                    if (!a_part || !want.contains(a_part) || source.contains(a_part)) {
                        return;
                    }
                    if (faceGen.empty()) {
                        faceGen = std::format("Meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(),
                            npc->GetLocalFormID());
                        if (!a_look.Installed(faceGen.c_str())) {
                            faceGen = "-";
                        }
                    }
                    if (faceGen != "-") {
                        source.emplace(a_part, faceGen);
                        const auto tri = triOf(a_part);
                        const bool withEyes = !tri.empty() && npc->faceData && a_part->type.get() != RE::BGSHeadPart::HeadPartType::kEyes &&
                                              std::any_of(npc->headParts, npc->headParts + std::max<std::int8_t>(npc->numHeadParts, 0), [&](auto* a_p) {
                                                  return a_p && a_p->type.get() == RE::BGSHeadPart::HeadPartType::kEyes && _stricmp(triOf(a_p).c_str(), tri.c_str()) == 0;
                                              });
                        if (withEyes) {
                            std::array<float, 19>        sliders{};
                            std::array<std::uint32_t, 4> types{};
                            std::ranges::copy(npc->faceData->morphs, sliders.begin());
                            std::ranges::copy(npc->faceData->parts, types.begin());
                            slidersOf[a_part] = FaceSliders::Morphs(sliders, types);
                        }
                    }
                };
                for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
                    if (auto part = npc->headParts[i]) {
                        consider(part);
                        for (auto extra : part->extraParts) {
                            consider(extra);
                        }
                    }
                }
            }
            for (const auto& [part, why] : toExtract) {
                auto it = source.find(part);
                auto file = part->GetFile(0);
                if (it == source.end() || !file) {
                    unresolved.emplace_back(part, why + ", no baked FaceGen nif uses it");
                    continue;
                }
                std::string name;
                for (const char c : std::string(part->GetFormEditorID())) {
                    name += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? c : '_';
                }
                std::error_code ec;  // in an archive (BSA) the date can't be read: left out
                const auto      date = std::filesystem::last_write_time(std::filesystem::path("Data") / PathOf(it->second), ec);
                const auto      number = util::Fnv1a64(std::format("{}|{}|{}{}", Lower(it->second), part->GetFormEditorID(), ec ? 0 : date.time_since_epoch().count(),
                    std::string(slidersOf.contains(part) && !slidersOf[part].empty() ? "|sliders out" : "") +
                        (part->type.get() == RE::BGSHeadPart::HeadPartType::kHair ? "|bones kept" : "")));
                const auto      rel = std::format("{}\\{}_{:08x}.nif", file->GetFilename(), name, static_cast<std::uint32_t>(number));
                auto            mesh = std::make_unique<PartMesh>();
                mesh->faceGen = it->second;
                if (const auto s = slidersOf.find(part); s != slidersOf.end()) {
                    mesh->sliders = s->second;
                }
                mesh->model = "ShowRaceMenuNPC\\Parts\\" + rel;
                auto onDisk = rel;
                std::ranges::replace(onDisk, '\\', '/');
                mesh->file = std::filesystem::path(kPartFolder) / PathOf(onDisk);
                if (std::filesystem::exists(mesh->file, ec)) {
                    mesh->state = PartMesh::kReady;
                    ++a_ready;
                }
                part->SetModel(mesh->model.c_str());
                extractedInUse.insert(mesh->file.lexically_normal());
                g_partMeshes[part] = std::move(mesh);
                ++extracted;
            }
        } else if (!toExtract.empty()) {
            logger::warn("RealMenu: the game's nif stream code is not as expected - parts without a mesh are not taken out of baked FaceGen heads");
            unresolved = toExtract;
        }
        return extracted;
    }

    // Extracted files no part points to this run (its mod gone / the mesh now shipped /
    // the part not used by any baked head any more) are deleted; empty folders too. Not when the stream check failed
    // (nothing could be extracted - their parts are left as they were).
    // a_folder: the parts' files, or the Extracted folder (there only NPCs' own baked shapes are left, see below).
    void DeleteUnusedExtracted(const char* a_folder, const std::set<std::filesystem::path>& a_inUse)
    {
        const auto& extractedInUse = a_inUse;
        const std::filesystem::path root(a_folder);
        std::error_code             ec;
        int                         removed = 0;
        if (std::filesystem::exists(root, ec)) {
            std::vector<std::filesystem::path> stale;
            for (auto it = std::filesystem::recursive_directory_iterator(root, ec); !ec && it != std::filesystem::recursive_directory_iterator();
                 it.increment(ec)) {
                // "<8 hex>_<part>.nif" = an NPC's baked shape used in its runtime head builds (PrepareBakedHair): kept, the
                // game only loads loose files that were there when it started
                const auto stem = PathText(it->path().stem());
                const bool swapFile = stem.size() > 9 && stem[8] == '_' &&
                                      std::all_of(stem.begin(), stem.begin() + 8, [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
                if (it->is_regular_file(ec) && !swapFile && !extractedInUse.contains(it->path().lexically_normal())) {
                    stale.push_back(it->path());
                }
            }
            for (const auto& file : stale) {
                std::error_code rec;
                removed += std::filesystem::remove(file, rec) ? 1 : 0;
            }
            std::vector<std::filesystem::path> dirs;
            for (auto it = std::filesystem::recursive_directory_iterator(root, ec); !ec && it != std::filesystem::recursive_directory_iterator();
                 it.increment(ec)) {
                if (it->is_directory(ec)) {
                    dirs.push_back(it->path());
                }
            }
            std::ranges::sort(dirs, [](const auto& a, const auto& b) { return PathText(a).size() > PathText(b).size(); });  // deepest first
            for (const auto& dir : dirs) {
                std::error_code dec;
                if (std::filesystem::is_empty(dir, dec) && !dec) {
                    std::filesystem::remove(dir, dec);
                }
            }
            if (removed) {
                logger::info("RealMenu: {} - {} mesh file(s) not needed any more deleted", a_folder, removed);
            }
        }
    }

    // Last resort for a face,
    // eyes or brows part (a hair / beard / accessory from another mesh would look wrong, those stay as they are): the
    // installed part of its type with the closest vertex count (same sex flags + file name break ties), and that part's
    // morph files too - a .tri only fits the mesh it was made for, so the sliders work on the borrowed mesh instead of
    // breaking it. The face then shows; its exact shape is the borrowed part's.
    // Parts still without a mesh go to a_left. Returns how many borrowed one.
    int BorrowClosestParts(MeshLookup& a_look, RE::BSTArray<RE::BGSHeadPart*>& a_parts, const PartsWhy& a_unresolved, std::vector<std::string>& a_left)
    {
        auto&       parts = a_parts;
        const auto& unresolved = a_unresolved;
        auto&       left = a_left;
        int closest = 0;
        for (const auto& [part, why] : unresolved) {
            const auto type = part->type.get();
            if (type != RE::BGSHeadPart::HeadPartType::kFace && type != RE::BGSHeadPart::HeadPartType::kEyes &&
                type != RE::BGSHeadPart::HeadPartType::kEyebrows) {
                left.push_back(why);
                continue;
            }
            const auto       count = a_look.PartVertices(part);
            if (!count) {
                left.push_back(why);  // no morph file = vertex count unknown: "closest" would be a random pick (Erin's runtime brows)
                continue;
            }
            const auto       want = MeshLookup::FileName(part->GetModel());
            const bool       female = part->flags.all(RE::BGSHeadPart::Flag::kFemale);
            const bool       male = part->flags.all(RE::BGSHeadPart::Flag::kMale);
            RE::BGSHeadPart* best = nullptr;
            std::int64_t     bestDiff = 0;
            int              bestScore = -1;
            std::uint32_t    bestCount = 0;
            for (auto other : parts) {
                const char* path = other && other != part ? other->GetModel() : nullptr;
                if (!path || !*path || other->type.get() != type || other->IsExtraPart() != part->IsExtraPart() || !a_look.Installed(path)) {
                    continue;
                }
                const auto n = a_look.PartVertices(other);
                if (!n) {
                    continue;  // only a donor whose morph files are there (they come with it)
                }
                const std::int64_t diff = std::llabs(static_cast<std::int64_t>(n) - static_cast<std::int64_t>(count));
                int score = MeshLookup::FileName(path) == want ? 2 : 0;
                score += other->flags.all(RE::BGSHeadPart::Flag::kFemale) == female && other->flags.all(RE::BGSHeadPart::Flag::kMale) == male ? 4 : 0;
                if (!best || diff < bestDiff || (diff == bestDiff && score > bestScore)) {
                    best = other;
                    bestDiff = diff;
                    bestScore = score;
                    bestCount = n;
                }
            }
            if (!best) {
                left.push_back(why + ", no installed part of its type to borrow");
                continue;
            }
            const std::string was = part->GetModel();
            part->SetModel(best->GetModel());
            using M2 = RE::BGSHeadPart::MorphIndices;
            for (auto slot : { M2::kDefaultMorph, M2::kRaceMorph, M2::kChargenMorph }) {
                part->morphs[slot].SetModel(best->morphs[slot].GetModel());
            }
            ++closest;
            logger::info("RealMenu: head part {} [{:08X}] - its mesh '{}' is not installed, no exact match and no baked FaceGen nif - the "
                         "closest installed part {} [{:08X}] used with its own morph files ({} vertices, wanted {}) - its shape is that part's",
                part->GetFormEditorID(), part->GetFormID(), was, best->GetFormEditorID(), best->GetFormID(), bestCount, count);
        }
        return closest;
    }

    void PrepareHeadPart(RE::BGSHeadPart* a_part) { MakePartMeshes(a_part); }

    // Head parts whose mesh is not installed: a donor mesh of the same vertex count, else the part's shape out of a baked
    // FaceGen head, else (face / eyes / brows) the closest installed part with its morph files.
    void FillMissingMeshes()
    {
        auto dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            return;
        }
        RemoveOldMeshFolders();
        const auto               start = std::chrono::steady_clock::now();
        MeshLookup               look;
        auto&                    parts = dh->GetFormArray<RE::BGSHeadPart>();
        int                      checked = 0, missing = 0;
        std::vector<std::string> left;       // one summary line, not a warning each (134 in the user's list: Erin, hair packs)
        PartsWhy                 toExtract;  // no donor - try its NPC's baked FaceGen nif
        const int                fixed = FillFromDonors(look, parts, checked, missing, toExtract);
        PartsWhy                        unresolved;      // no donor, nothing to extract
        std::set<std::filesystem::path> extractedInUse;  // the files a part points to this run
        const bool streamOk = CodeIs(kNiStreamCtor, kNiStreamCtorBytes) && CodeIs(kNiStreamInsert, kNiStreamInsertBytes);
        int        ready = 0;
        const int  extracted = ExtractFromBakedHeads(look, dh, toExtract, streamOk, unresolved, extractedInUse, ready);
        g_partMeshesReady.store(true, std::memory_order_release);
        if (streamOk) {  // not when the stream check failed (nothing extracted - their parts are left as they were)
            DeleteUnusedExtracted(kPartFolder, extractedInUse);
            DeleteUnusedExtracted("Data/meshes/ShowRaceMenuNPC/Extracted", {});  // older versions made every part's file here
        }
        const int closest = BorrowClosestParts(look, parts, unresolved, left);
        logger::info("RealMenu: missing head part meshes - {} of {} filled in from installed parts of the same vertex count, {} made from "
                     "baked FaceGen heads when they are used ({} files there already), {} from the closest installed part ({} parts checked, {:.0f} ms)",
            fixed, missing, extracted, ready, closest, checked,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        if (!left.empty()) {
            // most are parts nothing uses (a mod's leftovers / an optional pack not installed); a used one shows no mesh
            // when that NPC's head is rebuilt (RaceMenu)
            std::string names;
            for (std::size_t i = 0; i < left.size() && i < 10; ++i) {
                names += (i ? "; " : "") + left[i];
            }
            logger::info("RealMenu: {} head part(s) with no mesh installed left as they are (nothing to fill in from): {}{}", left.size(),
                names, left.size() > 10 ? std::format("; ... {} more", left.size() - 10) : "");
        }
    }

    // Spare mesh files: Skyrim lists the loose files when it starts and never finds a nif saved later in that run. These are there
    // from the start (ReserveMeshFiles, empty); a mesh made in this run is copied into the next one and loaded from it.
    std::mutex                                   g_spareLock;
    std::unordered_map<std::string, std::string> g_spareOf;  // mesh made in this run (lower case) -> its spare file

    // Spare file number a_i, relative to Meshes\.
    std::string SpareMesh(int a_i) { return std::format("ShowRaceMenuNPC\\Spare\\mesh{:02}.nif", a_i); }

    // The path the game loads a_model from in this run. Any thread.
    std::string LoadableMesh(const std::string& a_model)
    {
        std::lock_guard lock(g_spareLock);
        const auto      it = g_spareOf.find(Lower(a_model));
        return it != g_spareOf.end() ? it->second : a_model;
    }

    // The game's model loader finds a_model. Main thread.
    bool DemandMesh(const std::string& a_model)
    {
        RE::NiPointer<RE::NiNode>              node;
        const RE::BSModelDB::DBTraits::ArgsType args{};
        return RE::BSModelDB::Demand(a_model.c_str(), node, args) == RE::BSResource::ErrorCode::kNone && node;
    }

    // Skyrim's model loader opens only files it listed at the game start. This is its own way to add one (the last virtual function
    // of its model database, the same in 1.5.97, 1.6.1170 and 1.7.104: file ID + closed stream into the list, an earlier
    // "not there" answer forgotten; it locks both itself). Any thread. True = it was told; DemandMesh tells whether it worked.
    bool TellGameOfMesh(const std::string& a_model)
    {
        struct FileId  // the game's: checksums of the name, the ending and the folder
        {
            std::uint32_t name = 0, ending = 0, folder = 0;
        };
        using MakeId = void (*)(FileId*, const char*);
        using Add = std::uint32_t (*)(void*, const FileId&, const RE::BSTSmartPointer<RE::BSResource::Stream>&);
        static REL::Relocation<void**>         database{ RELOCATION_ID(514145, 400273) };
        static REL::Relocation<std::uintptr_t> functions{ RE::VTABLE_BSResource__EntryDB_BSModelDB__DBTraits_[0] };
        static REL::Relocation<MakeId>         makeId{ RELOCATION_ID(68635, 69979) };
        auto                                   db = *database;
        if (!db || *static_cast<std::uintptr_t*>(db) != functions.address()) {
            return false;
        }
        const auto path = "Meshes\\" + a_model;
        // The stream is counted by hand: since Skyrim 1.6 its use count is at +0x10, CommonLib's smart pointer changes +0x0C (1.5.97).
        // With it the stream was deleted here while the game's list still had it - a crash at its next use.
        RE::BSResource::Stream* stream = nullptr;
        {
            GameFile in(path);
            if (!(*in).good() || !(*in).stream) {
                return false;
            }
            stream = (*in).stream.get();
            const std::size_t at = REL::Module::get().version() < REL::Version(1, 6, 0, 0) ? 0x0C : 0x10;
            std::atomic_ref   uses{ *reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::byte*>(stream) + at) };
            uses += RE::BSResource::StreamBase::kRefCountBeg;  // kept for the whole run (a few bytes per new mesh file)
        }  // closed here
        static_assert(sizeof(RE::BSTSmartPointer<RE::BSResource::Stream>) == sizeof(stream));
        FileId id;
        makeId(&id, path.c_str());
        const auto add = reinterpret_cast<Add>((*static_cast<std::uintptr_t**>(db))[5]);
        return add(db, id, reinterpret_cast<const RE::BSTSmartPointer<RE::BSResource::Stream>&>(stream)) == 0;  // the game counts its own use
    }

    // A mesh this mod made in this run (a_model) copied into the next spare file. True if the game loads it there. Main thread.
    bool LoadThroughSpare(const std::string& a_model)
    {
        static int  next = 0;
        static bool refused = false;  // the game did not take one: no more tries in this run
        const auto  onDisk = [](std::string a_path) {
            std::ranges::replace(a_path, '\\', '/');
            return std::filesystem::path("Data/meshes") / PathOf(a_path);
        };
        std::error_code ec;
        if (refused || next >= kSpareMeshes || !(Lower(a_model).starts_with("showracemenunpc\\extracted\\") || Lower(a_model).starts_with("showracemenunpc\\parts\\")) ||
            !std::filesystem::exists(onDisk(a_model), ec)) {
            return false;
        }
        const auto spare = SpareMesh(next++);
        std::filesystem::create_directories(onDisk(spare).parent_path(), ec);
        if (!std::filesystem::copy_file(onDisk(a_model), onDisk(spare), std::filesystem::copy_options::overwrite_existing, ec)) {
            logger::warn("RealMenu: {} not copied to {} - {}", a_model, spare, ec.message());
            return false;
        }
        if (!DemandMesh(spare)) {
            refused = true;
            logger::info("RealMenu: Skyrim did not load {} from the spare file {} - it needs a restart", a_model, spare);
            return false;
        }
        logger::info("RealMenu: {} was made in this run - loaded from the spare file {} (no restart needed)", a_model, spare);
        std::lock_guard lock(g_spareLock);
        g_spareOf[Lower(a_model)] = spare;
        return true;
    }

    std::unordered_map<std::string, bool> g_canLoadMesh;  // GameCanLoadMesh's answers, under g_meshLock

    // True when the game can load a_model (relative to Meshes\), itself, once it was told of it, or through a spare file
    // (LoadableMesh). Any thread, cached.
    bool GameCanLoadMesh(const std::string& a_model)
    {
        std::lock_guard lock(g_meshLock);
        auto&           cache = g_canLoadMesh;
        const auto      key = Lower(a_model);
        if (auto it = cache.find(key); it != cache.end() && it->second) {
            return true;
        } else if (it == cache.end()) {
            it = cache.emplace(key, DemandMesh(a_model)).first;
            if (it->second) {
                return true;
            }
        }
        if (TellGameOfMesh(a_model) && DemandMesh(a_model)) {
            logger::info("RealMenu: {} was made in this run - the game was told of it (no restart needed)", a_model);
            return cache[key] = true;
        }
        return cache[key] = LoadThroughSpare(a_model);
    }

    // Any thread: a_part was just put on the session NPC. If its mesh file was made in this run and Skyrim can't load it
    // yet (a bald NPC), the user is told to restart the game - once per part.
    void WarnPartNeedsRestart(RE::BGSHeadPart* a_part)
    {
        if (const auto mesh = PartMeshOf(a_part); !mesh || !mesh->madeNow.load()) {
            return;
        }
        std::thread([a_part]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(2500));  // after RaceMenu's own 'Loaded preset' text
            SKSE::GetTaskInterface()->AddTask([a_part]() {
                static std::unordered_set<RE::BGSHeadPart*> told;  // main thread
                if (told.contains(a_part) || GameCanLoadMesh(a_part->GetModel())) {
                    return;
                }
                told.insert(a_part);
                logger::warn("{} can't show yet: restart the game once (ShowRaceMenu NPC made its mesh file in this run, and Skyrim "
                             "only picks up new mesh files when it starts)", a_part->GetFormEditorID());
                constexpr const char* text = "This hair / head part shows after you restart the game once";
                RE::DebugNotification(text);
                SKSE::GetTaskInterface()->AddUITask([]() { PresetStatus(text); });
            });
        }).detach();
    }
}
