// RaceMenuOverlayOptions - see RaceMenuOverlayOptions.h. skee (RaceMenu's plugin) asks for its four numbers each time it builds the paint shapes of an actor and each
// time the menu opens, so new ones count at once for all that is built later. An actor on screen already has its shapes:
//   fewer  the shapes above the number are taken off, the way skee does it
//   more   skee's own step builds the actor's shapes again, all in one go (no gap to see, no reload of the actor)
// The one RaceMenu edits gets them at once, the others near when it closes: until then skee takes the edited NPC for the player.
// A paint in a slot that is gone is not lost: skee keeps it, and it shows again when the slot is back.

#include "RaceMenuOverlayOptions.h"

#include "Hotkey.h"
#include "RealMenu.h"
#include "Skee.h"

#include <Windows.h>

#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_set>

namespace RaceMenuOverlayOptions
{
    namespace
    {
        constexpr const char*  kSetting = "paintSlots";
        constexpr const char*  kNames[kParts] = { "Body", "Hands", "Feet", "Face" };
        constexpr std::int64_t kQuietMs = 200;  // the number stays for this long: then it goes on

        std::mutex                 g_lock;  // guards the picks
        Picks                      g_picks;
        Numbers                    g_own{};  // RaceMenu's own, read at the start
        std::atomic<bool>          g_available{ false };
        std::atomic<std::int64_t>  g_changedAt{ 0 };
        std::atomic<bool>          g_waiting{ false };
        std::deque<RE::ActorHandle> g_build;  // main thread: actors that get their shapes built again, one per frame

        // skee's number for a_part.
        std::uint32_t& Number(std::size_t a_part)
        {
            return *reinterpret_cast<std::uint32_t*>(Skee::Base() + Skee::Slots().numbers[a_part]);
        }

        // The number skee read from its settings: skee64_custom.ini first, then skee64.ini. None: not in them.
        std::optional<int> FromSettings(std::size_t a_part)
        {
            wchar_t    game[MAX_PATH]{};
            const auto size = ::GetModuleFileNameW(nullptr, game, MAX_PATH);
            const auto folder = std::filesystem::path(std::wstring(game, size)).parent_path() / L"Data" / L"SKSE" / L"Plugins";
            const auto section = std::wstring(L"Overlays/") + std::filesystem::path(kNames[a_part]).wstring();
            for (const auto file : { L"skee64_custom.ini", L"skee64.ini" }) {
                const auto value = ::GetPrivateProfileIntW(section.c_str(), L"iNumOverlays", -1, (folder / file).c_str());
                if (static_cast<int>(value) >= 0) {
                    return std::min(static_cast<int>(value), kMost);
                }
            }
            return std::nullopt;
        }

        // a_actor has paint shapes from skee (the player always).
        bool HasSlots(RE::Actor* a_actor)
        {
            using HasOverlays = bool (*)(void*, RE::TESObjectREFR*);
            const auto& skee = Skee::Get();
            return a_actor->IsPlayerRef() || reinterpret_cast<HasOverlays>(Skee::Base() + skee.hasOverlays)(reinterpret_cast<void*>(Skee::Base() + skee.overlayInterface), a_actor);
        }

        // Main thread: the shapes of a_part from number a_from up to a_to off a_actor, as skee's UninstallOverlay.
        void TakeOff(RE::Actor* a_actor, std::size_t a_part, int a_from, int a_to)
        {
            for (const bool first : { false, true }) {
                const auto root = a_actor->Get3D(first);
                for (int i = a_from; root && i < a_to; ++i) {
                    const RE::BSFixedString name(std::format("{} [Ovl{}]", kNames[a_part], i));
                    for (auto shape = root->GetObjectByName(name); shape && shape->parent; shape = root->GetObjectByName(name)) {
                        if (const auto geometry = shape->AsGeometry()) {
                            geometry->GetGeometryRuntimeData().skinInstance.reset();
                        }
                        shape->parent->DetachChild(shape);
                    }
                }
            }
        }

