// Logging - the actor list of the menu's Logging page (0.4.84, user): a scan of the player's cell or of the loaded
// actors around her (radius in metres, 70 units each like Lazy Followers NG) on the main thread; one row per actor
// with the texts the table draws. The look state comes from RealMenu::LookStates (own look kept at kDataLoaded /
// Lazy Followers preset backups). The menu draws the rows on SMF's render thread - they are copied under a lock.

#include "Logging.h"

#include "Addr.h"
#include "CleanSave.h"
#include "Hotkey.h"
#include "LookPack.h"
#include "PluginLooks.h"
#include "RealMenu.h"
#include "Teleport.h"

namespace Logging
{
    namespace
    {
        constexpr float kUnitsPerMeter = 70.0f;  // same as Lazy Followers NG / Actor Control

        std::mutex        g_lock;
        std::vector<Row>  g_rows;
        std::vector<Row>  g_modRows;
        std::vector<Row>  g_allRows;  // Find
        std::atomic<bool> g_allScanning{ false };
        std::atomic<bool> g_allBuilt{ false };  // the Find list was made once (then RescanSoon redoes it)
        std::atomic<bool> g_scanning{ false };
        std::atomic<bool> g_modScanning{ false };
        std::atomic<int>  g_lastMode{ static_cast<int>(Mode::kArea) };
        std::atomic<float> g_lastMeters{ 20.0f };
        std::atomic<bool> g_pageShown{ false };  // the Logging page was drawn this game run
        std::vector<Row>  g_recentRows;                // Recent tab
        std::atomic<bool> g_recentScanning{ false };
        std::mutex        g_recentLock;                // guards g_recent
        std::vector<std::pair<RE::FormID, RE::FormID>> g_recent;  // (ref, base), newest first (settings "recentNpcs")
        bool              g_recentRead = false;
        constexpr std::size_t kRecentMax = 30;

        // g_recent from the settings file (once; "ref:base" hex, comma separated). Under g_recentLock.
        void ReadRecent()
        {
            if (std::exchange(g_recentRead, true)) {
                return;
            }
            const auto text = Hotkey::GetText("recentNpcs");
            std::size_t pos = 0;
            while (pos < text.size()) {
                auto       end = text.find(',', pos);
                const auto item = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
                pos = end == std::string::npos ? text.size() : end + 1;
                const auto colon = item.find(':');
                if (colon == std::string::npos) {
                    continue;
                }
                try {
                    g_recent.emplace_back(static_cast<RE::FormID>(std::stoul(item.substr(0, colon), nullptr, 16)),
                        static_cast<RE::FormID>(std::stoul(item.substr(colon + 1), nullptr, 16)));
                } catch (...) {
                }
            }
        }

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
        // a_disabled = disabled ones too (the Find list).
        bool Listed(RE::Actor* a_actor, RE::PlayerCharacter* a_player, bool a_disabled = false)
        {
            return a_actor && a_actor != a_player && a_actor->GetActorBase() && !a_actor->IsDeleted() &&
                   (a_disabled || !a_actor->IsDisabled()) && !RealMenu::IsChildActor(a_actor);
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

        // The plugin that defines her NPC record; a base made while playing (FF...): the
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

        // The last plugin changing
        // a_base's record when that is not the one that made it (a replacer / overhaul: Bijin, Serana Re-Imagined), else "".
        std::string LastPluginOf(RE::TESForm* a_base)
        {
            if (!a_base || a_base->GetFormID() >= 0xFF000000) {
                return {};
            }
            auto first = a_base->GetFile(0);
            auto last = a_base->GetFile(-1);
            return last && last != first ? std::string(last->GetFilename()) : std::string();
        }

        // The relationship rank of a_npc with the player, as GetRelationshipRank names it. No relationship
        // record = Acquaintance (rank 0, the game's default). A leveled actor's made-up base: its template's too.
        // a_actor hostile to the player (the game's own check,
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
            r.record = a_actor->GetActorBase() ? a_actor->GetActorBase()->GetFormID() : 0;
            r.ref = a_actor->GetFormID();
            r.actor = a_actor->GetDisplayFullName() && a_actor->GetDisplayFullName()[0] ? a_actor->GetDisplayFullName() : "(No Name)";
            if (const char* own = base ? base->GetFullName() : nullptr; own && r.actor != own) {
                r.ownName = own;
            }
            r.sex = base && base->IsFemale() ? "Female" : "Male";
            r.race = RaceName(a_actor->GetRace());
            r.unique = base && base->IsUnique();
            r.raceMenu = a_actor->GetRace() && a_actor->GetRace()->data.flags.all(RE::RACE_DATA::Flag::kPlayable);
            r.relation = RelationName(base, a_actor);
            r.plugin = PluginOf(base, a_actor);
            r.pluginLast = LastPluginOf(base);
            r.lookAddon = PluginLooks::LookAddonOf(base);
            r.baseId = base ? std::format("{:08X}", base->GetFormID()) : "?";
            r.refId = std::format("{:08X}", a_actor->GetFormID());
            r.location = LocationName(a_actor);
            r.dead = Teleport::IsDeadBody(a_actor);
            r.state = a_state;
            r.lf = a_lf;
            r.loaded = a_loaded;
            r.unsupported = RealMenu::UnsupportedLook(base);  // Open RaceMenu greyed out
            if (r.unsupported.empty() && RealMenu::MadeWhilePlaying(a_actor)) {
                r.unsupported = RealMenu::kMadeWhilePlaying;
            }
            return r;
        }

