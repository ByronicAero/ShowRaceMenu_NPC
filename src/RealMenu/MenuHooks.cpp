// MenuHooks - hooks in the race menu's own code: head part changes, face sliders, which parts are listed, the player's tint reset.

#include "Internal.h"

namespace RealMenu
{
    bool             g_morphCallsHooked = false;  // written once at kDataLoaded
    std::atomic<int> g_madeFilesRound{ 0 };  // counts how often this mod's files were deleted (ForgetMeshFiles)

    // One morph onto one shape (42E270). The game looks a head part's shape up by name only: the vanilla mouth's morphs (141 vertices)
    // moved 141 of the 8566 vertices of a mouth of the same name = torn teeth. A morph file made for another mesh is left out.
    struct MorphFitsShape
    {
        // False: a_path is a file of this mod and the game can't open it. The game does not check that and crashes. Any thread.
        static bool CanOpen(const char* a_path)
        {
            const auto key = Lower(a_path);
            if (key.find("showracemenunpc\\") == std::string::npos) {
                return true;
            }
            static std::mutex                           lock;
            static std::unordered_map<std::string, int> opened;  // path -> the round it could be opened in
            const auto                                  round = g_madeFilesRound.load();
            {
                std::lock_guard guard(lock);
                if (const auto it = opened.find(key); it != opened.end() && it->second == round) {
                    return true;
                }
            }
            MakeCarriedTri(a_path);  // deleted in this game run: a slider was moved with no head build before it
            GameFile inFile(key.starts_with("meshes\\") ? std::string(a_path) : std::format("Meshes\\{}", a_path));
            if (!(*inFile).good()) {
                static std::atomic<int> logged{ 0 };
                if (logged++ < 5) {
                    logger::warn("RealMenu: morphs '{}' can't be opened - left out, face sliders don't move this part until the game is started again", a_path);
                }
                return false;
            }
            std::lock_guard guard(lock);
            opened[key] = round;
            return true;
        }

        // Vertices of the morph file a_path (0: not there). Any thread.
        static std::uint32_t Vertices(const char* a_path)
        {
            static std::mutex                                     lock;
            static std::unordered_map<std::string, std::uint32_t> known;
            const auto                                            key = Lower(a_path);
            {
                std::lock_guard guard(lock);
                if (const auto it = known.find(key); it != known.end()) {
                    return it->second;
                }
            }
            std::uint32_t count = 0;
            GameFile      inFile(key.starts_with("meshes\\") ? std::string(a_path) : std::format("Meshes\\{}", a_path));
            auto&         in = *inFile;
            char          head[12]{};
            if (in.good() && in.read(head, 12) && std::memcmp(head, "FRTRI", 5) == 0) {
                std::memcpy(&count, head + 8, 4);
            }
            std::lock_guard guard(lock);
            return known.emplace(key, count).first->second;
        }

        // a_tri is made for the mesh of a_shape (or that can't be told).
        static bool Fits(RE::TESModelTri* a_tri, void** a_shape)
        {
            const char* path = a_tri ? a_tri->GetModel() : nullptr;
            const auto  shape = a_shape ? static_cast<const std::byte*>(*a_shape) : nullptr;
            const auto  has = shape ? *reinterpret_cast<const std::uint16_t*>(shape + 0x15A) : std::uint16_t{ 0 };
            if (path && *path && !CanOpen(path)) {
                return false;
            }
            if (!path || !*path || !has) {
                return true;
            }
            const auto made = Vertices(path);
            if (!made || made == has) {
                return true;
            }
            static std::atomic<int> logged{ 0 };
            if (logged++ < 5) {
                logger::info("RealMenu: morphs '{}' ({} vertices) left out on a shape of {} vertices", path, made, has);
            }
            return false;
        }
    };