        // RaceMenu 0.4.16 and UBE's: their one step for this, AddOverlays, also puts the actor on skee's list and leaves out the one skee has
        // as the player. For that one (the player, or the NPC RaceMenu edits) it gets a list of ours that has the actor already, and no
        // player to compare with while it runs.
        void BuildOwnerOld(RE::Actor* a_actor)
        {
            const auto& slots = Skee::Slots();
            struct ByHandle  // stands in for skee's OverlayInterface: only its list at +0x30 is used
            {
                std::byte               before[0x30]{};
                std::set<std::uint64_t> list;
            };
            struct ByForm
            {
                std::byte                         before[0x30]{};
                std::unordered_set<std::uint32_t> list;
            };
            static_assert(offsetof(ByHandle, list) == 0x30 && offsetof(ByForm, list) == 0x30);
            static ByHandle byHandle;
            static ByForm   byForm;
            void*           list = nullptr;
            if (slots.listByHandle) {
                const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
                const auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
                if (!policy) {
                    return;
                }
                byHandle.list.insert(policy->GetHandleForObject(static_cast<RE::VMTypeID>(RE::FormType::Reference), a_actor));
                list = &byHandle;
            } else {
                byForm.list.insert(a_actor->GetFormID());
                list = &byForm;
            }
            static void* nobody = nullptr;
            auto&        thePlayer = *reinterpret_cast<void**>(Skee::Base() + Skee::Get().thePlayer);
            const auto   before = std::exchange(thePlayer, static_cast<void*>(&nobody));
            reinterpret_cast<void (*)(void*, RE::TESObjectREFR*)>(Skee::Base() + slots.build)(list, a_actor);
            thePlayer = before;
        }

        // Main thread: skee builds a_actor's paint shapes again, with the numbers as they are now.
        void Build(RE::Actor* a_actor)
        {
            const auto& slots = Skee::Slots();
            if (slots.buildIsTask) {
                struct  // skee's SKSETaskUpdateOverlays: its Run needs the form ID only
                {
                    void*         table = nullptr;
                    std::uint32_t form = 0;
                } task;
                task.form = a_actor->GetFormID();
                reinterpret_cast<void (*)(void*)>(Skee::Base() + slots.build)(&task);
            } else if (a_actor->IsPlayerRef() || a_actor == RealMenu::SessionActor().get()) {
                BuildOwnerOld(a_actor);
            } else {
                reinterpret_cast<void (*)(void*, RE::TESObjectREFR*)>(Skee::Base() + slots.build)(
                    reinterpret_cast<void*>(Skee::Base() + Skee::Get().overlayInterface), a_actor);
            }
        }

        // Main thread, one actor per frame, so a full room does not make one long frame.
        void BuildNext()
        {
            while (!g_build.empty()) {
                const auto actor = g_build.front().get();
                g_build.pop_front();
                if (actor && actor->Is3DLoaded() && HasSlots(actor.get())) {
                    Build(actor.get());
                    break;
                }
            }
            if (!g_build.empty()) {
                SKSE::GetTaskInterface()->AddTask(BuildNext);
            }
        }

        // Everyone near with a 3D and paint shapes, the player first.
        std::vector<RE::ActorHandle> Near()
        {
            std::vector<RE::ActorHandle> out;
            const auto                   add = [&](RE::Actor* a_actor) {
                if (a_actor && a_actor->Is3DLoaded() && HasSlots(a_actor) && std::ranges::find(out, a_actor->GetHandle()) == out.end()) {
                    out.push_back(a_actor->GetHandle());
                }
            };
            add(RE::PlayerCharacter::GetSingleton());
            if (const auto lists = RE::ProcessLists::GetSingleton()) {
                for (const auto list : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
                    for (const auto& handle : *list) {
                        add(handle.get().get());
                    }
                }
            }
            return out;
        }

        bool RaceMenuOpen()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
        }

