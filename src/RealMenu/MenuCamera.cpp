// MenuCamera - the menu's camera on the NPC: height, zoom, where it looks, blinking held.

#include "Internal.h"

namespace RealMenu
{
    // The menu camera's aim (95C740) has two ways: opened in first person = feet + race height, in third person = the actor's
    // real eyes (680160), which have the actor's own height in them already. MenuCameraHeight adds that height on top: the
    // camera went to the chest of a small NPC opened in third person. With an own height the first way is used for both.
    struct MenuCameraEyes
    {
        static float* Thunk(RE::Actor* a_actor, float* a_out)
        {
            const auto result = Original(a_actor, a_out);
            MenuCameraHeight::g_byEyes = true;
            MenuCameraHeight::SetSide({});
            MenuCameraHeight::g_eyes.reset();
            if (!g_active.load()) {
                MenuCameraHeight::PlayerAimed();
            }
            if (!result || MenuCameraHeight::Height() == 0.0f) {
                if (result && !g_active.load()) {
                    MenuCameraHeight::g_eyes = RE::NiPoint3(result[0], result[1], result[2]);
                }
                return result;
            }
            const auto actor = g_active.load() ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
            const auto base = actor ? actor->GetActorBase() : nullptr;
            const auto race = actor ? actor->GetRace() : nullptr;
            const auto root = actor ? actor->GetCurrent3D() : nullptr;
            if (!base || !race || !root) {
                return result;
            }
            const auto& feet = root->world.translate;
            const float eyes = result[2];
            result[0] = feet.x;
            result[1] = feet.y;
            result[2] = feet.z + MenuCameraHeight::kHeadHeight * race->data.height[base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale];
            logger::info("RealMenu: menu camera for {} opened in third person - aim {:.1f} above its feet instead of its eyes ({:.1f}), its own height goes on top",
                actor->GetDisplayFullName(), result[2] - feet.z, eyes - feet.z);
            return result;
        }
        static inline float* (*Original)(RE::Actor*, float*) = nullptr;
    };

    // Hooks the aim's call for the actor's eyes (bytes checked: lea rdx, [rbp + x] + a plain call).
    void HookMenuCameraEyes()
    {
        constexpr std::uintptr_t kMenuCameraEyes = 0x95C85E;
        const auto               site = Addr::Game(kMenuCameraEyes);
        const auto               code = reinterpret_cast<const std::uint8_t*>(site);
        if (!Addr::Mapped(kMenuCameraEyes) || code[0] != 0xE8 || code[-4] != 0x48 || code[-3] != 0x8D || code[-2] != 0x55) {
            logger::warn("RealMenu: menu camera's eye call not as expected - opened in third person, a small / tall NPC's head is not in view");
            return;
        }
        MenuCameraEyes::Original = reinterpret_cast<float* (*)(RE::Actor*, float*)>(SKSE::GetTrampoline().write_call<5>(site, MenuCameraEyes::Thunk));
    }

