// Logging - the actor list of the menu's Logging page (0.4.84, user): a scan of the player's cell or of the loaded
// actors around her (radius in metres, 70 units each like Lazy Followers NG) on the main thread; one row per actor
// with the texts the table draws. The look state comes from RealMenu::LookStates (own look kept at kDataLoaded /
// Lazy Followers preset backups). The menu draws the rows on SMF's render thread - they are copied under a lock.
// 0.4.91 (user): scans by itself 2 s after a load, when the player enters a cell (scan only), 3 s after a reset and
// 2 s after a session (last mode / radius); a second list "Modified" = every NPC whose look differs from her plugin's (all kept
// own looks compared, ~14k cheap compares, only at those moments / Refresh) + Lazy Followers this mod saved over.
// 0.4.212 (user): Scan is By Scan Area only in the menu (default 20 m); a third list "Find" = every actor reference
// the game holds (all-forms map: persistent refs anywhere + those of loaded cells); a not-loaded Modified NPC gets
// her reference from that map too (rows keep it for Teleport).
// 0.5.36 (user): Modified rows get the parts / textures of their saved look that are not installed (RealMenu::MissingParts).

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
        std::vector<Row>  g_allRows;  // 0.4.212: Find
        std::atomic<bool> g_allScanning{ false };
        std::atomic<bool> g_allBuilt{ false };  // 0.4.216: the Find list was made once (then RescanSoon redoes it)
        std::atomic<bool> g_scanning{ false };
        std::atomic<bool> g_modScanning{ false };
        std::atomic<int>  g_lastMode{ static_cast<int>(Mode::kArea) };
        std::atomic<float> g_lastMeters{ 20.0f };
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

        // An actor the list shows: not the player, has a base NPC, not deleted / disabled, not a child (0.4.244, user).
        bool Listed(RE::Actor* a_actor, RE::PlayerCharacter* a_player)
        {
            return a_actor && a_actor != a_player && a_actor->GetActorBase() && !a_actor->IsDeleted() && !a_actor->IsDisabled() &&
                   !RealMenu::IsChildActor(a_actor);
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

        // 0.4.219 (user: filter by mod): the plugin that defines her NPC record; a base made while playing (FF...): the
        // plugin that placed her reference; neither: "(made while playing)".
        std::string PluginOf(RE::TESForm* a_base, RE::TESForm* a_ref)
        {
            for (auto form : { a_base, a_ref }) {
                if (form && form->GetFormID() < 0xFF000000) {
                    if (auto file = form->GetFile(0)) {
                        return std::string(file->GetFilename());
                    }
                }
            }
            return "(made while playing)";
        }

        // 0.4.217 (user): the relationship rank of a_npc with the player, as GetRelationshipRank names it. No relationship
        // record = Acquaintance (rank 0, the game's default). A leveled actor's made-up base: its template's too.
        // 0.4.220 (user: Reavers listed Acquaintance attacked): a_actor hostile to the player (the game's own check,
        // Actor::IsHostileToActor ID 37537: factions, crime, combat; null process checked) = "Hostile".
        std::string RelationName(RE::TESNPC* a_npc, RE::Actor* a_actor = nullptr)
        {
            if (auto player = RE::PlayerCharacter::GetSingleton(); a_actor && player && a_actor != player && a_actor->IsHostileToActor(player)) {
                return "Hostile";
            }
            static constexpr const char* kNames[] = { "Lover", "Ally", "Confidant", "Friend", "Acquaintance", "Rival", "Foe", "Enemy", "Archnemesis" };
            auto player = RE::PlayerCharacter::GetSingleton();
            auto me = player ? player->GetActorBase() : nullptr;
            if (!a_npc || !me) {
                return "?";
            }
            for (auto npc : { a_npc, a_npc->faceNPC }) {
                if (!npc) {
                    continue;
                }
                auto rel = RE::BGSRelationship::GetRelationship(npc, me);
                if (!rel) {
                    rel = RE::BGSRelationship::GetRelationship(me, npc);
                }
                if (rel) {
                    const auto level = static_cast<std::size_t>(rel->level.get());
                    return level < std::size(kNames) ? kNames[level] : "?";
                }
            }
            return "Acquaintance";
        }

        // A row for an actor reference (a_loaded false: Find list, her 3D not loaded).
        Row ActorRow(RE::Actor* a_actor, const std::string& a_state, bool a_lf, bool a_loaded = true)
        {
            auto base = a_actor->GetActorBase();
            Row  r;
            r.ref = a_actor->GetFormID();
            r.actor = a_actor->GetDisplayFullName() && a_actor->GetDisplayFullName()[0] ? a_actor->GetDisplayFullName() : "(no name)";
            r.sex = base && base->IsFemale() ? "Female" : "Male";
            r.race = RaceName(a_actor->GetRace());
            r.unique = base && base->IsUnique();  // 0.5.13
            r.raceMenu = a_actor->GetRace() && a_actor->GetRace()->data.flags.all(RE::RACE_DATA::Flag::kPlayable);  // 0.5.10
            r.relation = RelationName(base, a_actor);
            r.plugin = PluginOf(base, a_actor);
            r.baseId = base ? std::format("{:08X}", base->GetFormID()) : "?";
            r.refId = std::format("{:08X}", a_actor->GetFormID());
            r.location = LocationName(a_actor);
            r.state = a_state;
            r.lf = a_lf;
            r.loaded = a_loaded;
            return r;
        }

        // A row for an NPC that is not loaded (her base record; a_ref: her reference if the game holds one, else 0).
        Row BaseRow(RE::TESNPC* a_npc, bool a_lf, RE::FormID a_ref)
        {
            Row r;
            r.ref = a_ref;
            r.loaded = false;
            r.actor = a_npc->GetFullName() && a_npc->GetFullName()[0] ? a_npc->GetFullName() : "(no name)";
            r.sex = a_npc->IsFemale() ? "Female" : "Male";
            r.race = RaceName(a_npc->race);
            r.unique = a_npc->IsUnique();  // 0.5.13
            r.raceMenu = a_npc->race && a_npc->race->data.flags.all(RE::RACE_DATA::Flag::kPlayable);  // 0.5.10
            r.relation = RelationName(a_npc, a_ref ? RE::TESForm::LookupByID<RE::Actor>(a_ref) : nullptr);
            r.plugin = PluginOf(a_npc, a_ref ? RE::TESForm::LookupByID(a_ref) : nullptr);
            r.baseId = std::format("{:08X}", a_npc->GetFormID());
            r.refId = a_ref ? std::format("{:08X}", a_ref) : "-";
            r.location = "not loaded";
            r.state = "Modified";
            r.lf = a_lf;
            return r;
        }

        // Main thread (0.5.36): a_rows[i] (made from a_actors[i], or a_npcs[i] when not loaded) gets its missing parts when Modified.
        void FillMissing(std::vector<Row>& a_rows, const std::vector<RE::Actor*>& a_actors, const std::vector<RE::TESNPC*>& a_npcs)
        {
            std::vector<RE::Actor*>  actors;
            std::vector<RE::TESNPC*> npcs;
            std::vector<std::size_t> at;
            for (std::size_t i = 0; i < a_rows.size(); ++i) {
                if (a_rows[i].state == "Modified") {
                    actors.push_back(i < a_actors.size() ? a_actors[i] : nullptr);
                    npcs.push_back(i < a_npcs.size() ? a_npcs[i] : nullptr);
                    at.push_back(i);
                }
            }
            if (at.empty()) {
                return;
            }
            auto missing = RealMenu::MissingParts(actors, npcs);
            for (std::size_t k = 0; k < at.size() && k < missing.size(); ++k) {
                a_rows[at[k]].missing = std::move(missing[k]);
            }
        }

        // Main thread (0.4.212): every actor reference in the all-forms map that the lists show (not the player /
        // disabled / deleted, has a base NPC).
        std::vector<RE::Actor*> AllActors()
        {
            std::vector<RE::Actor*> out;
            auto                    player = RE::PlayerCharacter::GetSingleton();
            const auto& [map, lock] = RE::TESForm::GetAllForms();
            if (!map || !player) {
                return out;
            }
            RE::BSReadLockGuard guard{ lock.get() };
            for (auto& [id, form] : *map) {
                if (form && form->GetFormType() == RE::FormType::ActorCharacter) {
                    if (auto actor = form->As<RE::Actor>(); Listed(actor, player)) {
                        out.push_back(actor);
                    }
                }
            }
            return out;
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
                FillMissing(rows, actors, {});  // 0.5.36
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
                std::unordered_map<RE::FormID, RE::FormID> refs;  // 0.4.212: base / face NPC -> a reference (Teleport)
                bool                                       refsMade = false;
                std::vector<RE::Actor*>                    rowActors;  // 0.5.36: what each row was made from
                std::vector<RE::TESNPC*>                   rowNpcs;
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
                        rowActors.push_back(actor);
                        rowNpcs.push_back(npc);
                    } else if (npc) {
                        if (!actor && !refsMade) {
                            refsMade = true;
                            for (auto a : AllActors()) {
                                if (auto b = a->GetActorBase()) {
                                    refs.emplace(b->GetFormID(), a->GetFormID());
                                    if (auto face = b->GetRootFaceNPC(); face && face != b) {
                                        refs.emplace(face->GetFormID(), a->GetFormID());
                                    }
                                }
                            }
                        }
                        const auto it = refs.find(npc->GetFormID());
                        rows.push_back(BaseRow(npc, m.lf, actor ? actor->GetFormID() : it != refs.end() ? it->second : 0));
                        rowActors.push_back(actor);  // a known actor (not loaded) finds its own look file best
                        rowNpcs.push_back(npc);
                    }
                }
                FillMissing(rows, rowActors, rowNpcs);  // 0.5.36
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

    void ScanAll()
    {
        g_allBuilt = true;
        if (g_allScanning.exchange(true)) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([]() {
            std::vector<Row> rows;
            try {
                const auto        start = std::chrono::steady_clock::now();
                const auto        actors = AllActors();
                std::vector<bool> lf;
                const auto        states = RealMenu::LookStates(actors, &lf);
                rows.reserve(actors.size());
                for (std::size_t i = 0; i < actors.size(); ++i) {
                    rows.push_back(ActorRow(actors[i], i < states.size() ? states[i] : "?", i < lf.size() && lf[i], actors[i]->Is3DLoaded()));
                }
                FillMissing(rows, actors, {});  // 0.5.36
                std::ranges::sort(rows, [](const Row& a_l, const Row& a_r) { return a_l.actor < a_r.actor; });
                const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                logger::info("Logging: Find list - {} actor(s) ({:.1f} ms)", rows.size(), ms);
            } catch (const std::exception& e) {
                logger::warn("Logging: Find list failed - {}", e.what());
            }
            {
                std::lock_guard lock(g_lock);
                g_allRows = std::move(rows);
            }
            g_allScanning = false;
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
            if (g_allBuilt.load()) {
                ScanAll();  // 0.4.216 (user video 2026-11-27 20-27-07): the Find list's State after a Done / reset too
            }
        }).detach();
    }

    void PageShown() { g_pageShown = true; }

    void RefreshLocations()
    {
        static std::atomic<long long> last{ 0 };
        static std::atomic<bool>      busy{ false };
        const auto                    now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (now - last.load() < 1000 || busy.exchange(true)) {
            return;
        }
        last = now;
        SKSE::GetTaskInterface()->AddTask([]() {
            // ref -> location of the loaded listed actors, read without the lock; written back under it
            std::unordered_map<RE::FormID, std::string> where;
            std::vector<RE::FormID>                     refs;
            {
                std::lock_guard lock(g_lock);
                for (const auto* list : { &g_rows, &g_modRows, &g_allRows }) {
                    for (const auto& r : *list) {
                        if (r.ref && r.loaded) {
                            refs.push_back(r.ref);
                        }
                    }
                }
            }
            for (const auto id : refs) {
                if (where.contains(id)) {
                    continue;
                }
                auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                if (actor && actor->Is3DLoaded() && !actor->IsDeleted()) {
                    where.emplace(id, LocationName(actor));
                }
            }
            {
                std::lock_guard lock(g_lock);
                for (auto* list : { &g_rows, &g_modRows, &g_allRows }) {
                    for (auto& r : *list) {
                        if (auto it = where.find(r.ref); it != where.end()) {
                            r.location = it->second;
                        }
                    }
                }
            }
            busy = false;
        });
    }

    bool Scanning() { return g_scanning.load(); }

    bool ScanningModified() { return g_modScanning.load(); }

    bool ScanningAll() { return g_allScanning.load(); }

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

    std::vector<Row> AllRows()
    {
        std::lock_guard lock(g_lock);
        return g_allRows;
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
