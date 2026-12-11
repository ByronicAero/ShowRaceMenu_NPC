// Teleport - the Logging page's right-click Teleport to Me / Teleport to Actor (0.4.212, user).
// 0.4.213 (user: use the improved summon of Lazy Followers NG, LF.cpp SummonTo / FreeSpot / Redress / SummonUntilArrived):
//  - a loaded actor is disabled for the move and enabled at its new place: a MoveTo of a loaded actor drags its body
//    physics (CBPC / SMP bones) along the jump; Disable + Enable gives a fresh 3D with fresh physics. Not loaded: moved only.
//  - where it lands: 120 units in front of the target, else the first point around it (40 degree steps, left / right)
//    with no other loaded actor within 70 units; a spot picked in the last 5 s counts as taken (several actors at once).
//  - the new 3D loses the armor / weapons it wore (LF NG (142)): what it wears (playable items) is remembered before the
//    move and put back once it has 3D again (checked 4x a second, 10 s at most).
//  - not next to you after the move (another cell, not placed yet): moved again, 0.25 s apart, 8 times at most.
// Every Papyrus step runs after the previous one returned (Papyrus::Chain).
// 0.4.214 (user): Send Back - before an actor's first Teleport to Me an XMarker is placed where she stands (PlaceAtMe,
// persistent); Send Back moves her there the same way (disable / move / enable, re-dress) and deletes the marker.
// No marker known (not teleported since the game started): her own editor location (MoveToMyEditorLocation).
// 0.4.218 (user: Reaver Vanguard still not brought; 0.4.217 log: position and cell exactly the same before and after
// every try, no Papyrus warning - the script MoveTo ran and left her where she was; seen on Dragonborn's Reavers in
// unloaded Solstheim cells / interiors, while other unloaded NPCs moved): a try that left her where she was is followed
// by the engine's own move (TESObjectREFR::MoveTo_Impl, ID 56626 = RVA A447F0 on 1.6.1170 - what CommonLib's MoveTo
// calls) to the same spot next to you.
// 0.4.223 (user): Send Back the same way - the spot (marker, else her editor location) is read before the move; a try
// that left her where she was is followed by the engine's move to it.
// 0.4.272 (user 2026-12-03: 'add back that function we had before' - 0.4.263's, reverted with it): BringThen - Teleport
// to Me, wait for her 3D, run the action (RaceMenu on her), then Send Back once RaceMenu on her closed.

#include "Teleport.h"

#include "Logging.h"
#include "Papyrus.h"
#include "RealMenu.h"

#include <future>

namespace Teleport
{
    namespace
    {
        constexpr float kFront = 120.0f;
        constexpr float kClearance = 70.0f;
        constexpr float kDeg = 3.14159265f / 180.0f;
        constexpr int   kTries = 8;

        // A spot picked lately (the actor sent there may not have arrived yet). Main thread only.
        struct TakenSpot
        {
            RE::NiPoint3                          pos;
            std::chrono::steady_clock::time_point until;
        };
        std::vector<TakenSpot> g_takenSpots;

        constexpr RE::FormID kXMarker = 0x3B;  // Skyrim.esm XMarker (static)

        std::mutex                                 g_homeLock;
        std::unordered_map<RE::FormID, RE::FormID> g_homes;  // 0.4.214: actor ref -> marker where she stood before Teleport to Me
        std::set<RE::FormID>                       g_placed;  // 0.5.41: actors PlaceAtPlayer made this game run (main thread)

        // A Papyrus call that needs no answer.
        void NoAnswer(const Papyrus::Variable&) {}

