// Teleport - the Logging page's right-click Teleport to Me / Teleport to Actor (0.4.212, user).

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
        std::unordered_map<RE::FormID, RE::FormID> g_homes;  // actor ref -> marker where she stood before Teleport to Me
        // Actors being sent back now, and until when that counts at the latest (an answer that never comes). Main thread only.
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_leaving;
        std::map<RE::FormID, RE::FormID>           g_placed;  // actors this plugin placed -> their NPC record; in the save too. Under g_homeLock

        // a_actor is a copy this plugin placed; it is forgotten then (it is about to go).
        bool TakePlaced(RE::Actor* a_actor)
        {
            std::lock_guard lock(g_homeLock);
            const auto      it = g_placed.find(a_actor->GetFormID());
            if (it == g_placed.end()) {
                return false;
            }
            const auto base = a_actor->GetActorBase();
            const bool same = base && base->GetFormID() == it->second;  // else the game gave its ID to another one
            g_placed.erase(it);
            return same;
        }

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

        // Where Send Back takes her - cell (interior or exterior), worldspace, position, rotation.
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
                a_chain.Then([a_actor](Papyrus::Done d) {
                    RealMenu::EyesAfterReload(a_actor->GetHandle(), 40);
                    return Papyrus::CallMethod(a_actor, "ObjectReference", "Enable", d, false);
                });
            }
        }

        // Main thread (0.4.214): one actor back to her marker (deleted after) or, with none, her editor location.
        void SendBackOne(RE::Actor* a_actor)
        {
            if (RealMenu::IsEditing(a_actor->GetFormID())) {
                logger::info("Teleport: Send Back - {}: RaceMenu is open on it, left here", Name(a_actor));
                return;
            }
            g_leaving[a_actor->GetFormID()] = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            const RE::FormID markerId = HomeOf(a_actor->GetFormID());
            // An actor made while playing
            // (FF... reference) has no editor location - the move went nowhere. One this plugin placed (its record had no
            // actor) is taken out of the game again; any other one stays where it is (another mod's actor).
            if (!markerId && (a_actor->GetFormID() >> 24) == 0xFF) {
                if (TakePlaced(a_actor)) {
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
            const auto       place = PlaceFor(a_actor, marker);  // for the engine's move, if needed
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
                SKSE::GetTaskInterface()->AddTask([handle, actorId, worn, toMarker, blink, place, before]() {
                    g_leaving.erase(actorId);
                    auto p = handle.get();
                    if (auto a = p.get(); a && Unmoved(a, before) && place.ok) {  // the script move did nothing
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

        // How high the actor's head is above its feet, for its size (standing: about 120). None without a loaded head bone.
        std::optional<float> HeadHeight(RE::Actor* a_actor)
        {
            auto root = a_actor->Get3D(false);
            auto head = root ? root->GetObjectByName("NPC Head [Head]") : nullptr;
            if (!head || root->world.scale <= 0.0f) {
                return std::nullopt;
            }
            return (head->world.translate.z - a_actor->GetPosition().z) / root->world.scale;
        }

        // Main thread, after a move to the player: a person who arrives asleep, in furniture or fallen over (an actor moved while not
        // loaded keeps that) is stood up - out of the furniture, else 3D and physics made new (disabled + enabled once).
        void StandAfterMove(RE::ActorHandle a_handle, int a_tries, bool a_renewed)
        {
            Later(0.5f, [a_handle, a_tries, a_renewed]() {
                auto p = a_handle.get();
                auto actor = p.get();
                if (!actor || RealMenu::Active()) {
                    return;
                }
                if (!actor->Is3DLoaded() || actor->IsDisabled()) {
                    if (a_tries > 0) {
                        StandAfterMove(a_handle, a_tries - 1, a_renewed);
                    }
                    return;
                }
                auto state = actor->AsActorState();
                if (actor->IsDead() || state->GetLifeState() != RE::ACTOR_LIFE_STATE::kAlive || !actor->HasKeywordString("ActorTypeNPC") ||
                    RealMenu::IsFrozen(actor->GetFormID())) {
                    return;  // dead, bleeding out, unconscious, an animal, frozen by the user: as it is
                }
                constexpr float kLying = 50.0f;
                const auto      height = HeadHeight(actor);
                const auto      sits = state->GetSitSleepState();
                const auto      knock = state->GetKnockState();
                const bool      used = sits != RE::SIT_SLEEP_STATE::kNormal;
                const bool      down = (height && *height < kLying) || knock != RE::KNOCK_STATE_ENUM::kNormal;
                if (!used && !down) {
                    if (a_renewed) {
                        logger::info("Teleport: {} stands now", Name(actor));
                    }
                    return;
                }
                logger::info("Teleport: {} arrived {} (sit / sleep state {}, knock state {}, head {:.0f} above the feet){}", Name(actor),
                    down ? "lying down" : "in furniture", static_cast<int>(sits), static_cast<int>(knock), height.value_or(-1.0f),
                    a_renewed ? " - still, left as it is" : " - stood up");
                if (a_renewed) {
                    return;
                }
                if (used) {
                    actor->StopInteractingQuick(true);
                }
                if (down) {
                    auto chain = Papyrus::Chain::Make();
                    auto worn = WornIds(actor);
                    AddBlinkMove(*chain, actor, true, [](Papyrus::Done d) {
                        d(Papyrus::Variable{});
                        return true;
                    });
                    chain->ThenDo([a_handle, worn = std::move(worn)]() {
                        SKSE::GetTaskInterface()->AddTask([a_handle, worn]() {
                            Redress(a_handle, worn, 40);
                            StandAfterMove(a_handle, 20, true);
                        });
                    });
                    chain->Run();
                }
            });
        }

        // Main thread: one actor to the player (LF NG SummonTo). a_worn: what she wore before the first try (kept over retries).
        // a_stand: StandAfterMove once it is there (not when something else is done with it right after).
        void Summon(RE::ActorHandle a_handle, int a_tries, std::vector<RE::FormID> a_worn, bool a_stand)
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
                logger::info("Teleport to Me: {} before the move - {}", Name(actor), StateText(actor));
            }
            const auto before = SpotOf(actor);
            auto chain = Papyrus::Chain::Make();
            // Her spot before the first move (Send Back); a spot already kept stays (teleported again)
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
            chain->ThenDo([a_handle, a_tries, worn = std::move(a_worn), blink, before, dx, dy, a_stand]() {
                SKSE::GetTaskInterface()->AddTask([a_handle, a_tries, worn, blink, before, dx, dy, a_stand]() {
                    auto p = a_handle.get();
                    auto a = p.get();
                    if (!a) {
                        return;
                    }
                    if (!NextToPlayer(a) && Unmoved(a, before)) {  // the script MoveTo did nothing - the engine's own move
                        logger::info("Teleport: {} - the script MoveTo left it where it was; moved with the engine's own move", Name(a));
                        EngineMoveToPlayer(a, dx, dy);
                    }
                    if (!NextToPlayer(a)) {
                        if (a_tries > 0) {
                            logger::info("Teleport: {} is not next to you yet - moving again{}", Name(a),
                                a_tries == kTries ? " - " + StateText(a) : std::string());  // state after the first move
                            Later(0.25f, [a_handle, a_tries, worn, a_stand]() { Summon(a_handle, a_tries - 1, worn, a_stand); });
                        } else {
                            logger::warn("Teleport: {} could not be brought to you - {}", Name(a), StateText(a));
                        }
                        return;
                    }
                    auto pl = RE::PlayerCharacter::GetSingleton();
                    logger::info("Teleport to Me: {} - {:.0f} units from you{}", Name(a), pl ? a->GetPosition().GetDistance(pl->GetPosition()) : 0.0f,
                        blink ? " (disabled for the move)" : "");
                    Redress(a_handle, worn, 40);
                    if (a_stand) {
                        StandAfterMove(a_handle, 40, false);
                    }
                });
            });
            chain->Run();
        }
    }

    // Main thread: a new actor of the NPC record a_base next to the player (0 = could not be placed).
    static RE::FormID PlaceOne(RE::PlayerCharacter* a_player, RE::FormID a_base)
    {
        auto npc = RE::TESForm::LookupByID<RE::TESNPC>(a_base);
        auto placed = npc ? a_player->PlaceObjectAtMe(npc, false) : RE::NiPointer<RE::TESObjectREFR>();
        if (placed) {
            const auto      actor = placed->As<RE::Actor>();
            const auto      base = actor ? actor->GetActorBase() : nullptr;  // a record made from a template gets one of its own
            std::lock_guard lock(g_homeLock);
            g_placed[placed->GetFormID()] = base ? base->GetFormID() : a_base;  // Send Back takes it out again
        }
        logger::info("Teleport: {} [{:08X}] had no actor in the game - {}", npc && npc->GetFullName() ? npc->GetFullName() : "?", a_base,
            placed ? std::format("a new one placed next to you ({:08X})", placed->GetFormID()) : std::string("could not be placed"));
        return placed ? placed->GetFormID() : 0;
    }

    void OnSave(SKSE::SerializationInterface* a_intfc)
    {
        std::lock_guard lock(g_homeLock);
        if (g_placed.empty()) {
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_placed.size());
        bool       ok = a_intfc->OpenRecord(kPlacedRecord, 1) && a_intfc->WriteRecordData(&count, sizeof(count));
        for (const auto& [ref, base] : g_placed) {
            ok = ok && a_intfc->WriteRecordData(&ref, sizeof(ref)) && a_intfc->WriteRecordData(&base, sizeof(base));
        }
        if (!ok) {
            logger::warn("Teleport: the copies placed next to you were not written to this save - Send Back won't remove them after you load it");
        }
    }

    void OnLoadRecord(SKSE::SerializationInterface* a_intfc)
    {
        std::lock_guard lock(g_homeLock);
        std::uint32_t   count = 0;
        a_intfc->ReadRecordData(&count, sizeof(count));
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID ref = 0, base = 0;
            if (a_intfc->ReadRecordData(&ref, sizeof(ref)) != sizeof(ref) || a_intfc->ReadRecordData(&base, sizeof(base)) != sizeof(base)) {
                break;
            }
            // a copy's own ID stays (FF...); its record's moves with the load order
            if (base >= 0xFF000000 || a_intfc->ResolveFormID(base, base)) {
                g_placed[ref] = base;
            }
        }
        logger::info("Teleport: {} placed copies known from this save", g_placed.size());
    }

    void OnRevert()
    {
        std::lock_guard lock(g_homeLock);
        g_placed.clear();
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
                PlaceOne(player, id);
            }
            Logging::RescanSoon(2000);
        });
    }

    bool IsDeadBody(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return false;
        }
        // the flag stays on one that was brought back to life: only asked while it is not loaded
        return a_actor->IsDead() || (!a_actor->Is3DLoaded() && (a_actor->GetFormFlags() & RE::Actor::RecordFlags::kStartsDead) != 0);
    }

    void ToPlayer(std::vector<RE::FormID> a_refs, bool a_stand)
    {
        SKSE::GetTaskInterface()->AddTask([refs = std::move(a_refs), a_stand]() {
            for (auto id : refs) {
                auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!actor) {
                    continue;
                }
                if (a_stand && IsDeadBody(actor)) {  // died after the list was made
                    logger::info("Teleport to Me: {} [{:08X}] is dead - left where it is", Name(actor), id);
                    RE::DebugNotification(std::format("ShowRaceMenu NPC: {} is dead and stays where it is", Name(actor)).c_str());
                    continue;
                }
                Summon(actor->GetHandle(), kTries, {}, a_stand);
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

    bool IsLeaving(RE::FormID a_ref)
    {
        const auto it = g_leaving.find(a_ref);
        return it != g_leaving.end() && std::chrono::steady_clock::now() < it->second;
    }

    bool HasNoPlace(RE::FormID a_ref)
    {
        if (a_ref < 0xFF000000 || HomeOf(a_ref)) {
            return false;
        }
        std::lock_guard lock(g_homeLock);
        return !g_placed.contains(a_ref);
    }

    void Remove(std::vector<RE::FormID> a_refs)
    {
        SKSE::GetTaskInterface()->AddTask([refs = std::move(a_refs)]() {
            for (const auto id : refs) {
                const auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                const auto base = actor ? actor->GetActorBase() : nullptr;
                if (!base || actor->IsPlayerRef() || !HasNoPlace(id) || RealMenu::IsEditing(id)) {
                    logger::info("Teleport: {:08X} not removed (gone, has a place now, or RaceMenu is open on it)", id);
                    continue;
                }
                logger::info("Teleport: {} [{:08X}] - the user said Yes to removing it", Name(actor), id);
                {
                    std::lock_guard lock(g_homeLock);
                    g_placed[id] = base->GetFormID();
                }
                SendBackOne(actor);
            }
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

    void PlaceThen(RE::FormID a_base, std::function<void(RE::Actor*)> a_then, int a_sendBackSeconds, std::string a_what)
    {
        SKSE::GetTaskInterface()->AddTask([a_base, a_then = std::move(a_then), a_sendBackSeconds, a_what = std::move(a_what)]() {
            auto       player = RE::PlayerCharacter::GetSingleton();
            const auto ref = player ? PlaceOne(player, a_base) : 0;
            if (!ref) {
                RE::DebugNotification("ShowRaceMenu NPC: couldn't bring that NPC here");
                return;
            }
            Logging::RescanSoon(2000);
            BringThen(ref, a_then, a_sendBackSeconds, a_what, true);
        });
    }

    static std::atomic<int> g_hidden{ 0 };  // hidden copies in the game

    int HiddenCopies() { return g_hidden.load(); }

    // Main thread, once a second: the hidden copy a_id of a_base is deleted once the game ran for a_seconds.
    static void EndHiddenCopy(RE::FormID a_id, RE::FormID a_base, int a_seconds)
    {
        Later(1.0f, [a_id, a_base, a_seconds]() {
            const auto ui = RE::UI::GetSingleton();
            const bool ran = ui && !ui->GameIsPaused();
            if (a_seconds > 0) {
                EndHiddenCopy(a_id, a_base, ran ? a_seconds - 1 : a_seconds);
                return;
            }
            const auto copy = RE::TESForm::LookupByID<RE::Actor>(a_id);
            const auto base = copy ? copy->GetActorBase() : nullptr;
            if (base && base->GetFormID() == a_base && copy->IsDisabled()) {  // another game loaded meanwhile: the ID can be someone else's
                Papyrus::CallMethod(copy, "ObjectReference", "Delete", NoAnswer);
                logger::info("Teleport: hidden copy {:08X} taken out of the game again", a_id);
            }
            Later(1.0f, []() { --g_hidden; });
            Logging::RescanSoon(2000);
        });
    }

    bool OnHiddenCopy(RE::FormID a_base, const std::function<void(RE::Actor*)>& a_do, std::string_view a_what)
    {
        auto       player = RE::PlayerCharacter::GetSingleton();
        auto       npc = RE::TESForm::LookupByID<RE::TESNPC>(a_base);
        const auto placed = player && npc ? player->PlaceObjectAtMe(npc, false) : RE::NiPointer<RE::TESObjectREFR>();
        const auto copy = placed ? placed->As<RE::Actor>() : nullptr;
        if (!copy) {
            logger::warn("Teleport: no hidden copy of {:08X} - {} not done", a_base, a_what);
            return false;
        }
        copy->Disable();  // in the same frame: it gets no 3D
        logger::info("Teleport: {} [{:08X}] has no actor in the game - {} on a hidden copy ({:08X})", Name(copy), a_base, a_what, copy->GetFormID());
        ++g_hidden;
        const auto base = copy->GetActorBase();  // a record made from a template gets one of its own
        EndHiddenCopy(copy->GetFormID(), base ? base->GetFormID() : a_base, 10);
        a_do(copy);
        return true;
    }

    void BringThen(RE::FormID a_ref, std::function<void(RE::Actor*)> a_then, int a_sendBackSeconds, std::string a_what, bool a_here)
    {
        if (!a_here) {
            logger::info("Teleport: {:08X} not near you - brought here for {}", a_ref, a_what);
            ToPlayer({ a_ref }, false);  // RaceMenu stands it up itself
        }
        std::thread([a_ref, a_then = std::move(a_then), a_sendBackSeconds, a_what, a_here]() {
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
                    // Opened on it again within the 2 s: from the start. Asked and sent back in one step on the main thread, where
                    // sessions start too.
                    for (bool sent = false; !sent;) {
                        while (RealMenu::Active() || RealMenu::ResettingInMenu()) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(500));
                        }
                        // a placed copy is deleted, not moved: its look has to be written and on it first
                        std::this_thread::sleep_for(std::chrono::seconds(a_here ? 6 : 2));
                        auto gone = std::make_shared<std::atomic<int>>(0);  // 1 = on its way, 2 = RaceMenu is open on it again
                        SKSE::GetTaskInterface()->AddTask([a_ref, gone]() {
                            if (RealMenu::IsEditing(a_ref)) {
                                logger::info("Teleport: {:08X} - RaceMenu is open on it again, it stays until that closes", a_ref);
                                *gone = 2;
                                return;
                            }
                            logger::info("Teleport: {:08X} - RaceMenu on it closed, sent back", a_ref);
                            if (auto actor = RE::TESForm::LookupByID<RE::Actor>(a_ref)) {
                                SendBackOne(actor);
                            }
                            Logging::RescanSoon(2000);
                            *gone = 1;
                        });
                        for (int i = 0; i < 600 && *gone == 0; ++i) {  // no answer in a minute (game closing): given up
                            std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        }
                        sent = *gone != 2;
                    }
                }
                return;
            }
            logger::warn("Teleport: {:08X} could not be brought here within 15 s - {} not done", a_ref, a_what);
            SKSE::GetTaskInterface()->AddTask([]() { RE::DebugNotification("ShowRaceMenu NPC: couldn't bring that NPC here"); });
        }).detach();
    }
}