    // One of the three calls of 42E270. Other mods (Accurate Penetration) change the start of the function itself, so the calls are
    // hooked; what a call goes to now (the game or another mod) stays behind ours.
    template <std::size_t N>
    struct MorphCall
    {
        static std::uint64_t Thunk(void* a_model, void* a_name, RE::TESModelTri* a_tri, void** a_shape, float a_weight, std::uint8_t a_flag)
        {
            if (const auto moved = OwnExpression(static_cast<const RE::BSFixedString*>(a_name), a_tri, a_shape, a_weight)) {
                return *moved;  // not RaceMenu's own way as well: the face would move twice
            }
            if (const auto moved = BorrowedMove(static_cast<const RE::BSFixedString*>(a_name), a_tri, a_shape, a_weight)) {
                return *moved;  // the game must not see such a part: its file need not be there
            }
            return MorphFitsShape::Fits(a_tri, a_shape) ? Original(a_model, a_name, a_tri, a_shape, a_weight, a_flag) : 0;
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // a_site: the call's address in this game version.
    template <std::size_t N>
    bool HookMorphCall(std::uintptr_t a_site)
    {
        const auto site = a_site;
        if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) {
            logger::warn("RealMenu: face morph call {} at {:X} not as expected (another mod hooks it?) - not checked", N, site - REL::Module::get().base());
            return false;
        }
        MorphCall<N>::Original = SKSE::GetTrampoline().write_call<5>(site, MorphCall<N>::Thunk);
        return true;
    }

    // The game keeps each head part mesh it loaded, with its expression file, for the whole game run. The morph calls load one that is
    // not there yet WITHOUT that file: an NPC with a mouth of its own under the vanilla one's name made the game do so for the vanilla
    // mouth, and every NPC with that mouth got one that did not follow its face. Such a mesh is loaded with the file here.
    struct PartWithExpressions
    {
        // The expression file of the head part with the mesh a_mesh (nullptr: none).
        static const char* ExpressionFile(const char* a_mesh)
        {
            const auto data = a_mesh && *a_mesh ? RE::TESDataHandler::GetSingleton() : nullptr;
            if (!data) {
                return nullptr;
            }
            for (auto part : data->GetFormArray<RE::BGSHeadPart>()) {
                const char* mesh = part ? part->GetModel() : nullptr;
                if (mesh && (mesh == a_mesh || _stricmp(mesh, a_mesh) == 0)) {
                    const char* file = part->morphs[RE::BGSHeadPart::MorphIndices::kDefaultMorph].GetModel();
                    if (file && *file) {
                        return file;
                    }
                }
            }
            return nullptr;
        }

        // a_out: the kept mesh (a smart pointer). a_load: load it when it is not there.
        static std::uint64_t Thunk(void* a_faceGen, const char* a_mesh, const char* a_expressions, void** a_out, bool a_load, bool a_flag)
        {
            if (a_load && !a_expressions && a_out) {
                const auto ret = Original(a_faceGen, a_mesh, nullptr, a_out, false, a_flag);
                if (*a_out && static_cast<void**>(*a_out)[2]) {
                    return ret;  // there already
                }
                a_expressions = ExpressionFile(a_mesh);
                static std::atomic<int> logged{ 0 };
                if (a_expressions && logged++ < 5) {
                    logger::info("RealMenu: head part mesh '{}' loaded with its expressions '{}' - the game leaves them out here", a_mesh, a_expressions);
                }
            }
            return Original(a_faceGen, a_mesh, a_expressions, a_out, a_load, a_flag);
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // The kept head part mesh a_mesh with the expression file a_expressions, loaded when it is not there yet; null: none, or one
    // that was kept without expressions. Main thread.
    RE::NiPointer<RE::BSFaceGenModel> KeptPartMesh(const std::string& a_mesh, const std::string& a_expressions)
    {
        RE::NiPointer<RE::BSFaceGenModel> model;
        const auto                        manager = RE::BSFaceGenManager::GetSingleton();
        if (manager && !a_mesh.empty() && !a_expressions.empty() && PartWithExpressions::Original.address()) {
            PartWithExpressions::Original(manager, a_mesh.c_str(), a_expressions.c_str(), reinterpret_cast<void**>(&model), true, false);
        }
        return model && model->modelMeshData && model->modelMeshData->triData ? model : nullptr;
    }

    // The load call sits the same distance before each face morph call on 1.6 / 1.7.104; 1.5.97 has one such call.
    void HookPartWithExpressions()
    {
        constexpr std::uintptr_t    kLoadBeforeMorph = 0x47;
        std::vector<std::uintptr_t> sites;
        if (Addr::IsSE()) {
            sites = { Addr::Here(0x3D242A) };
        } else {
            for (const auto call : { 0x42B781, 0x42CE94, 0x42D064 }) {
                sites.push_back(Addr::Game(call) - kLoadBeforeMorph);
            }
        }
        const auto target = [](std::uintptr_t a_site) {
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(a_site + 1), 4);
            return a_site + 5 + static_cast<std::intptr_t>(rel);
        };
        for (const auto site : sites) {
            if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 || target(site) != target(sites[0])) {
                logger::warn("RealMenu: head part load call {:X} not as expected (another mod hooks it?) - a mouth can stay stiff on some NPCs",
                    site - REL::Module::get().base());
                return;
            }
        }
        for (const auto site : sites) {
            PartWithExpressions::Original = SKSE::GetTrampoline().write_call<5>(site, PartWithExpressions::Thunk);
        }
        logger::info("RealMenu: head part meshes keep their expressions - {} calls hooked", sites.size());
    }

