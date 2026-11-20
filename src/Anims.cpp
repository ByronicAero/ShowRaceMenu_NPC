// Anims - RaceMenu Enhancer (FUCK-RACE.dll 2.3.1, another author's mod) idle controls on the NPC (0.4.62).
// Enhancer's Select Idle / Play / Replay / Stop call CommonLib's AIProcess::PlayIdle / StopCurrentIdle wrappers inside
// FUCK-RACE.dll (+0x4E640 / +0x4E950) with the player and the player's process; its Pause calls FLICK's
// SetActorFrozen(owner, player, frozen, 1) through FLICK's API table (FUCK-RACE global +0x1027C8, slot +0x9E4).
// All three are hooked (MinHook, in memory): during a session, a call for the player goes to the NPC instead (freeze:
// to the player AND the NPC - Enhancer un-pauses as soon as the player's graph runs again). Enhancer idles are not
// animation-driven, so her head still follows the cursor while one plays (Frida 2026-11-15: bAnimationDriven 0).
// The code bytes at the call site are checked first; any other Enhancer build leaves the buttons player-only.

#include "Anims.h"

#include "RealMenu.h"

#include <MinHook.h>
#include <Windows.h>

#include <Psapi.h>

namespace Anims
{
    namespace
    {
        constexpr std::uintptr_t kPlayIdle = 0x4E640;   // AIProcess::PlayIdle(process, actor, idle, target) wrapper
        constexpr std::uintptr_t kStopIdle = 0x4E950;   // AIProcess::StopCurrentIdle(process, actor, force) wrapper
        constexpr std::uintptr_t kApiPtr = 0x1027C8;    // FLICK API table pointer
        constexpr std::uintptr_t kFreezeSlot = 0x9E4;   // SetActorFrozen in that table
        constexpr std::uintptr_t kCheckAt = 0x3F1C6;    // Pause button's unfreeze call (uses kApiPtr + kFreezeSlot)
        constexpr const char*    kCheckBytes = "4c8b15fb350c004d85d2741a4d8b92e409000041b101488b0dcdc00b004533c0488bd041ffd2";
        constexpr const char*    kPrologue = "48895c240848896c24104889742418";  // both wrappers start like this

        using PlayIdleFn = bool (*)(RE::AIProcess*, RE::Actor*, RE::TESIdleForm*, RE::TESObjectREFR*);
        using StopIdleFn = void (*)(RE::AIProcess*, RE::Actor*, bool);
        using FreezeFn = void (*)(const char*, RE::Actor*, bool, bool);

        PlayIdleFn g_playIdle = nullptr;
        StopIdleFn g_stopIdle = nullptr;
        FreezeFn   g_freeze = nullptr;
        bool       g_installed = false;

        std::mutex               g_lock;
        RE::NiPointer<RE::Actor> g_frozen;  // the NPC Enhancer's pause froze (null = none)
        std::string              g_owner;   // FLICK's owner string of that freeze

        // "a1b2..." -> bytes.
        std::vector<std::uint8_t> Hex(std::string_view a_hex)
        {
            std::vector<std::uint8_t> out;
            for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
                out.push_back(static_cast<std::uint8_t>(std::stoi(std::string(a_hex.substr(i, 2)), nullptr, 16)));
            }
            return out;
        }

        // The NPC to use instead of a_actor: the session's NPC if a_actor is the player in a session, else null.
        RE::NiPointer<RE::Actor> Target(RE::Actor* a_actor)
        {
            if (!a_actor || a_actor != RE::PlayerCharacter::GetSingleton()) {
                return {};
            }
            return RealMenu::SessionActor();
        }

        // Enhancer's PlayIdle (Play / Replay / Select Idle / Stop's ResetRoot): on the NPC during a session.
        bool PlayIdleThunk(RE::AIProcess* a_process, RE::Actor* a_actor, RE::TESIdleForm* a_idle, RE::TESObjectREFR* a_target)
        {
            if (auto npc = Target(a_actor)) {
                if (auto process = npc->GetActorRuntimeData().currentProcess) {
                    const bool ok = g_playIdle(process, npc.get(), a_idle, a_target);
                    logger::info("Anims: Enhancer idle {} on her: {}", a_idle ? a_idle->GetFormEditorID() : "?", ok);
                    return ok;
                }
            }
            return g_playIdle(a_process, a_actor, a_idle, a_target);
        }

        // Enhancer's StopCurrentIdle (Stop button): on the NPC during a session.
        void StopIdleThunk(RE::AIProcess* a_process, RE::Actor* a_actor, bool a_force)
        {
            if (auto npc = Target(a_actor)) {
                if (auto process = npc->GetActorRuntimeData().currentProcess) {
                    logger::info("Anims: Enhancer Stop on her");
                    g_stopIdle(process, npc.get(), a_force);
                    return;
                }
            }
            g_stopIdle(a_process, a_actor, a_force);
        }