        // A row for an NPC that is not loaded (her base record; a_ref: her reference if the game holds one, else 0).
        Row BaseRow(RE::TESNPC* a_npc, bool a_lf, RE::FormID a_ref)
        {
            Row r;
            r.record = a_npc ? a_npc->GetFormID() : 0;
            r.ref = a_ref;
            r.loaded = false;
            r.actor = a_npc->GetFullName() && a_npc->GetFullName()[0] ? a_npc->GetFullName() : "(No Name)";
            r.sex = a_npc->IsFemale() ? "Female" : "Male";
            r.race = RaceName(a_npc->race);
            r.unique = a_npc->IsUnique();
            r.raceMenu = a_npc->race && a_npc->race->data.flags.all(RE::RACE_DATA::Flag::kPlayable);
            r.relation = RelationName(a_npc, a_ref ? RE::TESForm::LookupByID<RE::Actor>(a_ref) : nullptr);
            r.plugin = PluginOf(a_npc, a_ref ? RE::TESForm::LookupByID(a_ref) : nullptr);
            r.pluginLast = LastPluginOf(a_npc);
            r.lookAddon = PluginLooks::LookAddonOf(a_npc);
            r.baseId = std::format("{:08X}", a_npc->GetFormID());
            r.refId = a_ref ? std::format("{:08X}", a_ref) : "-";
            r.location = "Not Loaded";
            r.dead = a_ref && Teleport::IsDeadBody(RE::TESForm::LookupByID<RE::Actor>(a_ref));
            r.state = "Modified";
            r.lf = a_lf;
            r.unsupported = RealMenu::UnsupportedLook(a_npc);
            if (r.unsupported.empty() && !a_lf && RealMenu::MadeWhilePlaying(a_npc)) {
                r.unsupported = RealMenu::kMadeWhilePlaying;
            }
            return r;
        }

        // Main thread: a_rows[i] (made from a_actors[i], or a_npcs[i] when not loaded) gets its missing parts and 'held back' when Modified.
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
            const auto held = RealMenu::HeldBackLooks(actors, npcs);
            for (std::size_t k = 0; k < at.size() && k < held.size(); ++k) {
                a_rows[at[k]].heldBack = held[k];
            }
        }

