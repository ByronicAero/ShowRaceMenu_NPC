// ResetNpc - Reset NPC and Reset Lazy Follower: the NPC as its plugins made it.

#include "Internal.h"

namespace RealMenu
{
    // After Restore (0.4.50): her restored RaceMenu preset applied to her in memory (Lazy Followers' way), skee's
    // preset in memory synced (else every head build puts the session's face back), then her 3D rebuilt.
    // No preset name: just the 3D rebuild (Lazy Followers / Erin apply theirs on 3D load).
    void ReapplyLook(RE::Actor* a_npc, const std::string& a_preset)
    {
        const auto handle = a_npc->GetHandle();
        const auto rebuild = [handle, a_preset]() {
            auto npc = handle.get();
            auto base = npc ? npc->GetActorBase() : nullptr;
            if (!base) {
                return;
            }
            std::uint32_t hair = 0;
            bool          hasHair = false;
            if (!a_preset.empty()) {
                std::ifstream in(PresetJslot(a_preset));
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                if (root.is_object() && root.contains("actor") && root["actor"].is_object() && root["actor"].contains("hairColor") &&
                    root["actor"]["hairColor"].is_number_unsigned()) {
                    hair = root["actor"]["hairColor"].get<std::uint32_t>();
                    hasHair = true;
                }
            }
            if (hasHair) {
                SetMappedHairColor(base, hair);
                auto form = base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
                if (form && form->GetFormID() >= 0xFF000000) {  // the session's own colour form (ApplyHairColor)
                    form->color.red = static_cast<std::uint8_t>(hair >> 16);
                    form->color.green = static_cast<std::uint8_t>(hair >> 8);
                    form->color.blue = static_cast<std::uint8_t>(hair);
                }
            }
            SyncMappedFace(base);
            // Not loaded -> no rebuild; her next 3D load builds
            // the restored look (Lazy Followers applies her preset on 3D load)
            if (!npc->Is3DLoaded()) {
                logger::info("RealMenu: restore - its look re-applied (not loaded - shown on its next 3D load)");
                return;
            }
            npc->DoReset3D(true);
            logger::info("RealMenu: restore - its look re-applied and rebuilt");
            RepaintPlayerFaceLater();  // the player's face too (it went pale after a Restore)
            if (!a_preset.empty()) {
                WatchFreshTint(npc.get(), a_preset);  // the restored file, not the game's in-memory copy
            }
        };
        if (a_preset.empty() || !std::filesystem::exists(PresetJslot(a_preset))) {
            rebuild();
            return;
        }
        // Why: Reset Lazy Follower left the session's body (no OBody preset), paints and an extra tattoo.
        // Flags 0 = face only; 15 = + node overrides / overlays (1, reverted first), body morphs (2, cleared first),
        // transforms (4), skin overrides (8) - the whole restored preset, like a full Lazy Followers apply.
        constexpr std::int32_t kWholeLook = 1 | 2 | 4 | 8;
        RaceSwitch::TakeOffBodyScales(a_npc);  // the edited bone scales off the shown body; the preset's own come back with it
        OwnFaceData(a_npc->GetActorBase());
        const bool ok = Papyrus::CallStatic("CharGen", "LoadCharacterEx", [rebuild, a_preset](const Papyrus::Variable& a_v) {
            logger::info("RealMenu: restore - CharGen.LoadCharacterEx({}, whole look: paints, body, transforms) returned {}", a_preset,
                a_v.IsBool() ? (a_v.GetBool() ? "true" : "false") : "?");
            SKSE::GetTaskInterface()->AddTask(rebuild);
        }, a_npc, a_npc->GetRace(), RE::BSFixedString(LookFiles::SkeeName(a_preset)), kWholeLook);
        if (!ok) {
            logger::warn("RealMenu: restore - could not call CharGen.LoadCharacterEx - 3D rebuild only");
            rebuild();
        }
    }

    // a session that ended on
    // another race (Ciel: Nord UBE) kept that race on her NPC RECORD in the save (MarkRaceForSave); at load Lazy
    // Followers put her ACTOR race back to Erin, the record stayed Nord UBE -> ErinRace.log 'Ciel is not erin', no
    // Erin face setup (tri morphs) -> wrong face. The resets only compared the actor's race. Now the record's race
    // is set too. True if it was another race.
    bool SetRecordRace(RE::TESNPC* a_npc, RE::TESRace* a_race, std::string_view a_why)
    {
        if (!a_npc || !a_race || a_npc->race == a_race) {
            return false;
        }
        logger::info("RealMenu: {} - its NPC record's race {} -> {}", a_why, a_npc->race ? a_npc->race->GetFormEditorID() : "none",
            a_race->GetFormEditorID());
        a_npc->race = a_race;
        return true;
    }

