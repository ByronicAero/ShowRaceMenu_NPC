// Logging - the actor list of the menu's Logging page (0.4.84, user): a scan of the player's cell or of the loaded
// actors around her (radius in metres, 70 units each like Lazy Followers NG) on the main thread; one row per actor
// with the texts the table draws. The look state comes from RealMenu::LookStates (own look kept at kDataLoaded /
// Lazy Followers preset backups). The menu draws the rows on SMF's render thread - they are copied under a lock.
// 0.4.91 (user): scans by itself 2 s after a load, when the player enters a cell (scan only), 3 s after a reset and
// 2 s after a session (last mode / radius); a second list "Modified" = every NPC whose look differs from her plugin's (all kept
// own looks compared, ~14k cheap compares, only at those moments / Refresh) + Lazy Followers this mod saved over.

#include "Logging.h"

#include "RealMenu.h"

namespace Logging
{
    namespace
    {
        constexpr float kUnitsPerMeter = 70.0f;  // same as Lazy Followers NG / Actor Control

        std::mutex        g_lock;
        std::vector<Row>  g_rows;
        std::vector<Row>  g_modRows;
        std::atomic<bool> g_scanning{ false };
        std::atomic<bool> g_modScanning{ false };
        std::atomic<int>  g_lastMode{ static_cast<int>(Mode::kArea) };
        std::atomic<float> g_lastMeters{ 30.0f };
        std::atomic<bool> g_pageShown{ false };  // 0.4.146: the Logging page was drawn this game run

        // The actor's race name (editor ID if it has none).
        std::string RaceName(const RE::TESRace* a_race)
        {
            if (!a_race) {
                return "?";
            }
            const char* name = a_race->GetFullName();
            return name && name[0] ? name : a_race->GetFormEditorID();
        }

        // Where the actor is: its location's name, else its cell's name / editor ID.
        std::string LocationName(RE::Actor* a_actor)
        {
            if (auto loc = a_actor->GetCurrentLocation(); loc && loc->GetFullName() && loc->GetFullName()[0]) {
                return loc->GetFullName();
            }
            if (auto cell = a_actor->GetParentCell()) {
                if (cell->GetFullName() && cell->GetFullName()[0]) {
                    return cell->GetFullName();
                }
                if (const char* id = cell->GetFormEditorID(); id && id[0]) {
                    return id;
                }
                return std::format("Cell {:08X}", cell->GetFormID());
            }
            return "?";
        }

        // An actor the list shows: not the player, has a base NPC, not deleted / disabled.
        bool Listed(RE::Actor* a_actor, RE::PlayerCharacter* a_player)
        {
            return a_actor && a_actor != a_player && a_actor->GetActorBase() && !a_actor->IsDeleted() && !a_actor->IsDisabled();
        }

        // Main thread: the actors of a_mode, nearest first.
        std::vector<RE::Actor*> Find(Mode a_mode, float a_meters)
        {
            std::vector<RE::Actor*> found;
            auto                    player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return found;
            }
            if (a_mode == Mode::kCell) {
                if (auto cell = player->GetParentCell()) {
                    cell->ForEachReference([&](RE::TESObjectREFR& a_ref) {
                        if (auto actor = a_ref.As<RE::Actor>(); Listed(actor, player)) {
                            found.push_back(actor);
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    });
                }
            } else if (auto lists = RE::ProcessLists::GetSingleton()) {
                const float radius = a_meters * kUnitsPerMeter;
                const auto  origin = player->GetPosition();
                for (auto& handle : lists->highActorHandles) {
                    auto actor = handle.get();
                    if (Listed(actor.get(), player) && origin.GetDistance(actor->GetPosition()) <= radius) {
                        found.push_back(actor.get());
                    }
                }
            }
            const auto origin = player->GetPosition();
            std::ranges::sort(found, [&](RE::Actor* a_l, RE::Actor* a_r) {
                return origin.GetDistance(a_l->GetPosition()) < origin.GetDistance(a_r->GetPosition());
            });
            return found;
        }

        // A row for a loaded actor.
        Row ActorRow(RE::Actor* a_actor, const std::string& a_state, bool a_lf)
        {
            auto base = a_actor->GetActorBase();
            Row  r;
            r.ref = a_actor->GetFormID();
            r.actor = a_actor->GetDisplayFullName() && a_actor->GetDisplayFullName()[0] ? a_actor->GetDisplayFullName() : "(no name)";
            r.sex = base && base->IsFemale() ? "Female" : "Male";
            r.race = RaceName(a_actor->GetRace());
            r.baseId = base ? std::format("{:08X}", base->GetFormID()) : "?";
            r.refId = std::format("{:08X}", a_actor->GetFormID());
            r.location = LocationName(a_actor);
            r.state = a_state;
            r.lf = a_lf;
            return r;
        }

        // A row for an NPC that is not loaded (only her base record is known).
        Row BaseRow(RE::TESNPC* a_npc, bool a_lf)
        {
            Row r;
            r.actor = a_npc->GetFullName() && a_npc->GetFullName()[0] ? a_npc->GetFullName() : "(no name)";
            r.sex = a_npc->IsFemale() ? "Female" : "Male";
            r.race = RaceName(a_npc->race);
            r.baseId = std::format("{:08X}", a_npc->GetFormID());
            r.refId = "-";
            r.location = "not loaded";
            r.state = "Modified";
            r.lf = a_lf;
            return r;
        }

