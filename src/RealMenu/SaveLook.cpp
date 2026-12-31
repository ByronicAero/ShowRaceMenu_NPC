// SaveLook - saving an NPC's look at Done: its file, its name, what RaceMenu's preset format has no place for.

#include "Internal.h"
#include "PlainHair.h"

namespace RealMenu
{
    // Tint .dds of a RaceMenu preset (what skee's mapped preset puts on her face).
    std::filesystem::path PresetDds(const std::string& a_name)
    {
        return LookFiles::Dds(a_name);
    }

    // Our own preset name for a default NPC (skee's mapped preset is per base NPC):
    // "SRMNPC_<name>_<plugin>_<base local id>" (0.4.261; before: ShowRaceMenu_) (in CharGen\Exported) - an existing file with the same
    // "_<plugin>_<id>" end is used (the NPC's name may have changed). "" for the player or a base made while playing.
    // a base made while playing (FF...) with a placed reference from a plugin: keyed by that reference.
    // The "_<plugin>_<local id>" end of an actor's own preset names ("" for the player / a base made while
    // playing with no placed reference from a plugin).
    std::string OwnSuffix(RE::Actor* a_npc)
    {
        auto         base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        RE::TESForm* key = base;
        if (base && base->GetFormID() >= 0xFF000000 && a_npc->GetFormID() < 0xFF000000) {
            key = a_npc;
        }
        auto file = key && key->GetFormID() < 0xFF000000 ? key->GetFile(0) : nullptr;
        if (!file) {
            return {};
        }
        const auto local = file->IsLight() ? key->GetFormID() & 0xFFF : key->GetFormID() & 0xFFFFFF;
        return std::format("_{}_{:06X}", file->GetFilename(), local);
    }

    // Whose look it is, for its .jslot: "<plugin>|<id>" of OwnSuffix; "" when there is none or it is not plain ASCII (a look
    // file is UTF-8 only; such a look keeps the plugin in its file name).
    std::string LookOwner(const std::string& suffix)
    {
        if (suffix.size() < 9 || std::ranges::any_of(suffix, [](char c) { return static_cast<unsigned char>(c) >= 128; })) {
            return {};
        }
        return suffix.substr(1, suffix.size() - 8) + "|" + suffix.substr(suffix.size() - 6);
    }

    // Version of an own preset name "SRMNPC_<name>~<N>_<plugin>_<id>" (no "~<N>" = 0). a_suffixLen = the
    // length of its "_<plugin>_<id>" end.
    int OwnVersion(const std::string& a_stem, std::size_t a_suffixLen)
    {
        if (a_stem.size() <= a_suffixLen) {
            return 0;
        }
        const auto head = a_stem.substr(0, a_stem.size() - a_suffixLen);
        const auto tilde = head.rfind('~');
        if (tilde == std::string::npos || tilde + 1 >= head.size() ||
            !std::all_of(head.begin() + tilde + 1, head.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            return 0;
        }
        return std::atoi(head.c_str() + tilde + 1);
    }

    // True if a_stem is one of the own preset names ending in a_suffix.
    bool OwnStemMatches(const std::string& a_stem, const std::string& a_suffix)
    {
        return !a_suffix.empty() && a_stem.size() > a_suffix.size() &&
               Lower(a_stem.substr(a_stem.size() - a_suffix.size())) == Lower(a_suffix);
    }

    std::string OwnPresetName(RE::Actor* a_npc)
    {
        auto       base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        const auto suffix = OwnSuffix(a_npc);
        if (!base || suffix.empty()) {
            return {};
        }
        {
            // The newest version of her own preset (one per Done, the older ones are deleted when it is on)
            std::lock_guard lock(g_ownLookLock);
            std::string     best;
            int             bestVersion = -1;
            for (const auto& stem : g_ownLookFiles) {
                if (OwnStemMatches(stem, suffix)) {
                    if (const auto v = OwnVersion(stem, suffix.size()); v > bestVersion) {
                        best = stem;
                        bestVersion = v;
                    }
                }
            }
            if (!best.empty()) {
                return best;
            }
        }
        return NewOwnName(base, suffix);
    }

    // The first own preset name of an NPC record: "SRMNPC_<name>_<plugin>_<id>".
    std::string NewOwnName(RE::TESNPC* base, const std::string& suffix)
    {
        std::string name;
        for (const char c : std::string(base->GetName() ? base->GetName() : "")) {
            if (std::string_view("<>:\"/\\|?*&").find(c) == std::string_view::npos && static_cast<unsigned char>(c) >= 32) {
                name += c;
            }
        }
        // a name the code page can't hold keeps only
        // its plain ASCII letters (the "_<plugin>_<id>" end keeps the file unique; skee gets a name every file API can open).
        // A name the code page holds stays as before (existing files keep their names).
        if (!PathSafe(name)) {
            std::erase_if(name, [](char c) { return static_cast<unsigned char>(c) >= 128; });
        }
        while (!name.empty() && (name.back() == ' ' || name.back() == '.')) {
            name.pop_back();
        }
        if (name.empty()) {
            name = "NPC";
        }
        return std::format("SRMNPC_{}{}", name, suffix);  // was ShowRaceMenu_ (user: one name format)
    }

    // File stem of an own preset name (without the folder).
    std::string OwnStem(const std::string& a_name)
    {
        return PathText(PathOf(a_name).filename());
    }

    // The name for this Done's own preset - a NEW file name each
    // Done ("SRMNPC_<name>~<N+1>_<plugin>_<id>"), so the game never shows a copy of an older Done's .dds that it
    // still keeps in memory under the same path. a_current = her preset now (no matching end = a_current kept).
    std::string NextOwnName(const std::string& suffix, const std::string& a_current)
    {
        if (a_current.empty() || suffix.empty() || !OwnStemMatches(a_current, suffix)) {
            return a_current;
        }
        int highest = OwnVersion(a_current, suffix.size());
        {
            std::lock_guard lock(g_ownLookLock);
            for (const auto& stem : g_ownLookFiles) {
                if (OwnStemMatches(stem, suffix)) {
                    highest = std::max(highest, OwnVersion(stem, suffix.size()));
                }
            }
        }
        auto head = a_current.substr(0, a_current.size() - suffix.size());
        if (const auto tilde = head.rfind('~'); tilde != std::string::npos && OwnVersion(a_current, suffix.size()) > 0) {
            head.erase(tilde);
        }
        if (head.starts_with("ShowRaceMenu_")) {  // an older file's next version gets the SRMNPC_ name
            head.replace(0, 13, "SRMNPC_");
        }
        for (int v = highest + 1;; ++v) {
            auto            name = std::format("{}~{}{}", head, v, suffix);
            std::error_code ec;
            if (!std::filesystem::exists(PresetJslot(name), ec) && !std::filesystem::exists(PresetDds(name), ec) &&
                !UsedThisRun(name)) {
                return name;
            }
        }
    }

    // 0.5.21 (user video 2026-12-09 16-18-26: Serana's face PURPLE = missing texture on going back into RaceMenu after
    // a race change + Done; log 16:19: the Done after a Reset NPC reused the first name 'SRMNPC_Serana_..._002B6C'
    // written at 15:41 and deleted since -> skee's new .dds under that path stayed unreadable (MO2 / the game's copy
    // of the path), 'waited 1000 ms', the reopen 1.4 s later released the held menu colours and the rebuilt head
    // pointed at the unreadable file). True if a_name was written as an own preset earlier in this game run.
    bool UsedThisRun(const std::string& a_name)
    {
        std::lock_guard lock(g_ownLookLock);
        return g_ownNamesUsed.contains(Lower(OwnStem(a_name)));
    }

    // Her own preset exists and is whole (skee's save went in: head parts) and has its .dds.
    // 0.4.252 (user 2026-11-29 09:46: skee wrote the .dds at 09:46:09.526 - file on disk - yet exists() said no for 3 s
    // under MO2's virtual file system): a file counts when it can be opened and has bytes.
    bool FileReadable(const std::filesystem::path& a_path)
    {
        std::ifstream in(a_path, std::ios::binary | std::ios::ate);
        return in.good() && in.tellg() > 0;
    }

    // 0.5.25 (user: 'speed it up' - log 2026-12-05 11:56: skee wrote the .dds at 26.144, ifstream saw nothing for the whole
    // 3 s wait): the game's own file loader (it loads the look's tint) sees an own look's .dds.
    bool GameReadable(const std::string& a_name)
    {
        // The path was "Textures\CharGen\Exported\{}" - unescaped backslashes, so it named a file that never exists
        GameFile inFile(LookFiles::GameDds(a_name));
        auto& in = *inFile;
        return in.good() && in.stream && in.stream->totalSize > 0;
    }

    // a_why (optional) gets what is missing (user 2026-11-29 01:30: 'incomplete - removed' with no reason).
    bool OwnPresetComplete(const std::string& a_name, std::string* a_why)
    {
        auto say = [&](std::string a_text) {
            if (a_why) {
                *a_why = std::move(a_text);
            }
            return false;
        };
        try {
            if (a_name.empty()) {
                return say("no name");
            }
            bool trusted = false;  // skee's export wrote it this game run (MO2 can hide it for seconds)
            {
                std::lock_guard lock(g_ownLookLock);
                trusted = g_ownTrusted.contains(a_name);
            }
            if (!trusted && !FileReadable(PresetDds(a_name))) {
                return say("no face tint file " + PathText(PresetDds(a_name)));
            }
            const auto look = LookCache::Read(PresetJslot(a_name));
            if (look->text.empty()) {
                return say("no preset file " + PathText(PresetJslot(a_name)));
            }
            const auto& root = look->root;
            if (!root.is_object()) {
                return say("preset file not readable JSON");
            }
            return root.contains("headParts") ? true : say("preset file has no head parts (only colours)");
        } catch (const std::exception& e) {
            return say(std::string("error: ") + e.what());
        }
    }

    // "<file>.srmnpc.bak" next to a_file, made once (the original before our first write).
    void BackupOnce(const std::filesystem::path& a_file)
    {
        if (LookFiles::IsOwnPath(PathText(a_file))) {
            return;  // our own preset (Reset NPC deletes it) - no backup
        }
        if (PathText(a_file.parent_path().filename()) == LookFiles::kFollowers) {
            return;  // the edit's own file: the preset itself is untouched
        }
        auto backup = a_file;
        backup = SideFile(backup, "bak");
        if (std::filesystem::exists(a_file) && !std::filesystem::exists(backup)) {
            std::error_code ec;
            std::filesystem::create_directories(backup.parent_path(), ec);
            std::filesystem::copy_file(a_file, backup);
        }
    }

    // A preset's file from the path RaceMenu gives (relative to the game's folder or to Data).
    std::filesystem::path SavedPresetPath(const std::string& a_path)
    {
        const std::filesystem::path path = PathOf(a_path);
        const auto                  data = std::filesystem::path("Data") / path;
        return !std::filesystem::exists(path) && std::filesystem::exists(data) ? data : path;
    }

    // 0.5.31 (user 2026-12-09: a preset saved on Eudora in the Presets tab ('Test NPC') loaded back everything but the
    // makeup - its tintInfo was null): skee's SaveJsonPreset writes tints only for the player (its own tint list); in an
    // NPC session the actor's colours are the session list. After the real save they go into the file in skee's layout
    // (color, index, texture) - a picked Makeup texture as its texture + srmnpcBase = the layer's original (read by
    // LoadPresetTints / the Presets load). Only in an NPC session; a_path as RaceMenu gave it (relative to the game's
    // folder or to Data).
    // Every preset saved in the Presets tab says which race + sex it was saved on ("srmnpcRace"): UBE parts fit every UBE race, so the
    // file alone does not show it. RaceMenu and other mods skip keys they don't know.
    void RaceIntoPreset(const char* a_path)
    {
        auto actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        auto base = actor ? actor->GetActorBase() : nullptr;
        auto race = actor ? actor->GetRace() : nullptr;
        if (!a_path || IsTempLookFile(a_path) || !base || !race || !race->GetFormEditorID()) {
            return;
        }
        const auto path = SavedPresetPath(a_path);
        try {
            std::ifstream in(path);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object()) {
                return;
            }
            root["srmnpcRace"] = { { "race", race->GetFormEditorID() }, { "female", base->IsFemale() } };
            std::ofstream out(path, std::ios::trunc);
            out << root.dump(3);
            logger::info("RealMenu: preset {} - saved on {} {}: written into it", PathText(path), base->IsFemale() ? "female" : "male", race->GetFormEditorID());
        } catch (const std::exception& e) {
            logger::warn("RealMenu: preset {} - its race not written ({})", PathText(path), e.what());
        }
    }

