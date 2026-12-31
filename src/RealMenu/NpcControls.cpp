// NpcControls - the NPC while its menu is open: standing still, head to the cursor, Freeze NPC, outfit and helmet toggles.

#include "Internal.h"

namespace RealMenu
{
    // 0.4.242 (user: a walking actor walks in place in RaceMenu NPC). RaceMenu freezes the actor's AI but keeps
    // animating the actor, so a walk at open plays in place (0.4.107-0.4.116 failed). APMF's movement block (MIT, idea only; Frida
    // 2026-11-28: a walking guard stood still in < 0.5 s, walked on 0.5 s after the release): the actor's move goal
    // parked on the actor's own spot + mover locked, BEFORE the menu opens. The actor's package stays. Main thread only.
    RE::ActorHandle g_holdNpc;

    namespace HoldFn
    {
        // Actor::SetDontMove(bool) - locks the mover (alone it leaves a walk in place).
        void SetDontMove(RE::Actor* a_actor, bool a_dontMove)
        {
            static REL::Relocation<void (*)(RE::Actor*, bool)> func{ REL::RelocationID(36490, 37489) };
            func(a_actor, a_dontMove);
        }

        // Actor::KeepOffsetFromActor(target, offset, angle, catchUpRadius, followRadius) - the actor's move goal.
        void KeepOffsetFromActor(RE::Actor* a_actor, const RE::ActorHandle& a_target, const RE::NiPoint3& a_offset,
            const RE::NiPoint3& a_angle, float a_catchUp, float a_follow)
        {
            static REL::Relocation<void (*)(RE::Actor*, const RE::ActorHandle&, const RE::NiPoint3&, const RE::NiPoint3&, float, float)> func{
                REL::RelocationID(36870, 37894)
            };
            func(a_actor, a_target, a_offset, a_angle, a_catchUp, a_follow);
        }

        // Actor::ClearKeepOffsetFromActor() - the actor's move goal back to its package.
        void ClearKeepOffsetFromActor(RE::Actor* a_actor)
        {
            static REL::Relocation<void (*)(RE::Actor*)> func{ REL::RelocationID(36871, 37895) };
            func(a_actor);
        }
    }

    // Why: a seated NPC (Embry) - the menu camera aimed at a standing head.
    // An actor sitting / sleeping / in furniture (sit-sleep state not normal) is taken out of it at once
    // (Actor::StopInteractingQuick, Frida 2026-11-28: Embry sitting 3 -> 0 at once, stayed 0). Returns true when it was.
    bool StandUp(RE::Actor* a_npc)
    {
        const auto state = a_npc ? a_npc->AsActorState()->GetSitSleepState() : RE::SIT_SLEEP_STATE::kNormal;
        if (state == RE::SIT_SLEEP_STATE::kNormal) {
            return false;
        }
        a_npc->StopInteractingQuick(true);
        logger::info("RealMenu: {} was sitting / sleeping / in furniture (state {}) - stood up before the menu", a_npc->GetDisplayFullName(),
            static_cast<int>(state));
        return true;
    }

    // Holds a moving actor still (goal = its own spot, mover locked). A standing actor is left alone (2026-11-15 rule:
    // the actor's idle is kept). 0.4.246: one just stood up (a_force) is held too, so its AI does not sit it down again
    // before the menu opens. Returns true when the actor is now held.
    // 0.4.249 (user video 2026-11-29 00-08-26: Delphine walked in place - reopened 1.6 s after Done released her, her AI
    // had started a walk, IsMoving still false so she was not held): EVERY actor is held now (no idle reset - a
    // standing actor keeps its idle).
    bool HoldStill(RE::Actor* a_npc, bool a_force)
    {
        if (!a_npc) {
            return false;
        }
        // 0.4.251 (user video 2026-11-29 09-20-23: Delphine in an idle action - hands out at the fire - walked out of the
        // camera in the menu; user: 'doesn't do any actions and just plays the idle'): her current idle action is
        // stopped and her graph goes to the default standing idle (replaces the 2026-11-15 'keep her idle' rule).
        if (auto process = a_npc->GetActorRuntimeData().currentProcess) {
            process->StopCurrentIdle(a_npc, true);
        }
        const bool idleReset = a_npc->NotifyAnimationGraph("IdleForceDefaultState");
        const RE::ActorHandle self = a_npc->GetHandle();
        const RE::NiPoint3    zero{ 0.0f, 0.0f, 0.0f };
        HoldFn::KeepOffsetFromActor(a_npc, self, zero, zero, 20.0f, 10.0f);
        HoldFn::SetDontMove(a_npc, true);
        g_holdNpc = self;
        logger::info("RealMenu: {} {} - held still before the menu (move goal = the actor's own spot + DontMove; idle action stopped, default idle {})",
            a_npc->GetDisplayFullName(), a_force ? "just stood up" : a_npc->IsMoving() ? "was moving" : "standing", idleReset ? "on" : "NOT taken");
        return true;
    }