    void HookMorphFitsShape()
    {
        constexpr std::uintptr_t kMorphCalls[] = { 0x42B781, 0x42CE94, 0x42D064 };
        constexpr std::uintptr_t kMorphCallsSE[] = { 0x3D2473, 0x3D4606 };  // 1.5.97 RVAs: the last two go through one function there
        const bool               se = Addr::IsSE();
        const int                hooked = se ? HookMorphCall<0>(Addr::Here(kMorphCallsSE[0])) + HookMorphCall<1>(Addr::Here(kMorphCallsSE[1])) :
                                               HookMorphCall<0>(Addr::Game(kMorphCalls[0])) + HookMorphCall<1>(Addr::Game(kMorphCalls[1])) + HookMorphCall<2>(Addr::Game(kMorphCalls[2]));
        g_morphCallsHooked = hooked == (se ? 2 : 3);
        logger::info("RealMenu: face morphs checked at {} of {} calls - one made for another mesh is left out", hooked, se ? 2 : 3);
    }

    // A face slider's morph on her loaded face (0.4.64): the game's push runs (it morphs her face's base data),
    // then her face node is refreshed onto the mesh like the main loop does for the player - live, no rebuild.
    // 0.4.43-0.4.63 skipped the push and rebuilt her head instead (0.22 s freeze per step).
    struct FaceMorph
    {
        static void Thunk(void* a_manager, void* a_faceNode, RE::TESNPC* a_npc, void* a_names, float a_delta)
        {
            Original(a_manager, a_faceNode, a_npc, a_names, a_delta);
            if (!g_active) {
                return;
            }
            if (!a_faceNode) {
                RebuildLater("A face slider", true);  // no face node: the old way
                return;
            }
            FaceNodeUpdate(a_faceNode);
            static bool logged = false;
            if (!logged) {
                logged = true;
                logger::info("RealMenu: A face slider changed - shown live on its face (no rebuild, logged once)");
            }
            SkinLogSoon("1 s after a face slider");  // face paint follows / frozen after live slider morphs
            SyncFaceLater();
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // Hooks the face morph calls of the face slider apply and (0.4.286) of the preset slider apply - Eye Shape /
    // Nose Type / Mouth Shape (bytes checked: plain calls to 42B610).
    void HookFaceMorph()
    {
        for (const auto off : { kFaceMorphCall1, kFaceMorphCall2, kPresetMorphCall1, kPresetMorphCall2 }) {
            const auto   site = Addr::Game(off);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
                site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kFaceMorph)) {
                logger::warn("RealMenu: face slider morph call {:X} not as expected (another mod hooks it?) - not hooked", off);
                continue;
            }
            FaceMorph::Original = SKSE::GetTrampoline().write_call<5>(site, FaceMorph::Thunk);
        }
    }

