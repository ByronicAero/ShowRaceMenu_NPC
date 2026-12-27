// ResetInMenu - the Reset NPC / Reset Player hotkeys while RaceMenu is open. The menu has read the look when it opened and would put
// parts of it back on, so it is not reset underneath it: Yes / No, the menu closes like RaceMenu Leave (nothing is saved), the reset
// runs as from outside, then RaceMenu opens on the same actor again. Reset Player may need a RaceMenu of its own to put the look
// back: that one stays open, so it opens once, not twice.

#include "Internal.h"

#include "Edit.h"

namespace RealMenu
{
    std::atomic<RE::FormID> g_npcResetRunning{ 0 };  // ResetNpc's steps are going on for this actor

    namespace
    {
        std::atomic<bool> g_running{ false };

        bool RaceMenuUp()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
        }

        // Waits until a_done, a_seconds at most. Its thread only.
        template <class F>
        bool WaitFor(F&& a_done, int a_seconds)
        {
            for (int i = 0; i < a_seconds * 10; ++i) {
                if (a_done()) {
                    return true;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            return a_done();
        }

        void Say(const char* a_text)
        {
            SKSE::GetTaskInterface()->AddTask([a_text]() { RE::DebugNotification(a_text); });
        }

        // RaceMenu is closing: the NPC's reset, then RaceMenu on it again. A thread of its own.
        void ThenNpc(RE::ActorHandle a_npc, RE::FormID a_ref)
        {
            using namespace std::chrono_literals;
            if (!WaitFor([]() { return !g_active && !RaceMenuUp(); }, 25)) {  // sex and race go back first
                logger::warn("RealMenu: Reset NPC in RaceMenu - the menu did not close, nothing reset");
                return;
            }
            std::this_thread::sleep_for(500ms);
            auto follower = std::make_shared<std::atomic<int>>(0);  // 1 = no Lazy Follower, 2 = one, 3 = with an Erin preset
            SKSE::GetTaskInterface()->AddTask([a_npc, follower]() {
                if (const auto npc = a_npc.get(); npc && !g_active) {
                    const bool erin = !LfErinPreset(npc.get()).empty();
                    const bool one = erin || !LfField(npc.get(), "Preset").empty();
                    RestoreErinSkin(npc.get());
                    *follower = erin ? 3 : one ? 2 : 1;
                } else {
                    *follower = -1;
                }
            });
            WaitFor([follower]() { return *follower != 0; }, 10);
            if (*follower <= 0) {
                logger::warn("RealMenu: Reset NPC in RaceMenu - {:08X} is gone or another RaceMenu is open, nothing reset", a_ref);
                return;
            }
            WaitFor([a_ref]() { return g_npcResetRunning != a_ref; }, 25);
            // its new 3D; Lazy Followers NG and ErinRace put their parts on some seconds later
            std::this_thread::sleep_for(*follower == 3 ? 6s : *follower == 2 ? 3s : 1500ms);
            const auto free = [a_npc]() {
                const auto ui = RE::UI::GetSingleton();
                const auto npc = a_npc.get();
                return npc && npc->Is3DLoaded() && ui && !ui->GameIsPaused() && !SKSEMenuFramework::IsAnyBlockingWindowOpened();
            };
            if (g_active || !WaitFor(free, 30)) {
                logger::info("RealMenu: Reset NPC in RaceMenu - reset, but RaceMenu not opened again (the NPC is not loaded or another menu is open)");
                return;
            }
            SKSE::GetTaskInterface()->AddTask([a_npc]() {
                if (const auto npc = a_npc.get(); npc && !g_active) {
                    Edit::SetTargetNow(npc.get(), "Reset NPC in RaceMenu");
                    Open(npc.get());
                }
            });
            WaitFor([]() { return g_active.load(); }, 5);  // until then the queue and Send Back wait
        }

        // The same for the player.
        void ThenPlayer()
        {
            using namespace std::chrono_literals;
            if (!WaitFor([]() { return !RaceMenuUp(); }, 10)) {
                logger::warn("RealMenu: Reset Player in RaceMenu - the menu did not close, nothing reset");
                return;
            }
            std::this_thread::sleep_for(500ms);
            SKSE::GetTaskInterface()->AddTask([]() { ResetPlayer(true); });
            std::this_thread::sleep_for(2500ms);  // a race head only: done by now; else PlayerResetting is on
            WaitFor([]() { return !PlayerResetting(); }, 120);
            const auto free = []() {
                const auto ui = RE::UI::GetSingleton();
                return ui && !ui->GameIsPaused() && !SKSEMenuFramework::IsAnyBlockingWindowOpened();
            };
            if (RaceMenuUp()) {
                return;  // the one the reset used
            }
            if (g_active || !WaitFor(free, 30)) {
                logger::info("RealMenu: Reset Player in RaceMenu - RaceMenu not opened again (another menu is open)");
                return;
            }
            SKSE::GetTaskInterface()->AddTask([]() { Papyrus::CallStatic("Game", "ShowRaceMenu", [](const Papyrus::Variable&) {}); });
            WaitFor(RaceMenuUp, 5);
        }

        // UI thread, Yes: the menu a_ref was asked about closes, the rest follows.
        void Start(RE::FormID a_ref, bool a_player)
        {
            const auto actor = MenuActor();
            if (!RaceMenuUp() || !actor || actor->GetFormID() != a_ref || g_running.exchange(true)) {
                return;
            }
            logger::info("RealMenu: {} in RaceMenu - yes: closes, resets {} [{:08X}] and opens again", a_player ? "Reset Player" : "Reset NPC",
                actor->GetDisplayFullName(), a_ref);
            HornsAsAtOpen();
            // The player's reset puts race, sex and the whole look back itself; an NPC goes back to where this menu started first
            if (a_player ? !RaceSwitch::CloseWithoutSaving() : !RaceSwitch::LeaveAndUndo()) {
                g_running = false;
                return;
            }
            std::thread([a_player, a_ref, handle = actor->GetHandle()]() {
                a_player ? ThenPlayer() : ThenNpc(handle, a_ref);
                g_running = false;
            }).detach();
        }
    }

    bool ResettingInMenu() { return g_running.load(); }

    void ResetInMenu(bool a_player)
    {
        const auto actor = MenuActor();
        if (!RaceMenuUp() || !actor || g_running) {
            return;
        }
        if (a_player != actor->IsPlayerRef()) {
            Say(a_player ? "ShowRaceMenu NPC: RaceMenu is open on an NPC. Use Reset NPC here, or close it first" :
                           "ShowRaceMenu NPC: RaceMenu is open on you. Use Reset Player here, or close it first");
            return;
        }
        if (a_player && PlayerResetState() == PlayerReset::kNothing) {
            Say("ShowRaceMenu NPC: you haven't changed your look with a preset or another race, so there's nothing to reset");
            return;
        }
        const auto text = a_player ? std::string("Reset your character? You get the look from before the last preset or race change. RaceMenu closes and opens again.") :
                                     std::format("Reset {}? All edits are removed. RaceMenu closes and opens again.", actor->GetDisplayFullName());
        AskYesNo(text, [ref = actor->GetFormID(), a_player]() { SKSE::GetTaskInterface()->AddUITask([ref, a_player]() { Start(ref, a_player); }); }, []() {});
    }
}