        // Main thread: every actor with 3D data in the process lists, by her base and her base's face NPC.
        std::unordered_map<RE::FormID, RE::Actor*> LoadedByBase()
        {
            std::unordered_map<RE::FormID, RE::Actor*> out;
            auto                                       lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return out;
            }
            for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles, &lists->middleLowActorHandles,
                     &lists->lowActorHandles }) {
                for (auto& handle : *handles) {
                    auto actor = handle.get();
                    auto base = actor ? actor->GetActorBase() : nullptr;
                    if (!base || actor->IsDeleted()) {
                        continue;
                    }
                    out.emplace(base->GetFormID(), actor.get());
                    if (auto face = base->GetRootFaceNPC(); face && face != base) {
                        out.emplace(face->GetFormID(), actor.get());
                    }
                }
            }
            return out;
        }
    }

    void Scan(Mode a_mode, float a_meters)
    {
        g_lastMode = static_cast<int>(a_mode);
        g_lastMeters = a_meters;
        if (g_scanning.exchange(true)) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([a_mode, a_meters]() {
            std::vector<Row> rows;
            try {
                const auto        actors = Find(a_mode, a_meters);
                std::vector<bool> lf;
                const auto        states = RealMenu::LookStates(actors, &lf);
                for (std::size_t i = 0; i < actors.size(); ++i) {
                    rows.push_back(ActorRow(actors[i], i < states.size() ? states[i] : "?", i < lf.size() && lf[i]));
                }
                logger::info("Logging: {} scan found {} actor(s)", a_mode == Mode::kCell ? std::string("cell") : std::format("{:.0f} m area", a_meters), rows.size());
            } catch (const std::exception& e) {
                logger::warn("Logging: scan failed - {}", e.what());
            }
            {
                std::lock_guard lock(g_lock);
                g_rows = std::move(rows);
            }
            g_scanning = false;
        });
    }

    void Rescan()
    {
        Scan(static_cast<Mode>(g_lastMode.load()), g_lastMeters.load());
    }

    void ScanModified()
    {
        if (g_modScanning.exchange(true)) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([]() {
            std::vector<Row> rows;
            try {
                const auto start = std::chrono::steady_clock::now();
                const auto forms = RealMenu::ModifiedForms();
                const auto loaded = LoadedByBase();
                for (const auto& m : forms) {
                    auto form = RE::TESForm::LookupByID(m.id);
                    auto actor = form ? form->As<RE::Actor>() : nullptr;
                    auto npc = actor ? actor->GetActorBase() : form ? form->As<RE::TESNPC>() : nullptr;
                    if (!actor && npc) {
                        if (auto it = loaded.find(npc->GetFormID()); it != loaded.end()) {
                            actor = it->second;
                        }
                    }
                    if (actor && actor->Is3DLoaded() && !actor->IsDisabled()) {
                        rows.push_back(ActorRow(actor, "Modified", m.lf));
                    } else if (npc) {
                        rows.push_back(BaseRow(npc, m.lf));
                    }
                }
                std::ranges::sort(rows, [](const Row& a_l, const Row& a_r) { return a_l.actor < a_r.actor; });
                const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                logger::info("Logging: Modified list - {} NPC(s) ({:.1f} ms)", rows.size(), ms);
            } catch (const std::exception& e) {
                logger::warn("Logging: Modified list failed - {}", e.what());
            }
            {
                std::lock_guard lock(g_lock);
                g_modRows = std::move(rows);
            }
            g_modScanning = false;
        });
    }

    void RescanSoon(int a_ms)
    {
        if (!g_pageShown.load()) {
            return;  // 0.4.146: nobody looked at the lists yet - their first view scans
        }
        std::thread([a_ms]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
            Rescan();
            ScanModified();
        }).detach();
    }

    void PageShown() { g_pageShown = true; }

    bool Scanning() { return g_scanning.load(); }

    bool ScanningModified() { return g_modScanning.load(); }

    std::vector<Row> Rows()
    {
        std::lock_guard lock(g_lock);
        return g_rows;
    }

    std::vector<Row> ModifiedRows()
    {
        std::lock_guard lock(g_lock);
        return g_modRows;
    }

    namespace
    {
        // The player entered a cell: the scan again (0.4.91).
        class CellSink : public RE::BSTEventSink<RE::BGSActorCellEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::BGSActorCellEvent* a_event, RE::BSTEventSource<RE::BGSActorCellEvent>*) override
            {
                if (a_event && a_event->flags.get() == RE::BGSActorCellEvent::CellFlag::kEnter && g_pageShown.load()) {
                    std::thread([]() {  // the cell's actors are placed a moment later; the Modified list is not redone here
                        std::this_thread::sleep_for(std::chrono::milliseconds(500));
                        Rescan();
                    }).detach();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static CellSink sink;
        if (auto player = RE::PlayerCharacter::GetSingleton()) {
            player->AsBGSActorCellEventSource()->AddEventSink(&sink);
        }
    }
}