    // 0.4.165 (double brows / eyes split in a session, gone at Done; Frida facenode_watch: her face node held the old
    // AND the new brow / eye mesh). The menu's head part apply 954EA0 takes the old part from the slider's old value
    // (+0x130); in a session that is FLT_MAX until the slider's first change (open-time apply skipped, 0.4.3), so
    // old = null and the 3D swap 4362B0 adds the new mesh without taking the old one off. Here: the part of the new
    // part's type she had before the change becomes the old part.
    // On 1.7 the unset old value is 0, not FLT_MAX,
    // so the menu passed list[0] (0000UBE_HairNoneFemale) as the old part, not null - the NPC's real hair + its extras
    // stayed. Now its own part of that type replaces any menu old part that is not it (on 1.6 / SE they are the same).
    struct PartApplyOld
    {
        static void Thunk(void* a_menu, std::uint32_t a_list, std::uint32_t a_slider, RE::BGSHeadPart** a_old, RE::BGSHeadPart** a_new)
        {
            auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            auto base = npc ? npc->GetActorBase() : nullptr;
            std::vector<RE::BGSHeadPart*> before;
            // Before the game's part: it fills a_new, and takes the old eyes' extra parts off / puts the new ones' on
            if (npc) {
                KeepLashes(npc.get());
                KeepFittedEye(npc.get());  // which kind of part it is shows only after the call
            }
            {
                const auto player = npc ? nullptr : RE::PlayerCharacter::GetSingleton();  // a fitted head from a preset
                KeepLashes(player);
                KeepPlayerOwnEye(player);
                LendLashesToAll(FittedFaceOn(npc ? base : player ? player->GetActorBase() : nullptr));  // not on another race's head
            }
            RepairHairParts(base, "head part change");  // the game takes the old hair's pieces off with its main part
            if (base && base->headParts) {
                before.assign(base->headParts, base->headParts + std::max<std::int8_t>(base->numHeadParts, 0));
            }
            Original(a_menu, a_list, a_slider, a_old, a_new);
            LashesPicked();
            if (a_new && *a_new && (npc || g_playerLook)) {
                WholeHair(npc ? base : RE::PlayerCharacter::GetSingleton()->GetActorBase(), *a_new);
            }
            if (!base || !a_old || !a_new || !*a_new) {
                return;
            }
            // A hair's extra hairline can be typed Hair too. The menu's old part stays when it is on the NPC - in its
            // record or on its 3D head (after a hair change the record can hold only the hairline, not the hair);
            // else the NPC's part of that type that is no other part's extra (then any part of that type).
            auto faceNode = npc->GetFaceNode();
            auto shown = [faceNode](RE::BGSHeadPart* a_part) {
                return faceNode && a_part && !a_part->formEditorID.empty() && faceNode->GetObjectByName(a_part->formEditorID) != nullptr;
            };
            if (*a_old && (std::ranges::find(before, *a_old) != before.end() || shown(*a_old))) {
                return;
            }
            const auto type = (*a_new)->type.get();
            auto       isExtra = [&before](RE::BGSHeadPart* a_part) {
                for (auto other : before) {
                    if (other && other != a_part && std::find(other->extraParts.begin(), other->extraParts.end(), a_part) != other->extraParts.end()) {
                        return true;
                    }
                }
                return false;
            };
            RE::BGSHeadPart* pick = nullptr;
            for (const bool mainOnly : { true, false }) {
                for (auto part : before) {
                    if (part && part != *a_new && part->type.get() == type && (!mainOnly || !isExtra(part))) {
                        pick = part;
                        break;
                    }
                }
                if (pick) {
                    break;
                }
            }
            // The record may hold only a hair's hairline - then the hair shown with it on the 3D head is the old part.
            if (pick && !isExtra(pick)) {
                for (auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                    if (part && part != pick && part != *a_new && part->type.get() == type &&
                        std::find(part->extraParts.begin(), part->extraParts.end(), pick) != part->extraParts.end() && shown(part)) {
                        pick = part;
                        break;
                    }
                }
            }
            if (pick) {
                const auto menuOld = *a_old;
                *a_old = pick;
                logger::info("RealMenu: head part change - old {} taken off its head with the new {} (the menu's old part: {})",
                    pick->GetFormEditorID(), (*a_new)->GetFormEditorID(), menuOld ? menuOld->GetFormEditorID() : "none");
            }
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // Skyrim SE 1.5.97's ChangeHeadPart handler (8B1C50) has 954EA0 inlined - no call to hook.
    // The same fix in two parts: its TESNPC::ChangeHeadPart call (8B1D38 -> 365BF0) notes the part of the new part's
    // type the NPC had before; its 3D swap call (8B1D8D -> 3DC3C0(actor, old, new), AE 4362B0) gets that part as the
    // old one when the menu has none. RVAs of 1.5.97 (Docs\se-1597-structure.md 3.3).
    constexpr std::uintptr_t kPartChangeCallSE = 0x8B1D38;
    constexpr std::uintptr_t kPartChangeSE = 0x365BF0;  // TESNPC::ChangeHeadPart (SKSE 2.0.20)
    constexpr std::uintptr_t kPartSwapCallSE = 0x8B1D8D;
    constexpr std::uintptr_t kPartSwapSE = 0x3DC3C0;
    RE::BGSHeadPart*         g_partOldSE = nullptr;  // main thread: set by PartChangeSE, used by the swap right after

    // SE: TESNPC::ChangeHeadPart from the menu - the session NPC's old part of the new part's type is noted.
    struct PartChangeSE
    {
        static void Thunk(RE::TESNPC* a_npc, RE::BGSHeadPart* a_new)
        {
            g_partOldSE = nullptr;
            auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            if (npc && npc->GetActorBase() == a_npc) {
                KeepLashes(npc.get());
                KeepFittedEye(npc.get());  // as PartApplyOld: before the old eyes and their lashes go
                RepairHairParts(a_npc, "head part change");
            } else if (!g_active && a_npc && a_npc->GetFormID() == 0x7) {
                KeepLashes(RE::PlayerCharacter::GetSingleton());
                KeepPlayerOwnEye(RE::PlayerCharacter::GetSingleton());
            }
            LendLashesToAll(FittedFaceOn(a_npc));
            if (npc && a_npc && a_new && npc->GetActorBase() == a_npc && a_npc->headParts) {
                const auto type = a_new->type.get();
                for (std::int8_t i = 0; i < a_npc->numHeadParts; ++i) {
                    if (auto part = a_npc->headParts[i]; part && part != a_new && part->type.get() == type) {
                        g_partOldSE = part;
                        break;
                    }
                }
            }
            Original(a_npc, a_new);
            LashesPicked();
            if ((npc && npc->GetActorBase() == a_npc) || (!g_active && g_playerLook && a_npc && a_npc->GetFormID() == 0x7)) {
                WholeHair(a_npc, a_new);
            }
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // SE: the menu's 3D head part swap - the noted part is taken off when the menu has no old part (as PartApplyOld).
    struct PartSwapSE
    {
        static void Thunk(RE::Actor* a_actor, RE::BGSHeadPart* a_old, RE::BGSHeadPart* a_new)
        {
            auto noted = std::exchange(g_partOldSE, nullptr);
            if (!a_old && a_new && noted && noted != a_new) {
                a_old = noted;
                logger::info("RealMenu: head part change - old {} taken off its head with the new {} (the menu had no old part)",
                    noted->GetFormEditorID(), a_new->GetFormEditorID());
            }
            Original(a_actor, a_old, a_new);
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // SE: both calls hooked if they are the plain calls expected (bytes checked).
    void HookPartApplySE()
    {
        auto plain = [](std::uintptr_t a_site, std::uintptr_t a_target) {
            const auto   site = Addr::Here(a_site);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            return *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 && site + 5 + static_cast<std::intptr_t>(rel) == Addr::Here(a_target);
        };
        if (!plain(kPartChangeCallSE, kPartChangeSE) || !plain(kPartSwapCallSE, kPartSwapSE)) {
            logger::warn("RealMenu: SE head part change calls not as expected (another mod hooks them?) - not hooked");
            return;
        }
        PartChangeSE::Original = SKSE::GetTrampoline().write_call<5>(Addr::Here(kPartChangeCallSE), PartChangeSE::Thunk);
        PartSwapSE::Original = SKSE::GetTrampoline().write_call<5>(Addr::Here(kPartSwapCallSE), PartSwapSE::Thunk);
    }

    // Hooks the ChangeHeadPart handler's call to 954EA0 (bytes checked: a plain call). 0.5.109: on SE the two calls
    // above instead.
    void HookPartApplyOld()
    {
        if (Addr::IsSE()) {
            HookPartApplySE();
            return;
        }
        const auto   site = Addr::Game(kPartApplyCall);
        std::int32_t rel = 0;
        std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
        if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
            site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kPartApply)) {
            logger::warn("RealMenu: head part apply call not as expected (another mod hooks it?) - not hooked");
            return;
        }
        PartApplyOld::Original = SKSE::GetTrampoline().write_call<5>(site, PartApplyOld::Thunk);
    }

    // The game's head morph apply 42FCC0 (ID 26917) casts a shape with AsDynamicTriShape and locks +0x168 of the result
    // with no null check (its sister 4307F0 checks), so a static BSTriShape head part with face morph data crashes any
    // face update (expressions, other mods). Its only caller is the jmp in the morph dispatcher 42FC60 (ID 26915) +0x1C
    // (SE 3D63B0 +0x1C -> 3D6410); that jmp goes here: a shape that is not dynamic is skipped, else the game's.
    // It also locks the shape's vertices and leaves without unlocking them when the shape has fewer than the morph (42FD40 / SE 3D6495):
    // the next thread at that shape waits forever, the game freezes. Such a shape is skipped too (a vanilla orc mouth, 348 vertices,
    // under Redguarddiaspora's mouth part with morphs for 8566).
    struct HeadMorphGuard
    {
        static void Thunk(void* a_data, RE::NiAVObject* a_geo, float a_value)
        {
            const auto shape = a_geo ? a_geo->AsDynamicTriShape() : nullptr;
            if (shape && a_data) {
                const auto has = *reinterpret_cast<const std::uint16_t*>(reinterpret_cast<const std::byte*>(shape) + 0x15A);  // as the game reads both
                const auto needs = *reinterpret_cast<const std::uint32_t*>(static_cast<const std::byte*>(a_data) + 0x30);
                if (has < needs) {
                    static std::atomic_bool logged{ false };
                    if (!logged.exchange(true)) {
                        logger::info("RealMenu: face morph on {} skipped - its mesh has {} vertices, the morph is for {} (the game would freeze; logged once)",
                            a_geo->name.empty() ? "?" : a_geo->name.c_str(), has, needs);
                    }
                    return;
                }
            }
            if (a_geo && !shape) {
                static std::atomic_bool logged{ false };
                if (!logged.exchange(true)) {
                    logger::info("RealMenu: face morph on {} skipped - its mesh is not a dynamic mesh (the game would crash; logged once)",
                        a_geo->name.empty() ? "?" : a_geo->name.c_str());
                }
                return;
            }
            Original(a_data, a_geo, a_value);
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // Redirects the morph dispatcher's jmp to the head morph apply (bytes checked: still a jmp, the apply's start as expected).
    // Another mod's guard may be on that jmp already (Crash and Bug Fix Bundle, Easy NPC Appearance Edit): ours goes in front and
    // calls it, as write_branch returns where the jmp led.
    void HookHeadMorphGuard()
    {
        std::uintptr_t site = 0;
        std::uintptr_t target = 0;
        if (Addr::IsSE()) {
            site = Addr::Here(0x3D63CC);
            target = Addr::Here(0x3D6410);
        } else if (const auto dispatch = Addr::ById(26915), apply = Addr::ById(26917); dispatch && apply) {
            site = dispatch + 0x1C;
            target = apply;
        }
        std::int32_t rel = 0;
        if (site) {
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
        }
        constexpr std::uint8_t kStart[] = { 0x48, 0x85, 0xD2, 0x0F, 0x84 };  // test rdx, rdx; je (same in 1.5.97 / 1.6 / 1.7)
        if (!site || *reinterpret_cast<const std::uint8_t*>(site) != 0xE9 ||
            std::memcmp(reinterpret_cast<const void*>(target), kStart, sizeof(kStart)) != 0) {
            logger::warn("RealMenu: face morph guard not added (game code not as expected) - an NPC head with a static mesh can crash after Done");
            return;
        }
        const bool others = site + 5 + static_cast<std::intptr_t>(rel) != target;
        HeadMorphGuard::Original = SKSE::GetTrampoline().write_branch<5>(site, HeadMorphGuard::Thunk);
        logger::info("RealMenu: face morph guard added - static head meshes are skipped instead of crashing the game{}",
            others ? " (another mod has its own there, both are used)" : "");
    }

    // Hooks the ChangeWeight handler's neck morph call (bytes checked: a plain call to 432D50).
    void HookWeightNeck()
    {
        const auto   site = Addr::Game(kWeightNeckCall);
        std::int32_t rel = 0;
        std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
        if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
            site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kNeckMorph)) {
            logger::warn("RealMenu: Weight neck morph call not as expected (another mod hooks it?) - not hooked");
            return;
        }
        WeightNeckMorph::Original = SKSE::GetTrampoline().write_call<5>(site, WeightNeckMorph::Thunk);
    }

    // The session's empty Facial Hair part marked for the NPC's sex only: LoadSliders (9566F5) leaves out every part
    // that is marked for the OTHER sex, also when it is marked for both.
    void MarkEmptyPart()
    {
        using Flag = RE::BGSHeadPart::Flag;
        auto npc = SessionNpc();
        auto base = npc ? npc->GetActorBase() : nullptr;
        if (!g_emptyPart || !base) {
            return;
        }
        const bool female = base->IsFemale();
        g_emptyPart->flags.set(Flag::kPlayable, female ? Flag::kFemale : Flag::kMale);
        g_emptyPart->flags.reset(female ? Flag::kMale : Flag::kFemale);
    }

    // The hair LoadSliders looked at last has its men's / women's mark again.
    void HairMarkBack()
    {
        if (auto hair = std::exchange(g_sexlessHair, nullptr)) {
            hair->flags = g_sexlessHairFlags;
        }
    }

    // LoadSliders' race check for the head part lists: in a session a hair is valid for any race, so the NPC's Hair list holds every hair
    // (ErinRace opens other hairs to Erin only for an Erin player). The other sex's
    // hairs, beards and scars come behind the own ones later (UnisexParts.cpp).
    struct PartValidRace
    {
        // Men and women get each other's eyes + eyebrows where they have the same head, and what is worn is listed: the sex check right after this call leaves out what is marked for the other sex
        static bool Thunk(RE::BGSHeadPart* a_part, RE::TESRace* a_race)
        {
            using Flag = RE::BGSHeadPart::Flag;
            HairMarkBack();
            const bool valid = Valid(a_part, a_race);
            using T = RE::BGSHeadPart::HeadPartType;
            const auto type = a_part ? a_part->type.get() : T::kMisc;
            if (valid && a_part && a_part->flags.any(Flag::kMale, Flag::kFemale) &&
                (WornNow(a_part) || ((type == T::kEyes || type == T::kEyebrows) && RaceList::OneHead(a_race)))) {
                g_sexlessHair = a_part;
                g_sexlessHairFlags = a_part->flags;
                a_part->flags.reset(Flag::kMale, Flag::kFemale);
            }
            return valid;
        }

        // A hair, beard or scar the edited actor wears is always listed: the menu puts the first one of the list on the player for a part it
        // does not find there.
        static bool WornNow(RE::BGSHeadPart* a_part)
        {
            using T = RE::BGSHeadPart::HeadPartType;
            const auto type = a_part->type.get();
            const auto actor = type == T::kHair || type == T::kFacialHair || type == T::kScar ? MenuActor() : nullptr;
            return actor && WornPart(actor->GetActorBase(), type) == a_part;
        }

        static bool Valid(RE::BGSHeadPart* a_part, RE::TESRace* a_race)
        {
            if (a_part && FittedListOnly(a_part->type.get())) {
                return g_ownSessionParts.contains(a_part);
            }
            if (g_active && a_part && a_part == g_emptyPart) {
                MarkEmptyPart();  // the sex may have changed since; the sex check comes right after this call
            }
            if (a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kHair && (g_active || RaceList::NoHairsFor(a_race))) {
                return true;
            }
            if (a_part && g_ownSessionParts.contains(a_part)) {  // its own parts are always listed (the player's too)
                return true;
            }
            if (RaceList::StrayPart(a_part, a_race)) {
                return false;
            }
            return Original(a_part, a_race) || RaceList::NordPartFor(a_part, a_race) ||  // an NPC mod's own race is on no part's list
                   RaceList::ForgottenPartOf(a_part, a_race);
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    bool MenuListsPart(RE::BGSHeadPart* a_part, RE::TESRace* a_race)
    {
        return PartValidRace::Original.address() != 0 && PartValidRace::Valid(a_part, a_race);
    }

    // Hooks LoadSliders' head part race check call (bytes checked: a plain call to 389960).
    void HookPartValidRace()
    {
        const auto   site = Addr::Game(kPartRaceCall);
        std::int32_t rel = 0;
        std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
        if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
            site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kPartValidRace)) {
            logger::warn("RealMenu: head part race check call not as expected (another mod hooks it?) - Hair list stays race-filtered");
            return;
        }
        PartValidRace::Original = SKSE::GetTrampoline().write_call<5>(site, PartValidRace::Thunk);
    }

    // The player's tint list reset (749E90: frees every mask, then builds the race's defaults from Actor
    // +0x1F8). LoadSliders calls it directly when it gets no NPC (9564DC: every reload - race / sex change, Presets
    // tab) on "the player" = our shadow block in a session, whose race is null: her whole list was freed and left
    // empty (0.4.119 log: 'preset loaded - 0 of 108 tints ... (0 layers)'; the 95A25F sex change crash). Skipped
    // for the shadow block; RaceSwitch rebuilds her list itself on a race / sex change.
    struct ResetPlayerTints
    {
        static void Thunk(std::byte* a_actor)
        {
            if (g_active.load() && g_shadow && a_actor == g_shadow) {
                static std::atomic<bool> logged{ false };
                if (!logged.exchange(true)) {
                    logger::info("RealMenu: the menu's tint list reset skipped for it (logged once)");
                }
                return;
            }
            Original(a_actor);
        }
        static inline void (*Original)(std::byte*) = nullptr;
    };

    // Hooks the tint list reset at its entry (MinHook, bytes checked).
    void HookResetPlayerTints()
    {
        constexpr std::uintptr_t kResetPlayerTints = 0x749E90;
        const auto               target = reinterpret_cast<void*>(Addr::Game(kResetPlayerTints));
        const auto               bytes = Hex(Addr::Expect(kResetPlayerTints, "488bc45741544155"));
        const auto               init = MH_Initialize();
        if (std::memcmp(target, bytes.data(), bytes.size()) != 0 || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(target, reinterpret_cast<void*>(&ResetPlayerTints::Thunk), reinterpret_cast<void**>(&ResetPlayerTints::Original)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            logger::warn("RealMenu: tint list reset not hooked - a slider reload empties its colours");
        }
    }

    void HeadPartChanged(RE::TESNPC* a_npc, RE::BGSHeadPart* a_part)
    {
        if (!g_active && a_npc && a_npc->GetFormID() == 0x7) {
            if (g_playerLook) {
                if (a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kEyes) {
                    SKSE::GetTaskInterface()->AddTask([lashes = LashesWait()]() {
                        if (lashes) {
                            LashesOnSwap(60);
                        }
                        PlayerEyesOnSwap(60);
                    });
                }
                if (BeardOrScar(a_part) || (a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kEyebrows)) {
                    SKSE::GetTaskInterface()->AddTask([]() { FitBeardsSoon(RE::PlayerCharacter::GetSingleton()->GetHandle(), 60); });
                }
                ShapeLater(60, PlayerLookFollow);  // the preset's own head picked again: its textures and colours
            }
            return;
        }
        if (!g_active || !a_npc) {
            return;
        }
        auto npc = SessionNpc();
        if (npc && npc->GetActorBase() == a_npc) {
            // Only real parts from a plugin (Erin makes runtime parts with no file) and only after the menu is open.
            // Erin's runtime copies DO carry ErinRace.esm (IDs BFFxxx, new each game run) - saved into Ciel's
            // preset at Done after a race switch, her face / eyes / brows were wrong after the next load. The real part
            // the copy was made from is kept instead; none found = not kept (the preset's own part stays).
            if (g_opened && a_part && !a_part->IsExtraPart() && a_part->GetFile(0)) {
                if (auto real = ErinRealPart(a_part)) {
                    g_partsChanged[static_cast<std::uint32_t>(real->type.get())] = real;
                }
            }
            WarnPartNeedsRestart(a_part);
            SKSE::GetTaskInterface()->AddTask(WatchLiveTint);
            if (a_part && EyesOrBrows(static_cast<int>(a_part->type.underlying())) && g_shape && g_shape->base == a_npc) {
                // The baked eye / brow placement onto the new part. 0.5.91 (user: 'speed it up' - the eye showed ~150 ms
                // in the wrong place): the next main thread task (its 3D goes on in the same menu step), then every frame
                SKSE::GetTaskInterface()->AddTask([]() {
                    FittedEyesOnSwap(60);
                    ShapeOnPartSwap(60);
                });
            } else if (a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kEyes) {  // runtime head - its saved placement
                SKSE::GetTaskInterface()->AddTask([h = npc->GetHandle(), lashes = LashesWait()]() {
                    if (lashes) {
                        LashesOnSwap(60);  // first: the own eyes are measured by them
                    }
                    FittedEyesOnSwap(60);
                    EyesFromLook(h, 60);
                });
            }
            if (BeardOrScar(a_part) || (a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kEyebrows)) {
                SKSE::GetTaskInterface()->AddTask([h = npc->GetHandle()]() { FitBeardsSoon(h, 60); });
            }
            PartTexturesLater(npc->GetHandle(), 1);  // its baked textures at once (they came 0.5 s later: white ears until then)
            PartTexturesLater(npc->GetHandle(), 60);
            FacePaintFollowSoon();  // face paint onto her new face mesh
            SkinLogSoon("1 s after a head part change");
        }
    }
}