    void SessionTintsIntoPreset(const char* a_path)
    {
        RaceIntoPreset(a_path);
        if (!g_active && a_path) {
            PlayerLookIntoPreset(a_path);  // saved on the player
            return;
        }
        auto list = g_active && g_opened ? ShadowTints() : nullptr;
        if (!list || !a_path) {
            return;
        }
        const auto path = SavedPresetPath(a_path);
        try {
            std::ifstream in(path);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object()) {
                logger::warn("RealMenu: saved preset {} not readable - its colours not added", PathText(path));
                return;
            }
            auto tints = nlohmann::ordered_json::array();
            for (std::uint32_t i = 0; i < list->size(); ++i) {
                const auto entry = (*list)[i];
                if (!entry || !entry->texture) {
                    continue;
                }
                nlohmann::ordered_json tint;
                tint["color"] = TintColor(entry);
                tint["index"] = i;
                tint["texture"] = TintTexture(entry);
                if (const auto it = g_texOrig.find(entry); it != g_texOrig.end()) {
                    tint["srmnpcBase"] = it->second;
                }
                tints.push_back(std::move(tint));
            }
            root["tintInfo"] = std::move(tints);
            // An NPC with no hair colour on its record: skee writes none, and loads that as black. The one its hair shows then
            if (root.contains("actor") && root["actor"].is_object() && !root["actor"].contains("hairColor")) {
                const auto npc = SessionNpc();
                if (const auto shown = ShownHairColor(npc.get())) {
                    root["actor"]["hairColor"] = *shown;
                    logger::info("RealMenu: the preset gets the colour the NPC's hair shows ({:06X}), its record has none", *shown);
                }
            }
            ReplacerLookInto(root);  // what only its baked FaceGen files have
            RealErinParts(root);
            // RaceMenu's presets have no place for ErinRace's own data (skin, extra colours, eyes)
            if (const auto npc = SessionNpc()) {
                if (const auto erin = ErinTextNow(npc.get(), true); !erin.empty()) {
                    root["srmnpcErinPreset"] = erin;
                    logger::info("RealMenu: the NPC's Erin extras go into the preset too ({} bytes)", erin.size());
                }
            }
            std::ofstream out(path, std::ios::trunc);
            out << root.dump(3);
            logger::info("RealMenu: preset {} saved on the NPC - its {} colour layers written into it (skee writes the player's only)",
                PathText(path), root["tintInfo"].size());
        } catch (const std::exception& e) {
            logger::warn("RealMenu: saved preset's colours not added - {}", e.what());
        }
    }

    // Runs a_fn on skee's in-memory preset of a_npc (PresetData: +0 weight, +4 hairColor, +0x38 vector<SInt32>
    // presets, +0x50 vector<float> morphs) under skee's lock. False if skee is not 0.4.20 or she has none.
    bool WithMappedPreset(RE::TESNPC* a_npc, const std::function<void(std::byte*)>& a_fn)
    {
        const auto  skee = Skee::Base();
        const auto& sk = Skee::Get();
        if (!skee || !Skee::CodeIs(sk.presetRef, sk.presetRefBytes) || (sk.presetLock && !Skee::CodeIs(sk.lockFn, sk.lockFnBytes)) ||
            (sk.unlockFn && !Skee::CodeIs(sk.unlockFn, sk.unlockFnBytes))) {
            logger::warn("RealMenu: skee64 preset map not found (not RaceMenu 0.4.20 / 0.4.16 / 0.5.0?) - its preset in memory not updated");
            return false;
        }
        // RaceMenu 0.5.0 - a std::mutex, locked / unlocked with skee's own _Mtx_lock / _Mtx_unlock (static CRT).
        // skee's _Mtx_lock (4D9600) counts up if this thread holds it already (recursive like 0.4.20's SimpleLock); non-zero
        // = error, no throw - then the preset is left alone.
        if (sk.unlockFn) {
            auto mutex = reinterpret_cast<void*>(skee + sk.presetLock);
            if (reinterpret_cast<int (*)(void*)>(skee + sk.lockFn)(mutex) != 0) {
                logger::warn("RealMenu: skee64 preset map lock not taken - its preset in memory not updated");
                return false;
            }
            bool       found = false;
            const auto head = *reinterpret_cast<std::uintptr_t*>(skee + sk.presetListHead);
            for (auto node = head ? *reinterpret_cast<std::uintptr_t*>(head) : 0; node && node != head;
                 node = *reinterpret_cast<std::uintptr_t*>(node)) {
                if (*reinterpret_cast<RE::TESNPC**>(node + 0x10) == a_npc) {
                    if (auto data = *reinterpret_cast<std::byte**>(node + 0x18)) {
                        a_fn(data);
                        found = true;
                    }
                    break;
                }
            }
            reinterpret_cast<int (*)(void*)>(skee + sk.unlockFn)(mutex);
            return found;
        }
        // Under its SimpleLock; 0.4.16 (SE) has none (0.5.109)
        auto lock = sk.presetLock ? reinterpret_cast<volatile long*>(skee + sk.presetLock) : nullptr;  // [0] owner thread id, [1] lock count
        if (lock) {
            REL::Relocation<void (*)(volatile long*)> lockFn{ skee + sk.lockFn };
            lockFn(lock);
        }
        bool       found = false;
        const auto head = *reinterpret_cast<std::uintptr_t*>(skee + sk.presetListHead);
        for (auto node = head ? *reinterpret_cast<std::uintptr_t*>(head) : 0; node && node != head;
             node = *reinterpret_cast<std::uintptr_t*>(node)) {
            if (*reinterpret_cast<RE::TESNPC**>(node + 0x10) == a_npc) {
                if (auto data = *reinterpret_cast<std::byte**>(node + 0x18)) {
                    a_fn(data);
                    found = true;
                }
                break;
            }
        }
        // SimpleLock::Release, as skee does it.
        if (lock && static_cast<DWORD>(lock[0]) == GetCurrentThreadId()) {
            if (lock[1] == 1) {
                lock[0] = 0;
                _InterlockedCompareExchange(&lock[1], 0, 1);
            } else {
                _InterlockedDecrement(&lock[1]);
            }
        }
        return found;
    }

    // skee's in-memory preset of a_npc (what it recolours her hair from on every head build): hairColor = a_value.
    bool SetMappedHairColor(RE::TESNPC* a_npc, std::uint32_t a_value)
    {
        return WithMappedPreset(a_npc, [a_value](std::byte* a_data) { *reinterpret_cast<std::uint32_t*>(a_data + 4) = a_value; });
    }

    // skee's in-memory preset of a_npc gets her current face morphs / face parts / weight (0.4.44): skee copies
    // them back into her TESNPC on every head build, so a rebuild would undo the menu's face sliders.
    // Her hair colour too - skee's
    // RegenerateHead hook (ApplyMappedPreset, skee source) recolours every HairTint part (hair, BROWS, beard) from
    // this preset's hairColor on each head part build, so after a Presets-tab load her old colour came back.
    // Returns false if she has no preset in skee's memory.
    bool SyncMappedFace(RE::TESNPC* a_npc)
    {
        auto face = a_npc ? a_npc->faceData : nullptr;
        if (!face) {
            return false;
        }
        return WithMappedPreset(a_npc, [a_npc, face](std::byte* a_data) {
            *reinterpret_cast<float*>(a_data) = a_npc->weight;
            if (auto hair = a_npc->headRelatedData ? a_npc->headRelatedData->hairColor : nullptr) {
                *reinterpret_cast<std::uint32_t*>(a_data + 4) = static_cast<std::uint32_t>(hair->color.red) << 16 |
                                                                 static_cast<std::uint32_t>(hair->color.green) << 8 |
                                                                 static_cast<std::uint32_t>(hair->color.blue);
            }
            if (IsEmptyFace(face)) {
                return;  // it has no face sliders of its own yet: skee's stay
            }
            auto pb = *reinterpret_cast<std::int32_t**>(a_data + 0x38);
            auto pe = *reinterpret_cast<std::int32_t**>(a_data + 0x40);
            for (std::ptrdiff_t i = 0; pb && i < pe - pb && i < RE::TESNPC::FaceData::Parts::kTotal; ++i) {
                pb[i] = face->parts[i];
            }
            auto mb = *reinterpret_cast<float**>(a_data + 0x50);
            auto me = *reinterpret_cast<float**>(a_data + 0x58);
            for (std::ptrdiff_t i = 0; mb && i < me - mb && i < RE::TESNPC::FaceData::Morphs::kTotal; ++i) {
                mb[i] = face->morphs[i];
            }
        });
    }

    // Menu closing: her hair colour into her preset's .jslot (actor.hairColor) if it differs - Lazy Followers puts
    // the preset back on her when her 3D reloads, so a colour only in the game's form would be lost (0.4.26).
    void SaveHairColor(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto color = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
        if (g_lfPreset.empty() || !color) {
            logger::info("RealMenu: hair colour not kept ({})", g_lfPreset.empty() ? "no Lazy Followers preset" : "it has no hair colour");
            return;
        }
        const auto value = static_cast<std::uint32_t>(color->color.red) << 16 | static_cast<std::uint32_t>(color->color.green) << 8 |
                           static_cast<std::uint32_t>(color->color.blue);
        const bool mapped = SetMappedHairColor(base, value);
        logger::info("RealMenu: hair colour {:06X} {} skee's preset in memory", value, mapped ? "set in" : "- it has no");
        try {
            LookFiles::BeginFollower(g_lfPreset);
            const auto    jslot = PresetJslot(g_lfPreset);
            std::ifstream in(jslot);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object() || !root.contains("actor") || !root["actor"].is_object()) {
                logger::info("RealMenu: {} has no actor block - hair colour not written", PathText(jslot));
                return;
            }
            auto& actor = root["actor"];
            if (actor.contains("hairColor") && actor["hairColor"].is_number_unsigned() && actor["hairColor"].get<std::uint32_t>() == value) {
                logger::info("RealMenu: hair colour unchanged ({:06X})", value);
                return;
            }
            BackupOnce(jslot);
            actor["hairColor"] = value;
            std::ofstream out(jslot, std::ios::trunc);
            out << LookText(root, jslot);
            logger::info("RealMenu: hair colour {:06X} written to {}", value, PathText(jslot));
        } catch (const std::exception& e) {
            logger::warn("RealMenu: hair colour not saved - {}", e.what());
        }
    }

    // a default NPC with NO
    // hair colour form (her colour is baked into her FaceGen head, mesh tint B8B0A0) got an own preset without
    // actor.hairColor; skee's mapped preset then recolours every HairTint part on each head build from hairColor 0 =
    // black (skee PresetInterface.cpp: tint = hairColor / 255 * 2). Now the colour her hair shows is written in skee's
    // scale (mesh tint / 2) - the actor block is made if missing (weight = hers, as skee's own save writes it).
    // The colour the actor's hair shows now in skee's / the menu's scale (first HairTint mesh tint / 2) - for
    // an actor with no hair colour form (none = no HairTint mesh on the face). Main thread.
    std::optional<std::uint32_t> ShownHairColor(RE::Actor* a_npc)
    {
        auto                         node = a_npc ? a_npc->GetFaceNode() : nullptr;
        std::optional<std::uint32_t> value;
        if (!node) {
            return value;
        }
        // Its hair's own shape first: the eyebrows can have another colour, and they come first on some heads (Bagrak)
        using HT = RE::BGSHeadPart::HeadPartType;
        std::map<std::string, HT> types;
        const auto                base = a_npc->GetActorBase();
        for (std::int8_t i = 0; base && base->headParts && i < base->numHeadParts; ++i) {
            if (auto part = base->headParts[i]) {
                types.insert_or_assign(part->formEditorID.c_str(), part->type.get());
                for (auto extra : part->extraParts) {
                    if (extra) {
                        types.try_emplace(extra->formEditorID.c_str(), part->type.get());
                    }
                }
            }
        }
        int best = 0;  // 3 = hair, 2 = a shape no part names, 1 = eyebrows, beard...
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
            auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            const auto type = types.find(a_geo->name.c_str() ? a_geo->name.c_str() : "");
            const int  rank = type == types.end() ? 2 : type->second == HT::kHair ? 3 : 1;
            if (rank > best && mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint && !PartColours::Paints(a_geo) && !PlainHair::PaintsBrows(a_geo)) {
                best = rank;
                const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                auto half = [](float v) { return static_cast<std::uint32_t>(std::clamp(v * 255.0f / 2.0f + 0.5f, 0.0f, 255.0f)); };
                value = half(c.red) << 16 | half(c.green) << 8 | half(c.blue);
            }
            return best == 3 ? RE::BSVisit::BSVisitControl::kStop : RE::BSVisit::BSVisitControl::kContinue;
        });
        return value;
    }

    // An actor with no hair colour form gets its shown hair colour written into its own look file a_name.
    void KeepShownHairColor(RE::Actor* a_npc, const std::string& a_name)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base || (base->headRelatedData && base->headRelatedData->hairColor)) {
            return;  // a colour form: skee's own save already wrote it
        }
        auto value = ShownHairColor(a_npc);  // shared with FillMakeupList
        try {
            const auto    jslot = PresetJslot(a_name);
            std::ifstream in(jslot);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object()) {
                return;
            }
            // its baked hair's own tint: the shown one can be the race's default by now
            if (const auto baked = BakedTexturesOfLook(root, base); baked && base->headParts) {
                for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                    auto part = base->headParts[i];
                    if (!part || part->type != RE::BGSHeadPart::HeadPartType::kHair) {
                        continue;
                    }
                    if (const auto it = baked->hairTints.find(part->formEditorID.c_str()); it != baked->hairTints.end()) {
                        const auto half = [tint = it->second](int a_shift) { return (((tint >> a_shift) & 0xFF) / 2) << a_shift; };
                        value = half(16) | half(8) | half(0);
                        break;
                    }
                }
            }
            if (!value) {
                return;
            }
            if (!root.contains("actor") || !root["actor"].is_object()) {
                root["actor"] = { { "weight", base->weight } };
            }
            if (root["actor"].contains("hairColor")) {
                return;
            }
            root["actor"]["hairColor"] = *value;
            root["srmnpcHairShown"] = true;  // copied from its hair, not picked: PutLookHairColor leaves it alone
            std::ofstream out(jslot, std::ios::trunc);
            out << LookText(root, jslot);
            logger::info("RealMenu: {} has no hair colour of its own - its hair's shown colour {:06X} (skee scale) written to {}",
                a_npc->GetDisplayFullName(), *value, PathText(jslot));
        } catch (const std::exception& e) {
            logger::warn("RealMenu: shown hair colour not written - {}", e.what());
        }
    }

    // "<plugin>|<local id hex>" like skee's preset files.
    std::string FormIdentifier(RE::TESForm* a_form)
    {
        auto file = a_form ? a_form->GetFile(0) : nullptr;
        if (!file) {
            return {};
        }
        const auto local = file->IsLight() ? a_form->GetFormID() & 0xFFF : a_form->GetFormID() & 0xFFFFFF;
        return std::format("{}|{:06X}", file->GetFilename(), local);
    }

    // Head part of a preset entry ("formIdentifier" "<plugin>|<hex>"), null if not found.
    RE::BGSHeadPart* PresetPart(const nlohmann::ordered_json& a_entry)
    {
        if (!a_entry.is_object() || !a_entry.contains("formIdentifier") || !a_entry["formIdentifier"].is_string()) {
            return nullptr;
        }
        const auto id = a_entry["formIdentifier"].get<std::string>();
        const auto bar = id.find('|');
        if (bar == std::string::npos) {
            return nullptr;
        }
        try {
            const auto plugin = id.substr(0, bar);
            const auto local = LocalIdIn(plugin, static_cast<RE::FormID>(std::stoul(id.substr(bar + 1), nullptr, 16)));
            auto       part = RE::TESDataHandler::GetSingleton()->LookupForm<RE::BGSHeadPart>(local, plugin);
            if (!part) {
                logger::info("RealMenu: head part {} of a preset not found (its mod is not installed?)", id);
            }
            return part;
        } catch (...) {
            return nullptr;
        }
    }

    // Head parts of a look / preset: ErinRace's runtime copies (gone or another part after a restart: no face) -> the parts they
    // were made from. A copy that can't be traced back is left out. Returns how many entries changed.
    int RealErinParts(nlohmann::ordered_json& a_root)
    {
        if (!a_root.is_object() || !a_root.contains("headParts") || !a_root["headParts"].is_array()) {
            return 0;
        }
        int  changed = 0;
        auto parts = nlohmann::ordered_json::array();
        for (auto entry : a_root["headParts"]) {
            auto part = PresetPart(entry);
            auto real = part ? ErinRealPartOf(part) : nullptr;
            if (real != part) {
                ++changed;
                if (!real) {
                    continue;
                }
                entry["formId"] = real->GetFormID();
                entry["formIdentifier"] = FormIdentifier(real);
            }
            parts.push_back(std::move(entry));
        }
        a_root["headParts"] = std::move(parts);
        return changed;
    }

    // The preset's headParts with the parts the menu changed (g_partsChanged): same head part type replaced, else
    // added. Returns how many were put in.
    int SwapHeadParts(nlohmann::ordered_json& a_root)
    {
        if (g_partsChanged.empty()) {
            return 0;
        }
        auto& parts = a_root["headParts"];
        if (!parts.is_array()) {
            parts = nlohmann::ordered_json::array();
        }
        int next = 0;
        for (const auto& entry : parts) {
            if (entry.is_object() && entry.contains("type") && entry["type"].is_number_integer()) {
                next = (std::max)(next, entry["type"].get<int>() + 1);
            }
        }
        int count = 0;
        for (const auto& [type, part] : g_partsChanged) {
            const auto ident = FormIdentifier(part);
            if (ident.empty()) {
                continue;
            }
            nlohmann::ordered_json* slot = nullptr;
            for (auto& entry : parts) {
                auto old = PresetPart(entry);
                if (old && static_cast<std::uint32_t>(old->type.get()) == type) {
                    slot = &entry;
                    break;
                }
            }
            if (!slot) {
                parts.push_back({ { "formId", part->GetFormID() }, { "formIdentifier", ident }, { "type", next++ } });
            } else {
                (*slot)["formId"] = part->GetFormID();
                (*slot)["formIdentifier"] = ident;
            }
            if (auto file = part->GetFile(0); file && a_root.contains("modNames") && a_root["modNames"].is_array()) {
                const std::string name(file->GetFilename());
                if (std::find(a_root["modNames"].begin(), a_root["modNames"].end(), name) == a_root["modNames"].end()) {
                    a_root["modNames"].push_back(name);
                }
            }
            logger::info("RealMenu: head part type {} -> {} in its preset", type, ident);
            ++count;
        }
        return count;
    }

    // Menu closed (redirects undone): puts her in skee's overlay set (NiOverride.AddOverlays) when she is not in it,
    // so skee re-adds her face / body paint on every head rebuild and 3D load (skee64.ini bPlayerOnly = only the
    // player and AddOverlays'd actors get them). Direct call (main thread, before her DoReset3D) - a Papyrus call
    // would run after her rebuild started. skee 0.4.20 only (bytes checked).
    void AddSkeeOverlays(RE::Actor* a_npc)
    {
        // skee64 0.4.20: Papyrus NiOverride.AddOverlays(StaticFunctionTag*, refr) (REA; inlined AddOverlays: returns
        // for skee's g_thePlayer, else formID into the set + queued SKSETaskUpdateOverlays) / HasOverlays(this, refr).
        // 0.4.16's native jumps to OverlayInterface::AddOverlays (Skee.cpp).
        const auto& sk = Skee::Get();
        static const std::uintptr_t skee = [&]() -> std::uintptr_t {
            if (!Skee::CodeIs(sk.addOverlays, sk.addOverlaysBytes) || !Skee::CodeIs(sk.hasOverlays, sk.hasOverlaysBytes)) {
                logger::warn("RealMenu: skee64 AddOverlays not found (not RaceMenu 0.4.20 / 0.4.16?) - NPC face paint may freeze after Done");
                return 0;
            }
            return Skee::Base();
        }();
        if (!skee || !a_npc || a_npc->IsPlayerRef()) {
            return;
        }
        using HasOverlays = bool (*)(void*, RE::TESObjectREFR*);
        using AddOverlays = void (*)(void*, RE::TESObjectREFR*);
        if (reinterpret_cast<HasOverlays>(skee + sk.hasOverlays)(reinterpret_cast<void*>(skee + sk.overlayInterface), a_npc)) {
            logger::info("RealMenu: it is in skee's overlay set already - face paint follows its head");
            return;
        }
        reinterpret_cast<AddOverlays>(skee + sk.addOverlays)(nullptr, a_npc);
        const bool now = reinterpret_cast<HasOverlays>(skee + sk.hasOverlays)(reinterpret_cast<void*>(skee + sk.overlayInterface), a_npc);
        logger::info("RealMenu: NiOverride.AddOverlays on it - in skee's overlay set now: {}", now ? "yes" : "NO");
    }

    // skee's preset save and the code ref beside it are there (RaceMenu 0.4.20 or 0.4.16).
    bool SkeeSaveFound()
    {
        const auto& sk = Skee::Get();
        return Skee::CodeIs(sk.presetRef, sk.presetRefBytes) && Skee::CodeIs(sk.saveJson, sk.saveJsonBytes);
    }

    // skee's SaveJsonPreset of a_actor into a_path (Data\...). 0.4.20 takes the actor. 0.4.16 (SE) saves
    // *g_thePlayer: skee's player variable points at a slot holding a_actor for the call (main thread), then back; its
    // player tint loop is jumped by the session patch (Skee.cpp), our own tint writing follows as on 0.4.20. True =
    // skee reported an error (0.4.16 reports none - callers read the file back).
    bool SkeeSaveJson(const std::string& a_path, RE::Actor* a_actor)
    {
        const auto  skee = Skee::Base();
        const auto& sk = Skee::Get();
        if (sk.saveHasActor) {
            REL::Relocation<bool (*)(void*, const char*, RE::Actor*)> saveJson{ skee + sk.saveJson };
            return saveJson(reinterpret_cast<void*>(skee + sk.saveThis), a_path.c_str(), a_actor);
        }
        // Why: SE crash at Done (skee64+621EB in the tint loop), Delacourt Breton -> Erin.
        // SaveLook runs after the session patches are undone, so the loop read the NPC as a PlayerCharacter. The
        // loop jump (the set's only e9 replacement) is put on for this call when it is not on, then taken off again.
        // Not for the real player outside a session: the loop is how its colours get into the file (its race / sex
        // looks had none, so a race visited again kept the other race's makeup).
        const bool forPlayer = a_actor && a_actor->IsPlayerRef() && !g_active.load();
        const Skee::Patch* loop = nullptr;
        for (const auto& p : sk.patches) {
            if (p.with && p.with[0] == 'e' && p.with[1] == '9') {
                loop = &p;
            }
        }
        if (!loop) {
            logger::warn("RealMenu: skee's save tint loop jump not known - look not saved (would crash)");
            return true;
        }
        const bool loopOn = Skee::CodeIs(loop->rva, loop->with);
        if (!loopOn && !Skee::CodeIs(loop->rva, loop->bytes)) {
            logger::warn("RealMenu: skee's save tint loop bytes unexpected at skee64+{:X} - look not saved", loop->rva);
            return true;
        }
        const bool jump = !loopOn && !forPlayer;  // put on for this call only
        if (jump) {
            const auto with = Hex(loop->with);
            REL::safe_write(skee + loop->rva, with.data(), with.size());
        }
        auto        var = reinterpret_cast<RE::Actor***>(skee + sk.thePlayer);
        RE::Actor*  slot = a_actor;
        RE::Actor** before = *var;
        const bool  swap = !before || *before != a_actor;
        if (swap) {
            *var = &slot;
        }
        REL::Relocation<void (*)(void*, const char*)> saveJson{ skee + sk.saveJson };
        saveJson(reinterpret_cast<void*>(skee + sk.saveThis), a_path.c_str());
        if (swap) {
            *var = before;
        }
        if (jump) {
            const auto orig = Hex(loop->bytes);
            REL::safe_write(skee + loop->rva, orig.data(), orig.size());
        }
        return false;
    }

    // The Erin extra preset kept in the look a_name ("" = none).
    std::string ErinTextOf(const std::string& a_name)
    {
        try {
            const auto  look = LookCache::Read(PresetJslot(a_name));
            const auto& root = look->root;
            return root.is_object() ? root.value("srmnpcErinPreset", std::string()) : std::string();
        } catch (const std::exception&) {
            return {};
        }
    }

    // The Erin preset a Lazy Follower has on: its edited copy, else the one Lazy Followers uses. "" = none.
    std::string FollowerErinText(RE::Actor* a_npc)
    {
        const auto  preset = LfErinPreset(a_npc);
        std::string text;
        if (!preset.empty() && !ReadFile(LookFiles::ErinPreset(PathText(PresetPath(preset).filename())), text) &&
            !ReadFile(PresetPath(preset), text)) {
            logger::warn("RealMenu: Erin preset {} of {} could not be read", preset, a_npc->GetDisplayFullName());
        }
        return text;
    }

    // What Done keeps of the session NPC's Erin extras: the picked extra preset with the Skin Texture picked after it.
    // a_follower: a Lazy Follower's own Erin preset counts too (Save Preset). "" when it is not on an Erin race.
    std::string ErinTextNow(RE::Actor* a_npc, bool a_follower)
    {
        auto race = a_npc ? a_npc->GetRace() : nullptr;
        auto file = race ? race->GetFile(0) : nullptr;
        if (!file || _stricmp(std::string(file->GetFilename()).c_str(), "ErinRace.esm") != 0) {
            return {};
        }
        auto text = a_follower && g_erinText.empty() ? FollowerErinText(a_npc) : g_erinText;
        if (const auto number = g_erinSkin.load(); number >= 0) {
            try {
                auto base = a_npc->GetActorBase();
                if (const auto skin = ErinSkinId(number, base && base->IsFemale()); !skin.empty()) {
                    text = WithSkinId(text, skin);
                }
            } catch (const std::exception& e) {
                logger::warn("RealMenu: Erin skin {} not kept - {}", number, e.what());
            }
        }
        try {
            (void)nlohmann::json(text).dump();  // a look file holds UTF-8 only: other text would stop the whole save
        } catch (const std::exception&) {
            logger::warn("{}: its Erin extra preset has characters that can't be kept in its look (save the .ini as UTF-8)",
                a_npc->GetDisplayFullName());
            return {};
        }
        return text;
    }

    // Menu closed (redirects undone): her whole look (head parts, overlays, transforms, body morphs, face morphs,
    // hair colour) into her preset's .jslot with skee's own save; the file's tintInfo (her colours, SaveTints) is
    // kept - skee writes tints only for the player (0.4.28).
    // Hair Positioner's values of a_npc written into its look file when they differ from the ones there (it hands them to the NPC
    // only after the look was saved). Main thread.
    void KeepHairPos(RE::Actor* a_npc, const std::string& a_name)
    {
        const auto now = a_npc ? RaceSwitch::KeyMorphs(a_npc, "HairPositioner") : std::vector<std::pair<std::string, float>>{};
        if (now.empty() || LookStaysInSave(a_npc)) {
            return;
        }
        try {
            const auto    path = PresetJslot(a_name);
            std::ifstream in(path);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object() || !root.contains("headParts")) {
                return;
            }
            auto values = nlohmann::ordered_json::array();
            for (const auto& [name, value] : now) {
                values.push_back({ { "name", name }, { "value", value } });
            }
            if (!root.contains("srmnpcHairPos") || root["srmnpcHairPos"].dump() != values.dump()) {
                root["srmnpcHairPos"] = std::move(values);
                const auto    text = LookText(root, path);
                std::ofstream out(path, std::ios::trunc);
                out << text;
                logger::info("RealMenu: {} - {} Hair Positioner value(s) kept in its look", a_npc->GetDisplayFullName(), now.size());
            }
            RaceSwitch::NoteHairPos(a_npc->GetFormID());
        } catch (const std::exception& e) {
            logger::warn("RealMenu: Hair Positioner values of {} not kept - {}", a_name, e.what());
        }
    }

    void SaveLook(RE::Actor* a_npc)
    {
        if (g_lfPreset.empty()) {
            logger::info("RealMenu: look not kept (no Lazy Followers preset)");
            return;
        }
        if (!SkeeSaveFound()) {
            logger::warn("RealMenu: skee64 preset save not found (not RaceMenu 0.4.20 / 0.4.16?) - look not saved");
            return;
        }
        try {
            LookFiles::BeginFollower(g_lfPreset);
            const auto    jslot = PresetJslot(g_lfPreset);
            std::ifstream in(jslot);
            auto          old = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!old.is_object()) {
                logger::warn("RealMenu: {} not readable - look not saved", PathText(jslot));
                return;
            }
            BackupOnce(jslot);
            ClearRaceOverlay(a_npc->GetActorBase(), "Done");  // skee's save reads the overlay parts while set
            auto path = PathText(jslot);  // skee wants '\'
            std::ranges::replace(path, '/', '\\');
            if (SkeeSaveJson(path, a_npc)) {
                logger::warn("RealMenu: skee could not write {} - look not saved", path);
                return;
            }
            std::ifstream again(jslot);
            auto          root = again ? nlohmann::ordered_json::parse(again, nullptr, false) : nlohmann::ordered_json();
            again.close();
            if (!root.is_object()) {
                std::ofstream out(jslot, std::ios::trunc);  // skee's file unreadable: the old one back
                out << LookText(old, jslot);
                logger::warn("RealMenu: skee's {} not readable - old preset kept", PathText(jslot));
                return;
            }
            // From skee's save: what the menu edits on the actor. Everything else stays the preset's (0.4.29).
            // Our own new preset (stub with tintInfo only): skee's whole save + the stub's tintInfo.
            // 0.4.142 (Lina on Ciel after Erin -> Nord: the file kept weight 34, the Erin head texture and Erin
            // tails / horns / ears / lashes): a preset loaded or a race / sex change in the session = her whole look
            // changed - skee's whole save too (tintInfo stays ours: SaveTints), Erin runtime parts as their originals.
            const bool whole = g_presetLoaded || g_shadowRace != g_openRace || g_shadowFemale != g_openFemale;
            const bool fresh = !old.contains("headParts") || whole;
            auto       result = fresh ? root : old;
            if (fresh) {
                result["tintInfo"] = old.value("tintInfo", nlohmann::ordered_json::array());
            }
            if (whole && result.contains("headParts") && result["headParts"].is_array()) {
                RealErinParts(result);
                std::string hosts;
                if (root.contains("morphs") && root["morphs"].contains("sculpt") && root["morphs"]["sculpt"].is_array()) {
                    for (const auto& host : root["morphs"]["sculpt"]) {
                        hosts += std::format(" '{}'", host.value("host", std::string("?")));
                    }
                }
                logger::info("RealMenu: its whole look changed in the session ({}) - skee's whole save kept: {} head parts, weight {}, sculpt{}",
                    g_presetLoaded ? "preset loaded" : "race / sex changed", result["headParts"].size(),
                    result.contains("actor") ? result["actor"].value("weight", -1.0) : -1.0, hosts.empty() ? " none" : hosts);
            }
            for (const char* key : { "overrides", "skinOverrides", "transforms", "bodyMorphs", "morphs" }) {
                if (root.contains(key)) {
                    result[key] = root[key];
                } else {
                    result.erase(key);
                }
            }
            if (root.contains("actor") && root["actor"].contains("hairColor") && result.contains("actor")) {
                result["actor"]["hairColor"] = root["actor"]["hairColor"];
            }
            const int swapped = whole ? 0 : SwapHeadParts(result);  // skee's save has her parts as they are
            if (result.contains("headParts") && result["headParts"].is_array()) {
                for (auto& entry : result["headParts"]) {
                    if (auto part = entry.is_object() ? PresetPart(entry) : nullptr) {  // its mod is gone: the note stays as it was
                        entry[kPartKind] = PartTypeName(part->type.get());
                    }
                }
            }
            // 0.4.250 (user 2026-11-29 01:29: face / brows off after race round trips; Delphine's own preset held face
            // sliders all 0 - plugin slider 0 = -0.3 - log 'she has no skee's preset in memory'): skee writes its
            // in-memory preset's face sliders, which a plugin NPC it never saved does not have -> every load of the
            // own preset flattened her face. A default NPC's own preset now takes them from her face data (what she
            // shows: plugin values + this session's slider edits).
            if (auto base = a_npc->GetActorBase(); base && base->faceData && !g_ownPreset.empty() && result.contains("morphs") &&
                                                   result["morphs"].is_object()) {
                auto& def = result["morphs"]["default"];
                if (!def.is_object()) {
                    def = nlohmann::ordered_json::object();
                }
                auto morphs = nlohmann::ordered_json::array();
                for (const float m : base->faceData->morphs) {
                    morphs.push_back(m);
                }
                auto presets = nlohmann::ordered_json::array();
                for (const std::int32_t v : base->faceData->parts) {
                    presets.push_back(static_cast<std::uint32_t>(v));  // skee writes them unsigned (-1 = 4294967295)
                }
                def["morphs"] = std::move(morphs);
                def["presets"] = std::move(presets);
                logger::info("RealMenu: face sliders written from its face data (slider 0 = {:.3f}, preset 0 = {})", base->faceData->morphs[0],
                    base->faceData->parts[0]);
            }
            // a default NPC's own look file keeps its OBody sliders from before its first edit (Reset NPC)
            if (!g_ownPreset.empty() && g_obodyAtOpen.is_array()) {
                result["srmnpcOBody"] = g_obodyAtOpen;
            }
            // Its baked colours baseline (replacer colours file + its layers on its own race / sex) stays with its
            // look - a later session on that race / sex (also after a round trip) draws edits on top of the file again
            if (SkinHorns::Hidden(a_npc->GetActorBase())) {
                result[kHornsOff] = true;
            } else {
                result.erase(kHornsOff);
            }
            PartColoursInto(result, a_npc->GetActorBase());
            result[kSeenSliders] = true;
            const bool extras = !g_ownPreset.empty() || g_setExtras;  // a Lazy Follower: only when a preset brought some
            if (extras) {
                if (auto baked = BakedTint::Saved(); baked.is_object()) {
                    result["srmnpcBakedTint"] = std::move(baked);
                } else {
                    result.erase("srmnpcBakedTint");
                }
                // Its baked FaceGen textures (put back after every runtime build of its head)
                if (auto textures = BakedTexturesJson(); textures.is_object()) {
                    result["srmnpcBakedTextures"] = std::move(textures);
                } else {
                    result.erase("srmnpcBakedTextures");
                }
                // The body skin / extra pieces (horns) it got from a preset; its own skin comes from its plugin
                SkinInto(result, RaceSwitch::PresetSkin(a_npc->GetActorBase()));
                MeshesInto(result, PresetMeshes(a_npc->GetActorBase()));
                if (const auto height = RaceSwitch::PresetHeight(a_npc->GetActorBase())) {
                    result[kNpcHeight] = *height;
                } else {
                    result.erase(kNpcHeight);
                }
                result.erase(kSize);
            }
            if (g_ownPreset.empty() && a_npc->GetRace()) {
                result[kLfRace] = FormKey(a_npc->GetRace());  // for the other saves (RescueOldSaveRaces)
            }
            // Lazy Followers NG puts its own setting for the sex on with every preset pass: the edit's comes back then (AnswerLazyFollowers)
            if (auto base = a_npc->GetActorBase(); base && g_ownPreset.empty()) {
                bool from = g_openFemale;
                if (old.contains(kLfSex) && old[kLfSex].is_object()) {
                    from = old[kLfSex].value("from", from);
                } else if (const auto own = OwnRaceSex(base); own && old.contains(kLfRace)) {
                    from = own->second;  // edited before this was kept
                }
                result[kLfSex] = { { "female", base->IsFemale() }, { "from", from } };
            }
            if (g_ownPreset.empty()) {
                if (extras) {
                    auto base = a_npc->GetActorBase();
                    result[kLfLook] = { { "race", FormKey(a_npc->GetRace()) }, { "female", base && base->IsFemale() } };
                } else if (result.contains(kLfLook) || old.contains(kLfLook)) {
                    for (const char* key : { kLfLook, kPartMeshes, kSkin, kSkinRace, kSkinPieces, kNpcHeight, "srmnpcBakedTint", "srmnpcBakedTextures",
                             "srmnpcEyePlacement", "srmnpcBodyColor" }) {
                        result.erase(key);
                        old.erase(key);
                    }
                }
            }
            // Its eye placement (WriteShape) stays in its look over a Done that rebuilt the file. 0.5.95 (user
            // 2026-12-11: TW3 eyes too high after Done; log: no placement after the Done at 08:54:05): each Done writes a NEW
            // version (SRMNPC_<name>~1...) - the placement comes from the version this Done replaces (g_ownPresetOld)
            if (old.contains(SharePack::kFromPack)) {  // Done with nothing changed: still the pack's look (an edit starts a new file)
                result[SharePack::kFromPack] = old[SharePack::kFromPack];
            }
            const auto fitted = FittedPlacementJson();  // the eyes of a fitted head were changed in this session
            if (fitted) {
                result.erase("srmnpcEyePlacement");
                if (fitted->is_object()) {
                    result["srmnpcEyePlacement"] = *fitted;
                }
            }
            if (!fitted && !result.contains("srmnpcEyePlacement")) {
                if (old.contains("srmnpcEyePlacement")) {
                    result["srmnpcEyePlacement"] = old["srmnpcEyePlacement"];
                } else if (!g_ownPresetOld.empty()) {
                    std::ifstream prevIn(PresetJslot(g_ownPresetOld));
                    const auto    prev = prevIn ? nlohmann::ordered_json::parse(prevIn, nullptr, false) : nlohmann::ordered_json();
                    if (prev.is_object() && prev.contains("srmnpcEyePlacement")) {
                        result["srmnpcEyePlacement"] = prev["srmnpcEyePlacement"];
                        logger::info("RealMenu: its eye placement carried over from {}", g_ownPresetOld);
                    }
                }
            }
            // a placement from before 1.0.23 gets its race by plugin (the look's baked textures are in it by now)
            if (result.contains("srmnpcEyePlacement") && result["srmnpcEyePlacement"].is_object() &&
                !result["srmnpcEyePlacement"].value("race", nlohmann::ordered_json()).is_string()) {
                const auto race = PlacementRace(result);
                if (const auto key = PlacementRaceKey(race); !race || !key.empty()) {
                    result["srmnpcEyePlacement"]["race"] = key;
                }
            }
            // The body colour matched to its colours file comes back after a load (skee sets the Skin Tone's)
            // 0.5.68 (user video 2026-12-10 23-32-02, Bothela Breton -> Argonian: pale Breton body after Done until RaceMenu
            // opened again): only when it is still on the race + sex that colour was matched on
            if (extras && g_bodyFromFaceActor == a_npc->GetFormID() && a_npc->GetRace() == g_bodyFromFaceRace &&
                a_npc->GetActorBase() && a_npc->GetActorBase()->IsFemale() == g_bodyFromFaceFemale) {
                result["srmnpcBodyColor"] = std::format("{:06X}", g_bodyFromFace);
            } else {
                result.erase("srmnpcBodyColor");
            }
            // The Erin extra preset + Erin skin picked for it (ErinRace keeps them only until the game is closed)
            if (!g_ownPreset.empty()) {
                if (const auto erin = ErinTextNow(a_npc); !erin.empty()) {
                    result["srmnpcErinPreset"] = erin;
                    logger::info("RealMenu: its Erin extra preset / skin kept in its look ({} bytes)", erin.size());
                } else {
                    result.erase("srmnpcErinPreset");
                }
            }
            // a default NPC's own look file keeps the
            // sex + race it was made on (PutLookSexRace puts them back). Every Done goes through here.
            if (auto base = a_npc->GetActorBase(); base && a_npc->GetRace() && !g_ownPreset.empty()) {
                result["srmnpcSexRace"] = { { "female", base->IsFemale() }, { "race", FormKey(a_npc->GetRace()) } };
                if (const auto owner = LookOwner(OwnSuffix(a_npc)); !owner.empty()) {
                    result["srmnpcOwner"] = owner;  // its file name has no plugin (LookFiles.h)
                }
                logger::info("RealMenu: own look made on {} {}", base->IsFemale() ? "female" : "male", a_npc->GetRace()->GetFormEditorID());
            }
            std::ofstream out(jslot, std::ios::trunc);
            out << LookText(result, jslot);
            out.close();
            BakedTexturesForget();  // the look files are read again
            logger::info("RealMenu: its look saved to {} ({} overrides, {} transforms, {} body morphs, {} head part(s) swapped)",
                PathText(jslot), result.value("overrides", nlohmann::ordered_json::array()).size(),
                result.value("transforms", nlohmann::ordered_json::array()).size(),
                result.value("bodyMorphs", nlohmann::ordered_json::array()).size(), swapped);
        } catch (const std::exception& e) {
            logger::warn("RealMenu: look not saved - {}", e.what());
        }
    }

    // 0.4.98, Done (redirects on, before SaveTints writes colours): a default NPC's own preset starts as a stub .jslot
    // holding her session tint list as tintInfo (first = Skin Tone = her body colour when skee loads it). SaveTints
    // then exports her face tint .dds next to it, SaveLook adds skee's save of her look.
    void StartOwnPreset()
    {
        auto list = ShadowTints();
        if (!list) {
            return;
        }
        // An own preset of an earlier Done -> this Done writes a new version, the old one stays until it is on
        g_ownPresetOld.clear();
        {
            std::lock_guard lock(g_ownLookLock);
            if (g_ownLookFiles.contains(OwnStem(g_ownPreset))) {
                g_ownPresetOld = g_ownPreset;
            }
        }
        if (!g_ownPresetOld.empty()) {
            g_ownPreset = NextOwnName(OwnSuffix(SessionNpc().get()), g_ownPresetOld);
            if (g_ownPreset == g_ownPresetOld) {
                g_ownPresetOld.clear();
            }
        } else if (UsedThisRun(g_ownPreset)) {  // a new preset whose name this game run wrote before (Reset NPC deleted it)
            const auto used = g_ownPreset;
            g_ownPreset = NextOwnName(OwnSuffix(SessionNpc().get()), used);
            logger::info("RealMenu: own preset name {} was written earlier in this game run - {} used instead", used, g_ownPreset);
        }
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownNamesUsed.insert(Lower(OwnStem(g_ownPreset)));
        }
        LookFiles::UseShort(g_ownPreset, OwnSuffix(SessionNpc().get()));  // before its first file is written
        try {
            auto          tints = nlohmann::ordered_json::array();
            std::uint32_t index = 0;
            for (auto tint : *list) {
                if (tint && tint->texture) {
                    nlohmann::ordered_json entry{ { "color", TintColor(tint) }, { "index", index }, { "texture", std::string(tint->texture->textureName.c_str()) } };
                    // a Makeup texture picked: the layer's own one goes along. A Done with no colour changed writes nothing more into this list
                    if (const auto it = g_texOrig.find(tint); it != g_texOrig.end()) {
                        entry["srmnpcBase"] = it->second;
                    }
                    tints.push_back(std::move(entry));
                }
                ++index;
            }
            const auto jslot = PresetJslot(g_ownPreset);
            std::filesystem::create_directories(jslot.parent_path());
            std::filesystem::create_directories(PresetDds(g_ownPreset).parent_path());
            // 0.4.199 (user 2026-11-26 video 15-28-56: Tuthul's look gone after a load - 0.4.197's Done at 14:55 removed
            // her whole own preset as incomplete): the look from her last Done is kept aside until this one is complete
            for (const auto& file : { jslot, PresetDds(g_ownPreset) }) {
                std::error_code ec;
                auto            prev = file;
                prev = SideFile(prev, "prev");
                if (std::filesystem::exists(file, ec)) {
                    std::filesystem::copy_file(file, prev, std::filesystem::copy_options::overwrite_existing, ec);
                } else {
                    std::filesystem::remove(prev, ec);
                }
            }
            nlohmann::ordered_json root{ { "srmnpc", "ShowRaceMenu NPC: own look of a default NPC" }, { "tintInfo", tints } };
            if (const auto owner = LookOwner(OwnSuffix(SessionNpc().get())); !owner.empty()) {
                root["srmnpcOwner"] = owner;
            }
            std::ofstream          out(jslot, std::ios::trunc);
            out << LookText(root, jslot);
            out.close();
            g_lfPreset = g_ownPreset;
            g_ownPresetNew = true;
            logger::info("RealMenu: its own preset {} started ({} colours)", g_ownPreset, tints.size());
        } catch (const std::exception& e) {
            logger::warn("RealMenu: its own preset not started - {}", e.what());
        }
    }

    RE::BGSHeadPart* g_fittedLashes = nullptr;  // the lashes of the fitted heads: an extra part of their own eyes. Set at kDataLoaded

    // skee's LoadCharacterEx of the own
    // look left its hair 0Mollie (Northbourne NPCs Resources, not playable) off the record. Every main part of a_before
    // (face, eyes, hair, beard, scar, brows) whose part type is gone after the load goes back on, with its extra parts.
    // Main thread. Returns how many main parts were put back.
    int PutBackLostParts(RE::TESNPC* a_npc, const std::vector<RE::BGSHeadPart*>& a_before)
    {
        if (!a_npc || a_before.empty()) {
            return 0;
        }
        std::vector<RE::BGSHeadPart*> now;
        std::set<std::uint32_t>       types;
        for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
            if (auto part = a_npc->headParts[i]) {
                now.push_back(part);
                types.insert(part->type.underlying());
            }
        }
        std::set<RE::BGSHeadPart*> extras;
        for (auto part : a_before) {
            if (part) {
                for (auto extra : part->extraParts) {
                    extras.insert(extra);
                }
            }
        }
        int         back = 0;
        std::string names;
        for (auto part : a_before) {
            const auto type = part ? part->type.underlying() : 0u;
            // Why: Nyrified Riverwood Delphine got other hair / face after Done.
            // Its record lists NYRHairLineFemaleStraight itself, a part flagged 'extra' (no main part carries it) - skee's
            // load drops every extra-flagged part, so the head was not its plugin's any more (runtime head, not its baked
            // one). Such a part, listed on its own and gone after the load, goes back on.
            if (part == g_fittedLashes) {
                continue;  // the head build sees to them (LashesForBuild)
            }
            if (part && part->IsExtraPart() && !extras.contains(part) && std::find(now.begin(), now.end(), part) == now.end()) {
                now.push_back(part);
                ++back;
                names += std::format(" {} (extra-flagged, listed itself)", part->GetFormEditorID());
                continue;
            }
            if (!part || extras.contains(part) || type == 0 || type >= 7 || types.contains(type)) {
                continue;  // an extra part, misc / custom type, or that type is on the record now
            }
            types.insert(type);
            now.push_back(part);
            for (auto extra : part->extraParts) {
                if (extra && std::find(now.begin(), now.end(), extra) == now.end()) {
                    now.push_back(extra);
                }
            }
            ++back;
            names += std::format(" {}", part->GetFormEditorID());
        }
        // One piece of its hair is there, not the hair (WholeHair): the whole hair goes back, unless the look has another one
        RE::BGSHeadPart* hair = nullptr;
        for (auto part : a_before) {
            using HT = RE::BGSHeadPart::HeadPartType;
            if (part && part->type.get() == HT::kHair && !part->IsExtraPart() &&
                std::ranges::any_of(now, [&](auto* a_p) { return a_p == part || std::find(part->extraParts.begin(), part->extraParts.end(), a_p) != part->extraParts.end(); }) &&
                std::ranges::none_of(now, [&](auto* a_p) { return a_p != part && a_p->type.get() == HT::kHair && !a_p->IsExtraPart(); })) {
                hair = part;
            }
        }
        if (back == 0) {
            return WholeHair(a_npc, hair) ? 1 : 0;
        }
        auto parts = RE::calloc<RE::BGSHeadPart*>(now.size());  // a new array (the current one is skee's)
        for (std::size_t i = 0; i < now.size(); ++i) {
            parts[i] = now[i];
        }
        a_npc->headParts = parts;
        a_npc->numHeadParts = static_cast<std::int8_t>(now.size());
        a_npc->AddChange(RE::TESNPC::ChangeFlags::kFace);
        logger::info("RealMenu: {} - {} head part(s) its look load dropped put back:{}", a_npc->GetName(), back, names);
        WholeHair(a_npc, hair);
        return back;
    }

    void FinishOwnPresetNow(RE::Actor* a_npc, const std::string& a_name, bool a_ddsWritten, const std::string& a_old = {});

    // 0.4.98, Done (after her rebuild was asked for): a new own preset goes on her with skee (mapped preset) - or,
    // if a save step failed, its half-made files are removed (an incomplete preset would load as a blank look).
    // 0.4.251 (user 2026-11-29 09:20: High Elf brown / black face after Done; log 'incomplete (no face tint file ...dds)'
    // while a .dds of that minute was in Overwrite): skee's tint export writes the .dds a moment AFTER this check ran.
    // A colour export started this Done -> wait for its file (100 ms steps, 3 s max) before checking.
    void FinishOwnPreset(RE::Actor* a_npc)
    {
        if (!std::exchange(g_ownPresetNew, false)) {
            return;
        }
        const auto name = g_ownPreset;
        const auto old = std::exchange(g_ownPresetOld, std::string());  // the version this Done replaces
        if (!g_tintFileWritten || FileReadable(PresetDds(name))) {
            FinishOwnPresetNow(a_npc, name, g_tintFileWritten, old);
            return;
        }
        const auto handle = a_npc ? a_npc->GetHandle() : RE::ActorHandle();
        g_ownFinishPending = name;  // a reopen on this actor waits for this finish (Open)
        g_ownFinishActor = a_npc ? a_npc->GetFormID() : 0;
        g_ownFinishNow = false;
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownTrusted.insert(name);  // skee's export ran this Done - a reopen during the wait finds the preset
            g_ownLookDone.erase(name);  // set again when this Done's LoadCharacterEx answers (OpenAfterOwnPreset waits on it)
        }
        std::thread([handle, name, old]() {
            int waited = 0;
            // 1 s at most (skee's export ran in this Done; the menu's colours stay on until the file is), and the
            // game's loader asked too
            for (; waited < 10 && !FileReadable(PresetDds(name)) && !GameReadable(name) && !g_ownFinishNow; ++waited) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            SKSE::GetTaskInterface()->AddTask([handle, name, old, waited]() {
                logger::info("RealMenu: own preset {} - waited {} ms for skee's face tint file{}", name, waited * 100,
                    g_ownFinishNow ? " (cut short: the menu opens on the actor again)" : "");
                if (g_ownFinishPending == name) {
                    g_ownFinishPending.clear();
                }
                auto npc = handle.get();
                FinishOwnPresetNow(npc.get(), name, true, old);
            });
        }).detach();
    }

    // The rest of FinishOwnPreset, once the files are written (main thread).
    // a_ddsWritten: skee's tint export ran this Done. 0.4.253 (user video 2026-11-29 10-15-55: High Elf black head again;
    // the .dds was on disk from 10:16:03.746 = the export, yet neither exists() nor opening it saw it for 3 s under MO2's
    // virtual file system, and the preset was removed): then a .dds this check cannot see counts as written.
    // a_old = the own preset version this Done replaces: its files go once the new one is complete; kept (and
    // still hers) when the new one is not.
    void FinishOwnPresetNow(RE::Actor* a_npc, const std::string& a_name, bool a_ddsWritten, const std::string& a_old)
    {
        const auto name = a_name;
        if (a_ddsWritten) {
            std::lock_guard lock(g_ownLookLock);
            g_ownTrusted.insert(name);  // later checks (reopen, 3D loads) trust skee's export too
        }
        auto       check = [&](std::string* a_why) {
            std::string why;
            bool        ok = OwnPresetComplete(name, &why);
            if (!ok && a_ddsWritten && why.starts_with("no face tint file")) {
                ok = true;
                why = "skee's export wrote the face tint file - not visible to this check yet (MO2), trusted";
                logger::info("RealMenu: own preset {} - {}", name, why);
            }
            if (a_why) {
                *a_why = std::move(why);
            }
            return ok;
        };
        // Her look from the last Done (kept aside by StartOwnPreset): back if this one failed, else dropped
        bool       restored = false;
        const bool failed = !check(nullptr);
        for (const auto& file : { PresetJslot(name), PresetDds(name) }) {
            std::error_code ec;
            auto            prev = file;
            prev = SideFile(prev, "prev");
            if (failed && std::filesystem::exists(prev, ec)) {
                std::filesystem::copy_file(prev, file, std::filesystem::copy_options::overwrite_existing, ec);
                restored = restored || !ec;
            }
        }
        std::string missing;
        const bool  complete = check(&missing);
        for (const auto& file : { PresetJslot(name), PresetDds(name) }) {
            std::error_code ec;
            auto            prev = file;
            prev = SideFile(prev, "prev");
            std::filesystem::remove(prev, ec);
        }
        if (!complete) {
            std::error_code ec;
            std::filesystem::remove(PresetJslot(name), ec);
            std::filesystem::remove(PresetDds(name), ec);
            if (!a_old.empty()) {
                logger::warn("RealMenu: its own preset {} incomplete ({}) - removed, its look from the last Done ({}) is kept", name, missing, a_old);
            } else {
                logger::warn("RealMenu: its own preset {} incomplete ({}) - removed, colours not kept (no earlier look of its own to keep)", name, missing);
            }
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownTrusted.erase(name);
            }
            ReleaseDoneTint("own preset not kept");
            return;
        }
        if (restored) {
            logger::warn("RealMenu: its own preset {} could not be saved complete - its look from the last Done is kept", name);
        }
        GlobalLooks::NoteDone(OwnSuffix(a_npc));
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownLookFiles.insert(OwnStem(name));
        }
        if (!a_old.empty() && a_old != name) {  // the version this Done replaces goes
            std::error_code ec;
            for (const auto& file : { PresetJslot(a_old), PresetDds(a_old) }) {
                std::filesystem::remove(file, ec);
                auto prev = file;
                prev = SideFile(prev, "prev");
                std::filesystem::remove(prev, ec);
            }
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownLookFiles.erase(OwnStem(a_old));
                g_ownTrusted.erase(a_old);
                g_ownLookApplied.erase(a_old);
                g_ownLookDone.erase(a_old);
            }
            logger::info("RealMenu: own preset {} replaces {} (new file name each Done - no old colours in memory)", name, a_old);
        }
        KeepShownHairColor(a_npc, name);  // before her own look goes on (skee recolours her hair from it)
        MarkBakedHead(a_npc, name);  // before her own look goes on (its rebuild picks the head)
        {
            auto base = a_npc->GetActorBase();  // its FaceGen head shape as sculpt (ShapeAtDone)
            ShapeAtDone(a_npc, name, base && g_bakedHeads.contains(base->GetFormID()));
        }
        ApplyOwnLook(a_npc, name, "made at Done");
        LookPack::Queue(name);  // its files made smaller in the background
    }

    // Reset NPC 3 s later on an NPC that was reset in another save (scripts must run and no RaceMenu be open: tried for
    // ~30 s, then again at its next 3D load).
    void ResetRememberedLater(RE::ActorHandle a_npc, const std::string& a_name, int a_try, int a_wait)
    {
        std::thread([a_npc, a_name, a_try, a_wait]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(3000 + a_wait));
            SKSE::GetTaskInterface()->AddTask([a_npc, a_name, a_try]() {
                auto npc = a_npc.get();
                if (npc && GlobalLooks::WasReset(a_name)) {  // not when a Done made a new look meanwhile
                    if (!g_active && Papyrus::GameReady()) {
                        ResetNpc(npc.get());
                        return;
                    }
                    if (a_try < 10) {
                        ResetRememberedLater(a_npc, a_name, a_try + 1);
                        return;
                    }
                }
                std::lock_guard lock(g_ownLookLock);
                g_ownLookApplied.erase(a_name);
            });
        }).detach();
    }

    // Full path of an Erin preset file (Erin adds ".ini" when the name has none).
    std::filesystem::path PresetPath(const std::string& a_preset)
    {
        auto path = std::filesystem::path("Data/SKSE/Plugins/ErinRace/Preset") / PathOf(a_preset);
        if (Lower(PathText(path.extension())) != ".ini") {
            path += ".ini";
        }
        return path;
    }

    // Whole file as bytes (line ends kept); false when it can't be read.
    bool ReadFile(const std::filesystem::path& a_path, std::string& a_text)
    {
        std::ifstream in(a_path, std::ios::binary);
        if (!in) {
            return false;
        }
        a_text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return true;
    }

    // Start / end (without "\r") of the preset's "SkinID = ..." line; npos when there is none.
    std::pair<std::size_t, std::size_t> SkinIdLine(const std::string& a_text)
    {
        std::size_t pos = 0;
        while (pos < a_text.size()) {
            auto end = a_text.find('\n', pos);
            if (end == std::string::npos) {
                end = a_text.size();
            }
            const auto first = a_text.find_first_not_of(" \t", pos);
            if (first < end && first + 6 <= end && Lower(a_text.substr(first, 6)) == "skinid" &&
                (first + 6 == end || a_text[first + 6] == ' ' || a_text[first + 6] == '\t' || a_text[first + 6] == '=')) {
                auto stop = end;
                if (stop > pos && a_text[stop - 1] == '\r') {
                    --stop;
                }
                return { pos, stop };
            }
            pos = end + 1;
        }
        return { std::string::npos, std::string::npos };
    }

    // The preset text with its SkinID line set to a_skin (added at the top when missing; line ends kept).
    std::string WithSkinId(std::string a_text, const std::string& a_skin)
    {
        const auto line = "SkinID = " + a_skin;
        const auto [start, stop] = SkinIdLine(a_text);
        if (start != std::string::npos) {
            a_text.replace(start, stop - start, line);
        } else {
            a_text = line + (a_text.find("\r\n") != std::string::npos ? "\r\n" : "\n") + a_text;
        }
        return a_text;
    }

    // Menu closed: the Erin skin set in this session goes into her Lazy Followers Erin preset (its SkinID line;
    // the user's choice - LF applies that preset on every load, which put her old skin back). The first write
    // keeps the original as "<preset>.srmnpc.bak". Every NPC using that preset file gets the skin.
    void SaveErinSkin(RE::Actor* a_npc)
    {
        const auto number = g_erinSkin.exchange(-1);
        if (number < 0 || !a_npc || !g_ownPreset.empty()) {  // own look: SaveLook wrote it
            return;
        }
        try {
            auto       base = a_npc->GetActorBase();
            const auto skin = ErinSkinId(number, base && base->IsFemale());
            const auto preset = LfErinPreset(a_npc);
            if (skin.empty() || preset.empty()) {
                logger::info("RealMenu: Erin skin {} not saved - SkinID '{}', Lazy Followers Erin preset '{}' (none = no LF Erin preset "
                             "for it, or no game save since it was set)", number, skin, preset);
                return;
            }
            const auto  file = PathText(PresetPath(preset).filename());
            const bool  apart = LookFiles::BeginFollowerErin(file);
            const auto  path = LookFiles::ErinPreset(file);
            std::string text;
            if (!ReadFile(path, text)) {
                logger::warn("RealMenu: Erin skin not saved - can't read {}", PathText(path));
                return;
            }
            const auto old = text;
            text = WithSkinId(text, skin);
            if (text == old) {
                logger::info("RealMenu: Erin skin {} ({}) already in its Erin preset {}", number, skin, preset);
                return;
            }
            auto backup = path;
            backup = SideFile(backup, "bak");
            if (!apart && !std::filesystem::exists(backup)) {
                std::error_code ec;
                std::filesystem::create_directories(backup.parent_path(), ec);
                std::filesystem::copy_file(path, backup);
            }
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << text;
            if (!out) {
                logger::warn("RealMenu: Erin skin not saved - can't write {}", PathText(path));
                return;
            }
            logger::info("RealMenu: Erin skin {} ({}) written to its Erin preset {} (backup {})", number, skin, PathText(path), PathText(backup));
        } catch (const std::exception& e) {
            logger::warn("RealMenu: Erin skin not saved - {}", e.what());
        }
    }

    bool SaveSwitchPreset(RE::Actor* a_actor, const std::string& a_name, bool a_colours)
    {
        if (!a_actor || !SkeeSaveFound()) {
            logger::warn("RealMenu: skee64 preset save not found (not RaceMenu 0.4.20 / 0.4.16?) - race / sex look not kept");
            return false;
        }
        try {
            const auto      jslot = PresetJslot(a_name);
            std::error_code ec;
            std::filesystem::create_directories(jslot.parent_path(), ec);
            std::filesystem::remove(jslot, ec);  // so an old file can't count as written
            const auto path = std::format("Data\\SKSE\\Plugins\\CharGen\\Exported\\{}.jslot", a_name);
            // A race overlay left on an NPC's record makes skee save the race's own head parts: before the session's first
            // change the ones it wears (its hair) are on the record. After a change the overlay is the new race's start look.
            auto       npcBase = a_actor->IsPlayerRef() ? nullptr : a_actor->GetActorBase();
            const auto overlay = npcBase && !RaceSwitch::ChangedThisMenu() ? std::exchange(npcBase->originalRace, nullptr) : nullptr;
            SkeeSaveJson(path, a_actor);
            if (overlay) {
                npcBase->originalRace = overlay;
                logger::info("RealMenu: {} saved with its own head parts, not the race overlay's ({})", a_name, overlay->GetFormEditorID());
            }
            if (!std::filesystem::exists(jslot, ec)) {
                logger::warn("RealMenu: race / sex look not written ({})", path);
                return false;
            }
            if (a_colours) {
                PartColoursIntoFile(jslot, a_actor);
            }
            if (a_actor->IsPlayerRef()) {
                KeepLookHair(a_name);
                KeepPlayerLook(a_name);
            }
            // In a session skee writes no tints for her (its player tint branch is jumped): her session colours go in,
            // like StartOwnPreset (a picked Makeup texture keeps its original key).
            auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            if (auto list = ShadowTints(); npc && npc.get() == a_actor && list) {
                std::ifstream in(jslot);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object()) {
                    logger::warn("RealMenu: {} not readable - its colours not in it", PathText(jslot));
                    return true;
                }
                auto          tints = nlohmann::ordered_json::array();
                std::uint32_t index = 0;
                for (auto tint : *list) {
                    if (tint && tint->texture) {
                        const auto it = g_texOrig.find(tint);
                        tints.push_back({ { "color", TintColor(tint) }, { "index", index },
                            { "texture", it != g_texOrig.end() ? it->second : std::string(tint->texture->textureName.c_str()) } });
                        // The picked Makeup texture too ("texture" stays the original so the colour still finds
                        // its layer in the race's new list) - ApplySwitchTextures puts it back after the load
                        // (Abelone 2026-11-19: freckles came back as the race's FemaleHeadWarPaint_01)
                        if (it != g_texOrig.end()) {
                            tints.back()["srmnpcTexture"] = tint->texture->textureName.c_str();
                        }
                    }
                    ++index;
                }
                root["tintInfo"] = tints;
                root["srmnpcLookSet"] = g_lookSet.load();  // whose baked textures / face shape are on (ReplacerLookFrom)
                NoteExtraFace(root);  // an extra face slider set in this session: not its original head
                // The look saved now is the actor's original - tagged, so coming back to it is known
                // without a colour compare (the tag rides in the kept look's text, also in the co-save)
                if (LookIsOriginal(npc->GetActorBase(), nullptr, "race look saved")) {
                    root["srmnpcOriginal"] = true;
                    logger::info("RealMenu: race look {} kept as the actor's ORIGINAL look", a_name);
                } else {
                    root.erase("srmnpcOriginal");
                }
                std::ofstream out(jslot, std::ios::trunc);
                out << LookText(root, jslot);
            }
            return true;
        } catch (const std::exception& e) {
            logger::warn("RealMenu: race / sex look not kept - {}", e.what());
            return false;
        }
    }

    bool IsTempLookFile(std::string_view a_path)
    {
        return a_path.find("SRMNPC_Switch_") != std::string_view::npos ||
               (a_path.find("SRMNPC_Undo_") != std::string_view::npos && a_path.find(kOwnFaceFile) == std::string_view::npos);  // Reset Player: like a user's preset
    }

    std::filesystem::path SideFile(const std::filesystem::path& a_file, std::string_view a_kind)
    {
        const auto name = PathText(a_file.filename());
        if (a_kind == "bak") {
            return LookFiles::Backup(a_file);
        }
        return a_file.parent_path() / std::format("{}{}.{}", name.starts_with("SRMNPC_") ? "" : "SRMNPC_", name, a_kind);
    }

    void MigrateSideFiles()
    {
        int moved = 0;
        int kept = 0;
        for (const auto folder : { "Data/SKSE/Plugins/CharGen/Exported", "Data/Textures/CharGen/Exported", "Data/SKSE/Plugins/ErinRace/Preset" }) {
            std::error_code ec;
            std::vector<std::filesystem::path> old;
            // 0.5.80 (user report 2026-12-11: Russian setup, 0.5.10 CTD here - path::string() threw on an NPC name in a file
            // name): the real (wide) file names are used - never converted, so a name the code page can't hold is renamed right
            for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
                const std::wstring& fname = entry.path().filename().native();
                if (entry.is_regular_file(ec) && (fname.find(L".srmnpc.") != std::wstring::npos || fname.starts_with(L"ShowRaceMenu_"))) {
                    old.push_back(entry.path());
                }
            }
            // also the own look files of 0.4.260 and older: "ShowRaceMenu_..." -> "SRMNPC_..." (their side files too)
            for (const auto& path : old) {
                const std::wstring name = path.filename().native();
                const auto         at = name.rfind(L".srmnpc.");
                std::wstring       base = at == std::wstring::npos ? name : name.substr(0, at);
                if (base.starts_with(L"ShowRaceMenu_")) {
                    base = L"SRMNPC_" + base.substr(13);
                }
                // a side file: "SRMNPC_<base>.<kind>" (like SideFile)
                const auto now = at == std::wstring::npos ?
                                     path.parent_path() / base :
                                     path.parent_path() / ((base.starts_with(L"SRMNPC_") ? L"" : L"SRMNPC_") + base + L"." + name.substr(at + 8));
                std::error_code fail;
                if (std::filesystem::exists(now, fail)) {
                    ++kept;
                    logger::warn("RealMenu: {} not renamed - {} exists already", PathText(path), PathText(now.filename()));
                    continue;
                }
                std::filesystem::rename(path, now, fail);
                if (fail) {
                    ++kept;
                    logger::warn("RealMenu: {} not renamed to {} ({})", PathText(path), PathText(now.filename()), fail.message());
                } else {
                    ++moved;
                }
            }
        }
        if (moved || kept) {
            logger::info("RealMenu: files renamed to the SRMNPC_ format: {} (not renamed: {})", moved, kept);
        }
    }
}