    // Her race from RaceBackup (file
    // removed), else the race her restored preset was made for; set if she has another one, kept in the save, and
    // Lazy Followers NG told (SKSE message kLfRaceReset to "Lazy Followers NG": it takes the race as her slot's race -
    // else its next apply would put the race from the last Done back). Main thread, before her look is loaded.
    // True if her race was changed.
    bool RestoreLfRace(RE::Actor* a_npc, const std::string& a_preset)
    {
        if (a_preset.empty()) {
            return false;
        }
        RE::TESRace* race = nullptr;
        std::string  from = "its preset's race";
        const auto   file = RaceBackup(a_preset);
        if (std::string key; ReadFile(file, key)) {
            race = FormOfKey<RE::TESRace>(key);
            from = "kept before the first edit";
            std::error_code ec;
            std::filesystem::remove(file, ec);
        }
        if (!race) {
            race = PresetRaceOf(a_preset);
        }
        if (!race) {
            logger::info("RealMenu: Reset Lazy Follower - its race before the edits is not known, kept {}",
                a_npc->GetRace() ? a_npc->GetRace()->GetFormEditorID() : "none");
            return false;
        }
        auto       base = a_npc->GetActorBase();
        const bool actorOther = a_npc->GetRace() != race;
        if (actorOther) {
            logger::info("RealMenu: Reset Lazy Follower - race {} -> {} ({})", a_npc->GetRace() ? a_npc->GetRace()->GetFormEditorID() : "none",
                race->GetFormEditorID(), from);
            a_npc->SwitchRace(race, false);
        }
        const bool recordOther = SetRecordRace(base, race, "Reset Lazy Follower");
        const bool changed = actorOther || recordOther;
        if (changed && base) {
            base->AddChange(RE::TESNPC::ChangeFlags::kRace);  // the save keeps it
        }
        struct Message
        {
            RE::FormID ref;
            RE::FormID race;
        } msg{ a_npc->GetFormID(), race->GetFormID() };
        constexpr std::uint32_t kLfRaceReset = 'SRRR';
        const bool sent = SKSE::GetMessagingInterface()->Dispatch(kLfRaceReset, &msg, sizeof(msg), "Lazy Followers NG");
        logger::info("RealMenu: Reset Lazy Follower - Lazy Followers NG {} its race {}", sent ? "told" : "NOT told (not loaded?)",
            race->GetFormEditorID());
        return changed;
    }