        // Main thread (0.4.212): every actor reference in the all-forms map that the lists show (0.5.35: disabled too; not the player /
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
                    if (auto actor = form->As<RE::Actor>(); Listed(actor, player, true)) {  // disabled too
                        out.push_back(actor);
                    }
                }
            }
            return out;
        }

        // Main thread: base / face NPC -> an actor reference of it the game holds.
        std::unordered_map<RE::FormID, RE::FormID> RefsByBase()
        {
            std::unordered_map<RE::FormID, RE::FormID> out;
            for (auto actor : AllActors()) {
                if (auto base = actor->GetActorBase()) {
                    out.emplace(base->GetFormID(), actor->GetFormID());
                    if (auto face = base->GetRootFaceNPC(); face && face != base) {
                        out.emplace(face->GetFormID(), actor->GetFormID());
                    }
                }
            }
            return out;
        }

        // Main thread: the NPC records with an edited look -> a Lazy Follower.
        std::unordered_map<RE::FormID, bool> EditedRecords()
        {
            std::unordered_map<RE::FormID, bool> out;
            for (const auto& m : RealMenu::ModifiedForms()) {
                auto form = RE::TESForm::LookupByID(m.id);
                auto actor = form ? form->As<RE::Actor>() : nullptr;
                if (auto npc = actor ? actor->GetActorBase() : form ? form->As<RE::TESNPC>() : nullptr) {
                    out.emplace(npc->GetFormID(), m.lf);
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
                FillMissing(rows, actors, {});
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

    std::vector<Row> RowsOf(const std::vector<RE::TESNPC*>& a_npcs)
    {
        std::vector<Row>                           rows;
        const auto                                 loaded = LoadedByBase();
        std::unordered_map<RE::FormID, RE::FormID> refs;  // base / face NPC -> a reference; made when the first one is needed
        bool                                       refsMade = false;
        for (auto npc : a_npcs) {
            if (!npc) {
                rows.emplace_back();
                continue;
            }
            const auto it = loaded.find(npc->GetFormID());
            if (auto actor = it != loaded.end() ? it->second : nullptr; actor && actor->Is3DLoaded() && !actor->IsDisabled()) {
                rows.push_back(ActorRow(actor, "", false));
                continue;
            }
            if (!refsMade) {
                refsMade = true;
                refs = RefsByBase();
            }
            const auto ref = refs.find(npc->GetFormID());
            rows.push_back(BaseRow(npc, false, ref != refs.end() ? ref->second : 0));
        }
        return rows;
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
                std::unordered_map<RE::FormID, RE::FormID> refs;  // base / face NPC -> a reference (Teleport)
                bool                                       refsMade = false;
                std::vector<RE::Actor*>                    rowActors;  // what each row was made from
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
                            refs = RefsByBase();
                        }
                        const auto it = refs.find(npc->GetFormID());
                        rows.push_back(BaseRow(npc, m.lf, actor ? actor->GetFormID() : it != refs.end() ? it->second : 0));
                        if (rows.back().ref == 0 && !m.lf && npc->GetFormID() < 0xFF000000) {  // as in the Find list: Teleport to Me places one
                            rows.back().base = npc->GetFormID();
                            rows.back().location = "Not Placed";
                        }
                        rowActors.push_back(actor);  // a known actor (not loaded) finds its own look file best
                        rowNpcs.push_back(npc);
                    }
                }
                FillMissing(rows, rowActors, rowNpcs);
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
                    if (actors[i]->IsDisabled()) {
                        rows.back().location += " (Disabled)";  // listed, marked
                    }
                }
                const auto               edited = EditedRecords();
                std::vector<RE::TESNPC*> rowNpcs(rows.size(), nullptr);  // the record of each 'not placed' row
                // 0.5.36 (user video 2026-12-09 22-32-04: COR_AllRace.esp's preset NPCs not findable - ModExplorer lists
                // records): every NPC record no actor of the game uses (never placed) as a 'not placed' row - Teleport to Me
                // places one next to you. Not the player record, children, or bases made while playing.
                std::unordered_set<RE::FormID> used;
                for (auto actor : actors) {
                    if (auto base = actor->GetActorBase()) {
                        used.insert(base->GetFormID());
                        if (auto face = base->GetRootFaceNPC()) {
                            used.insert(face->GetFormID());
                        }
                    }
                }
                std::size_t notPlaced = 0;
                if (auto dh = RE::TESDataHandler::GetSingleton()) {
                    for (auto npc : dh->GetFormArray<RE::TESNPC>()) {
                        if (!npc || npc->GetFormID() == 0x7 || npc->GetFormID() >= 0xFF000000 || used.contains(npc->GetFormID()) ||
                            (npc->race && npc->race->data.flags.all(RE::RACE_DATA::Flag::kChild))) {
                            continue;
                        }
                        const auto edit = edited.find(npc->GetFormID());
                        Row        r = BaseRow(npc, edit != edited.end() && edit->second, 0);
                        r.base = npc->GetFormID();
                        r.location = "Not Placed";
                        r.state = edit != edited.end() ? "Modified" : "Default";
                        rows.push_back(std::move(r));
                        rowNpcs.push_back(npc);
                        ++notPlaced;
                    }
                }
                FillMissing(rows, actors, rowNpcs);
                logger::info("Logging: Find list - {} NPC record(s) with no actor added as 'not placed'", notPlaced);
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
            return;  // nobody looked at the lists yet - their first view scans
        }
        // Asked for many times at once (Reset All): one scan per quarter of a second is enough
        using Quarter = std::chrono::duration<long long, std::ratio<1, 4>>;
        static std::mutex          lock;
        static std::set<long long> planned;
        const auto                 due = std::chrono::ceil<Quarter>(std::chrono::steady_clock::now() + std::chrono::milliseconds(a_ms));
        {
            std::lock_guard guard(lock);
            if (!planned.insert(due.time_since_epoch().count()).second) {
                return;
            }
        }
        std::thread([due]() {
            std::this_thread::sleep_until(due);
            {
                std::lock_guard guard(lock);
                planned.erase(due.time_since_epoch().count());
            }
            Rescan();
            ScanModified();
            if (g_allBuilt.load()) {
                ScanAll();  // the Find list's State after a Done / reset too
            }
            if (!RecentRows().empty()) {
                ScanRecent();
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

    bool ScanningRecent() { return g_recentScanning.load(); }

    namespace
    {
        // g_recent as the settings file keeps it. Under g_recentLock.
        std::string RecentText()
        {
            std::string text;
            for (const auto& [ref, base] : g_recent) {
                text += std::format("{}{:08X}:{:08X}", text.empty() ? "" : ",", ref, base);
            }
            return text;
        }
    }

    void NoteRecent(RE::FormID a_ref, RE::FormID a_base)
    {
        if (!a_ref && !a_base) {
            return;
        }
        std::string text;
        {
            std::lock_guard lock(g_recentLock);
            ReadRecent();
            std::erase_if(g_recent, [&](const auto& a_e) { return (a_ref && a_e.first == a_ref) || (a_base && a_e.second == a_base); });
            g_recent.insert(g_recent.begin(), { a_ref, a_base });
            if (g_recent.size() > kRecentMax) {
                g_recent.resize(kRecentMax);
            }
            text = RecentText();
        }
        Hotkey::SetText("recentNpcs", text);
    }

    void ScanRecent()
    {
        if (g_recentScanning.exchange(true)) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([]() {
            std::vector<std::pair<RE::FormID, RE::FormID>> list;
            {
                std::lock_guard lock(g_recentLock);
                ReadRecent();
                list = g_recent;
            }
            std::vector<Row> rows;
            try {
                std::vector<RE::Actor*>  rowActors;  // of each row, null = not in the game now
                std::vector<RE::TESNPC*> rowNpcs;
                const auto               loaded = LoadedByBase();
                std::optional<std::unordered_map<RE::FormID, RE::FormID>> refs;    // made when the first one is needed
                std::optional<std::unordered_map<RE::FormID, bool>>       edited;  // the same
                for (const auto& [ref, base] : list) {
                    auto actor = ref ? RE::TESForm::LookupByID<RE::Actor>(ref) : nullptr;
                    if (actor && (actor->IsDeleted() || actor->IsPlayerRef())) {
                        actor = nullptr;
                    }
                    if (!actor && base) {
                        if (auto it = loaded.find(base); it != loaded.end()) {
                            actor = it->second;
                        } else {
                            if (!refs) {
                                refs = RefsByBase();
                            }
                            if (const auto known = refs->find(base); known != refs->end()) {
                                actor = RE::TESForm::LookupByID<RE::Actor>(known->second);
                            }
                        }
                    }
                    if (actor) {
                        std::vector<bool> lf;
                        const auto        states = RealMenu::LookStates({ actor }, &lf);
                        rows.push_back(ActorRow(actor, states.empty() ? "?" : states[0], !lf.empty() && lf[0], actor->Is3DLoaded()));
                        rows.back().base = base;  // as listed: Clear Recent finds it, also when another actor of it stands in
                        rowActors.push_back(actor);
                        rowNpcs.push_back(nullptr);
                    } else if (auto npc = base ? RE::TESForm::LookupByID<RE::TESNPC>(base) : nullptr) {
                        if (!edited) {
                            edited = EditedRecords();
                        }
                        const auto edit = edited->find(base);
                        auto       r = BaseRow(npc, edit != edited->end() && edit->second, 0);
                        r.state = edit != edited->end() ? "Modified" : "Default";
                        r.location = "Not Placed";
                        r.base = base;
                        rows.push_back(std::move(r));
                        rowActors.push_back(nullptr);
                        rowNpcs.push_back(npc);
                    }
                }
                FillMissing(rows, rowActors, rowNpcs);
            } catch (const std::exception& e) {
                logger::warn("Logging: Recent list failed - {}", e.what());
            }
            {
                std::lock_guard lock(g_lock);
                g_recentRows = std::move(rows);
            }
            g_recentScanning = false;
        });
    }

    void ClearRecent()
    {
        // on the main thread like ScanRecent, so a list being made now can't come back after it
        SKSE::GetTaskInterface()->AddTask([]() {
            {
                std::lock_guard lock(g_recentLock);
                g_recentRead = true;  // the settings' list is not read any more
                g_recent.clear();
            }
            Hotkey::SetText("recentNpcs", "");
            {
                std::lock_guard lock(g_lock);
                g_recentRows.clear();
            }
            logger::info("Logging: Recent list cleared");
        });
    }

    void ClearRecent(std::vector<std::pair<RE::FormID, RE::FormID>> a_npcs)
    {
        SKSE::GetTaskInterface()->AddTask([npcs = std::move(a_npcs)]() {
            const auto listed = [&](RE::FormID a_ref, RE::FormID a_base) {
                return std::ranges::any_of(npcs, [&](const auto& a_n) { return (a_ref && a_n.first == a_ref) || (a_base && a_n.second == a_base); });
            };
            std::string text;
            std::size_t gone = 0;
            {
                std::lock_guard lock(g_recentLock);
                ReadRecent();
                gone = std::erase_if(g_recent, [&](const auto& a_e) { return listed(a_e.first, a_e.second); });
                text = RecentText();
            }
            Hotkey::SetText("recentNpcs", text);
            {
                std::lock_guard lock(g_lock);
                std::erase_if(g_recentRows, [&](const Row& a_r) { return listed(a_r.ref, a_r.base); });
            }
            logger::info("Logging: {} NPC(s) taken off the Recent list", gone);
        });
    }

    std::vector<Row> RecentRows()
    {
        std::lock_guard lock(g_lock);
        return g_recentRows;
    }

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

    bool ResetUnplaced(RE::FormID a_base, const char* a_what)
    {
        return !RealMenu::Active() && Teleport::OnHiddenCopy(a_base, [](RE::Actor* a_copy) { RealMenu::RestoreErinSkin(a_copy); }, a_what);
    }

    namespace
    {
        std::atomic<Uninstall>   g_uninstall{ Uninstall::kNone };
        std::atomic<std::size_t> g_uninstallSkipped{ 0 };
        std::atomic<bool>        g_uninstallSaved{ false };  // its game save was made
        std::atomic<std::size_t>    g_uninstallFiles{ 0 };    // files it deleted
        std::atomic<std::uintmax_t> g_uninstallBytes{ 0 };

        std::atomic<bool>        g_reverting{ false };       // Reset All runs
        std::atomic<std::size_t> g_revertSkipped{ 0 };
        std::atomic<std::size_t> g_revertUnplaced{ 0 };  // ... and Lazy Followers with no actor in the world

        // Worker thread: the Modified list made again, then every NPC on it reset. a_skipped (one of the statics above) counts
        // the ones that can't be reset now. Returns {resets asked for, resets that ran}.
        std::pair<std::size_t, std::size_t> ResetEveryModified(const char* a_what, std::atomic<std::size_t>& a_skipped, std::atomic<std::size_t>* a_unplaced = nullptr)
        {
            // the list as it is now (a scan already running counts too)
            ScanModified();
            for (int i = 0; i < 600 && ScanningModified(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            const auto  rows = ModifiedRows();
            auto        ran = std::make_shared<std::atomic<std::size_t>>(0);
            auto        reset = std::make_shared<std::atomic<std::size_t>>(0);
            std::size_t queued = 0;
            std::size_t noActor = 0;  // a Lazy Follower with no actor: its look belongs to the actor
            // Only a LOADED NPC's reset rebuilds its 3D, so only loaded
            // ones keep 2 s between them; a not-loaded one is data only (shown on its next load) - 0.1 s apart
            auto lastLoaded = std::chrono::steady_clock::time_point{};
            for (const auto& r : rows) {
                if (r.ref == 0 && !r.lf && r.base != 0) {  // no actor in the game: on a hidden copy, data only
                    if (queued > 0) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                    ++queued;
                    SKSE::GetTaskInterface()->AddTask([base = r.base, ran, reset, a_what, &a_skipped]() {
                        ++(ResetUnplaced(base, a_what) ? *reset : a_skipped);
                        ++*ran;
                    });
                    continue;
                }
                if (r.ref == 0) {
                    ++noActor;
                    logger::info("Logging: {} - {} skipped (no placed actor)", a_what, r.actor);
                    continue;
                }
                auto       ref = RE::TESForm::LookupByID<RE::Actor>(r.ref);
                const bool loaded = ref && ref->Is3DLoaded();
                if (queued > 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                if (loaded) {
                    const auto next = lastLoaded + std::chrono::seconds(2);  // like Reset NPC (N): each rebuild on its own
                    if (const auto now = std::chrono::steady_clock::now(); now < next) {
                        std::this_thread::sleep_until(next);
                    }
                    lastLoaded = std::chrono::steady_clock::now();
                }
                ++queued;
                SKSE::GetTaskInterface()->AddTask([id = r.ref, lf = r.lf, ran, reset, a_what, &a_skipped]() {
                    auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                    if (!actor || RealMenu::Active()) {
                        ++a_skipped;
                        logger::info("Logging: {} - Reset NPC on {:08X} skipped ({})", a_what, id, actor ? "RaceMenu is open" : "not in memory now");
                    } else {
                        logger::info("Logging: {} - Reset NPC on {:08X} ({}{})", a_what, id, lf ? "Lazy Follower" : "NPC", actor->Is3DLoaded() ? "" : ", not loaded");
                        RealMenu::RestoreErinSkin(actor);
                        ++*reset;
                    }
                    ++*ran;
                });
            }
            for (int i = 0; i < 600 && ran->load() < queued; ++i) {  // every queued reset ran (60 s at most)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            std::this_thread::sleep_for(std::chrono::seconds(2));  // the last one's rebuild
            RescanSoon(0);
            logger::info("Logging: {} - done: {} reset, {} skipped, {} with no placed actor", a_what, reset->load(), a_skipped.load(), noActor);
            if (a_unplaced) {
                *a_unplaced = noActor;
            }
            return { queued, ran->load() };
        }
    }

    void UninstallAll()
    {
        auto expected = g_uninstall.load();
        if (g_reverting || expected == Uninstall::kProcessing || !g_uninstall.compare_exchange_strong(expected, Uninstall::kProcessing)) {
            return;
        }
        g_uninstallSkipped = 0;
        g_uninstallSaved = false;
        g_uninstallFiles = 0;
        g_uninstallBytes = 0;
        logger::info("Logging: Clean Everything - Modified list made again, then every Modified NPC reset");
        std::thread([]() {
            const auto before = RealMenu::MadeFiles();  // each NPC's reset deletes its own files already: they count too
            const auto [queued, ran] = ResetEveryModified("Clean Everything", g_uninstallSkipped);
            // The player's own character: a replacer's preset look + head off (before its mesh files are deleted)
            auto player = std::make_shared<std::atomic<int>>(0);  // 1 = through, 2 = through + rebuilt, 3 = not now
            auto npcLook = std::make_shared<std::atomic<bool>>(false);  // else a preset of the user's own is on: it stays
            SKSE::GetTaskInterface()->AddTask([player, npcLook]() {
                *npcLook = RealMenu::NpcLookOnPlayer();
                const auto off = RealMenu::RemovePlayerLook("Clean Everything");
                *player = !off ? 3 : *off ? 2 : 1;
            });
            for (int i = 0; i < 300 && *player == 0; ++i) {  // 30 s at most
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (*player == 2) {
                std::this_thread::sleep_for(std::chrono::seconds(2));  // its rebuild
            } else if (*player != 1) {
                ++g_uninstallSkipped;
                logger::info("Logging: Clean Everything - your character was not checked (RaceMenu is open)");
            }
            // Then the files this mod made - only when every NPC was reset (a skipped one still needs its look file), and
            // before the save, which takes the look files along
            if (g_uninstallSkipped == 0 && ran >= queued) {
                RealMenu::DeleteMadeFiles();
                std::size_t    files = 0;
                std::uintmax_t bytes = 0;
                for (const auto& [file, size] : before) {
                    std::error_code ec;
                    if (!std::filesystem::exists(file, ec) && !ec) {
                        ++files;
                        bytes += size;
                    }
                }
                g_uninstallBytes = bytes;
                g_uninstallFiles = files;  // last: the page shows both once this one is there
                logger::info("Logging: Clean Everything - {} of {} file(s) of this mod gone, the resets' own included ({:.1f} MB on the drive)", files,
                    before.size(), bytes / (1024.0 * 1024.0));
                LookPack::CleanNow();  // other saves can still need some of the shared face colours: those stay
            } else {
                logger::info("Logging: Clean Everything - the mod's files are kept: not every NPC was reset");
            }
            if (!*npcLook) {
                RealMenu::ForgetOwnFace();
            } else if (*player == 1 || *player == 2) {
                RealMenu::PutOwnFaceBack();  // the player's own look from before an NPC's preset, once this window is closed; the save waits
            }
            g_uninstall = Uninstall::kDone;
            CleanSave::Request();  // then a game save (once this window is closed)
        }).detach();
    }

    void RevertAll()
    {
        if (g_uninstall == Uninstall::kProcessing || g_reverting.exchange(true)) {
            return;
        }
        g_revertSkipped = 0;
        g_revertUnplaced = 0;
        logger::info("Logging: Reset All - Modified list made again, then every Modified NPC reset");
        std::thread([]() {
            ResetEveryModified("Reset All", g_revertSkipped, &g_revertUnplaced);
            g_reverting = false;
        }).detach();
    }

    bool Reverting() { return g_reverting.load(); }

    std::size_t RevertSkipped() { return g_revertSkipped.load(); }

    std::size_t RevertUnplaced() { return g_revertUnplaced.load(); }

    Uninstall UninstallState() { return g_uninstall.load(); }

    std::size_t UninstallSkipped() { return g_uninstallSkipped.load(); }

    std::pair<std::size_t, std::uintmax_t> UninstallDeleted() { return { g_uninstallFiles.load(), g_uninstallBytes.load() }; }

    void NoteModified()
    {
        auto expected = Uninstall::kDone;
        g_uninstall.compare_exchange_strong(expected, Uninstall::kNone);
    }

    void NoteUninstallSaved() { g_uninstallSaved = true; }

    bool UninstallSaved() { return g_uninstallSaved.load(); }

    void Install()
    {
        static CellSink sink;
        if (auto player = RE::PlayerCharacter::GetSingleton()) {
            Addr::PlayerCellEvents(player)->AddEventSink(&sink);  // +0x2E0 on 1.7.104
        }
    }
}
