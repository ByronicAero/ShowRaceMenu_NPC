// OriginalLook - how every NPC looks in the load order (kept at game start), and whether an NPC still looks like that.

#include "Internal.h"

namespace RealMenu
{
    std::unordered_map<RE::FormID, OwnLook> g_ownLooks;  // base NPC -> its own look (written at kDataLoaded only)
    // The looks as taken before the first game load (every data-load
    // patch in), and the NPCs whose look was adopted after a save load (a patch made then) - put back on the next load
    std::unordered_map<RE::FormID, OwnLook> g_ownLooksBase;
    std::unordered_set<RE::FormID>          g_adopted;

    // The kept look back on a_npc (main thread; a shown head: DoReset3D in the same task). False = none kept.
    bool RestoreOwnLook(RE::TESNPC* a_npc)
    {
        const auto own = OwnLookOf(a_npc);  // a template's look for a base made from one
        if (!own) {
            return false;
        }
        const auto& h = *own;
        // a new array (the current one may be RaceMenu's; left alone, a few bytes)
        auto parts = RE::calloc<RE::BGSHeadPart*>(std::max<std::size_t>(1, h.parts.size()));
        for (std::size_t i = 0; i < h.parts.size(); ++i) {
            parts[i] = h.parts[i];
        }
        a_npc->headParts = parts;
        a_npc->numHeadParts = static_cast<std::int8_t>(h.parts.size());
        if (a_npc->faceData) {
            OwnFaceData(a_npc);
            if (h.hasFace) {
                *a_npc->faceData = h.face;
            } else {
                std::fill(std::begin(a_npc->faceData->morphs), std::end(a_npc->faceData->morphs), 0.0f);
            }
        }
        if (a_npc->headRelatedData) {
            a_npc->headRelatedData->hairColor = h.hasHead ? h.hairColor : nullptr;
            a_npc->headRelatedData->faceDetails = h.hasHead ? h.faceDetails : nullptr;
        }
        a_npc->weight = h.weight;
        a_npc->bodyTintColor = h.bodyTint;
        // 0.4.187 (user video 2026-11-26 00-40-52: after Reset NPC still not his Face Part, brows tan / white; log: his
        // head still a runtime build after the 0.4.183 rebuild with no skee preset and the flag off). REA of the
        // 1.6.1170 head build (3BCAB0): the baked FaceGen head is loaded only if GetNumBaseOverlays(npc) == 0 - the
        // race-overlay head part list TESNPC::SetRace stores per NPC (a global map, setter 3C1D50). ClearRaceOverlay
        // only clears originalRace; the list stayed, so his head was built from the race's default parts (wrong Face
        // Part, race brow colour), never his baked head. Her plugin look has no such list: erased here.
        EraseOverlayParts(a_npc, h.name);
        // 0.4.182 (user video 2026-11-25 22-34-57: Face Part not right after Reset NPC; log: her head opened as a
        // runtime build - tint '-' - not her baked FaceGen head as before the session): the record flag that makes
        // the game build her face at runtime from the record (NPC Visual notes) back to her plugin's value
        if (const bool now = a_npc->IsPreset(); now != h.chargenFace) {
            if (h.chargenFace) {
                a_npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kIsChargenFacePreset);
            } else {
                a_npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kIsChargenFacePreset);
            }
            logger::info("RealMenu: {} [{:08X}] - its 'face built at runtime' record flag {} -> {} (its plugin's)", h.name,
                a_npc->GetFormID(), now ? "on" : "off", h.chargenFace ? "on" : "off");
        } else {
            logger::info("RealMenu: {} [{:08X}] - its 'face built at runtime' record flag is {} (as its plugin has it)", h.name,
                a_npc->GetFormID(), now ? "on" : "off");
        }
        return true;
    }

    // A RaceMenu preset with no morphs, sculpt or tints: loading it makes skee erase the sculpt data and custom face
    // morphs it keeps per base NPC (ClearPreset does not; Lazy Followers NG's Clean.jslot). 0.4.106: it holds
    // a_npc's OWN head parts, so skee's part swap leaves her record as her shown head (no mismatch while the rebuild
    // is held). Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/<Name> <base form ID> Clean.jslot (0.4.176, user: one plain
    // "Clean.jslot" was confusing; 0.4.207 + form ID; written each time, deleted after the load) - not in any preset list.
    std::string CleanPresetKey(RE::TESNPC* a_npc)
    {
        static const std::filesystem::path dir = "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC";
        const auto                         own = a_npc ? g_ownLooks.find(a_npc->GetFormID()) : g_ownLooks.end();
        // her plugin name (else her name now), only characters safe in a file name and for skee's narrow path
        std::string raw = own != g_ownLooks.end() && !own->second.name.empty() ? own->second.name :
                          a_npc && a_npc->GetFullName() ? a_npc->GetFullName() : "";
        std::string name;
        for (const char c : raw) {
            const auto u = static_cast<unsigned char>(c);
            if (u >= 32 && u < 128 && std::string_view("<>:\"/\\|?*&").find(c) == std::string_view::npos) {
                name += c;
            }
        }
        while (!name.empty() && (name.back() == ' ' || name.back() == '.')) {
            name.pop_back();
        }
        while (!name.empty() && name.front() == ' ') {
            name.erase(0, 1);
        }
        if (name.empty()) {
            name = "NPC";
        }
        const auto     stem = std::format("SRMNPC_{} {:08X} Clean", name, a_npc ? a_npc->GetFormID() : 0);  // + form ID; 0.4.262: SRMNPC_
        const auto     file = dir / (stem + ".jslot");
        nlohmann::json mods = nlohmann::json::array({ "Skyrim.esm" });
        nlohmann::json parts = nlohmann::json::array();
        if (auto it = own; it != g_ownLooks.end()) {
            int type = 0;
            for (auto part : it->second.parts) {
                const auto ident = part ? FormIdentifier(part) : std::string();
                if (ident.empty()) {
                    continue;
                }
                parts.push_back({ { "formId", part->GetFormID() }, { "formIdentifier", ident }, { "type", type++ } });
                if (auto f = part->GetFile(0)) {
                    const std::string name(f->GetFilename());
                    if (std::find(mods.begin(), mods.end(), name) == mods.end()) {
                        mods.push_back(name);
                    }
                }
            }
        }
        const nlohmann::json j = { { "version", { { "signature", 1163086675u }, { "formatVersion", 3 } } },  // 'SKSE', as RaceMenu writes it
            { "modNames", mods }, { "headParts", parts },
            { "morphs", { { "custom", nlohmann::json::array() }, { "sculpt", nlohmann::json::array() } } } };
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        // Clean presets left by older builds ("Clean.jslot", "<Name> Clean.jslot") or a broken-off reset
        std::vector<std::filesystem::path> old;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            const auto fname = PathText(entry.path().filename());
            if (fname == "Clean.jslot" || (fname.ends_with(" Clean.jslot") && entry.path() != file)) {
                old.push_back(entry.path());
            }
        }
        for (const auto& p : old) {
            std::filesystem::remove(p, ec);
        }
        {
            std::ofstream out(file, std::ios::trunc);
            out << j.dump(2);
            if (!out) {
                return {};
            }
        }
        return "../ShowRaceMenuNPC/" + stem;  // CharGen.LoadCharacterEx adds SKSE\Plugins\CharGen\Exported\ + .jslot
    }

    // The clean preset of a_key (CleanPresetKey) deleted once Reset NPC
    // has loaded it (or given up); its folder too when empty.
    void RemoveCleanPreset(const std::string& a_key)
    {
        static const std::filesystem::path dir = "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC";
        constexpr std::string_view         prefix = "../ShowRaceMenuNPC/";
        if (!a_key.starts_with(prefix)) {
            return;
        }
        std::error_code ec;
        std::filesystem::remove(dir / PathOf(a_key.substr(prefix.size()) + ".jslot"), ec);
        if (std::filesystem::is_empty(dir, ec) && !ec) {
            std::filesystem::remove(dir, ec);
        }
    }

    // 0.4.149 (user video 2026-11-19 20-13-20, Sapphire: race Nord -> Nord UBE + Penny preset, Done, Reset NPC -> her
    // face came back on the UBE body, armour gone, Penny's leg / body shape kept): Reset NPC put back head data only.
    // Now her plugin race + sex come back (kept in the save, like MarkRaceForSave) and every skee body slider / node
    // transform goes (the preset's RMX_ / RSMPlugin / OBody / MuSE keys; mods that set their own do it again on her
    // 3D load). Main thread, before RestoreOwnLook + the rebuild. True if her race or sex was changed.
    // The head data + DoReset3D ran in the same task
    // as SwitchRace; the game finishes the switch later and leaves the race overlay (originalRace) on her record ->
    // runtime head, no FaceGen tint. Now ResetNpc waits 1 s after a change, then clears the overlay (ClearRaceOverlay)
    // before her head data and the rebuild, so the game uses her baked FaceGen head again.
    bool RestoreOwnRaceAndBody(RE::Actor* a_actor, RE::TESNPC* a_npc)
    {
        const auto kept = OwnLookOf(a_npc);  // a template's look for a base made from one
        if (!a_actor || !kept) {
            return false;
        }
        bool changed = false;
        const auto& own = *kept;
        RaceSwitch::ClearBody(a_actor, a_npc->IsFemale() == own.female && (!own.race || a_actor->GetRace() == own.race));
        RaceSwitch::ResetTng(a_actor);
        if (a_npc->IsFemale() != own.female) {
            logger::info("RealMenu: Reset NPC - sex {} -> {}", a_npc->IsFemale() ? "female" : "male", own.female ? "female" : "male");
            if (own.female) {
                a_npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
            } else {
                a_npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
            }
            a_npc->AddChange(RE::TESNPC::ChangeFlags::kGender);
            NewSkeletonForSex(a_actor, "Reset NPC");
            changed = true;
        }
        if (own.race && a_actor->GetRace() != own.race) {
            logger::info("RealMenu: Reset NPC - race {} -> {} (its plugin's)", a_actor->GetRace() ? a_actor->GetRace()->GetFormEditorID() : "none",
                own.race->GetFormEditorID());
            a_actor->SwitchRace(own.race, false);
            a_npc->AddChange(RE::TESNPC::ChangeFlags::kRace);
            changed = true;
        }
        if (SetRecordRace(a_npc, own.race, "Reset NPC")) {  // her record may hold another race than her actor
            a_npc->AddChange(RE::TESNPC::ChangeFlags::kRace);
            changed = true;
        }
        return changed;
    }

    // A chain step that waits a_ms, then lets the chain go on.
    Papyrus::Chain::Step WaitStep(int a_ms)
    {
        return [a_ms](Papyrus::Done a_done) {
            std::thread([a_ms, a_done]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                a_done(Papyrus::Variable{});
            }).detach();
            return true;
        };
    }

    // An NPC record's head data as an OwnLook (KeepOwnLooks; 0.5.30 also an adopted look).
    OwnLook SnapshotOf(RE::TESNPC* a_npc)
    {
        OwnLook h;
        for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
            h.parts.push_back(a_npc->headParts[i]);
        }
        if (a_npc->faceData) {
            h.hasFace = true;
            h.face = *a_npc->faceData;
        }
        if (a_npc->headRelatedData) {
            h.hasHead = true;
            h.hairColor = a_npc->headRelatedData->hairColor;
            h.faceDetails = a_npc->headRelatedData->faceDetails;
        }
        for (auto p : h.parts) {
            if (p && p->type.underlying() < 7) {
                h.gameParts.push_back(p);
            }
        }
        std::ranges::sort(h.gameParts);
        h.weight = a_npc->weight;
        h.bodyTint = a_npc->bodyTintColor;
        h.race = a_npc->race;
        h.female = a_npc->IsFemale();
        h.name = a_npc->GetFullName() ? a_npc->GetFullName() : "";
        h.chargenFace = a_npc->IsPreset();
        return h;
    }

    // Two kept looks are the same (head parts in order, face sliders, hair colour, skin texture, weight, body
    // colour, race, sex).
    bool SameLook(const OwnLook& a, const OwnLook& b)
    {
        return a.parts == b.parts && a.hasFace == b.hasFace && (!a.hasFace || std::memcmp(&a.face, &b.face, sizeof(a.face)) == 0) &&
               a.hairColor == b.hairColor && a.faceDetails == b.faceDetails && std::fabs(a.weight - b.weight) < 0.01f &&
               a.bodyTint == b.bodyTint && a.race == b.race && a.female == b.female;
    }

    void KeepOwnLooks()
    {
        auto dh = RE::TESDataHandler::GetSingleton();
        if (!dh || !g_ownLooks.empty()) {
            return;
        }
        for (auto npc : dh->GetFormArray<RE::TESNPC>()) {
            if (!npc || npc->GetFormID() == 0x7) {
                continue;
            }
            g_ownLooks.emplace(npc->GetFormID(), SnapshotOf(npc));
            SkinHair::NoteOwner(npc);
        }
        logger::info("RealMenu: own look of {} NPCs kept (Reset NPC gives it back)", g_ownLooks.size());
    }

    // 0.5.18 (SkyPatcher source: its NPC patches - copyVisualStyle: head parts, faceNPC, weight, colours - run at kDataLoaded
    // too, after ours: SKSE loads plugins alphabetically): main thread, the plugin looks taken again once per game run, at the
    // first game load / new game - every data-load patch is in, no save data yet.
    void KeepOwnLooksAgain()
    {
        static bool again = false;
        if (std::exchange(again, true)) {
            return;
        }
        auto old = std::move(g_ownLooks);
        g_ownLooks.clear();
        KeepOwnLooks();
        // Which NPCs a data-load patcher changed (their record now differs from the plugins' own)
        int         patched = 0;
        std::string names;
        for (const auto& [id, now] : g_ownLooks) {
            if (auto it = old.find(id); it != old.end() && !SameLook(it->second, now)) {
                if (++patched <= 10) {
                    names += std::format("{}{} [{:08X}]", patched > 1 ? ", " : "", now.name.empty() ? "?" : now.name, id);
                }
            }
        }
        g_ownLooksBase = g_ownLooks;
        logger::info("RealMenu: own looks taken again before the first game load ({} -> {} NPCs) - {} NPC(s) changed by a data-load "
                     "patcher (SkyPatcher...) count with that look as their plugin look{}{}",
            old.size(), g_ownLooks.size(), patched, patched ? ": " : "", names + (patched > 10 ? std::format(", ... {} more", patched - 10) : ""));
    }

    // The NPC's head data is still her kept own look. Head parts: only the game's types (< 7) are compared -
    // race mods add their own per-NPC extra parts (Erin ears / tail / horn) on 3D load.
    // Cheap fields first, head parts last without heap use (was two lists built + sorted per NPC: the
    // Modified list of ~14k NPCs took ~14 ms on the main thread).
    bool SameAsOwnLook(RE::TESNPC* a_npc, const OwnLook& a_own)
    {
        if (std::fabs(a_npc->weight - a_own.weight) >= 0.01f || !(a_npc->bodyTintColor == a_own.bodyTint)) {
            return false;
        }
        if (a_npc->race != a_own.race || a_npc->IsFemale() != a_own.female) {
            return false;
        }
        if (a_npc->headRelatedData && a_own.hasHead &&
            (a_npc->headRelatedData->hairColor != a_own.hairColor || a_npc->headRelatedData->faceDetails != a_own.faceDetails)) {
            return false;
        }
        if (a_npc->faceData && a_own.hasFace && std::memcmp(a_npc->faceData, &a_own.face, sizeof(a_own.face)) != 0) {
            return false;
        }
        std::array<RE::BGSHeadPart*, 128> now{};
        std::size_t                       count = 0;
        for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
            if (auto p = a_npc->headParts[i]; p && p->type.underlying() < 7 && count < now.size()) {
                now[count++] = p;
            }
        }
        if (count != a_own.gameParts.size()) {
            return false;
        }
        std::sort(now.begin(), now.begin() + count);
        return std::equal(now.begin(), now.begin() + count, a_own.gameParts.begin());
    }

    // SkyPatcher re-applies its
    // NPC visual styles after a save loads (kPostLoadGame) and when an actor loads (random styles too) - after our
    // look copy. Main thread: an NPC this mod never edited (no own look file, not a Lazy Follower, not in a session)
    // whose record now differs from its kept look gets its current look kept as its plugin look for this save (Modified
    // list, original-look check, Reset NPC use it). True if adopted.
    bool AdoptPatchedLook(RE::Actor* a_actor, std::string_view a_why)
    {
        auto base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
        auto it = base ? g_ownLooks.find(base->GetFormID()) : g_ownLooks.end();
        if (it == g_ownLooks.end() || SameAsOwnLook(base, it->second)) {
            return false;
        }
        // Only its hair colour is gone: lost in a save made after a session (ShownHairOff), not a patcher
        if (const auto& own = it->second; own.hasHead && own.hairColor && base->headRelatedData && !base->headRelatedData->hairColor) {
            base->headRelatedData->hairColor = own.hairColor;
            if (SameAsOwnLook(base, own)) {
                logger::info("RealMenu: {} [{:08X}] - its hair colour was missing in this save: its plugin's put back ({:08X})",
                    a_actor->GetDisplayFullName(), a_actor->GetFormID(), own.hairColor->GetFormID());
                return false;
            }
            base->headRelatedData->hairColor = nullptr;
        }
        if (g_active) {
            if (auto session = SessionNpc(); session.get() == a_actor) {
                return false;
            }
        }
        if (const auto name = OwnPresetName(a_actor); !name.empty() && std::filesystem::exists(PresetJslot(name))) {
            return false;  // edited with this mod: its look file is the truth, the record differs on purpose
        }
        if (!LfField(a_actor, "Preset").empty()) {
            return false;  // a Lazy Follower: its LF preset is its look
        }
        it->second = SnapshotOf(base);
        g_adopted.insert(base->GetFormID());
        logger::info("RealMenu: {} [{:08X}] - its look was changed after the save loaded (a patcher: SkyPatcher...) and this mod never "
                     "edited it - that look counts as its plugin look in this save ({})",
            a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_why);
        return true;
    }

    // Actors whose 3D just loaded, checked ~1.5 s later (a patcher's actor-load change comes after the event).
    std::mutex                                                              g_adoptLock;
    std::vector<std::pair<RE::ActorHandle, std::chrono::steady_clock::time_point>> g_adoptQueue;

    void AdoptLater(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsPlayerRef()) {
            return;
        }
        static std::once_flag started;
        std::call_once(started, []() {
            std::thread([]() {
                for (;;) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    std::vector<RE::ActorHandle> due;
                    {
                        std::lock_guard lock(g_adoptLock);
                        const auto      now = std::chrono::steady_clock::now();
                        std::erase_if(g_adoptQueue, [&](const auto& a_item) {
                            if (a_item.second <= now) {
                                due.push_back(a_item.first);
                                return true;
                            }
                            return false;
                        });
                    }
                    if (!due.empty()) {
                        SKSE::GetTaskInterface()->AddTask([due]() {
                            for (const auto& handle : due) {
                                if (auto actor = handle.get()) {
                                    AdoptPatchedLook(actor.get(), "1.5 s after its 3D loaded");
                                    LfLookFollow(actor.get());
                                    // Its own skin has no body for the race it has now (kept on another race)
                                    if (!g_active && RaceSwitch::FitSkinToRace(actor.get(), "3D loaded") && actor->Is3DLoaded()) {
                                        actor->DoReset3D(false);
                                    }
                                }
                            }
                        });
                    }
                }
            }).detach();
        });
        std::lock_guard lock(g_adoptLock);
        if (g_adoptQueue.size() < 512) {
            g_adoptQueue.emplace_back(a_actor->GetHandle(), std::chrono::steady_clock::now() + std::chrono::milliseconds(1500));
        }
    }

    // 0.5.30, game loading: looks adopted in the last save go back to the data-load copy (each save adopts its own).
    void RestoreAdoptedLooks()
    {
        for (const auto id : g_adopted) {
            if (auto it = g_ownLooksBase.find(id); it != g_ownLooksBase.end()) {
                g_ownLooks[id] = it->second;
            }
        }
        g_adopted.clear();
    }

    // The head parts (game types < 7) a head is built from: a_parts + every race default part of a type a_parts
    // lacks (misc parts - mouth, teeth - always). Sorted, no doubles. A record lists only its own picks; skee's
    // preset loads list them all - both give the same set for the same head.
    std::vector<RE::BGSHeadPart*> HeadPartSet(const std::vector<RE::BGSHeadPart*>& a_parts, RE::TESRace* a_race, bool a_female)
    {
        std::vector<RE::BGSHeadPart*> out;
        std::uint32_t                 types = 0;
        for (auto p : a_parts) {
            if (p && p->type.underlying() < 7) {
                out.push_back(p);
                types |= 1u << p->type.underlying();
            }
        }
        auto face = a_race ? a_race->faceRelatedData[a_female ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
        if (face && face->headParts) {
            for (auto p : *face->headParts) {
                if (p && p->type.underlying() < 7 && (p->type.underlying() == 0 || !(types & (1u << p->type.underlying())))) {
                    out.push_back(p);
                }
            }
        }
        // A hair's extra pieces: a plugin lists only the hair, a record this mod or the game changed lists them too - the same head
        for (std::size_t i = 0, count = out.size(); i < count; ++i) {
            if (out[i]->type == RE::BGSHeadPart::HeadPartType::kHair) {
                std::ranges::copy_if(out[i]->extraParts, std::back_inserter(out), [](auto* a_e) { return a_e && a_e->type.underlying() < 7; });
            }
        }
        std::ranges::sort(out);
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

    // Two colour lists alike, allowing 1 step per channel (alpha goes through skee's 0..255 and back).
    bool SameColors(const std::vector<std::uint32_t>& a_l, const std::vector<std::uint32_t>& a_r)
    {
        if (a_l.size() != a_r.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a_l.size(); ++i) {
            for (int shift = 0; shift < 32; shift += 8) {
                const int l = static_cast<int>((a_l[i] >> shift) & 0xFF), r = static_cast<int>((a_r[i] >> shift) & 0xFF);
                if (std::abs(l - r) > 1) {
                    return false;
                }
            }
        }
        return true;
    }

    bool HeadIsOwn(RE::TESNPC* a_npc, std::string* a_why = nullptr);

    // THE decision 'the session actor shows its original look' -
    // every path asks this (head build -> baked FaceGen head, live render skip, RaceMenu's own refresh skip, Done's
    // tint export and baked-head mark). Session data only (also right after the menu closed, at Done). Any thread.
    // a_why: the reason (optional). a_where: log text - a changed answer / reason is logged once.
    bool LookIsOriginal(RE::TESNPC* a_npc, std::string* a_why, std::string_view a_where)
    {
        bool        yes = false;
        std::string why;
        const auto  colors = ShadowColors();
        if (g_ownPreset.empty()) {
            why = "not a default NPC (a Lazy Follower's look is its LF preset)";
        } else if (std::string head; !a_npc || !HeadIsOwn(a_npc, &head)) {
            why = "head not its plugin's: " + (a_npc ? head : std::string("no record"));  // which part differs
        } else if (g_extraFace) {
            why = "a RaceMenu extra face slider other than Expressions is set";
        } else if (g_makeupChanged) {
            why = "a Makeup texture was picked";
        } else if (!g_tintsTagged.empty() && SameColors(colors, g_tintsTagged)) {
            yes = true;
            why = "race look kept as original, colours unchanged since it was loaded";
        } else if (!g_tintsOriginal.empty() && SameColors(colors, g_tintsOriginal)) {
            yes = true;
            why = "colours = its record colours on its own race";
        } else if (g_bakedSession && colors == g_tintsAtOpen) {
            yes = true;
            why = "colours as at open (its look was original then)";
        } else {
            why = g_tintsOriginal.empty() ? "colours changed (its record colours not seen in this session)" : "colours differ from its record colours";
        }
        {
            static std::mutex  lock;
            static std::string last;
            std::lock_guard    guard(lock);
            auto               line = std::format("{} - {}", yes ? "YES" : "NO", why);
            if (line != last) {
                last = line;
                logger::info("RealMenu: original look: {} ({})", line, a_where);
            }
        }
        if (a_why) {
            *a_why = std::move(why);
        }
        return yes;
    }

    // a_npc is on its plugin race + sex (unknown plugin look: true - nothing to correct).
    bool OnPluginRace(RE::Actor* a_npc)
    {
        auto       base = a_npc ? a_npc->GetActorBase() : nullptr;
        const auto own = base ? OwnLookOf(base) : nullptr;
        return !own || !own->race || (a_npc->GetRace() == own->race && base->IsFemale() == own->female);
    }

    // 0.4.246, main thread: the session list was just built from her record layers - when she is on her plugin race +
    // sex, these are her original colours.
    void NoteOriginalColours(RE::Actor* a_npc, std::string_view a_when)
    {
        auto       base = a_npc ? a_npc->GetActorBase() : nullptr;
        const auto own = base ? OwnLookOf(base) : nullptr;
        if (!own || !own->race || a_npc->GetRace() != own->race || base->IsFemale() != own->female) {
            return;
        }
        g_tintsOriginal = ShadowColors();
        logger::info("RealMenu: the actor's original colours noted ({}, {} layers)", a_when, g_tintsOriginal.size());
    }

    // a_npc's head is her plugin's: race, sex, head parts (with race defaults) and face sliders (morphs + presets).
    // a_why gets
    // the first difference (race, sex, face slider index + values, face preset index + values, head parts +/-).
    bool HeadIsOwn(RE::TESNPC* a_npc, std::string* a_why)
    {
        auto say = [&](std::string a_text) {
            if (a_why) {
                *a_why = std::move(a_text);
            }
            return false;
        };
        auto       name = [](RE::TESForm* a_form) { return a_form && a_form->GetFormEditorID() && *a_form->GetFormEditorID() ?
                                                            std::string(a_form->GetFormEditorID()) :
                                                            std::format("{:08X}", a_form ? a_form->GetFormID() : 0); };
        const auto own = OwnLookOf(a_npc);
        if (!own || !own->race) {
            return say("its plugin look is not known");
        }
        if (a_npc->race != own->race) {
            return say(std::format("race {} (plugin: {})", name(a_npc->race), name(own->race)));
        }
        if (a_npc->IsFemale() != own->female) {
            return say("sex differs from its plugin");
        }
        // The baked FaceGen head's neck fits
        // the plugin weight only - another weight needs the runtime head (built for the weight).
        if (std::fabs(a_npc->weight - own->weight) > 0.5f) {
            return say(std::format("weight {:.1f} (plugin: {:.1f})", a_npc->weight, own->weight));
        }
        RE::TESNPC::FaceData none{};
        const auto&          now = a_npc->faceData ? *a_npc->faceData : none;
        const auto&          was = own->hasFace ? own->face : none;
        for (std::size_t i = 0; i < std::size(now.morphs); ++i) {
            const float a = now.morphs[i], b = was.morphs[i];
            if (!(a == b || std::fabs(a - b) < 0.001f || (a > 1e30f && b > 1e30f))) {
                return say(std::format("face slider {} = {:.3f} (plugin: {:.3f}){}", i, a, b, a_npc->faceData ? "" : " - no face data"));
            }
        }
        for (std::size_t i = 0; i < std::size(now.parts); ++i) {
            if (now.parts[i] != was.parts[i]) {
                return say(std::format("face preset {} = {} (plugin: {})", i, now.parts[i], was.parts[i]));
            }
        }
        std::vector<RE::BGSHeadPart*> parts;
        for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
            parts.push_back(a_npc->headParts[i]);
        }
        const auto nowSet = HeadPartSet(parts, a_npc->race, a_npc->IsFemale());
        const auto wasSet = HeadPartSet(own->parts, own->race, own->female);
        if (nowSet != wasSet) {
            std::string diff;
            for (auto p : nowSet) {
                if (std::ranges::find(wasSet, p) == wasSet.end()) {
                    diff += " +" + name(p);
                }
            }
            for (auto p : wasSet) {
                if (std::ranges::find(nowSet, p) == nowSet.end()) {
                    diff += " -" + name(p);
                }
            }
            return say("head parts" + diff);
        }
        return true;
    }

    // Any thread (head builds): a_npc gets her baked FaceGen head - the session NPC (allowed at open) with her own
    // head and unchanged colours, or an NPC whose own preset carries the mark with her head still her own.
    bool BakedHeadWanted(RE::TESNPC* a_npc)
    {
        if (!a_npc || g_ownLooks.empty()) {
            return false;
        }
        if (g_active) {
            if (auto npc = SessionNpc(); npc) {
                auto base = npc->GetActorBase();
                if (base && (a_npc == base || a_npc == base->faceNPC)) {
                    return LookIsOriginal(a_npc, nullptr, "head build");  // the one decision
                }
            }
        }
        const auto own = OwnLookOf(a_npc);
        if (!own) {
            return false;
        }
        {
            std::lock_guard lock(g_ownLookLock);
            const auto      id = g_ownLooks.contains(a_npc->GetFormID()) ? a_npc->GetFormID() : (a_npc->faceNPC ? a_npc->faceNPC->GetFormID() : 0);
            if (!g_bakedHeads.contains(id)) {
                return false;
            }
        }
        return HeadIsOwn(a_npc);
    }

    // Done, her new own preset complete: marked (jslot field 'srmnpcBakedHead' {file, id}) when the session may show
    // her baked head, her head is her own and no colour changed - else the mark is taken off.
    void MarkBakedHead(RE::Actor* a_npc, const std::string& a_name)
    {
        auto       base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto       file = base && base->GetFormID() < 0xFF000000 ? base->GetFile(0) : nullptr;
        std::string why = "its plugin is unknown";
        // RaceMenu's extra face sliders as saved now (one set back to 0 in this session no longer counts). Expressions
        // alone keep the baked head (a runtime head takes the record's hair part; they go on it after each load,
        // ExpressionsOnBaked); any other extra slider means a runtime head.
        bool       others = false;
        const auto exprs = LookExpressions(a_name, &others);
        g_extraFace = others;
        bool mark = file && LookIsOriginal(base, &why, "Done");  // the one decision
        try {
            const auto    path = PresetJslot(a_name);
            std::ifstream in(path);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object()) {
                return;
            }
            if (mark && !exprs.empty()) {
                why += std::format(" + {} Expression(s), put on its baked head", exprs.size());
            }
            if (mark) {
                const auto local = file->IsLight() ? base->GetFormID() & 0xFFF : base->GetFormID() & 0xFFFFFF;
                root["srmnpcBakedHead"] = { { "file", file->GetFilename() }, { "id", local } };
            } else {
                root.erase("srmnpcBakedHead");
            }
            // The mod that last changed her record when this look was made
            if (file) {
                const auto local = file->IsLight() ? base->GetFormID() & 0xFFF : base->GetFormID() & 0xFFFFFF;
                auto       winner = base->GetFile(-1);
                root["srmnpcMadeFor"] = { { "file", file->GetFilename() }, { "id", local },
                    { "winner", winner ? std::string(winner->GetFilename()) : std::string() } };
            }
            std::ofstream out(path, std::ios::trunc);
            out << LookText(root, path);
        } catch (const std::exception& e) {
            logger::warn("RealMenu: baked head mark not written into {} ({})", a_name, e.what());
        }
        {
            std::lock_guard lock(g_ownLookLock);
            if (mark) {
                g_bakedHeads.insert(base->GetFormID());
            } else if (base) {
                g_bakedHeads.erase(base->GetFormID());
            }
        }
        logger::info("RealMenu: its own preset {} - {}", a_name,
            mark ? std::format("look original ({}): its baked FaceGen head stays (no runtime rebuild)", why) :
                   std::format("head built at runtime ({})", why));
    }

    std::unordered_set<std::string> g_madeForWarned;  // look files CheckMadeFor warned about (guarded by g_ownLookLock)

    // What names a look file in CheckMadeFor's warning.
    std::string MadeForMark(const std::filesystem::path& a_jslot) { return std::format("({}) was made when ", PathText(a_jslot.stem())); }

    // a look made when another mod was the last to change her record -
    // that mod was added / removed / moved since. Warned once per look and game run (Plugin status).
    void CheckMadeFor(const nlohmann::json& a_root, const std::filesystem::path& a_jslot)
    {
        if (!a_root.contains("srmnpcMadeFor") || !a_root["srmnpcMadeFor"].is_object()) {
            return;  // made before 0.4.233
        }
        const auto& m = a_root["srmnpcMadeFor"];
        const auto  file = m.value("file", std::string());
        const auto  id = m.value("id", 0u);
        const auto  then = m.value("winner", std::string());
        auto        dh = RE::TESDataHandler::GetSingleton();
        const auto  form = dh && !file.empty() ? dh->LookupFormID(id, file) : 0;
        auto        npc = form ? RE::TESForm::LookupByID<RE::TESNPC>(form) : nullptr;
        auto        now = npc ? npc->GetFile(-1) : nullptr;
        const auto  nowName = now ? std::string(now->GetFilename()) : std::string();
        if (!npc || then.empty() || nowName.empty() || Lower(then) == Lower(nowName)) {
            return;
        }
        if (!g_madeForWarned.insert(PathText(a_jslot.stem())).second) {
            return;
        }
        logger::warn("RealMenu: {}'s look {}{} was the last mod changing it - now it is {} (a mod added / removed / moved): its look may not fit it; Reset NPC gives it its new plugin look",
            npc->GetName() ? npc->GetName() : "?", MadeForMark(a_jslot), then, nowName);
    }

    // An own preset's mark read (FindOwnLooks; the caller holds g_ownLookLock).
    void ReadBakedHeadMark(const std::filesystem::path& a_jslot)
    {
        try {
            std::ifstream in(a_jslot);
            const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
            if (root.is_object()) {
                CheckMadeFor(root, a_jslot);
            }
            if (!root.is_object() || !root.contains("srmnpcBakedHead") || !root["srmnpcBakedHead"].is_object()) {
                return;
            }
            const auto& m = root["srmnpcBakedHead"];
            const auto  file = m.value("file", std::string());
            const auto  id = m.value("id", 0u);
            auto        dh = RE::TESDataHandler::GetSingleton();
            if (const auto form = dh && !file.empty() ? dh->LookupFormID(id, file) : 0; form) {
                g_bakedHeads.insert(form);
            }
        } catch (const std::exception&) {
        }
    }

    // RaceMenu's Expressions (skee 'custom' morphs named EXPR*) of a look file, name -> value (non-zero only).
    // a_others: set when the look has another non-zero extra slider (those need a runtime head).
    std::vector<std::pair<std::string, float>> LookExpressions(const std::string& a_name, bool* a_others)
    {
        try {
            return ExpressionsIn(LookCache::Read(PresetJslot(a_name))->root, a_others);
        } catch (const std::exception&) {
            return {};
        }
    }

    std::unordered_map<RE::TESNPC*, std::uint64_t> g_exprOnBaked;  // main thread: face data hash after its Expressions went on

    // Hash of every FOD vertex of a face node (0.5.67: a head its Expressions are on already = same data).
    std::uint64_t FodHash(RE::NiAVObject* a_node)
    {
        std::uint64_t hash = 1469598103934665603ull;
        RE::BSVisit::TraverseScenegraphGeometries(a_node, [&](RE::BSGeometry* a_geo) {
            if (auto fod = a_geo->GetExtraData("FOD")) {
                const auto bytes = reinterpret_cast<std::byte*>(fod);
                const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
                const auto verts = *reinterpret_cast<const std::uint8_t**>(bytes + 0x18);
                for (std::size_t i = 0; verts && count < 500000 && i < count * sizeof(RE::NiPoint3); ++i) {
                    hash = (hash ^ verts[i]) * 1099511628211ull;
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return hash;
    }

    // Skee applies the extra sliders only in a RUNTIME head build
    // (SKEEHooks UpdateMorphs_Hooked -> ApplyMorphs) - a baked FaceGen head shows none (RaceMenu: Aah 2.11, mouth shut).
    // Main thread: a_actor's look's Expressions put on its baked head the way skee does (FaceGen apply by name, 42B610:
    // whole steps of 1.0 then the rest; skee's own hook adds its extension tris), then the face refreshed (432550).
    void ExpressionsOnBaked(RE::Actor* a_actor)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
        auto manager = RE::BSFaceGenManager::GetSingleton();
        if (!base || !node || !manager || !BakedShownNow(base)) {
            return;
        }
        const auto name = OwnPresetName(a_actor);
        if (name.empty() || !std::filesystem::exists(PresetJslot(name))) {
            return;
        }
        const auto exprs = LookExpressions(name, nullptr);
        if (exprs.empty()) {
            return;
        }
        // once per loaded head (the same face data as after the last time = on already)
        if (const auto it = g_exprOnBaked.find(base); it != g_exprOnBaked.end() && it->second == FodHash(node)) {
            return;
        }
        using Morph_t = void (*)(void*, void*, RE::TESNPC*, void*, float);
        const auto morph = reinterpret_cast<Morph_t>(Addr::Game(kFaceMorph));
        std::string list;
        for (const auto& [morphName, value] : exprs) {
            RE::BSFixedString fixed(morphName.c_str());
            float             rest = value;
            while (rest > 1.0f) {
                morph(manager, node, base, &fixed, 1.0f);
                rest -= 1.0f;
            }
            morph(manager, node, base, &fixed, rest);
            list += std::format(" {} {:.2f}", morphName, value);
        }
        FaceNodeUpdate(node);
        g_exprOnBaked[base] = FodHash(node);
        logger::info("RealMenu: {} - its Expressions put on its baked FaceGen head (skee shows them on runtime heads only):{}",
            a_actor->GetDisplayFullName(), list);
    }

    // After a baked head load of a_npc - its loaded actors get their look's Expressions (300 ms later: the head is
    // on its actor then, before the session's 1 s shape snapshot; tried again up to 10 times while no actor has a face).
    void ExpressionsOnBakedLater(RE::TESNPC* a_npc, int a_tries)
    {
        ShapeLater(300, [a_npc, a_tries]() {
            bool found = false;
            if (g_active) {
                if (auto npc = SessionNpc(); npc && npc->GetActorBase() == a_npc && npc->GetFaceNode()) {
                    ExpressionsOnBaked(npc.get());
                    return;
                }
            }
            if (auto lists = RE::ProcessLists::GetSingleton()) {
                for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
                    for (auto& handle : *handles) {
                        auto actor = handle.get();
                        if (actor && actor->Is3DLoaded() && actor->GetActorBase() == a_npc && actor->GetFaceNode()) {
                            found = true;
                            ExpressionsOnBaked(actor.get());
                        }
                    }
                }
            }
            if (!found && a_tries > 0) {
                ExpressionsOnBakedLater(a_npc, a_tries - 1);
            }
        });
    }

    std::optional<std::pair<RE::FormID, bool>> OwnRaceSex(RE::TESNPC* a_npc)
    {
        const auto it = a_npc ? g_ownLooks.find(a_npc->GetFormID()) : g_ownLooks.end();
        if (it == g_ownLooks.end() || !it->second.race) {
            return std::nullopt;
        }
        return std::make_pair(it->second.race->GetFormID(), it->second.female);
    }

    bool NoFaceSetOn(RE::TESNPC* a_npc, RE::TESRace* a_race)
    {
        const auto own = OwnRaceSex(a_npc);
        if (!own || !a_race || (own->first == a_race->GetFormID() && own->second == a_npc->IsFemale())) {
            return false;  // its plugin's choice stays
        }
        auto face = a_race->faceRelatedData[a_npc->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale];
        return face && !face->defaultFaceDetailsTextureSet && (!face->faceDetailsTextureSets || face->faceDetailsTextureSets->empty());
    }

    // The plugin look a_npc gets back on the race + sex it has now, null when it gets the race's defaults there: another race or
    // sex (a related race too: its face comes out warped), or a Lazy Follower (its default look is its preset).
    const OwnLook* OwnLookHere(RE::Actor* a_npc)
    {
        auto       base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        const auto own = base ? OwnLookOf(base) : nullptr;
        const bool here = own && own->race && a_npc->GetRace() == own->race && base->IsFemale() == own->female;
        return here && LfField(a_npc, "Preset").empty() ? own : nullptr;
    }

    bool OwnFaceAtOnce(RE::Actor* a_npc)
    {
        const auto own = OwnLookHere(a_npc);
        if (!own) {
            return false;
        }
        if (auto base = a_npc->GetActorBase(); own->hasFace && base->faceData) {
            OwnFaceData(base);
            *base->faceData = own->face;
            SyncMappedFace(base);  // skee puts its copy back at every head build
            logger::info("RealMenu: {} - its own face sliders on at the race / sex change", own->name);
        }
        return true;
    }

    bool OwnLookInto(RE::Actor* a_npc, nlohmann::ordered_json& a_root, std::optional<std::uint32_t>& a_hairRgb)
    {
        const auto own = OwnLookHere(a_npc);
        if (!own || !a_root.is_object()) {
            return false;
        }
        auto base = a_npc->GetActorBase();
        // head parts as skee saves them (no extra parts - they come with their main part)
        auto parts = nlohmann::ordered_json::array();
        int  index = 0;
        for (auto part : own->parts) {
            const auto ident = part && !part->IsExtraPart() ? FormIdentifier(part) : std::string();
            if (ident.empty()) {
                continue;
            }
            parts.push_back({ { "formId", part->GetFormID() }, { "formIdentifier", ident }, { "type", index++ } });
            // its plugin goes into "modNames" (strings). NOT "mods": skee reads that as {index, name} objects - 0.5.15 put a
            // string there and skee's load crashed (Json::Value::resolveReference 'requires objectValue', user 2026-12-09)
            if (auto file = part->GetFile(0); file && a_root.contains("modNames") && a_root["modNames"].is_array()) {
                const std::string name(file->GetFilename());
                if (std::find(a_root["modNames"].begin(), a_root["modNames"].end(), name) == a_root["modNames"].end()) {
                    a_root["modNames"].push_back(name);
                }
            }
        }
        a_root["headParts"] = parts;
        if (own->hasFace) {
            auto morphs = nlohmann::ordered_json::array();
            for (const auto value : own->face.morphs) {
                morphs.push_back(value);
            }
            auto presets = nlohmann::ordered_json::array();
            for (const auto value : own->face.parts) {
                presets.push_back(static_cast<std::uint32_t>(value));  // -1 = 4294967295 ("none"), as skee writes it
            }
            a_root["morphs"]["default"]["morphs"] = morphs;
            a_root["morphs"]["default"]["presets"] = presets;
        }
        auto& actor = a_root["actor"];
        actor["weight"] = own->weight;
        a_hairRgb.reset();
        if (own->hasHead && own->hairColor) {
            const auto& c = own->hairColor->color;
            a_hairRgb = std::uint32_t(c.red) << 16 | std::uint32_t(c.green) << 8 | c.blue;
        }
        // Its colour form (5C5850) is not what
        // its hair shows - its baked FaceGen hair carries its real tint (604642 = colour 302321). The baked one wins.
        if (const auto baked = BakedHairColorOf(base, own->parts); baked && baked != a_hairRgb) {
            logger::info("RealMenu: {} - its plugin hair colour {} -> {:06X} (the tint its baked FaceGen hair shows)", own->name,
                a_hairRgb ? std::format("{:06X}", *a_hairRgb) : std::string("none"), *baked);
            a_hairRgb = baked;
        }
        if (a_hairRgb) {
            actor["hairColor"] = *a_hairRgb;
        }  // none: left as saved (skee reads a missing hairColor as 0 = black)
        if (const auto ident = own->hasHead && own->faceDetails ? FormIdentifier(own->faceDetails) : std::string(); !ident.empty()) {
            actor["headTexture"] = ident;
        } else {
            actor.erase("headTexture");  // skee then leaves the skin texture set as it is
        }
        logger::info("RealMenu: {} [{:08X}] back on its plugin race + sex - its own look goes in the first-visit file ({} head parts, "
                     "face sliders {}, hair colour {}, skin texture {})",
            own->name, base->GetFormID(), parts.size(), own->hasFace ? "its own" : "none kept", a_hairRgb ? std::format("{:06X}", *a_hairRgb) : "none",
            actor.contains("headTexture") ? actor["headTexture"].get<std::string>() : "race default");
        return true;
    }

    int PutBackOwnParts(RE::Actor* a_npc)
    {
        auto base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        const auto own = base ? OwnLookOf(base) : nullptr;
        if (!own || !own->race || a_npc->GetRace() != own->race || base->IsFemale() != own->female) {
            return 0;
        }
        // The race change gives it the race's default hair, and skee's load drops the NPC's own if it is not playable: the slot is
        // taken then, not empty. Every own main part has to be on - else its plugin's part list goes on as it is. With another
        // hair the baked FaceGen head is not used: its fitted head was morphed a second time (sharp face, a gap at the neck).
        const std::span<RE::BGSHeadPart*> now(base->headParts, base->headParts ? static_cast<std::size_t>(std::max<std::int8_t>(base->numHeadParts, 0)) : 0);
        std::string                       missing;
        for (auto part : own->parts) {
            const auto type = part ? part->type.underlying() : 0u;
            if (part && !part->IsExtraPart() && type >= 1 && type <= 6 && std::ranges::find(now, part) == now.end()) {
                missing += std::format(" {}", part->GetFormEditorID() ? part->GetFormEditorID() : "?");
            }
        }
        int back = 0;
        if (!missing.empty()) {
            auto parts = RE::calloc<RE::BGSHeadPart*>(own->parts.size());  // a new array (the current one is skee's)
            std::ranges::copy(own->parts, parts);
            base->headParts = parts;
            base->numHeadParts = static_cast<std::int8_t>(own->parts.size());
            base->AddChange(RE::TESNPC::ChangeFlags::kFace);
            back = static_cast<int>(own->parts.size());
            logger::info("RealMenu: {} - back on its plugin race: its own head parts put on ({}), missing were{}", own->name, back, missing);
        } else {
            back = PutBackLostParts(base, own->parts);
        }
        g_extraFace = false;      // the extra face sliders of the race before are off (first-visit file)
        PrepareBakedHair(a_npc);  // its plugin hair parts again: its baked FaceGen hair for the rebuild
        bool       wait = false;
        const bool swaps = !HairSwapsFor(base, wait).empty();
        if ((back > 0 || swaps) && g_active) {
            RebuildLater("its plugin head parts put back (back on its plugin race)", true);
        }
        return back;
    }
}