        // Runs a_fn on the main thread a_seconds from now.
        void Later(float a_seconds, std::function<void()> a_fn)
        {
            std::thread([a_seconds, fn = std::move(a_fn)]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(a_seconds * 1000.0f)));
                SKSE::GetTaskInterface()->AddTask(fn);
            }).detach();
        }

        // The actor's name for the log.
        std::string Name(RE::TESObjectREFR* a_ref)
        {
            const char* n = a_ref ? a_ref->GetDisplayFullName() : nullptr;
            return n && n[0] ? std::string(n) : std::format("{:08X}", a_ref ? a_ref->GetFormID() : 0);
        }

        // Distance from a_point to the closest loaded actor (the player included, a_self not).
        float NearestOther(RE::TESObjectREFR* a_self, const RE::NiPoint3& a_point)
        {
            float best = 1.0e9f;
            auto  check = [&](RE::Actor* a_other) {
                if (!a_other || a_other == a_self || a_other->IsDisabled() || !a_other->Is3DLoaded()) {
                    return;
                }
                best = std::min(best, a_other->GetPosition().GetDistance(a_point));
            };
            check(RE::PlayerCharacter::GetSingleton());
            if (auto pl = RE::ProcessLists::GetSingleton()) {
                for (auto& h : pl->highActorHandles) {
                    if (auto other = h.get()) {
                        check(other.get());
                    }
                }
            }
            return best;
        }

        // Main thread: where a_mover lands next to a_target, as an offset from it (dx, dy).
        std::pair<float, float> FreeSpot(RE::TESObjectREFR* a_mover, RE::TESObjectREFR* a_target)
        {
            const float facing = a_target->GetAngleZ();  // radians, 0 = north (+Y), clockwise
            const auto  base = a_target->GetPosition();
            const auto  now = std::chrono::steady_clock::now();
            std::erase_if(g_takenSpots, [now](const TakenSpot& t) { return t.until < now; });
            std::pair<float, float> pick{ kFront * std::sin(facing), kFront * std::cos(facing) };  // all taken: in front
            for (int deg : { 0, -40, 40, -80, 80, -120, 120 }) {
                const float        ang = facing + deg * kDeg;
                const float        dx = kFront * std::sin(ang);
                const float        dy = kFront * std::cos(ang);
                const RE::NiPoint3 p(base.x + dx, base.y + dy, base.z);
                const bool         reserved = std::ranges::any_of(g_takenSpots, [&p](const TakenSpot& t) { return t.pos.GetDistance(p) < kClearance; });
                if (!reserved && NearestOther(a_mover, p) >= kClearance) {
                    pick = { dx, dy };
                    break;
                }
            }
            g_takenSpots.push_back({ RE::NiPoint3(base.x + pick.first, base.y + pick.second, base.z), now + std::chrono::seconds(5) });
            return pick;
        }

        // The playable armor / weapons / ammo a_actor wears now.
        std::vector<RE::FormID> WornIds(RE::Actor* a_actor)
        {
            std::vector<RE::FormID> out;
            auto inv = a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return (a_obj.IsArmor() || a_obj.IsWeapon() || a_obj.IsAmmo()) && a_obj.GetPlayable(); });
            for (auto& [obj, data] : inv) {
                if (obj && data.second && data.second->IsWorn()) {
                    out.push_back(obj->GetFormID());
                }
            }
            return out;
        }

        // Main thread: puts a_ids back on once the actor has 3D again (only items she still has and does not wear).
        void Redress(RE::ActorHandle a_handle, std::vector<RE::FormID> a_ids, int a_tries)
        {
            auto ptr = a_handle.get();
            auto actor = ptr.get();
            if (!actor || a_ids.empty()) {
                return;
            }
            if (!actor->Is3DLoaded() || actor->IsDisabled()) {
                if (a_tries > 0) {
                    Later(0.25f, [a_handle, ids = std::move(a_ids), a_tries]() { Redress(a_handle, ids, a_tries - 1); });
                }
                return;
            }
            auto       mgr = RE::ActorEquipManager::GetSingleton();
            const auto worn = WornIds(actor);
            auto       inv = actor->GetInventory();
            int        n = 0;
            for (auto id : a_ids) {
                auto obj = RE::TESForm::LookupByID<RE::TESBoundObject>(id);
                if (!mgr || !obj || std::ranges::find(worn, id) != worn.end()) {
                    continue;
                }
                if (auto it = inv.find(obj); it == inv.end() || it->second.first <= 0) {
                    continue;
                }
                mgr->EquipObject(actor, obj, nullptr, 1, nullptr, false, false, false, true);
                ++n;
            }
            if (n) {
                logger::info("Teleport: {} - {} of {} worn item(s) put back on", Name(actor), n, a_ids.size());
            }
        }

        // 0.4.217 (user: Reaver Vanguard never arrived, 8 tries x 3; Frida: alive, not disabled, persistent, in unloaded
        // Dragonborn cells): where an actor is, for the log - cell (interior / worldspace), position, distance to you,
        // 3D, disabled, dead, enable parent.
        std::string StateText(RE::Actor* a_actor)
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            auto cell = a_actor->GetParentCell();
            auto ws = a_actor->GetWorldspace();
            auto pcell = player ? player->GetParentCell() : nullptr;
            std::string parent = "none";
            if (auto extra = a_actor->extraList.GetByType<RE::ExtraEnableStateParent>()) {
                auto ref = extra->parent.get();
                parent = ref ? std::format("{:08X}{}", ref->GetFormID(), ref->IsDisabled() ? " (disabled)" : "") : "gone";
            }
            const auto pos = a_actor->GetPosition();
            return std::format("cell {:08X}{} worldspace {:08X} pos {:.0f} {:.0f} {:.0f}, {:.0f} units from you (your cell {:08X}), 3D {}, disabled {}, dead {}, enable parent {}",
                cell ? cell->GetFormID() : 0, cell && cell->IsInteriorCell() ? " (interior)" : "", ws ? ws->GetFormID() : 0, pos.x, pos.y, pos.z,
                player ? pos.GetDistance(player->GetPosition()) : 0.0f, pcell ? pcell->GetFormID() : 0, a_actor->Is3DLoaded(),
                a_actor->IsDisabled(), a_actor->IsDead(), parent);
        }

        // Where an actor stands (to see whether a try moved her at all).
        struct Spot
        {
            RE::TESObjectCELL* cell = nullptr;
            RE::NiPoint3       pos;
        };
        Spot SpotOf(RE::Actor* a_actor) { return { a_actor->GetParentCell(), a_actor->GetPosition() }; }
        bool Unmoved(RE::Actor* a_actor, const Spot& a_before)
        {
            return a_actor->GetParentCell() == a_before.cell && a_actor->GetPosition().GetDistance(a_before.pos) < 1.0f;
        }

        // Main thread (0.4.218): the engine's own move (TESObjectREFR::MoveTo_Impl) of a_ref into a_cell / a_world at a_pos.
        void EngineMove(RE::TESObjectREFR* a_ref, const RE::ObjectRefHandle& a_target, RE::TESObjectCELL* a_cell, RE::TESWorldSpace* a_world,
            const RE::NiPoint3& a_pos, const RE::NiPoint3& a_rot)
        {
            using MoveFn = void (*)(RE::TESObjectREFR*, const RE::ObjectRefHandle&, RE::TESObjectCELL*, RE::TESWorldSpace*, const RE::NiPoint3&,
                const RE::NiPoint3&);
            static REL::Relocation<MoveFn> move{ REL::RelocationID(56227, 56626) };
            move(a_ref, a_target, a_cell, a_world, a_pos, a_rot);
        }

        // Main thread (0.4.218): the engine's own move of a_actor to the player + (dx, dy), facing the way she faced.
        void EngineMoveToPlayer(RE::Actor* a_actor, float a_dx, float a_dy)
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->GetParentCell()) {
                return;
            }
            auto pos = player->GetPosition();
            pos.x += a_dx;
            pos.y += a_dy;
            EngineMove(a_actor, player->GetHandle(), player->GetParentCell(), player->GetWorldspace(), pos, a_actor->data.angle);
        }

        // 0.4.223: where Send Back takes her - cell (interior or exterior), worldspace, position, rotation.
        struct Place
        {
            bool               ok = false;
            RE::TESObjectCELL* cell = nullptr;
            RE::TESWorldSpace* world = nullptr;
            RE::NiPoint3       pos;
            RE::NiPoint3       rot;
        };

        // The exterior cell of a_world at a_pos (its cell map, 4096 units a cell); else the worldspace's persistent cell.
        RE::TESObjectCELL* CellAt(RE::TESWorldSpace* a_world, const RE::NiPoint3& a_pos)
        {
            if (!a_world) {
                return nullptr;
            }
            const RE::CellID id(static_cast<std::int16_t>(std::floor(a_pos.y / 4096.0f)), static_cast<std::int16_t>(std::floor(a_pos.x / 4096.0f)));
            if (auto it = a_world->cellMap.find(id); it != a_world->cellMap.end() && it->second) {
                return it->second;
            }
            return a_world->persistentCell;
        }

        // Main thread (0.4.223): the marker's spot, else a_actor's editor location (GetEditorLocation).
        Place PlaceFor(RE::Actor* a_actor, RE::TESObjectREFR* a_marker)
        {
            Place out;
            if (a_marker) {
                out.cell = a_marker->GetParentCell();
                out.world = a_marker->GetWorldspace();
                out.pos = a_marker->GetPosition();
                out.rot = a_actor->data.angle;
                out.ok = out.cell != nullptr;
                return out;
            }
            RE::TESForm* worldOrCell = nullptr;
            if (!a_actor->GetEditorLocation(out.pos, out.rot, worldOrCell, nullptr) || !worldOrCell) {
                return out;
            }
            if (auto cell = worldOrCell->As<RE::TESObjectCELL>()) {
                out.cell = cell;
                out.world = cell->IsInteriorCell() ? nullptr : cell->GetRuntimeData().worldSpace;
            } else if (auto world = worldOrCell->As<RE::TESWorldSpace>()) {
                out.world = world;
                out.cell = CellAt(world, out.pos);
            }
            out.ok = out.cell != nullptr;
            return out;
        }

        // a_actor is in the player's cell / worldspace and within ~14 m.
        bool NextToPlayer(RE::Actor* a_actor)
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            if (!a_actor || !player) {
                return false;
            }
            const bool sameSpace = a_actor->GetParentCell() == player->GetParentCell() ||
                                   (a_actor->GetWorldspace() && a_actor->GetWorldspace() == player->GetWorldspace());
            return sameSpace && a_actor->GetPosition().GetDistance(player->GetPosition()) < 1000.0f;
        }

        // The marker kept for a_actor (0 = none).
        RE::FormID HomeOf(RE::FormID a_actor)
        {
            std::lock_guard lock(g_homeLock);
            const auto      it = g_homes.find(a_actor);
            return it != g_homes.end() ? it->second : 0;
        }

        // Chain steps: a loaded actor disabled, a_move, enabled again (LF NG: fresh 3D, fresh body physics).
        void AddBlinkMove(Papyrus::Chain& a_chain, RE::Actor* a_actor, bool a_blink, Papyrus::Chain::Step a_move)
        {
            if (a_blink) {
                a_chain.Then([a_actor](Papyrus::Done d) { return Papyrus::CallMethod(a_actor, "ObjectReference", "Disable", d, false); });
            }
            a_chain.Then(std::move(a_move));
            if (a_blink) {
                a_chain.Then([a_actor](Papyrus::Done d) { return Papyrus::CallMethod(a_actor, "ObjectReference", "Enable", d, false); });
            }
        }

        // Main thread (0.4.214): one actor back to her marker (deleted after) or, with none, her editor location.
        void SendBackOne(RE::Actor* a_actor)
        {
            const RE::FormID markerId = HomeOf(a_actor->GetFormID());
            // 0.5.41 (user video 2026-12-10 05-40-42: Bagrak sent back, then next to you again): an actor made while playing
            // (FF... reference) has no editor location - the move went nowhere. One this plugin placed (its record had no
            // actor) is taken out of the game again; any other one stays where it is (another mod's actor).
            if (!markerId && (a_actor->GetFormID() >> 24) == 0xFF) {
                if (g_placed.erase(a_actor->GetFormID()) > 0) {
                    const auto name = Name(a_actor);
                    auto       chain = Papyrus::Chain::Make();
                    chain->Then([a_actor](Papyrus::Done d) { return Papyrus::CallMethod(a_actor, "ObjectReference", "Disable", d, false); });
                    chain->Then([a_actor](Papyrus::Done d) { return Papyrus::CallMethod(a_actor, "ObjectReference", "Delete", d); });
                    chain->Run();
                    logger::info("Teleport: Send Back - {}: placed by Teleport to Me (its record had no actor) - taken out of the game again", name);
                    RE::DebugNotification(std::format("ShowRaceMenu NPC: {} removed (it had no place in the game)", name).c_str());
                    Logging::RescanSoon(2000);
                } else {
                    logger::info("Teleport: Send Back - {}: made while playing, no place of its own and no spot kept - left where it is", Name(a_actor));
                    RE::DebugNotification(std::format("ShowRaceMenu NPC: {} has no place to go back to", Name(a_actor)).c_str());
                }
                return;
            }
            auto             marker = markerId ? RE::TESForm::LookupByID<RE::TESObjectREFR>(markerId) : nullptr;
            const bool       blink = !a_actor->IsDisabled() && a_actor->Is3DLoaded();
            auto             worn = blink ? WornIds(a_actor) : std::vector<RE::FormID>{};
            const auto       place = PlaceFor(a_actor, marker);  // 0.4.223: for the engine's move, if needed
            const auto       before = SpotOf(a_actor);
            auto             chain = Papyrus::Chain::Make();
            if (marker) {
                AddBlinkMove(*chain, a_actor, blink, [a_actor, marker](Papyrus::Done d) {
                    return Papyrus::CallMethod(a_actor, "ObjectReference", "MoveTo", d, marker, 0.0f, 0.0f, 0.0f, true);
                });
                chain->Then([marker](Papyrus::Done d) { return Papyrus::CallMethod(marker, "ObjectReference", "Delete", d); });
            } else {
                AddBlinkMove(*chain, a_actor, blink, [a_actor](Papyrus::Done d) {
                    return Papyrus::CallMethod(a_actor, "ObjectReference", "MoveToMyEditorLocation", d);
                });
            }
            const auto handle = a_actor->GetHandle();
            const auto actorId = a_actor->GetFormID();
            chain->ThenDo([handle, actorId, worn = std::move(worn), toMarker = marker != nullptr, blink, place, before]() {
                {
                    std::lock_guard lock(g_homeLock);
                    if (toMarker) {
                        g_homes.erase(actorId);
                    }
                }
                SKSE::GetTaskInterface()->AddTask([handle, worn, toMarker, blink, place, before]() {
                    auto p = handle.get();
                    if (auto a = p.get(); a && Unmoved(a, before) && place.ok) {  // 0.4.223: the script move did nothing
                        logger::info("Teleport: Send Back - {}: the script move left it where it was; moved with the engine's own move "
                                     "(cell {:08X}, worldspace {:08X})",
                            Name(a), place.cell->GetFormID(), place.world ? place.world->GetFormID() : 0);
                        EngineMove(a, RE::ObjectRefHandle{}, place.cell, place.world, place.pos, place.rot);
                    }
                    if (auto a = p.get()) {
                        logger::info("Teleport: Send Back - {} {}{}", Name(a), toMarker ? "back where it stood before Teleport to Me" : "to its own editor location (no spot kept)",
                            blink ? " (disabled for the move)" : "");
                    }
                    Redress(handle, worn, 40);
                });
            });
            chain->Run();
        }

        // Main thread: one actor to the player (LF NG SummonTo). a_worn: what she wore before the first try (kept over retries).
        void Summon(RE::ActorHandle a_handle, int a_tries, std::vector<RE::FormID> a_worn)
        {
            auto ptr = a_handle.get();
            auto actor = ptr.get();
            auto player = RE::PlayerCharacter::GetSingleton();
            if (!actor || !player || actor == player) {
                return;
            }
            const auto  spot = FreeSpot(actor, player);
            const float dx = spot.first;
            const float dy = spot.second;
            const bool  blink = !actor->IsDisabled() && actor->Is3DLoaded();
            if (blink && a_worn.empty()) {
                a_worn = WornIds(actor);
            }
            if (a_tries == kTries) {
                logger::info("Teleport to Me: {} before the move - {}", Name(actor), StateText(actor));  // 0.4.217
            }
            const auto before = SpotOf(actor);  // 0.4.218
            auto chain = Papyrus::Chain::Make();
            // 0.4.214: her spot before the first move (Send Back); a spot already kept stays (teleported again)
            auto xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
            if (a_tries == kTries && xmarker && !HomeOf(actor->GetFormID())) {
                const auto actorId = actor->GetFormID();
                chain->Then([actor, actorId, xmarker](Papyrus::Done d) {
                    return Papyrus::CallMethod(actor, "ObjectReference", "PlaceAtMe",
                        [actorId, d](const Papyrus::Variable& a_result) {
                            auto marker = a_result.Unpack<RE::TESObjectREFR*>();
                            if (marker) {
                                std::lock_guard lock(g_homeLock);
                                g_homes[actorId] = marker->GetFormID();
                            }
                            d(a_result);
                        },
                        static_cast<RE::TESForm*>(xmarker), 1, true, false);
                });
            }
            AddBlinkMove(*chain, actor, blink, [actor, player, dx, dy](Papyrus::Done d) {
                return Papyrus::CallMethod(actor, "ObjectReference", "MoveTo", d, static_cast<RE::TESObjectREFR*>(player), dx, dy, 0.0f, true);
            });
            chain->ThenDo([a_handle, a_tries, worn = std::move(a_worn), blink, before, dx, dy]() {
                SKSE::GetTaskInterface()->AddTask([a_handle, a_tries, worn, blink, before, dx, dy]() {
                    auto p = a_handle.get();
                    auto a = p.get();
                    if (!a) {
                        return;
                    }
                    if (!NextToPlayer(a) && Unmoved(a, before)) {  // 0.4.218: the script MoveTo did nothing - the engine's own move
                        logger::info("Teleport: {} - the script MoveTo left it where it was; moved with the engine's own move", Name(a));
                        EngineMoveToPlayer(a, dx, dy);
                    }
                    if (!NextToPlayer(a)) {
                        if (a_tries > 0) {
                            logger::info("Teleport: {} is not next to you yet - moving again{}", Name(a),
                                a_tries == kTries ? " - " + StateText(a) : std::string());  // 0.4.217: state after the first move
                            Later(0.25f, [a_handle, a_tries, worn]() { Summon(a_handle, a_tries - 1, worn); });
                        } else {
                            logger::warn("Teleport: {} could not be brought to you - {}", Name(a), StateText(a));  // 0.4.217
                        }
                        return;
                    }
                    auto pl = RE::PlayerCharacter::GetSingleton();
                    logger::info("Teleport to Me: {} - {:.0f} units from you{}", Name(a), pl ? a->GetPosition().GetDistance(pl->GetPosition()) : 0.0f,
                        blink ? " (disabled for the move)" : "");
                    Redress(a_handle, worn, 40);
                });
            });
            chain->Run();
        }
    }

    void PlaceAtPlayer(std::vector<RE::FormID> a_bases)
    {
        if (a_bases.empty()) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([a_bases]() {
            auto player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            for (const auto id : a_bases) {
                auto npc = RE::TESForm::LookupByID<RE::TESNPC>(id);
                auto placed = npc ? player->PlaceObjectAtMe(npc, false) : RE::NiPointer<RE::TESObjectREFR>();
                if (placed) {
                    g_placed.insert(placed->GetFormID());  // 0.5.41: Send Back takes it out again
                }
                logger::info("Teleport: {} [{:08X}] had no actor in the game - {}", npc && npc->GetFullName() ? npc->GetFullName() : "?", id,
                    placed ? std::format("a new one placed next to you ({:08X})", placed->GetFormID()) : std::string("could not be placed"));
            }
            Logging::RescanSoon(2000);
        });
    }

    void ToPlayer(std::vector<RE::FormID> a_refs)
    {
        SKSE::GetTaskInterface()->AddTask([refs = std::move(a_refs)]() {
            for (auto id : refs) {
                if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                    Summon(actor->GetHandle(), kTries, {});
                }
            }
            Logging::RescanSoon(2000);
        });
    }

    void SendBack(std::vector<RE::FormID> a_refs)
    {
        SKSE::GetTaskInterface()->AddTask([refs = std::move(a_refs)]() {
            auto player = RE::PlayerCharacter::GetSingleton();
            for (auto id : refs) {
                if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor != player) {
                    SendBackOne(actor);
                }
            }
            Logging::RescanSoon(2000);
        });
    }

    bool HasSpot(RE::FormID a_ref)
    {
        return HomeOf(a_ref) != 0;
    }

    void PlayerTo(RE::FormID a_ref)
    {
        SKSE::GetTaskInterface()->AddTask([a_ref]() {
            auto player = RE::PlayerCharacter::GetSingleton();
            auto actor = RE::TESForm::LookupByID<RE::Actor>(a_ref);
            if (!player || !actor || actor == player) {
                return;
            }
            const auto spot = FreeSpot(player, actor);
            logger::info("Teleport to Actor: {}", Name(actor));
            Papyrus::CallMethod(player, "ObjectReference", "MoveTo", NoAnswer, static_cast<RE::TESObjectREFR*>(actor), spot.first, spot.second, 0.0f, false);
            Logging::RescanSoon(2000);
        });
    }

    void BringThen(RE::FormID a_ref, std::function<void(RE::Actor*)> a_then, int a_sendBackSeconds, std::string a_what)
    {
        logger::info("Teleport: {:08X} not near you - brought here for {}", a_ref, a_what);
        ToPlayer({ a_ref });
        std::thread([a_ref, a_then = std::move(a_then), a_sendBackSeconds, a_what]() {
            for (int i = 0; i < 60; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                auto loaded = std::make_shared<std::promise<bool>>();  // shared: a late answer after a timeout stays valid
                auto answer = loaded->get_future();
                SKSE::GetTaskInterface()->AddTask([a_ref, loaded]() {
                    auto actor = RE::TESForm::LookupByID<RE::Actor>(a_ref);
                    auto player = RE::PlayerCharacter::GetSingleton();
                    // near you (outdoors she can land in the next cell - so distance, not the cell)
                    loaded->set_value(actor && player && actor->Is3DLoaded() && actor->GetWorldspace() == player->GetWorldspace() &&
                                      actor->GetPosition().GetDistance(player->GetPosition()) < 1500.0f);
                });
                if (answer.wait_for(std::chrono::seconds(5)) != std::future_status::ready || !answer.get()) {
                    continue;
                }
                std::this_thread::sleep_for(std::chrono::seconds(1));  // her 3D settles (re-dress, head) first
                SKSE::GetTaskInterface()->AddTask([a_ref, a_then, a_what]() {
                    if (auto actor = RE::TESForm::LookupByID<RE::Actor>(a_ref); actor && actor->Is3DLoaded()) {
                        logger::info("Teleport: {} [{:08X}] here - {}", actor->GetDisplayFullName(), a_ref, a_what);
                        a_then(actor);
                    }
                });
                if (a_sendBackSeconds > 0) {
                    std::this_thread::sleep_for(std::chrono::seconds(a_sendBackSeconds));
                    logger::info("Teleport: {:08X} - {} done, sent back", a_ref, a_what);
                    SendBack({ a_ref });
                } else if (a_sendBackSeconds < 0) {
                    // RaceMenu on her: wait until it opened (10 s at most), then until it closed, then 2 s
                    int waited = 0;
                    for (; waited < 40 && !RealMenu::Active(); ++waited) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(250));
                    }
                    if (!RealMenu::Active()) {
                        logger::info("Teleport: {:08X} - RaceMenu did not open on it, sent back", a_ref);
                        SendBack({ a_ref });
                        return;
                    }
                    while (RealMenu::Active()) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    }
                    std::this_thread::sleep_for(std::chrono::seconds(2));
                    logger::info("Teleport: {:08X} - RaceMenu on it closed, sent back", a_ref);
                    SendBack({ a_ref });
                }
                return;
            }
            logger::warn("Teleport: {:08X} could not be brought here within 15 s - {} not done", a_ref, a_what);
            SKSE::GetTaskInterface()->AddTask([]() { RE::DebugNotification("ShowRaceMenu NPC: the NPC could not be brought here - nothing done"); });
        }).detach();
    }
}