    void RestoreErinSkin(RE::Actor* a_npc)
    {
        if (!a_npc || g_active) {
            logger::info("RealMenu: Reset Lazy Follower - {}", a_npc ? "a RaceMenu session is open" : "no target");
            return;
        }
        // The kind is named from the start - a Lazy
        // Follower has a Lazy Followers preset (else the Reset NPC branch below runs)
        const bool        lfReset = !LfField(a_npc, "Preset").empty() || !LfErinPreset(a_npc).empty();
        const std::string kind = lfReset ? "Reset Lazy Follower" : "Reset NPC";
        logger::info("RealMenu: {} on {} [{:08X}] (preset '{}')", kind, a_npc->GetDisplayFullName(), a_npc->GetFormID(),
            LfField(a_npc, "Preset"));
        const bool erinBefore = IsErinRace(a_npc->GetRace());  // still Erin -> the skin load also updates the body
        const bool loaded = a_npc->Is3DLoaded();  // not loaded = reset without spawning (data now, look on her next load)
        SkinTrace::Dump3D(a_npc, std::format("{} (before)", kind));  // head vs body skin (oskin-structure.md 7.1)
        SkinTrace::Dump3DLater(a_npc->GetHandle(), std::format("5 s after {}", kind), 5000);
        RaceSwitch::ForgetActor(a_npc->GetFormID(), kind);  // her other race / sex looks go too
        Logging::RescanSoon(200);   // its look files go in this call
        Logging::RescanSoon(3000);  // Logging page lists show her new state
        if (loaded) {
            RepaintPlayerFor(20, kind);
        } else {
            logger::info("RealMenu: {} - {:08X} is not loaded: reset without spawning, shown on its next 3D load", kind, a_npc->GetFormID());
        }
        try {
            // Colours (0.4.18): her RaceMenu preset's .jslot / .dds back from their backups.
            int        colours = 0;
            const auto lfPreset = LfField(a_npc, "Preset");
            // 0.4.175 (user crash 2026-11-21 14:56: Sofia re-enabled after her Lazy Follower slot was removed - her
            // record kept the follower's ErinRace + name, so Sofia's own head was built on the Erin skeleton): no Lazy
            // Followers preset at all = nothing of Lazy Followers to put back -> Reset NPC (race, sex, name, head from
            // her plugin).
            if (lfPreset.empty() && LfErinPreset(a_npc).empty()) {
                logger::info("RealMenu: Reset NPC - {:08X} has no Lazy Followers preset: its plugin look back", a_npc->GetFormID());
                ResetNpc(a_npc);
                return;
            }
            // what a preset brought (body skin, horns, height) goes with its look
            SetPresetMeshes(a_npc->GetActorBase(), {}, kind);
            RaceSwitch::SetPresetSkin(a_npc->GetActorBase(), a_npc->GetRace(), {}, kind);
            RaceSwitch::SetPresetHeight(a_npc, std::nullopt, kind);
            SkinHorns::Hide(a_npc->GetActorBase(), false);
            PartColours::Put(a_npc->GetActorBase(), {});
            g_lfLooks.erase(a_npc->GetFormID());
            BakedTexturesForget();
            const auto erinFile = LfErinPreset(a_npc).empty() ? std::string() : PathText(PresetPath(LfErinPreset(a_npc)).filename());
            const bool apart = LookFiles::EndFollower(lfPreset, erinFile);
            if (apart) {
                RaceSwitch::ForgetLookBody(a_npc->GetFormID());
                logger::info("RealMenu: {} - the edit's own files deleted, {}'s preset is the original one", kind, a_npc->GetDisplayFullName());
                ++colours;
            }
            if (const auto& name = lfPreset; !apart && !name.empty()) {
                for (const auto& file : { PresetJslot(name), PresetDds(name) }) {
                    auto backup = file;
                    backup = SideFile(backup, "bak");
                    if (std::filesystem::exists(backup)) {
                        std::filesystem::copy_file(backup, file, std::filesystem::copy_options::overwrite_existing);
                        // The file is the original again - its backup goes, so the Logging page shows her as
                        // "LF Default" (LfSaved = a backup exists); the next save over it makes a new one (BackupOnce)
                        std::error_code ec;
                        std::filesystem::remove(backup, ec);
                        logger::info("RealMenu: {} restored from {} (backup {})", PathText(file), PathText(backup), ec ? "kept: " + ec.message() : "removed");
                        ++colours;
                    }
                }
            }
            const bool raceBack = RestoreLfRace(a_npc, lfPreset);
            FaceSetFitsRace(a_npc, "Reset Lazy Follower");  // before her look is re-applied / rebuilt
            if (raceBack && !colours) {
                colours = 1;  // her look is reloaded on the race put back (no backups: the early returns below)
            }
            const auto preset = LfErinPreset(a_npc);
            // Her Erin skin back (ErinRace drops it while she is on another race; the reset brought nothing back -
            // user video 2026-11-20 09-42-35, ErinRace.log 'Registered Erin Skin -1' after the reset). 1.5 s later, after
            // the file writes / rebuild below; only the skin part of her Erin preset.
            if (loaded) {  // not loaded -> her Erin preset (skin restored in its file below) loads with her 3D
                RaceSwitch::LoadErinSkinLater(a_npc, preset, "Reset Lazy Follower", erinBefore);  // UpdateSkin only if she stayed Erin
                if (!preset.empty()) {
                    ErinPresetAfterReset(a_npc->GetHandle(), preset, erinBefore ? 5 : 7);  // back from another race: + the fresh 3D
                }
            }
            if (preset.empty()) {
                if (colours) {
                    RE::DebugNotification("ShowRaceMenu NPC: preset restored");
                    ReapplyLook(a_npc, lfPreset);
                    return;
                }
                RE::DebugNotification("ShowRaceMenu NPC: this NPC has no Lazy Followers Erin preset");
                logger::info("RealMenu: restore Erin skin - no Lazy Followers Erin preset for {:08X}", a_npc->GetFormID());
                return;
            }
            if (apart) {
                RE::DebugNotification("ShowRaceMenu NPC: preset restored");
                ReapplyLook(a_npc, lfPreset);
                return;
            }
            const auto path = PresetPath(preset);
            auto       backup = path;
            backup = SideFile(backup, "bak");
            std::string saved, text;
            if (!ReadFile(backup, saved) || !ReadFile(path, text)) {
                if (colours) {
                    RE::DebugNotification("ShowRaceMenu NPC: preset restored");
                    ReapplyLook(a_npc, lfPreset);
                    return;
                }
                RE::DebugNotification("ShowRaceMenu NPC: this NPC's Erin skin was never changed");
                logger::info("RealMenu: restore Erin skin - no backup {} (skin never saved) or can't read {}", PathText(backup), PathText(path));
                return;
            }
            const auto [start, stop] = SkinIdLine(saved);
            std::string skin = "Default";  // Erin's own default when the original had no SkinID line
            if (start != std::string::npos) {
                const auto eq = saved.find('=', start);
                if (eq != std::string::npos && eq < stop) {
                    skin = saved.substr(eq + 1, stop - eq - 1);
                    skin.erase(0, skin.find_first_not_of(" \t"));
                    skin.erase(skin.find_last_not_of(" \t") + 1);
                }
            }
            const auto restored = WithSkinId(text, skin);
            if (restored != text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << restored;
                if (!out) {
                    logger::warn("RealMenu: restore Erin skin - can't write {}", PathText(path));
                    return;
                }
            }
            std::error_code ec;  // SkinID is all this mod writes there - original again, backup goes (Logging: LF Default)
            std::filesystem::remove(backup, ec);
            logger::info("RealMenu: Erin skin restored to {} in {} (from {}, backup {})", skin, PathText(path), PathText(backup),
                ec ? "kept: " + ec.message() : "removed");
            RE::DebugNotification(std::format("ShowRaceMenu NPC: Erin skin restored ({}){}", skin, colours ? " + preset" : "").c_str());
            ReapplyLook(a_npc, colours ? lfPreset : std::string());  // Erin applies its preset again on her 3D load
        } catch (const std::exception& e) {
            logger::warn("RealMenu: restore Erin skin - {}", e.what());
        }
    }