        // Once RaceMenu is closed: the shapes of everyone near built again.
        void BuildAfterMenu()
        {
            static std::atomic<bool> waiting{ false };
            if (waiting.exchange(true)) {
                return;
            }
            std::thread([]() {
                while (RaceMenuOpen()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));  // what its closing puts back comes first
                SKSE::GetTaskInterface()->AddTask([]() {
                    waiting = false;
                    if (RaceMenuOpen()) {
                        BuildAfterMenu();
                        return;
                    }
                    const auto actors = Near();
                    g_build.assign(actors.begin(), actors.end());
                    BuildNext();
                });
            }).detach();
        }

        // Main thread: the picked numbers on.
        void GoOn()
        {
            Numbers     want;
            std::string text;
            {
                std::lock_guard lock(g_lock);
                want = Wanted(g_picks, g_own);
                text = ToText(g_picks);
            }
            if (Hotkey::GetText(kSetting) != text) {
                Hotkey::SetText(kSetting, text);
            }
            Numbers now{};
            for (std::size_t i = 0; i < kParts; ++i) {
                now[i] = static_cast<int>(Number(i));
            }
            if (want == now) {
                return;
            }
            const auto actors = Near();
            const auto start = util::NowMs();
            bool       more = false;
            std::array<bool, kParts> changed{};
            for (std::size_t i = 0; i < kParts; ++i) {
                for (const auto& handle : actors) {
                    if (const auto actor = handle.get(); actor && want[i] < now[i]) {
                        TakeOff(actor.get(), i, want[i], now[i]);
                    }
                }
                more = more || want[i] > now[i];
                changed[i] = want[i] != now[i];
                Number(i) = static_cast<std::uint32_t>(want[i]);
            }
            const bool open = RaceMenuOpen();
            if (open) {
                const auto edited = RealMenu::Active() ? RealMenu::SessionActor() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
                if (more && edited && edited->Is3DLoaded()) {
                    Build(edited.get());
                }
                if (more) {
                    BuildAfterMenu();
                }
                RealMenu::PaintSlotsChanged(changed);
            } else if (more) {
                g_build.assign(actors.begin(), actors.end());
                BuildNext();
            }
            logger::info("RaceMenuOverlayOptions: body {} -> {}, hands {} -> {}, feet {} -> {}, face {} -> {} ({} actor(s) near, {}{}, {} ms)", now[0], want[0], now[1], want[1],
                now[2], want[2], now[3], want[3], actors.size(), more ? "shapes built again" : "extra shapes taken off", open ? ", RaceMenu open" : "", util::NowMs() - start);
        }

        // The change goes on when the numbers have been left alone for a moment, no slider or button is held and no load is on.
        void GoOnSoon()
        {
            g_changedAt = util::NowMs();
            if (g_waiting.exchange(true)) {
                return;
            }
            std::thread([]() {
                while (util::NowMs() - g_changedAt.load() < kQuietMs || (::GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
                SKSE::GetTaskInterface()->AddTask([]() {
                    g_waiting = false;
                    const auto ui = RE::UI::GetSingleton();
                    if (ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
                        GoOnSoon();
                    } else {
                        GoOn();
                    }
                });
            }).detach();
        }
    }

    void Start()
    {
        const auto& slots = Skee::Slots();
        const auto& skee = Skee::Get();
        if (!Skee::Base()) {
            return;  // no RaceMenu: said elsewhere
        }
        if (!slots.build || !Skee::CodeIs(slots.build, slots.buildBytes) || !Skee::CodeIs(skee.hasOverlays, skee.hasOverlaysBytes)) {
            logger::warn("RaceMenuOverlayOptions: skee64 code differs (not RaceMenu {}?) - Paint Slots not available", skee.name);
            return;
        }
        for (std::size_t i = 0; i < kParts; ++i) {
            const auto number = Number(i);
            const auto settings = FromSettings(i);
            // 0: that kind of paint is turned off in RaceMenu's settings
            if (number > static_cast<std::uint32_t>(kMost) || (settings && number != 0 && static_cast<int>(number) != *settings)) {
                logger::warn("RaceMenuOverlayOptions: RaceMenu's number for {} is {}, its settings say {} - Paint Slots not available", kNames[i], number, settings.value_or(-1));
                return;
            }
            g_own[i] = static_cast<int>(number);
        }
        Numbers want;
        {
            std::lock_guard lock(g_lock);
            g_picks = FromText(Hotkey::GetText(kSetting));
            want = Wanted(g_picks, g_own);
        }
        for (std::size_t i = 0; i < kParts; ++i) {
            Number(i) = static_cast<std::uint32_t>(want[i]);
        }
        g_available = true;
        logger::info("RaceMenuOverlayOptions: body {}, hands {}, feet {}, face {} (RaceMenu's own: {} {} {} {})", want[0], want[1], want[2], want[3], g_own[0], g_own[1],
            g_own[2], g_own[3]);
    }

    bool Available() { return g_available.load(); }

    void BuildAgain(RE::Actor* a_actor)
    {
        if (Available() && a_actor && a_actor->Is3DLoaded()) {
            Build(a_actor);
        }
    }

    Numbers Shown()
    {
        std::lock_guard lock(g_lock);
        return Wanted(g_picks, g_own);
    }

    Numbers Own() { return g_own; }

    void Pick(std::size_t a_part, int a_number)
    {
        if (!g_available.load() || a_part >= kParts) {
            return;
        }
        {
            std::lock_guard lock(g_lock);
            const int       number = std::min(a_number, kMost);
            g_picks[a_part] = number <= g_own[a_part] ? std::nullopt : std::optional(number);  // never fewer than RaceMenu has
        }
        GoOnSoon();
    }
}
