// RaceMorph - the race shape on High Poly heads when Expressive Facegen Morphs is installed.

#include "Internal.h"

namespace RealMenu
{
    // Expressive Facegen Morphs replaces the vanilla race morph files
    // (*Races.tri). An NPC's baked FaceGen head was made with the vanilla ones; her RUNTIME head (race switch, real
    // edit) takes the EFM race shape, the scalp moves and the head shows through her hair (no hair has a race morph).
    // NPC runtime heads now get the vanilla race morph again: the mod ships vanilla copies (from the game's
    // Skyrim - Meshes0/1.bsa) under meshes\ShowRaceMenuNPC\Vanilla\<original path>. Face sliders (chargen .tri, EFM_*
    // sliders) and the player are not touched. Path: 42B910 (load one head part, 5 args, arg 4 = the TESNPC) calls
    // 42E120(model, raceName, TESModelTri* raceTri, &out, weight) - the only caller - at 42BA34; 42B910's two callers
    // are 42B88A (in 42B800) and 4360D0 (in 4360C3).
    namespace VanillaRaceMorph
    {
        constexpr std::uintptr_t kLoadPart = 0x42B910;           // ID 26836
        constexpr std::uintptr_t kRaceMorph = 0x42E120;          // ID 26882
        constexpr std::uintptr_t kRaceMorphCall = 0x42BA34;      // in 42B910
        constexpr std::uintptr_t kLoadPartCalls[] = { 0x42B88A, 0x4360D0 };
        constexpr std::string_view kFolder = "ShowRaceMenuNPC\\Vanilla\\";

        thread_local RE::TESNPC* t_npc = nullptr;  // the record whose head part 42B910 is loading (this thread)

        std::unordered_map<std::string, RE::BSFixedString> g_paths;  // lower-case original path -> our copy's path (filled once at Install, read only after)
        std::atomic<std::uint32_t>                        g_used{ 0 };