    // Hooks the RaceMenu camera's place (95C550, MinHook, bytes checked).
    void HookMenuCameraHeight()
    {
        if (Addr::IsSE()) {  // SE's twin (8BCB40) returns only the blend factor - SE moves the camera points instead (FollowCameraHeight)
            return;
        }
        constexpr std::uintptr_t kMenuCameraPlace = 0x95C550;
        const auto               target = reinterpret_cast<void*>(Addr::Game(kMenuCameraPlace));
        const auto               bytes = Hex(Addr::Expect(kMenuCameraPlace, "48895C2408" "57" "4883EC70"));
        const auto               init = MH_Initialize();
        if (std::memcmp(target, bytes.data(), bytes.size()) != 0 || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(target, reinterpret_cast<void*>(&MenuCameraHeight::Thunk), reinterpret_cast<void**>(&MenuCameraHeight::Original)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            logger::warn("RealMenu: menu camera place not hooked - a small / tall NPC's head is not at the camera's height");
        }
    }

    // The menu's AdvanceMovie (9514B0) reloads after ChangeSex / ChangeRace (menu +0x1A3 / +0x1A4) and at 95173D asks for a
    // camera move (from 31AF138 = now, to 31AF140 = the new race's near spot, after a sex change the far one); 950C90 starts
    // it on a later frame (951205) and clears both. In an NPC session, for some seconds after such a change, that move goes
    // to the spot the camera was on (KeepCameraZoom). RaceMenu Enhancer waits for this move to follow a race change.
    std::atomic<std::int64_t> g_cameraHoldUntil{ 0 };  // steady_clock ms; 0 = no change yet

    // The menu's camera spots made again by the game's own function (95A3E0, which it also uses after a race / sex change), and the move
    // under way sent to the new ones. Main thread, the player's own menu.
    void MakeSpotsAgain()
    {
        constexpr std::uintptr_t kMenuCameraSpots = 0x95A3E0;  // no arguments; writes the close spot, then the far one
        using Camera = MenuCameraHeight;
        if (!Addr::Mapped(kMenuCameraSpots)) {
            return;
        }
        // Where the two are: its first two `lea rcx, [rip + x]`
        const auto            code = reinterpret_cast<const std::uint8_t*>(Addr::Game(kMenuCameraSpots));
        std::array<float*, 2> spots{};
        std::size_t           found = 0;
        for (std::size_t i = 0; i < 0x70 && found < spots.size(); ++i) {
            if (code[i] == 0x48 && code[i + 1] == 0x8D && code[i + 2] == 0x0D) {
                std::int32_t way = 0;
                std::memcpy(&way, code + i + 3, sizeof(way));
                spots[found++] = reinterpret_cast<float*>(const_cast<std::uint8_t*>(code) + i + 7 + way);
                i += 6;
            }
        }
        if (found != spots.size() || code[0] != 0x48 || code[1] != 0x83 || code[2] != 0xEC) {
            logger::warn("RealMenu: the menu's camera spots not found - opened in first person, the camera may be too close");
            return;
        }
        for (std::size_t i = 0; i < spots.size(); ++i) {
            std::memcpy(Camera::g_newSpots[i].first.data(), spots[i], sizeof(Camera::Spot));
        }
        reinterpret_cast<void (*)()>(Addr::Game(kMenuCameraSpots))();
        for (std::size_t i = 0; i < spots.size(); ++i) {
            std::memcpy(Camera::g_newSpots[i].second.data(), spots[i], sizeof(Camera::Spot));
        }
        const auto move = Camera::Move();
        const bool swapped = move && Camera::SwapSpots(move);
        if (swapped) {
            *reinterpret_cast<std::uint8_t*>(move + 0x44) = 0;  // may be over already: placed again
        }
        const auto& [was, now] = Camera::g_newSpots[0];
        logger::info("RealMenu: the player's RaceMenu opened in first person - close camera spot made again: {:.1f} / {:.1f} / {:.1f} -> {:.1f} / {:.1f} / {:.1f}{}",
            was[0], was[1], was[2], now[0], now[1], now[2], swapped ? ", the move under way goes there" : "");
    }

    // The player's own RaceMenu opened in first person. The menu makes its camera spots from the first person body's place; Improved
    // Camera has that body about 27 units behind the player and puts it back only after that, so the close spot was in the face: the
    // spots are made again. And the game aims above the player's place then, in third person at the head's look-at bone: g_side is the way
    // from the one to the other. There at once with the first head seen, then followed. Opened in third person the aim is at the eyes, where an
    // idle has them at that moment (leaning to a side):
    // the menu stands the player straight, and the face was left or right of the middle. Both ways are followed gliding (EaseSide), as the
    // body is rebuilt meanwhile, and only while the camera is on its way to the face (about 1.1 s): after that each sway of the idle moved the
    // picture in jerks.
    void AimAtShownHead()
    {
        using Camera = MenuCameraHeight;
        using Clock = std::chrono::steady_clock;
        static Clock::time_point opened{};
        static RE::NiPoint3      aim{};
        static bool              watch = false;
        static bool              logged = false;
        static bool              placed = false;  // first person: at the first head seen
        constexpr auto           kOnItsWay = std::chrono::milliseconds(800);  // the glide's end still falls into the camera's own move
        if (g_active.load()) {
            Camera::g_opening = true;  // the player's next own menu is a new one
            Camera::g_byEyes = false;
            Camera::SetSide({});
            Camera::g_newSpots = {};
            watch = false;
            return;
        }
        const auto player = RE::PlayerCharacter::GetSingleton();
        const auto race = player ? player->GetRace() : nullptr;
        const auto base = player ? player->GetActorBase() : nullptr;
        if (!race || !base) {
            return;
        }
        if (Camera::g_opening) {
            const auto camera = RE::PlayerCamera::GetSingleton();
            const auto root = player->GetCurrent3D();
            Camera::g_opening = false;
            Camera::SetSide({});
            Camera::g_newSpots = {};
            if (!Camera::g_byEyes) {
                Camera::PlayerAimed();
            }
            watch = Camera::g_byEyes ? Camera::g_eyes.has_value() : camera && camera->IsInFirstPerson() && root;
            logged = placed = false;
            opened = Clock::now();
            if (watch && !Camera::g_byEyes) {
                MakeSpotsAgain();
                aim = root->world.translate;
                aim.z += Camera::kHeadHeight * race->data.height[base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale];
            }
        }
        if (!watch) {
            return;
        }
        if (Camera::g_byEyes) {
            std::array<float, 4> now{};
            const auto           eyes = Camera::g_eyes && MenuCameraEyes::Original ? MenuCameraEyes::Original(player, now.data()) : nullptr;
            const auto           way = eyes ? RE::NiPoint3(eyes[0], eyes[1], eyes[2]) - *Camera::g_eyes : RE::NiPoint3{};
            if (Clock::now() - opened < kOnItsWay && std::isfinite(way.x + way.y + way.z) && way.Length() < 60.0f) {
                Camera::g_sideGoal = way;
            }
            if (Clock::now() - opened > std::chrono::seconds(2)) {
                logger::info("RealMenu: the player's RaceMenu opened in third person - camera moved by {:.1f} / {:.1f} / {:.1f} on its way to the face, the eyes are at {:.1f} / {:.1f} / {:.1f} now",
                    Camera::g_sideGoal.x, Camera::g_sideGoal.y, Camera::g_sideGoal.z, way.x, way.y, way.z);
                watch = false;
            }
            return;
        }
        const auto body = player->Get3D(false);
        const auto parts = race->bodyPartData;
        const auto bone = [&](std::size_t a_part) -> RE::NiAVObject* {
            const auto part = body && parts ? parts->parts[a_part] : nullptr;
            return part && !part->targetName.empty() ? body->GetObjectByName(part->targetName) : nullptr;
        };
        auto head = bone(RE::BGSBodyPartDefs::LIMB_ENUM::kLookAt);
        head = head ? head : bone(RE::BGSBodyPartDefs::LIMB_ENUM::kHead);
        RE::NiPoint3 way{};
        if (head) {
            way = head->world.translate - aim;
            if (Camera::Height() != 0.0f) {
                way.z = 0.0f;  // the height is made from the feet then, in third person too
            }
            if (std::isfinite(way.x + way.y + way.z) && way.Length() < 150.0f) {
                if (!std::exchange(placed, true)) {
                    Camera::SetSide(way);
                } else if (Clock::now() - opened < kOnItsWay) {
                    Camera::g_sideGoal = way;
                }
            }
        }
        const bool over = Clock::now() - opened > std::chrono::seconds(2);
        if (!logged || over) {
            const auto& feet = body ? body->world.translate : aim;
            logger::info("RealMenu: the player's RaceMenu {} - head bone '{}', its place from the game's aim {:.1f} / {:.1f} / {:.1f}, the body's {:.1f} / {:.1f}, camera moved by {:.1f} / {:.1f} / {:.1f}",
                over ? "2 s open" : "opened in first person", head ? head->name.c_str() : "not found", way.x, way.y, way.z, feet.x - aim.x, feet.y - aim.y,
                Camera::g_sideGoal.x, Camera::g_sideGoal.y, Camera::g_sideGoal.z);
            logged = true;
        }
        if (over) {
            Camera::g_newSpots = {};
        }
        watch = !over;
    }

    // Each frame: the camera a bit closer to the side AimAtShownHead wants, also after it stopped looking.
    void EaseSide()
    {
        using Camera = MenuCameraHeight;
        using Clock = std::chrono::steady_clock;
        static Clock::time_point last{};
        const auto               now = Clock::now();
        const float              seconds = std::chrono::duration<float>(now - last).count();
        last = now;
        if (Camera::g_side == Camera::g_sideGoal) {
            return;
        }
        auto& [x, y, z] = Camera::g_sideMove;
        x.Step(Camera::g_sideGoal.x, seconds);
        y.Step(Camera::g_sideGoal.y, seconds);
        z.Step(Camera::g_sideGoal.z, seconds);
        Camera::g_side = { x.at, y.at, z.at };
    }

    // 1.5.97: the offset that is in the camera's move, and a move asked for that has it already.
    struct SeMove
    {
        using Spot = std::array<float, 7>;  // xyz + rotation

        std::uint32_t madeIn = 0;
        RE::NiPoint3  applied{};
        RE::NiPoint3  lastFrom{};
        RE::NiPoint3  lastTo{};
        Spot          from{};  // the asked one's points
        Spot          to{};
        RE::NiPoint3  offset{};  // in them
        bool          asked = false;   // not under way yet
        bool          askedStart = false;  // it begins where the camera was as the menu opened
        std::uint32_t openIn = 0;      // the NPC session whose opening is looked at, and since when
        std::int64_t  openedAt = 0;
        bool          opening = false;  // its move from there to the face has not begun
        std::int64_t  served = 0;      // the race / sex change (g_cameraHoldUntil) whose move has been asked for
    };
    SeMove g_seMove;  // main thread

    // 1.5.97: where the camera was as the menu opened (xyz + rotation). No point of the menu's: it never gets the offset.
    const std::byte* SeStartSpot() { return reinterpret_cast<const std::byte*>(Addr::Here(0x2F4E7D8)); }

    // 1.5.97, after each AdvanceMovie: a move asked for gets the offset before the game starts it, in points of our own (the game copies from
    // where the two pointers show). Put on once the move is under way, the camera stood without it for a frame: a jump at each race change
    // of an NPC of another height than its race. The from point is where the camera is now, offset included.
    void OffsetAskedMove(void*& a_from, void*& a_to)
    {
        auto& m = g_seMove;
        if (!Addr::IsSE() || !a_from || !a_to || a_from == m.from.data() || a_to == m.to.data()) {
            return;
        }
        if (m.opening && MenuCameraHeight::Session() == m.openIn && a_from != SeStartSpot()) {
            // The sliders are filled: the menu asks for a move without time to its spot, and for the real one from where the camera is some frames
            // later. The camera stood at that spot in between.
            a_from = a_to = nullptr;
            logger::info("RealMenu: 1.5.97 - the menu's jump to its camera spot before the move to the NPC left out");
            return;
        }
        auto offset = MenuCameraHeight::g_side;
        offset.z += MenuCameraHeight::Offset();
        const auto from = static_cast<const std::byte*>(a_from);
        const auto to = static_cast<const std::byte*>(a_to);
        std::memcpy(m.from.data(), from, sizeof(SeMove::Spot));
        std::memcpy(m.to.data(), to, sizeof(SeMove::Spot));
        const auto add = [&](SeMove::Spot& a_spot) {
            a_spot[0] += offset.x;
            a_spot[1] += offset.y;
            a_spot[2] += offset.z;
        };
        m.askedStart = from == SeStartSpot();
        if (!m.askedStart && from != to + 0x20 && from != to + 0x40) {  // one of the menu's fixed spots: 'now' lies right behind them
            add(m.from);
        }
        add(m.to);
        m.offset = offset;
        m.asked = true;
        m.served = g_cameraHoldUntil.load();
        a_from = m.from.data();
        a_to = m.to.data();
    }

    // Before each AdvanceMovie: the camera kept at the right height and on the head shown. 1.5.97 has no place function to hook - each
    // frame the camera goes between the move's from point (2F4E804) and to point (2F4E820): both get the offset once
    // per new move (a changed value = a new move). An offset that changed later (a preset's height): the move's last step
    // is asked for once more, so the camera is placed again.
    void FollowCameraHeight()
    {
        auto& [madeIn, applied, lastFrom, lastTo, askedFrom, askedTo, askedOffset, asked, askedStart, openIn, openedAt, opening, served] = g_seMove;
        AimAtShownHead();
        EaseSide();
        auto move = MenuCameraHeight::Move();
        if (!move) {
            return;
        }
        const RE::NiPoint3 none{};
        const auto         session = MenuCameraHeight::Session();
        auto               offset = MenuCameraHeight::g_side;
        offset.z += MenuCameraHeight::Offset();
        if (session == MenuCameraHeight::kPlayerMenu && offset == none && (madeIn != session || applied == none)) {
            madeIn = session;  // the player's normal height: the camera is the game's
            asked = false;
            applied = lastFrom = lastTo = none;
            return;
        }
        auto over = reinterpret_cast<std::uint8_t*>(move + 0x44);
        if (!Addr::IsSE()) {
            if (madeIn == session && offset != applied) {
                *over = 0;
            }
            madeIn = session;
            applied = offset;
            return;
        }
        auto from = reinterpret_cast<RE::NiPoint3*>(move + 0x4);
        auto to = reinterpret_cast<RE::NiPoint3*>(move + 0x20);
        const bool npcMenu = session != MenuCameraHeight::kPlayerMenu;
        if (npcMenu && openIn != session) {
            openIn = session;
            openedAt = NowMs();
            opening = true;
            asked = false;  // one from a menu closed since is gone
        }
        const bool fromStart = std::memcmp(from, SeStartSpot(), sizeof(RE::NiPoint3)) == 0;
        if (npcMenu && opening) {
            // Until its move to the face begins, the menu puts the camera on its close spot, and the block can still have the last menu's
            // move: neither is shown, the camera stays where it was.
            if (!fromStart && NowMs() - openedAt < 3000) {
                *over = 1;
                return;
            }
            opening = false;
            asked = asked && askedStart;  // one before it, for the close spot, is done with
            logger::info("RealMenu: 1.5.97 - the camera's move to the NPC began {} ms after the menu opened{}", NowMs() - openedAt,
                fromStart ? "" : " (its start was not seen)");
        }
        if (asked) {
            if (std::memcmp(from, askedFrom.data(), sizeof(RE::NiPoint3)) != 0 || std::memcmp(to, askedTo.data(), sizeof(RE::NiPoint3)) != 0) {
                return;  // the game starts it in one of the next frames
            }
            asked = false;
            madeIn = session;
            applied = askedOffset;
            lastFrom = *from;
            lastTo = *to;
        }
        if (const auto change = g_cameraHoldUntil.load(); madeIn == session && change != served && NowMs() < change && *from == lastFrom && *to == lastTo) {
            return;  // a race / sex change: the new height comes with its own move, the old body is still shown
        }
        if (madeIn == session && *from == lastFrom && *to == lastTo) {
            if (offset == applied) {
                return;  // this move has its offset already
            }
            if (!fromStart) {
                *from += offset - applied;
            }
            *to += offset - applied;
        } else {
            if (!fromStart) {
                *from += offset;
            }
            *to += offset;  // the move may be long done (a preset with another height): placed again
        }
        *over = 0;
        madeIn = session;
        applied = offset;
        lastFrom = *from;
        lastTo = *to;
    }

    // A camera move asked for after a sex / race change goes to the new race's spot nearest to where the camera is: the
    // zoom stays (the game picks the far spot after a sex change). a_from / a_to = the request: its from point lies right
    // behind the menu's far and near spots (0x20 bytes each: xyz + rotation).
    void KeepCameraZoom(void* a_from, void*& a_to)
    {
        auto move = MenuCameraHeight::Move();
        if (!move || !a_from || !a_to) {
            return;
        }
        auto       farSpot = static_cast<std::byte*>(a_from) - 0x40;
        auto       nearSpot = static_cast<std::byte*>(a_from) - 0x20;
        const auto away = [now = reinterpret_cast<const float*>(move + 0x20)](const std::byte* a_spot) {
            const auto spot = reinterpret_cast<const float*>(a_spot);
            return (spot[0] - now[0]) * (spot[0] - now[0]) + (spot[1] - now[1]) * (spot[1] - now[1]);
        };
        if (a_to != farSpot && a_to != nearSpot) {
            return;  // not one of the two spots: left as the game asked
        }
        a_to = away(nearSpot) <= away(farSpot) ? nearSpot : farSpot;
    }

    // The game's blinking of a_actor held off / going again. Its face counts the time to the next blink down (stage 0 = waiting);
    // a blink under way is left to end. A new head starts to count anew, so a session calls it each frame.
    // False: no face, or a blink under way.
    bool HoldBlink(RE::Actor* a_actor, bool a_hold)
    {
        auto face = a_actor ? a_actor->GetFaceGenAnimationData() : nullptr;
        if (!face) {
            return false;
        }
        const auto stage = *reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const std::byte*>(face) + 0x200);
        if (stage != 0) {
            return false;
        }
        face->blinkDelay = a_hold ? 100000.0f : 1.0f;  // seconds
        return true;
    }