        // Enhancer's pause (FLICK SetActorFrozen): the player as asked, plus the NPC during a session.
        void FreezeThunk(const char* a_owner, RE::Actor* a_actor, bool a_frozen, bool a_arg4)
        {
            g_freeze(a_owner, a_actor, a_frozen, a_arg4);
            auto npc = Target(a_actor);
            if (!npc) {
                return;
            }
            g_freeze(a_owner, npc.get(), a_frozen, a_arg4);
            std::lock_guard lock(g_lock);
            if (a_frozen) {
                g_frozen = npc;
                g_owner = a_owner ? a_owner : "";
            } else {
                g_frozen.reset();
            }
            logger::info("Anims: Enhancer pause on her: {}", a_frozen ? "frozen" : "running");
        }

        // One MinHook detour.
        template <class T>
        bool Hook(std::uintptr_t a_target, T a_thunk, T& a_original)
        {
            auto target = reinterpret_cast<void*>(a_target);
            return MH_CreateHook(target, reinterpret_cast<void*>(a_thunk), reinterpret_cast<void**>(&a_original)) == MH_OK &&
                   MH_EnableHook(target) == MH_OK;
        }
    }

    void Install()
    {
        if (g_installed) {
            return;
        }
        g_installed = true;  // one try per game run
        const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"FUCK-RACE.dll"));
        if (!module) {
            logger::info("Anims: FUCK-RACE.dll (RaceMenu Enhancer) not loaded - nothing to do");
            return;
        }
        const auto check = Hex(kCheckBytes);
        const auto prologue = Hex(kPrologue);
        MODULEINFO self{};  // 0.4.146: a smaller (other) build must not be read past its end
        if (!GetModuleInformation(GetCurrentProcess(), reinterpret_cast<HMODULE>(module), &self, sizeof(self)) ||
            self.SizeOfImage < kApiPtr + sizeof(std::uintptr_t) || self.SizeOfImage < kCheckAt + check.size()) {
            logger::warn("Anims: FUCK-RACE.dll is not RaceMenu Enhancer 2.3.1 (too small) - its idle buttons stay player-only");
            return;
        }
        if (std::memcmp(reinterpret_cast<const void*>(module + kCheckAt), check.data(), check.size()) != 0 ||
            std::memcmp(reinterpret_cast<const void*>(module + kPlayIdle), prologue.data(), prologue.size()) != 0 ||
            std::memcmp(reinterpret_cast<const void*>(module + kStopIdle), prologue.data(), prologue.size()) != 0) {
            logger::warn("Anims: FUCK-RACE.dll is not RaceMenu Enhancer 2.3.1 (code differs) - its idle buttons stay player-only");
            return;
        }
        const auto init = MH_Initialize();  // already done by Probe -> MH_ERROR_ALREADY_INITIALIZED
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
            logger::error("Anims: MinHook did not start");
            return;
        }
        if (!Hook(module + kPlayIdle, &PlayIdleThunk, g_playIdle) || !Hook(module + kStopIdle, &StopIdleThunk, g_stopIdle)) {
            logger::error("Anims: could not hook Enhancer's PlayIdle / StopCurrentIdle");
            return;
        }
        // FLICK's API table: filled when Enhancer started; its SetActorFrozen must lie inside FUCK.dll.
        const auto table = *reinterpret_cast<std::uintptr_t*>(module + kApiPtr);
        const auto flick = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"FUCK.dll"));
        const auto freeze = table ? *reinterpret_cast<std::uintptr_t*>(table + kFreezeSlot) : 0;
        MODULEINFO info{};
        if (!flick || !freeze || !GetModuleInformation(GetCurrentProcess(), reinterpret_cast<HMODULE>(flick), &info, sizeof(info)) ||
            freeze < flick || freeze >= flick + info.SizeOfImage) {
            logger::warn("Anims: FLICK's SetActorFrozen not found - Enhancer's pause stays player-only");
        } else if (!Hook(freeze, &FreezeThunk, g_freeze)) {
            logger::error("Anims: could not hook FLICK's SetActorFrozen");
        }
        logger::info("Anims: RaceMenu Enhancer 2.3.1 idle buttons hooked (play / stop{})", g_freeze ? " / pause" : "");
    }

    void SessionEnd()
    {
        RE::NiPointer<RE::Actor> npc;
        std::string              owner;
        {
            std::lock_guard lock(g_lock);
            npc = std::move(g_frozen);
            owner = g_owner;
        }
        if (npc && g_freeze) {
            g_freeze(owner.c_str(), npc.get(), false, true);
            logger::info("Anims: her Enhancer pause ended with the session");
        }
    }
}