        // A head part model path in one form: lower case, backslashes, without a leading "meshes\".
        std::string Key(std::string_view a_path)
        {
            std::string key(a_path);
            std::ranges::transform(key, key.begin(), [](char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            if (key.starts_with("meshes\\")) {
                key.erase(0, 7);
            }
            return key;
        }

        // A face shape that can't change shape (static BSTriShape, e.g. Anima Nera's Serana) has 0 vertices for the game, so
        // its face morph data (FOD: +0x18 vertices, +0x20 count) gets no vertices. RaceMenu's ApplyMorphs adds a preset's
        // sculpt to them without a check = crash. It gets empty ones to write to; the count stays 0, so the game skips the
        // shape as before. 65536 = every index a sculpt can have. The game frees them with the shape.
        void GiveStaticShapeVertices(void* a_faceNode, RE::BGSHeadPart* a_part)
        {
            const char* tri = a_part ? a_part->morphs[RE::BGSHeadPart::MorphIndices::kChargenMorph].GetModel() : nullptr;
            if (!a_faceNode || !tri || !*tri) {
                return;  // no face slider morphs = no sculpt either
            }
            auto obj = static_cast<RE::NiAVObject*>(a_faceNode)->GetObjectByName(a_part->formEditorID);
            auto geo = obj ? obj->AsGeometry() : nullptr;
            auto fod = geo && !geo->AsDynamicTriShape() ? reinterpret_cast<std::byte*>(geo->GetExtraData("FOD")) : nullptr;
            if (!fod) {
                return;
            }
            auto& vertices = *reinterpret_cast<void**>(fod + 0x18);
            if (vertices || *reinterpret_cast<const std::uint32_t*>(fod + 0x20) != 0) {
                return;
            }
            constexpr std::size_t kBytes = 65536 * sizeof(RE::NiPoint3);
            if (auto mem = RE::malloc(kBytes)) {
                std::memset(mem, 0, kBytes);
                vertices = mem;
                static std::atomic_bool logged{ false };
                if (!logged.exchange(true)) {
                    logger::info("RealMenu: {} can't change shape - RaceMenu's sculpt on it goes nowhere instead of crashing the game (logged once)",
                        a_part->formEditorID.c_str());
                }
            }
        }

        // The race's default head parts come on top of an NPC's own (misc parts: the mouth). An NPC with a mouth of its own under
        // the default one's name (Redguarddiaspora) gets two in one head, and the game mixes them up by name. True for that default
        // part: the game skips a part without a mesh the same way. Any thread.
        bool DoubleOfOwnPart(RE::BGSHeadPart* a_part, RE::TESNPC* a_npc)
        {
            auto race = a_npc ? a_npc->race : nullptr;
            auto face = race && a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kMisc && !a_part->IsExtraPart() && !a_part->formEditorID.empty() ?
                            race->faceRelatedData[a_npc->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
            if (!face || !face->headParts || std::find(face->headParts->begin(), face->headParts->end(), a_part) == face->headParts->end()) {
                return false;
            }
            for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                auto        own = a_npc->headParts[i];
                const char* mesh = own ? own->GetModel() : nullptr;
                // the player gets such a mouth with an NPC's preset only
                if (own && own != a_part && own->type.get() == a_part->type.get() && own->formEditorID == a_part->formEditorID && mesh && *mesh &&
                    (a_npc->GetFormID() != 0x7 || FittedPart(own)) &&
                    (!own->validRaces || own->validRaces->HasForm(race))) {
                    static std::mutex                     lock;
                    static std::unordered_set<RE::FormID> logged;
                    std::lock_guard                       guard(lock);
                    if (logged.insert(a_npc->GetFormID()).second) {
                        logger::info("RealMenu: {} [{:08X}] - it has its own {} [{:08X}]: the race's {:08X} is left out of its head",
                            a_npc->GetName() ? a_npc->GetName() : "?", a_npc->GetFormID(), own->formEditorID.c_str(), own->GetFormID(), a_part->GetFormID());
                    }
                    return true;
                }
            }
            return false;
        }

        // Wraps 42B910: notes which NPC's head part is loading on this thread.
        struct LoadPart
        {
            static std::uint64_t Thunk(void* a_faceGen, void* a_node, RE::BGSHeadPart* a_part, RE::TESNPC* a_npc, bool a_flag)
            {
                if (DoubleOfOwnPart(a_part, a_npc)) {
                    return 0;
                }
                MakePartMesh(a_part);  // every head part the game loads comes through here
                auto* const prev = t_npc;
                t_npc = a_npc;
                const auto ret = Original(a_faceGen, a_node, a_part, a_npc, a_flag);
                t_npc = prev;
                GiveStaticShapeVertices(a_node, a_part);
                return ret;
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Wraps 42E120: an NPC (not the player) gets the vanilla copy of the race morph when the mod ships one.
        struct RaceMorph
        {
            static bool Thunk(void* a_model, RE::BSFixedString* a_raceName, RE::TESModelTri* a_tri, void* a_out, float a_weight, std::uint8_t a_unk)
            {
                auto* const player = RE::PlayerCharacter::GetSingleton();
                auto* const playerBase = player ? player->GetActorBase() : nullptr;
                if (t_npc && playerBase && t_npc != playerBase && a_tri && a_tri->model.c_str() && *a_tri->model.c_str()) {
                    const auto key = Key(a_tri->model.c_str());
                    if (const auto it = g_paths.find(key); it != g_paths.end()) {
                        alignas(RE::TESModelTri) std::byte copy[sizeof(RE::TESModelTri)];
                        std::memcpy(copy, a_tri, sizeof(copy));  // same object, only the path differs (+0x8)
                        std::memcpy(copy + 0x8, &it->second, sizeof(RE::BSFixedString));  // TESModel::model at +0x8
                        if (g_used.fetch_add(1) < 3) {
                            logger::info("RealMenu: vanilla race morph for {:08X}: {} -> meshes\\{}", t_npc->GetFormID(), a_tri->model.c_str(),
                                it->second.c_str());
                        }
                        return Original(a_model, a_raceName, reinterpret_cast<RE::TESModelTri*>(copy), a_out, a_weight, a_unk);
                    }
                }
                return Original(a_model, a_raceName, a_tri, a_out, a_weight, a_unk);
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // True when a_site is a plain `call a_target` (E8 rel32).
        bool PlainCall(std::uintptr_t a_site, std::uintptr_t a_target)
        {
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(a_site + 1), 4);
            return *reinterpret_cast<const std::uint8_t*>(a_site) == 0xE8 && a_site + 5 + static_cast<std::intptr_t>(rel) == a_target;
        }

        // Hooks the two calls that load a head part (bytes checked; neither if one differs).
        bool HookLoadPart()
        {
            bool ok = Addr::Supported();
            for (const auto site : kLoadPartCalls) {
                if (ok && !PlainCall(Addr::Game(site), Addr::Game(kLoadPart))) {
                    logger::warn("RealMenu: head part load call at {:X} not as expected (another mod hooks it?) - a preset with a head that can't change shape can crash the game", site);
                    ok = false;
                }
            }
            if (ok) {
                LoadPart::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(kLoadPartCalls[0]), LoadPart::Thunk);
                SKSE::GetTrampoline().write_call<5>(Addr::Game(kLoadPartCalls[1]), LoadPart::Thunk);
                logger::info("RealMenu: head part load hooked - RaceMenu's sculpt on a head that can't change shape no longer crashes the game");
            }
            return ok;
        }

        // Lists the shipped vanilla copies and hooks the race morph call (bytes checked; not hooked if it differs).
        void Install()
        {
            const bool partHook = HookLoadPart();
            const std::filesystem::path root = std::filesystem::path("Data") / "meshes" / "ShowRaceMenuNPC" / "Vanilla";
            std::error_code             ec;
            for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
                if (!it->is_regular_file(ec) || Key(PathText(it->path().extension())) != ".tri") {
                    continue;
                }
                const auto rel = Key(PathText(std::filesystem::relative(it->path(), root, ec)));
                if (!ec && !rel.empty()) {
                    g_paths.emplace(rel, RE::BSFixedString(std::string(kFolder) + rel));
                }
            }
            if (g_paths.empty()) {
                // No log - the .tri copies are not shipped (0.4.284), so a missing folder is normal
                return;
            }
            // RaceMenu's skee64 hooks this very
            // call (SKEEHooks.cpp ApplyRaceMorph_Hooked, Write5Call at 42B910 + 0x124: calls 42E120, then adds its
            // own race morphs by the tri path). A call into skee64.dll is accepted - ours goes in front of it.
            const auto raceCall = Addr::Game(kRaceMorphCall);
            const auto skee = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
            bool       viaSkee = false;
            bool       ok = Addr::Supported() && *reinterpret_cast<const std::uint8_t*>(raceCall) == 0xE8;
            if (ok && !PlainCall(raceCall, Addr::Game(kRaceMorph))) {
                std::int32_t rel = 0;
                std::memcpy(&rel, reinterpret_cast<const void*>(raceCall + 1), 4);
                const auto dest = raceCall + 5 + static_cast<std::intptr_t>(rel);
                HMODULE    owner = nullptr;
                // SKSE's branch trampoline: the call goes to a `jmp [rip+0]` stub next to the exe - follow it once
                std::uintptr_t target = dest;
                if (*reinterpret_cast<const std::uint16_t*>(dest) == 0x25FF) {
                    std::int32_t disp = 0;
                    std::memcpy(&disp, reinterpret_cast<const void*>(dest + 2), 4);
                    target = *reinterpret_cast<const std::uintptr_t*>(dest + 6 + static_cast<std::intptr_t>(disp));
                }
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(target), &owner);
                viaSkee = skee && owner == reinterpret_cast<HMODULE>(skee);
                ok = viaSkee;
                if (!ok) {
                    logger::warn("RealMenu: race morph call at 42BA34 goes to {:X} (not the game, not skee64) - not hooked", target);
                }
            }
            ok = ok && partHook;  // it tells whose head part is loading
            if (!ok) {
                logger::warn("RealMenu: head part load / race morph calls not as expected (another mod hooks them?) - NPC runtime heads keep the installed race shape");
                return;
            }
            RaceMorph::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(kRaceMorphCall), RaceMorph::Thunk);
            logger::info("RealMenu: {} vanilla race morphs - NPC runtime heads use the vanilla race shape (player unchanged){}", g_paths.size(),
                viaSkee ? "; in front of RaceMenu's own race morph hook" : "");
        }
    }
}