    std::set<RE::FormID> g_frozen;  // actors frozen with the Freeze NPC Toggle hotkey (main thread)
    std::set<RE::FormID> g_frozenShown;  // a copy for the Actors table's Frozen column (any thread, g_frozenLock)
    std::mutex           g_frozenLock;

    bool FrozenByUser(RE::FormID a_actor) { return g_frozen.contains(a_actor); }

    // Freeze NPC Toggle: the pose is held too. A frozen actor's animation update is skipped, so no animation goes on or starts,
    // replaced ones (Open Animation Replacer) included. It runs while RaceMenu is open (the head follows the cursor there), and
    // for a moment after a new body or a move, else those would stand in the bind pose / the wrong spot.
    namespace PoseHold
    {
        using Clock = std::chrono::steady_clock;
        struct Held
        {
            const RE::NiAVObject* body = nullptr;  // compared only
            RE::NiPoint3          spot;
            Clock::time_point     from;  // held from here on
        };
        std::mutex                           g_lock;  // guards g_held
        std::unordered_map<RE::FormID, Held> g_held;
        std::atomic<int>                     g_count{ 0 };
        void (*g_original)(RE::Actor*, float) = nullptr;

        // Is a_actor's animation held now? (any thread the game updates actors on)
        bool Now(RE::Actor* a_actor)
        {
            std::lock_guard lock(g_lock);
            const auto      it = g_held.find(a_actor->GetFormID());
            if (it == g_held.end()) {
                return false;
            }
            const auto body = a_actor->Get3D(false);
            if (!body || a_actor->IsDead()) {
                return false;
            }
            auto&      held = it->second;
            const auto spot = a_actor->GetPosition();
            const auto now = Clock::now();
            if (body != held.body || spot.GetDistance(held.spot) > 10.0f) {
                if (held.body) {
                    held.from = (std::max)(held.from, now + std::chrono::milliseconds(1500));
                }
                held.body = body;
                held.spot = spot;
            }
            return now >= held.from;
        }

        void Thunk(RE::Actor* a_actor, float a_delta)
        {
            if (g_count.load(std::memory_order_relaxed) > 0 && !g_active.load() && a_actor && Now(a_actor)) {
                return;
            }
            g_original(a_actor, a_delta);
        }

        // a_wait: time to come to a stand first.
        void On(RE::Actor* a_actor, std::chrono::milliseconds a_wait)
        {
            std::lock_guard lock(g_lock);
            g_held[a_actor->GetFormID()] = Held{ a_actor->Get3D(false), a_actor->GetPosition(), Clock::now() + a_wait };
            g_count = static_cast<int>(g_held.size());
        }

        void Off(RE::FormID a_actor)
        {
            std::lock_guard lock(g_lock);
            g_held.erase(a_actor);
            g_count = static_cast<int>(g_held.size());
        }