    // 0.4.188 diagnostic (user: brows pale after Reset NPC): 1.5 s later (her 3D built), her brows' shown hair tint and
    // her record's hair colour, one log line. Main thread.
    void LogBrowsLater(RE::ActorHandle a_handle, std::string a_when)
    {
        std::thread([a_handle, a_when = std::move(a_when)]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            SKSE::GetTaskInterface()->AddTask([a_handle, a_when]() {
                auto actor = a_handle.get();
                auto base = actor ? actor->GetActorBase() : nullptr;
                if (!actor || !base) {
                    return;
                }
                auto        hair = base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
                std::string shown = "no brows 3D";
                auto        object = actor->Is3DLoaded() ? actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kEyebrows) : nullptr;
                if (auto geo = object ? object->AsGeometry() : nullptr) {
                    auto prop = geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                    auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                    auto mat = shader ? shader->material : nullptr;
                    if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                        const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                        shown = std::format("'{}' hair tint {:.2f} {:.2f} {:.2f}", object->name.c_str(), c.red, c.green, c.blue);
                    } else {
                        shown = std::format("'{}' not hair-tinted", object->name.c_str());
                    }
                }
                logger::info("RealMenu: {} - {} brows {} | record hair colour {:08X} {:02X}{:02X}{:02X}", a_when, actor->GetDisplayFullName(), shown,
                    hair ? hair->GetFormID() : 0, hair ? hair->color.red : 0, hair ? hair->color.green : 0, hair ? hair->color.blue : 0);
            });
        }).detach();
    }

    void RebuildSessionNpcSoon(const char* a_why)
    {
        if (g_active) {
            RebuildLater(a_why, false);  // 0.25 s: skee preset synced, DoReset3D(true), live tint watched
        }
    }

    void RebuildSessionNpcNow(const char* a_why)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        if (!npc) {
            return;
        }
        SyncMappedFace(npc->GetActorBase());
        logger::info("RealMenu: {} changed - it is rebuilt at once", a_why);
        npc->DoReset3D(true);
        WatchLiveTint();
    }

    void ResetNpc(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base || g_active || a_npc->IsPlayerRef()) {
            return;
        }
        const std::string name = a_npc->GetDisplayFullName();
        if (!LfField(a_npc, "Preset").empty()) {
            RE::DebugNotification("ShowRaceMenu NPC: that's a Lazy Follower. Use Reset Lazy Follower");
            logger::info("RealMenu: Reset NPC - {} [{:08X}] has a Lazy Followers preset, not reset", name, a_npc->GetFormID());
            return;
        }
        RaceSwitch::ForgetActor(a_npc->GetFormID(), "Reset NPC");  // her other race / sex looks go too
        if (!OwnLookOf(base)) {  // a base made from a template: the template's look
            RE::DebugNotification("ShowRaceMenu NPC: there's no original look saved for this NPC");
            logger::info("RealMenu: Reset NPC - no own look kept for {} [{:08X}] (base {:08X}: made while playing)", name, a_npc->GetFormID(), base->GetFormID());
            return;
        }
        logger::info("RealMenu: Reset NPC - {} [{:08X}] (base {:08X})", name, a_npc->GetFormID(), base->GetFormID());
        GlobalLooks::NoteReset(OwnSuffix(a_npc));
        ForgetEditedTint(a_npc);
        RaceSwitch::ForgetLookBody(a_npc->GetFormID());
        SetPresetMeshes(base, {}, "Reset NPC");
        RaceSwitch::SetPresetSkin(base, a_npc->GetRace(), {}, "Reset NPC");  // body skin / horns of a preset off with the rebuild below
        RaceSwitch::SetPresetHeight(a_npc, std::nullopt, "Reset NPC");
        SkinHorns::Hide(base, false);
        PartColours::Put(base, {});
        SkinTrace::Dump3D(a_npc, "Reset NPC (before)");  // head vs body skin (oskin-structure.md 7.1)
        SkinTrace::Dump3DLater(a_npc->GetHandle(), "5 s after Reset NPC", 5000);
        if (a_npc->Is3DLoaded()) {
            RepaintPlayerFor(20, "Reset NPC");
        } else {
            logger::info("RealMenu: Reset NPC - {} is not loaded: reset without spawning, shown on its next 3D load", name);
        }
        // 0.5.15 (user: Reset NPC changed its OBody preset - ClearBody takes OBody's sliders + marker off, OBody then gives
        // it a new random preset): its OBody sliders from before its first edit (own look file), else as it has them now,
        // go back on after the clear
        auto obody = std::make_shared<nlohmann::ordered_json>(RaceSwitch::OBodyMorphs(a_npc));
        if (const auto own = OwnPresetName(a_npc); !own.empty()) {
            if (std::ifstream in(PresetJslot(own)); in) {
                const auto old = nlohmann::ordered_json::parse(in, nullptr, false);
                if (auto body = BodyToGoBackTo(a_npc, old); !body.is_null()) {
                    *obody = std::move(body);
                }
            }
        }
        if (const auto own = OwnPresetName(a_npc); !own.empty()) {  // her own preset (colours) goes too
            // Every version of it (one per Done; normally only the newest is left)
            std::vector<std::string> names{ own };
            const auto               suffix = OwnSuffix(a_npc);
            {
                std::lock_guard lock(g_ownLookLock);
                for (const auto& stem : g_ownLookFiles) {
                    if (stem != own && OwnStemMatches(stem, suffix)) {
                        names.push_back(stem);
                    }
                }
            }
            for (const auto& preset : names) {
                std::error_code ec;
                const bool      had = std::filesystem::remove(PresetJslot(preset), ec);
                std::filesystem::remove(PresetDds(preset), ec);
                std::lock_guard lock(g_ownLookLock);
                g_ownLookFiles.erase(OwnStem(preset));
                g_ownLookApplied.erase(preset);
                g_ownLookDone.erase(preset);
                g_ownTrusted.erase(preset);
                g_madeForWarned.erase(PathText(PresetJslot(preset).stem()));
                if (Status::Clear(MadeForMark(PresetJslot(preset))) > 0) {
                    logger::info("RealMenu: Reset NPC - the warning about {} taken off the list", preset);
                }
                if (had) {
                    logger::info("RealMenu: Reset NPC - its own preset {} deleted", preset);
                }
            }
        }
        Logging::RescanSoon(3000);  // Logging page lists show her new state
        const auto handle = a_npc->GetHandle();
        auto       chain = Papyrus::Chain::Make();
        // No Disable / Enable (she blinked out and came back ~1.4 m away). 0.4.106 (user video 17-12-14: her
        // head went blue for a moment): the clean preset was loaded on her SHOWN head first (skee rebuilt it with no
        // tint file). Now like Reset Lazy Follower: her preset cleared and her own look put back with ONE rebuild in
        // place (record write + DoReset3D in the same task, as skee does); then the clean load (erases skee's sculpt /
        // custom morphs) with her own head parts and skee's rebuild of her held back, so nothing on screen changes.
        // Her paints (face / body / hand / feet overlay textures + colours = skee node overrides) go too.
        chain->Then([a_npc](Papyrus::Done d) {
            return Papyrus::CallStatic("NiOverride", "RemoveAllReferenceNodeOverrides", d, static_cast<RE::TESObjectREFR*>(a_npc));
        });
        chain->Then([base](Papyrus::Done d) { return Papyrus::CallStatic("CharGen", "ClearPreset", d, base); });
        // Her race / sex back + body sliders / transforms off first; 0.4.150: after a race / sex change the game
        // gets 1 s to finish the switch before her head data, the overlay clear and the rebuild.
        auto switched = std::make_shared<std::atomic<bool>>(false);
        chain->Then([handle, base, switched, obody](Papyrus::Done d) {
            SKSE::GetTaskInterface()->AddTask([handle, base, switched, obody, d]() {
                if (auto actor = handle.get()) {
                    *switched = RestoreOwnRaceAndBody(actor.get(), base);
                    const auto put = RaceSwitch::PutOBodyMorphs(actor.get(), *obody);
                    logger::info("RealMenu: Reset NPC - its OBody body put back ({} slider value(s))", put);
                }
                d(Papyrus::Variable{});
            });
            return true;
        });
        chain->Then([switched](Papyrus::Done d) {
            return *switched && WaitStep(1000)(d);  // false = no wait, the chain goes on
        });
        chain->Then([handle, base, name](Papyrus::Done d) {
            SKSE::GetTaskInterface()->AddTask([handle, base, name, d]() {
                auto actor = handle.get();
                RaceSwitch::FitSkinToRace(actor.get(), "Reset NPC");  // back on its race: its own body too, before the rebuild
                ClearRaceOverlay(base, "Reset NPC");  // else a runtime head with no FaceGen tint
                const bool ok = RestoreOwnLook(base);
                ReattachTemplateFace(base, "Reset NPC");  // her head is her template's again
                // Her plugin name back on the record (kept in the save)
                if (auto it = g_ownLooks.find(base->GetFormID()); it != g_ownLooks.end() && !it->second.name.empty()) {
                    const char* now = base->GetFullName();
                    if (!now || it->second.name != now) {
                        logger::info("RealMenu: Reset NPC - record name '{}' -> '{}' (its plugin's)", now ? now : "", it->second.name);
                        base->fullName = it->second.name;
                        base->AddChange(RE::TESNPC::ChangeFlags::kFullName);
                    }
                }
                if (actor) {
                    RaceSwitch::ErinReverify(actor.get(), "Reset NPC");  // her race leftovers are gone now
                }
                if (actor && actor->Is3DLoaded()) {
                    actor->DoReset3D(true);  // rebuilt in place, in front of the player
                }
                logger::info("RealMenu: Reset NPC - {}: RaceMenu preset cleared, own head parts / face / hair colour / weight {}", name,
                    ok ? "put back" : "NOT put back");
                d(Papyrus::Variable{});
            });
            return true;
        });
        chain->Then(WaitStep(500));  // her new 3D, before the clean load and the overlay reverts
        if (const auto clean = CleanPresetKey(base); !clean.empty()) {
            const auto id = a_npc->GetFormID();
            chain->Then([handle, clean, id](Papyrus::Done d) {
                auto npc = handle.get();  // her handle, not a pointer (she may unload during the wait)
                if (!npc) {
                    RemoveCleanPreset(clean);
                    return false;
                }
                g_holdResetOf = id;  // released in the task below, whatever the load did
                OwnFaceData(npc->GetActorBase());
                // Flag 1 =
                // overrides - skee's ApplyPreset first removes ALL her node overrides and reverts her paint shapes (after
                // her rebuild, which the earlier RemoveAllReferenceNodeOverrides + revert came before); the clean preset adds none
                if (!Papyrus::CallStatic("CharGen", "LoadCharacterEx", d, npc.get(), npc->GetRace(), RE::BSFixedString(clean), std::int32_t(1))) {
                    RemoveCleanPreset(clean);
                    return false;
                }
                return true;
            });
            chain->Then([base, clean](Papyrus::Done d) {
                RemoveCleanPreset(clean);  // loaded (LoadCharacterEx has returned)
                return Papyrus::CallStatic("CharGen", "ClearPreset", d, base);
            });
            chain->Then([base, handle](Papyrus::Done d) {
                SKSE::GetTaskInterface()->AddTask([base, handle, d]() {
                    RestoreOwnLook(base);  // the load's race defaults / weight 0 back to her own
                    g_holdResetOf = 0;
                    // 0.4.183 (user video 2026-11-25 22-59-55: Face Part not hers, brows tan / white after Reset NPC; the
                    // 0.4.182 flag was off): the clean load swaps every head part on her SHOWN head (skee ApplyPreset ->
                    // ChangeHeadPart -> RegenerateHead -> ApplyMappedPreset: face tint from the clean preset's missing
                    // .dds, hair / brow tint from its empty hairColor) - holding skee's rebuild did not stop that. One
                    // more rebuild now, with no skee preset: her baked FaceGen head and her own hair / brow colour.
                    auto npc = handle.get();
                    if (npc) {
                        RaceSwitch::ErinReverify(npc.get(), "Reset NPC, before the last rebuild");
                    }
                    if (npc && npc->Is3DLoaded()) {
                        npc->DoReset3D(true);
                    }
                    logger::info("RealMenu: Reset NPC - skee's sculpt / custom morphs erased (clean load); its head rebuilt once more with no skee preset{}",
                        npc && npc->Is3DLoaded() ? "" : " (not loaded - on its next 3D load)");
                    LogBrowsLater(handle, "1.5 s after Reset NPC");  // 0.4.188 diagnostic
                    d(Papyrus::Variable{});
                });
                return true;
            });
        } else {
            logger::warn("RealMenu: Reset NPC - clean RaceMenu preset not written: face sculpt / extra morphs may stay");
        }
        // Overlay nodes already on her 3D shown blank again (their overrides are gone).
        // Only on a loaded 3D (no nodes to revert otherwise; her next 3D is built without the removed overrides)
        chain->Then([handle](Papyrus::Done d) {
            auto npc = handle.get();
            return npc && npc->Is3DLoaded() && Papyrus::CallStatic("NiOverride", "RevertOverlays", d, static_cast<RE::TESObjectREFR*>(npc.get()));
        });
        chain->Then([handle](Papyrus::Done d) {
            auto npc = handle.get();
            return npc && npc->Is3DLoaded() && Papyrus::CallStatic("NiOverride", "RevertHeadOverlays", d, static_cast<RE::TESObjectREFR*>(npc.get()));
        });
        // With RaceMenu 0.4.16 the two calls above leave the paint's texture on
        chain->Then([handle, name](Papyrus::Done d) {
            SKSE::GetTaskInterface()->AddTask([handle, name, d]() {
                if (auto npc = handle.get(); npc && npc->Is3DLoaded() && RaceSwitch::TakeOffPaints(npc.get())) {
                    logger::info("RealMenu: Reset NPC - {}: paint textures taken off (RaceMenu 0.4.16)", name);
                }
                d(Papyrus::Variable{});
            });
            return true;
        });
        g_npcResetRunning = a_npc->GetFormID();
        chain->ThenDo([name, handle]() {
            g_npcResetRunning = 0;
            SKSE::GetTaskInterface()->AddTask([handle]() { HairOnBakedHead(handle, 15, true); });
            logger::info("RealMenu: Reset NPC - {} done (3D rebuilt)", name);
            Logging::RescanSoon(0);  // race and sex are back too
            SKSE::GetTaskInterface()->AddTask([name]() { RE::DebugNotification(std::format("ShowRaceMenu NPC: {} reset", name).c_str()); });
        });
        chain->Run();
    }
}