    // The same for an actor frozen with the hotkey: tried until no blink is under way (1 s at most).
    void HoldBlinkSoon(RE::ActorHandle a_actor, bool a_hold, int a_tries)
    {
        SKSE::GetTaskInterface()->AddTask([a_actor, a_hold, a_tries]() {
            auto actor = a_actor.get();
            if (!actor || HoldBlink(actor.get(), a_hold) || a_tries <= 0) {
                return;
            }
            std::thread([a_actor, a_hold, a_tries]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                HoldBlinkSoon(a_actor, a_hold, a_tries - 1);
            }).detach();
        });
    }

    // The menu's AdvanceMovie: the camera move it asks for after a sex / race change keeps the zoom.
    struct MenuAdvanceMovie
    {
        static void Thunk(void* a_menu, float a_interval, std::uint32_t a_time)
        {
            MenuHoldFrame();
            FixListRedraws();
            AddTabSearch();
            FollowCameraHeight();
            HeadFrame();
            auto from = reinterpret_cast<void**>(Addr::Game(kCameraMoveFrom));
            auto to = reinterpret_cast<void**>(Addr::Game(kCameraMoveTo));
            const bool askedBefore = *from || *to;
            Original(a_menu, a_interval, a_time);
            if (!g_active.load()) {
                HoldPlayerHair();
            } else {
                WatchBodyFromFace();
                WatchBakedHair();
                NoteHairPicked();
                SkinHair::Follow(SessionNpc().get());
                SkinHorns::Follow(SessionNpc().get());
                HoldBlink(SessionNpc().get(), true);  // eyes stay open while it is edited
            }
            UnisexFrame();
            PartColoursFrame();  // after everything that puts the hair colour on
            if (const auto until = g_cameraHoldUntil.load(); !askedBefore && (*from || *to) && g_active.load() && until != 0 && NowMs() <= until) {
                KeepCameraZoom(*from, *to);
                logger::info("RealMenu: RaceMenu's camera aimed at its head again after the sex / race change");
            }
            OffsetAskedMove(*from, *to);
        }
        static inline void (*Original)(void*, float, std::uint32_t) = nullptr;
        static constexpr std::uintptr_t kCameraMoveFrom = 0x31AF138;  // camera move request: from-point pointer
        static constexpr std::uintptr_t kCameraMoveTo = 0x31AF140;    // camera move request: to-point pointer
    };

    // Hooks the menu's AdvanceMovie (9514B0, MinHook, bytes checked).
    void HookMenuAdvanceMovie()
    {
        constexpr std::uintptr_t kMenuAdvanceMovie = 0x9514B0;
        const auto               target = reinterpret_cast<void*>(Addr::Game(kMenuAdvanceMovie));
        const auto               bytes = Hex(Addr::Expect(kMenuAdvanceMovie, "488bc457" "4881ecb0000000"));
        const auto               init = MH_Initialize();
        if (std::memcmp(target, bytes.data(), bytes.size()) != 0 || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(target, reinterpret_cast<void*>(&MenuAdvanceMovie::Thunk), reinterpret_cast<void**>(&MenuAdvanceMovie::Original)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            logger::warn("RealMenu: menu AdvanceMovie not hooked - an NPC's camera does not follow its height / a sex or race change");
        }
    }

    void HoldMenuCamera(int a_ms)
    {
        if (g_active.load()) {
            g_cameraHoldUntil = NowMs() + a_ms;
        }
    }
}
