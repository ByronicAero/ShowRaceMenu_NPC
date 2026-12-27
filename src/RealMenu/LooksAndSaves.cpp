// LooksAndSaves - keeping edits out of the save, looks across saves, and cleaning up old ones.

#include "Internal.h"

namespace RealMenu
{
    // The space a_file takes on the drive (Windows compression counted), its plain size if Windows does not say.
    std::uintmax_t SizeOnDrive(const std::filesystem::path& a_file, std::error_code& a_ec)
    {
        const auto         plain = std::filesystem::file_size(a_file, a_ec);
        FILE_STANDARD_INFO info{};
        const auto         file = a_ec ? INVALID_HANDLE_VALUE :
                                         CreateFileW(a_file.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                             OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return plain;
        }
        const bool known = GetFileInformationByHandleEx(file, FileStandardInfo, &info, sizeof(info)) != 0;
        CloseHandle(file);
        return known ? static_cast<std::uintmax_t>(info.AllocationSize.QuadPart) : plain;
    }

    std::map<std::filesystem::path, std::uintmax_t> MadeFiles()
    {
        namespace fs = std::filesystem;
        std::map<fs::path, std::uintmax_t> out;
        const auto                         add = [&out](const fs::path& a_file) {
            std::error_code ec;
            const auto      size = SizeOnDrive(a_file, ec);
            out[a_file] = ec ? 0 : size;
        };
        // This mod's own folders, all in them
        for (const char* folder : { LookFiles::kNewLooks, LookFiles::kNewColours, "Data/meshes/ShowRaceMenuNPC",
                 "Data/meshes/actors/character/facegenmorphs/morphs/ShowRaceMenuNPC", LookFiles::kOldCopies }) {
            std::error_code ec;
            for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code fec;
                if (it->is_regular_file(fec)) {
                    add(it->path());
                }
            }
        }
        // RaceMenu's folders, only the files with this mod's name
        for (const char* folder : { LookFiles::kOldLooks, LookFiles::kOldColours }) {
            std::error_code ec;
            for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code fec;
                if (it->is_regular_file(fec) && Lower(PathText(it->path().filename())).starts_with("srmnpc_")) {
                    add(it->path());
                }
            }
        }
        return out;
    }

    std::pair<std::size_t, std::uintmax_t> DeleteMadeFiles()
    {
        namespace fs = std::filesystem;
        std::size_t    count = 0, kept = 0;
        std::uintmax_t bytes = 0;
        auto           remove = [&](const fs::path& a_file) {
            std::error_code ec;
            const auto      size = SizeOnDrive(a_file, ec);
            const bool      known = !ec;
            if (fs::remove(a_file, ec) && !ec) {
                ++count;
                bytes += known ? size : 0;
            } else {
                ++kept;
            }
        };
        // Saves of the version with looks in the save still have them: those NPCs count as reset there too
        for (const auto& name : LookFiles::Names()) {
            std::ifstream in(PresetJslot(name), std::ios::binary);
            GlobalLooks::NoteReset(GlobalLooks::OwnerOf(name, std::string(std::istreambuf_iterator<char>(in), {})));
        }
        // The look files (+ the previous / set aside versions) and the face colour copies. Never a .bak: that is the
        // original of a preset this mod wrote over.
        for (const char* folder : { LookFiles::kOldLooks, LookFiles::kOldColours, LookFiles::kOldCopies, LookFiles::kNewLooks, LookFiles::kNewColours, LookFiles::kNewCopies, LookFiles::kRemoved, SharePack::kOff }) {
            std::error_code       ec;
            std::vector<fs::path> files;
            for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
                const auto name = Lower(PathText(it->path().filename()));
                std::error_code fec;
                const bool ours = std::string_view(folder).find("CharGen/ShowRaceMenuNPC") != std::string_view::npos;  // all in it is this mod's
                if (it->is_regular_file(fec) && (ours || name.starts_with("srmnpc_")) &&
                    (name.ends_with(".jslot") || name.ends_with(".dds") || name.ends_with(".prev") || name.ends_with(".later"))) {
                    files.push_back(it->path());
                }
            }
            for (const auto& file : files) {
                remove(file);
            }
        }
        // The head part meshes, morph files and lists it made (made again at a game start with the mod on)
        for (const char* folder : { "Data/meshes/ShowRaceMenuNPC", "Data/meshes/actors/character/facegenmorphs/morphs/ShowRaceMenuNPC" }) {
            std::error_code       ec;
            std::vector<fs::path> files, dirs;
            for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code fec;
                if (it->is_directory(fec)) {
                    dirs.push_back(it->path());
                } else if (const auto ext = Lower(PathText(it->path().extension())); ext == ".nif" || ext == ".tri" || ext == ".ini") {
                    files.push_back(it->path());
                }
            }
            for (const auto& file : files) {
                remove(file);
            }
            std::ranges::sort(dirs, [](const fs::path& a_l, const fs::path& a_r) { return a_l.native().size() > a_r.native().size(); });
            dirs.emplace_back(folder);
            for (const auto& dir : dirs) {
                fs::remove(dir, ec);  // only when empty
            }
        }
        std::error_code ec;
        for (const char* folder : { LookFiles::kOldCopies, LookFiles::kNewCopies, LookFiles::kRemoved, SharePack::kOff, LookFiles::kBackups, LookFiles::kNewColours, LookFiles::kNewLooks }) {
            fs::remove(folder, ec);  // only when empty
        }
        logger::info("RealMenu: files made by this mod deleted - {} ({:.1f} MB on the drive), {} could not be deleted", count, bytes / (1024.0 * 1024.0), kept);
        for (const char* folder : { LookFiles::kNewLooks, LookFiles::kNewColours }) {  // edits of followers that are not in this game
            std::error_code       ec;
            std::vector<fs::path> files;
            for (fs::directory_iterator it(fs::path(folder) / LookFiles::kFollowers, ec), end; !ec && it != end; it.increment(ec)) {
                files.push_back(it->path());
            }
            for (const auto& file : files) {
                remove(file);
            }
        }
        {
            std::lock_guard lock(LookFiles::g_followerLock);
            LookFiles::g_followers.clear();
            LookFiles::g_followerErins.clear();
        }
        ForgetMeshFiles();
        SKSE::GetTaskInterface()->AddTask([]() { RescanOwnLooks("its files were deleted"); });
        return { count, bytes };
    }

    void RescanOwnLooks(std::string_view a_why)
    {
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownLookFiles.clear();
            g_bakedHeads.clear();  // read again with the files
        }
        logger::info("RealMenu: own looks read again ({})", a_why);
        FindOwnLooks();
    }

    // The NPC record an own look belongs to (a_owner = "_<plugin>_<id>"). Null: not loaded, or an NPC made while playing.
    RE::TESNPC* NpcOfOwner(const std::string& a_owner)
    {
        const auto [plugin, id] = GlobalLooks::FormOfOwner(a_owner);
        auto       data = RE::TESDataHandler::GetSingleton();
        return data && !plugin.empty() ? data->LookupForm<RE::TESNPC>(id, plugin) : nullptr;
    }

    // Main thread, before a save loads / a new game starts: the race + sex of every own look on its NPC's record, so the NPC
    // is built that way instead of being switched in front of the player. Not marked as changed: no save has it.
    void PutLookRacesOnRecords()
    {
        std::size_t looks = 0, changed = 0;
        for (const auto& name : LookFiles::Names()) {
            if (GlobalLooks::WasReset(name) || !OwnPresetComplete(name) || !LookGuard::MayPutOn(name, PresetJslot(name))) {
                continue;
            }
            std::ifstream     in(PresetJslot(name), std::ios::binary);
            const std::string text(std::istreambuf_iterator<char>(in), {});
            auto              base = NpcOfOwner(GlobalLooks::OwnerOf(name, text));
            if (!base) {
                continue;
            }
            const auto root = nlohmann::json::parse(text, nullptr, false);
            if (!root.is_object() || !root.contains("srmnpcSexRace") || !root["srmnpcSexRace"].is_object()) {
                continue;
            }
            ++looks;
            const auto& made = root["srmnpcSexRace"];
            const bool  female = made.value("female", base->IsFemale());
            auto        race = FormOfKey<RE::TESRace>(made.value("race", std::string()));
            if (!race || (base->race == race && base->IsFemale() == female)) {
                continue;
            }
            base->race = race;
            if (female) {
                base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
            } else {
                base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
            }
            ++changed;
        }
        logger::info("RealMenu: before the load - {} own look(s), the race / sex of {} put on their NPC's record", looks, changed);
    }

    bool LookStaysInSave(RE::Actor* a_actor)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        return !base || base->GetFormID() >= 0xFF000000 || !LfField(a_actor, "Preset").empty();
    }

    void OwnLooksGameLoading()
    {
        RaceSwitch::BodiesBackNow(true);  // a load right after a save
        KeepOwnLooksAgain();  // once, at the first game load / new game
        RestoreAdoptedLooks();  // looks adopted in the last loaded save are its own only
        LetFrozenGo();
        PutLookRacesOnRecords();  // after the plugin looks were kept
        g_lookMissing.clear();
        LeaveTurns({});
        g_gameLoading = true;
        g_bodiesEarly.clear();
        g_lookOpenWait.clear();
        ForgetFollowerBodies();
        g_lookRefused.clear();
        RaceSwitch::ForgetPresetSkins();
        RaceSwitch::ForgetHeights();
        SkinHorns::ShowAll();
        PartColours::Forget();
        ForgetPresetMeshes();
        std::lock_guard lock(g_ownLookLock);
        g_ownLookApplied.clear();
        g_ownLookDone.clear();
    }

    FollowerEdit FollowerEditOf(const std::string& a_preset)
    {
        FollowerEdit  edit;
        std::ifstream in(PresetJslot(a_preset));
        edit.root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
        if (edit.root.is_object()) {
            edit.race = FormOfKey<RE::TESRace>(edit.root.value(kLfRace, std::string()));
            if (!edit.race && edit.root.contains(kLfLook) && edit.root[kLfLook].is_object()) {
                edit.race = FormOfKey<RE::TESRace>(edit.root[kLfLook].value("race", std::string()));
            }
        }
        if (std::string key; ReadFile(RaceBackup(a_preset), key)) {
            key.erase(key.find_last_not_of(" \t\r\n") + 1);
            edit.original = FormOfKey<RE::TESRace>(key);
        }
        return edit;
    }

    void LooksOutOfSave()
    {
        std::vector<std::pair<RE::TESNPC*, bool>> flipped;  // record, the look's sex
        std::set<RE::FormID>                      followers;
        for (const auto& [id, presets] : LfFollowers()) {
            followers.insert(id);
            if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor->GetActorBase()) {
                followers.insert(actor->GetActorBase()->GetFormID());
            }
        }
        const auto kFace = RE::TESNPC::ChangeFlags::kFace;
        const auto kSex = RE::TESNPC::ChangeFlags::kGender;
        const auto kRace = RE::TESNPC::ChangeFlags::kRace;
        int        cleaned = 0, kept = 0;
        for (const auto& name : LookFiles::Names()) {
            if (GlobalLooks::WasReset(name)) {
                continue;  // an older save's edits: Reset NPC is still to come
            }
            std::ifstream     in(PresetJslot(name), std::ios::binary);
            const std::string text(std::istreambuf_iterator<char>(in), {});
            auto              base = NpcOfOwner(GlobalLooks::OwnerOf(name, text));
            const auto        own = OwnRaceSex(base);
            if (!base || !own || followers.contains(base->GetFormID())) {
                continue;
            }
            auto look = *own;  // a look from before the race was written into it: made on the plugin's
            if (const auto root = nlohmann::json::parse(text, nullptr, false); root.is_object() && root.contains("srmnpcSexRace") && root["srmnpcSexRace"].is_object()) {
                auto race = FormOfKey<RE::TESRace>(root["srmnpcSexRace"].value("race", std::string()));
                look = { race ? race->GetFormID() : own->first, root["srmnpcSexRace"].value("female", own->second) };
            }
            const bool female = base->IsFemale();
            const auto clean = GlobalLooks::CleanFor({ base->race ? base->race->GetFormID() : 0, female }, look, *own);
            base->RemoveChange(kFace);
            base->RemoveChange(kSex);
            if (const auto it = g_ownLooks.find(base->GetFormID()); it != g_ownLooks.end() && base->GetFullName() && it->second.name == base->GetFullName()) {
                base->RemoveChange(RE::TESNPC::ChangeFlags::kFullName);  // marked as changed, but it is the plugin's name
            }
            if (clean.dropRace) {
                base->RemoveChange(kRace);
            } else {
                ++kept;  // a werewolf form, a cure...: that race is the game's
            }
            if (clean.flipSex) {
                flipped.emplace_back(base, female);
                if (own->second) {
                    base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                } else {
                    base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                }
            }
            ++cleaned;
        }
        int resets = 0;
        for (const auto& owner : GlobalLooks::ResetOwners()) {
            auto base = NpcOfOwner(owner);
            auto it = base ? g_ownLooks.find(base->GetFormID()) : g_ownLooks.end();
            if (it != g_ownLooks.end() && !followers.contains(base->GetFormID()) && SameAsOwnLook(base, it->second)) {
                base->RemoveChange(kFace);
                base->RemoveChange(kSex);
                base->RemoveChange(kRace);
                ++resets;
            }
        }
        std::vector<std::pair<RE::TESNPC*, RE::TESRace*>> raced;  // follower record, the edited race
        for (const auto& [id, presets] : LfFollowers()) {
            auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
            auto base = actor ? actor->GetActorBase() : nullptr;
            if (!base || !LookFiles::IsFollower(presets.first)) {
                continue;
            }
            base->RemoveChange(kFace);  // Lazy Followers NG puts the preset on after a load
            const auto edit = FollowerEditOf(presets.first);
            // Its sex too: without this plugin the game builds the skeleton (idles) from the save's before Lazy Followers NG sets its own
            if (const auto own = OwnRaceSex(base); edit.root.is_object()) {
                const bool now = base->IsFemale();
                bool       save = now;
                if (edit.root.contains(kLfSex) && edit.root[kLfSex].is_object()) {
                    save = GlobalLooks::SexForSave(now, edit.root[kLfSex].value("female", now), edit.root[kLfSex].value("from", now));
                } else if (own && edit.root.contains(kLfLook) && edit.root[kLfLook].is_object()) {  // edited before the sex was kept by itself
                    save = GlobalLooks::SexForSave(now, edit.root[kLfLook].value("female", now), own->second);
                }
                if (save != now) {
                    flipped.emplace_back(base, now);
                    if (save) {
                        base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                    } else {
                        base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                    }
                    base->AddChange(kSex);
                }
            }
            // The original race has to be in the save: Mu Skeleton Editor and ErinRace look at it when the follower is built
            if (edit.original && base->race && base->race == edit.race && edit.race != edit.original) {
                raced.emplace_back(base, base->race);
                base->race = edit.original;
                base->AddChange(kRace);
            }
        }
        for (const auto id : RaceSwitch::NotedLookBodies()) {
            if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor->GetActorBase()) {
                if (const auto name = OwnPresetName(actor); LfField(actor, "Preset").empty()) {
                    KeepHairPos(actor, name);
                }
            }
        }
        logger::info("RealMenu: this save gets no look of {} edited NPC(s) and {} reset one(s); original sex on {} record(s) meanwhile, {} on a race of the "
                     "game's own kept",
            cleaned, resets, flipped.size(), kept);
        logger::info("RealMenu: {} edited Lazy Follower(s) are in this save on their original race", raced.size());
        RaceSwitch::BodiesOutOfSave([flipped, raced]() {
            for (const auto& [base, race] : raced) {
                base->race = race;
            }
            for (const auto& [base, female] : flipped) {
                if (female) {
                    base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                } else {
                    base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                }
            }
        });
    }

    bool LookFilesOf(RE::TESNPC* a_npc, std::string& a_owner, std::filesystem::path& a_jslot, std::filesystem::path& a_dds, std::string& a_race)
    {
        const auto name = OwnStemOfNpc(a_npc);
        if (name.empty() || !OwnPresetComplete(name)) {
            return false;
        }
        a_owner = SuffixOfNpc(a_npc);
        a_jslot = PresetJslot(name);
        a_dds = PresetDds(name);
        a_race.clear();
        std::ifstream in(a_jslot);
        const auto    root = nlohmann::json::parse(in, nullptr, false);
        if (root.is_object() && root.contains("srmnpcSexRace") && root["srmnpcSexRace"].is_object()) {
            if (auto race = FormOfKey<RE::TESRace>(root["srmnpcSexRace"].value("race", std::string())); race && race->GetFormEditorID()) {
                a_race = race->GetFormEditorID();
            }
        }
        return true;
    }

    bool InstallLook(RE::TESNPC* a_npc, nlohmann::ordered_json a_look, const std::string& a_dds, const std::string& a_pack, std::string& a_why)
    {
        const auto suffix = SuffixOfNpc(a_npc);
        if (suffix.empty()) {
            a_why = "its mod is not installed";
            return false;
        }
        if (g_active) {
            a_why = "RaceMenu is open";
            return false;
        }
        if (IsFollowersNpc(a_npc)) {
            a_why = "it is a Lazy Follower";
            return false;
        }
        if (!a_look.is_object() || !a_look.contains("headParts") || a_dds.empty()) {
            a_why = "its look is not complete";
            return false;
        }
        if (a_look.contains("srmnpcSexRace") && a_look["srmnpcSexRace"].is_object()) {
            if (const auto race = a_look["srmnpcSexRace"].value("race", std::string()); !race.empty() && !FormOfKey<RE::TESRace>(race)) {
                a_why = std::format("its race ({}) is not installed", race);
                return false;
            }
        }
        // A name this game run has not used (the game keeps a .dds it read in memory)
        const auto old = OwnStemOfNpc(a_npc);
        auto       name = old.empty() ? NewOwnName(a_npc, suffix) : NextOwnName(suffix, old);
        std::error_code ec;
        if (old.empty() && (UsedThisRun(name) || std::filesystem::exists(PresetJslot(name), ec) || std::filesystem::exists(PresetDds(name), ec))) {
            name = NextOwnName(suffix, name);
        }
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownNamesUsed.insert(Lower(OwnStem(name)));
        }
        LookFiles::UseShort(name, suffix);
        const auto jslot = PresetJslot(name), dds = PresetDds(name);
        // What belongs to this game, not to the one it was made in
        for (const char* key : { "srmnpcOwner", "srmnpcOBody", kImported }) {
            a_look.erase(key);
        }
        if (const auto owner = LookOwner(suffix); !owner.empty()) {
            a_look["srmnpcOwner"] = owner;
        }
        a_look[SharePack::kFromPack] = a_pack;
        if (auto file = a_npc->GetFile(0)) {
            auto winner = a_npc->GetFile(-1);
            a_look["srmnpcMadeFor"] = { { "file", file->GetFilename() }, { "id", static_cast<std::uint32_t>(std::strtoul(suffix.c_str() + suffix.size() - 6, nullptr, 16)) },
                { "winner", winner ? std::string(winner->GetFilename()) : std::string() } };
        }
        nlohmann::ordered_json before;
        if (!old.empty()) {
            std::ifstream in(PresetJslot(old));
            before = nlohmann::ordered_json::parse(in, nullptr, false);
        }
        if (before.is_object() && before.contains("srmnpcOBody")) {
            a_look["srmnpcOBody"] = before["srmnpcOBody"];
        } else {
            a_look[kImported] = true;
        }
        std::filesystem::create_directories(jslot.parent_path(), ec);
        std::filesystem::create_directories(dds.parent_path(), ec);
        bool written = false;
        {
            std::ofstream colours(dds, std::ios::binary | std::ios::trunc);
            colours.write(a_dds.data(), static_cast<std::streamsize>(a_dds.size()));
            std::ofstream look(jslot, std::ios::trunc);
            look << LookText(a_look, jslot);
            colours.close();
            look.close();
            written = !colours.fail() && !look.fail();
        }
        if (!written) {
            std::filesystem::remove(jslot, ec);
            std::filesystem::remove(dds, ec);
            LookFiles::UseLong(name);
            a_why = "its files could not be written";
            return false;
        }
        if (!old.empty()) {  // the edit it had here: a copy of the look stays in Backup\Looks
            LookFiles::KeepRemoved(PresetJslot(old), PathText(PresetJslot(old).filename()));
            std::filesystem::remove(PresetJslot(old), ec);
            std::filesystem::remove(PresetDds(old), ec);
        }
        GlobalLooks::NoteDone(suffix);
        GlobalLooks::NoteImported(name);
        {
            std::lock_guard lock(g_ownLookLock);
            if (!old.empty()) {
                g_ownLookFiles.erase(OwnStem(old));
                g_ownTrusted.erase(old);
                g_ownLookApplied.erase(old);
                g_ownLookDone.erase(old);
            }
            g_ownLookFiles.insert(OwnStem(name));
            g_ownTrusted.insert(name);  // MO2 can hide a new file for some seconds
            g_bakedHeads.erase(a_npc->GetFormID());
            ReadBakedHeadMark(jslot);
        }
        BakedTexturesForget();
        logger::info("RealMenu: {} [{:08X}] - imported look {}{}", a_npc->GetName() ? a_npc->GetName() : "?", a_npc->GetFormID(), name,
            old.empty() ? "" : std::format(" replaces {}", old));
        LookPack::Queue(name);
        // The ones that are here get it now, the others when they load
        if (auto lists = RE::ProcessLists::GetSingleton(); lists && Papyrus::GameReady()) {
            for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
                for (auto& handle : *handles) {
                    auto actor = handle.get();
                    if (actor && !actor->IsDeleted() && !actor->IsPlayerRef() && actor->GetActorBase() == a_npc && actor->Is3DLoaded()) {
                        RaceSwitch::ForgetActor(actor->GetFormID(), "imported look");
                        LookGuard::Begin(name, jslot);
                        ApplyOwnLook(actor.get(), name, "imported");
                    }
                }
            }
        }
        return true;
    }

    void GameIsLoaded()
    {
        g_gameLoading = false;
        for (const auto& [handle, name] : std::exchange(g_bodiesEarly, {})) {
            auto actor = handle.get();
            if (!actor || !actor->GetActorBase()) {
                continue;
            }
            NoteBodyBeforeImport(actor.get(), name);
            logger::info("RealMenu: {} - the save's RaceMenu data came after its look: body put on again", actor->GetDisplayFullName());
            RaceSwitch::PutLookBody(actor.get(), LookCache::Read(PresetJslot(name))->root, false);
        }
    }

    void CleanOlderSave()
    {
        if (!GlobalLooks::OlderSave()) {
            return;
        }
        struct Look
        {
            std::string            name;
            nlohmann::ordered_json root;
            bool                   reset = false, foreign = false;
        };
        std::unordered_map<RE::FormID, Look> looks;  // base NPC -> its look
        int                                  records = 0;
        for (const auto& name : LookFiles::Names()) {
            std::ifstream     in(PresetJslot(name), std::ios::binary);
            const std::string text(std::istreambuf_iterator<char>(in), {});
            auto              base = NpcOfOwner(GlobalLooks::OwnerOf(name, text));
            const auto        own = OwnLookOf(base);
            if (!base || !own) {
                continue;
            }
            Look look{ name, nlohmann::ordered_json::parse(text, nullptr, false), GlobalLooks::WasReset(name) };
            if (look.root.is_object() && look.root.contains("srmnpcSexRace") && look.root["srmnpcSexRace"].is_object()) {
                const auto& made = look.root["srmnpcSexRace"];
                auto        race = FormOfKey<RE::TESRace>(made.value("race", std::string()));
                look.foreign = (race && race != own->race) || made.value("female", own->female) != own->female;
            }
            if (look.reset && !SameAsOwnLook(base, *own)) {  // the record at once, so the NPC is built as the original
                if (own->race) {
                    base->race = own->race;
                }
                if (own->female) {
                    base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                } else {
                    base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                }
                ClearRaceOverlay(base, "reset in another save");
                EraseOverlayParts(base, base->GetName());
                RestoreOwnLook(base);
                ++records;
            }
            looks.emplace(base->GetFormID(), std::move(look));
        }
        if (looks.empty()) {
            return;
        }
        std::vector<RE::Actor*> actors;
        {
            const auto& [map, lock] = RE::TESForm::GetAllForms();
            const RE::BSReadLockGuard guard(lock);
            if (map) {
                for (const auto& [id, form] : *map) {
                    auto actor = form ? form->As<RE::Actor>() : nullptr;
                    auto base = actor && !actor->IsPlayerRef() && !actor->IsDeleted() ? actor->GetActorBase() : nullptr;
                    if (base && looks.contains(base->GetFormID())) {
                        actors.push_back(actor);
                    }
                }
            }
        }
        const auto noted = RaceSwitch::NotedLookBodies();
        int        resets = 0, kept = 0;
        for (auto actor : actors) {
            const auto& look = looks.at(actor->GetActorBase()->GetFormID());
            if (look.reset) {
                resets += ResetRemembered(actor, look.name, resets * 300) ? 1 : 0;
            } else if (std::ranges::find(noted, actor->GetFormID()) == noted.end() && !LookStaysInSave(actor)) {
                RaceSwitch::NoteLookBody(actor, look.root, look.foreign, true);
                ++kept;
            }
        }
        logger::info("RealMenu: a save with looks in it - {} record(s) of reset NPCs put back, {} NPC(s) being reset, the bodies of {} more stay out of "
                     "the next save",
            records, resets, kept);
    }

    void RescueOldSaveRaces()
    {
        // 3 s after the load: Lazy Followers has applied her preset by then (its pass runs ~1.2 s into the load)
        std::thread([]() {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            SKSE::GetTaskInterface()->AddTask([]() {
                for (const auto& [id, presets] : LfFollowers()) {
                    auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                    auto base = actor ? actor->GetActorBase() : nullptr;
                    auto now = actor ? actor->GetRace() : nullptr;
                    const auto& preset = presets.first;
                    if (!base || !now || preset.empty() || LookFiles::IsFollower(preset) || !RaceSwitch::FollowerBehind(preset, LfSaved(presets))) {
                        continue;  // the save goes with this preset file: its race is right
                    }
                    RE::TESRace* race = nullptr;
                    std::string  from;
                    if (std::ifstream in(PresetJslot(preset)); in && LfSaved(presets)) {
                        const auto root = nlohmann::json::parse(in, nullptr, false);
                        if (root.is_object()) {
                            race = FormOfKey<RE::TESRace>(root.value(kLfRace, std::string()));
                            if (!race && root.contains(kLfLook) && root[kLfLook].is_object()) {
                                race = FormOfKey<RE::TESRace>(root[kLfLook].value("race", std::string()));
                            }
                            from = "the one its preset was last edited on";
                        }
                    }
                    if (race == now) {
                        continue;
                    }
                    // the races her preset's head (face part) is made for
                    std::set<RE::TESRace*> fits;
                    if (std::ifstream in(PresetJslot(preset)); in) {
                        const auto root = nlohmann::ordered_json::parse(in, nullptr, false);
                        if (root.is_object() && root.contains("headParts") && root["headParts"].is_array()) {
                            for (const auto& entry : root["headParts"]) {
                                auto part = PresetPart(entry);
                                if (part && part->type == RE::BGSHeadPart::HeadPartType::kFace && part->validRaces) {
                                    for (auto form : part->validRaces->forms) {
                                        if (auto race = form ? form->As<RE::TESRace>() : nullptr) {
                                            fits.insert(race);
                                        }
                                    }
                                }
                            }
                        }
                    }
                    if (!race && (fits.empty() || fits.contains(now))) {
                        continue;  // her race fits her preset (or the preset says nothing)
                    }
                    // which of them: kept before the first edit > the preset's own race > the save's kept look of one of
                    // them > the one named like her race now (NordRace -> 00UBE_NordRace)
                    if (std::string key; !race && ReadFile(RaceBackup(preset), key)) {
                        if (auto r = FormOfKey<RE::TESRace>(key); r && fits.contains(r)) {
                            race = r;
                            from = "kept before the first edit";
                        }
                    }
                    if (!race) {
                        if (auto r = PresetRaceOf(preset); r && fits.contains(r)) {
                            race = r;
                            from = "its preset's race";
                        }
                    }
                    if (!race) {
                        std::vector<RE::TESRace*> kept;
                        for (const auto rid : RaceSwitch::KeptRacesOf(actor->GetFormID())) {
                            if (auto r = RE::TESForm::LookupByID<RE::TESRace>(rid); r && fits.contains(r)) {
                                kept.push_back(r);
                            }
                        }
                        if (kept.size() == 1) {
                            race = kept.front();
                            from = "its look kept in this save";
                        }
                    }
                    if (!race) {
                        std::string stem = now->GetFormEditorID() ? now->GetFormEditorID() : "";
                        if (stem.ends_with("Race")) {
                            stem.resize(stem.size() - 4);
                        }
                        std::vector<RE::TESRace*> named;
                        for (auto r : fits) {
                            const std::string eid = r->GetFormEditorID() ? r->GetFormEditorID() : "";
                            if (!stem.empty() && eid.find(stem) != std::string::npos) {
                                named.push_back(r);
                            }
                        }
                        if (named.size() == 1) {
                            race = named.front();
                            from = "the one named like her race now";
                        }
                    }
                    if (!race) {
                        logger::info("RealMenu: old save - {} [{:08X}] is {} but its preset {} is for other races; which one is not known - left",
                            actor->GetDisplayFullName(), id, now->GetFormEditorID(), preset);
                        continue;
                    }
                    logger::info("RealMenu: a save from before its preset's last change - {} [{:08X}] race {} -> {} ({}): its preset {} is made for it",
                        actor->GetDisplayFullName(), id, now->GetFormEditorID(), race->GetFormEditorID(), from, preset);
                    actor->SwitchRace(race, false);
                    SetRecordRace(base, race, "old save");
                    base->AddChange(RE::TESNPC::ChangeFlags::kRace);  // the next save keeps it
                    FaceSetFitsRace(actor, "old save");
                    struct Message
                    {
                        RE::FormID ref;
                        RE::FormID race;
                    } msg{ actor->GetFormID(), race->GetFormID() };
                    constexpr std::uint32_t kLfRaceReset = 'SRRR';  // Lazy Followers NG keeps her slot's race in step
                    SKSE::GetMessagingInterface()->Dispatch(kLfRaceReset, &msg, sizeof(msg), "Lazy Followers NG");
                    // Her whole preset again on the new race, like Reset
                    // Lazy Follower (paints, body morphs / OBody, transforms), and her Erin skin if she has an Erin preset
                    ReapplyLook(actor, preset);
                    RaceSwitch::LoadErinSkinLater(actor, presets.second, "old save");
                }
            });
        }).detach();
    }
}