        // Actor::UpdateAnimation in the vtable of every NPC (slot checked in 1.5.97, 1.6.1170, 1.7.104).
        void Install()
        {
            REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_Character[0] };
            g_original = reinterpret_cast<void (*)(RE::Actor*, float)>(vtbl.write_vfunc(0x7D, &Thunk));
        }
    }

    // g_frozen copied for other threads (after every change, main thread).
    void SyncFrozenShown()
    {
        std::lock_guard lock(g_frozenLock);
        g_frozenShown = g_frozen;
    }

    // Another game is loading: nobody is frozen in it (the actors are not touched, the load replaces them).
    void LetFrozenGo()
    {
        for (const auto id : g_frozen) {
            PoseHold::Off(id);
        }
        if (!g_frozen.empty()) {
            logger::info("RealMenu: {} actor(s) frozen with the hotkey let go (another game is loading)", g_frozen.size());
            g_frozen.clear();
            SyncFrozenShown();
        }
    }

    // Lets a held actor go again (its package moves it on). Safe to call when nobody is held.
    void ReleaseHold()
    {
        if (!g_holdNpc) {
            return;
        }
        if (auto npc = g_holdNpc.get(); npc && g_frozen.contains(npc->GetFormID())) {  // stays frozen (hotkey)
            logger::info("RealMenu: {} stays frozen after the menu (Freeze NPC Toggle hotkey)", npc->GetDisplayFullName());
            g_holdNpc.reset();
            return;
        }
        if (auto npc = g_holdNpc.get()) {
            HoldFn::ClearKeepOffsetFromActor(npc.get());
            HoldFn::SetDontMove(npc.get(), false);
            logger::info("RealMenu: {} released (the actor moves with its own AI again)", npc->GetDisplayFullName());
        }
        g_holdNpc.reset();
    }

    // Chain step: waits until the held actor has stopped (checked every 100 ms on the main thread, 1.5 s max), so
    // the menu opens on a standing pose. Nobody held: goes on at once.
    void WaitStopped(Papyrus::Done a_done, int a_left)
    {
        auto  npc = g_holdNpc.get();
        float speed = 0.0f;  // the animation's walk speed too (a walk starts before IsMoving says so)
        if (npc) {
            npc->GetGraphVariableFloat("Speed", speed);
        }
        const bool moving = npc && (npc->IsMoving() || speed > 5.0f);
        if (!moving || a_left <= 0) {
            if (npc) {
                logger::info("RealMenu: {} {} (animation speed {:.0f}) - opening the menu", npc->GetDisplayFullName(),
                    moving ? "still moving after 1.5 s" : "stands still", speed);
            }
            a_done(Papyrus::Variable{});
            return;
        }
        std::thread([a_done, a_left]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            SKSE::GetTaskInterface()->AddTask([a_done, a_left]() { WaitStopped(a_done, a_left - 1); });
        }).detach();
    }

    // 0.5.34 step watch: one bone sample, offsets in the actor root's own frame (turning does not count).
    struct StepSample
    {
        std::chrono::steady_clock::time_point t;
        RE::NiPoint3                          pos;   // actor position (travel)
        RE::NiPoint3                          left;  // left foot - root
        RE::NiPoint3                          right; // right foot - root
        float                                 headZ = 0.0f;
    };

    // 0.5.34 step watch state (main thread only).
    struct StepWatchState
    {
        RE::NiAVObject*         root = nullptr;  // compared only, never dereferenced once stale
        std::deque<StepSample>  samples;
        std::string             state;           // last logged state
        std::string             pending;         // a new state waiting for kStepHold
        std::chrono::steady_clock::time_point pendingSince;
        std::chrono::steady_clock::time_point stepSince;
        double                  steppingSecs = 0.0;
    };

    StepWatchState g_stepWatch;

    RE::BSTSmartPointer<RE::BShkbAnimationGraph> g_idleGraph;  // main thread: the session actor's graph that was put into the default idle

    constexpr float kStepLift = 3.0f;    // BOTH feet rise / fall more than this (units) in 1 s = stepping (Frida step_watch.js)
    constexpr float kStepWalk = 40.0f;   // the actor travelled more than this in 1 s = walking
    constexpr auto  kStepHold = std::chrono::milliseconds(400);  // a new state must last this long before it is logged

    // Offset of a_p from a_root in a_root's own frame (R^T * d).
    RE::NiPoint3 InRootFrame(const RE::NiTransform& a_root, const RE::NiPoint3& a_p)
    {
        const auto  d = a_p - a_root.translate;
        const auto& m = a_root.rotate.entry;
        return { m[0][0] * d.x + m[1][0] * d.y + m[2][0] * d.z, m[0][1] * d.x + m[1][1] * d.y + m[2][1] * d.z,
            m[0][2] * d.x + m[1][2] * d.y + m[2][2] * d.z };
    }

    std::string MoveStateText(RE::Actor* a_actor);

    // Main thread, every 50 ms of a session: samples the actor's feet / head, logs its state when it changes.
    void StepWatchTick(RE::Actor* a_actor)
    {
        auto&      w = g_stepWatch;
        const auto now = std::chrono::steady_clock::now();
        auto       root = a_actor->Get3D(false);
        if (!root) {
            w.root = nullptr;
            w.samples.clear();
            return;
        }
        if (root != w.root) {  // new 3D (DoReset3D / rebuild): its bones are new
            if (w.root) {
                logger::info("RealMenu: step watch - {}: new 3D (rebuild), state was {}", a_actor->GetDisplayFullName(),
                    w.state.empty() ? "unknown" : w.state);
            }
            w.root = root;
            w.samples.clear();
        }
        auto lf = root->GetObjectByName("NPC L Foot [Lft ]");
        auto rf = root->GetObjectByName("NPC R Foot [Rft ]");
        auto hd = root->GetObjectByName("NPC Head [Head]");
        if (!lf || !rf) {
            return;
        }
        const auto& rw = root->world;
        w.samples.push_back({ now, a_actor->GetPosition(), InRootFrame(rw, lf->world.translate), InRootFrame(rw, rf->world.translate),
            hd ? hd->world.translate.z - rw.translate.z : 0.0f });
        while (!w.samples.empty() && now - w.samples.front().t > std::chrono::seconds(1)) {
            w.samples.pop_front();
        }
        if (w.samples.size() < 10 || now - w.samples.front().t < std::chrono::milliseconds(800)) {
            return;
        }
        float lzMin = 1e9f, lzMax = -1e9f, rzMin = 1e9f, rzMax = -1e9f, hMin = 1e9f, hMax = -1e9f, moved = 0.0f;
        for (const auto& s : w.samples) {
            lzMin = (std::min)(lzMin, s.left.z);
            lzMax = (std::max)(lzMax, s.left.z);
            rzMin = (std::min)(rzMin, s.right.z);
            rzMax = (std::max)(rzMax, s.right.z);
            hMin = (std::min)(hMin, s.headZ);
            hMax = (std::max)(hMax, s.headZ);
            moved = (std::max)(moved, s.pos.GetDistance(w.samples.front().pos));
        }
        const float lz = lzMax - lzMin, rz = rzMax - rzMin;
        const std::string state = moved > kStepWalk ? "walking" : (lz > kStepLift && rz > kStepLift) ? "STEPPING IN PLACE" : "still";
        if (state == w.state) {
            w.pending.clear();
            return;
        }
        if (w.pending != state) {
            w.pending = state;
            w.pendingSince = now;
            return;
        }
        if (now - w.pendingSince < kStepHold) {
            return;
        }
        if (w.state == "STEPPING IN PLACE") {
            w.steppingSecs += std::chrono::duration<double>(now - w.stepSince).count();
        }
        if (state == "STEPPING IN PLACE") {
            w.stepSince = now;
        }
        if (state == "STEPPING IN PLACE" && a_actor->NotifyAnimationGraph("IdleForceDefaultState")) {
            logger::info("RealMenu: {} steps in place - default idle on again", a_actor->GetDisplayFullName());
        }
        w.state = state;
        w.pending.clear();
        logger::info("RealMenu: step watch - {}: {} (feet lift {:.1f} / {:.1f}, head bob {:.1f}, moved {:.1f} in 1 s; {})",
            a_actor->GetDisplayFullName(), state, lz, rz, hMax - hMin, moved, MoveStateText(a_actor));
    }

    // The session NPC's head until the mouse aims it: straight ahead. RaceMenu sets that point only once, as it opens, and an idle
    // of the NPC's own (its mod's, in the place of the default stance) can tilt the head as well. So the point is made again and
    // again from where the eyes are now, and higher / lower against the tilt seen on the head bone. The mouse aims only after the
    // first moment; the correction stays on then, else the head would jump. The same for the player in the own RaceMenu, whose head sank
    // as the menu's new body started its idle. Another race or sex is a first moment again: its idle tilts the head in its own way, and
    // with the correction of the race before it looked at the sky.
    struct HeadAim
    {
        static constexpr auto  kStraight = std::chrono::milliseconds(1500);
        static constexpr float kFar = 50.0f;  // the menu's own distance from the eyes to the point

        // The session's menu opened less than kStraight ago.
        static bool Settling()
        {
            if (!g_active) {
                const auto age = OwnMenuAge();
                return age >= 0 && age < kStraight.count();
            }
            return g_opened && std::chrono::steady_clock::now() - g_openedAt < kStraight;
        }

        // Settling, or another race / sex was put on less than kStraight ago.
        static bool Straight()
        {
            const auto changed = g_changedAt.load();
            return Settling() || (changed && NowMs() - changed < kStraight.count());
        }

        // Whose head: the session's NPC, or the player in the own RaceMenu. False: another actor's, or no RaceMenu.
        static bool Mine(const RE::Actor* a_actor)
        {
            return g_active ? g_opened && a_actor == SessionNpc().get() : OwnMenuAge() >= 0 && a_actor == RE::PlayerCharacter::GetSingleton();
        }

        // One opening of RaceMenu, to tell it from the one before.
        static std::int64_t Which() { return g_active ? static_cast<std::int64_t>(g_session.load()) : -OwnMenuOpenedAt(); }

        static void Thunk(RE::AIProcess* a_process, RE::Actor* a_actor, RE::NiPoint3& a_point)
        {
            if (g_ours || g_of != Which() || !Mine(a_actor)) {
                return Original(a_process, a_actor, a_point);
            }
            if (Straight()) {
                return;
            }
            if (!g_mouse.exchange(true)) {
                const float seen = g_correction;
                g_correction = HeadTilt::ForMouse(seen, g_tilt);
                logger::info("RealMenu: {} - the mouse aims its head now (tilt {:.2f}, correction {:.2f}{})", a_actor->GetDisplayFullName(), g_tilt.load(),
                    seen, g_correction == seen ? "" : " taken off, it did not help");
            }
            auto point = a_point;
            point.z += std::tan(g_correction) * kFar;
            Original(a_process, a_actor, point);
        }

        // Main thread: each frame of RaceMenu. a_seconds: since the last one.
        static void Tick(RE::Actor* a_actor, float a_seconds)
        {
            const auto base = a_actor->GetActorBase();
            const Look look{ a_actor->GetFormID(), a_actor->GetRace() ? a_actor->GetRace()->GetFormID() : 0, base && base->IsFemale() };
            if (g_of != Which() || g_look != look) {
                g_changedAt = g_of == Which() ? NowMs() : 0;
                const auto known = g_known.find(look);
                g_correction = known != g_known.end() ? known->second : 0.0f;  // seen before: level from the start, no sliding up
                g_tilt = 0.0f;
                g_mouse = false;
                g_logged = false;
                g_look = look;
                g_of = Which();
            }
            const auto process = a_actor->GetActorRuntimeData().currentProcess;
            const auto root = a_actor->Get3D();
            const auto head = root ? root->GetObjectByName("NPC Head [Head]") : nullptr;
            if (!Original || !process || !head || !Mine(a_actor) || g_mouse) {
                return;
            }
            // the face looks along the head bone's second axis
            const float up = std::asin(std::clamp(head->world.rotate.entry[2][1], -1.0f, 1.0f));
            if (!std::isfinite(up)) {
                return;
            }
            g_tilt = up;
            g_correction = HeadTilt::Next(g_correction, up, a_seconds);
            if (std::fabs(up) <= HeadTilt::kLevel) {
                g_known[look] = g_correction;
            }
            if (!g_logged && !Straight()) {
                g_logged = true;
                logger::info("RealMenu: {} - its head after the first moment: tilt {:.2f}, correction {:.2f}", a_actor->GetDisplayFullName(), up, g_correction.load());
            }
            const auto& turn = root->world.rotate;  // its second column = the actor's front, as the menu's own aim takes it
            auto        point = a_actor->GetLookingAtLocation();
            point.x += turn.entry[0][1] * kFar;
            point.y += turn.entry[1][1] * kFar;
            point.z += std::tan(g_correction) * kFar;
            g_ours = true;
            process->SetHeadtrackTarget(a_actor, point);
            g_ours = false;
        }

        static inline thread_local bool          g_ours = false;  // the call is Tick's
        static inline std::atomic<std::int64_t> g_of{ 0 };         // the opening the values below are from (Which)
        static inline std::atomic<float>         g_correction{ 0.0f };
        using Look = std::tuple<RE::FormID, RE::FormID, bool>;    // actor, race, woman
        static inline Look                       g_look{};         // main thread: the one the values are for
        static inline std::map<Look, float>      g_known;          // main thread: the correction that kept each level, for the next time
        static inline std::atomic<std::int64_t>  g_changedAt{ 0 };  // when the race / sex changed in this opening (NowMs), 0 = not
        static inline std::atomic<float>         g_tilt{ 0.0f };   // the head's, as last seen
        static inline std::atomic<bool>          g_mouse{ false };  // the mouse has aimed it
        static inline bool                       g_logged = false;
        static inline void (*Original)(RE::AIProcess*, RE::Actor*, RE::NiPoint3&) = nullptr;
    };

    // Hooks AIProcess::SetHeadtrackTarget (MinHook), used by the menu for each move of the mouse.
    void HookHeadAim()
    {
        const auto target = reinterpret_cast<void*>(RELOCATION_ID(38850, 39887).address());
        const auto init = MH_Initialize();
        if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(target, reinterpret_cast<void*>(&HeadAim::Thunk), reinterpret_cast<void**>(&HeadAim::Original)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            HeadAim::Original = nullptr;
            logger::warn("RealMenu: head aim not hooked - an NPC may look up as RaceMenu opens");
            return;
        }
        logger::info("RealMenu: head aim hooked - an NPC looks straight ahead as RaceMenu opens, then follows the mouse");
    }

    // Any thread; watches the session actor's steps until the session
    // ends (g_session changes), then logs how long it stepped in place.
    void StartStepWatch(RE::ActorHandle a_actor, std::uint32_t a_session)
    {
        SKSE::GetTaskInterface()->AddTask([]() { g_stepWatch = StepWatchState{}; });
        std::thread([a_actor, a_session]() {
            while (g_active && g_session == a_session) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                SKSE::GetTaskInterface()->AddTask([a_actor, a_session]() {
                    auto actor = a_actor.get();
                    if (actor && g_active && g_session == a_session) {
                        StepWatchTick(actor.get());
                    }
                });
            }
            SKSE::GetTaskInterface()->AddTask([a_actor]() {
                g_idleGraph.reset();
                auto& w = g_stepWatch;
                if (w.state == "STEPPING IN PLACE") {
                    w.steppingSecs += std::chrono::duration<double>(std::chrono::steady_clock::now() - w.stepSince).count();
                }
                auto actor = a_actor.get();
                logger::info("RealMenu: step watch - {}: session over, stepped in place {:.1f} s in total", actor ? actor->GetDisplayFullName() : "?",
                    w.steppingSecs);
            });
        }).detach();
    }

    // The held actor's movement state for the log - animation Speed / Direction, IsMoving, current package.
    std::string MoveStateText(RE::Actor* a_actor)
    {
        float speed = 0.0f;
        float direction = 0.0f;
        a_actor->GetGraphVariableFloat("Speed", speed);
        a_actor->GetGraphVariableFloat("Direction", direction);
        auto package = a_actor->GetCurrentPackage();
        return std::format("animation speed {:.0f}, direction {:.2f}, IsMoving {}, package {:08X}", speed, direction,
            a_actor->IsMoving(), package ? package->GetFormID() : 0u);
    }

    // RaceSexMenu rebuilds the actor's whole 3D right after it opens and at a race change: a new animation graph, so the default idle set
    // by HoldStill is gone and the actor may walk in place. Main thread, each frame of a session: a new graph goes into the default idle in
    // its first frame. Later (it was 0.3 s) the idle had begun already and started over: the body jumped at each race change, twice. A
    // rebuild that keeps the graph is left alone.
    void IdleOnNewGraph(RE::Actor* a_actor)
    {
        static std::int64_t                              since = 0;  // when the graph not taken yet was seen first
        static const RE::BShkbAnimationGraph*            waiting = nullptr;  // compared only
        RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
        if (a_actor != g_holdNpc.get().get() || !a_actor->GetAnimationGraphManager(manager) || !manager || manager->graphs.empty()) {
            return;
        }
        const auto graph = manager->graphs[0];
        if (!graph || graph == g_idleGraph) {
            return;
        }
        if (std::exchange(waiting, graph.get()) != graph.get()) {
            since = NowMs();
        }
        const bool taken = a_actor->NotifyAnimationGraph("IdleForceDefaultState");
        if (taken || NowMs() - since > 1000) {
            logger::info("RealMenu: {} has a new animation graph - default idle {} after {} ms", a_actor->GetDisplayFullName(), taken ? "on" : "NOT taken", NowMs() - since);
            g_idleGraph = graph;
            waiting = nullptr;
        }
    }

    // Any thread, after a rebuild of the held session actor: 0.3 s later the menu's own body colour goes off again; its movement state is
    // logged then, and 1 s / 3 s after.
    void AfterRebuild(RE::ActorHandle a_actor)
    {
        std::thread([a_actor]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            SKSE::GetTaskInterface()->AddTask([a_actor]() {
                auto actor = a_actor.get();
                if (!actor || !g_active || actor != g_holdNpc.get()) {
                    return;
                }
                KeepBodyFromFace(actor.get());  // the menu's own body colour gone again
                logger::info("RealMenu: {} 3D rebuilt in the menu ({})", actor->GetDisplayFullName(), MoveStateText(actor.get()));
            });
            for (int s : { 1, 2 }) {  // 1 s and 3 s after
                std::this_thread::sleep_for(std::chrono::seconds(s));
                SKSE::GetTaskInterface()->AddTask([a_actor, s]() {
                    auto actor = a_actor.get();
                    if (actor && g_active && actor == g_holdNpc.get()) {
                        logger::info("RealMenu: {} {} s after its rebuild in the menu: {}", actor->GetDisplayFullName(), s == 1 ? 1 : 3,
                            MoveStateText(actor.get()));
                    }
                });
            }
        }).detach();
    }

    void HeadFrame()
    {
        static std::int64_t last = 0;
        const auto          now = NowMs();
        const auto          actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        if ((g_active ? !g_opened : OwnMenuAge() < 0) || now == last || !actor || !actor->Is3DLoaded()) {
            return;
        }
        const auto passed = std::exchange(last, now);
        if (g_active) {
            IdleOnNewGraph(actor.get());
        }
        HeadAim::Tick(actor.get(), static_cast<float>(now - passed) / 1000.0f);
    }

    // The player's own RaceMenu has just opened and rebuilt the body: a new animation graph, which swayed from one stance into the next in
    // front of the camera. Into the plain standing idle at once, as an NPC. Not with a weapon out, sneaking, sitting or riding.
    void OwnIdleAfterRebuild()
    {
        std::thread([]() {
            const auto done = std::make_shared<std::atomic<bool>>(false);
            for (int tries = 0; tries < 3 && !done->load(); ++tries) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                SKSE::GetTaskInterface()->AddTask([done, tries]() {
                    const auto player = RE::PlayerCharacter::GetSingleton();
                    const auto state = player ? player->AsActorState() : nullptr;
                    if (*done || !state || OwnMenuAge() < 0 || !player->Is3DLoaded()) {
                        return;
                    }
                    if (state->IsWeaponDrawn() || state->IsSneaking() || state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || player->IsOnMount()) {
                        *done = true;
                        return;
                    }
                    if (player->NotifyAnimationGraph("IdleForceDefaultState")) {
                        *done = true;
                        logger::info("RealMenu: the player's body rebuilt as RaceMenu opened - default idle on (try {})", tries + 1);
                    }
                });
            }
        }).detach();
    }

    void AfterReset3D(RE::Actor* a_actor)
    {
        if (a_actor && a_actor->IsPlayerRef()) {
            if (const auto age = OwnMenuAge(); age >= 0 && age < 1000) {
                OwnIdleAfterRebuild();
                BodyLights::Opened(a_actor);
            }
        }
        if (g_slots && a_actor && reinterpret_cast<RE::Actor*>(g_slots[0]) == a_actor) {
            ++g_npcResets;
        }
        if (g_slots && g_slots[1] && a_actor && reinterpret_cast<RE::Actor*>(g_slots[0]) == a_actor && (g_tintEdited || g_makeupChanged)) {
            WatchLiveTint();  // after her rebuild (skee puts her saved tint file back) her session colours again
        }
        if (a_actor && g_holdNpc && a_actor == g_holdNpc.get().get()) {
            AfterRebuild(a_actor->GetHandle());
        }
    }

    TakenOff g_outfit;
    TakenOff g_helmet;

    // 0.5.40 (user video 2026-12-10 05-09-07: nothing came off - log 'outfit off (5 piece(s))'): RaceMenu pauses the
    // game, so the equip change waited for the actor's next update. Its model is redrawn now (flag kModel + the game's
    // Update3DModel, as RebuildHead does for the head).
    void ShowEquipChange(RE::Actor* a_actor)
    {
        auto process = a_actor ? a_actor->GetActorRuntimeData().currentProcess : nullptr;
        if (!process || !process->middleHigh) {
            return;
        }
        process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kModel);
        process->Update3DModel(a_actor);
    }

    // The area the player is in - its
    // interior cell, else its worldspace (walking over exterior cell borders is the same area). 0 = none.
    RE::FormID PlayerArea()
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        auto cell = player ? player->GetParentCell() : nullptr;
        if (!cell) {
            return 0;
        }
        if (cell->IsInteriorCell()) {
            return cell->GetFormID();
        }
        auto world = player->GetWorldspace();
        return world ? world->GetFormID() : cell->GetFormID();
    }

    RE::FormID g_freezeArea = 0;  // the area the freezes were made in (main thread)

    // Every actor frozen with the hotkey let go (the hold RaceMenu keeps on its actor stays). Main thread.
    void ReleaseFrozen(std::string_view a_why)
    {
        if (g_frozen.empty()) {
            return;
        }
        int released = 0;
        for (const auto id : g_frozen) {
            PoseHold::Off(id);
            auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor || (g_active && g_holdNpc && g_holdNpc.get().get() == actor)) {
                continue;
            }
            HoldFn::ClearKeepOffsetFromActor(actor);
            HoldFn::SetDontMove(actor, false);
            HoldBlinkSoon(actor->GetHandle(), false);
            ++released;
        }
        logger::info("RealMenu: {} actor(s) frozen with the hotkey let go ({})", released, a_why);
        g_frozen.clear();
        SyncFrozenShown();
    }

    // The player entered a cell - another area (interior <-> exterior, another interior or worldspace) lets the
    // frozen actors go.
    class FreezeCellSink : public RE::BSTEventSink<RE::BGSActorCellEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::BGSActorCellEvent* a_event, RE::BSTEventSource<RE::BGSActorCellEvent>*) override
        {
            if (a_event && a_event->flags.get() == RE::BGSActorCellEvent::CellFlag::kEnter) {
                SKSE::GetTaskInterface()->AddTask([]() {
                    const auto area = PlayerArea();
                    if (!g_frozen.empty() && area != 0 && area != g_freezeArea) {
                        ReleaseFrozen("you went to another area");
                    }
                    g_freezeArea = area;
                });
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // Freeze NPC Toggle hotkey - the same
    // hold RaceMenu NPC uses at open (move goal = its own spot + DontMove) and its pose held (PoseHold), kept until
    // the key is pressed again on it (a RaceMenu session on it does not let it go). Main thread. True = frozen now.
    bool IsFrozen(RE::FormID a_ref)
    {
        std::lock_guard lock(g_frozenLock);
        return g_frozenShown.contains(a_ref);
    }

    bool ToggleFreeze(RE::Actor* a_npc)
    {
        if (!a_npc || a_npc->IsPlayerRef()) {
            return false;
        }
        const auto id = a_npc->GetFormID();
        if (g_frozen.erase(id) > 0) {
            PoseHold::Off(id);
            SyncFrozenShown();
            if (g_holdNpc && g_holdNpc.get().get() == a_npc && g_active) {
                logger::info("RealMenu: {} unfrozen - RaceMenu still holds it until the menu closes", a_npc->GetDisplayFullName());
                return false;
            }
            HoldFn::ClearKeepOffsetFromActor(a_npc);
            HoldFn::SetDontMove(a_npc, false);
            HoldBlinkSoon(a_npc->GetHandle(), false);
            logger::info("RealMenu: {} unfrozen (Freeze NPC Toggle hotkey) - its AI moves it again", a_npc->GetDisplayFullName());
            return false;
        }
        // One that stands keeps the pose it has now; one that walks or sits comes to a stand first
        const bool stoodUp = StandUp(a_npc);
        float      speed = 0.0f;
        a_npc->GetGraphVariableFloat("Speed", speed);
        const bool settle = stoodUp || a_npc->IsMoving() || speed > 5.0f;
        if (settle) {
            if (auto process = a_npc->GetActorRuntimeData().currentProcess) {
                process->StopCurrentIdle(a_npc, true);
            }
            a_npc->NotifyAnimationGraph("IdleForceDefaultState");
        }
        PoseHold::On(a_npc, std::chrono::milliseconds(settle ? 1200 : 0));
        const RE::ActorHandle self = a_npc->GetHandle();
        const RE::NiPoint3    zero{ 0.0f, 0.0f, 0.0f };
        HoldFn::KeepOffsetFromActor(a_npc, self, zero, zero, 20.0f, 10.0f);
        HoldFn::SetDontMove(a_npc, true);
        g_frozen.insert(id);
        HoldBlinkSoon(self, true);
        SyncFrozenShown();
        g_freezeArea = PlayerArea();  // let go when you go to another area
        static FreezeCellSink sink;
        static bool           listening = false;
        if (auto player = RE::PlayerCharacter::GetSingleton(); player && !std::exchange(listening, true)) {
            Addr::PlayerCellEvents(player)->AddEventSink(&sink);  // +0x2E0 on 1.7.104
        }
        logger::info("RealMenu: {} frozen (Freeze NPC Toggle hotkey) - move goal = its own spot + DontMove, pose held {}", a_npc->GetDisplayFullName(),
            settle ? "once it stands" : "as it is");
        return true;
    }

    // What a_taken holds goes back on its actor. Main thread.
    void PutBack(TakenOff& a_taken, std::string_view a_what, std::string_view a_why)
    {
        auto actor = a_taken.actor.get();
        auto equip = RE::ActorEquipManager::GetSingleton();
        if (actor && equip && !a_taken.items.empty()) {
            for (auto armor : a_taken.items) {
                equip->EquipObject(actor.get(), armor, nullptr, 1, nullptr, false, false, false, true);  // not queued: the menu pauses the game
            }
            ShowEquipChange(actor.get());
            logger::info("RealMenu: {} - {} back on ({} piece(s), {})", actor->GetDisplayFullName(), a_what, a_taken.items.size(), a_why);
        }
        a_taken.actor.reset();
        a_taken.items.clear();
    }

    // The menu's actor (the NPC in a session, else you) takes off its worn playable armor that a_pick
    // accepts, or puts back what this toggle took off. Main thread. True = off now.
    // a_npcOnly = a non-playable piece counts too when it accepts it (Serana's hood is not playable)
    bool ToggleWorn(TakenOff& a_taken, std::string_view a_what, const std::function<bool(RE::TESObjectARMO*)>& a_pick,
        const std::function<bool(RE::TESObjectARMO*)>& a_npcOnly = {})
    {
        auto actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        auto equip = RE::ActorEquipManager::GetSingleton();
        if (!actor || !equip) {
            return false;
        }
        if (a_taken.actor && a_taken.actor.get().get() == actor.get() && !a_taken.items.empty()) {
            PutBack(a_taken, a_what, "hotkey");
            return false;
        }
        PutBack(a_taken, a_what, "another actor");  // a different actor's pieces back on first
        std::vector<RE::TESObjectARMO*> worn;
        for (auto& [object, data] : actor->GetInventory([](RE::TESBoundObject& a_o) { return a_o.IsArmor(); })) {
            auto armor = object ? object->As<RE::TESObjectARMO>() : nullptr;
            const bool playable = armor && armor->GetPlayable() && armor->GetName() && *armor->GetName();
            if (armor && data.second && data.second->IsWorn() && (playable || (a_npcOnly && a_npcOnly(armor))) && a_pick(armor)) {
                worn.push_back(armor);
            }
        }
        for (auto armor : worn) {
            equip->UnequipObject(actor.get(), armor, nullptr, 1, nullptr, false, false, false, true);  // not queued: the menu pauses the game
        }
        ShowEquipChange(actor.get());
        a_taken.actor = actor->GetHandle();
        a_taken.items = std::move(worn);
        logger::info("RealMenu: {} - {} off ({} piece(s), hotkey)", actor->GetDisplayFullName(), a_what, a_taken.items.size());
        return !a_taken.items.empty();
    }

    // Outfit Toggle hotkey while RaceMenu is open - every playable worn armor piece off / back on.
    bool ToggleOutfit()
    {
        return ToggleWorn(g_outfit, "outfit", [](RE::TESObjectARMO*) { return true; });
    }

    // Helmet Toggle hotkey while RaceMenu is open - worn pieces on the head slots (head, hair,
    // circlet, ears: helmets, hoods, circlets) off / back on.
    // 0.5.98 (user 2026-12-11: a hood did not count - Serana's DLC1SeranaHood is NOT playable, the toggle took playable pieces
    // only): a non-playable head piece counts when it has the game's head keyword ArmorHelmet (0006C0EE) or ClothingHead
    // (0010CD11) - not wigs / skin pieces on the same slots, which have neither.
    bool ToggleHelmet()
    {
        using S = RE::BGSBipedObjectForm::BipedObjectSlot;
        return ToggleWorn(
            g_helmet, "helmet",
            [](RE::TESObjectARMO* a_armor) {
                return a_armor->HasPartOf(S::kHead) || a_armor->HasPartOf(S::kHair) || a_armor->HasPartOf(S::kCirclet) || a_armor->HasPartOf(S::kEars);
            },
            [](RE::TESObjectARMO* a_armor) {
                for (std::uint32_t i = 0; a_armor->keywords && i < a_armor->numKeywords; ++i) {
                    if (auto kw = a_armor->keywords[i]; kw && (kw->GetFormID() == 0x0006C0EE || kw->GetFormID() == 0x0010CD11)) {
                        return true;
                    }
                }
                return false;
            });
    }

    // What Outfit Toggle / Helmet Toggle took off goes back on (RaceMenu closing). Main thread.
    void RestoreOutfit(std::string_view a_why)
    {
        PutBack(g_helmet, "helmet", a_why);
        PutBack(g_outfit, "outfit", a_why);
    }
}
