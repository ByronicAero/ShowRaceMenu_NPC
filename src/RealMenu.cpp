// RealMenu - opens the game's real RaceMenu (RaceSexMenu + RaceMenu's skee64) on an NPC (full switch, phase 1
// prototype, 0.4.0). The menu's code loads the player pointer from the global at RVA 0x31874F8; every such load inside
// RaceSexMenu's own functions (its vtable, the callbacks its Accept registers, what they call in 0x94F000-0x95D000,
// + 3 functions seen in Frida trace 2 - Tools scan of the 1.6.1170 dump, re-notes "Full switch") is a 7-byte
// `mov reg, [rip+disp32]`. For the session each one's displacement is pointed at a slot of ours next to the exe:
//   g_slots[0] = the NPC: head parts, race, face, 3D, rebuild (everything an NPC has)
//   g_slots[1] = a block of ours standing in for PlayerCharacter-only data: +0xB18 tint list (GetTintMask /
//                GetNumTints / UpdatePlayerTints read it), +0xB38 / +0xB40 writes. Its tint list is the NPC's own,
//                built by the game's NPC tint builder (3C17B0, what the head builder uses for NPCs).
// Two loads in ProcessMessage that feed a player-control function (736150) keep the real player. 0.4.1: 955AC6 and
// 9564C6 go to the shadow block too - they hand the player to GetTintMask / 74A160 (resets the tint list for the
// race: frees +0xB18's masks; on the NPC it read past her object -> crash). On the shadow its race (+0x1F8) is null,
// so it does nothing.
// skee64.dll reads the player through its own SKSE g_thePlayer (a variable holding the global's address): every such
// variable is pointed at g_slots[0]. 0.4.2: so are FUCK.dll's (FLICK, RaceMenu Enhancer's camera: CommonLib player
// singleton, set on first use -> scanned again while the menu is open); skee's reads of PlayerCharacter-only data get
// code patches (Skee::Get().patches, 0.5.109 Skee.cpp). RaceMenu's Papyrus plugins get the NPC like UIExtensions' cosmetic menu sends it
// (RSMDT_SendTargetActor), once more after the menu opened (RaceMenu.psc's OnMenuOpen resets its target to the
// player). Colour picker events and player-only script sliders are dropped in the menu's movie (their scripts can
// only edit the player). All of it is put back when the menu closes. Version-locked to 1.6.1170 (and skee 0.4.20 for
// the code patches): every site's bytes and target are checked before anything is written.
// 0.4.4: Hair Positioner's patched script is told the session's NPC at open / close (HairPos).
// 0.4.7: Skin Texture on a race whose face sets have no files (Erin) keeps the NPC's own face (SetFaceDetails).
// 0.4.12: left-drag turns the NPC: our own input sink (DragTurn) - left button held outside the panels, mouse x turns her.
// 0.4.10: Skin Texture on an Erin NPC sets her Erin skin (ErinRace.SetSkinByComplexionNumber, SetErinSkin).
// 0.4.13: that Erin skin is written into the Erin preset Lazy Followers applies to her (SkinID line) when the menu
//         closes, so she keeps it (SaveErinSkin).
// 0.4.14 (diagnostic): 1 s after a Skin Texture change the edited actor's face is logged (player or NPC: textures,
//         shader flags) - the NPC gets red skins with her baked tint, the player with the same preset does not.
// 0.4.19: her head follows the cursor like the player's (RaceSexMenu 954150 aims the head every frame: its 3 player
//         reads were missing - the function's code starts in a 2nd pdata chunk). Left-drag body turn (DragTurn) removed:
//         the user's "camera pan" was this head tracking.
// 0.4.20: head follow smoother: her graph bool bHeadTrackSpine on while the menu is open (the player has it on - set
//         by True Directional Movement - so neck + upper spine share the turn); her bHeadTrackSpine / IsNPC back to
//         their values from before the session on close (RaceSexMenu's close sets IsNPC false on her).
// 0.4.21: her head + upper body turn as far as the player's: at open she gets the animation event
//         IdleForceDefaultState (she was in an animation-driven idle - graph bAnimationDriven 1 - which limits head
//         tracking; Frida test: after the event she turns to full profile both ways like the player).
// 0.4.107-0.4.115: tries to stop an actor walking at open (walks in place in the menu) - all failed, see
//         decisions.md "Walk in place". 0.4.116 (user): all of it removed (Speed channel hook, walk check, ResetRoot
//         idle); a different approach comes next.
// 0.5.34: step watch (diagnostic, user 2026-12-05): the session actor's feet / head bones are sampled 20 times a second;
//         'still' / 'STEPPING IN PLACE' / 'walking' is logged on each change (Speed / IsMoving said 'still' while it stepped).
// 0.4.62: the 0.4.21 IdleForceDefaultState at open removed (user: keep her idle). Enhancer's idle buttons now act
//         on her (Anims.cpp), so its Stop or one of its idles gives the full head turn when her own idle limits it.
// 0.4.22: diagnostic for the head / body skin mismatch after Skin Texture: the FACE log also gives the material
//         values (specular, subsurface, rim, emissive, alpha) and every skin-tinted body part (tint colour, diffuse);
//         logged once when the menu opens too (fresh load vs live change).
// 0.4.23: no more head / body skin mismatch after Skin Texture: 1 s after the last change (Erin / skee done) her face
//         gets the live tint like the player's (UpdatePlayerTints renders her tint list - skin tone + makeup - into
//         "Player face tint" and puts it on her face). Before, her face kept the baked Ciel.dds (white base) or lost it
//         (DefaultGreyMap -> raw orange Erin face) while her body kept its tone. Frida test: seam gone, makeup back.
// 0.4.24: live tint at once: right after the change, then every frame for 3 s her face's tint is checked and the live
//         tint put back as soon as Erin / skee swap it (was: once after 1 s).
// 0.4.25: Body / Hand / Feet / Face Paint on her: RaceMenu.psc (quest RaceMenu.esp 0x800) never listens to
//         RSMDT_SendTargetActor and sets _targetActor = player at open, so paint went on the player and the tabs showed
//         the player's overlays. Its _targetActor / _targetActorBase are set to her before every RSM_ event the menu
//         sends, and back to the player at the end.
// 0.4.26: hair colour kept after Done: written into her preset's .jslot (actor.hairColor, skee's r<<16|g<<8|b) -
//         Lazy Followers applies that preset again on close. Head part changes (Scars...) get the live tint watch like
//         Skin Texture (her face is rebuilt and loses the skin tone).
// 0.4.27: hair colour still lost (user test): skee keeps her preset in memory (PresetInterface mapped preset, set by
//         Lazy Followers' LoadCharacterEx) and recolours her hair from it on every head build. Its hairColor is set too.
// 0.4.28: Scars, paint, body scales... kept after a game reload: Lazy Followers loads her look from her preset .jslot,
//         which only had our colours / hair colour. On close her whole look is saved there with skee's own preset save
//         (SaveJsonPreset, what CharGen.SaveCharacterPreset does) and our tintInfo put back (skee writes tints only for
//         the player).
// 0.4.29: 0.4.28 broke her face after a reload: skee saved Erin's runtime head parts (ErinRace.esm|BFFFxx, made per
//         session), her face texture set and Erin's face textures into the preset. Now only paint (overrides, skin
//         overrides), transforms, body morphs, face morphs / sculpt and hair colour come from skee's save; head parts
//         stay the preset's own, with the parts changed in the menu (Scars...) swapped in by head part type.
// 0.4.30: Makeup tab on her: its list (RaceMenu.psc RSM_AddTints, built from the player's tint natives) is replaced by
//         her tint list; colour / texture picks (RSM_TintColorChange / RSM_TintTextureChange, were dropped) are applied
//         to her tint list here (texture: a private TESTexture per entry) and her face re-rendered. Texture changes
//         are saved in her preset's tintInfo (texture + "srmnpcBase" = the original texture, matched at open).
// 0.4.31: the Makeup list was never replaced: UI.InvokeStringA passes the 128 strings as 128 arguments, not one array.
// 0.4.32: the player's hair colour changed after loading a save (user): the player's own hair colour form is noted at
//         open and put back at the end if the session changed it (Hair Color slider).
// 0.4.33: Body Scale sliders on her: the target is set on every quest script extending RaceMenuBase (RaceMenuPlugin,
//         XPMSE...), not only RaceMenu.psc.
// 0.4.35: 0.4.34's bone log removed. It showed her bones do move (XPMSE Breasts = NPC L Breast x, Breast01 1/x: the
//         3BA breast bones below keep their size - no visible change on the player either, by XPMSE's design).
// 0.4.37: Hair Color picker on her (UBE has no hair colour presets, only the picker): RSM_HairColorChange sets a colour
//         form of ours as her hair colour (RaceMenu.psc would set the player's). Weight: 0.3 s after the last Weight
//         change NiOverride.UpdateModelWeight(her) (body morphs recomputed for the new weight - neck seam, user).
// 0.4.38: the player borrows her race for the session ("inside only": the player's actor + base race fields = hers,
//         no SetRace, no rebuild, no event) - mods that check the player's race (Erin's DLL: "SkinTexture" label,
//         Makeup) see hers. The player's own 3D rebuilds are held back meanwhile and done once after the race is back.
// 0.4.39: 0.4.38's race borrow removed - it did not change Erin's behaviour (the label / makeup do not follow the
//         player's race fields) and the user's player went invisible after sessions.
// 0.4.40: player invisible + RecoilingBuns crash after a session (user, crash logs): a script rebuilds the PLAYER's 3D
//         (QueueNiNodeUpdate, ~4 s after open) while skee's player variable points at the NPC - skee builds the
//         player as if she were an NPC. Player DoReset3D calls are held back during a session and done once at its
//         end, after every redirect is undone.
// 0.4.41: Weight broke her face (user video: face skin gone, teeth / eyes seen through - "seam"): the ChangeWeight
//         handler's neck morph 432D50(faceNode, 3, 0, old - new) is skipped in a session (hooked call at 9525B6);
//         her head gets the right neck when it is rebuilt at Done. 0.4.37's UpdateModelWeight removed (no help).
// 0.4.42: 0.4.41 left a real neck seam (thin head neck, user / screenshot): 0.4 s after the last Weight change she is
//         rebuilt like at Done (DoReset3D(true)), then her live tint is put back.
// 0.4.43: face sliders (ChangeDoubleMorph, 955250) never moved her (user): same path - the morph is pushed onto the
//         loaded face (42B610, calls at 955384 / 9553F7), which does nothing on her head. Skipped in a session; the
//         value is in her TESNPC (3B8170) and she is rebuilt. Rebuild wait 0.4 -> 0.25 s ("slow", user).
// 0.4.44: face sliders still reset (user; Frida: 3B8170 writes her value, 1.5 s later the old one is back): skee's
//         UsePreprocessedHead hook copies its in-memory preset's presets / morphs into her TESNPC on every head build.
//         Before each rebuild (and at the end) her face morphs, face parts and weight are copied into that preset.
// 0.4.45: hitch on every face slider (user): face sliders no longer rebuild her whole 3D - only her head parts are
//         regenerated from her TESNPC (FaceGen::RegenerateHead 42BD90 per part, as the game's head build 42BCC0
//         does, then the head node updated), 0.05 s after the last change. Weight still rebuilds her (neck / body).
// 0.4.46: 0.4.45's regen did not show the sliders (they showed after Done) and changed a UBE face's skin colour (user
//         video). Face sliders now rebuild only her head the game's way: her process's 3D update flags = Head | Face,
//         then AIProcess::Update3DModel (6E3B70: flags & 0xC -> old face node detached, head built by 3BCAB0 - the same
//         build as a full reset, skee's preset hook included - and attached; body / skin not touched). Then live tint.
// 0.4.47: Vicky's (UBE) face paler than her body at open (user screenshot; Frida: body tint 128/128/128, face had
//         "Player face tint"): the live tint render of her 108-layer list does not match her own tint file. LiveTint
//         now only runs once a colour / makeup changed in the session (else her own tint stays) - also no 108-layer
//         render after every rebuild (stutter). Face slider wait 0.05 -> 0.15 s (a slow drag no longer rebuilds per step).
// 0.4.48: the player's face showed the NPC's pale tint after a session until the game re-rendered it (user video:
//         opening RaceMenu on the player): the menu's tint render target ("Player face tint") is the player's face
//         tint too. It was re-rendered at the end, but before the player's held-back 3D rebuild: now again 1 s later.
// 0.4.49: crash loading a preset on Ciel (crash log: skee64+76866 mov [rdi+8], al): skee's ApplyPresetData writes the
//         preset's tints into player->tintMasks (+0xB18) when actor == its g_thePlayer - the NPC in a session, so it
//         read a tint list past her Character and wrote into the exe. That branch is jumped over like SaveJsonPreset's.
// 0.4.50: Restore did not bring her default look back (user): it only copied the backup files and rebuilt her 3D -
//         her in-memory look (TESNPC, skee's preset in memory, overlays) stayed. Now, like Lazy Followers on load:
//         CharGen.LoadCharacterEx(her, race, preset, 0) from the restored .jslot, then skee's in-memory preset gets
//         her face / weight / hair colour, then her 3D is rebuilt.
// 0.4.51: Frida, driven live: Vicky's body tint (TESNPC bodyTintColor) was the default 128,128,128 - her body darker
//         than her face ("body tint out of place", user); her preset's skin tone is EEDADA. Her body now gets the
//         session's Skin Tone (SetSkinFromTint + UpdateSkinColor, as RaceMenu's preset load does) at open, after a
//         colour edit and at the end. LiveTint ran after every face slider rebuild (108-layer render on Vicky =
//         stutter): now only after a real colour edit (the menu's ChangeTintingMask / ChangeMask / ChangeMaskColor
//         render calls 952F3E / 952FC3 / 953030 are hooked) or a makeup pick.
// 0.4.52: her body still turned dark (user). Frida, live: the menu's LoadSliders sets the body colour with no tint
//         (SetSkinFromTint(npc, &out, nullptr, true) at 959E69 -> default 128 grey) right after the open's
//         ApplyBodyTint; at the end ApplyBodyTint found no Skin Tone in the shadow list (no call seen). That call
//         now gets her Skin Tone, and the Skin Tone is remembered for the end of the session.
// 0.4.53: 0.4.52 made the player pale (user): LoadSliders paints the colour onto the real player's 3D (959E7C:
//         436000(*player, &colour), not redirected) - before it was grey, now her Skin Tone. That call now paints
//         her in a session; at the end the player's own body colour is painted on the player again.
// 0.4.54: same pair in the Skin Tone slider handler (952E74: 952F25 SetSkinFromTint with the player's skin tone
//         mask - null in a session -> her body grey; 952F36 paint onto the real player): both hooked the same way.
// 0.4.55: the player lost her tints / makeup on opening her own RaceMenu (user; Frida, live): the menu's LoadSliders
//         resets the player's tint list to race defaults (74A160 from 9564DA) and RaceMenu.psc puts its saved copy
//         back (OnMenuInitialized -> LoadTints, ~1 s later). That copy was stale in the user's save -> skin 221, makeup
//         gone. Now (player's own RaceMenu only) the tint list is kept before LoadSliders and put back right after
//         it (colours, alpha, textures), her face tint rendered, her body colour set, and RaceMenu.psc is told to save
//         them (RSM_RequestTintSave -> SaveTints), so its copy is right before its LoadTints runs.
// 0.4.56: 0.4.55 turned the player's black hair brown (user, live): LoadSliders also resets her hair colour, and
//         RSM_RequestTintSave runs RaceMenu.psc SaveHair too - it saved the reset one. Her hair colour (form + its
//         colour) is kept and put back with the tints, before that event; the 4th colour byte of a layer too.
// 0.4.57: a Skin Tone colour pick (colour picker -> ApplyMakeup) darkened her face but not her body (neck band, user
//         screenshot): her body colour now follows a Skin Tone pick too.
// 0.4.58: a preset loaded in the Presets tab left her old colours on her face (skee puts preset tints only on a player
//         list - branch jumped since 0.4.49) while her body took the preset's skin tone. CharGen.LoadPreset is wrapped in
//         the movie: the preset's tints go onto her list (by texture), face + body re-coloured. The player's tints / body
//         colour stayed wrong after Done (user): kept at session open, put back (and logged) at End.
// 0.4.59: the preset's colours were undone 0.5 s later (Frida): the Presets tab's ReloadSliders runs LoadSliders, whose
//         apply step put Skin Tone 0 (race default DDDDDD) and War Paint -1 (freckles off) on her - Done saved that.
//         That call's apply step is skipped in a session too. Restore: her face lets go of its tint file before the
//         rebuild, so the restored file is read (it kept the session's export in memory).
// 0.4.60: 0.4.59 tested: the reload hook never ran (ReloadSliders goes through 953B94, also hooked now) and the
//         restored head still showed the old tint. Her tint file is now put on her face through a one-off copy
//         (SRMNPC\<name>_<n>.dds - a path the game never cached), for 8 s after Restore and after a Done that saved it.
// 0.4.61: the player's face was pale after NPC sessions / Restore (her tint values intact - Frida; L + Done fixed it):
//         her face tint is rendered again 1, 3 and 6 s after a session ends and after Restore.
// 0.4.64: face slider lag (user video: 0.22 s freeze per step on Vicky = the head rebuild). Frida, live: the live push
//         42B610 DOES morph her face (FaceGen base data); only the player's face node is refreshed onto the visible
//         mesh each frame (main loop 646A8A: 432550(player face node, true)). Face sliders now let the push run and
//         then call 432550 on her face node - live like the player, no rebuild (skee preset synced 0.3 s later).
// 0.4.66: preset load on Vicky saved Skin Tone DDDDDD (race default; her presets are EEDADA) - the slider re-apply ran
//         with no "sliders reloaded" log: not via 9515EF / 953B94 but the race path 953B51 (LoadSliders(menu, race, 1)),
//         taken because the race slider's stored value is unset in a session. Hooked like the other reloads.
// 0.4.69: 0.4.68 tested: still bald - the game's ChangeHeadPart drops the hair: its single-type bit mask `1 << type`
//         wraps Erin's ears (type 35) onto bit 3 = hair (Frida). The preset's missing parts go to the front of her list.
// 0.4.83: Complexion slider named "SkinTexture" on a UBE NPC with an Erin player (and the reverse): ErinRace renames
//         the game settings sRSMComplexion / sRSMFacialHairPresets only while the PLAYER is Erin. In a session where
//         only one of them is Erin the two labels follow HER race; put back at the end.
// 0.4.82: Erin hair problem (user: an Erin NPC's Hair list shows only Erin hairs when the player is another race).
//         LoadSliders filters head parts by HER race (389960 = validRaces, call 9566EC); ErinRace's RaceController
//         adds Erin to the hair lists only when the PLAYER is Erin. In a session hairs skip that race check (sex and
//         playable still checked) - every hair of her sex is listed. Other part types keep it.
// 0.4.81: the player's face pale after loading a save (user; 0.4.79 log on such a save: 2 of 108 layers visible 25 s
//         after the load = RaceMenu.psc's saved copy of her colours was the race's defaults). Our trigger removed:
//         PlayerTintsAfterOpen asked RaceMenu.psc to save even when it had put nothing back (her own menu opened
//         in the seconds after a load, before RaceMenu.psc restored her colours). Nothing else: the after-load
//         re-render (0.4.79) and the backup file (0.4.80) were taken out again (user: too messy).
// 0.4.78: Weight step timing (user: fix the Weight lag too): Probe times the game's ChangeWeight per step (player and
//         NPC), the neck morph hook times our part; both logged at close. No behaviour change.
// 0.4.77: user: smooth. Diagnostics kept (user): Probe's SlowCall stays on, Profile.cpp behind kProfileFreezes (off).
// 0.4.76: the real cause of the colour lag (0.4.75 log: even a one-colour SetSliderColors took 130 ms): FillMakeupList
//         padded her Makeup list with "" - the panel reads that as a tint of type NaN and searches every slider for
//         each of the ~100 empty slots. Padded with "0;;0;;" now, like RaceMenu.psc's own list. HoldMakeupList (0.4.74)
//         and SliderColours (0.4.75) removed again.
// 0.4.75: 0.4.74 log: the slow call is the panel's SetSliderColors (133 ms; reached through RaceMenu Enhancer's wrapper
//         'FUCK_orig_SetSliderColors'): one search of the whole slider list per tint entry. SliderColours passes on only
//         the types whose colour changed (Probe's obj.Invoke hook); nothing is held back any more with Enhancer.
//         Profile is no longer started (Profile.cpp stays for later use).
// 0.4.74: cause found (Profile 0.4.73: main thread in Scaleform under a movie Invoke during every freeze): RaceMenu.psc
//         sends its Makeup list (RSM_AddTints) after every colour slider step and the panel rebuilds from it.
//         HoldMakeupList: the first of a burst goes through, the rest once 0.3 s after the last (Probe's Invoke hook).
// 0.4.72: 0.4.71 did not help (log: 21 renders, 0.3 ms each; video: 0.13 s freeze per step). Diagnostic: Profile
//         samples the main thread during long frames of a session and logs what ran (Profile.cpp).
// 0.4.71: colour sliders / pickers lagged on an NPC (user video 11-46-47): one tint render / body paint / hair
//         re-colour per frame instead of one per event (ColoursSoon); a session's counts + times logged at its end.
// 0.4.85: skin data log (SkinTrace, user): her face tint / tint lists / body colour / face paint logged at open, 1 s
//         after colour / paint / head part edits, at Done and 1 / 3 / 6 s after it, and on her 3D loads later (`Skin:`).
// 0.4.89: the player's face pale after loading a save (user, 0.4.88 log): after a load her tint masks all have type 0;
//         RaceMenu.psc SaveTints (OnMenuClose of an NPC session) copies them -> _tintTypes[0] = 0 in the save; the next
//         load's OnGameReload -> LoadDefaults sees 0 and saves the just-loaded race defaults over its copy before
//         LoadTints. GuardTintTypes sets _tintTypes[0] = 6 when it is 0: 3 s after an NPC session and at every save.
// 0.4.90: 0.4.89 did nothing (user, log: "_tintTypes not found" every time) - the variable is there (pex) but None:
//         LoadDefaults reads 0 from a None array on every load. Now a None / empty _tintTypes becomes int[128] with
//         [0] = 6; also guarded at kPostLoadGame (before OnGameReload if Papyrus runs it later); each call logs it.
// 0.4.94: no name box after Done on an NPC (user: so no NPC name gets messed up). The game's call("ShowTextEntry", true)
//         is swallowed in the Invoke hook (Probe) and the panel's own "name unchanged" answer ChangeName() is sent.
// 0.4.95: 0.4.94 did nothing (user video 11-14-40: name box shown, no log line) - the game sends it through
//         FxDelegate::Invoke (FBE900), which calls GFx directly, not the movie vtable. That function is hooked now.
// 0.4.96: 0.4.95 skipped the box but RaceMenu would not close (user): ChangeName() is the box's Cancel. Now her own
//         current name is sent (accepted name = menu closes; 95A660 writes it to her base = no change) and the
//         ShowTextEntryField that follows is swallowed too (no hidden keyboard text input).
// 0.4.97: face paint on a default NPC froze after Done (skin log: skee gate NO, paint on its OWN buffer): she was not
//         in skee's overlay set (AOVL), so skee did not re-add face paint after her head rebuild. At End, after
//         skee's g_thePlayer is back on the player (in a session AddOverlays(her) returns at once), skee's
//         NiOverride.AddOverlays is called on her before DoReset3D (AddSkeeOverlays). Kept in skee's co-save.
// 0.4.98: colours kept for default NPCs (user: "keep the new colours"; face went back to her FaceGen tint at Done, body
//         kept the new Skin Tone). An NPC with no Lazy Followers preset gets her own RaceMenu preset
//         SRMNPC_<plugin>_<base local id> (.jslot + .dds in CharGen\Exported) the first Done after a colour change, made
//         by the same save code as a Lazy Followers preset (StartOwnPreset stub -> SaveTints / SaveLook). It is put on
//         her with CharGen.LoadCharacterEx (skee's mapped preset: the .dds on every head build, Skin Tone = body colour)
//         at Done and on her first 3D load after each game load (OwnLookSink). Reset NPC deletes the files.
// 0.4.99: (user) after a game restart her makeup / colours were gone: the 3D load came during the loading screen,
//         Papyrus was not ready, LoadCharacterEx was not called and the NPC was marked done -> now retried every 2 s
//         (up to 30 s) until the call goes out. Files renamed (user): ShowRaceMenu_<name>_<plugin>_<id> in
//         CharGen\Exported (no sub folder - user: less confusing); found again by the <plugin>_<id> end, so a
//         renamed NPC keeps hers.
// 0.4.100: Reset NPC left her face paint (user video 12-56-45): paints are skee node overrides (co-save), not in the
//         record. Reset now calls NiOverride.RemoveAllReferenceNodeOverrides while she is hidden and
//         RevertOverlays / RevertHeadOverlays after she is shown again.
// 0.4.101: Logging page "Modified" (user screenshot: Carlotta "Default" with paints + kept colours): an NPC with her
//         own preset (0.4.98) or a shown RaceMenu paint (skee overlay node with a non-default texture) is Modified;
//         the Modified tab lists default NPCs with an own preset too.
// 0.4.102: (user) "Modified" = the NPC was opened, ANYTHING was changed (slider, part, paint, colour, preset) and Done
//         was pressed. Edits are noted (NoteEdit: panel -> game "Change*" calls from Probe, RaceMenu's RSM_*Change
//         mod events, a preset load; ignored the first 1.5 s after open = the menu's own setup). Done after an edit
//         gives a default NPC her own preset even with no colour change: her current face tint FILE is copied as its
//         .dds (Tint::ExportFaceTint - no re-render, her face looks the same). Own preset = Modified on the Logging page.
// 0.4.103: (user) makeup vanished from her face after a Face Part change until Done. HeadPartChanged runs
//         WatchLiveTint, but LiveTint only acts after a colour edit (g_tintEdited) or a makeup texture pick - a
//         Makeup-tab colour (ApplyMakeup, RSM_TintColorChange) set neither. It sets g_tintEdited now. (An auto Reset
//         NPC at Done also built as 0.4.103 first was undone by the user.)
// 0.4.104: (user) Reset NPC left her a few metres away - spot put back with SetPosition / SetAngle: TESTED, she ended
//         in place but blinked out and snapped back (log 0 / 100 units). Removed in 0.4.105.
// 0.4.105: Reset NPC without Disable / Enable (live part swap via 4362B0 never ran: bytes differ = hooked; removed).
// 0.4.126: player's own RaceMenu, race / sex switch (RaceSwitch): the slider reload 0.5 s after a race + sex's look
//         was put back reset her tints to race defaults (UBE return: makeup + skin colour gone). For 2.5 s after that
//         load the reload keeps her list like at open (GuardPlayerReloads, ReloadLoadSliders).
// 0.4.127: NPC race / sex switch: a picked Makeup texture came back as the race default (Abelone: freckles ->
//         FemaleHeadWarPaint_01). SaveSwitchPreset keeps it in "srmnpcTexture"; ApplySwitchTextures puts it back.
// 0.4.172 (user): RescueOldSaveRaces - a save from before 0.4.171 (no preset files in it): a Lazy Follower on a race
//         her (original) preset's head isn't made for gets one it is made for back, 3 s after the load.
// 0.4.174 (user: Leave left her "Modified"): a RaceMenu Leave close ran Done's saves (preset .jslot / .dds + backup,
//         own preset, Erin skin). End now skips them when RaceSwitch reports a Leave close (TakeLeftByUndo).
// 0.4.175 (user crash 14:56: Sofia re-enabled with the removed follower's ErinRace + name on her record): Reset Lazy
//         Follower on an NPC with no Lazy Followers preset runs Reset NPC; Reset NPC also puts her plugin name back.
// 0.4.176 (user: "Clean.jslot" was confusing): Reset NPC's clean preset is "<Name> Clean.jslot" (CleanPresetKey).
// 0.4.207 (user): "<Name> <form ID> Clean.jslot", deleted right after Reset NPC has loaded it (RemoveCleanPreset).
// 0.4.209 (user): glow sliders show her values. 0.4.210: her Glow Eyes show in the menu (ErinGlow: Erin's light-based
//         glow alpha treated as dark for her, as Erin does for the player in RaceMenu).
// 0.4.211 (user): Erin's GetGlowStrength read the player's glow whatever actor it was given - hooked (ErinPositioner).
// 0.4.208 (user): Erin hair / horn / circlet positioner sliders edit the session NPC (ErinPositioner: MuErinRace's
//         player getter hooked for its position natives only); Glow Eyes set on her through ErinRace's actor natives.
// 0.4.128: Reset Lazy Follower removes each backup it put back (.srmnpc.bak) - Logging showed her "Modified" after it.
// 0.4.129: own preset colours saved at Done / read at open by layer index first (TintAtIndex); texture-only matching
//         coloured two layers when a picked texture is also another layer's own (Sapphire: WarPaint_03).
// 0.4.131: Reset NPC / Reset Lazy Follower also drop her kept race / sex looks (RaceSwitch::ForgetActor).
// 0.4.136: the 0.4.69 preset head part put-back runs in the player's own RaceMenu too (Erin player + Erin preset = bald:
//          skee skipped the BDOr hair); CharGen.LoadPreset is wrapped at every RaceSex Menu open.
// 0.4.137: 0.4.136 tested: still bald, no put-back log - right after the load the hair is still on her; the menu's
//          slider reload 0.5 s later (954F4E ChangeHeadPart) drops it. The player's put-back now runs after that reload.
// 0.4.138: 0.4.137 crashed on a switch to Erin: the put-back ran for RaceSwitch's own look load, on the UI thread,
//          while MuErinRace rebuilt her 3D. Now: not for SRMNPC_Switch_* loads; her list changed on the main thread,
//          then her 3D rebuilt (DoReset3D, like skee's reload).
// 0.4.139: Reset Lazy Follower puts her race back (user: Erin head on a Nord body after a switch + Done + reset): her race
//          is kept at the first session (<preset>.race.srmnpc.bak, KeepLfRace), else the race her preset was made for;
//          Lazy Followers NG is told by SKSE message 'SRRR' {ref, race} (it takes it as the slot race).
// 0.4.140: Logging row right-click Reset Lazy Follower no longer greyed for "LF Default" (race can be wrong then: user
//          could not reset Ciel); Reset Lazy Follower logs its start.
// 0.4.141 (user: Lina_Nord_CBBE 3BA on Ciel 'didn't look like my preset', video 16-46-07): a preset's makeup textures
//          not in her list (RaceMenu makeup mods) go onto free War Paint layers (index first, texture swapped) like skee
//          does for the player; at Done after a race / sex change her preset's tintInfo is written new from her list
//          (was matched against the old race's entries: 0 written -> old Erin colours on the Nord face after a reload).
// 0.4.142 (user: Lina's head shape not the same on Ciel): skee's head build copies her mapped preset's face morphs back
//          onto her (UsePreprocessedHead) - after a preset load they go into it (SyncMappedFace); Done after a preset load
//          or race / sex change keeps skee's whole save (weight, head texture, head parts - Erin runtime parts as originals).
// 0.4.143: the menu's race change left a race overlay on her record (originalRace): head build + skee's save used the
//          race's default parts (plain Nord hair / brows, Nord parts saved, no head sculpt). Cleared after a session preset
//          load / at Done.
// 0.4.144: Reset Lazy Follower reloads her restored preset whole (LoadCharacterEx flags 15: overlays, body morphs,
//          transforms, skin overrides) - flags 0 left the session's body (OBody preset gone), paints and tattoos.
// 0.4.145: Lazy Followers are asked from Lazy Followers NG itself (SKSE message 'SRLQ', LF NG 1.3.4+) - the keep file
//          lists only "Keep in New Game" followers (user: Vicky, taken over by Cubbi with Keep off, showed as a default
//          NPC: wrong "Modified", Reset NPC wiped her preset / paints). Keep file = fallback for an older LF NG.
// 0.4.152: Reset NPC / Reset Lazy Follower also set her NPC record's race (SetRecordRace): after a session that ended on
//          another race the record kept it while Lazy Followers put her actor back (Ciel: Erin face built as non-Erin).
// 0.4.151: in a session her colours render into a texture of her own (UpdatePlayerTints hooked) - the shared
//          "Player face tint" made the player's face show her colours; after each rebuild of her the live tint goes
//          back on (skee put her saved tint file, e.g. Ciel.dds, on a UBE head: white face).
// 0.4.150: Reset NPC waits 1 s after its race / sex switch, then clears the race overlay before her head rebuild
//          (white shiny face: runtime head with no FaceGen tint).
// 0.4.149: Reset NPC also puts back her plugin race + sex and takes off all skee body sliders / node transforms
//          (Sapphire kept Nord UBE + Penny's body after a reset); race / sex now count for "Modified" too.
// 0.4.133: Erin runtime head part copies (ErinRace.esm|BFFxxx, "ErinMorphs1_<part>*n") are saved as their original part
//         (ErinRealPart) - Ciel's preset got 5 of them at Done after a race switch: wrong face after the next load.
// 0.4.106: (user video 17-12-14: head blue for a moment) the clean preset rebuilt her shown head with no tint. Now:
//         preset cleared + own look + one DoReset3D in place first, then the clean load (her own head parts) with
//         skee's rebuild of her held (HoldPlayerReset3D, g_holdResetOf).
// 0.4.71: Reset NPC (user): an NPC with no Lazy Followers preset gets its own look back - head data kept at
//         kDataLoaded (KeepOwnLooks), skee's preset / sculpt cleared, head rebuilt (ResetNpc).
// 0.4.70: Weight slider started at 0 on Vicky (her record 30): LoadSliders had built it from the race's preset NPC
//         (no record passed when her face morph 1 is unset). FixWeightSlider sets it from her record after each load.
// 0.4.68: preset load on Ciel (Erin) -> bald (user screenshot): skee drops preset parts not valid for her race (BDOr
//         hair); the menu's re-apply used to put her old hair back, skipped since 0.4.67. RestorePresetParts puts the
//         preset's missing parts on her after the load.
// 0.4.67: 0.4.66 tested: still pale, no reload log - the Presets tab reloads via skee's Scaleform ReloadSliders, which
//         calls LoadSliders directly (skee source). LoadSliders is now hooked at its entry (MinHook) for every caller.
// 0.4.65: Weight the same way: the handler's neck morph 432D50 (same FaceGen base path as the face push) runs on her,
//         then 432550 on her face node; no full rebuild. 0.4.40's "face broken" was with no refresh (+ stale state).
// 0.4.18: colours (Skin Tone, makeup...) stay: the tint list starts from her Lazy Followers preset (CharGen Exported
//         folder, <Preset>.jslot tintInfo); on close, if a colour changed, her live tint is saved with skee's own tint export
//         to Textures\CharGen\Exported\<Preset>.dds and the colours into that .jslot (SaveTints; .srmnpc.bak once).
// 0.4.17: drag turn also moves her 3D (Update3DPosition) - only her stored angle turned, her model stayed.
// 0.4.16: drag turn slower and capped per event; RestoreErinSkin (SMF button) puts the original skin back.
// 0.4.15: drag keeps the cursor at the press point and logs (turn stopped while still held).

#include "RealMenu.h"

#include "Addr.h"

#include "Anims.h"
#include "AutoSave.h"
#include "BakedTint.h"
#include "HairPos.h"
#include "Profile.h"
#include "Papyrus.h"
#include "Probe.h"
#include "RaceSwitch.h"
#include "Hotkey.h"
#include "Logging.h"
#include "Skee.h"
#include "SkinTrace.h"
#include "Tint.h"

#include <Windows.h>
#include <MinHook.h>
#include <intrin.h>

#include <cmath>
#include <filesystem>
#include <array>
#include <deque>
#include <fstream>
#include <optional>
#include <sstream>
#include <thread>

namespace RealMenu
{
    namespace
    {
        constexpr std::uintptr_t kPlayerGlobal = 0x31874F8;        // PlayerCharacter* singleton (Address Library 403521)
        constexpr std::uintptr_t kBuildNpcTints = 0x3C17B0;        // (TESNPC*, BSTArray<TintMask*>* out)
        constexpr bool           kProfileFreezes = false;          // true: Profile.cpp samples long frames of a session (log 'Profile:')
        constexpr std::uintptr_t kUpdatePlayerTints = 0x954AE0;    // re-renders the player's face tint
        // PlayerCharacter tint masks: +0xB18 on 1.6, +0xB10 on 1.5.97 (0.5.109; SE PlayerCharacter is 8 bytes shorter there),
        // +0xB20 on 1.7.104 (0.5.115; 8 bytes longer from 0x2D0 on). The shadow block (kShadowSize) still covers 1.7's 0xBED.
        std::size_t TintListOffset() { return Addr::IsSE() ? 0xB10 : Addr::Is17() ? 0xB20 : 0xB18; }
        // 0.4.151: her own tint texture, made like the NPC head build 42BD90 does (42C1E8-42C27B, static RE 2026-11-19).
        constexpr const char*    kUpdatePlayerTintsBytes = "4053" "4883EC50" "48C7442420FEFFFFFF";  // 954AE0 start
        constexpr std::uintptr_t kTintListOf = 0x72CB20;           // (tint list holder +0xB18) -> BSTArray<TintMask*>*
        constexpr std::uintptr_t kApplyMasks = 0x435110;           // ApplyMasksToRenderTarget(list, NiSourceTexture* target)
        constexpr const char*    kApplyMasksBytes = "4053" "55" "56" "57" "4154" "4155" "4156" "4157" "4881EC";  // 435110 start (0.4.153)
        constexpr std::uintptr_t kNewSourceTexture = 0xD2F140;     // (const BSFixedString* name) -> new NiSourceTexture
        constexpr std::uintptr_t kNewTintTarget = 0xE48190;        // (renderer, width, height) -> render texture data
        constexpr std::uintptr_t kTintRenderer = 0x32887C0;        // the renderer object 42C209 passes
        // 0.5.25 (re-notes 'NiStream'): the game's nif stream. Constructor = the only code writing its vtable (VTABLE_NiStream,
        // ID 237126 = 19ABD98); InsertObject appends to topObjects (+0x258) - both seen in the engine's stream clone D18080.
        // Load1 / Save3 are virtual (CommonLib RE::NiStream).
        constexpr std::uintptr_t kNiStreamCtor = 0xD1EF80;          // NiStream::NiStream(this)
        constexpr const char*    kNiStreamCtorBytes = "48894C2408574883EC40";
        constexpr std::uintptr_t kNiStreamInsert = 0xD1F3E0;        // NiStream::InsertObject(this, NiObject*)
        constexpr const char*    kNiStreamInsertBytes = "40574883EC3048C74424";
        constexpr std::uintptr_t kTintWidth = 0x328C024;           // u32 face tint width (42C203)
        constexpr std::uintptr_t kTintHeight = 0x328C028;          // u32 face tint height (42C1FC)
        constexpr std::size_t    kTexRenderData = 0x48;            // NiSourceTexture -> render texture data (42C215)
        constexpr std::int32_t   kSkinToneType = 6;                // tint type Skin Tone (RaceMenu.psc LoadDefaultTypes slot 0)
        // 0.4.203: head build 3BCAB0 loads the baked FaceGen head here (npc, out, ?) -> false = not loaded (runtime head)
        constexpr std::uintptr_t kLoadBakedHead = 0x3BBE00;
        constexpr const char*    kLoadBakedHeadBytes = "488BC4" "4C894018" "48894808" "55" "56" "57" "4154";  // 3BBE00 start
        // 0.4.204: the head build itself (TESNPC*, out, ?) - an NPC back to her own head gets her baked head there
        constexpr std::uintptr_t kHeadBuild = 0x3BCAB0;
        constexpr const char*    kHeadBuildBytes = "4056" "57" "4156" "4883EC40" "48C7442430FEFFFFFF";  // 3BCAB0 start
        constexpr std::uintptr_t kRendererLock = 0xE44550;          // 0.4.186: renderer lock (this + 0x27F0 -> EnterCriticalSection)
        constexpr std::uintptr_t kRendererUnlock = 0xE44570;        // 0.4.186: renderer unlock (this + 0x27F0 -> LeaveCriticalSection)
        constexpr const char*    kRendererLockBytes = "4881C1F0270000" "48FF25";  // add rcx, 0x27F0; jmp [rip+..] (both)
        // 0.4.187: the game's setter of an NPC's race-overlay head part list (TESNPC::SetRace 3B7300 calls it; count 0 =
        // the NPC's list erased). GetNumBaseOverlays (3C1CD0, ID 24792) reads that list in the head build.
        constexpr std::uintptr_t kSetBaseOverlays = 0x3C1D50;
        constexpr const char*    kSetBaseOverlaysBytes = "4885C90F849D020000488BC448894808";
        // 0.5.109: skee64 addresses (tint export, face paint install, mapped presets, SaveJsonPreset, overlays, ReadMorphs,
        // the player-read patches) are in Skee.cpp, one set per RaceMenu build (0.4.20 AE / 0.4.16 SE).
        constexpr std::size_t    kShadowSize = 0xC00;              // > every player-only offset the menu uses (0xBE5)
        constexpr std::uintptr_t kOpenLoadSliders = 0x951375;      // ProcessMessage (open): call LoadSliders 956340
        constexpr std::uintptr_t kReloadLoadSliders = 0x9515EF;    // (reference, 0.4.67 hooks the entry) 9514B0: call LoadSliders(menu, 0, 0)
        constexpr std::uintptr_t kReloadLoadSliders2 = 0x953B94;   // 953Bxx (next to race change 953B51): call LoadSliders(menu, 0, 0)
        constexpr std::uintptr_t kRaceLoadSliders = 0x953B51;      // same function, race slider "changed": LoadSliders(menu, race, 1)
        constexpr std::uintptr_t kLoadSliders = 0x956340;
        constexpr std::uintptr_t kApplyJump = 0x959CD1;            // LoadSliders' last loop: `ja` past one slider's apply
        constexpr const char*    kApplyJumpBytes = "0f8720010000";  // ja 0x959DF7
        constexpr std::uintptr_t kFaceDetailsCall = 0x9527B0;      // ChangeFaceDetails handler (952760): call 955B80
        constexpr std::uintptr_t kSetFaceDetails = 0x955B80;       // (menu, value, sliderId): new face texture set
        constexpr std::uintptr_t kPartRaceCall = 0x9566EC;         // LoadSliders' head part list loop: call 389960
        constexpr std::uintptr_t kPartValidRace = 0x389960;        // (BGSHeadPart*, TESRace*): validRaces has the race
        constexpr std::uintptr_t kWeightNeckCall = 0x9525B6;       // ChangeWeight handler (9524D0): call 432D50
        constexpr std::uintptr_t kNeckMorph = 0x432D50;            // (faceNode, 3, 0, delta): neck morph on the face
        constexpr std::uintptr_t kPartApplyCall = 0x95299B;        // ChangeHeadPart handler (952910): call 954EA0
        constexpr std::uintptr_t kPartApply = 0x954EA0;            // (menu, listIndex, slider, &oldPart, &newPart)
        constexpr std::uintptr_t kFaceMorphCall1 = 0x955384;       // face slider apply (955250): call 42B610
        constexpr std::uintptr_t kFaceMorphCall2 = 0x9553F7;
        constexpr std::uintptr_t kPresetMorphCall1 = 0x955605;     // 0.4.286: Eye Shape / Nose Type / Mouth Shape apply
        constexpr std::uintptr_t kPresetMorphCall2 = 0x955669;     // (ChangePreset 9529F0 -> 9554A0): old off, new on
        constexpr std::uintptr_t kFaceMorph = 0x42B610;            // (manager, faceNode, npc, morph names, delta)
        constexpr std::uintptr_t kFaceNodeUpdate = 0x432550;       // (BSFaceGenNiNode*, bool force): base morphs -> mesh
        constexpr std::uintptr_t kEditTintCalls[] = { 0x952F3E, 0x952FC3, 0x953030 };  // colour handlers: call 954AE0
        constexpr std::uintptr_t kLoadSkinCalls[] = { 0x959E69, 0x952F25 };  // LoadSliders / Skin Tone slider: call 3B8D80
        constexpr std::uintptr_t kSetSkinFromTint = 0x3B8D80;      // TESNPC::SetSkinFromTint (ID 24710)
        constexpr std::uintptr_t kPaintSkinCalls[] = { 0x959E7C, 0x952F36 };  // the same: 436000(*player, &colour)
        constexpr std::uintptr_t kPaintSkin = 0x436000;            // (actor, NiColorA*): body colour onto her 3D
        constexpr std::uintptr_t kFaceShaderSetup1 = 0x14AD280;    // (shader property, geometry): what 954C90 calls after
        constexpr std::uintptr_t kFaceShaderSetup2 = 0x14AD420;    //   reloading a face texture set

        // One player read: rva of the instruction, its size, where its disp32 is, original bytes, which slot.
        struct Site
        {
            std::uint32_t rva;
            std::uint8_t  size;
            std::uint8_t  dispOffset;
            const char*   bytes;
            bool          shadow;
        };

        // Generated by the Tools scan of the dump (Tools\rsmsites.py): 112 sites.
        constexpr Site kSites[] = {
            { 0x9506EB, 7, 3, "488b0d066e8302", false },  // 9505E0 mov rcx, qword ptr [rip + 0x2836e06]
            { 0x9506FD, 7, 3, "488b0df46d8302", false },  // 9505E0 mov rcx, qword ptr [rip + 0x2836df4]
            { 0x950A44, 7, 3, "488b0dad6a8302", false },  // 9509C0 mov rcx, qword ptr [rip + 0x2836aad]
            { 0x950B77, 7, 3, "488b0d7a698302", false },  // 9509C0 mov rcx, qword ptr [rip + 0x283697a]
            { 0x951028, 7, 3, "488b0dc9648302", false },  // 950C90 mov rcx, qword ptr [rip + 0x28364c9]
            { 0x951059, 7, 3, "488b0d98648302", false },  // 950C90 mov rcx, qword ptr [rip + 0x2836498]
            { 0x951161, 7, 3, "488b0d90638302", false },  // 950C90 mov rcx, qword ptr [rip + 0x2836390]
            { 0x95133D, 7, 3, "488b0db4618302", false },  // 950C90 mov rcx, qword ptr [rip + 0x28361b4]
            { 0x951360, 7, 3, "488b0d91618302", false },  // 950C90 mov rcx, qword ptr [rip + 0x2836191]
            { 0x951400, 7, 3, "488b0df1608302", false },  // 950C90 mov rcx, qword ptr [rip + 0x28360f1]
            { 0x951418, 7, 3, "488b0dd9608302", false },  // 950C90 mov rcx, qword ptr [rip + 0x28360d9]
            { 0x951451, 7, 3, "488b0da0608302", false },  // 950C90 mov rcx, qword ptr [rip + 0x28360a0]
            { 0x952006, 7, 3, "488b0deb548302", false },  // 951FD0 mov rcx, qword ptr [rip + 0x28354eb]
            { 0x95219F, 7, 3, "488b0d52538302", false },  // 952130 mov rcx, qword ptr [rip + 0x2835352]
            { 0x9521CD, 7, 3, "488b0524538302", true },  // 952130 mov rax, qword ptr [rip + 0x2835324]
            { 0x9521F4, 7, 3, "488b0dfd528302", false },  // 952130 mov rcx, qword ptr [rip + 0x28352fd]
            { 0x95221D, 7, 3, "488b0dd4528302", false },  // 952130 mov rcx, qword ptr [rip + 0x28352d4]
            { 0x952235, 7, 3, "488b0dbc528302", false },  // 952130 mov rcx, qword ptr [rip + 0x28352bc]
            { 0x9522AB, 7, 3, "488b0d46528302", false },  // 952130 mov rcx, qword ptr [rip + 0x2835246]
            { 0x9523D2, 7, 3, "488b0d1f518302", false },  // 952380 mov rcx, qword ptr [rip + 0x283511f]
            { 0x9523E6, 7, 3, "488b0d0b518302", false },  // 952380 mov rcx, qword ptr [rip + 0x283510b]
            { 0x9523FA, 7, 3, "488b0df7508302", false },  // 952380 mov rcx, qword ptr [rip + 0x28350f7]
            { 0x952424, 7, 3, "488b05cd508302", false },  // 952380 mov rax, qword ptr [rip + 0x28350cd]
            { 0x952454, 7, 3, "488b0d9d508302", false },  // 952380 mov rcx, qword ptr [rip + 0x283509d]
            { 0x95246D, 7, 3, "488b0d84508302", false },  // 952380 mov rcx, qword ptr [rip + 0x2835084]
            { 0x95257C, 7, 3, "488b0d754f8302", false },  // 9524D0 mov rcx, qword ptr [rip + 0x2834f75]
            { 0x952590, 7, 3, "488b0d614f8302", false },  // 9524D0 mov rcx, qword ptr [rip + 0x2834f61]
            { 0x9525C3, 7, 3, "488b0d2e4f8302", false },  // 9524D0 mov rcx, qword ptr [rip + 0x2834f2e]
            { 0x9525FD, 7, 3, "488b0df44e8302", false },  // 9524D0 mov rcx, qword ptr [rip + 0x2834ef4]
            { 0x95266C, 7, 3, "488b1d854e8302", false },  // 9524D0 mov rbx, qword ptr [rip + 0x2834e85]
            { 0x952684, 7, 3, "488b156d4e8302", false },  // 9524D0 mov rdx, qword ptr [rip + 0x2834e6d]
            { 0x9529B4, 7, 3, "488b0d3d4b8302", false },  // 952910 mov rcx, qword ptr [rip + 0x2834b3d]
            { 0x952A59, 7, 3, "488b0d984a8302", false },  // 9529F0 mov rcx, qword ptr [rip + 0x2834a98]
            { 0x952EE1, 7, 3, "488b0d10468302", true },  // 952E50 mov rcx, qword ptr [rip + 0x2834610]
            { 0x952F03, 7, 3, "488b0dee458302", false },  // 952E50 mov rcx, qword ptr [rip + 0x28345ee]
            { 0x952F2A, 7, 3, "488b0dc7458302", false },  // 952E50 mov rcx, qword ptr [rip + 0x28345c7]
            { 0x953784, 7, 3, "488b0d6d3d8302", false },  // 953780 mov rcx, qword ptr [rip + 0x2833d6d]
            { 0x953AC0, 7, 3, "488b0d313a8302", false },  // 953AA0 mov rcx, qword ptr [rip + 0x2833a31]
            { 0x953DE2, 7, 3, "488b0d0f378302", false },  // 953DB0 mov rcx, qword ptr [rip + 0x283370f]
            { 0x953E0A, 7, 3, "488b0de7368302", false },  // 953DB0 mov rcx, qword ptr [rip + 0x28336e7]
            { 0x953FDF, 7, 3, "488b0d12358302", false },  // 953DB0 mov rcx, qword ptr [rip + 0x2833512]
            { 0x954057, 7, 3, "488b0d9a348302", false },  // 953DB0 mov rcx, qword ptr [rip + 0x283349a]
            { 0x954183, 7, 3, "488b0d6e338302", false },  // 954150 mov rcx, qword ptr [rip + 0x283336e] (0.4.19 head -> cursor)
            { 0x954198, 7, 3, "488b0d59338302", false },  // 954150 mov rcx, qword ptr [rip + 0x2833359]
            { 0x954361, 7, 3, "488b0d90318302", false },  // 954150 mov rcx, qword ptr [rip + 0x2833190]
            { 0x9545C0, 7, 3, "488b0d312f8302", false },  // 9545A0 mov rcx, qword ptr [rip + 0x2832f31]
            { 0x9545EB, 7, 3, "488b05062f8302", false },  // 9545A0 mov rax, qword ptr [rip + 0x2832f06]
            { 0x9545F9, 7, 3, "488b0df82e8302", false },  // 9545A0 mov rcx, qword ptr [rip + 0x2832ef8]
            { 0x95461B, 7, 3, "488b0dd62e8302", false },  // 9545A0 mov rcx, qword ptr [rip + 0x2832ed6]
            { 0x95496F, 7, 3, "488b0d822b8302", false },  // 954960 mov rcx, qword ptr [rip + 0x2832b82]
            { 0x95498A, 7, 3, "488b1d672b8302", false },  // 954960 mov rbx, qword ptr [rip + 0x2832b67]
            { 0x954B0B, 7, 3, "488b0de6298302", false },  // 954AE0 mov rcx, qword ptr [rip + 0x28329e6]
            { 0x954B56, 7, 3, "488b0d9b298302", false },  // 954AE0 mov rcx, qword ptr [rip + 0x283299b]
            { 0x954BC0, 7, 3, "488b0d31298302", true },  // 954AE0 mov rcx, qword ptr [rip + 0x2832931]
            { 0x954CCB, 7, 3, "488b0d26288302", false },  // 954C90 mov rcx, qword ptr [rip + 0x2832826]
            { 0x954D16, 7, 3, "488b0ddb278302", false },  // 954C90 mov rcx, qword ptr [rip + 0x28327db]
            { 0x954F32, 7, 3, "488b0dbf258302", false },  // 954EA0 mov rcx, qword ptr [rip + 0x28325bf]
            { 0x954FF3, 7, 3, "488b0dfe248302", true },  // 954FB0 mov rcx, qword ptr [rip + 0x28324fe]
            { 0x955011, 7, 3, "488b0de0248302", false },  // 954FB0 mov rcx, qword ptr [rip + 0x28324e0]
            { 0x95510C, 7, 3, "488b0de5238302", false },  // 9550E0 mov rcx, qword ptr [rip + 0x28323e5]
            { 0x95511B, 7, 3, "488b0dd6238302", false },  // 9550E0 mov rcx, qword ptr [rip + 0x28323d6]
            { 0x95515E, 7, 3, "488b0d93238302", false },  // 9550E0 mov rcx, qword ptr [rip + 0x2832393]
            { 0x9551D8, 7, 3, "488b0d19238302", false },  // 9550E0 mov rcx, qword ptr [rip + 0x2832319]
            { 0x95528E, 7, 3, "488b0d63228302", false },  // 955250 mov rcx, qword ptr [rip + 0x2832263]
            { 0x95529D, 7, 3, "488b0d54228302", false },  // 955250 mov rcx, qword ptr [rip + 0x2832254]
            { 0x9552E2, 7, 3, "488b0d0f228302", false },  // 955250 mov rcx, qword ptr [rip + 0x283220f]
            { 0x9553FC, 7, 3, "488b0df5208302", false },  // 955250 mov rcx, qword ptr [rip + 0x28320f5]
            { 0x9554C8, 7, 3, "488b0d29208302", false },  // 9554A0 mov rcx, qword ptr [rip + 0x2832029]
            { 0x95550D, 7, 3, "488b0de41f8302", false },  // 9554A0 mov rcx, qword ptr [rip + 0x2831fe4]
            { 0x95552E, 7, 3, "488b0dc31f8302", false },  // 9554A0 mov rcx, qword ptr [rip + 0x2831fc3]
            { 0x955554, 7, 3, "488b0d9d1f8302", false },  // 9554A0 mov rcx, qword ptr [rip + 0x2831f9d]
            { 0x9555DA, 7, 3, "488b0d171f8302", false },  // 9554A0 mov rcx, qword ptr [rip + 0x2831f17]
            { 0x95563E, 7, 3, "488b0db31e8302", false },  // 9554A0 mov rcx, qword ptr [rip + 0x2831eb3]
            { 0x95566E, 7, 3, "488b0d831e8302", false },  // 9554A0 mov rcx, qword ptr [rip + 0x2831e83]
            { 0x95571A, 7, 3, "488b0dd71d8302", false },  // 955700 mov rcx, qword ptr [rip + 0x2831dd7]
            { 0x955768, 7, 3, "488b0d891d8302", false },  // 955700 mov rcx, qword ptr [rip + 0x2831d89]
            { 0x9557BA, 7, 3, "488b0d371d8302", false },  // 955700 mov rcx, qword ptr [rip + 0x2831d37]
            { 0x95588E, 7, 3, "488b0d631c8302", false },  // 955840 mov rcx, qword ptr [rip + 0x2831c63]
            { 0x9558FE, 7, 3, "488b0df31b8302", true },  // 955840 mov rcx, qword ptr [rip + 0x2831bf3]
            { 0x95591C, 7, 3, "488b0dd51b8302", true },  // 955840 mov rcx, qword ptr [rip + 0x2831bd5]
            { 0x955A91, 7, 3, "488b0d601a8302", false },  // 955A30 mov rcx, qword ptr [rip + 0x2831a60]
            { 0x955AC6, 7, 3, "488b0d2b1a8302", true },  // 955A30 mov rcx, qword ptr [rip + 0x2831a2b]
            { 0x955B9C, 7, 3, "488b0d55198302", false },  // 955B80 mov rcx, qword ptr [rip + 0x2831955]
            { 0x955BC7, 7, 3, "488b152a198302", true },  // 955B80 mov rdx, qword ptr [rip + 0x283192a]
            { 0x955BD8, 7, 3, "488b0d19198302", false },  // 955B80 mov rcx, qword ptr [rip + 0x2831919]
            { 0x956440, 7, 3, "488b0db1108302", false },  // 956340 mov rcx, qword ptr [rip + 0x28310b1]
            { 0x956487, 7, 3, "488b0d6a108302", false },  // 956340 mov rcx, qword ptr [rip + 0x283106a]
            { 0x9564C6, 7, 3, "488b0d2b108302", true },  // 956340 mov rcx, qword ptr [rip + 0x283102b]
            { 0x956AC2, 7, 3, "488b052f0a8302", false },  // 956340 mov rax, qword ptr [rip + 0x2830a2f]
            { 0x956F4C, 7, 3, "488b0da5058302", false },  // 956340 mov rcx, qword ptr [rip + 0x28305a5]
            { 0x956FD1, 7, 3, "488b0d20058302", true },  // 956340 mov rcx, qword ptr [rip + 0x2830520]
            { 0x957297, 7, 3, "488b0d5a028302", false },  // 956340 mov rcx, qword ptr [rip + 0x283025a]
            { 0x95731C, 7, 3, "488b0dd5018302", true },  // 956340 mov rcx, qword ptr [rip + 0x28301d5]
            { 0x959D77, 7, 3, "488b0d7ad78202", false },  // 956340 mov rcx, qword ptr [rip + 0x282d77a]
            { 0x959E39, 7, 3, "488b0db8d68202", true },  // 956340 mov rcx, qword ptr [rip + 0x282d6b8]
            { 0x959E48, 7, 3, "488b0da9d68202", false },  // 956340 mov rcx, qword ptr [rip + 0x282d6a9]
            { 0x959E75, 7, 3, "488b0d7cd68202", false },  // 956340 mov rcx, qword ptr [rip + 0x282d67c]
            { 0x95A18B, 7, 3, "488b0d66d38202", false },  // 95A140 mov rcx, qword ptr [rip + 0x282d366]
            { 0x95A1D9, 7, 3, "488b0d18d38202", false },  // 95A140 mov rcx, qword ptr [rip + 0x282d318]
            { 0x95A22C, 7, 3, "488b0dc5d28202", false },  // 95A140 mov rcx, qword ptr [rip + 0x282d2c5]
            { 0x95A242, 7, 3, "488b0dafd28202", true },  // 95A140 mov rcx, qword ptr [rip + 0x282d2af]
            { 0x95A33E, 7, 3, "488b0db3d18202", false },  // 95A140 mov rcx, qword ptr [rip + 0x282d1b3]
            { 0x95A690, 7, 3, "488b0d61ce8202", false },  // 95A660 mov rcx, qword ptr [rip + 0x282ce61]
            { 0x95A6DD, 7, 3, "488b0d14ce8202", false },  // 95A660 mov rcx, qword ptr [rip + 0x282ce14]
            { 0x95A79B, 7, 3, "488b0d56cd8202", false },  // 95A660 mov rcx, qword ptr [rip + 0x282cd56]
            { 0x95BA44, 7, 3, "488b0dadba8202", false },  // 95B8B0 mov rcx, qword ptr [rip + 0x282baad]
            { 0x95BAE6, 7, 3, "488b050bba8202", false },  // 95B8B0 mov rax, qword ptr [rip + 0x282ba0b]
            { 0x95BD00, 7, 3, "488b0df1b78202", false },  // 95BCB0 mov rcx, qword ptr [rip + 0x282b7f1]
            { 0x95BD14, 7, 3, "488b0dddb78202", false },  // 95BCB0 mov rcx, qword ptr [rip + 0x282b7dd]
            { 0x95BD34, 7, 3, "488b05bdb78202", false },  // 95BCB0 mov rax, qword ptr [rip + 0x282b7bd]
            { 0x95C767, 7, 3, "488b0d8aad8202", false },  // 95C740 mov rcx, qword ptr [rip + 0x282ad8a]
            { 0x95C851, 7, 3, "488b0da0ac8202", false },  // 95C740 mov rcx, qword ptr [rip + 0x282aca0]
            { 0x95C89F, 7, 3, "488b0d52ac8202", false },  // 95C740 mov rcx, qword ptr [rip + 0x282ac52]
            { 0x95C915, 7, 3, "488b0ddcab8202", false },  // 95C740 mov rcx, qword ptr [rip + 0x282abdc]
            { 0x95CC48, 7, 3, "488b0da9a88202", false },  // 95C740 mov rcx, qword ptr [rip + 0x282a8a9]
        };

        // 0.5.109 (SE port): the same player reads in Skyrim SE 1.5.97 (RVAs of 1.5.97; Tools\se1597\se_table.py: 113 twins
        // of the rows above + 2 reads SE has inlined copies of; 951161 / 952006 = AE-only code, not in SE).
        constexpr Site kSitesSE[] = {
#include "SiteTableSE.inl"
        };

        // 0.5.115 (1.7.104 port): the 115 rows above in Skyrim 1.7.104 (RVAs of 1.7.104; Tools\ae1704\gen_17_tables.py, each
        // checked to load the 1.7.104 player global; 4 rows read player fields 8 bytes further on, e.g. +0xB48 / +0xB20).
        constexpr Site kSites17[] = {
#include "SiteTable17.inl"
        };

        // 0.5.109: the player-read table of this game build.
        std::span<const Site> Sites()
        {
            return Addr::IsSE() ? std::span<const Site>(kSitesSE) : Addr::Is17() ? std::span<const Site>(kSites17) : std::span<const Site>(kSites);
        }

        // 0.5.109: a site's address (AE rows are 1.6.1170 RVAs, mapped; SE / 1.7.104 rows are RVAs of that build).
        std::uintptr_t SiteAddr(const Site& a_site)
        {
            return Addr::IsSE() || Addr::Is17() ? Addr::Here(a_site.rva) : Addr::Game(a_site.rva);
        }

        // skee64's player-only code patches (race reads, tint branches): Skee::Get().patches (0.5.109, per RaceMenu build).

        // Modules whose data may hold the player global's address (pointed at the NPC slot for the session).
        constexpr std::array<const wchar_t*, 2> kRefModules{ L"skee64.dll", L"FUCK.dll" };
        constexpr const char*                   kOriginalModEvent = "SRMNPC_RealSendModEvent";  // skse.SendModEvent kept under this name
        constexpr const char*                   kOriginalLoadPreset = "SRMNPC_RealLoadPreset";  // skse.plugins.CharGen.LoadPreset kept under this name
        constexpr const char*                   kOriginalSavePreset = "SRMNPC_RealSavePreset";  // 0.4.177: CharGen.SavePreset kept under this name

        std::uintptr_t*              g_slots = nullptr;  // [0] NPC, [1] shadow block - within 2 GB of the exe
        bool                         g_checked = false;  // sites verified (once)
        bool                         g_ok = false;
        std::vector<std::int32_t>    g_original;         // original disp32 per site
        std::vector<bool>            g_skipSite;         // 0.5.84: site left as it is (an optional one another mod changed)
        std::vector<std::uintptr_t*> g_refs;             // module variables now pointing at the NPC slot
        int                          g_skeeCode = -1;    // skee code patches: -1 unchecked, 0 bytes differ, 1 ok
        bool                         g_skeePatched = false;

        std::mutex        g_lock;
        std::atomic<bool> g_active{ false };
        std::atomic<std::uint32_t> g_session{ 0 };  // 0.4.146: number of the current session (its timers stop when it changes)
        // 0.4.126: player slider reloads before this steady-clock tick keep her tints (GuardPlayerReloads)
        std::atomic<std::int64_t> g_playerReloadGuardUntil{ 0 };
        std::atomic<bool> g_opened{ false };
        std::map<std::uint32_t, RE::BGSHeadPart*> g_partsChanged;  // session: head part type -> part the menu put on her
        // 0.5.12 (user 2026-12-07, Serana Re-Imagined: Face Part could not go back to its own head): the NPC's own head
        // parts (now + its plugin look) - listed in the menu for the session; those made playable for it (undone at End)
        std::set<RE::BGSHeadPart*>    g_ownSessionParts;
        std::vector<RE::BGSHeadPart*> g_madePlayable;
        std::map<void*, std::string>              g_texOrig;       // session: tint entry with a new texture -> its original path
        bool                                      g_makeupChanged = false;  // session: a Makeup texture was picked
        bool                                      g_tintFileWritten = false;  // End: her tint .dds was exported (0.4.60)
        std::atomic<bool>                         g_tintEdited{ false };    // session: a colour slider / picker was used (0.4.51)
        // 0.4.231 (user video 2026-11-28 16-17-02: a new race / first visit showed the old race's makeup, saved at Done):
        // her tint list changed (race / sex rebuild) - LiveTint renders even though her face already shows her own texture
        std::atomic<bool>                         g_tintListDirty{ false };
        std::array<std::byte, 0x18>               g_skinTone{};             // session: her last Skin Tone tint entry (0.4.52)
        bool                                      g_hasSkinTone = false;
        bool                                      g_bodyTintLogged = false;  // session: body colour logged (0.4.57)
        std::uint32_t                             g_bodyFromFace = 0;        // 0.5.39: body colour taken from its colours file (RGB)
        RE::FormID                                g_bodyFromFaceActor = 0;   // 0.5.39: ... for this actor (0 = none)
        RE::TESRace*                              g_bodyFromFaceRace = nullptr;  // 0.5.68: ... made on this race
        bool                                      g_bodyFromFaceFemale = false;  // 0.5.68: ... and sex
        RE::BGSColorForm*                         g_playerHairAtOpen = nullptr;  // the player's own hair colour form at open
        RE::ActorHandle   g_npc;
        std::byte*        g_shadow = nullptr;  // kept after the session (its tint list is the NPC's edited one)
        RE::NiPointer<RE::NiSourceTexture> g_ownTint;  // 0.4.151: session: her own face tint texture (RenderOwnTint)
        std::uint32_t                      g_ownTintW = 0, g_ownTintH = 0;  // 0.5.38: its size (BakedTint's or the game's)
        // 0.4.256: after a Done that made an own preset, the session's face render kept for the actor until the preset's
        // tint file is on its face (HoldDoneTint / KeepDoneTint / ReleaseDoneTint)
        std::mutex                         g_doneTintLock;
        RE::NiPointer<RE::NiSourceTexture> g_doneTint;
        RE::FormID                         g_doneTintActor = 0;
        RE::FormID                         g_doneTintBase = 0;
        std::uint32_t                      g_doneTintTicket = 0;
        std::string                        g_doneTintWant;  // 0.4.260: lower-case name of this Done's own preset (its .dds ends the hold)
        // 0.4.164: her weight (0..1) her face's neck was last morphed / built for - set at open, after each Weight step and
        // after a preset load (skee rebuilds her head for the preset's weight). Used for the menu's first (FLT_MAX) delta.
        float g_neckWeight = 0.0f;
        bool g_holdRepaint = false;  // 0.4.159: main thread - while skee exports her face tint at Done, the player's repaint waits
        // 0.4.177: steady_clock ticks until which the player's tint is repainted after NPC renders outside a session too
        // (Reset NPC / Reset Lazy Follower rebuild her head with no session open - the player's face took her colours).
        std::atomic<std::int64_t> g_repaintUntil{ 0 };
        RE::TESRace*      g_shadowRace = nullptr;  // 0.4.119: race + sex the shadow tint list was built for
        bool              g_shadowFemale = false;
        RE::TESRace*      g_openRace = nullptr;  // 0.4.141: her race + sex when the session opened
        bool              g_openFemale = false;
        bool              g_presetLoaded = false;  // 0.4.142: a preset was loaded in this session (Presets tab / RaceSwitch)
        std::atomic<std::int32_t> g_erinSkin{ -1 };  // Erin skin number set in this session (-1 = none)
        std::string                g_lfPreset;       // her RaceMenu preset name: Lazy Followers' "Preset" or our own (0.4.98), "" = none
        std::string                g_ownPreset;      // 0.4.98: our own preset name for a default NPC ("" = LF NPC / none possible)
        nlohmann::ordered_json     g_obodyAtOpen;    // 0.5.15: its OBody sliders before its first edit (kept in its own look)
        std::string                g_ownPresetOld;   // 0.4.260: the version this Done replaces ("" = none) - deleted once the new one is on
        bool                       g_ownPresetNew = false;  // 0.4.98: this session's Done made her own preset (stub written)
        // 0.4.258: main thread - an own preset whose Done finish still waits for skee's .dds ("" = none), its actor, and
        // the reopen's request to stop waiting (any thread)
        std::string                g_ownFinishPending;
        RE::FormID                 g_ownFinishActor = 0;
        std::atomic<bool>          g_ownFinishNow{ false };
        std::atomic<bool>          g_sessionEdited{ false };   // 0.4.102: any slider / part / paint / colour / preset change
        std::chrono::steady_clock::time_point g_openedAt;      // 0.4.102: the menu opened (its own setup calls come first)
        std::mutex                      g_ownLookLock;
        std::unordered_set<std::string> g_ownLookFiles;  // 0.4.98: own presets on disk (names)
        std::unordered_set<std::string> g_ownNamesUsed;  // 0.5.21: own preset names written this game run (lower case) - never again
        std::unordered_set<std::string> g_ownLookApplied;  // 0.4.98: own presets put on their NPC since the last game load
        std::unordered_set<std::string> g_ownLookDone;     // 0.4.189: ... and LoadCharacterEx answered (the call really ran)
        // 0.4.259 (user video 2026-12-02 11-25-44, log 11:26:08 / 11:26:39: reopened after Done -> 'no own preset' -> race
        // DEFAULT colours, and no fresh tint copy at the next Done) - own presets whose .dds skee's export wrote in this game
        // run: complete even while MO2's virtual file system does not show the .dds to us yet (g_ownLookLock)
        std::unordered_set<std::string> g_ownTrusted;
        // 0.4.204: default NPCs (base form IDs) whose own preset was made with her original head + colours - while her
        // head is still her plugin's she gets her baked FaceGen head (own preset field 'srmnpcBakedHead'). g_ownLookLock.
        std::unordered_set<RE::FormID> g_bakedHeads;
        std::mutex                     g_bakedShownLock;  // 0.5.23: head builds may run off the main thread
        std::unordered_set<RE::TESNPC*> g_bakedShown;     // 0.5.23: NPCs whose head now is the baked FaceGen head (HeadBuild)
        // 0.5.72 (user 2026-12-11: an edited spawned dragon not in Modified): actors made while playing (reference + base FF,
        // no own look file possible) edited + Done in this game run - Modified until the game closes (nothing saved)
        std::mutex                     g_editedThisRunLock;
        std::unordered_set<RE::FormID> g_editedThisRun;
        bool                           g_bakedSession = false;   // 0.4.204: session NPC may show her baked head (set at open)
        bool                           g_doneColoursChanged = false;  // 0.4.204: Done - SaveTints found a colour change
        std::vector<std::uint32_t> g_tintsAtOpen;     // the tint list's colours when the session opened (ARGB)
        // 0.4.246 (user 2026-11-28 23:27, Delphine Breton -> High Elf, Done, reopen, -> Breton: darker face): her record
        // colours on her plugin race + sex, as the game's NPC tint builder makes them (ARGB, list order). Empty = not
        // seen this session. Lets the baked-look rule see 'her original again' after an earlier Done on another race.
        std::vector<std::uint32_t> g_tintsOriginal;
        // 0.4.247 (user: make the guard stronger, item 2): the colours right after a race look kept as ORIGINAL
        // ("srmnpcOriginal" in its file, SaveSwitchPreset) was loaded back - same rounding as what she shows.
        std::vector<std::uint32_t> g_tintsTagged;
        std::int8_t g_spineAtOpen = -1;                // her graph bool bHeadTrackSpine before the session (-1 = unread)
        std::int8_t g_isNpcAtOpen = -1;                // her graph bool IsNPC before the session (-1 = unread)
        std::atomic<bool> g_playerResetHeld{ false };  // 0.4.40: a player DoReset3D was held back in the session
        std::atomic<RE::FormID> g_holdResetOf{ 0 };     // 0.4.106: Reset NPC - her 3D rebuilds held during the clean load
        std::atomic<bool> g_playerResetWeight{ false };  // ... and one of them asked for a weight update

        // 0.4.83: RaceMenu slider labels ErinRace renames (game settings) only while the PLAYER is Erin.
        struct RaceLabel
        {
            const char* setting;          // game setting the menu takes the label from
            const char* erinKey;          // ErinRace's translation key for it
            std::string vanilla;          // value at kDataLoaded (before any save: ErinRace renames on load / new game)
            std::string erin;             // ErinRace's label (translated)
            char*       before = nullptr;  // value the session replaced (put back at its end)
        };
        std::array<RaceLabel, 2> g_raceLabels{ { { "sRSMComplexion", "$Erin_sRSMComplexion" },
            { "sRSMFacialHairPresets", "$Erin_sRSMFacialHair" } } };

        // The race comes from ErinRace.esm (ErinRace and its variants).
        bool IsErinRace(const RE::TESRace* a_race)
        {
            const auto file = a_race ? a_race->GetFile(0) : nullptr;
            return file && _stricmp(file->GetFilename().data(), "ErinRace.esm") == 0;
        }

        // kDataLoaded: the labels' own values and ErinRace's ones.
        void KeepRaceLabels()
        {
            auto gs = RE::GameSettingCollection::GetSingleton();
            for (auto& l : g_raceLabels) {
                if (auto s = gs ? gs->GetSetting(l.setting) : nullptr; s && s->GetString()) {
                    l.vanilla = s->GetString();
                }
                if (!SKSE::Translation::Translate(l.erinKey, l.erin) || l.erin.empty()) {
                    l.erin = l.erinKey;  // the panel translates "$" keys itself
                }
            }
        }

        // Session start: when only one of her and the player is Erin, the labels follow HER race (ErinRace set them
        // from the player's race: "SkinTexture" / "Eyelash" on a UBE NPC, "Complexion" / "Facial Hair" on an Erin one).
        void SetRaceLabels(RE::Actor* a_npc)
        {
            auto       player = RE::PlayerCharacter::GetSingleton();
            const bool her = IsErinRace(a_npc ? a_npc->GetRace() : nullptr);
            if (!player || her == IsErinRace(player->GetRace())) {
                return;
            }
            auto gs = RE::GameSettingCollection::GetSingleton();
            for (auto& l : g_raceLabels) {
                auto        s = gs ? gs->GetSetting(l.setting) : nullptr;
                const auto& want = her ? l.erin : l.vanilla;
                if (!s || want.empty() || l.before) {
                    continue;
                }
                l.before = s->data.s;
                s->data.s = const_cast<char*>(want.c_str());
                logger::info("RealMenu: label {} = '{}' for its race (was '{}')", l.setting, want, l.before ? l.before : "");
            }
        }

        // Session end: the labels the session replaced back.
        void RestoreRaceLabels()
        {
            auto gs = RE::GameSettingCollection::GetSingleton();
            for (auto& l : g_raceLabels) {
                if (auto s = gs ? gs->GetSetting(l.setting) : nullptr; s && l.before) {
                    s->data.s = l.before;
                }
                l.before = nullptr;
            }
        }

        // 0.4.169: game addresses called or read directly (no byte check before use) - all must exist in this build.
        constexpr std::uintptr_t kNeeded[] = { kPlayerGlobal, kBuildNpcTints, kUpdatePlayerTints, kTintListOf, kApplyMasks, kNewSourceTexture,
            kNewTintTarget, kTintRenderer, kTintWidth, kTintHeight, kFaceNodeUpdate, kFaceShaderSetup1, kFaceShaderSetup2 };

        // Hex string -> bytes.
        std::vector<std::uint8_t> Hex(std::string_view a_text)
        {
            std::vector<std::uint8_t> out;
            for (std::size_t i = 0; i + 1 < a_text.size(); i += 2) {
                out.push_back(static_cast<std::uint8_t>(std::stoul(std::string(a_text.substr(i, 2)), nullptr, 16)));
            }
            return out;
        }

        // 0.5.109: the patch that skips one slider's apply in LoadSliders: a jmp to where this build's `ja` at kApplyJump
        // leads, + nop (1.6.1170: e9 21010000 90 = jmp 0x959DF7; 1.5.97: e9 28010000 90). Was kApplySkipBytes.
        std::vector<std::uint8_t> ApplySkipBytes()
        {
            const auto   ja = Hex(Addr::Expect(kApplyJump, kApplyJumpBytes));  // 0f 87 rel32
            std::int32_t rel = 0;
            std::memcpy(&rel, ja.data() + 2, 4);
            rel += 1;  // the jmp is one byte shorter than the ja
            std::vector<std::uint8_t> out{ 0xE9, 0, 0, 0, 0, 0x90 };
            std::memcpy(out.data() + 1, &rel, 4);
            return out;
        }

        // 0.5.84 (Nexus report 2026-12-11: 'bytes differ at 953784', RealMenu off): sites that may be left unpatched when
        // another mod changed their code. 953784 = first player read of game 953780 (ID 52369), the FaceGen part preload
        // RaceMenu turns off by default (skee bDisableFaceGenCache: one C3 byte at +0); a 5-byte hook there covers our site.
        constexpr std::uint32_t kOptionalSites[] = { 0x953784 };
        constexpr std::uint32_t kOptionalSitesSE[] = { 0x8B2BE4, 0x8B174B };  // 0.5.109: 953784 + its inlined copy in SE ChangeSex
        constexpr std::uint32_t kOptionalSites17[] = { 0x96AB14 };            // 0.5.115: 953784 on 1.7.104

        // 0.5.109: a_rva (a row of Sites()) may be left unpatched.
        bool IsOptionalSite(std::uint32_t a_rva)
        {
            if (Addr::Is17()) {
                return std::ranges::find(kOptionalSites17, a_rva) != std::end(kOptionalSites17);
            }
            return Addr::IsSE() ? std::ranges::find(kOptionalSitesSE, a_rva) != std::end(kOptionalSitesSE) :
                                  std::ranges::find(kOptionalSites, a_rva) != std::end(kOptionalSites);
        }

        // 0.5.84: where a jump over a_addr (another mod's hook in game code) leads - " - a jump there leads to <dll>", or ""
        // if none is found. Looks back up to 15 bytes for E9 rel32 / FF 25 [rip+disp] covering a_addr, follows up to 3 jumps
        // (MinHook relays / SKSE trampolines sit in memory of no module) to a module other than the game. 0.5.85: also a
        // call patch (E8 rel32, SKSE write_call) - the game's own calls lead into the game and are passed over.
        std::string HookOwner(std::uintptr_t a_addr)
        {
            auto readable = [](std::uintptr_t a_at, std::size_t a_len) {
                MEMORY_BASIC_INFORMATION mbi{};
                if (!VirtualQuery(reinterpret_cast<const void*>(a_at), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
                    (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
                    return false;
                }
                return a_at + a_len <= reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
            };
            // one jump at a_at: its target (0 = none) and its length
            auto follow = [&](std::uintptr_t a_at, std::size_t& a_len) -> std::uintptr_t {
                if (!readable(a_at, 6)) {
                    return 0;
                }
                const auto*  b = reinterpret_cast<const std::uint8_t*>(a_at);
                std::int32_t rel = 0;
                if (b[0] == 0xE9 || b[0] == 0xE8) {  // jmp / call rel32
                    std::memcpy(&rel, b + 1, 4);
                    a_len = 5;
                    return a_at + 5 + static_cast<std::intptr_t>(rel);
                }
                if (b[0] == 0xFF && b[1] == 0x25) {
                    std::memcpy(&rel, b + 2, 4);
                    const auto slot = a_at + 6 + static_cast<std::intptr_t>(rel);
                    if (!readable(slot, 8)) {
                        return 0;
                    }
                    std::uintptr_t to = 0;
                    std::memcpy(&to, reinterpret_cast<const void*>(slot), 8);
                    a_len = rel == 0 ? 14 : 6;
                    return to;
                }
                return 0;
            };
            const auto game = GetModuleHandleW(nullptr);
            for (std::uintptr_t back = 0; back < 16 && back <= a_addr; ++back) {
                std::size_t len = 0;
                auto        to = follow(a_addr - back, len);
                if (!to || a_addr - back + len <= a_addr) {
                    continue;  // no jump here, or it ends before our site
                }
                for (int hop = 0; hop < 4 && to; ++hop) {
                    HMODULE module = nullptr;
                    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(to), &module) && module) {
                        if (module == game) {
                            break;  // the game's own code - not a hook
                        }
                        wchar_t file[MAX_PATH]{};
                        if (GetModuleFileNameW(module, file, MAX_PATH)) {
                            return " - a jump / call there leads to " + PathText(std::filesystem::path(file).filename());
                        }
                        return " - a jump / call there leads to another module";
                    }
                    std::size_t next = 0;
                    to = follow(to, next);  // a relay / trampoline: its own jump on
                }
            }
            return {};
        }

        // Once: game version, every site's bytes and that it loads the player global, slots reachable. False = the
        // prototype refuses to run (nothing written).
        bool Check()
        {
            if (g_checked) {
                return g_ok;
            }
            g_checked = true;
            const auto version = REL::Module::get().version();
            if (!Addr::Supported()) {  // 0.4.169: any 1.6 build the Address Library maps (was 1.6.1170 only)
                logger::error("RealMenu: game {} - not supported (see the Addr line above)", version.string("."sv));
                return false;
            }
            for (const auto rva : kNeeded) {  // 0.4.169: addresses called / read directly must exist in this build
                if (!Addr::Mapped(rva)) {
                    logger::error("RealMenu: game {} - game address {:X} (1.6.1170) has no address in this build (Address Library / SE table) - not patching",
                        version.string("."sv), rva);
                    return false;
                }
            }
            if (!g_slots) {
                logger::error("RealMenu: no pointer slots (trampoline)");
                return false;
            }
            for (const auto& s : Sites()) {
                const auto addr = SiteAddr(s);
                const auto want = Hex(s.bytes);
                // 0.4.169: the instruction bytes before the displacement (the displacement itself differs per build;
                // that it reaches the player global is checked next)
                if (want.size() != s.size || std::memcmp(reinterpret_cast<const void*>(addr), want.data(), s.dispOffset) != 0) {
                    const auto who = HookOwner(addr);  // 0.5.84: name the mod in the log
                    if (IsOptionalSite(s.rva)) {
                        logger::warn("RealMenu: game code at {:X} was changed by another mod{} - this one player read (the face part preload "
                                     "RaceMenu turns off by default) is left as it is",
                            s.rva, who);
                        g_original.push_back(0);
                        g_skipSite.push_back(true);
                        continue;
                    }
                    logger::error("RealMenu: bytes differ at {:X}{} - not patching", s.rva, who);
                    return false;
                }
                std::int32_t disp = 0;
                std::memcpy(&disp, reinterpret_cast<const void*>(addr + s.dispOffset), 4);
                if (addr + s.size + static_cast<std::intptr_t>(disp) != Addr::Game(kPlayerGlobal)) {
                    logger::error("RealMenu: site {:X} does not read the player global - not patching", s.rva);
                    return false;
                }
                const auto reach = static_cast<std::intptr_t>(reinterpret_cast<std::uintptr_t>(g_slots + 1)) - static_cast<std::intptr_t>(addr + s.size);
                if (reach < INT32_MIN || reach > INT32_MAX) {
                    logger::error("RealMenu: pointer slots out of reach of site {:X}", s.rva);
                    return false;
                }
                g_original.push_back(disp);
                g_skipSite.push_back(false);
            }
            g_ok = true;
            logger::info("RealMenu: {} player reads checked", Sites().size());
            return true;
        }

        // Points every site at its slot (a_on) or back at the player global.
        void PatchSites(bool a_on)
        {
            const auto sites = Sites();
            for (std::size_t i = 0; i < sites.size(); ++i) {
                if (g_skipSite[i]) {
                    continue;  // 0.5.84: changed by another mod, left as it is
                }
                const auto&  s = sites[i];
                const auto   addr = SiteAddr(s);
                std::int32_t disp = g_original[i];
                if (a_on) {
                    const auto slot = reinterpret_cast<std::uintptr_t>(&g_slots[s.shadow ? 1 : 0]);
                    disp = static_cast<std::int32_t>(static_cast<std::intptr_t>(slot) - static_cast<std::intptr_t>(addr + s.size));
                }
                REL::safe_write(addr + s.dispOffset, &disp, sizeof(disp));
            }
        }

        // Main thread: every 8-byte value in the writable data of kRefModules that holds the player global's address
        // (skee's SKSE g_thePlayer, FLICK's CommonLib player singleton) is pointed at the NPC slot and remembered.
        // Run again while the menu is open: a lazily set singleton only gets its value on first use. Returns how many
        // were added.
        std::size_t RedirectRefs()
        {
            const auto  target = Addr::Game(kPlayerGlobal);
            const auto  value = reinterpret_cast<std::uintptr_t>(&g_slots[0]);
            std::size_t added = 0;
            for (auto name : kRefModules) {
                auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(name));
                if (!module) {
                    continue;
                }
                auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
                auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(module + dos->e_lfanew);
                auto section = IMAGE_FIRST_SECTION(nt);
                for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
                    if (!(section->Characteristics & IMAGE_SCN_MEM_WRITE)) {
                        continue;  // such variables live in writable data
                    }
                    auto begin = module + section->VirtualAddress;
                    auto end = begin + section->Misc.VirtualSize;
                    for (auto p = (begin + 7) & ~std::uintptr_t(7); p + 8 <= end; p += 8) {
                        auto ref = reinterpret_cast<std::uintptr_t*>(p);
                        if (*ref == target) {
                            *ref = value;
                            g_refs.push_back(ref);
                            ++added;
                        }
                    }
                }
            }
            return added;
        }

        // Every redirected variable back at the player global (if it still points at our slot).
        void RestoreRefs()
        {
            const auto target = Addr::Game(kPlayerGlobal);
            const auto value = reinterpret_cast<std::uintptr_t>(&g_slots[0]);
            for (auto ref : g_refs) {
                if (*ref == value) {
                    *ref = target;
                }
            }
            g_refs.clear();
        }

        // Once: skee64.dll's code at every Skee::Get().patches row is what the table expects (else none is patched).
        bool CheckSkeeCode()
        {
            if (g_skeeCode >= 0) {
                return g_skeeCode == 1;
            }
            g_skeeCode = 0;
            auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
            if (!module) {
                logger::warn("RealMenu: skee64.dll not loaded");
                return false;
            }
            for (const auto& p : Skee::Get().patches) {
                const auto want = Hex(p.bytes);
                if (std::memcmp(reinterpret_cast<const void*>(module + p.rva), want.data(), want.size()) != 0) {
                    logger::warn("RealMenu: skee64 code differs at +{:X} (not RaceMenu {}?) - skee keeps reading the player's race", p.rva,
                        Skee::Get().name);
                    return false;
                }
            }
            g_skeeCode = 1;
            return true;
        }

        // skee's player-only reads: patched for the NPC (a_raceDisp = offset of her race in Actor) or put back.
        void PatchSkeeCode(bool a_on, std::int32_t a_raceDisp = 0)
        {
            if (a_on == g_skeePatched || !CheckSkeeCode()) {
                return;
            }
            const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
            for (const auto& p : Skee::Get().patches) {
                const auto addr = module + p.rva;
                if (!a_on) {
                    const auto orig = Hex(p.bytes);
                    REL::safe_write(addr, orig.data(), orig.size());
                } else if (p.dispOffset) {
                    REL::safe_write(addr + p.dispOffset, &a_raceDisp, sizeof(a_raceDisp));
                } else {
                    const auto with = Hex(p.with);
                    REL::safe_write(addr, with.data(), with.size());
                }
            }
            g_skeePatched = a_on;
        }

        // Session: every quest script that extends RaceMenuBase (RaceMenu.psc, RaceMenuPlugin.psc, XPMSE's and other
        // body scale plugins), found once per session (0.4.33).
        std::vector<RE::BSTSmartPointer<RE::BSScript::Object>> g_rmScripts;

        // Main thread: the quest scripts that extend RaceMenuBase.
        std::vector<RE::BSTSmartPointer<RE::BSScript::Object>> FindRaceMenuScripts()
        {
            std::vector<RE::BSTSmartPointer<RE::BSScript::Object>> out;
            auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy) {
                return out;
            }
            std::vector<std::string> names;
            for (auto quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
                if (handle == policy->EmptyHandle()) {
                    continue;
                }
                RE::BSSpinLockGuard lock(vm->attachedScriptsLock);
                const auto          it = vm->attachedScripts.find(handle);
                if (it == vm->attachedScripts.end()) {
                    continue;
                }
                for (auto& script : it->second) {
                    auto object = script.get();
                    for (auto type = object ? object->type.get() : nullptr; type; type = type->GetParent()) {
                        if (type->GetName() && _stricmp(type->GetName(), "RaceMenuBase") == 0) {
                            out.emplace_back(object);
                            names.emplace_back(object->type->GetName());
                            break;
                        }
                    }
                }
            }
            std::string list;
            for (const auto& n : names) {
                list += (list.empty() ? "" : ", ") + n;
            }
            logger::info("RealMenu: {} RaceMenu scripts get the session's target: {}", out.size(), list);
            return out;
        }

        // Main thread: _targetActor / _targetActorBase of every RaceMenuBase quest script = a_actor. RaceMenu.psc ignores
        // RSMDT_SendTargetActor and resets it to the player at open (paint, 0.4.25); its plugins (body scales) can get
        // the event late or not at all (0.4.33). Set before every RSM_ event the menu sends.
        void SetRaceMenuTarget(RE::Actor* a_actor)
        {
            auto base = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!base) {
                return;
            }
            if (g_rmScripts.empty()) {
                g_rmScripts = FindRaceMenuScripts();
            }
            int set = 0;
            auto player = RE::PlayerCharacter::GetSingleton();
            for (auto& object : g_rmScripts) {
                auto target = object ? object->GetProperty("_targetActor") : nullptr;
                auto targetBase = object ? object->GetProperty("_targetActorBase") : nullptr;
                if (target && targetBase) {
                    // 0.5.59: Hair Positioner's own script stays on the player (its sliders only show for "the player"; this
                    // plugin swaps its value store and points its DLL at the NPC - HairPos.cpp)
                    const bool keep = HairPos::KeepScriptOnPlayer(object.get());
                    RE::BSScript::PackValue(target, keep ? player : a_actor);
                    RE::BSScript::PackValue(targetBase, keep ? player->GetActorBase() : base);
                    ++set;
                }
            }
            static RE::Actor* last = nullptr;  // log changes only
            if (last != a_actor) {
                last = a_actor;
                logger::info("RealMenu: RaceMenu scripts' target = {:08X} ({} scripts)", a_actor->GetFormID(), set);
            }
        }

        RE::NiPointer<RE::Actor> SessionNpc();
        bool                     BakedHeadWanted(RE::TESNPC* a_npc);  // 0.4.204
        bool                     ShowsBakedLook();                   // 0.4.235
        bool                     RebuildHead(RE::Actor* a_npc);      // below
        void                     HookHeadBuild();                     // 0.4.204
        namespace VanillaRaceMorph
        {
            void Install();  // 0.4.245, below
        }
        void                     MarkBakedHead(RE::Actor* a_npc, const std::string& a_name);  // 0.4.204
        void                     ReadBakedHeadMark(const std::filesystem::path& a_jslot);      // 0.4.204
        void                     ApplyMakeup(bool a_color, const std::string& a_value, std::int32_t a_code);
        // One tintInfo entry of a preset the menu loaded (0.4.141: + its index in the saving actor's list).
        struct PresetTint
        {
            std::uint32_t color = 0;
            std::string   texture;
            int           index = -1;  // -1 = none
        };
        void                     ApplyPresetTints(const std::vector<PresetTint>& a_tints);
        bool                     SyncMappedFace(RE::TESNPC* a_npc);

        // 0.4.143 (Lina on Ciel after Erin -> Nord: plain Nord hair / brows in the menu, the Nord default parts saved): the
        // menu's race change leaves her NPC record with a race overlay (TESNPC +0x1E8, HasOverlays): the head build and
        // skee's save then use the race's overlay parts, not her own list. skee's full apply (LoadCharacterEx / Lazy
        // Followers) clears it (skee source: npc->overlayRace = NULL) - so do we, after a session preset load and at Done.
        void ClearRaceOverlay(RE::TESNPC* a_npc, std::string_view a_when)
        {
            if (!a_npc || !a_npc->originalRace) {
                return;
            }
            const bool had = a_npc->HasOverlays();
            logger::info("RealMenu: {} - its race overlay ({}, overlay parts {}) cleared: its own head parts are used", a_when,
                a_npc->originalRace->GetFormEditorID(), had ? "in use" : "not in use");
            a_npc->originalRace = nullptr;
        }
        void                     ApplySwitchTextures(const std::string& a_path);
        bool                     RestorePresetParts(const std::string& a_path);
        RE::BGSHeadPart*         PresetPart(const nlohmann::ordered_json& a_entry);

        // 0.4.137: the last preset the player loaded in her own RaceMenu (path + when), for PlayerPresetParts.
        std::mutex                            g_playerPresetLock;
        std::string                           g_playerPresetPath;
        std::chrono::steady_clock::time_point g_playerPresetAt;

        // After a slider reload in the player's own RaceMenu: a preset loaded up to 3 s before gets its head parts the
        // reload's ChangeHeadPart dropped (Erin: BDOr hair, lashes) put back (once).
        void PlayerPresetParts()
        {
            std::string path;
            {
                std::lock_guard lock(g_playerPresetLock);
                if (g_playerPresetPath.empty()) {
                    return;
                }
                if (std::chrono::steady_clock::now() - g_playerPresetAt < std::chrono::seconds(3)) {
                    path = g_playerPresetPath;
                }
                g_playerPresetPath.clear();
            }
            if (path.empty()) {
                return;
            }
            // 0.4.138 (crash on a switch to Erin): the reload runs on the UI thread while her 3D can be built on the main
            // thread - her head part list is only changed there, then her 3D is rebuilt to show it
            SKSE::GetTaskInterface()->AddTask([path]() {
                auto player = RE::PlayerCharacter::GetSingleton();
                if (!g_active && player && RestorePresetParts(path)) {
                    player->DoReset3D(true);  // like skee's reload
                    logger::info("RealMenu: the player's 3D rebuilt for the preset parts put back");
                }
            });
        }
        void                     SyncFaceLater();
        void                     ColoursSoon(bool a_tint, bool a_body, bool a_hair);
        void                     SkinLogSoon(std::string a_moment);
        void                     FacePaintFollowSoon();  // 0.4.225
        void                     PartTexturesFollow(RE::Actor* a_npc);  // 0.4.238
        bool                     BakedShownNow(RE::TESNPC* a_base);     // 0.5.23, below
        std::filesystem::path    PresetJslot(const std::string& a_name);  // below
        void                     BakedTexturesSnapshot(RE::Actor* a_npc);  // 0.5.29, below
        nlohmann::ordered_json   BakedTexturesJson();                      // 0.5.29, below
        void                     BakedTexturesLoad(const nlohmann::ordered_json& a_look, RE::TESNPC* a_base);  // 0.5.29
        void                     BakedTexturesForget();                    // 0.5.29
        void                     BakedTexturesFaceDropped();               // 0.5.29
        void                     PartTexturesLater(RE::ActorHandle a_npc, int a_ms);  // 0.4.238
        void                     PartTexturesAfterHeadBuild(RE::TESNPC* a_npc);        // 0.4.239
        void                     HoldDoneTint(RE::Actor* a_npc);                       // 0.4.256
        void                     KeepDoneTint(RE::Actor* a_actor, std::string_view a_why);  // 0.4.256
        void                     ReleaseDoneTint(std::string_view a_why);              // 0.4.256
        void                     KeepDoneTintAfterHeadBuild(RE::TESNPC* a_npc);        // 0.4.256
        std::string              OwnPresetName(RE::Actor* a_npc);  // below
        bool                     UsedThisRun(const std::string& a_name);  // 0.5.21, below
        bool                     RenderOwnTint();                         // 0.5.22, below
        std::string              Lower(std::string a_text);               // 0.5.23, below
        std::string              OwnStem(const std::string& a_name);  // below
        std::vector<SkinTrace::Tint> SessionTintInfo();

        // An NPC's own hair colour form (one per NPC, made once, reused) - never RaceMenu's 0x801 form, which is the
        // player's custom hair colour. Null if none could be made. 0.4.280: shared with PutLookHairColor.
        RE::BGSColorForm* NpcHairForm(RE::TESNPC* a_npc)
        {
            static std::map<RE::TESNPC*, RE::BGSColorForm*> forms;
            auto& form = forms[a_npc];
            if (!form) {
                auto factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::BGSColorForm>();
                form = factory ? factory->Create() : nullptr;
                if (form) {
                    logger::info("RealMenu: own hair colour form {:08X} made for {:08X}", form->GetFormID(), a_npc ? a_npc->GetFormID() : 0);
                }
            }
            return form;
        }

        // Main thread: Hair Color picker on her (0.4.37). Her hair colour becomes a colour form of ours (NpcHairForm).
        // Kept on close by SaveHairColor.
        void ApplyHairColor(const std::string& a_value)
        {
            auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            auto base = npc ? npc->GetActorBase() : nullptr;
            if (!base || !base->headRelatedData) {
                logger::info("RealMenu: Hair Color picker - it has no head data, ignored");
                return;
            }
            std::int64_t value = 0;
            try {
                value = std::stoll(a_value);
            } catch (...) {
                return;
            }
            auto form = NpcHairForm(base);
            if (!form) {
                logger::warn("RealMenu: Hair Color picker - no colour form made");
                return;
            }
            const auto c = static_cast<std::uint32_t>(value);
            form->color.red = static_cast<std::uint8_t>(c >> 16);
            form->color.green = static_cast<std::uint8_t>(c >> 8);
            form->color.blue = static_cast<std::uint8_t>(c);
            form->color.alpha = 0;
            base->headRelatedData->hairColor = form;
            ColoursSoon(false, false, true);  // 0.4.71: once per frame (was npc->UpdateHairColor() per event)
        }


        // 0.4.208 (user 2026-11-27: Erin hair / horn / circlet positioner sliders on an NPC): ErinRace's head part
        // position natives (SetHeadPartPositionEx / RotationEx / ScaleEx, GetHeadPart*, UpdateHeadPartPosition - no
        // actor argument) take the player from MuErinRace.dll's own PlayerCharacter::GetSingleton (+0x2C9760, 1.4.28).
        // That getter is hooked: called from those natives (+0x218830 .. +0x219990, Ghidra 2026-11-27, nothing else in
        // that range calls it) during a session, it returns the session NPC. Erin keeps the positions per actor
        // (HeadPartManager::SetHeadPartPosition(Actor*, ...), saved in its co-save).
        namespace ErinPositioner
        {
            constexpr std::uintptr_t kGetPlayer = 0x2C9760;
            constexpr const char*    kGetPlayerBytes = "4053" "4883EC20" "8B0D58E02100";
            constexpr std::uintptr_t kNativesBegin = 0x218830;  // SetHeadPartPositionEx
            constexpr const char*    kNativesBeginBytes = "4053" "4883EC60" "0F29742450";
            constexpr std::uintptr_t kNativesEnd = 0x219990;    // first function after UpdateHeadPartPosition

            std::uintptr_t g_base = 0;
            void* (*g_original)() = nullptr;
            bool           g_on = false;
            void           InstallGlow();  // 0.4.210

            // 0.4.211 (user video 14-10-39: Glow Strength slider 0 again on reopening Ciel): ErinRace's GetGlowStrength
            // native (+0x21A630 .. +0x21A7CD) ignores its actor argument and reads the PLAYER's glow (it calls the getter
            // below). Hooked: the actor it was asked about is kept for its call, the getter returns it there.
            constexpr std::uintptr_t kGetGlowStrength = 0x21A630;
            constexpr const char*    kGetGlowStrengthBytes = "4057" "4156" "4157" "4883EC40" "33FF";
            constexpr std::uintptr_t kGetGlowStrengthEnd = 0x21A7CD;
            thread_local RE::Actor*  t_glowActor = nullptr;
            float (*g_getGlowStrength)(void*, RE::Actor*, std::uint32_t, std::uint32_t) = nullptr;

            // Hooked GetGlowStrength(tag, actor, hpSlot, extraSlot).
            float GetGlowStrengthThunk(void* a_tag, RE::Actor* a_actor, std::uint32_t a_hp, std::uint32_t a_extra)
            {
                t_glowActor = a_actor;
                const float result = g_getGlowStrength(a_tag, a_actor, a_hp, a_extra);
                t_glowActor = nullptr;
                return result;
            }

            // Hooked getter: the session NPC for the position natives, the asked actor in GetGlowStrength, else the player.
            void* Thunk()
            {
                const auto ret = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
                if (t_glowActor && ret >= g_base + kGetGlowStrength && ret < g_base + kGetGlowStrengthEnd) {
                    return t_glowActor;
                }
                if (ret >= g_base + kNativesBegin && ret < g_base + kNativesEnd) {
                    if (auto npc = RealMenu::SessionActor()) {
                        return npc.get();  // the session holds its own reference
                    }
                }
                return g_original();
            }

            // Hooks the getter when MuErinRace.dll is the build the addresses are from (bytes checked).
            void Install()
            {
                const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"MuErinRace.dll"));
                if (!module) {
                    return;
                }
                const auto same = [module](std::uintptr_t a_rva, std::string_view a_hex) {
                    for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
                        const auto b = static_cast<std::uint8_t>(std::stoul(std::string(a_hex.substr(i, 2)), nullptr, 16));
                        if (*reinterpret_cast<const std::uint8_t*>(module + a_rva + i / 2) != b) {
                            return false;
                        }
                    }
                    return true;
                };
                const auto init = MH_Initialize();
                if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) || !same(kGetPlayer, kGetPlayerBytes) ||
                    !same(kNativesBegin, kNativesBeginBytes)) {
                    logger::warn("RealMenu: MuErinRace.dll is not ErinRace 1.4.28's - Erin hair / horn / circlet positioner sliders stay player-only");
                    return;
                }
                g_base = module;
                auto target = reinterpret_cast<void*>(module + kGetPlayer);
                if (MH_CreateHook(target, reinterpret_cast<void*>(&Thunk), reinterpret_cast<void**>(&g_original)) != MH_OK ||
                    MH_EnableHook(target) != MH_OK) {
                    logger::warn("RealMenu: Erin's player lookup could not be hooked - Erin positioner sliders stay player-only");
                    return;
                }
                g_on = true;
                logger::info("RealMenu: Erin's head part positioner natives hooked - its hair / horn / circlet sliders edit the session NPC");
                InstallGlow();
                // 0.4.211: GetGlowStrength reads the actor it is asked about
                auto glowGet = reinterpret_cast<void*>(module + kGetGlowStrength);
                if (!same(kGetGlowStrength, kGetGlowStrengthBytes) ||
                    MH_CreateHook(glowGet, reinterpret_cast<void*>(&GetGlowStrengthThunk), reinterpret_cast<void**>(&g_getGlowStrength)) != MH_OK ||
                    MH_EnableHook(glowGet) != MH_OK) {
                    logger::warn("RealMenu: Erin's GetGlowStrength not hooked - an NPC's Glow Strength slider shows the player's value");
                } else {
                    logger::info("RealMenu: Erin's GetGlowStrength hooked - it reads the actor it is asked about (Erin read the player's)");
                }
            }
        }

        // 0.4.210 (user video 13-42-15: Glow Eyes on Ciel still not shown in the menu): Erin's
        // GlowHeadPart::ApplyGlowHeadPartOverlay (+0x282BA0, 1.4.28) gives the glow full alpha only for the PLAYER while
        // RaceMenu is open; any other actor's alpha follows the light around her (+0x40 = luminance, measured every update
        // just before this call) - 0 in RaceMenu's bright light. For the session NPC the luminance is set to "dark"
        // before the call, so her glow shows like the player's. Its record: +0x00 form ID, +0x38 actor.
        namespace ErinGlow
        {
            constexpr std::uintptr_t kApplyGlow = 0x282BA0;
            constexpr const char*    kApplyGlowBytes = "488BC4" "48895810" "48897018" "48897820";

            void (*g_original)(std::byte*) = nullptr;

            // Hooked ApplyGlowHeadPartOverlay(glow record).
            void Thunk(std::byte* a_glow)
            {
                if (a_glow) {
                    if (auto npc = RealMenu::SessionActor(); npc && *reinterpret_cast<RE::Actor**>(a_glow + 0x38) == npc.get()) {
                        *reinterpret_cast<float*>(a_glow + 0x40) = -1.0e9f;  // below any "dark" threshold -> alpha 1
                    }
                }
                g_original(a_glow);
            }
        }

        // Hooks Erin's glow alpha (bytes checked; ErinPositioner::Install already checked the module build).
        void ErinPositioner::InstallGlow()
        {
            const auto target = reinterpret_cast<void*>(g_base + ErinGlow::kApplyGlow);
            std::string_view hex = ErinGlow::kApplyGlowBytes;
            for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
                if (reinterpret_cast<const std::uint8_t*>(target)[i / 2] != std::stoul(std::string(hex.substr(i, 2)), nullptr, 16)) {
                    logger::warn("RealMenu: Erin's glow overlay code differs - Glow Eyes on an NPC shows only in the dark");
                    return;
                }
            }
            if (MH_CreateHook(target, reinterpret_cast<void*>(&ErinGlow::Thunk), reinterpret_cast<void**>(&ErinGlow::g_original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RealMenu: Erin's glow overlay could not be hooked - Glow Eyes on an NPC shows only in the dark");
                return;
            }
            logger::info("RealMenu: Erin's glow overlay hooked - the session NPC's Glow Eyes show in RaceMenu like the player's");
        }

        // Script slider callbacks whose script edits the player whatever the target (Erin hair / horn / circlet, glow
        // eyes). 0.4.147: moved here from Panel.cpp (cosmetic panel removed). 0.4.208: the positioners only when
        // ErinPositioner is off; Glow Eyes is applied to the NPC by ModEventFilter (dropped here only if that failed).
        constexpr std::array<std::string_view, 4> kPlayerOnlySliders{ "ChangeErinHair", "ChangeErinHorn", "ChangeErinCirclet", "ChangeGlowEyes" };

        // a_callback is one of kPlayerOnlySliders (still player-only in this game).
        bool PlayerOnlyScriptSlider(std::string_view a_callback)
        {
            if (ErinPositioner::g_on && !a_callback.starts_with("ChangeGlowEyes")) {
                return false;
            }
            return std::ranges::any_of(kPlayerOnlySliders, [&](std::string_view a_p) { return a_callback.starts_with(a_p); });
        }

        // 0.4.209 (user video 12-57-48: Glow Strength slider back to 2 / Glow Eyes back after a reopen): Erin's glow
        // script shows its own properties GlowEyesIndex / GlowEyesStrength as the slider values (the strength never
        // read from the actor) - set to a_actor's glow (ErinRace getters; the NPC at session open, the player at its
        // end). a_index / a_strength >= 0: those values instead (a slider change). Main / VM thread.
        void GlowSliderValues(RE::Actor* a_actor, int a_index = -1, double a_strength = -1.0)
        {
            if (g_rmScripts.empty()) {
                g_rmScripts = FindRaceMenuScripts();
            }
            RE::BSTSmartPointer<RE::BSScript::Object> glow;
            for (auto& object : g_rmScripts) {
                if (object && object->type && object->type->GetName() && _stricmp(object->type->GetName(), "RaceMenuErinGlowHeadPart") == 0) {
                    glow = object;
                    break;
                }
            }
            if (!glow || !a_actor) {
                return;
            }
            const auto set = [glow](const char* a_property, auto a_value) {
                if (auto p = glow->GetProperty(a_property)) {
                    RE::BSScript::PackValue(p, a_value);
                }
            };
            if (a_index >= 0) {
                set("GlowEyesIndex", static_cast<std::int32_t>(a_index));
            }
            if (a_strength >= 0.0) {
                set("GlowEyesStrength", static_cast<float>(a_strength));
            }
            if (a_index >= 0 || a_strength >= 0.0 || !Papyrus::HasFunction("ErinRace", "GetGlowStrength")) {
                return;
            }
            Papyrus::CallStatic("ErinRace", "GetCurrentGlowHeadPartIndex", [set](const Papyrus::Variable& a_v) {
                if (a_v.IsInt()) {
                    set("GlowEyesIndex", static_cast<std::int32_t>(a_v.GetSInt()));
                }
            }, a_actor, std::int32_t(2), std::int32_t(0));
            Papyrus::CallStatic("ErinRace", "GetGlowStrength", [set](const Papyrus::Variable& a_v) {
                if (a_v.IsFloat()) {
                    set("GlowEyesStrength", a_v.GetFloat());
                }
            }, a_actor, std::int32_t(2), std::int32_t(0));
        }

        // 0.4.208: Glow Eyes (RaceMenuErinGlowHeadPart.psc passes Game.GetPlayer(); ErinRace's natives take an actor)
        // set on the session NPC instead. True if the call was made. 0.4.209: the glow script's slider values follow
        // (0.4.210: no 3D rebuild any more - the glow was hidden by Erin's light-based alpha, see ErinGlow).
        bool GlowEyesOnNpc(const std::string& a_callback, double a_value)
        {
            auto npc = SessionNpc();
            if (!npc || (a_callback != "ChangeGlowEyes" && a_callback != "ChangeGlowEyesStrength")) {
                return false;
            }
            const bool index = a_callback == "ChangeGlowEyes";
            if (!Papyrus::HasFunction("ErinRace", index ? "SetGlowHeadPart" : "SetGlowStrength")) {
                return false;
            }
            const bool made = index ?
                                  Papyrus::CallStatic("ErinRace", "SetGlowHeadPart", {}, npc.get(), std::int32_t(2), std::int32_t(0),
                                      static_cast<std::int32_t>(std::lround(a_value))) :
                                  Papyrus::CallStatic("ErinRace", "SetGlowStrength", {}, npc.get(), std::int32_t(2), std::int32_t(0),
                                      static_cast<float>(a_value));
            static bool logged = false;
            if (made && !std::exchange(logged, true)) {
                logger::info("RealMenu: {} {} on the session NPC (Erin's script would set it on the player)", a_callback, a_value);
            }
            if (made) {
                SKSE::GetTaskInterface()->AddTask([index, a_value]() {
                    if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                        GlowSliderValues(npc.get(), index ? static_cast<int>(std::lround(a_value)) : -1, index ? -1.0 : a_value);
                    }
                });
            }
            return made;
        }

        // Stands in for skse.SendModEvent in RaceSexMenu's movie during a session (UI thread). Drops what RaceMenu's
        // scripts can only do to the player: colour picker events (RaceMenu.psc -> Game.SetTintMaskColor /
        // SetTintMaskTexturePath, the player's hair colour) and player-only script sliders (kPlayerOnlySliders).
        class ModEventFilter : public RE::GFxFunctionHandler
        {
        public:
            // skse.SendModEvent(eventName, strArg, numArg [, form]).
            void Call(Params& a_params) override
            {
                const std::string event = a_params.argCount >= 1 && a_params.args[0].IsString() ? a_params.args[0].GetString() : "";
                std::string       what;
                if (event.starts_with("RSM_") && event.find("Change") != std::string::npos) {
                    RaceSwitch::NoteUndoEdit(event);  // 0.4.191: script sliders, makeup, paints, hair colour (player + NPC)
                }
                if (g_active) {
                    if (event.starts_with("RSM_") && event.find("Change") != std::string::npos) {
                        NoteEdit(event);  // 0.4.102: slider / paint / makeup / hair colour change
                    }
                    if ((event == "RSM_TintColorChange" || event == "RSM_TintTextureChange") && a_params.argCount >= 3 &&
                        a_params.args[1].IsString() && a_params.args[2].IsNumber()) {
                        // Makeup tab (0.4.30): applied to her tint list here, not by RaceMenu.psc (player only).
                        const bool        isColor = event == "RSM_TintColorChange";
                        const std::string value = a_params.args[1].GetString();
                        const auto        code = static_cast<std::int32_t>(a_params.args[2].GetNumber());
                        SKSE::GetTaskInterface()->AddTask([isColor, value, code]() { ApplyMakeup(isColor, value, code); });
                        return;
                    }
                    if (event == "RSM_HairColorChange" && a_params.argCount >= 2 && a_params.args[1].IsString()) {
                        // Hair Color picker (0.4.37): her hair, not the player's (RaceMenu.psc).
                        const std::string value = a_params.args[1].GetString();
                        SKSE::GetTaskInterface()->AddTask([value]() { ApplyHairColor(value); });
                        return;
                    }
                    if (event == "RSM_SliderChange" && a_params.argCount >= 3 && a_params.args[1].IsString() &&
                        a_params.args[2].IsNumber() && GlowEyesOnNpc(a_params.args[1].GetString(), a_params.args[2].GetNumber())) {
                        return;  // 0.4.208: not to Erin's script (it sets the player's)
                    }
                    if (event == "RSM_HairColorChange" || event == "RSM_TintColorChange" || event == "RSM_TintTextureChange") {
                        what = event;
                    } else if (event == "RSM_SliderChange" && a_params.argCount >= 2 && a_params.args[1].IsString() &&
                               PlayerOnlyScriptSlider(a_params.args[1].GetString())) {
                        what = a_params.args[1].GetString();
                    }
                }
                if (!what.empty()) {
                    static std::set<std::string> logged;  // each logged once per game
                    if (logged.insert(what).second) {
                        logger::info("RealMenu: {} dropped (its script only edits the player)", what);
                        RE::DebugNotification("ShowRaceMenu NPC: this only works on the player for now - ignored");
                    }
                    return;
                }
                if (g_active && event.starts_with("RSM_Overlay")) {
                    SkinLogSoon("1 s after a paint edit (" + event + ")");  // 0.4.85
                }
                if (g_active && event.starts_with("RSM_")) {
                    // Queued before the event (same task queue): RaceMenu.psc handles it with her as the target.
                    SKSE::GetTaskInterface()->AddTask([]() {
                        if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                            SetRaceMenuTarget(npc.get());
                        }
                    });
                }
                RE::GFxValue skse;
                if (a_params.movie && a_params.movie->GetVariable(&skse, "_global.skse") && skse.IsObject()) {
                    skse.Invoke(kOriginalModEvent, a_params.retVal, a_params.args, a_params.argCount);
                }
            }
        };

        // 0.4.177 (user 2026-11-23): a Yes / No box before a Presets-tab Save Preset / Load Preset (player + NPC). The swf
        // calls CharGen.LoadPreset / SavePreset right after its file dialog and needs the answer at once, so the first
        // call returns "failed" (the swf shows its failed text a moment) and asks; Yes runs the real call again the way
        // the swf does (LoadPreset + 'loadedPreset' event / SavePreset + 'savedPreset' event), No puts "not loaded /
        // saved" in the status line. This plugin's own loads (SRMNPC_* files: race / sex looks, Reset Look, Leave) are
        // not asked.
        bool g_presetPass = false;  // UI thread: the confirmed call goes through

        // Yes / No message box callback (the game's MessageBoxMenu); a_yes runs on Yes, a_no on anything else.
        class ConfirmCallback : public RE::IMessageBoxCallback
        {
        public:
            ConfirmCallback(std::function<void()> a_yes, std::function<void()> a_no) :
                yes(std::move(a_yes)), no(std::move(a_no))
            {}

            // a_msg = the button's index (0 = the first button, "Yes"); 0.4.178: 0.4.177 took index - 4 (a snippet's
            // offset) and every Yes came out as No (log 2026-11-25 19:58). Both forms accepted, raw value logged.
            void Run(Message a_msg) override
            {
                const auto raw = static_cast<std::int32_t>(a_msg);
                const auto button = raw >= 4 ? raw - 4 : raw;
                logger::info("RealMenu: confirm box answered - button {} (raw {})", button, raw);
                if (button == 0) {
                    yes();
                } else {
                    no();
                }
            }

            std::function<void()> yes;
            std::function<void()> no;
        };

        // Main thread: shows the box. False if the game's message box could not be made.
        bool AskYesNo(const std::string& a_text, std::function<void()> a_yes, std::function<void()> a_no)
        {
            auto factory = RE::MessageDataFactoryManager::GetSingleton();
            auto strings = RE::InterfaceStrings::GetSingleton();
            auto creator = factory && strings ? factory->GetCreator<RE::MessageBoxData>(strings->messageBoxData) : nullptr;
            auto box = creator ? creator->Create() : nullptr;
            if (!box) {
                return false;
            }
            box->bodyText = a_text.c_str();
            box->buttonText.push_back("Yes");
            box->buttonText.push_back("No");
            box->callback = RE::make_smart<ConfirmCallback>(std::move(a_yes), std::move(a_no));
            box->QueueMessage();
            return true;
        }

        void SessionTintsIntoPreset(const char* a_path);  // below (0.5.31)

        // The file name part of a preset path ("...\\Presets\\Lina.jslot" -> "Lina.jslot").
        std::string PresetFileName(const std::string& a_path)
        {
            const auto cut = a_path.find_last_of("\\/");
            return cut == std::string::npos ? a_path : a_path.substr(cut + 1);
        }

        // Who the Presets tab acts on now (for the box text).
        std::string PresetTargetName()
        {
            if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                return npc->GetDisplayFullName();
            }
            return "yourself";
        }

        // UI thread: RaceMenu's status line (RaceSexPanels.setStatusText(text, seconds)).
        void PresetStatus(const char* a_text)
        {
            auto         ui = RE::UI::GetSingleton();
            auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            RE::GFxValue panels;
            if (menu && menu->uiMovie && menu->uiMovie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") &&
                panels.IsObject()) {
                RE::GFxValue args[2];
                args[0] = a_text;
                args[1] = 3;
                panels.Invoke("setStatusText", nullptr, args, 2);
            }
        }

        // 0.4.196 (user 2026-11-26 video 14-17-02: "Failed to save preset to ..." while the Yes / No box is still open):
        // the swf gets "not done" at once while the box waits and shows its "$Failed to save / load / import ..." text.
        // While a box waits that text is held back (RaceSexPanels.setStatusText wrapped, other texts pass); answering the
        // box ends it, so after Yes a real failure still shows. A 60 s limit in case no answer comes.
        constexpr const char* kOriginalStatusText = "SRMNPC_RealSetStatusText";
        std::atomic<bool>     g_hideFailText{ false };
        std::atomic<int>      g_hideFailGen{ 0 };

        // Stands in for RaceSexPanels.setStatusText(text, seconds) while a Yes / No box waits.
        class StatusTextFilter : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                if (g_hideFailText.load() && a_params.argCount >= 1 && a_params.args[0].IsString() &&
                    std::string_view(a_params.args[0].GetString()).starts_with("$Failed to")) {
                    logger::info("RealMenu: RaceMenu's '{}...' text held back (the Yes / No box is still open)", a_params.args[0].GetString());
                    return;
                }
                if (a_params.thisPtr && a_params.thisPtr->IsObject()) {
                    a_params.thisPtr->Invoke(kOriginalStatusText, a_params.retVal, a_params.args, a_params.argCount);
                }
            }
        };

        // UI thread: RaceMenu's fail texts held back from now until the box is answered (setStatusText wrapped once per menu).
        void HideFailTextWhileAsking()
        {
            auto         ui = RE::UI::GetSingleton();
            auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            RE::GFxValue panels, original;
            if (!menu || !menu->uiMovie || !menu->uiMovie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") ||
                !panels.IsObject()) {
                return;
            }
            if (!panels.HasMember(kOriginalStatusText)) {
                if (!panels.GetMember("setStatusText", &original) || original.IsUndefined()) {
                    return;
                }
                RE::GFxValue fn;
                auto         handler = RE::make_gptr<StatusTextFilter>();
                menu->uiMovie->CreateFunction(&fn, handler.get());
                panels.SetMember(kOriginalStatusText, original);
                panels.SetMember("setStatusText", fn);
            }
            g_hideFailText = true;
            const int gen = ++g_hideFailGen;
            std::thread([gen]() {
                std::this_thread::sleep_for(std::chrono::seconds(60));
                if (gen == g_hideFailGen.load()) {
                    g_hideFailText = false;
                }
            }).detach();
        }

        // The box was answered (Yes / No / not shown): RaceMenu's texts show again.
        void ShowFailTextAgain()
        {
            ++g_hideFailGen;
            g_hideFailText = false;
        }

        // UI thread, after Yes: the swf's own load / save step again with the confirmed path (a_save: SavePreset).
        void RunConfirmedPreset(const std::string& a_path, bool a_json, bool a_save)
        {
            ShowFailTextAgain();  // 0.4.196
            auto         ui = RE::UI::GetSingleton();
            auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto         movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue charGen, panels, editor;
            if (!movie || !movie->GetVariable(&charGen, "_global.skse.plugins.CharGen") || !charGen.IsObject() ||
                !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("presetEditor", &editor) || !editor.IsObject()) {
                logger::warn("RealMenu: preset {} - RaceMenu is closed / its preset editor not found - not {}", a_path, a_save ? "saved" : "loaded");
                return;
            }
            const auto   file = PresetFileName(a_path);
            RE::GFxValue failed, event;
            movie->CreateObject(&event);
            event.SetMember("name", file.c_str());
            g_presetPass = true;
            if (a_save) {
                RE::GFxValue args[2];
                args[0] = a_path.c_str();
                args[1] = a_json;
                charGen.Invoke(kOriginalSavePreset, &failed, args, 2);
                if (!(failed.IsBool() && failed.GetBool()) && a_json) {
                    SessionTintsIntoPreset(a_path.c_str());  // 0.5.31
                }
                event.SetMember("type", "savedPreset");
            } else {
                RE::GFxValue data;
                movie->CreateObject(&data);
                RE::GFxValue args[3];
                args[0] = a_path.c_str();
                args[1] = data;
                args[2] = a_json;
                charGen.Invoke("LoadPreset", &failed, args, 3);  // LoadPresetFilter: her tints / parts as for any load
                event.SetMember("type", "loadedPreset");
                event.SetMember("data", data);
            }
            g_presetPass = false;
            const bool ok = !(failed.IsBool() && failed.GetBool());  // true = error (swf: success = !result)
            event.SetMember("success", ok);
            editor.Invoke("dispatchEvent", nullptr, &event, 1);
            if (a_save && ok) {  // the swf's own step after a save: the list shows the saved file's contents
                RE::GFxValue list, entries;
                if (editor.GetMember("itemList", &list) && list.IsObject() && list.GetMember("entryList", &entries) && entries.IsArray()) {
                    RE::GFxValue cut[2];
                    cut[0] = 0;
                    cut[1] = static_cast<double>(entries.GetArraySize());
                    entries.Invoke("splice", nullptr, cut, 2);
                    RE::GFxValue read[2];
                    read[0] = a_path.c_str();
                    read[1] = a_json;
                    editor.Invoke("readPreset", nullptr, read, 2);
                    list.Invoke("requestInvalidate");
                }
            }
            logger::info("RealMenu: preset {} {} after Yes: {}", file, a_save ? "saved" : "loaded", ok ? "ok" : "FAILED");
        }

        // UI thread, inside the swf's CharGen call: true = asked (the caller returns "failed" now). a_args[0] = path,
        // a_args[a_jsonArg] = isJson.
        bool AskBeforePreset(const RE::GFxValue* a_args, std::uint32_t a_count, std::uint32_t a_jsonArg, bool a_save)
        {
            // 0.4.180: off with the Logging page option
            if (g_presetPass || !Hotkey::GetOption(Hotkey::Option::kConfirmPresets) || !a_args || a_count <= a_jsonArg ||
                !a_args[0].IsString() || !a_args[a_jsonArg].IsBool()) {
                return false;
            }
            const std::string path = a_args[0].GetString();
            if (IsTempLookFile(path)) {  // 0.4.261: own looks are SRMNPC_ too now - only the temporary ones are skipped
                return false;  // this plugin's own files
            }
            const bool json = a_args[a_jsonArg].GetBool();
            const auto file = PresetFileName(path);
            const auto who = PresetTargetName();
            const auto text = a_save ? std::format("Save the look of {} as preset '{}'?\nA preset with that name is replaced.", who, file) :
                                       std::format("Load preset '{}' on {}?", file, who);
            SKSE::GetTaskInterface()->AddTask([text, path, json, a_save, file]() {
                const bool shown = AskYesNo(
                    text,
                    [path, json, a_save]() {
                        SKSE::GetTaskInterface()->AddUITask([path, json, a_save]() { RunConfirmedPreset(path, json, a_save); });
                    },
                    [a_save, file]() {
                        logger::info("RealMenu: preset {} - {} cancelled (No)", file, a_save ? "save" : "load");
                        SKSE::GetTaskInterface()->AddUITask([a_save]() {
                            ShowFailTextAgain();  // 0.4.196
                            PresetStatus(a_save ? "Preset not saved" : "Preset not loaded");
                        });
                    });
                if (!shown) {  // no box: do what was asked, as before 0.4.177
                    logger::warn("RealMenu: preset {} - the confirm box could not be shown: {} without asking", file, a_save ? "saved" : "loaded");
                    SKSE::GetTaskInterface()->AddUITask([path, json, a_save]() { RunConfirmedPreset(path, json, a_save); });
                }
            });
            logger::info("RealMenu: preset {} - asking before the {}", file, a_save ? "save" : "load");
            HideFailTextWhileAsking();  // 0.4.196: the swf's "Failed to ..." for the answer it gets now
            return true;
        }

        // 0.4.180 (user 2026-11-25): the same Yes / No box before the Sculpt tab's Export Head / Import Head (player +
        // NPC; off with the Logging page option). racesex_menu.swf VertexEditor: onExportFile -> CharGen.ExportHead(path)
        // writes the file (result unused); onImportFile -> _importData = CharGen.ImportHead(path), then on the file
        // dialog's close onImportDialogClosed opens the part matcher if _importData has entries (its Accept =
        // LoadImportedHead). Asked: ExportHead does nothing, ImportHead returns an empty list (the swf shows its
        // "Failed to import" text a moment). Yes: ExportHead with the path / ImportHead + the swf's own next step again.
        constexpr const char* kOriginalExportHead = "SRMNPC_RealExportHead";
        constexpr const char* kOriginalImportHead = "SRMNPC_RealImportHead";

        // UI thread, after Yes: the sculpt export / import step again (a_import: ImportHead + part matcher).
        void RunConfirmedSculpt(const std::string& a_path, bool a_import)
        {
            ShowFailTextAgain();  // 0.4.196
            auto         ui = RE::UI::GetSingleton();
            auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto         movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue charGen, panels, editor;
            if (!movie || !movie->GetVariable(&charGen, "_global.skse.plugins.CharGen") || !charGen.IsObject() ||
                !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("vertexEditor", &editor) || !editor.IsObject()) {
                logger::warn("RealMenu: sculpt {} - RaceMenu is closed / its sculpt editor not found - not {}", a_path, a_import ? "imported" : "exported");
                return;
            }
            const auto   file = PresetFileName(a_path);
            RE::GFxValue arg(a_path.c_str());
            if (!a_import) {
                charGen.Invoke(kOriginalExportHead, nullptr, &arg, 1);
                logger::info("RealMenu: sculpt {} exported after Yes", file);
                return;
            }
            RE::GFxValue data;
            charGen.Invoke(kOriginalImportHead, &data, &arg, 1);
            editor.SetMember("_importPath", arg);
            editor.SetMember("_importName", RE::GFxValue(file.c_str()));
            editor.SetMember("_importData", data);
            RE::GFxValue event;
            movie->CreateObject(&event);
            editor.Invoke("onImportDialogClosed", nullptr, &event, 1);  // the part matcher, as after the file dialog
            logger::info("RealMenu: sculpt {} imported after Yes ({} mesh(es) read) - the part matcher is open",
                file, data.IsArray() ? data.GetArraySize() : 0);
        }

        // UI thread, inside the swf's CharGen call: true = asked (the caller returns "nothing" now).
        bool AskBeforeSculpt(const RE::GFxValue* a_args, std::uint32_t a_count, bool a_import)
        {
            if (!Hotkey::GetOption(Hotkey::Option::kConfirmSculpt) || !a_args || a_count < 1 || !a_args[0].IsString()) {
                return false;
            }
            const std::string path = a_args[0].GetString();
            const auto        file = PresetFileName(path);
            const auto        who = PresetTargetName();
            const auto        text = a_import ? std::format("Import head '{}' onto {}?\n(the part matcher opens next)", file, who) :
                                                std::format("Export the head of {} as '{}'?\nA file with that name is replaced.", who, file);
            SKSE::GetTaskInterface()->AddTask([text, path, a_import, file]() {
                const bool shown = AskYesNo(
                    text,
                    [path, a_import]() {
                        SKSE::GetTaskInterface()->AddUITask([path, a_import]() { RunConfirmedSculpt(path, a_import); });
                    },
                    [a_import, file]() {
                        logger::info("RealMenu: sculpt {} - {} cancelled (No)", file, a_import ? "import" : "export");
                        SKSE::GetTaskInterface()->AddUITask([a_import]() {
                            ShowFailTextAgain();  // 0.4.196
                            PresetStatus(a_import ? "Head not imported" : "Head not exported");
                        });
                    });
                if (!shown) {  // no box: do what was asked
                    logger::warn("RealMenu: sculpt {} - the confirm box could not be shown: {} without asking", file, a_import ? "imported" : "exported");
                    SKSE::GetTaskInterface()->AddUITask([path, a_import]() { RunConfirmedSculpt(path, a_import); });
                }
            });
            logger::info("RealMenu: sculpt {} - asking before the {}", file, a_import ? "import" : "export");
            HideFailTextWhileAsking();  // 0.4.196
            return true;
        }

        // Stands in for skse.plugins.CharGen.ExportHead / ImportHead in RaceSexMenu's movie (0.4.180: asks first).
        class SculptFilter : public RE::GFxFunctionHandler
        {
        public:
            explicit SculptFilter(bool a_import) :
                isImport(a_import)
            {}

            // ExportHead(path) / ImportHead(path) -> array of meshes.
            void Call(Params& a_params) override
            {
                RE::GFxValue chargen;
                if (!a_params.movie || !a_params.movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
                    return;
                }
                // 0.5.23 (user 2026-12-09: 'Xina_Nord_UBE 2.0.nif.nif' + '.nif.dds'): skee's ExportHead always adds
                // ".nif" / ".dds" to the name - a name that already ends in ".nif" (typed, or a file clicked in the list)
                // loses that end first. Player and NPC.
                std::vector<RE::GFxValue> args(a_params.args, a_params.args + a_params.argCount);
                std::string               trimmed;
                if (!isImport && !args.empty() && args[0].IsString()) {
                    trimmed = args[0].GetString();
                    if (trimmed.size() > 4 && Lower(trimmed.substr(trimmed.size() - 4)) == ".nif") {
                        logger::info("RealMenu: sculpt export name '{}' ends in .nif - '.nif' taken off (skee adds .nif / .dds)", trimmed);
                        trimmed.resize(trimmed.size() - 4);
                        args[0] = RE::GFxValue(trimmed.c_str());
                    }
                }
                if (AskBeforeSculpt(args.data(), static_cast<std::uint32_t>(args.size()), isImport)) {
                    if (isImport && a_params.retVal) {
                        a_params.movie->CreateArray(a_params.retVal);  // empty: the swf opens no part matcher now
                    }
                    return;
                }
                chargen.Invoke(isImport ? kOriginalImportHead : kOriginalExportHead, a_params.retVal, args.data(),
                    static_cast<std::uint32_t>(args.size()));
            }

            bool isImport;
        };

        // UI thread: CharGen.<a_name> wrapped with SculptFilter (once per movie).
        void WrapSculpt(RE::GFxMovieView* a_movie, RE::GFxValue& a_chargen, const char* a_name, const char* a_kept, bool a_import)
        {
            RE::GFxValue original;
            if (a_chargen.HasMember(a_kept) || !a_chargen.GetMember(a_name, &original) || original.IsUndefined()) {
                return;
            }
            RE::GFxValue fn;
            auto         handler = RE::make_gptr<SculptFilter>(a_import);
            a_movie->CreateFunction(&fn, handler.get());
            a_chargen.SetMember(a_kept, original);
            a_chargen.SetMember(a_name, fn);
        }

        // Stands in for skse.plugins.CharGen.SavePreset in RaceSexMenu's movie (Presets tab Save Preset; 0.4.177: asks first).
        class SavePresetFilter : public RE::GFxFunctionHandler
        {
        public:
            // CharGen.SavePreset(path, isJson) -> true on error.
            void Call(Params& a_params) override
            {
                RE::GFxValue chargen;
                if (!a_params.movie || !a_params.movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
                    return;
                }
                if (AskBeforePreset(a_params.args, a_params.argCount, 1, true)) {
                    if (a_params.retVal) {
                        *a_params.retVal = true;
                    }
                    return;
                }
                chargen.Invoke(kOriginalSavePreset, a_params.retVal, a_params.args, a_params.argCount);
                const bool failed = !a_params.retVal || !a_params.retVal->IsBool() || a_params.retVal->GetBool();
                if (!failed && a_params.argCount >= 2 && a_params.args[0].IsString() && a_params.args[1].IsBool() && a_params.args[1].GetBool()) {
                    SessionTintsIntoPreset(a_params.args[0].GetString());  // 0.5.31
                }
            }
        };

        // Stands in for skse.plugins.CharGen.LoadPreset in RaceSexMenu's movie (Presets tab, UI thread). skee applies the
        // preset to her but its tints only to a player tint list (branch jumped in a session, 0.4.49): after the real
        // call the preset's tints (the object it filled: tints[] {color, index, texture}) go onto her tint list (0.4.58).
        class LoadPresetFilter : public RE::GFxFunctionHandler
        {
        public:
            // CharGen.LoadPreset(path, object, isJson) -> true on error.
            void Call(Params& a_params) override
            {
                RE::GFxValue chargen;
                if (!a_params.movie || !a_params.movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
                    return;
                }
                if (AskBeforePreset(a_params.args, a_params.argCount, 2, false)) {  // 0.4.177
                    if (a_params.retVal) {
                        *a_params.retVal = true;
                    }
                    return;
                }
                RaceSwitch::NoteUndoEdit("preset loaded");  // 0.4.194: before the load (her look before it is kept)
                if (a_params.argCount >= 1 && a_params.args[0].IsString()) {
                    RaceSwitch::BeforePresetLoad(a_params.args[0].GetString());  // 0.4.198: bones without keys after it
                }
                Probe::HeapCheck("before CharGen.LoadPreset");  // 0.5.28
                chargen.Invoke(kOriginalLoadPreset, a_params.retVal, a_params.args, a_params.argCount);
                Probe::HeapCheck("after CharGen.LoadPreset (skee)");
                const bool failed = !a_params.retVal || !a_params.retVal->IsBool() || a_params.retVal->GetBool();
                if (!g_active) {
                    // 0.4.136 (player's own RaceMenu, user 2026-11-19: Erin preset on the Erin player = bald): only the
                    // head parts are put back (her tints are skee's own). 0.4.137: not now (the hair is still there) but
                    // right after the menu's slider reload 0.5 s later, whose ChangeHeadPart drops it (PlayerPresetParts).
                    // 0.4.138: not RaceSwitch's own look loads (SRMNPC_Switch_*): MuErinRace puts her hair back there itself
                    if (!failed && a_params.argCount >= 3 && a_params.args[0].IsString() && a_params.args[2].IsBool() &&
                        a_params.args[2].GetBool() && std::string_view(a_params.args[0].GetString()).find("SRMNPC_Switch_") == std::string_view::npos) {
                        std::lock_guard lock(g_playerPresetLock);
                        g_playerPresetPath = a_params.args[0].GetString();
                        g_playerPresetAt = std::chrono::steady_clock::now();
                    }
                    return;
                }
                if (failed || a_params.argCount < 2 || !a_params.args[1].IsObject()) {
                    return;
                }
                RE::GFxValue tints;
                if (!a_params.args[1].GetMember("tints", &tints) || !tints.IsArray()) {
                    return;
                }
                std::vector<PresetTint> list;
                for (std::uint32_t i = 0; i < tints.GetArraySize(); ++i) {
                    RE::GFxValue tint, color, texture, index;
                    if (tints.GetElement(i, &tint) && tint.IsObject() && tint.GetMember("color", &color) && color.IsNumber() &&
                        tint.GetMember("texture", &texture) && texture.IsString()) {
                        PresetTint entry{ static_cast<std::uint32_t>(static_cast<std::int64_t>(color.GetNumber())), texture.GetString() };
                        if (tint.GetMember("index", &index) && index.IsNumber()) {
                            entry.index = static_cast<int>(index.GetNumber());
                        }
                        list.push_back(std::move(entry));
                    }
                }
                std::string path;  // 0.4.68: the preset's head parts skee skipped are put back (RestorePresetParts)
                if (a_params.args[0].IsString() && a_params.argCount >= 3 && a_params.args[2].IsBool() && a_params.args[2].GetBool()) {
                    path = a_params.args[0].GetString();
                }
                NoteEdit("preset loaded");  // 0.4.102
                SKSE::GetTaskInterface()->AddTask([list = std::move(list), path = std::move(path)]() {
                    Probe::HeapCheck("before ApplyPresetTints");  // 0.5.28
                    ApplyPresetTints(list);
                    Probe::HeapCheck("after ApplyPresetTints");
                    if (!path.empty()) {
                        ApplySwitchTextures(path);  // 0.4.127: after the colours (they match by the original texture)
                        Probe::HeapCheck("after ApplySwitchTextures");
                        RestorePresetParts(path);
                        Probe::HeapCheck("after RestorePresetParts");
                    }
                    // 0.4.142 (user: Lina's head shape not the same on Ciel): skee's head build copies her MAPPED preset's
                    // face morphs back onto her (UsePreprocessedHead, skee source) - the loaded preset's went at the
                    // rebuild 0.5 s later and Done saved her old ones. Her new face morphs / parts / weight go into it.
                    g_presetLoaded = true;
                    if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                        ClearRaceOverlay(npc->GetActorBase(), "preset loaded");  // 0.4.143: before skee's rebuild 0.5 s later
                        if (!SyncMappedFace(npc->GetActorBase())) {
                            // 0.4.177 diagnostic (user: Face Part / brows not the preset's on a default NPC): with no skee
                            // preset her rebuild uses her pre-baked FaceGen head (skee UsePreprocessedHead) until Done
                            logger::info("RealMenu: preset loaded - it has no skee preset yet: its head may show its baked FaceGen head (old Face Part / brows) until Done");
                        }
                        // 0.4.164 (neck gap after Lina + Weight on Nord): skee's rebuild builds her neck for the preset's
                        // weight - the first Weight step's delta must start there, not at the weight she had at open.
                        if (auto nb = npc->GetActorBase()) {
                            g_neckWeight = nb->weight / 100.0f;
                        }
                        logger::info("RealMenu: preset loaded - its face morphs / weight copied into skee's preset in memory (neck weight {:.2f})",
                            g_neckWeight);
                    }
                });
            }
        };

        // UI thread: wraps RaceSexMenu's skse.plugins.CharGen.LoadPreset with LoadPresetFilter.
        void InstallLoadPresetFilter(RE::GFxMovieView* a_movie)
        {
            RE::GFxValue chargen, original;
            if (!a_movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
                logger::warn("RealMenu: RaceSex Menu's skse.plugins.CharGen not found - preset tints not put on it");
                return;
            }
            if (chargen.HasMember(kOriginalLoadPreset) || !chargen.GetMember("LoadPreset", &original) || original.IsUndefined()) {
                return;
            }
            RE::GFxValue fn;
            auto         handler = RE::make_gptr<LoadPresetFilter>();
            a_movie->CreateFunction(&fn, handler.get());
            chargen.SetMember(kOriginalLoadPreset, original);
            chargen.SetMember("LoadPreset", fn);
            // 0.4.177: SavePreset too (Yes / No box before a save)
            RE::GFxValue originalSave;
            if (!chargen.HasMember(kOriginalSavePreset) && chargen.GetMember("SavePreset", &originalSave) && !originalSave.IsUndefined()) {
                RE::GFxValue saveFn;
                auto         saveHandler = RE::make_gptr<SavePresetFilter>();
                a_movie->CreateFunction(&saveFn, saveHandler.get());
                chargen.SetMember(kOriginalSavePreset, originalSave);
                chargen.SetMember("SavePreset", saveFn);
            }
            WrapSculpt(a_movie, chargen, "ExportHead", kOriginalExportHead, false);  // 0.4.180
            WrapSculpt(a_movie, chargen, "ImportHead", kOriginalImportHead, true);
            logger::info("RealMenu: CharGen.LoadPreset / SavePreset wrapped (preset colours go onto it; Yes / No box first)");
        }

        // UI thread: wraps RaceSexMenu's skse.SendModEvent with ModEventFilter (its movie is new every time the menu
        // opens), and CharGen.LoadPreset (0.4.58).
        void InstallModEventFilter()
        {
            auto         menu = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME);
            auto         movie = menu ? menu->uiMovie.get() : nullptr;
            RE::GFxValue skse;
            if (!movie || !movie->GetVariable(&skse, "_global.skse") || !skse.IsObject()) {
                logger::warn("RealMenu: RaceSex Menu's _global.skse not found - colour events not filtered");
                return;
            }
            InstallLoadPresetFilter(movie);
            RE::GFxValue original;
            if (skse.HasMember(kOriginalModEvent) || !skse.GetMember("SendModEvent", &original) || original.IsUndefined()) {
                return;
            }
            RE::GFxValue fn;
            auto         handler = RE::make_gptr<ModEventFilter>();
            movie->CreateFunction(&fn, handler.get());
            skse.SetMember(kOriginalModEvent, original);
            skse.SetMember("SendModEvent", fn);
            logger::info("RealMenu: skse.SendModEvent wrapped ({})",
                g_active ? "colour events + player-only script sliders dropped" : "player's RaceMenu: only noted for RaceMenu Undo");
        }

        // Chain steps: ModEvent RSMDT_SendTargetActor(a_form) -> RaceMenuBase.OnReceiveTargetActor (RaceMenu's
        // Papyrus plugins then edit a_form).
        void AddTargetActorSteps(Papyrus::Chain& a_chain, RE::TESForm* a_form)
        {
            auto handle = std::make_shared<std::int32_t>(0);
            a_chain.Then([handle](Papyrus::Done a_done) {
                return Papyrus::CallStatic("ModEvent", "Create", [handle, a_done](const Papyrus::Variable& a_v) {
                    *handle = a_v.IsInt() ? a_v.GetSInt() : 0;
                    a_done(a_v);
                }, RE::BSFixedString("RSMDT_SendTargetActor"));
            });
            a_chain.Then([handle, a_form](Papyrus::Done a_done) {
                return *handle != 0 && Papyrus::CallStatic("ModEvent", "PushForm", a_done, *handle, a_form);
            });
            a_chain.Then([handle](Papyrus::Done a_done) {
                return *handle != 0 && Papyrus::CallStatic("ModEvent", "Send", a_done, *handle);
            });
        }

        // The NPC of the running session (null if none / gone).
        RE::NiPointer<RE::Actor> SessionNpc()
        {
            std::lock_guard lock(g_lock);
            return g_npc.get();
        }

        // One graph bool of an actor: 0 / 1, -1 if her graph has no such variable.
        std::int8_t GraphBool(RE::Actor* a_actor, const char* a_name)
        {
            bool value = false;
            return a_actor && a_actor->GetGraphVariableBool(a_name, value) ? static_cast<std::int8_t>(value) : -1;
        }

        // Puts her head-tracking graph bools back to their values from before the session.
        void RestoreHeadVars(RE::Actor* a_npc)
        {
            if (g_spineAtOpen >= 0) {
                a_npc->SetGraphVariableBool("bHeadTrackSpine", g_spineAtOpen == 1);
            }
            if (g_isNpcAtOpen >= 0) {
                a_npc->SetGraphVariableBool("IsNPC", g_isNpcAtOpen == 1);
            }
            logger::info("RealMenu: its bHeadTrackSpine / IsNPC back to {} / {}", g_spineAtOpen, g_isNpcAtOpen);
            g_spineAtOpen = -1;
            g_isNpcAtOpen = -1;
        }

        // A shadow block whose tint list (+0xB18) is the NPC's: the game's NPC tint builder fills it from her race's
        // tint options and her own tint layers.
        std::byte* MakeShadow(RE::TESNPC* a_npc)
        {
            auto block = static_cast<std::byte*>(RE::malloc(kShadowSize));
            std::memset(block, 0, kShadowSize);
            auto list = new (block + TintListOffset()) RE::BSTArray<void*>();
            REL::Relocation<void (*)(RE::TESNPC*, RE::BSTArray<void*>*)> build{ Addr::Game(kBuildNpcTints) };
            build(a_npc, list);
            logger::info("RealMenu: NPC tint list built - {} masks", list->size());
            return block;
        }

        void RebuildShadowTints(std::string_view a_why, bool a_force = false, bool a_raceDefaults = false, bool a_pluginLook = false);
        void NoteOriginalColours(RE::Actor* a_npc, std::string_view a_when);  // 0.4.246, below
        bool OnPluginRace(RE::Actor* a_npc);                                   // 0.4.252, below
        bool RestoreOwnLook(RE::TESNPC* a_npc);                                // 0.5.48, below
        bool LookIsOriginal(RE::TESNPC* a_npc, std::string* a_why, std::string_view a_where);  // 0.4.247, below
        void RepaintPlayerTint();  // 0.4.159
        void SaveErinSkin(RE::Actor* a_npc);
        void SaveTints(RE::Actor* a_npc);
        void SaveHairColor(RE::Actor* a_npc);
        void SaveLook(RE::Actor* a_npc);
        void AddSkeeOverlays(RE::Actor* a_npc);
        void StartOwnPreset();
        void FinishOwnPreset(RE::Actor* a_npc);
        void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why);
        bool SyncMappedFace(RE::TESNPC* a_npc);
        void WatchLiveTint();
        void ApplyBodyTint(RE::Actor* a_npc);
        void ReapplyPaints(RE::Actor* a_npc);
        void ReapplyPaintsLater(RE::Actor* a_npc);
        void LogColourStats();
        void PlayerTintsBeforeOpen();
        void PlayerTintsAfterOpen();
        void SessionPlayerTintsKeep();
        void SessionPlayerTintsBack();
        void WatchFreshTint(RE::Actor* a_npc, const std::string& a_preset, bool a_session = false, bool a_onlyPresetPath = false);
        void LogFace(RE::Actor* a_actor, std::string_view a_when);

        // The player's face tint rendered again from her own tint list 1, 3 and 6 s from now (0.4.61), each time only if
        // no session runs. The menu renders into the player's shared "Player face tint" texture; NPC sessions, Restore and
        // the head rebuilds after them left her face showing a stale, pale image (her saved values were intact - Frida).
        void RepaintPlayerFaceLater()
        {
            std::thread([]() {
                for (const int wait : { 1, 2, 3 }) {
                    std::this_thread::sleep_for(std::chrono::seconds(wait));
                    SKSE::GetTaskInterface()->AddTask([]() {
                        if (!g_active) {
                            REL::Relocation<std::uint32_t (*)()> render{ Addr::Game(kUpdatePlayerTints) };
                            render();
                        }
                    });
                }
            }).detach();
        }

        // 0.4.277 (user 2026-12-03, Hilde video 15-36-50: 'RaceMenu Enhancer's light doesn't target the NPC'). RaceMenu's
        // light (RaceMenu.esp 0x803) is placed by RaceMenu.psc 60 units in front of the PLAYER at the player's height
        // (Enhancer places its own there too when the script is late, then moves the script's light onto it; its code
        // reads the player - FUCK-RACE.dll, not redirected: its colour picker reads player-only tint data). In an NPC
        // session, for 10 s after the menu opens, every such light in the NPC's / player's cell is put at that spot in
        // front of the NPC. Any thread.
        void FollowMenuLight(std::uint32_t a_session)
        {
            std::thread([a_session]() {
                for (int i = 0; i < 40; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                    if (!g_active || g_session != a_session) {
                        return;
                    }
                    SKSE::GetTaskInterface()->AddTask([a_session]() {
                        static std::set<RE::FormID> logged;
                        auto npc = SessionNpc();
                        auto handler = RE::TESDataHandler::GetSingleton();
                        auto base = handler ? handler->LookupForm<RE::TESObjectLIGH>(0x803, "RaceMenu.esp") : nullptr;
                        if (!g_active || g_session != a_session || !npc || !base || !npc->Is3DLoaded()) {
                            return;
                        }
                        const float  heading = npc->GetAngleZ();
                        RE::NiPoint3 spot = npc->GetPosition();
                        spot.x += 60.0f * std::sin(heading);
                        spot.y += 60.0f * std::cos(heading);
                        spot.z += npc->GetHeight();
                        std::vector<RE::TESObjectREFR*> lights;
                        auto player = RE::PlayerCharacter::GetSingleton();
                        for (auto cell : { npc->GetParentCell(), player ? player->GetParentCell() : nullptr }) {
                            if (!cell) {
                                continue;
                            }
                            cell->ForEachReference([&](RE::TESObjectREFR& a_ref) {
                                if (a_ref.GetBaseObject() == base && !a_ref.IsDeleted() &&
                                    std::find(lights.begin(), lights.end(), &a_ref) == lights.end()) {
                                    lights.push_back(&a_ref);
                                }
                                return RE::BSContainer::ForEachResult::kContinue;
                            });
                        }
                        for (auto light : lights) {
                            if (light->GetPosition().GetDistance(spot) < 2.0f) {
                                continue;
                            }
                            light->SetPosition(spot);
                            if (logged.insert(light->GetFormID()).second) {
                                logger::info("RealMenu: RaceMenu's light {:08X} put in front of {} (it was at the player)", light->GetFormID(),
                                    npc->GetDisplayFullName());
                            }
                        }
                    });
                }
            }).detach();
        }

        void ReleaseHold();  // 0.4.242, defined before Open

        void OpenOwnParts(RE::Actor* a_npc);  // below (0.5.12)
        void CloseOwnParts();
        void ReattachTemplateFace(RE::TESNPC* a_base, std::string_view a_why);  // below (0.4.215)
        void SkinToneFromTemplate(RE::Actor* a_npc, std::string_view a_why, bool a_pluginLook = false);  // below (0.5.24)
        bool AdoptPatchedLook(RE::Actor* a_actor, std::string_view a_why);       // below (0.5.30)
        void AdoptLater(RE::Actor* a_actor);                                    // below (0.5.30)
        void RestoreAdoptedLooks();                                             // below (0.5.30)
        std::string OwnPresetName(RE::Actor* a_npc);                           // below
        std::string OwnSuffix(RE::Actor* a_npc);                               // below (0.5.72)
        std::string LfField(RE::Actor* a_npc, const char* a_field);            // below (0.5.72)
        void        PrepareBakedHair(RE::Actor* a_npc);                         // below (0.5.69)
        std::vector<std::pair<RE::BGSHeadPart*, std::string>> HairSwapsFor(RE::TESNPC* a_npc, bool& a_lock);  // below (0.5.69)
        std::filesystem::path PresetJslot(const std::string& a_name);           // below

        // 0.5.94 (Nexus 2026-12-11 'my saves disappear after customizing an NPC'; the user's own Saves: a new character ID in
        // the file names after almost every NPC session - the Load menu groups saves by it): BGSSaveLoadManager::currentPlayerID
        // (+0xD0; live 2026-12-11 F99538EA, not in any save yet = the next save's ID) is kept at session start and put back
        // when the session ends and 0.1 / 0.5 / 1.5 / 3 s later (the game may make the new one late). Main thread.
        std::uint64_t g_playerIdAtOpen = 0;

        void KeepPlayerId(std::string_view a_when)
        {
            auto mgr = RE::BGSSaveLoadManager::GetSingleton();
            if (!mgr || !g_playerIdAtOpen || mgr->currentPlayerID == g_playerIdAtOpen) {
                return;
            }
            logger::info("RealMenu: the player's character ID {:08X} -> {:08X} after RaceMenu on an NPC ({}) - put back (its saves stay with the same character)",
                g_playerIdAtOpen, mgr->currentPlayerID, a_when);
            mgr->currentPlayerID = g_playerIdAtOpen;
        }

        // Main thread: everything back to the player.
        void End()
        {
            if (!g_active.exchange(false)) {
                return;
            }
            KeepPlayerId("menu closed");  // 0.5.94: before Auto Save's save
            std::thread([]() {
                for (const int ms : { 100, 400, 1000, 1500 }) {  // 0.1 / 0.5 / 1.5 / 3 s
                    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
                    SKSE::GetTaskInterface()->AddTask([]() { KeepPlayerId("after the menu closed"); });
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                SKSE::GetTaskInterface()->AddTask([]() {
                    if (!g_active) {
                        g_playerIdAtOpen = 0;
                    }
                });
            }).detach();
            CloseOwnParts();  // 0.5.12: its own non-playable parts out of the lists again
            // 0.4.174 (user: Leave left her "Modified"): a Leave and undo close saves no files (no preset .jslot / .dds,
            // no own preset, no Erin skin, no .srmnpc.bak) - her look is already back to the start in memory.
            const bool leave = RaceSwitch::TakeLeftByUndo();
            if (leave) {
                logger::info("RealMenu: closed by RaceMenu Leave - nothing saved (its files stay as they were)");
            }
            if (auto npc = SessionNpc(); npc && g_opened) {  // 0.5.40: Auto Save after Done (option) - only after a real edit
                AutoSave::SessionClosed(std::format("{} [{:08X}]", npc->GetDisplayFullName(), npc->GetFormID()), !leave && g_sessionEdited.load());
                if (!leave && g_sessionEdited.load()) {
                    Logging::NoteModified();  // 0.5.11: an edit after Uninstall Mod - its "Done" goes away
                    if (OwnSuffix(npc.get()).empty() && LfField(npc.get(), "Preset").empty()) {  // 0.5.72: no look file possible
                        std::lock_guard lock(g_editedThisRunLock);
                        if (g_editedThisRun.insert(npc->GetFormID()).second) {
                            logger::info("RealMenu: {} [{:08X}] (made while playing - no look file) listed as Modified for this game run",
                                npc->GetDisplayFullName(), npc->GetFormID());
                        }
                    }
                }
                RaceSwitch::TngRecheck(npc.get(), 2000, "menu closed");  // 0.5.41: TNG's cover item for the sex it ends on
            }
            if (auto npc = SessionNpc(); npc && g_opened) {
                const auto tints = SessionTintInfo();
                SkinTrace::Log(npc.get(), leave ? "Leave pressed (nothing saved)" : "Done pressed (before save)", &tints);  // 0.4.85
                SkinTrace::Dump3D(npc.get(), leave ? "Leave pressed" : "Done pressed (before save)");  // 0.4.254
                SkinTrace::Dump3DLater(npc->GetHandle(), leave ? "3 s after Leave" : "3 s after Done", 3000);
                if (!leave) {
                    SaveTints(npc.get());  // needs the redirects (her face, skee's g_thePlayer): before they are undone
                }
                ApplyBodyTint(npc.get());  // her body = the session's Skin Tone (0.4.51)
                if (!leave) {
                    SaveHairColor(npc.get());
                }
            }
            PatchSites(false);
            RestoreRefs();
            PatchSkeeCode(false);
            RestoreRaceLabels();  // 0.4.83
            g_slots[0] = 0;
            g_slots[1] = 0;
            if (auto npc = SessionNpc(); npc && g_opened && !leave && g_ownPresetNew) {
                HoldDoneTint(npc.get());  // 0.4.256: before her rebuild below gives her the game's own render
            }
            g_ownTint.reset();  // 0.4.151: her face keeps its own reference until her rebuild
            BakedTint::End();   // 0.5.19 (0.5.22 back)
            SKSE::ModCallbackEvent restore{ "RSMDT_SendRestore", "", 0.0f, nullptr };
            SKSE::GetModCallbackEventSource()->SendEvent(&restore);
            SetRaceMenuTarget(RE::PlayerCharacter::GetSingleton());  // RaceMenu.psc ignores RSMDT_SendRestore (0.4.25)
            GlowSliderValues(RE::PlayerCharacter::GetSingleton());  // 0.4.209: Erin glow sliders show the player's again
            g_rmScripts.clear();
            SessionPlayerTintsBack();  // 0.4.58: the player's own layers / body colour as at open, before her render below
            // The menu rendered the NPC's tints into the player's shared tint texture: render the player's again.
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();
            // The player's own hair colour back (0.4.32): the session's Hair Color slider can set it too.
            if (auto pb = RE::PlayerCharacter::GetSingleton()->GetActorBase(); pb && pb->headRelatedData && g_playerHairAtOpen &&
                                                                         pb->headRelatedData->hairColor != g_playerHairAtOpen) {
                logger::info("RealMenu: the player's hair colour was changed in the session ({:08X} -> {:08X}) - put back",
                    g_playerHairAtOpen->GetFormID(), pb->headRelatedData->hairColor ? pb->headRelatedData->hairColor->GetFormID() : 0);
                pb->headRelatedData->hairColor = g_playerHairAtOpen;
            }
            Anims::SessionEnd();  // Enhancer pause on her ended (0.4.62)
            ReleaseHold();  // 0.4.242: a walking actor held at open moves on
            if (auto npc = SessionNpc()) {
                RestoreHeadVars(npc.get());
                if (g_opened && !leave) {
                    SaveLook(npc.get());  // redirects undone: skee sees her as an NPC (no player tints)
                }
                if (!leave) {
                    SaveErinSkin(npc.get());  // before her 3D reload: Lazy Followers applies the preset again
                }
                AddSkeeOverlays(npc.get());  // 0.4.97: skee re-adds her face paint on the rebuild below (and later 3D loads)
                if (g_opened) {
                    SyncMappedFace(npc->GetActorBase());  // the rebuild keeps the session's face sliders (0.4.44)
                }
                // 0.5.18 (user video 2026-12-09 13-26-30, Chooey's Eudora bald after a Done without a change): open detached
                // its head from its template face (SkyPatcher copyVisualStyle sets faceNPC); with no change and no own look
                // of its own the template face is linked again, so the rebuild shows its template's baked FaceGen head
                if ((leave || !g_sessionEdited.load()) && !std::filesystem::exists(PresetJslot(OwnPresetName(npc.get())))) {
                    ReattachTemplateFace(npc->GetActorBase(), "closed without a change");
                }
                npc->DoReset3D(false);  // her head rebuilt with a texture of her own again
                if (g_opened) {
                    if (!leave) {
                        FinishOwnPreset(npc.get());  // 0.4.98: a new own preset goes on her (skee's mapped preset)
                    }
                    ReapplyPaintsLater(npc.get());  // 0.4.117: body paint colour after her rebuild / preset recolours
                }
                SkinTrace::Remember(npc.get());  // 0.4.85: her skin line again on later 3D loads
                if (SkinTrace::On()) {
                    std::thread([handle = npc->GetHandle()]() {
                        for (int s : { 1, 2, 3 }) {  // 1, 3, 6 s after Done
                            std::this_thread::sleep_for(std::chrono::seconds(s));
                            SKSE::GetTaskInterface()->AddTask([handle, s]() {
                                if (auto a = handle.get()) {
                                    SkinTrace::Log(a.get(), std::format("{} s after Done", s == 1 ? 1 : s == 2 ? 3 : 6), nullptr);
                                }
                            });
                        }
                    }).detach();
                }
                if (std::exchange(g_tintFileWritten, false) && !g_lfPreset.empty()) {
                    WatchFreshTint(npc.get(), g_lfPreset);  // 0.4.60: the new file, not the in-memory old one
                } else if (!g_lfPreset.empty()) {
                    WatchFreshTint(npc.get(), g_lfPreset, false, true);  // 0.4.268: no new file, but the in-memory one may be old
                }
            }
            // Hair Positioner: its values onto the rebuilt head, then the plugin back to the player (0.5.59: either script).
            HairPos::SessionEnd(SessionNpc().get());
            if (g_playerResetHeld.exchange(false)) {
                // Redirects undone: the player's 3D rebuild a script asked for during the session (0.4.40).
                logger::info("RealMenu: the player's held-back 3D rebuild is done now");
                RE::PlayerCharacter::GetSingleton()->DoReset3D(g_playerResetWeight.exchange(false));
            }
            RE::PlayerCharacter::GetSingleton()->UpdateSkinColor();  // the player's own body colour on her 3D (0.4.53)
            // The player's tint was rendered above, before her held-back 3D rebuild: again later (0.4.48: 1 s; 0.4.61: 1, 3
            // and 6 s - head rebuilds after that still left the player's face pale, user screenshot; her values were fine).
            RepaintPlayerFaceLater();
            logger::info("RealMenu: the player's own face tint is rendered again in 1 / 3 / 6 s");
            // 0.4.89: RaceMenu.psc's OnMenuClose SaveTints (Papyrus, runs after this) stores type 0 -> guard it after.
            std::thread([]() {
                std::this_thread::sleep_for(std::chrono::seconds(3));
                SKSE::GetTaskInterface()->AddTask([]() { GuardTintTypes("3 s after an NPC session"); });
            }).detach();
            LogColourStats();  // 0.4.71
            Logging::RescanSoon(2000);  // 0.4.91: her row / the Modified list show the session's result
            logger::info("RealMenu: session ended - menu reads the player again");
        }

        // Watches RaceSexMenu: opened (session confirmed) / closed (End on the next main-thread task).
        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && !a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                    SKSE::GetTaskInterface()->AddTask([]() { RestoreOutfit("RaceMenu closed"); });  // 0.5.39: Outfit Toggle
                }
                if (a_event && !g_active && a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                    // 0.4.136: the player's own RaceMenu - preset loads get the head parts skee skipped (Erin + BDOr hair)
                    SKSE::GetTaskInterface()->AddUITask([]() {
                        auto menu = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME);
                        if (auto movie = menu ? menu->uiMovie.get() : nullptr; movie && !g_active) {
                            // 0.4.191: + skse.SendModEvent (only noted for RaceMenu Undo here - passed on unchanged)
                            InstallModEventFilter();
                        }
                    });
                }
                if (a_event && g_active && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                    if (a_event->opening) {
                        g_opened = true;
                        g_openedAt = std::chrono::steady_clock::now();  // 0.4.102
                        logger::info("RealMenu: RaceSex Menu opened");
                        FollowMenuLight(g_session.load());  // 0.4.277
                        SKSE::GetTaskInterface()->AddUITask(InstallModEventFilter);
                        // RaceMenu.psc's OnMenuOpen has just set its target back to the player: send the NPC again
                        // (queued after that event).
                        SKSE::GetTaskInterface()->AddTask([]() {
                            auto npc = SessionNpc();
                            if (g_active && npc) {
                                auto chain = Papyrus::Chain::Make();
                                AddTargetActorSteps(*chain, npc.get());
                                chain->Run();
                                SetRaceMenuTarget(npc.get());  // RaceMenu.psc's own target (0.4.25)
                                GlowSliderValues(npc.get());  // 0.4.209: Erin glow sliders show hers
                                // 0.4.62: her idle is kept (no IdleForceDefaultState any more - user). Enhancer's Stop /
                                // its idles (now on her, Anims) give the full head turn when her own idle limits it.
                                LogFace(npc.get(), "menu opened");  // 0.4.22 diagnostic: fresh load
                                const auto tints = SessionTintInfo();
                                SkinTrace::Log(npc.get(), "menu opened", &tints, true);  // 0.4.85
                                SkinTrace::Dump3D(npc.get(), "menu opened");  // 0.4.254
                                // 0.5.22 (user 2026-12-09, after 0.5.21's purple face fix): reopened while Done's held
                                // colours still waited for the preset's .dds -> the open's rebuild may show that file
                                // before MO2 lets the game read it (purple). The session's own render goes on its face now.
                                bool held = false;
                                {
                                    std::lock_guard lock(g_doneTintLock);
                                    held = g_doneTint && g_doneTintActor == npc->GetFormID();
                                }
                                ReleaseDoneTint("a menu opened");  // 0.4.256: the new session renders its own
                                if (held) {
                                    logger::info("RealMenu: {} - reopened before its own preset's tint file was on: the session's colours put on its face: {}",
                                        npc->GetDisplayFullName(), RenderOwnTint());
                                } else if (!Lower(Tint::LoadedTintPath(npc.get())).ends_with(".dds")) {
                                    // 0.5.47 (user video 2026-12-10 09-14-59: COtR 'Prisoner' black face after Done; its
                                    // exported .dds was all 0): an actor whose face shows no colours file got its own
                                    // texture only at Done, and skee's export read it before the game had drawn into it.
                                    // It is drawn now, so it has its colours long before Done (its face was a render anyway).
                                    logger::info("RealMenu: {} - its face shows no colours file: its own colours texture drawn now (for Done's export): {}",
                                        npc->GetDisplayFullName(), RenderOwnTint());
                                }
                                if (!g_lfPreset.empty()) {
                                    WatchFreshTint(npc.get(), g_lfPreset, true);  // 0.4.268: not the game's old <preset>.dds
                                }
                                // Head follows the cursor with neck + upper spine, like the player's (0.4.20).
                                const bool set = npc->SetGraphVariableBool("bHeadTrackSpine", true);
                                logger::info("RealMenu: its bHeadTrackSpine on: {} (player's: {})", set,
                                    GraphBool(RE::PlayerCharacter::GetSingleton(), "bHeadTrackSpine"));
                            }
                        });
                    } else {
                        logger::info("RealMenu: RaceSex Menu closed");
                        SKSE::GetTaskInterface()->AddTask(End);
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // The menu's slider lists (SKSE GameMenus.h): one slider, and the sliders of one race (per sex).
        struct MenuSlider
        {
            float         min;            // 000
            float         max;            // 004
            float         value;          // 008
            float         interval;       // 00C
            std::uint64_t pad10;          // 010 filter flag, type
            const char*   name;           // 018
            char          callback[260];  // 020
            std::uint8_t  rest[0x14];     // 124 index, id, old value...
        };
        static_assert(sizeof(MenuSlider) == 0x138);
        struct MenuRaceSliders
        {
            RE::TESRace*             race;     // 00
            RE::BSTArray<MenuSlider> sliders;  // 08
            std::uint64_t            pad20;    // 20
        };
        static_assert(sizeof(MenuRaceSliders) == 0x28);

        // The Weight slider's start value (0.4.70): LoadSliders builds the sliders from the NPC record it is given.
        // At open the menu passes none when her face morph 1 is unset (FLT_MAX, 951353); LoadSliders then reads the
        // race's first preset NPC (956440..) - its weight, not hers (Vicky: slider 0, her record 30). After every
        // LoadSliders in a session the ChangeWeight sliders get her record's weight; the lists go to the panel later.
        void FixWeightSlider(RE::RaceSexMenu* a_menu, RE::TESNPC* a_given)
        {
            auto npc = SessionNpc();
            auto base = npc ? npc->GetActorBase() : nullptr;
            if (!a_menu || !base) {
                return;
            }
            const float hers = std::clamp(base->weight / 100.0f, 0.0f, 1.0f);
            auto        data = reinterpret_cast<RE::BSTArray<MenuRaceSliders>*>(reinterpret_cast<std::uintptr_t>(a_menu) + 0x140);
            for (std::uint32_t sex = 0; sex < 2; ++sex) {
                for (auto& comp : data[sex]) {
                    for (auto& slider : comp.sliders) {
                        if (std::strncmp(slider.callback, "ChangeWeight", sizeof(slider.callback)) != 0 || slider.value == hers) {
                            continue;
                        }
                        logger::info("RealMenu: Weight slider start {:.2f} -> {:.2f} (its record's weight; the sliders were built from {})",
                            slider.value, hers, a_given == base ? "its record" : a_given ? "another record" : "no record (race preset / fallback)");
                        slider.value = hers;
                    }
                }
            }
        }

        // The menu's open-time LoadSliders (0.4.3). After building the sliders from the "player" it applies every
        // slider's value back to her (head parts, hair colour, tints, morphs, weight). A part / colour of the NPC
        // that is not in the menu's lists (not playable, preset-made, not a race preset) has value 0 there, so that
        // step swapped in the list's first entry: her eyes / brows / scars / hair colour changed the moment the menu
        // opened (0.4.2 video). In a session the apply step is skipped for this one call (its loop jumps straight to
        // the next slider); the values stay on the sliders, nothing is written to her. Race change (953AED) and the
        // player's own RaceMenu are untouched.
        struct OpenLoadSliders
        {
            static std::uintptr_t Thunk(RE::RaceSexMenu* a_menu, RE::TESNPC* a_npc, bool a_flag)
            {
                const auto addr = Addr::Game(kApplyJump);
                const bool skip = g_active.load() &&
                                  std::memcmp(reinterpret_cast<const void*>(addr), Hex(Addr::Expect(kApplyJump, kApplyJumpBytes)).data(), 6) == 0;
                if (skip) {
                    const auto bytes = ApplySkipBytes();
                    REL::safe_write(addr, bytes.data(), bytes.size());
                }
                const bool player = !g_active.load();
                if (player) {
                    PlayerTintsBeforeOpen();  // 0.4.55: the reset below would lose them if RaceMenu's copy is stale
                }
                const auto result = Original(a_menu, a_npc, a_flag);
                if (player) {
                    PlayerTintsAfterOpen();
                } else {
                    FixWeightSlider(a_menu, a_npc);  // 0.4.70
                }
                if (skip) {
                    const auto bytes = Hex(Addr::Expect(kApplyJump, kApplyJumpBytes));
                    REL::safe_write(addr, bytes.data(), bytes.size());
                    logger::info("RealMenu: sliders loaded - open-time re-apply skipped (the NPC keeps its own parts / colours)");
                }
                return result;
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // The menu's LoadSliders on ReloadSliders (9514B0 -> 9515EF; the Presets tab asks for it 0.5 s after a preset
        // load). Its apply step put every slider value back on her: Skin Tone 0 = the race's default colour (DDDDDD),
        // War Paint -1 = her first paint layer (freckles) off - the loaded preset's colours were gone and Done saved
        // that (0.4.59, Frida). In a session the apply step is skipped like at open; the player's own menu is untouched.
        // 0.4.67: hooked at LoadSliders' entry (MinHook) instead of its exe call sites (0.4.59-0.4.66: 9515EF / 953B94 /
        // 953B51): the Presets tab reloads through skee's Scaleform ReloadSliders, which calls LoadSliders directly.
        // Inside the open-time call the jump is already patched, so this does nothing there.
        struct ReloadLoadSliders
        {
            static std::uintptr_t Thunk(RE::RaceSexMenu* a_menu, RE::TESNPC* a_npc, bool a_flag)
            {
                if (g_active.load() && g_opened.load()) {
                    RebuildShadowTints("slider reload");  // 0.4.119: an empty / old race list crashed a sex change
                }
                const auto addr = Addr::Game(kApplyJump);
                const bool skip = g_active.load() &&
                                  std::memcmp(reinterpret_cast<const void*>(addr), Hex(Addr::Expect(kApplyJump, kApplyJumpBytes)).data(), 6) == 0;
                if (skip) {
                    const auto bytes = ApplySkipBytes();
                    REL::safe_write(addr, bytes.data(), bytes.size());
                }
                // 0.4.126 (log 2026-11-19 11:32): RaceSwitch put UBE's look back (12 visible layers), RaceMenu's
                // reload 0.5 s later reset her list to race defaults (2 visible, DDDDDD) and its copy saved that.
                // Right after a race + sex's look came back, the player's list is kept around the reload like at open.
                const bool guardPlayer = !g_active.load() &&
                                         std::chrono::steady_clock::now().time_since_epoch().count() < g_playerReloadGuardUntil.load();
                if (guardPlayer) {
                    PlayerTintsBeforeOpen();
                }
                const auto result = Original(a_menu, a_npc, a_flag);
                if (guardPlayer) {
                    logger::info("RealMenu: player's slider reload right after a race / sex look came back - its tints kept");
                    PlayerTintsAfterOpen();
                }
                if (!g_active.load()) {
                    PlayerPresetParts();  // 0.4.137
                }
                if (g_active.load()) {
                    FixWeightSlider(a_menu, a_npc);  // 0.4.70
                }
                if (skip) {
                    const auto bytes = Hex(Addr::Expect(kApplyJump, kApplyJumpBytes));
                    REL::safe_write(addr, bytes.data(), bytes.size());
                    logger::info("RealMenu: sliders reloaded{} - re-apply skipped (its preset's colours stay)", a_flag ? " (race path)" : "");
                }
                return result;
            }
            static inline std::uintptr_t (*Original)(RE::RaceSexMenu*, RE::TESNPC*, bool) = nullptr;
        };


        // Name of a loaded texture ("-" for none).
        std::string TexName(RE::NiSourceTexture* a_tex)
        {
            return a_tex && a_tex->name.c_str() && *a_tex->name.c_str() ? a_tex->name.c_str() : "-";
        }

        // Material values of a lit shader (0.4.22 diagnostic): specular, subsurface, rim, emissive, alpha.
        std::string MatValues(RE::BSLightingShaderProperty* a_shader, RE::BSLightingShaderMaterialBase* a_mat)
        {
            const auto em = a_shader->emissiveColor;
            return std::format(" spec {:.2f} {:.2f} {:.2f} x{:.2f} pow {:.1f} subsurf {:.2f} rim {:.2f} alpha {:.2f} emissive {} x{:.2f}",
                a_mat->specularColor.red, a_mat->specularColor.green, a_mat->specularColor.blue, a_mat->specularColorScale,
                a_mat->specularPower, a_mat->subSurfaceLightRolloff, a_mat->rimLightPower, a_mat->materialAlpha,
                em ? std::format("{:.2f} {:.2f} {:.2f}", em->red, em->green, em->blue) : std::string("-"), a_shader->emissiveMult);
        }

        // 0.4.22 diagnostic: every skin-tinted part of the actor's 3D (body, hands, feet...): name, tint colour, diffuse.
        std::string SkinParts(RE::Actor* a_actor)
        {
            std::string out;
            auto        root = a_actor->Get3D(false);
            if (!root) {
                return " | no 3D";
            }
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                    auto tint = static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat);
                    out += std::format(" | SKIN '{}' tintColor {:.3f} {:.3f} {:.3f} diffuse {}{}", a_geo->name.c_str(), tint->tintColor.red,
                        tint->tintColor.green, tint->tintColor.blue, TexName(mat->diffuseTexture.get()), MatValues(shader, mat));
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return out.empty() ? " | no skin-tinted parts" : out;
        }

        // 0.4.5 diagnostic: what the actor's loaded face shows - shader flags, material feature, its textures and its
        // texture set's paths, the base's face details set (Skin Texture). One block in the log.
        void LogFace(RE::Actor* a_actor, std::string_view a_when)
        {
            if (!a_actor) {
                return;
            }
            std::string out = std::format("RealMenu: FACE {} [{:08X}] {}:", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_when);
            auto        base = a_actor->GetActorBase();
            auto        details = base && base->headRelatedData ? base->headRelatedData->faceDetails : nullptr;
            out += std::format(" faceDetails {:08X}", details ? details->GetFormID() : 0);
            if (details) {
                for (std::uint32_t i = 0; i < RE::BSTextureSet::Textures::kUsedTotal; ++i) {
                    const char* p = details->textures[i].textureName.c_str();
                    out += std::format(" [{}]{}", i, p && *p ? p : "-");
                }
            }
            auto obj = a_actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace);
            auto geo = obj ? obj->AsGeometry() : nullptr;
            auto prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
            auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!mat) {
                logger::info("{} | no face material", out);
                return;
            }
            out += std::format(" | face '{}' flags {:X} feature {} diffuse {} normal {}", obj->name.c_str(), shader->flags.underlying(),
                static_cast<int>(mat->GetFeature()), TexName(mat->diffuseTexture.get()), TexName(mat->normalTexture.get()));
            if (mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen) {
                auto fg = static_cast<RE::BSLightingShaderMaterialFacegen*>(mat);
                out += std::format(" tint {} detail {} subsurface {}", TexName(fg->tintTexture.get()), TexName(fg->detailTexture.get()),
                    TexName(fg->subsurfaceTexture.get()));
                out += MatValues(shader, mat);
            } else if (mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                auto tint = static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat);
                out += std::format(" tintColor {:.3f} {:.3f} {:.3f}", tint->tintColor.red, tint->tintColor.green, tint->tintColor.blue);
            }
            if (auto set = mat->textureSet.get()) {
                out += " | set";
                for (std::uint32_t i = 0; i < RE::BSTextureSet::Textures::kUsedTotal; ++i) {
                    const char* p = set->GetTexturePath(static_cast<RE::BSTextureSet::Texture>(i));
                    out += std::format(" [{}]{}", i, p && *p ? p : "-");
                }
            }
            out += SkinParts(a_actor);
            logger::info("{}", out);
        }

        // The actor's loaded face: geometry, its lighting shader property and material (all null if none).
        struct Face
        {
            RE::BSGeometry*                   geo = nullptr;
            RE::BSLightingShaderProperty*     shader = nullptr;
            RE::BSLightingShaderMaterialBase* mat = nullptr;
        };
        Face FaceOf(RE::Actor* a_actor)
        {
            Face f;
            auto obj = a_actor ? a_actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace) : nullptr;
            f.geo = obj ? obj->AsGeometry() : nullptr;
            auto prop = f.geo ? f.geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
            f.shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            f.mat = f.shader ? static_cast<RE::BSLightingShaderMaterialBase*>(f.shader->material) : nullptr;
            return f;
        }

        // 0.4.256 (user video 2026-12-02 02-23-12, log 02:24:35-37: Delphine High Elf face PALE for ~3 s after Done - her
        // rebuild got the game's own render of her record tints (no file name) while FinishOwnPreset waited for skee's .dds).
        // Main thread, session end: if Done made an own preset and her face shows the session's render, that render is kept
        // for her until the preset's tint file is on her face (or 15 s pass).
        void HoldDoneTint(RE::Actor* a_npc)
        {
            auto f = FaceOf(a_npc);
            if (!a_npc || !g_ownTint || !f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen ||
                static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture.get() != g_ownTint.get()) {
                return;
            }
            auto          base = a_npc->GetActorBase();
            std::uint32_t ticket = 0;
            {
                std::lock_guard lock(g_doneTintLock);
                g_doneTint = g_ownTint;
                g_doneTintActor = a_npc->GetFormID();
                g_doneTintBase = base ? base->GetFormID() : 0;
                g_doneTintWant = g_ownPreset;
                for (auto& c : g_doneTintWant) {
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                }
                ticket = ++g_doneTintTicket;
            }
            logger::info("RealMenu: Done - the menu's face colours stay on {} until its own preset's tint file is on", a_npc->GetDisplayFullName());
            std::thread([ticket]() {
                std::this_thread::sleep_for(std::chrono::seconds(15));
                SKSE::GetTaskInterface()->AddTask([ticket]() {
                    bool same = false;
                    {
                        std::lock_guard lock(g_doneTintLock);
                        same = g_doneTintTicket == ticket;
                    }
                    if (same) {
                        ReleaseDoneTint("15 s passed");
                    }
                });
            }).detach();
        }

        // 0.4.256: the held render dropped (the face keeps its own reference until its next build).
        void ReleaseDoneTint(std::string_view a_why)
        {
            std::lock_guard lock(g_doneTintLock);
            if (!g_doneTint) {
                return;
            }
            g_doneTint.reset();
            g_doneTintActor = 0;
            g_doneTintBase = 0;
            ++g_doneTintTicket;
            logger::info("RealMenu: the menu's face colours released ({})", a_why);
        }

        // 0.4.256: after a 3D update / head build of the held actor: its face shows the game's own render (no file name)
        // -> the held render back on. A named tint (preset .dds, its fresh copy, a FaceGen file) -> released.
        void KeepDoneTint(RE::Actor* a_actor, std::string_view a_why)
        {
            if (g_active || !a_actor) {
                return;
            }
            RE::NiPointer<RE::NiSourceTexture> held;
            {
                std::lock_guard lock(g_doneTintLock);
                if (!g_doneTint || a_actor->GetFormID() != g_doneTintActor) {
                    return;
                }
                held = g_doneTint;
            }
            auto f = FaceOf(a_actor);
            if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return;
            }
            auto       facegen = static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat);
            const auto now = facegen->tintTexture.get();
            if (now == held.get()) {
                return;
            }
            const char* name = now && now->name.c_str() ? now->name.c_str() : "";
            // 0.4.259 (user video 2026-12-02 11-25-44: Imperial Done showed an older race's colours): the preset's own
            // <name>.dds path is the SAME file every Done, and the game keeps the first-loaded copy of a path in memory -
            // only the fresh copy (Textures\CharGen\Exported\SRMNPC\..., PutFreshTint) or her baked FaceGen file are her
            // real colours. Anything else (no name, the in-memory <preset>.dds) gets the menu's colours again.
            std::string low = name;
            for (auto& c : low) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            std::string want;
            {
                std::lock_guard lock(g_doneTintLock);
                want = g_doneTintWant;
            }
            // 0.4.260: this Done's own preset has a new file name - its .dds is her real colours too
            if (low.find("\\showracemenunpc\\") != std::string::npos || low.find("\\srmnpc\\") != std::string::npos ||
                low.find("facegendata") != std::string::npos ||
                (!want.empty() && low.find(want + ".dds") != std::string::npos)) {
                ReleaseDoneTint(std::format("{} on its face", name));
                return;
            }
            // 0.4.258 (user video 2026-12-02 10-31-07, 0:11-0:13: Dark Elf face PINK after Done): the held texture's
            // render target is shared with the game's own NPC tint renders - Done's rebuild had drawn her RECORD (Breton)
            // colours into it. The session's colour list (g_shadow, kept after the session) is drawn into it again first.
            REL::Relocation<void* (*)(void*)>                      listOf{ Addr::Game(kTintListOf) };
            REL::Relocation<bool (*)(void*, RE::NiSourceTexture*)> apply{ Addr::Game(kApplyMasks) };
            // 0.5.38: a colours file drawn by BakedTint (its own size) the same way again; the game's render only into a
            // texture of the game's size
            const bool gameSize = g_ownTintW == *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth)) &&
                                  g_ownTintH == *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight));
            if (!g_shadow || !(BakedTint::Render(listOf(g_shadow + TintListOffset()), held.get(), g_shadowRace, g_shadowFemale) ||
                                 (gameSize && apply(listOf(g_shadow + TintListOffset()), held.get())))) {
                ReleaseDoneTint("the menu's colours could not be drawn again");
                return;
            }
            facegen->tintTexture = held;
            logger::info("RealMenu: {} - the game's own face render replaced by the menu's colours ({})", a_actor->GetDisplayFullName(), a_why);
        }

        // 0.4.256: any thread, from the head build hook - KeepDoneTint on the held actor next frame if a_npc is its base.
        void KeepDoneTintAfterHeadBuild(RE::TESNPC* a_npc)
        {
            RE::FormID actor = 0;
            {
                std::lock_guard lock(g_doneTintLock);
                if (!g_doneTint || !a_npc || a_npc->GetFormID() != g_doneTintBase) {
                    return;
                }
                actor = g_doneTintActor;
            }
            SKSE::GetTaskInterface()->AddTask([actor]() {
                KeepDoneTint(RE::TESForm::LookupByID<RE::Actor>(actor), "head built");
            });
        }

        // 0.4.256: SKSE's NiNodeUpdate (sent after an actor's 3D update, e.g. Done's DoReset3D) -> KeepDoneTint.
        class DoneTintSink : public RE::BSTEventSink<SKSE::NiNodeUpdateEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const SKSE::NiNodeUpdateEvent* a_event, RE::BSTEventSource<SKSE::NiNodeUpdateEvent>*) override
            {
                auto actor = a_event && a_event->reference ? a_event->reference->As<RE::Actor>() : nullptr;
                bool held = false;
                if (actor) {
                    std::lock_guard lock(g_doneTintLock);
                    held = g_doneTint && actor->GetFormID() == g_doneTintActor;
                }
                if (held) {
                    const auto id = actor->GetFormID();
                    SKSE::GetTaskInterface()->AddTask([id]() {
                        KeepDoneTint(RE::TESForm::LookupByID<RE::Actor>(id), "3D updated");
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };


        // Skin Texture slider (0.4.7). 955B80 -> 954C90 reloads the face material from the race's face details set
        // (the slider value). The Erin race's sets have no file paths (MuErinRace gives the player the real files; an
        // NPC's Erin skin comes from her Erin extra preset, put back on every 3D load), so an Erin NPC got the game's
        // blank default textures: blue-white face (Frida + 0.4.6 log, re-notes). In a session, when the chosen set has
        // no diffuse file, her own face texture set (skin + tint) is loaded back the way the game loads one; a race
        // whose sets have files keeps the game's result.
        // Erin NPC (0.4.10): the player's Erin skin is MuErinRace's "complexion" (its per-frame update loads
        // faceN files for the player only); its list is the race's face details list, so Skin Texture value N =
        // complexion N (player 8 = face9). For an NPC Erin has ErinRace.SetSkinByComplexionNumber(actor, N) +
        // UpdateSkin(actor) - what its own Skin Selector does; Erin keeps the number per NPC. Out of range: nothing.
        void SetErinSkin(RE::NiPointer<RE::Actor> a_npc, std::int32_t a_number)
        {
            auto       base = a_npc->GetActorBase();
            const bool female = base && base->IsFemale();
            auto       max = std::make_shared<std::int32_t>(-1);
            auto       chain = Papyrus::Chain::Make();
            chain->Then([max, female](Papyrus::Done a_done) {
                return Papyrus::CallStatic("ErinRace", "GetMaxComplexionNumber", [max, a_done](const Papyrus::Variable& a_v) {
                    *max = a_v.IsInt() ? a_v.GetSInt() : -1;
                    a_done(a_v);
                }, female);
            });
            chain->Then([max, a_npc, a_number](Papyrus::Done a_done) {
                if (a_number < 0 || a_number >= *max) {
                    logger::info("RealMenu: Erin skin {} not set (ErinRace has {} for its sex)", a_number, *max);
                    return false;
                }
                logger::info("RealMenu: Erin skin {} set on {} (ErinRace.SetSkinByComplexionNumber)", a_number, a_npc->GetDisplayFullName());
                g_erinSkin = a_number;
                return Papyrus::CallStatic("ErinRace", "SetSkinByComplexionNumber", a_done, a_npc.get(), a_number);
            });
            chain->Then([max, a_npc](Papyrus::Done a_done) {
                return *max > 0 && Papyrus::CallStatic("ErinRace", "UpdateSkin", a_done, a_npc.get());
            });
            chain->Run();
        }

        // Lower-case copy (ASCII).
        std::string Lower(std::string a_text)
        {
            for (auto& c : a_text) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return a_text;
        }

        // Erin's SkinID for skin number N: 0 = "Default", N = the N-th .ec file (name order) in
        // ErinRace/Complexion/<Female|Male> - how MuErinRace fills its complexion slider (ErinRace.log). Empty = none.
        std::string ErinSkinId(std::int32_t a_number, bool a_female)
        {
            if (a_number == 0) {
                return "Default";
            }
            const std::filesystem::path dir = a_female ? "Data/SKSE/Plugins/ErinRace/Complexion/Female" : "Data/SKSE/Plugins/ErinRace/Complexion/Male";
            std::vector<std::string>    files;
            for (const auto& entry : std::filesystem::directory_iterator(dir)) {
                if (entry.is_regular_file() && Lower(PathText(entry.path().extension())) == ".ec") {
                    files.push_back(PathText(entry.path().filename()));
                }
            }
            std::ranges::sort(files, [](const std::string& a_l, const std::string& a_r) { return Lower(a_l) < Lower(a_r); });
            return a_number > 0 && static_cast<std::size_t>(a_number) <= files.size() ? files[a_number - 1] : std::string();
        }

        // 0.4.145: Lazy Followers NG's answer to 'SRLQ' (LF NG 1.3.4+): it calls add once per follower with a preset
        // and sets answered. Same layout in LF NG's main.cpp.
        struct LfFollowersQuery
        {
            std::uint32_t version = 1;
            bool          answered = false;
            void*         ctx = nullptr;
            void (*add)(void* a_ctx, RE::FormID a_ref, const char* a_preset, const char* a_erinPreset) = nullptr;
        };

        // Lazy Followers: follower ref (or base ID, keep file) -> { RaceMenu preset, Erin preset }. 0.4.145: asked from
        // Lazy Followers NG (every follower with a preset, Keep in New Game or not); an older LF NG: its keep file
        // ("Keep in New Game" followers only: "Actor" = "__formData|<plugin>|0x<id>", "Preset", "ErinPreset").
        std::unordered_map<RE::FormID, std::pair<std::string, std::string>> LfFollowers()
        {
            std::unordered_map<RE::FormID, std::pair<std::string, std::string>> lf;
            LfFollowersQuery query;
            query.ctx = &lf;
            query.add = [](void* a_ctx, RE::FormID a_ref, const char* a_preset, const char* a_erinPreset) {
                if (a_ref) {
                    (*static_cast<std::unordered_map<RE::FormID, std::pair<std::string, std::string>>*>(a_ctx))[a_ref] = {
                        a_preset ? a_preset : "", a_erinPreset ? a_erinPreset : ""
                    };
                }
            };
            constexpr std::uint32_t kLfQuery = 'SRLQ';
            SKSE::GetMessagingInterface()->Dispatch(kLfQuery, &query, sizeof(query), "Lazy Followers NG");
            if (query.answered) {
                return lf;
            }
            static bool warned = false;
            if (!warned) {
                warned = true;
                logger::info("RealMenu: Lazy Followers NG did not answer (older than 1.3.4 / not loaded) - its keep file is used "
                             "(only followers with Keep in New Game)");
            }
            if (std::ifstream in("Data/SKSE/Plugins/LazyFollowers/LazyFollowersNGKeep.json"); in) {
                const auto root = nlohmann::json::parse(in, nullptr, false);
                auto       handler = RE::TESDataHandler::GetSingleton();
                if (root.is_object() && handler) {
                    for (const auto& [key, slot] : root.items()) {
                        if (!slot.is_object() || !slot.contains("Actor") || !slot["Actor"].is_string()) {
                            continue;
                        }
                        const auto actor = slot["Actor"].get<std::string>();
                        const auto a = actor.find('|');
                        const auto b = actor.rfind('|');
                        if (a == std::string::npos || b <= a) {
                            continue;
                        }
                        const auto local = static_cast<RE::FormID>(std::strtoul(actor.c_str() + b + 1, nullptr, 16));
                        const auto id = handler->LookupFormID(local, actor.substr(a + 1, b - a - 1));
                        auto       field = [&](const char* a_name) {
                            return slot.contains(a_name) && slot[a_name].is_string() ? slot[a_name].get<std::string>() : std::string();
                        };
                        if (id) {
                            lf[id] = { field("Preset"), field("ErinPreset") };
                        }
                    }
                }
            }
            return lf;
        }

        // Her Lazy Followers "Preset" (RaceMenu preset in CharGen\Exported) or "ErinPreset" (file in ErinRace/Preset),
        // matched by her ref or base ID. Empty = none.
        std::string LfField(RE::Actor* a_npc, const char* a_field)
        {
            const auto lf = LfFollowers();
            auto       it = lf.find(a_npc->GetFormID());
            if (auto base = a_npc->GetActorBase(); it == lf.end() && base) {
                it = lf.find(base->GetFormID());
            }
            if (it == lf.end()) {
                return {};
            }
            return std::string_view(a_field) == "ErinPreset" ? it->second.second : it->second.first;
        }

        // The Erin preset Lazy Followers NG applies to her.
        std::string LfErinPreset(RE::Actor* a_npc) { return LfField(a_npc, "ErinPreset"); }

        // A tint list entry (the game's TintMask): texture, colour, alpha, type.
        struct TintEntry
        {
            RE::TESTexture* texture;  // 00
            std::uint8_t    red;      // 08
            std::uint8_t    green;    // 09
            std::uint8_t    blue;     // 0A
            std::uint8_t    pad0B;    // 0B
            float           alpha;    // 0C
            std::uint32_t   type;     // 10
        };

        // The shadow block's tint list (the NPC's, edited by the menu).
        RE::BSTArray<TintEntry*>* ShadowTints()
        {
            return g_shadow ? reinterpret_cast<RE::BSTArray<TintEntry*>*>(g_shadow + TintListOffset()) : nullptr;
        }

        // 0.4.119: her tint list built again for her race + sex now, if it is empty or was built for another race / sex
        // (a race / sex change in the menu; the game does this for the player, never for our shadow list - trace
        // 2026-11-18: empty after a race change, then a sex change crashed in the slider reload, 95A25F). The builder
        // reads the TESNPC's race; the menu's ChangeRace sets only her actor race, so the base race is lent for the call.
        // a_force (0.4.168): built again even for the same race + sex (Reset race look: her picked Makeup textures off).
        // 0.4.214 (user video 2026-11-27 19-43-50: Adrianne's Imperial cheek / lip colours on the Dark Elf): the builder
        // (3C17B0) takes each race tint's colour + alpha from her record's tint layers (TESNPC +0x260, matched by tint
        // index) and only falls back to the race preset's default when she has none. a_raceDefaults: her record layers
        // are lent away for the call -> every layer gets the race's default colour.
        void RebuildShadowTints(std::string_view a_why, bool a_force, bool a_raceDefaults, bool a_pluginLook)
        {
            auto npc = SessionNpc();
            auto base = npc ? npc->GetActorBase() : nullptr;
            auto list = ShadowTints();
            auto race = npc ? npc->GetRace() : nullptr;
            if (!base || !list || !race) {
                return;
            }
            const bool female = base->GetSex() == RE::SEX::kFemale;
            if (!a_force && !list->empty() && race == g_shadowRace && female == g_shadowFemale) {
                return;
            }
            const auto old = list->size();
            g_tintsTagged.clear();  // 0.4.247: a new list - a loaded look's snapshot no longer applies
            auto       baseRace = base->race;
            auto       recordLayers = base->tintLayers;
            base->race = race;
            if (a_raceDefaults) {
                base->tintLayers = nullptr;
            }
            REL::Relocation<void (*)(RE::TESNPC*, RE::BSTArray<void*>*)> build{ Addr::Game(kBuildNpcTints) };
            build(base, reinterpret_cast<RE::BSTArray<void*>*>(list));
            base->race = baseRace;
            base->tintLayers = recordLayers;
            if (!a_raceDefaults) {
                SkinToneFromTemplate(npc.get(), a_why, a_pluginLook);  // 0.5.24
                NoteOriginalColours(npc.get(), a_why);  // 0.4.246: built from her record layers - her original colours if on her own race
            }
            g_texOrig.clear();  // its entries are new
            g_shadowRace = race;
            g_shadowFemale = female;
            g_tintEdited = true;  // 0.4.151: her saved tint file is the old race's - the live render goes on her face
            g_tintListDirty = true;  // 0.4.231: her own texture still shows the old list - render it again
            logger::info("RealMenu: its tint list built again for {} {} ({}): {} -> {} layers (base race {:08X}){}", race->GetFormEditorID(),
                female ? "female" : "male", a_why, old, list->size(), baseRace ? baseRace->GetFormID() : 0,
                a_raceDefaults ? " - the race's default colours" : "");
            SKSE::GetTaskInterface()->AddTask(WatchLiveTint);  // 0.4.231: render now and after the race's head rebuild
            // 0.4.234 (user video 2026-11-28 17-43-06: face the new race's colour, body still the old race's): a first visit
            // loads a look with 0 colours, so ApplyPresetTints never reached ApplyBodyTint - her body follows the new list
            SKSE::GetTaskInterface()->AddTask([]() {
                if (auto actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                    ApplyBodyTint(actor.get());
                }
            });
        }

        // 0.4.154 (Frida 2026-11-19, video 22-17-36): white shiny face on every UBE race in a session - her NPC kept her
        // record's face texture set (Ciel: 0003B522, vanilla Nord: femalehead_msn model-space normals) on the UBE head,
        // whose shader has model-space normals off (UBE's own set E011D49 has Femalehead_n). The menu's ChangeRace sets
        // only her race; the player gets the new race's set from the game. Now, at the session's start (she may already
        // be on another race from an earlier session) and after each race change, a face texture set that is not one of
        // her race's (her sex) is replaced by that race's default, before her head is built. Erin: its default set is
        // Erin's own (face1); MuErinRace puts her Erin skin on top as before. 0.4.155: no "own record race" exception -
        // after a Done on another race her record race is that race too (0.4.154 test: nothing changed).
        // 0.4.163 (user screenshot 2026-11-20: Vicky white shiny face after Nord + Reset Lazy Follower - the reset put her
        // race back to Nord UBE but kept Nord's face set 0003B522): the check for any actor, also used by Reset Lazy
        // Follower. No face set (00000000: the head part's own textures - Vicky before any edit) is left alone; 0.4.155
        // had given her UBE's set at session start.
        void FaceSetFitsRace(RE::Actor* a_actor, std::string_view a_when)
        {
            auto base = a_actor ? a_actor->GetActorBase() : nullptr;
            auto race = a_actor ? a_actor->GetRace() : nullptr;
            if (!base || !race || !base->headRelatedData || !base->headRelatedData->faceDetails) {
                return;
            }
            const auto sex = base->GetSex() == RE::SEX::kFemale ? RE::SEX::kFemale : RE::SEX::kMale;
            auto       face = race->faceRelatedData[sex];
            if (!face) {
                return;
            }
            auto       now = base->headRelatedData->faceDetails;
            const auto sets = face->faceDetailsTextureSets;
            if (now && sets && std::find(sets->begin(), sets->end(), now) != sets->end()) {
                return;  // already one of this race's
            }
            auto pick = face->defaultFaceDetailsTextureSet;
            if (!pick && sets && !sets->empty()) {
                pick = sets->front();
            }
            const auto diffuse = pick ? pick->textures[0].textureName.c_str() : nullptr;
            if (!pick || pick == now || !diffuse || !*diffuse) {
                return;  // no usable set of this race: hers stays
            }
            base->headRelatedData->faceDetails = pick;
            logger::info("RealMenu: its face texture set {:08X} -> {:08X} ({}'s default, {})", now ? now->GetFormID() : 0, pick->GetFormID(),
                race->GetFormEditorID(), a_when);
        }

        // In a session: FaceSetFitsRace for the session's NPC.
        void FaceSetFollowsRace(std::string_view a_when)
        {
            auto npc = SessionNpc();
            FaceSetFitsRace(npc.get(), a_when);
        }

        // One layer of the player's tint list as it was before her RaceMenu opened (0.4.55).
        struct KeptTint
        {
            bool          valid = false;
            std::uint8_t  red = 0;
            std::uint8_t  green = 0;
            std::uint8_t  blue = 0;
            std::uint8_t  pad = 0;
            float         alpha = 0.0f;
            std::string   texture;
        };
        std::vector<KeptTint> g_keptPlayerTints;

        // The player's hair colour before her RaceMenu opened (0.4.56): its form and that form's colour.
        struct KeptHair
        {
            RE::BGSColorForm* form = nullptr;
            RE::Color         color{};
        };
        std::optional<KeptHair> g_keptPlayerHair;

        // The real player's tint list (+0xB18).
        RE::BSTArray<TintEntry*>* PlayerTints()
        {
            return reinterpret_cast<RE::BSTArray<TintEntry*>*>(reinterpret_cast<std::byte*>(RE::PlayerCharacter::GetSingleton()) + TintListOffset());
        }

        // Texture path of a tint layer ("" for none).
        std::string TintTexture(const TintEntry* a_tint)
        {
            return a_tint && a_tint->texture && a_tint->texture->textureName.c_str() ? a_tint->texture->textureName.c_str() : "";
        }

        // Every layer of the player's tint list as it is now.
        std::vector<KeptTint> KeepPlayerTints()
        {
            std::vector<KeptTint> out;
            for (auto tint : *PlayerTints()) {
                KeptTint kept;
                if (tint) {
                    kept = { true, tint->red, tint->green, tint->blue, tint->pad0B, tint->alpha, TintTexture(tint) };
                }
                out.push_back(std::move(kept));
            }
            return out;
        }

        // Kept layers written back into the player's tint list (caller checks the length); a_skin = her Skin Tone layer.
        // Returns the number of values put back; a_log logs each changed layer.
        int PutBackPlayerTints(const std::vector<KeptTint>& a_kept, TintEntry*& a_skin, bool a_log)
        {
            auto list = PlayerTints();
            int  changed = 0;
            for (std::uint32_t i = 0; i < list->size() && i < a_kept.size(); ++i) {
                auto        tint = (*list)[i];
                const auto& k = a_kept[i];
                if (!tint || !k.valid) {
                    continue;
                }
                if (tint->red != k.red || tint->green != k.green || tint->blue != k.blue || tint->pad0B != k.pad || tint->alpha != k.alpha) {
                    if (a_log) {
                        logger::info("RealMenu:   player layer {} (type {}): {:02X}{:02X}{:02X} a {:.2f} -> back to {:02X}{:02X}{:02X} a {:.2f}", i,
                            tint->type, tint->red, tint->green, tint->blue, tint->alpha, k.red, k.green, k.blue, k.alpha);
                    }
                    tint->red = k.red;
                    tint->green = k.green;
                    tint->blue = k.blue;
                    tint->pad0B = k.pad;
                    tint->alpha = k.alpha;
                    ++changed;
                }
                if (!k.texture.empty() && tint->texture && TintTexture(tint) != k.texture) {
                    if (a_log) {
                        logger::info("RealMenu:   player layer {} texture {} -> back to {}", i, TintTexture(tint), k.texture);
                    }
                    tint->texture->textureName = k.texture;  // as SKSE's Game.SetNthTintMaskTexturePath does
                    ++changed;
                }
                if (!a_skin && tint->type == 6) {
                    a_skin = tint;
                }
            }
            return changed;
        }

        std::vector<KeptTint> g_sessionPlayerTints;  // NPC session: the player's tint layers at open (0.4.58)
        RE::Color             g_sessionPlayerBody{};  // NPC session: the player's body colour (bodyTintColor) at open

        // NPC session open (0.4.58): the player's tint layers and body colour kept - nothing in an NPC session may change
        // them (user: after a preset load on the NPC the player's colours stayed wrong after Done).
        void SessionPlayerTintsKeep()
        {
            g_sessionPlayerTints = KeepPlayerTints();
            if (auto pb = RE::PlayerCharacter::GetSingleton()->GetActorBase()) {
                g_sessionPlayerBody = pb->bodyTintColor;
            }
        }

        // NPC session end, redirects undone (0.4.58): what changed in the player's layers / body colour is put back and
        // logged, then RaceMenu.psc saves its copy again (its LoadTints on her next 3D load would bring the bad one back).
        void SessionPlayerTintsBack()
        {
            const auto kept = std::exchange(g_sessionPlayerTints, {});
            auto       player = RE::PlayerCharacter::GetSingleton();
            auto       pb = player->GetActorBase();
            if (kept.empty() || !pb) {
                return;
            }
            if (PlayerTints()->size() != kept.size()) {
                logger::warn("RealMenu: the player's tint list changed length in the session ({} -> {}) - not put back", kept.size(),
                    PlayerTints()->size());
                return;
            }
            TintEntry* skin = nullptr;
            const int  changed = PutBackPlayerTints(kept, skin, true);
            const auto body = pb->bodyTintColor;
            const bool bodyChanged = body.red != g_sessionPlayerBody.red || body.green != g_sessionPlayerBody.green ||
                                     body.blue != g_sessionPlayerBody.blue;
            if (bodyChanged) {
                logger::info("RealMenu:   player body colour {},{},{} -> back to {},{},{}", body.red, body.green, body.blue,
                    g_sessionPlayerBody.red, g_sessionPlayerBody.green, g_sessionPlayerBody.blue);
                pb->bodyTintColor = g_sessionPlayerBody;
            }
            if (!changed && !bodyChanged) {
                logger::info("RealMenu: the player's tints / body colour were not changed in the session");
                return;
            }
            logger::info("RealMenu: the player's tints changed in the session - {} value(s) put back{}", changed,
                bodyChanged ? ", body colour too" : "");
            SKSE::ModCallbackEvent save{ "RSM_RequestTintSave", "", 0.0f, nullptr };
            SKSE::GetModCallbackEventSource()->SendEvent(&save);
        }

        // Player's own RaceMenu, before LoadSliders resets her tints to race defaults: every layer kept.
        void PlayerTintsBeforeOpen()
        {
            g_keptPlayerTints = KeepPlayerTints();
            g_keptPlayerHair.reset();
            if (auto base = RE::PlayerCharacter::GetSingleton()->GetActorBase(); base && base->headRelatedData) {
                auto form = base->headRelatedData->hairColor;
                g_keptPlayerHair = KeptHair{ form, form ? form->color : RE::Color{} };
            }
        }

        // After LoadSliders: the kept hair colour back (0.4.56) - before RSM_RequestTintSave (RaceMenu.psc SaveHair).
        void PlayerHairAfterOpen()
        {
            const auto kept = std::exchange(g_keptPlayerHair, std::nullopt);
            auto       player = RE::PlayerCharacter::GetSingleton();
            auto       base = player->GetActorBase();
            if (!kept || !base || !base->headRelatedData) {
                return;
            }
            auto& hair = base->headRelatedData->hairColor;
            if (hair == kept->form && (!hair || hair->color == kept->color)) {
                return;
            }
            logger::info("RealMenu: player's RaceMenu - hair colour reset by the game ({:08X} -> {:08X}) put back",
                kept->form ? kept->form->GetFormID() : 0, hair ? hair->GetFormID() : 0);
            hair = kept->form;
            if (hair) {
                hair->color = kept->color;
            }
            player->UpdateHairColor();
        }

        // After LoadSliders: the kept layers put back (same list length only - a race change keeps the reset), her
        // face tint rendered, her body colour from the Skin Tone layer, RaceMenu.psc told to save its copy.
        void PlayerTintsAfterOpen()
        {
            PlayerHairAfterOpen();
            auto       list = PlayerTints();
            const auto kept = std::exchange(g_keptPlayerTints, {});
            if (kept.empty()) {
                return;
            }
            if (list->size() != kept.size()) {
                logger::info("RealMenu: player's RaceMenu - tint list {} -> {} layers (race changed?) - not put back", kept.size(), list->size());
                return;  // no RSM_RequestTintSave either: RaceMenu's own copy stays
            }
            TintEntry* skin = nullptr;
            const int  changed = PutBackPlayerTints(kept, skin, false);
            if (changed) {
                REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
                updatePlayerTints();
                auto player = RE::PlayerCharacter::GetSingleton();
                if (auto base = player->GetActorBase(); base && skin) {
                    RE::NiColorA result{};
                    base->SetSkinFromTint(&result, reinterpret_cast<RE::TintMask*>(skin), true);
                    player->UpdateSkinColor();
                }
            }
            // 0.4.81: RaceMenu.psc is told to save its copy only when we put values back. With nothing put back the list
            // was already the race's defaults - also the case in the first seconds after a load, before RaceMenu.psc has
            // restored her colours: a save request then overwrote its good copy with the defaults for good (the player's
            // face pale after every later load of that save - user, log 2026-11-15 17:10: 2 of 108 layers visible).
            if (!changed) {
                logger::info("RealMenu: player's RaceMenu - no tint value was reset ({} layers); RaceMenu's copy left alone", kept.size());
                return;
            }
            SKSE::ModCallbackEvent save{ "RSM_RequestTintSave", "", 0.0f, nullptr };
            SKSE::GetModCallbackEventSource()->SendEvent(&save);
            logger::info("RealMenu: player's RaceMenu - {} tint value(s) reset by the game put back ({} layers), RaceMenu's copy saved",
                changed, kept.size());
        }

        // Tint texture path as a compare key: lower case, backslashes, no leading "textures\".
        std::string TintKey(const char* a_path)
        {
            std::string key = Lower(a_path ? a_path : "");
            std::ranges::replace(key, '/', '\\');
            if (key.starts_with("textures\\")) {
                key.erase(0, 9);
            }
            return key;
        }

        // Entry colour as skee's preset stores it: alpha (0..255) << 24 | r << 16 | g << 8 | b.
        std::uint32_t TintColor(const TintEntry* a_tint)
        {
            const auto a = static_cast<std::uint32_t>(std::clamp(a_tint->alpha, 0.0f, 1.0f) * 255.0f);
            return a << 24 | std::uint32_t(a_tint->red) << 16 | std::uint32_t(a_tint->green) << 8 | a_tint->blue;
        }

        // All colours of the shadow tint list, in order.
        std::vector<std::uint32_t> ShadowColors()
        {
            std::vector<std::uint32_t> out;
            if (auto list = ShadowTints()) {
                for (auto tint : *list) {
                    out.push_back(tint ? TintColor(tint) : 0);
                }
            }
            return out;
        }

        // The session's tint list for the skin log (0.4.85): type, ARGB, texture per layer.
        std::vector<SkinTrace::Tint> SessionTintInfo()
        {
            std::vector<SkinTrace::Tint> out;
            if (auto list = ShadowTints()) {
                for (auto tint : *list) {
                    if (tint) {
                        out.push_back({ tint->type, TintColor(tint), tint->texture ? tint->texture->textureName.c_str() : "" });
                    }
                }
            }
            return out;
        }

        // Any thread: her skin line 1 s after the last edit of a burst (0.4.85), while the session runs.
        void SkinLogSoon(std::string a_moment)
        {
            SkinTrace::Soon([a_moment]() {
                if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                    const auto tints = SessionTintInfo();
                    SkinTrace::Log(npc.get(), a_moment, &tints);
                }
            });
        }

        // 0.4.225 (user video 2026-11-28 14-15-47 + Skin log 14:17:33: after a Face Part change to a High Poly head the
        // lip paint stayed on the OLD head's vertex block - skee re-installs face paint only on a head-state update, the
        // menu's head part swap gives her face a new block without one). Main thread: any `Face [OvlN]` whose vertex block
        // is not her face's -> skee's own face paint install (uninstall + install from her current face) runs on her.
        void FacePaintFollow()
        {
            auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            auto root = npc ? npc->Get3D(false) : nullptr;
            auto faceObj = npc ? npc->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace) : nullptr;
            auto faceGeo = faceObj ? faceObj->AsGeometry() : nullptr;
            auto faceDyn = faceGeo ? faceGeo->AsDynamicTriShape() : nullptr;
            const void* faceData = faceDyn ? faceDyn->GetDynamicTrishapeRuntimeData().dynamicData : nullptr;
            if (!root || !faceData) {
                return;
            }
            int stale = 0;
            for (int i = 0; i < 8; ++i) {
                auto obj = root->GetObjectByName(RE::BSFixedString(std::format("Face [Ovl{}]", i)));
                auto geo = obj ? obj->AsGeometry() : nullptr;
                auto dyn = geo ? geo->AsDynamicTriShape() : nullptr;
                const void* data = dyn ? dyn->GetDynamicTrishapeRuntimeData().dynamicData : nullptr;
                if (data && data != faceData) {
                    ++stale;
                }
            }
            if (stale == 0) {
                return;
            }
            const auto skee = Skee::Base();
            if (!Skee::CodeIs(Skee::Get().installFaceOverlay, Skee::Get().installFaceOverlayBytes)) {
                static bool warned = false;
                if (!std::exchange(warned, true)) {
                    logger::warn("RealMenu: skee64 face paint install not found (not RaceMenu 0.4.20 / 0.4.16?) - face paint stays on its old head until Done");
                }
                return;
            }
            REL::Relocation<void (*)(RE::TESObjectREFR*, bool)> install{ skee + Skee::Get().installFaceOverlay };
            install(npc.get(), true);
            logger::info("RealMenu: {} face paint shape(s) were on its old head mesh - skee put its face paint on its current face",
                stale);
        }

        // 0.4.238: a texture path in one form (lower case, '/' -> '\\', no leading "textures\\") for comparing.
        std::string TexKeyOf(const char* a_path)
        {
            std::string out = a_path ? a_path : "";
            for (auto& c : out) {
                c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            if (out.starts_with("data\\")) {
                out.erase(0, 5);
            }
            if (out.starts_with("textures\\")) {
                out.erase(0, 9);
            }
            return out;
        }

        // 0.5.29 (user video 2026-12-05 17-18-54, Bijin Adrianne Avenicci: face look + brow / hair colour changed at Done and
        // on a sex change): a replacer's FaceGen nif has its own texture paths per head part shape (Bijin's face diffuse
        // 'bijin npcs 2\femalehead.dds') and its own hair tint (362424); the head the game builds from the record gets the
        // record's (vanilla FemaleHead.dds; hair colour 2F2924 x 2 = 5E5248). Kept from the baked head (shape name = head
        // part editor ID, on its race + sex): diffuse / normal / subsurface / specular paths, put back after every runtime
        // build (session + own look, PartTexturesFollow), saved in the look file ('srmnpcBakedTextures'). The face shape is
        // the user's once Skin Texture is picked. The other slots (face tint, detail) stay the runtime head's.
        struct BakedTextures
        {
            std::string                                        race;  // race editor ID
            bool                                               female = false;
            std::string                                        face;  // the face shape's name
            bool                                               faceDropped = false;
            std::map<std::string, std::array<std::string, 4>> shapes;  // name -> paths of kBakedSlots
            std::map<std::string, std::array<std::string, 5>> glows;   // 0.5.104: name -> glow map path, emissive r g b, mult
        };
        constexpr std::array<RE::BSTextureSet::Texture, 4> kBakedSlots{ RE::BSTextureSet::Textures::kDiffuse,
            RE::BSTextureSet::Textures::kNormal, RE::BSTextureSet::Textures::kSubsurfaceTint, RE::BSTextureSet::Textures::kSpecular };
        std::optional<BakedTextures>                                 g_bakedTex;           // the session NPC's (main thread)
        RE::FormID                                                   g_bakedTexBase = 0;   // its base
        std::unordered_map<std::string, std::optional<BakedTextures>> g_bakedTexLooks;     // look name -> its file's (main thread)

        // A texture path of a set ("" if none).
        std::string SetPath(RE::BSTextureSet* a_set, RE::BSTextureSet::Texture a_slot)
        {
            const char* path = a_set ? a_set->GetTexturePath(a_slot) : nullptr;
            return path ? path : "";
        }

        // 0.5.30 (user video 2026-12-05 17-41-34: Adrianne's face pink after Done): a nif's path as the texture loader
        // wants it - Bijin's FaceGen nif has 'data\TEXTURES\Actors\...' (the nif reader takes it), the loader puts
        // 'textures\' in front -> 'textures\data\...' = missing texture. Leading 'data\' and slashes go.
        std::string LoaderPath(std::string a_path)
        {
            for (;;) {
                if (!a_path.empty() && (a_path.front() == '\\' || a_path.front() == '/')) {
                    a_path.erase(0, 1);
                } else if (a_path.size() > 5 && (a_path[4] == '\\' || a_path[4] == '/') && Lower(a_path.substr(0, 4)) == "data") {
                    a_path.erase(0, 5);
                } else {
                    return a_path;
                }
            }
        }

        // The lighting material of a_name's shape on a face node (null if none).
        RE::BSLightingShaderMaterialBase* ShapeMaterial(RE::NiAVObject* a_faceNode, const char* a_name, RE::BSGeometry** a_geo,
            RE::BSLightingShaderProperty** a_shader)
        {
            auto obj = a_faceNode && a_name && *a_name ? a_faceNode->GetObjectByName(a_name) : nullptr;
            auto geo = obj ? obj->AsGeometry() : nullptr;
            auto prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
            auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            *a_geo = geo;
            *a_shader = shader;
            return shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
        }

        // BakedTextures from / to JSON ('srmnpcBakedTextures').
        std::optional<BakedTextures> BakedTexturesFrom(const nlohmann::ordered_json& a_j)
        {
            if (!a_j.is_object() || !a_j.contains("shapes") || !a_j["shapes"].is_object()) {
                return std::nullopt;
            }
            BakedTextures b;
            b.race = a_j.value("race", std::string());
            b.female = a_j.value("female", false);
            b.face = a_j.value("face", std::string());
            b.faceDropped = a_j.value("faceDropped", false);
            for (const auto& [name, paths] : a_j["shapes"].items()) {
                if (!paths.is_array() || paths.size() != 4) {
                    continue;
                }
                auto& out = b.shapes[name];
                for (std::size_t i = 0; i < 4; ++i) {
                    out[i] = paths[i].is_string() ? paths[i].get<std::string>() : "";
                }
            }
            if (a_j.contains("glows") && a_j["glows"].is_object()) {  // 0.5.104
                for (const auto& [name, glow] : a_j["glows"].items()) {
                    if (glow.is_array() && glow.size() == 5) {
                        auto& out = b.glows[name];
                        for (std::size_t i = 0; i < 5; ++i) {
                            out[i] = glow[i].is_string() ? glow[i].get<std::string>() : "";
                        }
                    }
                }
            }
            if (b.race.empty() || b.shapes.empty()) {
                return std::nullopt;
            }
            return b;
        }

        nlohmann::ordered_json BakedTexturesJson()
        {
            if (!g_bakedTex) {
                return nullptr;
            }
            auto shapes = nlohmann::ordered_json::object();
            for (const auto& [name, paths] : g_bakedTex->shapes) {
                shapes[name] = { paths[0], paths[1], paths[2], paths[3] };
            }
            nlohmann::ordered_json out = { { "race", g_bakedTex->race }, { "female", g_bakedTex->female }, { "face", g_bakedTex->face },
                { "faceDropped", g_bakedTex->faceDropped }, { "shapes", std::move(shapes) } };
            if (!g_bakedTex->glows.empty()) {  // 0.5.104
                auto glows = nlohmann::ordered_json::object();
                for (const auto& [name, glow] : g_bakedTex->glows) {
                    glows[name] = { glow[0], glow[1], glow[2], glow[3], glow[4] };
                }
                out["glows"] = std::move(glows);
            }
            return out;
        }

        // Main thread, session open: the session's baked textures from its own look file (if it has them).
        void BakedTexturesLoad(const nlohmann::ordered_json& a_look, RE::TESNPC* a_base)
        {
            g_bakedTex.reset();
            g_bakedTexBase = 0;
            if (a_base && a_look.is_object() && a_look.contains("srmnpcBakedTextures")) {
                g_bakedTex = BakedTexturesFrom(a_look["srmnpcBakedTextures"]);
                g_bakedTexBase = g_bakedTex ? a_base->GetFormID() : 0;
            }
        }

        // Main thread: the look files' cache is read again (after a Done wrote one).
        void BakedTexturesForget()
        {
            g_bakedTexLooks.clear();
        }

        // Main thread, Skin Texture picked in the session: its face shape is the user's from now on.
        void BakedTexturesFaceDropped()
        {
            if (g_bakedTex && !std::exchange(g_bakedTex->faceDropped, true)) {
                logger::info("RealMenu: Skin Texture picked - its baked face textures are no longer put back");
            }
        }

        // Main thread, 1 s after its baked FaceGen head shows in a session (once): every head part shape's texture paths
        // kept; a hair tint not made from its hair colour form (x 2) becomes its hair colour (Bijin: 362424 vs 2F2924).
        void BakedTexturesSnapshot(RE::Actor* a_npc)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            auto faceNode = a_npc ? a_npc->GetFaceNode() : nullptr;
            auto race = a_npc ? a_npc->GetRace() : nullptr;
            if (!base || !faceNode || !race || !race->GetFormEditorID() || !base->headParts || !BakedShownNow(base) ||
                (g_bakedTex && g_bakedTexBase == base->GetFormID())) {
                return;
            }
            BakedTextures                   b;
            b.race = race->GetFormEditorID();
            b.female = base->IsFemale();
            std::optional<RE::NiColor>      hairTint;
            std::vector<RE::BGSHeadPart*>   parts;
            for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                if (auto part = base->headParts[i]) {
                    parts.push_back(part);
                    for (auto extra : part->extraParts) {
                        if (extra) {
                            parts.push_back(extra);
                        }
                    }
                }
            }
            for (auto part : parts) {
                RE::BSGeometry*              geo = nullptr;
                RE::BSLightingShaderProperty* shader = nullptr;
                auto                          mat = ShapeMaterial(faceNode, part->formEditorID.c_str(), &geo, &shader);
                auto                          set = mat ? mat->textureSet.get() : nullptr;
                if (!set || SetPath(set, RE::BSTextureSet::Textures::kDiffuse).empty()) {
                    continue;
                }
                auto& paths = b.shapes[part->formEditorID.c_str()];
                for (std::size_t i = 0; i < kBakedSlots.size(); ++i) {
                    paths[i] = LoaderPath(SetPath(set, kBakedSlots[i]));  // 0.5.30
                }
                if (part->type == RE::BGSHeadPart::HeadPartType::kFace) {
                    b.face = part->formEditorID.c_str();
                }
                // 0.5.104 (user 2026-12-16: Cubbi's eye glow gone after an eye change / Done): a glow-map shape of the baked
                // head (Cubbi's NYRFemaleEyes: glow shader, emissive 1 1 1 x3) - its part's own mesh has no glow
                // 0.5.105 (user 2026-12-16: 0.5.104 glow still lost; log: no glow shape kept): the shape's texture set is its
                // head part's own (TNAM, slot 2 empty) - the glow map is taken from the glow material itself
                const bool glowMat = shader && mat->GetFeature() == RE::BSShaderMaterial::Feature::kGlowMap;
                if (glowMat || part->type == RE::BGSHeadPart::HeadPartType::kEyes) {
                    std::string glowPath;
                    if (glowMat) {
                        auto glowTex = static_cast<RE::BSLightingShaderMaterialGlowmap*>(mat)->glowTexture.get();
                        glowPath = glowTex && glowTex->name.c_str() ? LoaderPath(glowTex->name.c_str()) : std::string();
                        if (glowPath.empty()) {
                            glowPath = LoaderPath(SetPath(set, RE::BSTextureSet::Textures::kGlowMap));
                        }
                    }
                    if (!glowMat || glowPath.empty()) {
                        logger::info("RealMenu: {} - eye / glow shape {}: no glow kept (material feature {}, glow flag {}, glow map '{}')",
                            a_npc->GetDisplayFullName(), part->formEditorID.c_str(), static_cast<int>(mat->GetFeature()),
                            shader && shader->flags.all(RE::BSShaderProperty::EShaderPropertyFlag::kGlowMap), glowPath);
                    } else {
                        const RE::NiColor c = shader->emissiveColor ? *shader->emissiveColor : RE::NiColor(1.0f, 1.0f, 1.0f);
                        b.glows[part->formEditorID.c_str()] = { glowPath, std::format("{:.4f}", c.red), std::format("{:.4f}", c.green),
                            std::format("{:.4f}", c.blue), std::format("{:.4f}", shader->emissiveMult) };
                    }
                }
                if (part->type == RE::BGSHeadPart::HeadPartType::kHair && !hairTint && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                    hairTint = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                }
            }
            if (b.shapes.empty()) {
                return;
            }
            std::string face;
            if (auto it = b.shapes.find(b.face); it != b.shapes.end()) {
                face = it->second[0];
            }
            logger::info("RealMenu: {} - its baked FaceGen head's textures kept ({} shapes, face '{}': {}{}) - put back after its head is rebuilt",
                a_npc->GetDisplayFullName(), b.shapes.size(), b.face, face.empty() ? "-" : face,
                b.glows.empty() ? std::string() : std::format("; {} glow shape(s)", b.glows.size()));
            g_bakedTex = std::move(b);
            g_bakedTexBase = base->GetFormID();
            auto form = base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
            if (!hairTint || !form) {
                return;  // no colour form: KeepShownHairColor writes the shown colour at Done (0.4.266)
            }
            auto byte = [](float v) { return static_cast<int>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f)); };
            const int  shown[3] = { byte(hairTint->red), byte(hairTint->green), byte(hairTint->blue) };
            const int  record[3] = { form->color.red, form->color.green, form->color.blue };
            bool       differs = false;
            for (int k = 0; k < 3; ++k) {
                differs |= std::abs(shown[k] - std::min(255, record[k] * 2)) > 3;
            }
            if (!differs) {
                return;
            }
            const auto rgb = static_cast<std::uint32_t>((shown[0] + 1) / 2) << 16 | static_cast<std::uint32_t>((shown[1] + 1) / 2) << 8 |
                             static_cast<std::uint32_t>((shown[2] + 1) / 2);
            logger::info("RealMenu: {} - its baked hair shows {:02X}{:02X}{:02X}, its hair colour {:02X}{:02X}{:02X} gives {:02X}{:02X}{:02X} - hair colour set to {:06X}",
                a_npc->GetDisplayFullName(), shown[0], shown[1], shown[2], record[0], record[1], record[2], std::min(255, record[0] * 2),
                std::min(255, record[1] * 2), std::min(255, record[2] * 2), rgb);
            SetSessionHairColor(a_npc, rgb);
        }

        // 0.5.104 (user 2026-12-16, Cubbi): main thread - a_shader's material becomes a glow-map material with the baked glow
        // (a_glow = glow map path, emissive r g b, mult) when it has none: a new material copies the base members (textures,
        // colours), gets the glow map and replaces the old one (the shader keeps its own copy), then the glow flags,
        // emissive colour / strength and the geometry setup. False: already glowing or the glow map can't be loaded.
        bool PutGlowBack(RE::BSGeometry* a_geo, RE::BSLightingShaderProperty* a_shader, RE::BSLightingShaderMaterialBase* a_mat,
            const std::array<std::string, 5>& a_glow)
        {
            using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
            using Flag8 = RE::BSShaderProperty::EShaderPropertyFlag8;
            auto number = [](const std::string& a_text, float a_default) {
                float v = a_default;
                std::from_chars(a_text.data(), a_text.data() + a_text.size(), v);
                return v;
            };
            const RE::NiColor color(number(a_glow[1], 1.0f), number(a_glow[2], 1.0f), number(a_glow[3], 1.0f));
            const float       mult = number(a_glow[4], 1.0f);
            if (a_mat->GetFeature() == RE::BSShaderMaterial::Feature::kGlowMap && a_shader->flags.all(Flag::kGlowMap)) {
                return false;
            }
            RE::NiPointer<RE::NiTexture> tex;
            RE::BSShaderManager::GetTexture(LoaderPath(a_glow[0]).c_str(), true, tex, false);
            RE::NiPointer<RE::NiSourceTexture> glowTex(netimmerse_cast<RE::NiSourceTexture*>(tex.get()));
            if (!glowTex) {
                return false;
            }
            auto temp = RE::BSLightingShaderMaterialBase::CreateMaterial<RE::BSLightingShaderMaterialGlowmap>();
            if (!temp) {
                return false;
            }
            temp->CopyBaseMembers(a_mat);
            temp->glowTexture = glowTex;
            // 0.5.106 (user crash 2026-12-16 01:48:27, render of NYRFemaleEyes' Glowmap material: 'mov rax, [rcx+0x48]',
            // rcx garbage; 0.5.105's first put-back showed the whole eye glowing in the wrong colour): the rebuilt eye's
            // own mesh is an env-map eye (EyeballsFemale.nif flags1 bit 7) - with the EnvMap flag still on, the renderer
            // read env texture fields past the end of the smaller Glowmap material. Every flag of another material type
            // goes off first, then the glow flags (skee's order: flags, SetMaterial, setup).
            for (const auto flag : { Flag8::kEnvMap, Flag8::kEyeReflect, Flag8::kEnvmapLightFade, Flag8::kParallax,
                     Flag8::kParallaxOcclusion, Flag8::kMultiLayerParallax, Flag8::kFace, Flag8::kFaceGenRGBTint, Flag8::kHairTint,
                     Flag8::kMultiTextureLandscape, Flag8::kSnow, Flag8::kTreeAnim, Flag8::kMultipleTextures }) {
                a_shader->SetFlags(flag, false);
            }
            a_shader->SetFlags(Flag8::kGlowMap, true);
            a_shader->SetFlags(Flag8::kOwnEmit, true);
            a_shader->SetMaterial(temp, true);  // the shader keeps its own copy (skee does the same)
            temp->~BSLightingShaderMaterialGlowmap();
            RE::free(temp);
            if (a_shader->emissiveColor) {
                *a_shader->emissiveColor = color;
            }
            a_shader->emissiveMult = mult;
            a_shader->SetupGeometry(a_geo);
            a_shader->FinishSetupGeometry(a_geo);
            return true;
        }

        // Main thread: a_npc's baked textures (session, else its own look file's) put back on its shapes that show other
        // paths. Returns the shape names they cover (PartTexturesFollow leaves those alone).
        std::set<std::string> BakedTexturesFollow(RE::Actor* a_npc)
        {
            std::set<std::string> covered;
            auto                  base = a_npc ? a_npc->GetActorBase() : nullptr;
            auto                  faceNode = a_npc ? a_npc->GetFaceNode() : nullptr;
            auto                  race = a_npc ? a_npc->GetRace() : nullptr;
            if (!base || !faceNode || !race || !race->GetFormEditorID()) {
                return covered;
            }
            const BakedTextures* data = nullptr;
            auto                 session = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            if (session.get() == a_npc) {
                data = g_bakedTex && g_bakedTexBase == base->GetFormID() ? &*g_bakedTex : nullptr;
            } else if (const auto name = OwnPresetName(a_npc); !name.empty()) {
                auto it = g_bakedTexLooks.find(name);
                if (it == g_bakedTexLooks.end()) {
                    std::optional<BakedTextures> read;
                    try {
                        if (std::ifstream in(PresetJslot(name)); in) {
                            const auto root = nlohmann::ordered_json::parse(in, nullptr, false);
                            if (root.is_object() && root.contains("srmnpcBakedTextures")) {
                                read = BakedTexturesFrom(root["srmnpcBakedTextures"]);
                            }
                        }
                    } catch (const std::exception&) {
                    }
                    it = g_bakedTexLooks.emplace(name, std::move(read)).first;
                }
                data = it->second ? &*it->second : nullptr;
            }
            if (!data || data->race != race->GetFormEditorID() || data->female != base->IsFemale()) {
                return covered;
            }
            int         fixed = 0;
            std::string names;
            for (const auto& [name, paths] : data->shapes) {
                if (data->faceDropped && name == data->face) {
                    continue;
                }
                RE::BSGeometry*               geo = nullptr;
                RE::BSLightingShaderProperty* shader = nullptr;
                auto                          mat = ShapeMaterial(faceNode, name.c_str(), &geo, &shader);
                if (!mat || !geo) {
                    continue;
                }
                covered.insert(name);
                auto cur = mat->textureSet.get();
                bool differs = false;
                for (std::size_t i = 0; i < kBakedSlots.size(); ++i) {
                    differs |= !paths[i].empty() && TexKeyOf(SetPath(cur, kBakedSlots[i]).c_str()) != TexKeyOf(paths[i].c_str());
                }
                if (!differs) {
                    continue;
                }
                // 0.5.31 (user video 2026-12-05 17-51-10: face pink after Done also with 0.5.30's paths): the set's own loader
                // (OnLoadTextureSet) also reloaded the face colours from the set's tint path - after Done that is skee's
                // root SRMNPC_<look>.dds, which is not there (the face shows the SRMNPC\ copy) = missing texture, and
                // putting the old tint back afterwards did not hold. Now only these slots' textures are loaded (blocking)
                // and put on the material; the set gets the same paths (no load) so later checks see them.
                const bool facegen = mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen;
                RE::NiPointer<RE::NiSourceTexture> loaded[4];
                bool                               missing = false;
                for (std::size_t i = 0; i < kBakedSlots.size(); ++i) {
                    if (paths[i].empty() || (i == 2 && !facegen)) {
                        continue;  // slot 2 is the face's subsurface map only on a FaceGen material
                    }
                    RE::NiPointer<RE::NiTexture> tex;
                    RE::BSShaderManager::GetTexture(LoaderPath(paths[i]).c_str(), true, tex, false);
                    loaded[i] = RE::NiPointer<RE::NiSourceTexture>(netimmerse_cast<RE::NiSourceTexture*>(tex.get()));
                    missing |= !loaded[i];
                }
                if (!loaded[0] || missing) {
                    logger::info("RealMenu: {} - shape {}: a baked texture could not be loaded ({}) - left as it is", a_npc->GetDisplayFullName(), name,
                        paths[0]);
                    continue;
                }
                RE::NiPointer<RE::BSShaderTextureSet> set(RE::BSShaderTextureSet::Create());
                if (set) {
                    for (std::uint32_t t = 0; t < RE::BSTextureSet::Textures::kUsedTotal; ++t) {
                        const auto  slot = static_cast<RE::BSTextureSet::Texture>(t);
                        const char* path = cur ? cur->GetTexturePath(slot) : nullptr;
                        if (path) {
                            set->SetTexturePath(slot, path);
                        }
                    }
                    for (std::size_t i = 0; i < kBakedSlots.size(); ++i) {
                        if (loaded[i]) {
                            set->SetTexturePath(kBakedSlots[i], LoaderPath(paths[i]).c_str());
                        }
                    }
                }
                const auto was = SetPath(cur, RE::BSTextureSet::Textures::kDiffuse);
                mat->diffuseTexture = loaded[0];
                if (loaded[1]) {
                    mat->normalTexture = loaded[1];
                }
                if (loaded[2]) {
                    static_cast<RE::BSLightingShaderMaterialFacegen*>(mat)->subsurfaceTexture = loaded[2];
                }
                if (loaded[3]) {
                    mat->specularBackLightingTexture = loaded[3];
                }
                if (set) {
                    mat->textureSet = RE::NiPointer<RE::BSTextureSet>(set.get());
                }
                ++fixed;
                names += std::format(" {} ({} -> {})", name, was.empty() ? "-" : was, paths[0]);
            }
            if (fixed > 0) {
                logger::info("RealMenu: {} - its baked FaceGen textures put back on {} rebuilt shape(s):{}", a_npc->GetDisplayFullName(), fixed, names);
            }
            for (const auto& [name, glow] : data->glows) {  // 0.5.104: after the textures (the material may be replaced)
                RE::BSGeometry*               geo = nullptr;
                RE::BSLightingShaderProperty* shader = nullptr;
                auto                          mat = ShapeMaterial(faceNode, name.c_str(), &geo, &shader);
                if (mat && geo && shader && PutGlowBack(geo, shader, mat, glow)) {
                    logger::info("RealMenu: {} - shape {}: its baked glow put back ({} x{})", a_npc->GetDisplayFullName(), name, glow[0], glow[4]);
                }
            }
            return covered;
        }

        // 0.4.238 (user video 2026-11-28 18-38-36 + Skin log 18:39:25: after Xina on Nord UBE her brows light while hair
        // black - 00UBE_EMBrow_32_CF shares UBE's brow mesh (!UBE\Brows\FemaleBrows.nif) but has its own texture set
        // (EMB_32.dds); her brow mesh kept the mesh's own FemaleBrow_01.dds, also after Done). Main thread: every head part
        // of hers with a texture set (not the face: its set is her face texture) whose mesh on her face node shows another
        // diffuse texture gets the part's set loaded (the material's own loader, as Skin Texture does).
        void PartTexturesFollow(RE::Actor* a_npc)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            auto faceNode = a_npc ? a_npc->GetFaceNode() : nullptr;
            if (!base || !faceNode || !base->headParts) {
                return;
            }
            // 0.4.255 (user video 2026-12-02 02-07-42, log 02:08:06: after an Erin Extra Preset load her eyes, emotion eyes
            // and brows got their record sets back - ErinRace's own eye colour / brow type textures thrown away until Done
            // made them again, 'ErinTinted_...'): ErinRace owns its actors' head part textures - leave them.
            if (IsErinRace(a_npc->GetRace())) {
                return;
            }
            const auto baked = BakedTexturesFollow(a_npc);  // 0.5.29: its baked FaceGen textures first
            std::vector<RE::BGSHeadPart*> parts;
            for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                if (auto part = base->headParts[i]) {
                    parts.push_back(part);
                    for (auto extra : part->extraParts) {
                        if (extra) {
                            parts.push_back(extra);
                        }
                    }
                }
            }
            int fixed = 0;
            for (auto part : parts) {
                auto set = part->textureSet;
                if (!set || part->type == RE::BGSHeadPart::HeadPartType::kFace || baked.contains(part->formEditorID.c_str())) {
                    continue;
                }
                const auto want = TexKeyOf(set->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse));
                auto       obj = want.empty() ? nullptr : faceNode->GetObjectByName(part->formEditorID);
                auto       geo = obj ? obj->AsGeometry() : nullptr;
                auto       prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
                auto       shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto       mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (!mat) {
                    continue;
                }
                const char* nowPath = mat->textureSet ? mat->textureSet->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr;
                if (TexKeyOf(nowPath) == want) {
                    continue;
                }
                using Load = void (*)(RE::BSShaderMaterial*, std::uint64_t, RE::BSTextureSet*, bool);
                auto load = reinterpret_cast<Load>((*reinterpret_cast<std::uintptr_t**>(mat))[8]);  // OnLoadTextureSet
                mat->diffuseTexture.reset();
                load(mat, 0, set, true);
                REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup1{ Addr::Game(kFaceShaderSetup1) };
                REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup2{ Addr::Game(kFaceShaderSetup2) };
                setup1(shader, geo);
                setup2(shader, geo);
                ++fixed;
                logger::info("RealMenu: {} - head part {} showed {} - its own texture set put on ({})",
                    a_npc->GetDisplayFullName(), part->formEditorID.c_str(), nowPath ? nowPath : "-",
                    set->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse));
            }
        }

        // Any thread: PartTexturesFollow on a_npc a_ms from now (after a head build / preset load landed).
        void PartTexturesLater(RE::ActorHandle a_npc, int a_ms)
        {
            std::thread([a_npc, a_ms]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddTask([a_npc]() {
                    if (auto npc = a_npc.get()) {
                        PartTexturesFollow(npc.get());
                    }
                });
            }).detach();
        }

        // 0.4.239 (user video 2026-11-28 18-47-07, log 18:48:11: EMB_32 brows put on in the menu, then her head rebuild at
        // Done / open gave the mesh FemaleBrow_01 again): any thread, from the head build hook - 0.7 s after a head build of
        // a_npc, each loaded actor of that base that is the session NPC or has an own look gets PartTexturesFollow.
        void PartTexturesAfterHeadBuild(RE::TESNPC* a_npc)
        {
            static std::mutex                     lock;
            static std::unordered_set<RE::FormID> pending;
            if (!a_npc) {
                return;
            }
            {
                std::lock_guard guard(lock);
                if (!pending.insert(a_npc->GetFormID()).second) {
                    return;  // one check per burst of builds
                }
            }
            std::thread([id = a_npc->GetFormID()]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(700));
                {
                    std::lock_guard guard(lock);
                    pending.erase(id);
                }
                SKSE::GetTaskInterface()->AddTask([id]() {
                    auto lists = RE::ProcessLists::GetSingleton();
                    if (!lists) {
                        return;
                    }
                    auto session = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                    for (auto& handle : lists->highActorHandles) {
                        auto actor = handle.get();
                        auto base = actor ? actor->GetActorBase() : nullptr;
                        if (!base || (base->GetFormID() != id && !(base->faceNPC && base->faceNPC->GetFormID() == id))) {
                            continue;
                        }
                        bool own = actor.get() == session.get();
                        if (!own) {
                            const auto      name = OwnPresetName(actor.get());
                            std::lock_guard guard(g_ownLookLock);
                            own = !name.empty() && g_ownLookFiles.contains(OwnStem(name));
                        }
                        if (own) {
                            PartTexturesFollow(actor.get());
                        }
                    }
                });
            }).detach();
        }

        // Any thread: FacePaintFollow 0.5 s after the LAST call (a head part change burst = one check).
        void FacePaintFollowSoon()
        {
            static std::atomic<std::uint32_t> ticket{ 0 };
            const auto                        mine = ++ticket;
            std::thread([mine]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                if (ticket.load() == mine) {
                    SKSE::GetTaskInterface()->AddTask(FacePaintFollow);
                    SKSE::GetTaskInterface()->AddTask([]() {  // 0.4.238: head part texture sets too
                        if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                            PartTexturesFollow(npc.get());
                        }
                    });
                }
            }).detach();
        }

        // The tint list entry whose texture matches a preset's tint texture path (nullptr = none).
        TintEntry* FindTint(const std::string& a_key)
        {
            if (auto list = ShadowTints()) {
                for (auto tint : *list) {
                    if (tint && tint->texture && TintKey(tint->texture->textureName.c_str()) == a_key) {
                        return tint;
                    }
                }
            }
            return nullptr;
        }

        // Her Lazy Followers RaceMenu preset (.jslot) path.
        std::filesystem::path PresetJslot(const std::string& a_name)
        {
            return std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot");
        }

        // 0.4.139: the file keeping a Lazy Follower's race from before this mod's first edit ("<plugin>|<hex local id>").
        std::filesystem::path RaceBackup(const std::string& a_name)
        {
            return SideFile(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".race"), "bak");  // 0.4.262
        }

        // 0.4.139: the race a preset was made for, like Lazy Followers NG's PresetRace: every head part votes for the
        // races of its valid-race list (face part 3, others 1); most votes wins, ties go to a playable, then a
        // non-vampire race; a tie between races of the same kind (UBE parts fit all UBE races) = null (unknown).
        RE::TESRace* PresetRaceOf(const std::string& a_name)
        {
            std::ifstream in(PresetJslot(a_name));
            const auto    root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            if (!root.is_object() || !root.contains("headParts") || !root["headParts"].is_array()) {
                return nullptr;
            }
            std::unordered_map<RE::TESRace*, int> votes;
            for (const auto& entry : root["headParts"]) {
                auto part = PresetPart(entry);
                if (!part || !part->validRaces) {
                    continue;
                }
                const int weight = part->type == RE::BGSHeadPart::HeadPartType::kFace ? 3 : 1;
                for (auto form : part->validRaces->forms) {
                    if (auto race = form ? form->As<RE::TESRace>() : nullptr) {
                        votes[race] += weight;
                    }
                }
            }
            auto kind = [](RE::TESRace* a_r) {
                return std::pair{ a_r->data.flags.all(RE::RACE_DATA::Flag::kPlayable), !a_r->HasKeywordString("Vampire") };
            };
            auto rank = [&](RE::TESRace* a_r, int a_votes) {
                const auto [playable, notVampire] = kind(a_r);
                return std::tuple{ a_votes, playable, notVampire, -static_cast<std::int64_t>(a_r->GetFormID()) };
            };
            RE::TESRace* best = nullptr;
            int          bestVotes = 0;
            for (auto& [race, n] : votes) {
                if (!best || rank(race, n) > rank(best, bestVotes)) {
                    best = race;
                    bestVotes = n;
                }
            }
            for (auto& [race, n] : votes) {
                if (best && race != best && n == bestVotes && kind(race) == kind(best)) {
                    return nullptr;
                }
            }
            return best;
        }

        // "<plugin>|<hex local id>" of a form (empty if it has no file).
        std::string FormKey(const RE::TESForm* a_form)
        {
            auto file = a_form ? a_form->GetFile(0) : nullptr;
            if (!file) {
                return {};
            }
            const auto id = a_form->GetFormID();
            const auto local = file->IsLight() ? id & 0xFFF : id & 0xFFFFFF;
            return std::format("{}|{:X}", file->GetFilename(), local);
        }

        // The form of a FormKey string (null if not found).
        template <class T>
        T* FormOfKey(const std::string& a_key)
        {
            const auto bar = a_key.find('|');
            if (bar == std::string::npos) {
                return nullptr;
            }
            const auto local = static_cast<RE::FormID>(std::strtoul(a_key.c_str() + bar + 1, nullptr, 16));
            return RE::TESDataHandler::GetSingleton()->LookupForm<T>(local, a_key.substr(0, bar));
        }

        // 0.4.139 (user: Reset Lazy Follower puts her race back): at session open, a Lazy Follower this mod has not saved
        // over yet (no .srmnpc.bak of her preset) gets her race written to RaceBackup - the one her preset was made for
        // if it is known and differs (an earlier race switch + Done left her on another race), else the one she has.
        void KeepLfRace(RE::Actor* a_npc, const std::string& a_preset)
        {
            auto jslotBackup = PresetJslot(a_preset);
            jslotBackup = SideFile(jslotBackup, "bak");  // 0.4.262
            const auto file = RaceBackup(a_preset);
            if (a_preset.empty() || std::filesystem::exists(file) || std::filesystem::exists(jslotBackup)) {
                return;
            }
            auto race = PresetRaceOf(a_preset);
            if (!race) {
                race = a_npc->GetRace();
            }
            const auto key = FormKey(race);
            if (key.empty()) {
                return;
            }
            std::ofstream out(file, std::ios::trunc);
            out << key;
            logger::info("RealMenu: its race before any edit kept for Reset Lazy Follower: {} ({}) in {}", race->GetFormEditorID(), key,
                PathText(file));
        }

        // Tint .dds of a RaceMenu preset (what skee's mapped preset puts on her face).
        std::filesystem::path PresetDds(const std::string& a_name)
        {
            return std::filesystem::path("Data/Textures/CharGen/Exported") / PathOf(a_name + ".dds");
        }

        // 0.4.215 (user video 2026-11-27 20-02-43: Selveni Nethri - Dark Elf head on a Nord / Erin body, RaceMenu and Reset
        // changed nothing on the head). Frida: her base FF001027 is made while playing from template 1E777 (use Traits);
        // faceNPC (+0x1F0) = 3A745, and the head build (3BCAB0: npc = faceNPC or npc) uses THAT record's parts / baked
        // FaceGen head, while RaceMenu edits her own record. Now her head is detached from the template for her alone:
        // her record gets its own copies of the head data it lacks or shares with the template (head parts, face
        // morphs, hair colour / face texture set, tint layers), then faceNPC = null -> her head is built from her
        // record. The template is remembered (Reset NPC links it again). Done saves her look keyed by her placed
        // reference (OwnPresetName); after a load faceNPC is the template again - ApplyOwnLook detaches her first.
        std::mutex                                  g_templateLock;
        std::unordered_map<RE::FormID, RE::TESNPC*> g_templateFace;  // base -> the face NPC she was detached from

        // The template face NPC of a_npc: her faceNPC now, else the one she was detached from (null if none).
        RE::TESNPC* TemplateOf(RE::TESNPC* a_npc)
        {
            if (!a_npc) {
                return nullptr;
            }
            if (a_npc->faceNPC && a_npc->faceNPC != a_npc) {
                return a_npc->faceNPC;
            }
            std::lock_guard lock(g_templateLock);
            const auto      it = g_templateFace.find(a_npc->GetFormID());
            return it != g_templateFace.end() ? it->second : nullptr;
        }

        // Main thread (0.4.215): a_actor's head built from her own record from now on (see above). False if she has no
        // template face. Data she already has (her own edits) is kept; missing or shared data is copied from the template.
        bool DetachTemplateFace(RE::Actor* a_actor, std::string_view a_why)
        {
            auto base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
            auto face = base ? base->faceNPC : nullptr;
            if (!face || face == base) {
                return false;
            }
            auto root = base->GetRootFaceNPC();
            if (!root || root == base) {
                root = face;
            }
            int copied = 0;
            if (root->headParts && root->numHeadParts > 0 && (!base->headParts || base->numHeadParts <= 0 || base->headParts == root->headParts)) {
                auto parts = RE::calloc<RE::BGSHeadPart*>(static_cast<std::size_t>(root->numHeadParts));
                for (std::int8_t i = 0; i < root->numHeadParts; ++i) {
                    parts[i] = root->headParts[i];
                }
                base->headParts = parts;
                base->numHeadParts = root->numHeadParts;
                ++copied;
            }
            if (root->faceData && (!base->faceData || base->faceData == root->faceData)) {
                auto data = static_cast<RE::TESNPC::FaceData*>(RE::malloc(sizeof(RE::TESNPC::FaceData)));
                *data = *root->faceData;
                base->faceData = data;
                ++copied;
            }
            if (root->headRelatedData && (!base->headRelatedData || base->headRelatedData == root->headRelatedData)) {
                auto head = new RE::TESNPC::HeadRelatedData();
                head->hairColor = root->headRelatedData->hairColor;
                head->faceDetails = root->headRelatedData->faceDetails;
                base->headRelatedData = head;
                ++copied;
            } else if (root->headRelatedData && base->headRelatedData) {
                if (!base->headRelatedData->hairColor) {
                    base->headRelatedData->hairColor = root->headRelatedData->hairColor;
                }
                if (!base->headRelatedData->faceDetails) {
                    base->headRelatedData->faceDetails = root->headRelatedData->faceDetails;
                }
            }
            if (root->tintLayers && !root->tintLayers->empty() &&
                (!base->tintLayers || base->tintLayers->empty() || base->tintLayers == root->tintLayers)) {
                auto layers = new (RE::malloc(sizeof(RE::BSTArray<RE::TESNPC::Layer*>))) RE::BSTArray<RE::TESNPC::Layer*>();
                for (auto layer : *root->tintLayers) {
                    if (layer) {
                        auto copy = static_cast<RE::TESNPC::Layer*>(RE::malloc(sizeof(RE::TESNPC::Layer)));
                        *copy = *layer;
                        layers->push_back(copy);
                    }
                }
                base->tintLayers = layers;
                ++copied;
            }
            {
                std::lock_guard lock(g_templateLock);
                g_templateFace[base->GetFormID()] = face;
            }
            base->faceNPC = nullptr;
            logger::info("RealMenu: {} [{:08X}] - its head was its template's ({:08X}, base {:08X}); detached for it alone ({}): "
                         "{} part(s) of head data copied from it, its own kept",
                a_actor->GetDisplayFullName(), a_actor->GetFormID(), root->GetFormID(), base->GetFormID(), a_why, copied);
            return true;
        }

        // Main thread (0.4.215, Reset NPC; 0.5.18 also a session closed without a change): her template face linked again
        // (her head is the template's again). a_why: log text.
        void ReattachTemplateFace(RE::TESNPC* a_base, std::string_view a_why)
        {
            RE::TESNPC* face = nullptr;
            {
                std::lock_guard lock(g_templateLock);
                if (auto it = a_base ? g_templateFace.find(a_base->GetFormID()) : g_templateFace.end(); it != g_templateFace.end()) {
                    face = it->second;
                    g_templateFace.erase(it);
                }
            }
            if (face && !a_base->faceNPC) {
                a_base->faceNPC = face;
                // 0.5.24: its body colour is the template's again too (as SkyPatcher's copyVisualStyle sets it on load)
                a_base->bodyTintColor = face->bodyTintColor;
                logger::info("RealMenu: {} - its head is its template's ({:08X}) again, body colour {:02X}{:02X}{:02X}", a_why, face->GetFormID(),
                    face->bodyTintColor.red, face->bodyTintColor.green, face->bodyTintColor.blue);
            }
        }

        // 0.5.24 (user 2026-12-09, Chooey's Eudora: body paler than its face once RaceMenu opens): an NPC whose face is a
        // template's (SkyPatcher copyVisualStyle -> faceNPC; detached at open) shows the template's body colour in the world
        // (Chooey 800 QNAM BBA489), but the session's colour list is built from its OWN record layers (the follower's
        // Skin Tone AC9F97) and the body then takes that Skin Tone. With no own look yet and on the template's race + sex,
        // the list's Skin Tone gets the template's body colour. Main thread, a session's list just built.
        // 0.5.87 (user pics 2026-12-11, Eudora: race switch + back -> body AC9F97, head BBA489): a_pluginLook = the list is its
        // plugin look on purpose (first visit back on its plugin race + sex) - the template colour even when an own look of an
        // earlier Done exists (that skip kept the follower's own Skin Tone after any Done).
        void SkinToneFromTemplate(RE::Actor* a_npc, std::string_view a_why, bool a_pluginLook)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            auto face = base ? TemplateOf(base) : nullptr;
            auto list = ShadowTints();
            if (!face || !list || a_npc->GetRace() != face->race || base->IsFemale() != face->IsFemale() ||
                (!a_pluginLook && std::filesystem::exists(PresetJslot(OwnPresetName(a_npc))))) {
                return;
            }
            const auto& c = face->bodyTintColor;
            for (auto tint : *list) {
                if (tint && tint->type == 6) {  // Skin Tone
                    if (tint->red == c.red && tint->green == c.green && tint->blue == c.blue) {
                        return;
                    }
                    logger::info("RealMenu: {} - Skin Tone {:02X}{:02X}{:02X} (its own record) -> {:02X}{:02X}{:02X} (its template {:08X}'s body colour) ({})",
                        a_npc->GetDisplayFullName(), tint->red, tint->green, tint->blue, c.red, c.green, c.blue, face->GetFormID(), a_why);
                    tint->red = c.red;
                    tint->green = c.green;
                    tint->blue = c.blue;
                    base->bodyTintColor = c;
                    return;
                }
            }
        }

        // 0.4.99: our own preset name for a default NPC (skee's mapped preset is per base NPC):
        // "SRMNPC_<name>_<plugin>_<base local id>" (0.4.261; before: ShowRaceMenu_) (in CharGen\Exported) - an existing file with the same
        // "_<plugin>_<id>" end is used (the NPC's name may have changed). "" for the player or a base made while playing.
        // 0.4.215: a base made while playing (FF...) with a placed reference from a plugin: keyed by that reference.
        // 0.4.260: the "_<plugin>_<local id>" end of an actor's own preset names ("" for the player / a base made while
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

        // 0.4.260: version of an own preset name "SRMNPC_<name>~<N>_<plugin>_<id>" (no "~<N>" = 0). a_suffixLen = the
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

        // 0.4.260: true if a_stem is one of the own preset names ending in a_suffix.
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
                // 0.4.260: the newest version of her own preset (one per Done, the older ones are deleted when it is on)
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
            std::string name;
            for (const char c : std::string(base->GetName() ? base->GetName() : "")) {
                if (std::string_view("<>:\"/\\|?*&").find(c) == std::string_view::npos && static_cast<unsigned char>(c) >= 32) {
                    name += c;
                }
            }
            // 0.5.100 (Japanese game CTD: UTF-8 name, ANSI code page can't hold it): a name the code page can't hold keeps only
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
            return std::format("SRMNPC_{}{}", name, suffix);  // 0.4.261: was ShowRaceMenu_ (user: one name format)
        }

        // 0.4.99: file stem of an own preset name (without the folder).
        std::string OwnStem(const std::string& a_name)
        {
            return PathText(PathOf(a_name).filename());
        }

        // 0.4.260 (user 2026-12-02: build the new-name version): the name for this Done's own preset - a NEW file name each
        // Done ("SRMNPC_<name>~<N+1>_<plugin>_<id>"), so the game never shows a copy of an older Done's .dds that it
        // still keeps in memory under the same path. a_current = her preset now (no matching end = a_current kept).
        std::string NextOwnName(RE::Actor* a_npc, const std::string& a_current)
        {
            const auto suffix = OwnSuffix(a_npc);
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
            if (head.starts_with("ShowRaceMenu_")) {  // 0.4.261: an older file's next version gets the SRMNPC_ name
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

        // 0.4.98: her own preset exists and is whole (skee's save went in: head parts) and has its .dds.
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
            // 0.5.37: the path was "Textures\CharGen\Exported\{}" - unescaped backslashes, so it named a file that never exists
            GameFile inFile(std::format("Textures\\CharGen\\Exported\\{}.dds", a_name));
            auto& in = *inFile;
            return in.good() && in.stream && in.stream->totalSize > 0;
        }

        // 0.4.250: a_why (optional) gets what is missing (user 2026-11-29 01:30: 'incomplete - removed' with no reason).
        bool OwnPresetComplete(const std::string& a_name, std::string* a_why = nullptr)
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
                bool trusted = false;  // 0.4.259: skee's export wrote it this game run (MO2 can hide it for seconds)
                {
                    std::lock_guard lock(g_ownLookLock);
                    trusted = g_ownTrusted.contains(a_name);
                }
                if (!trusted && !FileReadable(PresetDds(a_name))) {
                    return say("no face tint file " + PathText(PresetDds(a_name)));
                }
                std::ifstream in(PresetJslot(a_name));
                if (!in) {
                    return say("no preset file " + PathText(PresetJslot(a_name)));
                }
                const auto root = nlohmann::json::parse(in, nullptr, false);
                if (!root.is_object()) {
                    return say("preset file not readable JSON");
                }
                return root.contains("headParts") ? true : say("preset file has no head parts (only colours)");
            } catch (const std::exception& e) {
                return say(std::string("error: ") + e.what());
            }
        }

        // The entry gets its own texture object with a_path (the list's textures can be shared with her race's tint
        // templates - never edited). Remembers the original path for the save.
        void SetTintTexture(TintEntry* a_tint, const std::string& a_path, const std::string& a_original)
        {
            if (!a_tint || !a_tint->texture) {
                return;
            }
            if (!g_texOrig.contains(a_tint)) {
                g_texOrig[a_tint] = a_original;
            }
            auto tex = static_cast<RE::TESTexture*>(RE::malloc(sizeof(RE::TESTexture)));
            std::memcpy(static_cast<void*>(tex), a_tint->texture, sizeof(void*));  // vtable
            new (&tex->textureName) RE::BSFixedString(a_path.c_str());
            a_tint->texture = tex;
        }

        // The a_index-th entry of tint type a_type in her list (how the Makeup tab / SKSE number them).
        TintEntry* NthTint(std::uint32_t a_type, std::uint32_t a_index)
        {
            std::uint32_t n = 0;
            if (auto list = ShadowTints()) {
                for (auto tint : *list) {
                    if (tint && tint->type == a_type && n++ == a_index) {
                        return tint;
                    }
                }
            }
            return nullptr;
        }

        // Main thread: a Makeup tab pick on her (RaceMenu.psc's OnTintColorChange / OnTintTextureChange for her tint
        // list), then her face re-rendered. a_code = type * 1000 + index.
        void ApplyMakeup(bool a_color, const std::string& a_value, std::int32_t a_code)
        {
            if (!g_active) {
                return;
            }
            const auto type = static_cast<std::uint32_t>(a_code / 1000);
            const auto index = static_cast<std::uint32_t>(a_code % 1000);
            auto       tint = NthTint(type, index);
            if (!tint) {
                logger::info("RealMenu: Makeup {} type {} #{} - no such entry in its tint list", a_color ? "colour" : "texture", type, index);
                return;
            }
            if (a_color) {
                std::int64_t color = 0;
                try {
                    color = std::stoll(a_value);
                } catch (...) {
                    return;
                }
                const auto c = static_cast<std::uint32_t>(color);
                tint->red = static_cast<std::uint8_t>(c >> 16);
                tint->green = static_cast<std::uint8_t>(c >> 8);
                tint->blue = static_cast<std::uint8_t>(c);
                tint->alpha = static_cast<float>(c >> 24) / 255.0f;
                // 0.4.103: a Makeup colour is a colour edit too - else LiveTint skipped her face after a head part
                // change (Face Part: new head showed no makeup until Done; for the player the game uses the live list)
                if (!g_tintEdited.exchange(true)) {
                    logger::info("RealMenu: a Makeup colour was edited - its face gets the live tint from now on");
                }
            } else {
                SetTintTexture(tint, a_value, tint->texture ? tint->texture->textureName.c_str() : "");
                g_makeupChanged = true;
                logger::info("RealMenu: Makeup type {} #{} texture -> {}", type, index, a_value);
            }
            // her face in a session; 0.4.57: a Skin Tone colour pick - her body follows her face (0.4.71: once per frame)
            ColoursSoon(true, a_color && tint->type == 6, false);
        }

        // Main thread: a preset loaded in the menu's Presets tab (0.4.58) - its tints (colour, texture) onto her tint list,
        // matched by texture like LoadPresetTints (a preset's tint index is the saving actor's list order), then her face
        // and body re-coloured. Marked as a colour edit: live tint from now on, colours saved on Done.
        // 0.4.141 (user: Lina_Nord_CBBE 3BA on Ciel had no makeup): a preset tint whose texture is in no layer of her list
        // (a RaceMenu makeup texture - FMS blush, SDZ21...: the saving actor had it on a War Paint layer) goes onto a free
        // War Paint layer (type 7, not matched by another preset tint) with its texture swapped, like skee does for the
        // player: the layer at its index first, else the first free one.
        void ApplyPresetTints(const std::vector<PresetTint>& a_tints)
        {
            auto list = g_active ? ShadowTints() : nullptr;
            if (!list) {
                return;
            }
            auto setColor = [](TintEntry* a_entry, std::uint32_t a_color) {
                a_entry->red = static_cast<std::uint8_t>(a_color >> 16);
                a_entry->green = static_cast<std::uint8_t>(a_color >> 8);
                a_entry->blue = static_cast<std::uint8_t>(a_color);
                a_entry->alpha = static_cast<float>(a_color >> 24) / 255.0f;
            };
            int                    matched = 0;
            std::set<TintEntry*>   used;
            std::vector<const PresetTint*> unmatched;
            for (const auto& tint : a_tints) {
                if (auto entry = FindTint(TintKey(tint.texture.c_str()))) {
                    setColor(entry, tint.color);
                    used.insert(entry);
                    ++matched;
                } else {
                    unmatched.push_back(&tint);
                }
            }
            int swapped = 0;
            for (const auto* tint : unmatched) {
                auto free = [&](TintEntry* a_e) { return a_e && a_e->texture && a_e->type == 7 && !used.contains(a_e); };
                TintEntry* entry = nullptr;
                if (tint->index >= 0 && static_cast<std::size_t>(tint->index) < list->size() && free((*list)[tint->index])) {
                    entry = (*list)[tint->index];
                }
                for (std::size_t i = 0; !entry && i < list->size(); ++i) {
                    if (free((*list)[i])) {
                        entry = (*list)[i];
                    }
                }
                if (!entry) {
                    logger::info("RealMenu: preset tint {} not put on it - no free War Paint layer", tint->texture);
                    continue;
                }
                const auto original = g_texOrig.contains(entry) ? g_texOrig[entry] : TintTexture(entry);
                SetTintTexture(entry, tint->texture, original);
                setColor(entry, tint->color);
                used.insert(entry);
                ++swapped;
                logger::info("RealMenu: preset tint {} (preset index {}) put on its War Paint layer {} (was {})", tint->texture, tint->index,
                    std::find(list->begin(), list->end(), entry) - list->begin(), original);
            }
            if (swapped) {
                g_makeupChanged = true;  // like a Makeup tab texture pick (saved on Done)
            }
            matched += swapped;
            logger::info("RealMenu: preset loaded in the menu - {} of {} tints put on its tint list ({} layers, {} with a new texture)", matched,
                a_tints.size(), list->size(), swapped);
            if (!matched) {
                return;
            }
            g_tintEdited = true;
            if (ShowsBakedLook()) {  // 0.4.235: back on her own race, colours her original - her FaceGen colours stay
                return;
            }
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();  // her face in a session (new colours, same render target)
            WatchLiveTint();      // and again if skee's head rebuild brings her old tint file back
            if (auto npc = SessionNpc()) {
                ApplyBodyTint(npc.get());  // body = the preset's Skin Tone, like her face
            }
        }

        // Main thread, after ApplyPresetTints (0.4.127): a race / sex look file (SaveSwitchPreset) keeps her picked Makeup
        // textures in "srmnpcTexture"; after a change her list is the race's new one (default textures), so each goes
        // back on its layer (same index in a list built for the same race + sex, else by the original texture).
        // a_path = the preset path the menu read (relative to Data). Other presets have no such field: nothing done.
        void ApplySwitchTextures(const std::string& a_path)
        {
            auto list = g_active ? ShadowTints() : nullptr;
            if (!list) {
                return;
            }
            nlohmann::json root;
            for (const auto& file : { std::filesystem::path("Data") / PathOf(a_path), PathOf(a_path) }) {
                std::ifstream in(file);
                if (in) {
                    root = nlohmann::json::parse(in, nullptr, false);
                    break;
                }
            }
            if (!root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
                return;
            }
            int set = 0;
            for (const auto& tint : root["tintInfo"]) {
                if (!tint.is_object() || !tint.contains("srmnpcTexture") || !tint["srmnpcTexture"].is_string() || !tint.contains("texture") ||
                    !tint["texture"].is_string()) {
                    continue;
                }
                const auto original = tint["texture"].get<std::string>();
                const auto picked = tint["srmnpcTexture"].get<std::string>();
                const auto key = TintKey(original.c_str());
                TintEntry* entry = nullptr;
                if (tint.contains("index") && tint["index"].is_number_unsigned()) {
                    const auto i = tint["index"].get<std::uint32_t>();
                    if (i < list->size() && (*list)[i] && TintKey(TintTexture((*list)[i]).c_str()) == key) {
                        entry = (*list)[i];
                    }
                }
                if (!entry) {
                    entry = FindTint(key);
                }
                if (!entry) {
                    logger::info("RealMenu: Makeup texture {} not put back - no layer with {} in its list", picked, original);
                    continue;
                }
                SetTintTexture(entry, picked, original);
                logger::info("RealMenu: Makeup texture put back (race / sex look): {} -> {}", original, picked);
                ++set;
            }
            if (set) {
                g_makeupChanged = true;  // like a Makeup tab texture pick (saved on Done)
                REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
                updatePlayerTints();  // her face with the textures
            }
            // 0.4.247 (item 2): a race look kept as original - its colours as they are now on the list are 'original'
            if (root.contains("srmnpcOriginal") && root["srmnpcOriginal"].is_boolean() && root["srmnpcOriginal"].get<bool>()) {
                g_tintsTagged = ShadowColors();
                logger::info("RealMenu: race look tagged ORIGINAL loaded back ({} layers)", g_tintsTagged.size());
                if (auto npc = SessionNpc(); npc) {
                    // 0.5.48 (user videos 2026-12-10 09-34-28 / 09-35-31: Delphine, WoS Refined, Breton -> Breton DZ -> Breton:
                    // face broken; log: the kept look's skee load gave '+HairFemaleNord05 -0Hair5', face slider 0 = 0.000
                    // (plugin -0.300) and both mouths, so its head was built at runtime, not its baked FaceGen head): back
                    // on its plugin race + sex, its record gets its plugin head parts, face sliders, hair colour and
                    // weight again (as Reset NPC) - its head is its own, so the rebuild shows its baked head again.
                    if (auto base = npc->GetActorBase(); base && OnPluginRace(npc.get()) && RestoreOwnLook(base)) {
                        logger::info("RealMenu: {} - back on its own race: its own head parts / face sliders put back on its record",
                            npc->GetDisplayFullName());
                    }
                    LookIsOriginal(npc->GetActorBase(), nullptr, "race look back");
                }
            }
        }

        // 0.4.197: the same mod's head part for a_race - same plugin, type and sex, playable, not an extra part, made for
        // a_race (validRaces holds it, as skee's ValidRaceFinder asks); of those the one whose editor ID is closest to
        // a_part's (longest same start + end, then nearest length): 00KLH_FemaleHeadNord -> 00KLH_FemaleHeadBreton, not
        // ...BretonVampire. Null if none or no name close enough (at least half of a_part's name the same).
        RE::BGSHeadPart* SameModPartForRace(RE::BGSHeadPart* a_part, RE::TESRace* a_race, RE::BGSHeadPart::Flag a_sex)
        {
            auto       data = RE::TESDataHandler::GetSingleton();
            auto       file = a_part ? a_part->GetFile(0) : nullptr;
            const auto name = std::string(a_part && a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "");
            if (!data || !file || !a_race || name.empty()) {
                return nullptr;
            }
            RE::BGSHeadPart* best = nullptr;
            std::size_t      bestScore = 0;
            std::size_t      bestLenDiff = 0;
            for (auto other : data->GetFormArray<RE::BGSHeadPart>()) {
                if (!other || other == a_part || other->GetFile(0) != file || other->type.get() != a_part->type.get() || other->IsExtraPart() ||
                    !other->flags.all(a_sex) || !other->flags.all(RE::BGSHeadPart::Flag::kPlayable) || !other->validRaces ||
                    !other->validRaces->HasForm(a_race)) {
                    continue;
                }
                const std::string otherName = other->GetFormEditorID() ? other->GetFormEditorID() : "";
                std::size_t       pre = 0;
                while (pre < name.size() && pre < otherName.size() && std::tolower(static_cast<unsigned char>(name[pre])) ==
                                                                            std::tolower(static_cast<unsigned char>(otherName[pre]))) {
                    ++pre;
                }
                std::size_t suf = 0;
                while (suf < name.size() - pre && suf < otherName.size() - pre &&
                       std::tolower(static_cast<unsigned char>(name[name.size() - 1 - suf])) ==
                           std::tolower(static_cast<unsigned char>(otherName[otherName.size() - 1 - suf]))) {
                    ++suf;
                }
                const auto score = pre + suf;
                const auto lenDiff = name.size() > otherName.size() ? name.size() - otherName.size() : otherName.size() - name.size();
                if (score * 2 < name.size()) {
                    continue;
                }
                if (!best || score > bestScore || (score == bestScore && lenDiff < bestLenDiff)) {
                    best = other;
                    bestScore = score;
                    bestLenDiff = lenDiff;
                }
            }
            return best;
        }

        // Main thread, after a preset load in the menu (0.4.68): skee's ApplyPresetData resets her head parts to the race's
        // defaults and puts back only the preset parts valid for her race (ValidRaceFinder) - a hair from another mod
        // (Ciel: BDOr hair on ErinRace) was dropped and she went bald (0.4.67 no longer lets the menu's re-apply put her old
        // hair back). a_path = the preset path skee read (relative to Data).
        // 0.4.69: the game's TESNPC::ChangeHeadPart (3BEB10) cannot add it either: its list rebuild (3C2F70) keeps one part
        // per single type (face, eyes, hair, facial hair, brows) by a bit mask `1 << type` - Erin's ears (type 35) set bit
        // 35 & 31 = 3 = hair, and the new part is appended after them, so the hair is dropped (Frida). The preset's
        // missing parts (+ their extra parts) are now put at the FRONT of her list directly (like Lazy Followers'
        // RestoreHeadData); later game rebuilds keep that order, so the hair stays. skee's reload rebuild shows it.
        // 0.4.136: out of a session it works on the player (her own RaceMenu, Presets tab). Main thread. True if parts
        // were put back.
        bool RestorePresetParts(const std::string& a_path)
        {
            const bool session = g_active;
            auto       npc = session ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
            auto       base = npc ? npc->GetActorBase() : nullptr;
            if (!base) {
                return false;
            }
            nlohmann::ordered_json root;
            for (const auto& file : { std::filesystem::path("Data") / PathOf(a_path), PathOf(a_path) }) {
                std::ifstream in(file);
                if (in) {
                    root = nlohmann::ordered_json::parse(in, nullptr, false);
                    break;
                }
            }
            if (!root.is_object() || !root.contains("headParts") || !root["headParts"].is_array()) {
                logger::info("RealMenu: preset {} - head parts not read (skee's parts stay)", a_path);
                return false;
            }
            std::vector<RE::BGSHeadPart*> current;
            for (std::int8_t i = 0; i < base->numHeadParts && base->headParts; ++i) {
                if (base->headParts[i]) {
                    current.push_back(base->headParts[i]);
                }
            }
            auto has = [](const std::vector<RE::BGSHeadPart*>& a_list, RE::BGSHeadPart* a_part) {
                return std::find(a_list.begin(), a_list.end(), a_part) != a_list.end();
            };
            const auto                    sexFlag = base->IsFemale() ? RE::BGSHeadPart::Flag::kFemale : RE::BGSHeadPart::Flag::kMale;
            std::vector<RE::BGSHeadPart*> front;
            for (const auto& entry : root["headParts"]) {
                auto part = PresetPart(entry);
                if (!part || part->IsExtraPart() || !part->flags.all(sexFlag) || has(current, part) || has(front, part)) {
                    continue;
                }
                // a part of the same single type she has now (race default) goes, like ChangeHeadPart would
                const auto type = part->type.get();
                // 0.4.169 (crash: Ciel's Erin preset on the Nord UBE player - her Erin head + ears / tails / horns were put
                // back and the player's 3D rebuild died): a head (face) or a non-vanilla part type (Erin 35-37) that is not
                // valid for her race stayed out. 0.4.170 (still crashed, 14:14: the Erin lashes + Erin 3D mouth went on the
                // UBE head): ANY part not valid for her race stays out except hair - this put-back exists for other mods'
                // hair skee drops (BDOr hair on ErinRace, 0.4.68); a race's own parts (Erin lashes on Erin) are valid.
                const bool raceOnly = type != RE::BGSHeadPart::HeadPartType::kHair;
                if (auto race = npc->GetRace(); raceOnly && race && part->validRaces && !part->validRaces->HasForm(race)) {
                    // 0.4.197 (user 2026-11-26: Face Part not the preset's on a default NPC - HPH Nord head on a Breton;
                    // user chose "same mod, her race"): a face part gets the same mod's face part made for her race
                    auto same = type == RE::BGSHeadPart::HeadPartType::kFace ? SameModPartForRace(part, race, sexFlag) : nullptr;
                    if (!same || has(current, same) || has(front, same)) {
                        logger::info("RealMenu: preset part {} ({:08X}, type {}) not put back - not made for {} (only hair crosses races{})",
                            part->GetFormEditorID(), part->GetFormID(), static_cast<int>(type), race->GetFormEditorID(),
                            type == RE::BGSHeadPart::HeadPartType::kFace ? (same ? "; its same-mod part for its race is on already" :
                                                                                   "; its mod has no face part for its race") :
                                                                           "");
                        continue;
                    }
                    logger::info("RealMenu: preset face part {} ({:08X}) is not made for {} - its mod's {} ({:08X}) for its race instead",
                        part->GetFormEditorID(), part->GetFormID(), race->GetFormEditorID(), same->GetFormEditorID(), same->GetFormID());
                    part = same;
                }
                if (type == RE::BGSHeadPart::HeadPartType::kFace || type == RE::BGSHeadPart::HeadPartType::kEyes ||
                    type == RE::BGSHeadPart::HeadPartType::kHair || type == RE::BGSHeadPart::HeadPartType::kFacialHair ||
                    type == RE::BGSHeadPart::HeadPartType::kEyebrows) {
                    // 0.5.101 (Nexus CTD 2026-12-15, OwlTalons: Bijin Adrianne preset on a Mannaz Nord player): the old part's extra
                    // parts were erased from 'current' INSIDE erase_if over 'current' (out of bounds) - now collected first, one erase
                    std::vector<RE::BGSHeadPart*> gone;
                    for (auto old : current) {
                        if (old->type.get() == type && !old->IsExtraPart()) {
                            gone.push_back(old);
                            for (auto extra : old->extraParts) {
                                if (extra) {
                                    gone.push_back(extra);
                                }
                            }
                        }
                    }
                    std::erase_if(current, [&](RE::BGSHeadPart* a_old) { return has(gone, a_old); });
                }
                front.push_back(part);
                for (auto extra : part->extraParts) {
                    if (extra && !has(current, extra) && !has(front, extra)) {
                        front.push_back(extra);
                    }
                }
                logger::info("RealMenu: preset part {} ({:08X}, type {}, {} extra) put back on {} (skee skipped it)",
                    part->GetFormEditorID(), part->GetFormID(), static_cast<int>(type), part->extraParts.size(),
                    session ? "the NPC" : "the player");
            }
            if (front.empty()) {
                return false;
            }
            front.insert(front.end(), current.begin(), current.end());
            if (front.size() > 127) {
                logger::warn("RealMenu: preset parts not put back - {} head parts are too many", front.size());
                return false;
            }
            auto parts = RE::calloc<RE::BGSHeadPart*>(front.size());  // the old array is left alone (a few bytes)
            std::copy(front.begin(), front.end(), parts);
            base->headParts = parts;
            base->numHeadParts = static_cast<std::int8_t>(front.size());
            if (!session) {
                return true;  // the player: her save keeps it
            }
            for (auto part : front) {
                HeadPartChanged(base, part);  // Done saves it into her preset (g_partsChanged)
            }
            SyncFaceLater();  // her parts into skee's preset in memory too
            return true;
        }

        // 0.4.129: the layer a tintInfo entry was saved from - her list's entry at its "index", if that layer's original
        // texture is a_baseKey (else null: a file saved from another actor's list order, e.g. a Lazy Followers preset).
        // Texture-only matching put a picked texture that is also another layer's own (WarPaint_03) on both layers.
        template <class Json>
        TintEntry* TintAtIndex(const Json& a_tint, const std::string& a_baseKey)
        {
            auto list = ShadowTints();
            if (!list || !a_tint.contains("index") || !a_tint["index"].is_number_unsigned()) {
                return nullptr;
            }
            const auto i = a_tint["index"].template get<std::uint32_t>();
            if (i >= list->size() || !(*list)[i] || !(*list)[i]->texture) {
                return nullptr;
            }
            auto       entry = (*list)[i];
            const auto it = g_texOrig.find(entry);
            const auto original = it != g_texOrig.end() ? it->second : TintTexture(entry);
            return TintKey(original.c_str()) == a_baseKey ? entry : nullptr;
        }

        // Session open: the tint list gets her preset's colours (tintInfo) - her real makeup / skin colour, which her
        // own tint layers don't have (Lazy Followers puts them on her face as the baked .dds only).
        void LoadPresetTints(const std::string& a_name)
        {
            try {
                std::ifstream in(PresetJslot(a_name));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (!root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
                    logger::info("RealMenu: preset {} has no tintInfo - tint list = its own tint layers", a_name);
                    return;
                }
                int matched = 0;
                for (const auto& tint : root["tintInfo"]) {
                    if (!tint.is_object() || !tint.contains("texture") || !tint.contains("color") || !tint["texture"].is_string()) {
                        continue;
                    }
                    // 0.4.129: its own layer by index first (a picked texture: the layer whose original is srmnpcBase)
                    const bool hasBase = tint.contains("srmnpcBase") && tint["srmnpcBase"].is_string();
                    const auto texture = tint["texture"].get<std::string>();
                    auto       entry = TintAtIndex(tint, TintKey(hasBase ? tint["srmnpcBase"].get<std::string>().c_str() : texture.c_str()));
                    if (entry && hasBase && TintKey(TintTexture(entry).c_str()) != TintKey(texture.c_str())) {
                        SetTintTexture(entry, texture, tint["srmnpcBase"].get<std::string>());
                    }
                    if (!entry) {
                        entry = FindTint(TintKey(texture.c_str()));
                    }
                    if (!entry && hasBase) {
                        // A Makeup texture picked in an earlier session (0.4.30): the entry with the original texture.
                        const auto base = tint["srmnpcBase"].get<std::string>();
                        if ((entry = FindTint(TintKey(base.c_str()))) != nullptr) {
                            SetTintTexture(entry, tint["texture"].get<std::string>(), base);
                        }
                    }
                    if (entry) {
                        const auto color = tint["color"].get<std::uint32_t>();
                        entry->red = static_cast<std::uint8_t>(color >> 16);
                        entry->green = static_cast<std::uint8_t>(color >> 8);
                        entry->blue = static_cast<std::uint8_t>(color);
                        entry->alpha = static_cast<float>(color >> 24) / 255.0f;
                        ++matched;
                    }
                }
                logger::info("RealMenu: {} of {} tints set from preset {} ({} in its tint list)", matched, root["tintInfo"].size(), a_name,
                    ShadowTints() ? ShadowTints()->size() : 0);
            } catch (const std::exception& e) {
                logger::warn("RealMenu: preset tints not read - {}", e.what());
            }
        }

        // "<file>.srmnpc.bak" next to a_file, made once (the original before our first write).
        void BackupOnce(const std::filesystem::path& a_file)
        {
            if (IsOwnLookFile(PathText(a_file.filename()))) {
                return;  // 0.4.98: our own preset (Reset NPC deletes it) - no backup
            }
            auto backup = a_file;
            backup = SideFile(backup, "bak");  // 0.4.262
            if (std::filesystem::exists(a_file) && !std::filesystem::exists(backup)) {
                std::filesystem::copy_file(a_file, backup);
            }
        }

        // Menu closing (redirects still on): if a colour changed, her face gets the live tint (the menu's tint render,
        // UpdatePlayerTints - her face in a session), skee's own tint export saves it as her preset's .dds (what Lazy
        // Followers puts on her face), and the colours go into the preset's tintInfo (skin tone = her body colour on load).
        void SaveTints(RE::Actor* a_npc)
        {
            const auto colors = ShadowColors();
            const bool coloursChanged = !colors.empty() && (colors != g_tintsAtOpen || g_makeupChanged);
            g_doneColoursChanged = coloursChanged;  // 0.4.204: FinishOwnPreset's baked-head mark
            bool       exportAnyway = false;  // 0.4.198
            // 0.4.260: also when her own preset of an earlier Done is loaded (g_lfPreset == g_ownPreset): a new version
            if ((g_lfPreset.empty() || g_lfPreset == g_ownPreset) && !g_ownPreset.empty() && (coloursChanged || g_sessionEdited)) {
                StartOwnPreset();  // 0.4.98: a default NPC's first edit (0.4.102: any edit) - her own preset from now on
                if (g_ownPresetNew && !coloursChanged) {
                    // 0.4.102: colours as they were - her current face tint file is the preset's .dds (no re-render).
                    std::string error;
                    if (Tint::ExportFaceTint(a_npc, PresetDds(g_ownPreset), error)) {
                        logger::info("RealMenu: its own preset's face tint = its current tint file (colours not edited)");
                    } else {
                        // 0.4.198 (user 2026-11-26: body-scale-only edits on Tuthul not kept, not Modified): in a session
                        // her face shows this plugin's own tint texture (not a file) - the copy failed and the whole own
                        // preset was removed at Done as incomplete. Now skee exports her live face tint, as for a colour edit.
                        logger::info("RealMenu: its face tint is not a file ({}) - skee exports its live face tint instead", error);
                        exportAnyway = !colors.empty();
                    }
                }
            }
            if (g_lfPreset.empty() || colors.empty() || (colors == g_tintsAtOpen && !g_makeupChanged && !exportAnyway)) {
                logger::info("RealMenu: colours {} - nothing saved",
                    !g_lfPreset.empty() || !g_ownPreset.empty() ? "unchanged" : "not kept (no preset possible: NPC made while playing)");
                return;
            }
            try {
                const auto jslot = PresetJslot(g_lfPreset);
                const auto dds = std::filesystem::path("Data/Textures/CharGen/Exported") / PathOf(g_lfPreset + ".dds");
                BackupOnce(jslot);
                BackupOnce(dds);

                // 0.4.159 (user video 2026-11-20 01-12-19: Redguard UBE face white with the PLAYER's blush after Done +
                // reopen): the 0.4.153 player repaint came right after her render, so skee's export below read the
                // player's colours into her .dds. The repaint waits until the export is done.
                // 0.4.161 (user video 2026-11-20 09-31-43: player's blush in her .dds again after a Done - 0.4.159 worked
                // in the 09:19 run, so timing): the GPU runs the export's work later in the frame; an at-once player
                // repaint could still come before it. The hold is let go 0.5 s later on the main thread, then the repaint.
                struct HoldRepaint  // released on every way out of this block
                {
                    HoldRepaint() { g_holdRepaint = true; }
                    ~HoldRepaint()
                    {
                        std::thread([]() {
                            std::this_thread::sleep_for(std::chrono::milliseconds(500));
                            SKSE::GetTaskInterface()->AddTask([]() {
                                g_holdRepaint = false;
                                RepaintPlayerTint();  // the player's own colours back on the shared target
                            });
                        }).detach();
                    }
                };
                std::optional<HoldRepaint> hold;
                hold.emplace();
                REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
                updatePlayerTints();
                LogFace(a_npc, "colours changed, live tint on her face");

                const auto skee = Skee::Base();
                // 0.4.247 (user: make the guard stronger, item 4): the look is the actor's original - its pre-made FaceGen
                // tint file is its face colour file, never a runtime render (a render of the record colours is darker:
                // Delphine 2026-11-28 23:27, 'face tint read fresh from' the exported render after Done)
                std::string originalWhy;
                std::string copyError;
                const bool  lookOriginal = LookIsOriginal(a_npc->GetActorBase(), &originalWhy, "Done tint export");
                const bool  copied = lookOriginal && Tint::ExportFaceTint(a_npc, dds, copyError, true);
                if (copied) {
                    logger::info("RealMenu: look original ({}) - its FaceGen tint file copied to {} (no render)", originalWhy, PathText(dds));
                    g_tintFileWritten = true;
                } else if (lookOriginal) {
                    logger::warn("RealMenu: look original but its FaceGen tint file could not be copied ({}) - skee exports the render", copyError);
                }
                if (copied) {
                    // its FaceGen tint is the file - no skee export
                } else if (std::string_view(Skee::Get().name ? Skee::Get().name : "") == "0.5.0") {
                    // 0.5.122 (1.7.104, user 2026-12-17: face pale after Done until Reset NPC; Frida): RaceMenu 0.5.0's
                    // SKSETaskExportTintMask::Run calls actor vfunc +0x380 (Get3D2) and casts it to BSFaceGenNiNode - always
                    // null, so it saved nothing; the old .dds came back on its face after Done. This plugin saves the face's
                    // tint texture itself (the same read-back as skee 0.4.20, which takes GetFaceNodeSkinned +0x308).
                    std::string saveError;
                    auto        f = FaceOf(a_npc);
                    auto        tint = f.mat && f.mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen ?
                                           static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture.get() :
                                           nullptr;
                    if (BakedTint::SaveTexture(tint, dds, saveError)) {
                        logger::info("RealMenu: head colour saved by this plugin to {} (RaceMenu 0.5.0's own export saves nothing)", PathText(dds));
                        g_tintFileWritten = true;
                    } else {
                        logger::warn("RealMenu: head colour not saved to {} - {}", PathText(dds), saveError);
                    }
                } else if (!skee || !Skee::CodeIs(Skee::Get().exportTintRun, Skee::Get().exportTintBytes)) {
                    logger::warn("RealMenu: skee64 tint export not found (not RaceMenu 0.4.20 / 0.4.16?) - head colour not saved");
                } else {
                    // SKSETaskExportTintMask: +8 folder, +0x10 file name (no .dds); Run saves *g_thePlayer's face tint.
                    struct ExportTask
                    {
                        void*       vtbl;
                        const char* folder;
                        const char* name;
                    } task{ nullptr, "Data\\Textures\\CharGen\\Exported\\", g_lfPreset.c_str() };
                    REL::Relocation<void (*)(ExportTask*)> run{ skee + Skee::Get().exportTintRun };
                    // 0.4.184 (user 2026-11-25 23:12: game froze here once, at Done after an Erin preset load - skee's export
                    // reads her face tint back from the GPU with DirectX::CaptureTexture on the game's immediate D3D11
                    // context, not thread-safe): a line before it, so a freeze shows where it stopped. 0.4.185: 0.4.184's
                    // own offset (CommonLib RendererData +0x2780) was wrong on 1.6.1170 and crashed - removed.
                    // 0.4.186 (REA 2026-11-26, re-notes 'Renderer lock'): the game's OWN lock / unlock functions are used -
                    // exe 0xE44550 / 0xE44570 = 'add rcx, 0x27F0; jmp Enter / LeaveCriticalSection' on the renderer
                    // (exe 0x32887C0 = CommonLib Renderer::GetSingleton, ID 411393); skee 0.4.20 takes the same lock
                    // (g_renderManager = exe + 0x32887C0, + 0x27F0) around its own D3D work. Bytes checked first.
                    auto       renderer = RE::BSGraphics::Renderer::GetSingleton();
                    const auto lockAt = Addr::Game(kRendererLock);
                    const auto unlockAt = Addr::Game(kRendererUnlock);
                    const auto lockBytes = Hex(Addr::Expect(kRendererLock, kRendererLockBytes));
                    const bool canLock = renderer && Addr::Supported() &&
                                         std::memcmp(reinterpret_cast<const void*>(lockAt), lockBytes.data(), lockBytes.size()) == 0 &&
                                         std::memcmp(reinterpret_cast<const void*>(unlockAt), lockBytes.data(), lockBytes.size()) == 0;
                    logger::info("RealMenu: its head colour export by skee starting ({})",
                        canLock ? "game renderer locked" : "renderer lock not as expected - without it");
                    if (canLock) {
                        REL::Relocation<void (*)(void*)> lock{ lockAt };
                        REL::Relocation<void (*)(void*)> unlock{ unlockAt };
                        lock(renderer);
                        run(&task);
                        unlock(renderer);
                    } else {
                        run(&task);
                    }
                    logger::info("RealMenu: head colour saved by skee to {}", PathText(dds));
                    g_tintFileWritten = true;
                }
                hold.reset();  // 0.4.159: export done - the player's repaint again (0.4.161: 0.5 s later)

                std::ifstream in(jslot);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
                    logger::info("RealMenu: {} has no tintInfo - colours not written there", PathText(jslot));
                    return;
                }
                int written = 0;
                for (auto& tint : root["tintInfo"]) {
                    if (tint.is_object() && tint.contains("texture") && tint["texture"].is_string()) {
                        // The entry: one whose original texture is this one's (Makeup texture picked), else by texture.
                        const auto key = TintKey(tint["texture"].get<std::string>().c_str());
                        const auto baseKey = tint.contains("srmnpcBase") && tint["srmnpcBase"].is_string() ?
                                                 TintKey(tint["srmnpcBase"].get<std::string>().c_str()) :
                                                 key;
                        // 0.4.129: its own layer by index first (Sapphire: WarPaint_03 picked on layer 11 also coloured
                        // the race's own WarPaint_03 layer 13 - matched by texture)
                        TintEntry*  entry = TintAtIndex(tint, baseKey);
                        std::string original;
                        if (entry) {
                            if (const auto it = g_texOrig.find(entry); it != g_texOrig.end()) {
                                original = it->second;
                            }
                        }
                        for (const auto& [e, orig] : g_texOrig) {
                            if (entry) {
                                break;  // found by index
                            }
                            if (TintKey(orig.c_str()) == baseKey) {
                                entry = static_cast<TintEntry*>(e);
                                original = orig;
                                break;
                            }
                        }
                        if (!entry) {
                            entry = FindTint(key);
                        }
                        if (entry) {
                            tint["color"] = TintColor(entry);
                            if (!original.empty() && entry->texture) {
                                tint["texture"] = entry->texture->textureName.c_str();
                                if (!tint.contains("srmnpcBase")) {
                                    tint["srmnpcBase"] = original;
                                }
                            }
                            ++written;
                        }
                    }
                }
                // 0.4.141 (Ciel Erin -> Nord + Done: '0 colours written', the reload put her old Erin colours on the Nord
                // head - white marks, darker skin): her race / sex changed in the session -> the file's entries belong to
                // the old list; tintInfo is written new from her list now (skee's layout: color, index, texture; a
                // swapped Makeup texture keeps its original in srmnpcBase).
                if (auto list = ShadowTints(); list && (g_shadowRace != g_openRace || g_shadowFemale != g_openFemale)) {
                    auto fresh = nlohmann::ordered_json::array();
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
                        fresh.push_back(std::move(tint));
                    }
                    logger::info("RealMenu: its race / sex changed in the session ({} -> {}) - tintInfo written new from its {} layers",
                        g_openRace ? g_openRace->GetFormEditorID() : "?", g_shadowRace ? g_shadowRace->GetFormEditorID() : "?", fresh.size());
                    root["tintInfo"] = std::move(fresh);
                    written = static_cast<int>(root["tintInfo"].size());
                }
                std::ofstream out(jslot, std::ios::trunc);
                out << root.dump(3);
                logger::info("RealMenu: {} colours written to {}", written, PathText(jslot));
            } catch (const std::exception& e) {
                logger::warn("RealMenu: colours not saved - {}", e.what());
            }
        }

        // 0.5.31 (user 2026-12-09: a preset saved on Eudora in the Presets tab ('Test NPC') loaded back everything but the
        // makeup - its tintInfo was null): skee's SaveJsonPreset writes tints only for the player (its own tint list); in an
        // NPC session the actor's colours are the session list. After the real save they go into the file in skee's layout
        // (color, index, texture) - a picked Makeup texture as its texture + srmnpcBase = the layer's original (read by
        // LoadPresetTints / the Presets load). Only in an NPC session; a_path as RaceMenu gave it (relative to the game's
        // folder or to Data).
        void SessionTintsIntoPreset(const char* a_path)
        {
            auto list = g_active && g_opened ? ShadowTints() : nullptr;
            if (!list || !a_path) {
                return;
            }
            std::filesystem::path path = PathOf(a_path);
            if (!std::filesystem::exists(path) && std::filesystem::exists(std::filesystem::path("Data") / path)) {
                path = std::filesystem::path("Data") / path;
            }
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
            // 0.5.114: RaceMenu 0.5.0 - a std::mutex, locked / unlocked with skee's own _Mtx_lock / _Mtx_unlock (static CRT).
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
            // 0.4.20: under its SimpleLock; 0.4.16 (SE) has none (0.5.109)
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
        // 0.4.177 (user 2026-11-23: brow colour not the preset's on a default NPC): her hair colour too - skee's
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
                out << root.dump(3);
                logger::info("RealMenu: hair colour {:06X} written to {}", value, PathText(jslot));
            } catch (const std::exception& e) {
                logger::warn("RealMenu: hair colour not saved - {}", e.what());
            }
        }

        // 0.4.266 (user video 2026-12-02 19-52-48, log 19:53:19: Delphine's hair black 6 s after Done): a default NPC with NO
        // hair colour form (her colour is baked into her FaceGen head, mesh tint B8B0A0) got an own preset without
        // actor.hairColor; skee's mapped preset then recolours every HairTint part on each head build from hairColor 0 =
        // black (skee PresetInterface.cpp: tint = hairColor / 255 * 2). Now the colour her hair shows is written in skee's
        // scale (mesh tint / 2) - the actor block is made if missing (weight = hers, as skee's own save writes it).
        // 0.5.41: the colour the actor's hair shows now in skee's / the menu's scale (first HairTint mesh tint / 2) - for
        // an actor with no hair colour form (none = no HairTint mesh on the face). Main thread.
        std::optional<std::uint32_t> ShownHairColor(RE::Actor* a_npc)
        {
            auto                         node = a_npc ? a_npc->GetFaceNode() : nullptr;
            std::optional<std::uint32_t> value;
            if (!node) {
                return value;
            }
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                    const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                    auto half = [](float v) { return static_cast<std::uint32_t>(std::clamp(v * 255.0f / 2.0f + 0.5f, 0.0f, 255.0f)); };
                    value = half(c.red) << 16 | half(c.green) << 8 | half(c.blue);
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return value;
        }

        // 0.4.266: an actor with no hair colour form gets its shown hair colour written into its own look file a_name.
        void KeepShownHairColor(RE::Actor* a_npc, const std::string& a_name)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            if (!base || (base->headRelatedData && base->headRelatedData->hairColor)) {
                return;  // a colour form: skee's own save already wrote it
            }
            const auto value = ShownHairColor(a_npc);  // 0.5.41: shared with FillMakeupList
            if (!value) {
                return;
            }
            try {
                const auto    jslot = PresetJslot(a_name);
                std::ifstream in(jslot);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object()) {
                    return;
                }
                if (!root.contains("actor") || !root["actor"].is_object()) {
                    root["actor"] = { { "weight", base->weight } };
                }
                if (root["actor"].contains("hairColor")) {
                    return;
                }
                root["actor"]["hairColor"] = *value;
                std::ofstream out(jslot, std::ios::trunc);
                out << root.dump(3);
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
                const auto local = static_cast<RE::FormID>(std::stoul(id.substr(bar + 1), nullptr, 16));
                return RE::TESDataHandler::GetSingleton()->LookupForm<RE::BGSHeadPart>(local, id.substr(0, bar));
            } catch (...) {
                return nullptr;
            }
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
            // 0.5.109: 0.4.16's native jumps to OverlayInterface::AddOverlays (Skee.cpp).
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

        // 0.5.109: skee's preset save and the code ref beside it are there (RaceMenu 0.4.20 or 0.4.16).
        bool SkeeSaveFound()
        {
            const auto& sk = Skee::Get();
            return Skee::CodeIs(sk.presetRef, sk.presetRefBytes) && Skee::CodeIs(sk.saveJson, sk.saveJsonBytes);
        }

        // 0.5.109: skee's SaveJsonPreset of a_actor into a_path (Data\...). 0.4.20 takes the actor. 0.4.16 (SE) saves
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
            // 0.5.112 (user crash 2026-12-16 09:45, SE: Delacourt Breton -> Erin, Done -> skee64+621EB in the tint loop):
            // SaveLook runs after the session patches are undone, so the loop read the NPC as a PlayerCharacter. The
            // loop jump (the set's only e9 replacement) is put on for this call when it is not on, then taken off again.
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
            if (!loopOn) {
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
            if (!loopOn) {
                const auto orig = Hex(loop->bytes);
                REL::safe_write(skee + loop->rva, orig.data(), orig.size());
            }
            return false;
        }

        // Menu closed (redirects undone): her whole look (head parts, overlays, transforms, body morphs, face morphs,
        // hair colour) into her preset's .jslot with skee's own save; the file's tintInfo (her colours, SaveTints) is
        // kept - skee writes tints only for the player (0.4.28).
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
                const auto    jslot = PresetJslot(g_lfPreset);
                std::ifstream in(jslot);
                auto          old = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!old.is_object()) {
                    logger::warn("RealMenu: {} not readable - look not saved", PathText(jslot));
                    return;
                }
                BackupOnce(jslot);
                ClearRaceOverlay(a_npc->GetActorBase(), "Done");  // 0.4.143: skee's save reads the overlay parts while set
                const auto path = std::format("Data\\SKSE\\Plugins\\CharGen\\Exported\\{}.jslot", g_lfPreset);
                if (SkeeSaveJson(path, a_npc)) {
                    logger::warn("RealMenu: skee could not write {} - look not saved", path);
                    return;
                }
                std::ifstream again(jslot);
                auto          root = again ? nlohmann::ordered_json::parse(again, nullptr, false) : nlohmann::ordered_json();
                again.close();
                if (!root.is_object()) {
                    std::ofstream out(jslot, std::ios::trunc);  // skee's file unreadable: the old one back
                    out << old.dump(3);
                    logger::warn("RealMenu: skee's {} not readable - old preset kept", PathText(jslot));
                    return;
                }
                // From skee's save: what the menu edits on the actor. Everything else stays the preset's (0.4.29).
                // 0.4.98: our own new preset (stub with tintInfo only): skee's whole save + the stub's tintInfo.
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
                    auto parts = nlohmann::ordered_json::array();
                    for (auto entry : result["headParts"]) {
                        auto part = PresetPart(entry);
                        auto real = part ? ErinRealPartOf(part) : nullptr;
                        if (part && !real) {
                            continue;  // an Erin runtime copy that can't be traced back
                        }
                        if (part && real != part) {
                            entry["formId"] = real->GetFormID();
                            entry["formIdentifier"] = FormIdentifier(real);
                        }
                        parts.push_back(std::move(entry));
                    }
                    result["headParts"] = std::move(parts);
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
                const int swapped = whole ? 0 : SwapHeadParts(result);  // 0.4.142: skee's save has her parts as they are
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
                // 0.5.15: a default NPC's own look file keeps its OBody sliders from before its first edit (Reset NPC)
                if (!g_ownPreset.empty() && g_obodyAtOpen.is_array()) {
                    result["srmnpcOBody"] = g_obodyAtOpen;
                }
                // 0.5.26: its baked colours baseline (replacer colours file + its layers on its own race / sex) stays with its
                // look - a later session on that race / sex (also after a round trip) draws edits on top of the file again
                if (!g_ownPreset.empty()) {
                    if (auto baked = BakedTint::Saved(); baked.is_object()) {
                        result["srmnpcBakedTint"] = std::move(baked);
                    } else {
                        result.erase("srmnpcBakedTint");
                    }
                    // 0.5.29: its baked FaceGen textures (put back after every runtime build of its head)
                    if (auto textures = BakedTexturesJson(); textures.is_object()) {
                        result["srmnpcBakedTextures"] = std::move(textures);
                    } else {
                        result.erase("srmnpcBakedTextures");
                    }
                }
                // 0.5.92: its eye placement (WriteShape) stays in its look over a Done that rebuilt the file. 0.5.95 (user
                // 2026-12-11: TW3 eyes too high after Done; log: no placement after the Done at 08:54:05): each Done writes a NEW
                // version (SRMNPC_<name>~1...) - the placement comes from the version this Done replaces (g_ownPresetOld)
                if (!result.contains("srmnpcEyePlacement")) {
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
                // 0.5.39: the body colour matched to its colours file comes back after a load (skee sets the Skin Tone's)
                // 0.5.68 (user video 2026-12-10 23-32-02, Bothela Breton -> Argonian: pale Breton body after Done until RaceMenu
                // opened again): only when it is still on the race + sex that colour was matched on
                if (!g_ownPreset.empty() && g_bodyFromFaceActor == a_npc->GetFormID() && a_npc->GetRace() == g_bodyFromFaceRace &&
                    a_npc->GetActorBase() && a_npc->GetActorBase()->IsFemale() == g_bodyFromFaceFemale) {
                    result["srmnpcBodyColor"] = std::format("{:06X}", g_bodyFromFace);
                } else {
                    result.erase("srmnpcBodyColor");
                }
                // 0.4.280 (user: Sven Nord M -> Breton F lost both in a new game): a default NPC's own look file keeps the
                // sex + race it was made on (PutLookSexRace puts them back). Every Done goes through here.
                if (auto base = a_npc->GetActorBase(); base && a_npc->GetRace() && !g_ownPreset.empty()) {
                    result["srmnpcSexRace"] = { { "female", base->IsFemale() }, { "race", FormKey(a_npc->GetRace()) } };
                    logger::info("RealMenu: own look made on {} {}", base->IsFemale() ? "female" : "male", a_npc->GetRace()->GetFormEditorID());
                }
                std::ofstream out(jslot, std::ios::trunc);
                out << result.dump(3);
                out.close();
                BakedTexturesForget();  // 0.5.29: the look files are read again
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
            // 0.4.260: an own preset of an earlier Done -> this Done writes a new version, the old one stays until it is on
            g_ownPresetOld.clear();
            {
                std::lock_guard lock(g_ownLookLock);
                if (g_ownLookFiles.contains(OwnStem(g_ownPreset))) {
                    g_ownPresetOld = g_ownPreset;
                }
            }
            if (!g_ownPresetOld.empty()) {
                g_ownPreset = NextOwnName(SessionNpc().get(), g_ownPresetOld);
                if (g_ownPreset == g_ownPresetOld) {
                    g_ownPresetOld.clear();
                }
            } else if (UsedThisRun(g_ownPreset)) {  // 0.5.21: a new preset whose name this game run wrote before (Reset NPC deleted it)
                const auto used = g_ownPreset;
                g_ownPreset = NextOwnName(SessionNpc().get(), used);
                logger::info("RealMenu: own preset name {} was written earlier in this game run - {} used instead", used, g_ownPreset);
            }
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownNamesUsed.insert(Lower(OwnStem(g_ownPreset)));
            }
            try {
                auto          tints = nlohmann::ordered_json::array();
                std::uint32_t index = 0;
                for (auto tint : *list) {
                    if (tint && tint->texture) {
                        const auto it = g_texOrig.find(tint);  // a Makeup texture picked: the entry keeps its original key
                        tints.push_back({ { "color", TintColor(tint) }, { "index", index },
                            { "texture", it != g_texOrig.end() ? it->second : std::string(tint->texture->textureName.c_str()) } });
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
                    prev = SideFile(prev, "prev");  // 0.4.262
                    if (std::filesystem::exists(file, ec)) {
                        std::filesystem::copy_file(file, prev, std::filesystem::copy_options::overwrite_existing, ec);
                    } else {
                        std::filesystem::remove(prev, ec);
                    }
                }
                nlohmann::ordered_json root{ { "srmnpc", "ShowRaceMenu NPC: own look of a default NPC" }, { "tintInfo", tints } };
                std::ofstream          out(jslot, std::ios::trunc);
                out << root.dump(3);
                out.close();
                g_lfPreset = g_ownPreset;
                g_ownPresetNew = true;
                logger::info("RealMenu: its own preset {} started ({} colours)", g_ownPreset, tints.size());
            } catch (const std::exception& e) {
                logger::warn("RealMenu: its own preset not started - {}", e.what());
            }
        }

        // 0.5.22 (user video 2026-12-05 11-01-11, Carlotta / Northbourne: bald after Done): skee's LoadCharacterEx of the own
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
                // 0.5.62 (user videos 2026-12-10 14-16-15 / 14-21-35, Nyrified Riverwood Delphine: other hair / face after Done):
                // its record lists NYRHairLineFemaleStraight itself, a part flagged 'extra' (no main part carries it) - skee's
                // load drops every extra-flagged part, so the head was not its plugin's any more (runtime head, not its baked
                // one). Such a part, listed on its own and gone after the load, goes back on.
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
            if (back == 0) {
                return 0;
            }
            auto parts = RE::calloc<RE::BGSHeadPart*>(now.size());  // a new array (the current one is skee's)
            for (std::size_t i = 0; i < now.size(); ++i) {
                parts[i] = now[i];
            }
            a_npc->headParts = parts;
            a_npc->numHeadParts = static_cast<std::int8_t>(now.size());
            a_npc->AddChange(RE::TESNPC::ChangeFlags::kFace);
            logger::info("RealMenu: {} - {} head part(s) its look load dropped put back:{}", a_npc->GetName(), back, names);
            return back;
        }

        // 0.5.23 / 0.5.24 (user: replacer NPCs, plan B - 'freely edit them'; video 11-46-03: 0.5.23 kept nothing - the hair was
        // changed in the session, so the head was a runtime build already at Done): a replacer's head shape is sculpted into
        // its FaceGen file only; the head the game builds from the record (part change, Done) lost it.
        //  - While its baked FaceGen head shows in a session, its FaceGen base vertices (FOD: the file's shape + the
        //    session's slider edits) are kept up to date (1 s after the baked head loads, 0.3 s after each face slider / Weight).
        //  - Its first runtime head build: sculpt = kept baked - runtime, per part (shape name = head part editor ID, same
        //    vertex count). In the session it is added onto every runtime head's FOD (face node refreshed) - the shape stays.
        //  - Done: the sculpt goes into its own look (skee jslot morphs.sculpt, added to skee's own; host = the part's tri
        //    path, skee GetHostByPart); the look's load gives skee the sculpt for every later head build. Done while the
        //    baked head still shows: computed after the look's runtime build, written, look loaded again.
        // 0.5.32: a shape's FaceGen base vertices + its local transform (to its parent, the face node).
        struct FodShape
        {
            std::vector<RE::NiPoint3> verts;
            RE::NiTransform           local;
            // 0.5.13 (user 2026-12-07, Serana Re-Imagined teeth outside the lips after a hair change): head parts are skinned -
            // the game places their vertices with the head bone's skin-to-bone transform, not the shape's local one. Kept
            // when the shape is skinned to 'NPC Head [Head]' (else its first bone).
            RE::NiTransform           bind;
            bool                      hasBind = false;
            const void*               fod = nullptr;  // 0.5.90: its FOD extra data block
        };
        using FodMap = std::unordered_map<std::string, FodShape>;

        // 0.5.13: a_geo's skin-to-bone transform of the head bone (its first bone if no head bone). False if not skinned.
        bool HeadBind(RE::BSGeometry* a_geo, RE::NiTransform& a_out)
        {
            auto skin = a_geo ? a_geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
            auto data = skin ? skin->skinData.get() : nullptr;
            if (!data || !data->boneData || data->bones == 0 || !skin->bones) {
                return false;
            }
            std::uint32_t pick = 0;
            for (std::uint32_t i = 0; i < data->bones; ++i) {
                if (auto bone = skin->bones[i]; bone && bone->name == "NPC Head [Head]") {
                    pick = i;
                    break;
                }
            }
            a_out = data->boneData[pick].skinToBone;
            return true;
        }

        // 0.5.92 (user video 2026-12-11 08-15-12, Eudora: Hiraya HE-B-*L / TW3 / GSPoses eyes still too high - split eyes / own
        // eyeball meshes with other vertex counts, and no fix at all on a runtime head after a Done): the baked eye's placement
        // as points (a rebuilt eye's vertices in head-bone space, else local) with each point's move to the baked eye. Every
        // vertex of ANY eye shape (eyes parts + their extra parts) takes the move of its nearest point. Saved in the look file
        // ('srmnpcEyePlacement', with the race + sex it was measured on) - runtime heads after Done / in the world get it too.
        struct EyePoint
        {
            RE::NiPoint3 pos;
            RE::NiPoint3 move;
        };
        struct EyePlacement
        {
            std::vector<EyePoint> points;
            bool                  bound = false;  // points in head-bone space (skinned shapes)
            std::uint32_t         race = 0;       // race + sex it was measured on (0 = any)
            bool                  female = false;
        };

        struct ShapeKeep
        {
            struct Part
            {
                std::string                                         host;
                std::size_t                                         vertices = 0;
                std::vector<std::pair<std::uint32_t, RE::NiPoint3>> deltas;
                int                                                 type = -1;  // 0.5.89: head part type (eyes / brows go on any part of it)
            };
            RE::TESNPC*                                                 base = nullptr;
            RE::ActorHandle                                             actor;
            FodMap                                                      baked;     // latest baked FOD per shape
            std::unordered_map<std::string, int>                        bakedTypes;  // 0.5.89: baked shape name -> its head part type
            std::map<std::pair<int, std::size_t>, Part>                 typed;       // 0.5.90: eyes / brows (type, vertices) -> shape, any part
            std::set<const void*>                                       bakedFods;   // 0.5.90: FOD blocks of the baked head (never moved)
            EyePlacement                                                eyes;        // 0.5.92: eye placement (any eye mesh)
            bool                                                        computed = false;
            std::unordered_map<std::string, Part>                       parts;     // shape name -> sculpt
            std::string                                                 donePreset;  // Done with the baked head on
            std::set<const void*>                                       injected;  // FOD blocks the sculpt was added to
        };
        std::optional<ShapeKeep> g_shape;  // main thread

        // FaceGen base vertices (FOD extra data: vertices +0x18, count +0x24) of every shape of a_actor's face, by name.
        FodMap FodShapes(RE::Actor* a_actor)
        {
            FodMap out;
            auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
            if (!node) {
                return out;
            }
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto fod = a_geo->GetExtraData("FOD");
                if (fod && !a_geo->name.empty()) {
                    const auto bytes = reinterpret_cast<std::byte*>(fod);
                    const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
                    const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
                    if (verts && count > 0 && count < 500000) {
                        auto& shape = out[a_geo->name.c_str()];
                        shape.verts.assign(verts, verts + count);
                        shape.local = a_geo->local;  // 0.5.32
                        shape.hasBind = HeadBind(a_geo, shape.bind);  // 0.5.13
                        shape.fod = fod;
                    }
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return out;
        }

        // skee's sculpt host of a part (SculptData::GetHostByPart): its chargen tri, else its morph tri, else its race tri.
        std::string SculptHost(RE::BGSHeadPart* a_part)
        {
            using M = RE::BGSHeadPart::MorphIndices;
            for (auto i : { M::kChargenMorph, M::kDefaultMorph, M::kRaceMorph }) {
                const char* path = a_part ? a_part->morphs[i].GetModel() : nullptr;
                if (path && *path) {
                    return path;
                }
            }
            return {};
        }

        // 0.5.90: a_from's shape minus a_to's - compared in the head bone's space when both are skinned (0.5.13), else through
        // their local transforms (0.5.32) - turned back into a_to's own axes. a_largest = the biggest move.
        ShapeKeep::Part ShapeDelta(const FodShape& a_from, const FodShape& a_to, const std::string& a_host, int a_type, float& a_largest, bool& a_bound)
        {
            a_bound = a_from.hasBind && a_to.hasBind;
            const auto& fromT = a_bound ? a_from.bind : a_from.local;
            const auto& toT = a_bound ? a_to.bind : a_to.local;
            const auto  back = toT.rotate.Transpose();
            const float scale = toT.scale != 0.0f ? toT.scale : 1.0f;
            ShapeKeep::Part p{ a_host, a_from.verts.size(), {}, a_type };
            a_largest = 0.0f;
            for (std::size_t v = 0; v < a_from.verts.size() && v < a_to.verts.size() && v < 65536; ++v) {
                const auto d = (back * (fromT * a_from.verts[v] - toT * a_to.verts[v])) / scale;
                if (std::abs(d.x) >= 0.0005f || std::abs(d.y) >= 0.0005f || std::abs(d.z) >= 0.0005f) {
                    p.deltas.emplace_back(static_cast<std::uint32_t>(v), d);
                    a_largest = std::max({ a_largest, std::abs(d.x), std::abs(d.y), std::abs(d.z) });
                }
            }
            return p;
        }

        // 0.5.90: an eyes / brows part type
        bool EyesOrBrows(int a_type)
        {
            using HT = RE::BGSHeadPart::HeadPartType;
            return a_type == static_cast<int>(HT::kEyes) || a_type == static_cast<int>(HT::kEyebrows);
        }

        // 0.5.92: the eye placement of a_runtime (a rebuilt eye) -> a_baked (the same mesh, baked) for a_actor's race + sex.
        EyePlacement EyePlacementOf(const FodShape& a_baked, const FodShape& a_runtime, RE::Actor* a_actor)
        {
            EyePlacement out;
            out.bound = a_baked.hasBind && a_runtime.hasBind;
            const auto& bt = out.bound ? a_baked.bind : a_baked.local;
            const auto& rt = out.bound ? a_runtime.bind : a_runtime.local;
            for (std::size_t v = 0; v < a_baked.verts.size() && v < a_runtime.verts.size(); ++v) {
                const auto pos = rt * a_runtime.verts[v];
                out.points.push_back({ pos, bt * a_baked.verts[v] - pos });
            }
            auto base = a_actor ? a_actor->GetActorBase() : nullptr;
            out.race = a_actor && a_actor->GetRace() ? a_actor->GetRace()->GetFormID() : 0;
            out.female = base && base->IsFemale();
            return out;
        }

        // 0.5.92: names of a_base's eye shapes - its eyes parts and their extra parts.
        std::set<std::string> EyeShapeNames(RE::TESNPC* a_base)
        {
            std::set<std::string> out;
            using HT = RE::BGSHeadPart::HeadPartType;
            for (std::int8_t i = 0; a_base && a_base->headParts && i < a_base->numHeadParts; ++i) {
                auto part = a_base->headParts[i];
                if (!part || part->type.get() != HT::kEyes) {
                    continue;
                }
                if (const char* id = part->GetFormEditorID(); id && *id) {
                    out.insert(id);
                }
                for (auto extra : part->extraParts) {
                    if (const char* id = extra ? extra->GetFormEditorID() : nullptr; id && *id) {
                        out.insert(id);
                    }
                }
            }
            return out;
        }

        // 0.5.126 (user 2026-12-17, 1.7.104: CTD at Done on Serana with Anima Nera - crash-2026-12-17-04-15-10: in the face
        // node update 439970 (AE 432550), 437050 casts a morphed shape with vfunc 0x60 AsDynamicTriShape and locks +0x168 of
        // the result - null for Anima Nera's static BSTriShape head 'AnimaNeraSerana_Head1' (FOD + FMD)). The update runs
        // only when every shape with face morph data (FMD) is a BSDynamicTriShape; else skipped (logged once per node).
        bool FaceNodeUpdate(void* a_faceNode)
        {
            auto node = static_cast<RE::NiAVObject*>(a_faceNode);
            if (!node) {
                return false;
            }
            std::string bad;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                if (a_geo->GetExtraData("FMD") && !a_geo->AsDynamicTriShape()) {
                    bad = a_geo->name.empty() ? std::string("?") : std::string(a_geo->name.c_str());
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            if (!bad.empty()) {
                static std::set<const void*> logged;
                if (logged.insert(node).second) {
                    logger::info("RealMenu: face shape update skipped - its morphed shape {} is not a dynamic mesh (the game's update would crash)", bad);
                }
                return false;
            }
            using Update_t = void (*)(void*, bool);
            reinterpret_cast<Update_t>(Addr::Game(kFaceNodeUpdate))(node, true);
            return true;
        }

        void ShapeLater(int a_ms, std::function<void()> a_fn);  // below

        std::unordered_map<const void*, RE::NiPoint3> g_eyesPlaced;  // 0.5.92: FOD block -> its first vertex once placed (main thread)

        // 0.5.92: a_actor's eye shapes moved by a_place (each vertex by its nearest point, within 5 units), each FOD block once
        // (a_skip: blocks never moved - the baked head's own). Main thread. Returns the shapes moved.
        int PlaceEyes(RE::Actor* a_actor, const EyePlacement& a_place, const std::set<const void*>* a_skip)
        {
            auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
            auto base = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!node || !base || a_place.points.empty() ||
                (a_place.race && (!a_actor->GetRace() || a_actor->GetRace()->GetFormID() != a_place.race || base->IsFemale() != a_place.female))) {
                return 0;
            }
            const auto names = EyeShapeNames(base);
            int        shapes = 0;
            std::size_t moved = 0;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto fod = a_geo->GetExtraData("FOD");
                if (!fod || a_geo->name.empty() || !names.contains(a_geo->name.c_str()) || (a_skip && a_skip->contains(fod))) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto bytes = reinterpret_cast<std::byte*>(fod);
                const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
                const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
                if (!verts || count == 0 || count > 100000) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (const auto done = g_eyesPlaced.find(fod); done != g_eyesPlaced.end() && done->second == verts[0]) {
                    return RE::BSVisit::BSVisitControl::kContinue;  // placed already
                }
                RE::NiTransform bind;
                const bool      hasBind = HeadBind(a_geo, bind);
                if (hasBind != a_place.bound) {
                    return RE::BSVisit::BSVisitControl::kContinue;  // another space than the points
                }
                const auto& t = hasBind ? bind : a_geo->local;
                const auto  back = t.rotate.Transpose();
                const float scale = t.scale != 0.0f ? t.scale : 1.0f;
                for (std::uint32_t v = 0; v < count; ++v) {
                    const auto p = t * verts[v];
                    const EyePoint* best = nullptr;
                    float           bestD = 25.0f;  // 5 units
                    for (const auto& e : a_place.points) {
                        const auto  d = e.pos - p;
                        const float dd = d.x * d.x + d.y * d.y + d.z * d.z;
                        if (dd < bestD) {
                            bestD = dd;
                            best = &e;
                        }
                    }
                    if (best) {
                        verts[v] += (back * best->move) / scale;
                        ++moved;
                    }
                }
                g_eyesPlaced[fod] = verts[0];
                ++shapes;
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            if (shapes > 0) {
                FaceNodeUpdate(node);
                logger::info("RealMenu: {} - its baked eye placement put on {} eye shape(s) ({} vertices)", a_actor->GetDisplayFullName(), shapes, moved);
            }
            return shapes;
        }

        // 0.5.92: the eye placement as look file JSON.
        nlohmann::ordered_json EyePlacementJson(const EyePlacement& a_place)
        {
            auto points = nlohmann::ordered_json::array();
            for (const auto& e : a_place.points) {
                points.push_back({ e.pos.x, e.pos.y, e.pos.z, e.move.x, e.move.y, e.move.z });
            }
            return { { "bound", a_place.bound }, { "race", a_place.race }, { "female", a_place.female }, { "points", std::move(points) } };
        }

        // 0.5.92: a_actor's saved eye placement (its own look file, read again when the file changed). nullptr = none.
        const EyePlacement* SavedEyePlacement(RE::Actor* a_actor)
        {
            struct Saved
            {
                std::filesystem::file_time_type time;
                EyePlacement                    place;
            };
            static std::unordered_map<std::string, Saved> cache;  // look file -> its placement (main thread)
            const auto name = a_actor ? OwnPresetName(a_actor) : std::string();
            if (name.empty()) {
                return nullptr;
            }
            const auto      path = PresetJslot(name);
            std::error_code ec;
            const auto      time = std::filesystem::last_write_time(path, ec);
            if (ec) {
                return nullptr;
            }
            const auto key = PathText(path);
            auto       it = cache.find(key);
            if (it == cache.end() || it->second.time != time) {
                Saved saved{ time, {} };
                try {
                    std::ifstream in(path);
                    const auto    root = nlohmann::json::parse(in, nullptr, false);
                    if (root.is_object() && root.contains("srmnpcEyePlacement") && root["srmnpcEyePlacement"].is_object()) {
                        const auto& e = root["srmnpcEyePlacement"];
                        saved.place.bound = e.value("bound", false);
                        saved.place.race = e.value("race", 0u);
                        saved.place.female = e.value("female", false);
                        if (e.contains("points") && e["points"].is_array()) {
                            for (const auto& q : e["points"]) {
                                if (q.is_array() && q.size() == 6) {
                                    saved.place.points.push_back({ { q[0].get<float>(), q[1].get<float>(), q[2].get<float>() },
                                        { q[3].get<float>(), q[4].get<float>(), q[5].get<float>() } });
                                }
                            }
                        }
                    }
                } catch (...) {
                    saved.place.points.clear();
                }
                it = cache.insert_or_assign(key, std::move(saved)).first;
            }
            return it->second.place.points.empty() ? nullptr : &it->second.place;
        }

        // 0.5.92: main thread - a_handle's saved eye placement onto its runtime head (a_tries left, 100 ms apart while its
        // eye shapes are not on yet). Not while the session keeps its baked head's own placement (InjectShape does it).
        void EyesFromLook(RE::ActorHandle a_handle, int a_tries)
        {
            auto actor = a_handle.get();
            auto base = actor ? actor->GetActorBase() : nullptr;
            if (!actor || !base || !actor->Is3DLoaded() || (g_shape && g_shape->base == base && !g_shape->eyes.points.empty())) {
                return;
            }
            const auto* place = SavedEyePlacement(actor.get());
            if (!place) {
                return;
            }
            const auto names = EyeShapeNames(base);
            bool       present = false;
            if (auto node = actor->GetFaceNode()) {
                RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                    if (!a_geo->name.empty() && names.contains(a_geo->name.c_str()) && a_geo->GetExtraData("FOD")) {
                        present = true;
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            if (!present) {
                if (a_tries > 0) {
                    ShapeLater(100, [a_handle, a_tries]() { EyesFromLook(a_handle, a_tries - 1); });
                }
                return;
            }
            PlaceEyes(actor.get(), *place, nullptr);
        }

        // Its head is the baked FaceGen head now (HeadBuild hook).
        bool BakedShownNow(RE::TESNPC* a_base)
        {
            std::lock_guard lock(g_bakedShownLock);
            return a_base && g_bakedShown.contains(a_base);
        }

        // Main thread: a_actor's baked head shape kept (only while its baked head shows and nothing is computed yet).
        // 0.5.66: returns how many vertices moved since the last snapshot (-1 = not taken).
        long long ShapeSnapshot(RE::Actor* a_actor)
        {
            auto base = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!base || !BakedShownNow(base)) {
                return -1;
            }
            if (!g_shape || g_shape->base != base) {
                g_shape = ShapeKeep{};
                g_shape->base = base;
            }
            if (g_shape->computed) {
                return -1;
            }
            auto shapes = FodShapes(a_actor);
            if (shapes.empty()) {
                static bool logged = false;
                if (!std::exchange(logged, true)) {
                    logger::info("RealMenu: {} - its baked FaceGen head has no FaceGen base vertices (FOD) - its shape can't be kept",
                        a_actor->GetDisplayFullName());
                }
                return -1;
            }
            long long changed = 0;
            for (const auto& [name, shape] : shapes) {
                const auto old = g_shape->baked.find(name);
                if (old == g_shape->baked.end() || old->second.verts.size() != shape.verts.size()) {
                    changed += static_cast<long long>(shape.verts.size());
                    continue;
                }
                for (std::size_t v = 0; v < shape.verts.size(); ++v) {
                    const auto d = shape.verts[v] - old->second.verts[v];
                    if (std::abs(d.x) >= 0.0005f || std::abs(d.y) >= 0.0005f || std::abs(d.z) >= 0.0005f) {
                        ++changed;
                    }
                }
            }
            const bool first = g_shape->baked.empty();
            g_shape->actor = a_actor->GetHandle();
            g_shape->baked = std::move(shapes);
            if (first) {
                for (const auto& [name, shape] : g_shape->baked) {  // 0.5.90
                    g_shape->bakedFods.insert(shape.fod);
                }
            }
            for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {  // 0.5.89: its baked parts' types
                if (auto part = base->headParts[i]; part && part->GetFormEditorID() && *part->GetFormEditorID()) {
                    g_shape->bakedTypes[part->GetFormEditorID()] = static_cast<int>(part->type.underlying());
                }
            }
            if (first) {
                logger::info("RealMenu: {} - its baked FaceGen head shape kept ({} shapes) - becomes a sculpt if its head is rebuilt",
                    a_actor->GetDisplayFullName(), g_shape->baked.size());
            }
            return changed;
        }

        // a_fn on the main thread after a_ms.
        void ShapeLater(int a_ms, std::function<void()> a_fn)
        {
            std::thread([a_ms, fn = std::move(a_fn)]() mutable {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddTask(std::move(fn));
            }).detach();
        }

        // The sculpt added onto a_actor's runtime head (each FOD block once), face node refreshed.
        void InjectShape(RE::Actor* a_actor)
        {
            auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
            if (!g_shape || !node) {
                return;
            }
            int shapes = 0;
            // 0.5.89: shape name -> head part type of its current parts (an eye picked later gets the eye part's shape)
            std::unordered_map<std::string, int> types;
            if (auto base = a_actor->GetActorBase()) {
                for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
                    if (auto part = base->headParts[i]; part && part->GetFormEditorID() && *part->GetFormEditorID()) {
                        types[part->GetFormEditorID()] = static_cast<int>(part->type.underlying());
                    }
                }
            }
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto fod = a_geo->GetExtraData("FOD");
                auto it = fod && !a_geo->name.empty() ? g_shape->parts.find(a_geo->name.c_str()) : g_shape->parts.end();
                const ShapeKeep::Part* part = it != g_shape->parts.end() ? &it->second : nullptr;
                if (!part && fod && !a_geo->name.empty() && !g_shape->bakedFods.contains(fod)) {  // 0.5.90: eyes / brows of any part
                    const auto t = types.find(a_geo->name.c_str());
                    const auto count = *reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::byte*>(fod) + 0x24);
                    if (t != types.end() && EyesOrBrows(t->second)) {
                        if (const auto k = g_shape->typed.find({ t->second, count }); k != g_shape->typed.end()) {
                            part = &k->second;
                        }
                    }
                }
                if (!part || g_shape->injected.contains(fod)) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto bytes = reinterpret_cast<std::byte*>(fod);
                const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
                const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
                if (!verts || count != part->vertices) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                for (const auto& [index, delta] : part->deltas) {
                    verts[index] += delta;
                }
                g_shape->injected.insert(fod);
                ++shapes;
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            if (shapes > 0) {
                FaceNodeUpdate(node);
                logger::info("RealMenu: {} - its FaceGen head shape put on its rebuilt head ({} shapes)", a_actor->GetDisplayFullName(), shapes);
            }
            PlaceEyes(a_actor, g_shape->eyes, &g_shape->bakedFods);  // 0.5.92: any eye shape
        }

        // The sculpt into a_name's look file, added to the sculpt skee wrote there. False = nothing written.
        bool WriteShape(const std::string& a_name)
        {
            if (!g_shape || (g_shape->parts.empty() && g_shape->typed.empty() && g_shape->eyes.points.empty())) {
                return false;
            }
            try {
                const auto    path = PresetJslot(a_name);
                std::ifstream in(path);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object()) {
                    return false;
                }
                if (!root.contains("morphs") || !root["morphs"].is_object()) {
                    root["morphs"] = nlohmann::ordered_json::object();
                }
                auto& morphs = root["morphs"];
                const int div = morphs.value("sculptDivisor", 10000) > 0 ? morphs.value("sculptDivisor", 10000) : 10000;
                // host -> index -> (x, y, z) in 1 / div units; skee's own sculpt (Sculpt tab) first
                std::map<std::string, std::pair<std::size_t, std::map<std::uint32_t, std::array<std::int64_t, 3>>>> hosts;
                if (morphs.contains("sculpt") && morphs["sculpt"].is_array()) {
                    for (const auto& h : morphs["sculpt"]) {
                        auto& entry = hosts[h.value("host", std::string())];
                        entry.first = h.value("vertices", std::size_t(0));
                        if (h.contains("data") && h["data"].is_array()) {
                            for (const auto& d : h["data"]) {
                                if (d.is_array() && d.size() >= 4) {
                                    entry.second[d[0].get<std::uint32_t>()] = { d[1].get<std::int64_t>(), d[2].get<std::int64_t>(), d[3].get<std::int64_t>() };
                                }
                            }
                        }
                    }
                }
                std::size_t moved = 0;
                std::vector<const ShapeKeep::Part*> all;  // 0.5.90: + the eyes / brows shapes
                for (const auto& [name, part] : g_shape->parts) {
                    all.push_back(&part);
                }
                std::set<std::string> typedHosts;
                for (const auto& [key, part] : g_shape->typed) {
                    if (typedHosts.insert(part.host).second) {
                        all.push_back(&part);
                    }
                }
                for (const auto* pp : all) {
                    const auto& part = *pp;
                    auto&       entry = hosts[part.host];
                    entry.first = std::max(entry.first, part.vertices);
                    for (const auto& [index, delta] : part.deltas) {
                        auto& v = entry.second[index];
                        v[0] += std::llround(delta.x * div);
                        v[1] += std::llround(delta.y * div);
                        v[2] += std::llround(delta.z * div);
                        ++moved;
                    }
                }
                auto sculpt = nlohmann::ordered_json::array();
                for (const auto& [host, entry] : hosts) {
                    if (host.empty()) {
                        continue;
                    }
                    auto data = nlohmann::ordered_json::array();
                    for (const auto& [index, v] : entry.second) {
                        data.push_back({ index, v[0], v[1], v[2] });
                    }
                    sculpt.push_back({ { "host", host }, { "vertices", entry.first }, { "data", std::move(data) } });
                }
                morphs["sculptDivisor"] = div;
                morphs["sculpt"] = std::move(sculpt);
                root["srmnpcSculptFromFaceGen"] = true;
                if (!g_shape->eyes.points.empty()) {
                    root["srmnpcEyePlacement"] = EyePlacementJson(g_shape->eyes);  // 0.5.92
                }
                const auto text = root.dump(3);
                std::ofstream out(path, std::ios::trunc);
                out << text;
                logger::info("RealMenu: {} - its FaceGen head shape written as sculpt ({} parts, {} vertices)", a_name, all.size(), moved);
                return true;
            } catch (const std::exception& e) {
                logger::warn("RealMenu: {} - FaceGen shape not written as sculpt ({})", a_name, e.what());
                return false;
            }
        }

        // Main thread, after a runtime head build of the kept NPC (a_tries left, 300 ms apart): the sculpt computed
        // (first time), then put on the session head / written into the look made at Done.
        void ShapeAfterRuntimeBuild(int a_tries)
        {
            auto actor = g_shape ? g_shape->actor.get() : RE::NiPointer<RE::Actor>();
            auto base = actor ? actor->GetActorBase() : nullptr;
            if (!g_shape || !base || base != g_shape->base || (!g_active && g_shape->donePreset.empty())) {
                return;
            }
            auto now = BakedShownNow(base) || !actor->Is3DLoaded() ? decltype(FodShapes(nullptr)){} : FodShapes(actor.get());
            if (now.empty()) {
                if (a_tries > 0) {
                    ShapeLater(100, [a_tries]() { ShapeAfterRuntimeBuild(a_tries - 1); });  // 0.5.25: was 300 ms
                }
                return;
            }
            // 0.5.70 (user video 2026-12-10 23-53-50, Delphine Breton -> Argonian -> Breton: face distorted after the way back):
            // a runtime head of another race has none of the baked head's parts - 0.5.24 computed '0 vertices differ' on the
            // Argonian head and never again. Computed only on a head that has one of the baked head's shapes.
            if (!g_shape->computed && std::ranges::none_of(g_shape->baked, [&](const auto& b) { return now.contains(b.first); })) {
                return;
            }
            if (!g_shape->computed) {
                g_shape->computed = true;
                std::size_t moved = 0;
                std::string list;
                std::set<std::string> hosts;
                const auto            eyeNames = EyeShapeNames(base);  // 0.5.93
                for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
                    auto        part = base->headParts[i];
                    const char* id = part ? part->GetFormEditorID() : nullptr;
                    const auto  host = SculptHost(part);
                    if (!id || !*id || host.empty() || hosts.contains(host)) {
                        continue;
                    }
                    auto       from = g_shape->baked.find(id);
                    const auto to = now.find(id);
                    if (to == now.end()) {
                        continue;
                    }
                    // 0.5.89 (live 2026-12-11, Chooey's Eudora: a picked eye sat 0.61 higher / 4 % narrower than its baked eye -
                    // Chooey's own eye mesh is not installed, only the baked head has its placement): an eyes / brows part with
                    // no baked shape of its own name is compared with the baked shape of the same part type and vertex count
                    const auto type = static_cast<int>(part->type.underlying());
                    using HT = RE::BGSHeadPart::HeadPartType;
                    if (from == g_shape->baked.end() && (type == static_cast<int>(HT::kEyes) || type == static_cast<int>(HT::kEyebrows))) {
                        for (auto b = g_shape->baked.begin(); b != g_shape->baked.end(); ++b) {
                            const auto t = g_shape->bakedTypes.find(b->first);
                            if (t != g_shape->bakedTypes.end() && t->second == type && b->second.verts.size() == to->second.verts.size() && !now.contains(b->first)) {
                                logger::info("RealMenu: part {}: no baked shape of its own - compared with the baked {} ({}, same part type)", id, b->first,
                                    b->second.verts.size());
                                from = b;
                                break;
                            }
                        }
                    }
                    if (from == g_shape->baked.end()) {
                        continue;
                    }
                    if (from->second.verts.size() != to->second.verts.size()) {
                        logger::info("RealMenu: part {}: FaceGen shape {} vertices, runtime {} - its shape not kept", id, from->second.verts.size(),
                            to->second.verts.size());
                        continue;
                    }
                    // 0.5.32 (user video 2026-12-05 18-15-24: Adrianne's teeth gone after Done) / 0.5.13: compared on the face node
                    // (head bone space when skinned), the difference turned back into the runtime shape's own axes (ShapeDelta)
                    float largest = 0.0f;
                    bool  bound = false;
                    auto  p = ShapeDelta(from->second, to->second, host, type, largest, bound);
                    logger::info("RealMenu: part {}: FaceGen shape vs runtime shape up to {:.2f} units ({} vertices moved, {} space)", id, largest,
                        p.deltas.size(), bound ? "head bone" : "local");  // 0.5.13
                    if (largest > 5.0f) {  // a sculpt moves a face a little; more = not the same mesh / placement
                        logger::info("RealMenu: part {}: FaceGen shape moved up to {:.1f} units from its runtime shape - not a sculpt, its shape not kept", id,
                            largest);
                        continue;
                    }
                    if (p.deltas.empty()) {
                        continue;
                    }
                    moved += p.deltas.size();
                    list += std::format(" {}({})", id, p.deltas.size());
                    hosts.insert(host);
                    if (type == static_cast<int>(RE::BGSHeadPart::HeadPartType::kEyes)) {  // 0.5.92: as points, for any eye mesh
                        if (g_shape->eyes.points.empty()) {
                            g_shape->eyes = EyePlacementOf(from->second, to->second, actor.get());
                        }
                        continue;
                    }
                    // 0.5.93 (user video 2026-12-11 08-39-47: eyes wrong again after Done; log: '_GSLeftBlind(88)' in the sculpt):
                    // an eye part's EXTRA part (GSPoses' / Hiraya's other eye, TW3 lashes: type misc) is an eye shape too - the
                    // placement moves it; in the skee sculpt as well it moved twice after Done
                    if (eyeNames.contains(id)) {
                        continue;
                    }
                    if (EyesOrBrows(type)) {  // 0.5.90: kept for any brows part of its vertex count
                        g_shape->typed.try_emplace({ type, p.vertices }, std::move(p));
                        continue;
                    }
                    g_shape->parts.emplace(id, std::move(p));
                }
                g_shape->baked.clear();
                if (moved < 20) {
                    g_shape->parts.clear();
                    logger::info("RealMenu: {} - its runtime head has its FaceGen head's shape ({} vertices differ) - no sculpt needed",
                        actor->GetDisplayFullName(), moved);
                } else {
                    logger::info("RealMenu: {} - its FaceGen head shape vs its runtime head: {} vertices differ:{}", actor->GetDisplayFullName(), moved, list);
                }
            }
            if (g_shape->parts.empty() && g_shape->typed.empty() && g_shape->eyes.points.empty()) {  // 0.5.90 / 0.5.92
                return;
            }
            if (g_active) {
                InjectShape(actor.get());
                Probe::HeapCheck("after InjectShape");  // 0.5.28
                return;
            }
            InjectShape(actor.get());  // 0.5.25: its face shows the shape now, before the look's reload
            const auto name = std::exchange(g_shape->donePreset, std::string());
            if (WriteShape(name)) {
                g_shape.reset();
                ApplyOwnLook(actor.get(), name, "its FaceGen head shape as sculpt");
            }
        }

        // 0.5.90 (user video 2026-12-11 07-55-01: 0.5.89 changed nothing - an Eye Color change swaps only the eye part onto the
        // BAKED head (ChangeHeadPart + the face's part update), the head is not rebuilt, so ShapeAfterRuntimeBuild never ran):
        // main thread, after an eyes / brows part change on the kept NPC in a session (a_tries left, 150 ms apart while the new
        // part's 3D is not on yet). The new part (not one of the baked head's shapes) is compared with the baked shape of the
        // same part type + vertex count once; that shape then goes on every such part (InjectShape).
        void ShapeOnPartSwap(int a_tries)
        {
            auto actor = g_shape ? g_shape->actor.get() : RE::NiPointer<RE::Actor>();
            auto base = actor ? actor->GetActorBase() : nullptr;
            if (!g_active || !g_shape || !base || base != g_shape->base || !actor->Is3DLoaded()) {
                return;
            }
            const auto now = FodShapes(actor.get());
            bool       waiting = false;
            for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
                auto        part = base->headParts[i];
                const char* id = part ? part->GetFormEditorID() : nullptr;
                const int   type = part ? static_cast<int>(part->type.underlying()) : -1;
                if (!id || !*id || !EyesOrBrows(type)) {
                    continue;
                }
                const auto to = now.find(id);
                if (to == now.end()) {
                    waiting = true;  // its 3D is not on the face yet
                    continue;
                }
                const bool eyes = type == static_cast<int>(RE::BGSHeadPart::HeadPartType::kEyes);
                if (g_shape->bakedFods.contains(to->second.fod) || (eyes && !g_shape->eyes.points.empty()) ||
                    (!eyes && g_shape->typed.contains({ type, to->second.verts.size() }))) {
                    continue;  // the baked part itself / its shape known already
                }
                const FodShape* from = nullptr;
                std::string     fromName;
                for (const auto& [name, shape] : g_shape->baked) {
                    const auto t = g_shape->bakedTypes.find(name);
                    if (t != g_shape->bakedTypes.end() && t->second == type && shape.verts.size() == to->second.verts.size() &&
                        g_shape->bakedFods.contains(shape.fod)) {
                        from = &shape;
                        fromName = name;
                        break;
                    }
                }
                if (!from) {
                    continue;
                }
                float largest = 0.0f;
                bool  bound = false;
                auto  p = ShapeDelta(*from, to->second, SculptHost(part), type, largest, bound);
                logger::info("RealMenu: part {} picked - compared with the baked {}: up to {:.2f} units ({} vertices moved, {} space)", id, fromName,
                    largest, p.deltas.size(), bound ? "head bone" : "local");
                if (largest > 5.0f || p.deltas.empty()) {
                    continue;
                }
                if (eyes) {  // 0.5.92: as points - any eye mesh picked later
                    g_shape->eyes = EyePlacementOf(*from, to->second, actor.get());
                    continue;
                }
                g_shape->typed.try_emplace({ type, p.vertices }, std::move(p));
            }
            if (waiting && a_tries > 0) {
                ShapeLater(16, [a_tries]() { ShapeOnPartSwap(a_tries - 1); });  // 0.5.91: next frame (was 150 ms)
                return;
            }
            InjectShape(actor.get());
        }

        // HeadBuild hook (any thread): a_npc's head was built at runtime / loaded baked.
        void ShapeOnHeadBuild(RE::TESNPC* a_npc, bool a_baked)
        {
            SKSE::GetTaskInterface()->AddTask([a_npc, a_baked]() {
                if (a_baked) {
                    if (g_active) {  // the session head loaded baked: its shape kept once it is shown
                        ShapeLater(1000, []() {
                            if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                                ShapeSnapshot(npc.get());
                                BakedTexturesSnapshot(npc.get());  // 0.5.29
                            }
                        });
                    }
                    return;
                }
                if (g_shape && g_shape->base == a_npc && (g_shape->computed || !g_shape->baked.empty())) {
                    ShapeLater(100, []() { ShapeAfterRuntimeBuild(30); });  // 0.5.25: was 300 ms x 10
                }
                // 0.5.92: its saved eye placement onto the runtime head (after Done, in the world) - every loaded actor of it
                if (auto lists = RE::ProcessLists::GetSingleton()) {
                    for (auto& h : lists->highActorHandles) {
                        if (auto a = h.get(); a && a->GetActorBase() == a_npc) {
                            ShapeLater(100, [h]() { EyesFromLook(h, 30); });
                        }
                    }
                }
            });
        }

        // Done (its new own look written, before it goes on): the sculpt into the look; or, its baked head still on, the
        // look's runtime build computes it. a_bakedStays: its baked head stays (nothing rebuilt).
        void ShapeAtDone(RE::Actor* a_npc, const std::string& a_name, bool a_bakedStays)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            if (!g_shape || g_shape->base != base || a_bakedStays) {
                g_shape.reset();
                return;
            }
            if (g_shape->computed) {
                WriteShape(a_name);
                g_shape.reset();
                return;
            }
            // 0.5.65 (Frida 2026-12-10, Delphine EXPR_Aah): RaceMenu's extra sliders (Expressions etc.) morph the baked head's
            // FOD through skee (TRIFile::Apply), not the game's face slider push that retakes the snapshot - the snapshot
            // missed them and the sculpt (baked - runtime) held each one negated. Retaken now, its baked head still on.
            const auto moved = ShapeSnapshot(a_npc);
            logger::info("RealMenu: {} - baked head shape at Done: {}", a_npc->GetDisplayFullName(),
                moved < 0 ? std::string("not retaken (its head is not the baked one now)") : std::format("retaken, {} vertices moved since the last one", moved));
            if (!g_shape || g_shape->base != base || g_shape->baked.empty()) {
                g_shape.reset();
                return;
            }
            g_shape->actor = a_npc->GetHandle();
            g_shape->donePreset = a_name;  // its look's runtime build computes and writes it
        }

        // 0.5.39: after its own look went on - the body colour Done matched to its colours file ('srmnpcBodyColor') back on
        // (skee's load gave it the Skin Tone's). Main thread.
        void BodyColorFromLook(RE::Actor* a_npc, const std::string& a_name)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            if (!base) {
                return;
            }
            try {
                std::ifstream in(PresetJslot(a_name));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (!root.is_object() || !root.contains("srmnpcBodyColor") || !root["srmnpcBodyColor"].is_string()) {
                    return;
                }
                const auto rgb = static_cast<std::uint32_t>(std::stoul(root["srmnpcBodyColor"].get<std::string>(), nullptr, 16));
                base->bodyTintColor.red = static_cast<std::uint8_t>(rgb >> 16);
                base->bodyTintColor.green = static_cast<std::uint8_t>(rgb >> 8);
                base->bodyTintColor.blue = static_cast<std::uint8_t>(rgb);
                a_npc->UpdateSkinColor();
                logger::info("RealMenu: {} - body colour {:06X} from its look (matched to its colours file)", a_npc->GetDisplayFullName(), rgb);
            } catch (const std::exception&) {
            }
        }

        // 0.4.98: her own preset put on her like Lazy Followers does (CharGen.LoadCharacterEx, flags 0 = face): skee maps
        // it to her base (its .dds on every head build), sets her body colour from its Skin Tone and rebuilds her head.
        // 0.4.99: Papyrus not ready yet (loading screen): tried again every 2 s, up to 15 times.
        // 0.4.280: a_rebuild = the actor is rebuilt once the look is on (its sex / race was just put back: skee's load sets
        // the new race + sex's head parts on the record, they only show after a rebuild).
        void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why, int a_try, bool a_rebuild = false)
        {
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownLookApplied.insert(a_name);
            }
            DetachTemplateFace(a_npc, "its own look goes on");
            PrepareBakedHair(a_npc);  // 0.5.69: before the load's runtime head build  // 0.4.215: a template face is the template's again after a load
            // 0.4.229 (user screenshot 2026-11-28, Delphine in a new game: no face paint though her look file has Face [Ovl0]):
            // skee's overlay set lives in the save's co-save - a new game / older save has no paint shapes for her. Added
            // before the preset load, whose rebuild then installs them with her paint overrides.
            AddSkeeOverlays(a_npc);
            const std::string why(a_why);
            DropShiftedSculpt(PresetJslot(a_name), a_name);  // 0.5.32
            // 0.5.22: its parts before the load (parts the load drops go back on after it; not after a sex / race put-back)
            std::vector<RE::BGSHeadPart*> before;
            if (auto base = a_npc->GetActorBase(); base && base->headParts && !a_rebuild) {
                before.assign(base->headParts, base->headParts + std::max<std::int8_t>(0, base->numHeadParts));
            }
            const bool        ok = Papyrus::GameReady() &&
                            Papyrus::CallStatic("CharGen", "LoadCharacterEx", [a_name, why, a_rebuild, before, handle = a_npc->GetHandle()](const Papyrus::Variable& a_v) {
                                logger::info("RealMenu: own look {} put on it ({}) - CharGen.LoadCharacterEx returned {}", a_name, why,
                                    a_v.IsBool() ? (a_v.GetBool() ? "true" : "false") : "?");
                                {
                                    std::lock_guard lock(g_ownLookLock);
                                    g_ownLookDone.insert(a_name);
                                }
                                if (auto actor = handle.get()) {
                                    if (a_rebuild && actor->Is3DLoaded()) {
                                        logger::info("RealMenu: {} rebuilt with its look's sex / race head parts", actor->GetDisplayFullName());
                                        actor->DoReset3D(true);
                                    } else if (PutBackLostParts(actor->GetActorBase(), before) > 0 && actor->Is3DLoaded()) {
                                        actor->DoReset3D(true);  // 0.5.22: its hair (etc.) shown again
                                    }
                                    // 0.5.41 (user video 2026-12-10 05-40-42: game froze right after this line's log): this
                                    // callback runs on the Papyrus VM thread - the skin colour update is 3D work, so it goes to
                                    // the main thread
                                    SKSE::GetTaskInterface()->AddTask([handle = actor->GetHandle(), a_name]() {
                                        if (auto a = handle.get()) {
                                            BodyColorFromLook(a.get(), a_name);  // 0.5.39
                                        }
                                    });
                                    ReapplyPaintsLater(actor.get());  // 0.4.117: the preset recoloured her skin + paints
                                    PartTexturesLater(actor->GetHandle(), 1000);  // 0.4.238: after skee's head rebuild
                                }
                            // 0.4.230 (user: still no face paint in a new game): flags 0 = face only - her jslot's paint /
                            // skin overrides were never put on (a normal save had them in skee's co-save). 1 = overrides,
                            // 8 = skin overrides (skee ApplyTypes); body morphs / transforms stay as they are.
                            }, a_npc, a_npc->GetRace(), RE::BSFixedString(a_name), std::int32_t(1 | 8));
            if (ok) {
                return;
            }
            if (a_try >= 15) {
                std::lock_guard lock(g_ownLookLock);
                g_ownLookApplied.erase(a_name);  // her next 3D load tries again
                logger::warn("RealMenu: own look {} - CharGen.LoadCharacterEx could not be called in 30 s", a_name);
                return;
            }
            std::thread([handle = a_npc->GetHandle(), a_name, why, a_try, a_rebuild]() {
                std::this_thread::sleep_for(std::chrono::seconds(2));
                SKSE::GetTaskInterface()->AddTask([handle, a_name, why, a_try, a_rebuild]() {
                    auto npc = handle.get();
                    if (!npc || g_active) {
                        std::lock_guard lock(g_ownLookLock);
                        g_ownLookApplied.erase(a_name);
                        return;
                    }
                    ApplyOwnLook(npc.get(), a_name, why, a_try + 1, a_rebuild);
                });
            }).detach();
        }

        // 0.4.187: an NPC's race-overlay head part list (left by TESNPC::SetRace on a race change) erased through the game's
        // setter - while it has parts, the head build uses them, not the record's own head parts. 0.4.280: shared with
        // the own look's sex / race put-back.
        void EraseOverlayParts(RE::TESNPC* a_npc, std::string_view a_who)
        {
            if (const auto overlays = a_npc ? a_npc->GetNumBaseOverlays() : 0; overlays > 0) {
                const auto at = Addr::Game(kSetBaseOverlays);
                const auto bytes = Hex(Addr::Expect(kSetBaseOverlays, kSetBaseOverlaysBytes));
                if (Addr::Supported() && std::memcmp(reinterpret_cast<const void*>(at), bytes.data(), bytes.size()) == 0) {
                    REL::Relocation<void (*)(RE::TESNPC*, RE::BGSHeadPart**, std::uint32_t)> setOverlays{ at };
                    setOverlays(a_npc, nullptr, 0);
                    logger::info("RealMenu: {} [{:08X}] - its race-overlay head part list ({} parts, left by a race change) erased: {} now",
                        a_who, a_npc->GetFormID(), overlays, a_npc->GetNumBaseOverlays());
                } else {
                    logger::warn("RealMenu: {} - its race-overlay head part list ({} parts) not erased: the game's setter is not as expected",
                        a_who, overlays);
                }
            }
        }

        // 0.5.44 (user screenshot 2026-12-05: Delphine reset from male -> female body + head, but big hands / feet and the
        // male idle): a sex change outside the menu kept the old sex's skeleton - our rebuild (DoReset3D) remakes head /
        // body / parts on the loaded skeleton. The menu's ChangeSex (952380) asks the game for a new skeleton with
        // 711AC0(process, 0x20) = AIProcess::Set3DUpdateFlag(kSkeleton) (verified: middleHigh +0x311 |= flag), done at
        // the actor's next update. Same call here. Main thread.
        // 0.5.6 (user video 2026-12-06 02-11-54, crash-2026-12-06-02-13-19: Reset NPC on Balgruuf ON HIS THRONE -> crash in
        // his physics character controller, Character update 37348+0x1279, the moment the new skeleton was built): the menu
        // always stands an actor up first (StandUp, 0.4.246); outside it a seated / sleeping / furniture actor got its
        // skeleton rebuilt in place. Now it is taken out of the furniture first and the skeleton is asked for 1 s later,
        // only if it is standing then (else skipped: its next 3D load builds the right one).
        void NewSkeletonForSex(RE::Actor* a_actor, std::string_view a_why)
        {
            auto process = a_actor ? a_actor->GetActorRuntimeData().currentProcess : nullptr;
            if (!process || !process->middleHigh) {
                return;  // not loaded: its next 3D load builds the right skeleton anyway
            }
            auto ask = [why = std::string(a_why)](RE::Actor* a_npc) {
                auto proc = a_npc->GetActorRuntimeData().currentProcess;
                if (!proc || !proc->middleHigh) {
                    return;
                }
                if (a_npc->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
                    logger::info("RealMenu: {} - still seated / in furniture, no new skeleton now ({}; its next 3D load builds it)",
                        a_npc->GetDisplayFullName(), why);
                    return;
                }
                proc->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kSkeleton);
                logger::info("RealMenu: {} - a new skeleton asked for ({}: the sex changed outside the menu)", a_npc->GetDisplayFullName(), why);
            };
            const auto state = a_actor->AsActorState()->GetSitSleepState();
            if (state == RE::SIT_SLEEP_STATE::kNormal) {
                ask(a_actor);
                return;
            }
            a_actor->StopInteractingQuick(true);
            logger::info("RealMenu: {} was seated / sleeping / in furniture (state {}) - stood up, new skeleton in 1 s", a_actor->GetDisplayFullName(),
                static_cast<int>(state));
            std::thread([handle = a_actor->GetHandle(), ask]() {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                SKSE::GetTaskInterface()->AddTask([handle, ask]() {
                    if (auto npc = handle.get()) {
                        ask(npc.get());
                    }
                });
            }).detach();
        }

        // 0.4.280 (user 2026-12-03, Sven M -> F, new game with 'Keep Modified NPC into a New Save': female look on the male
        // plugin Sven): a look file has no sex / race (skee's format) - the change was only in the old save. Done writes
        // 'srmnpcSexRace' {female, race}; here the actor gets that sex + race back (kept in the save) when it has another.
        // Main thread. True if anything changed. Files from before 0.4.280 have no field: nothing changes.
        bool PutLookSexRace(RE::Actor* a_npc, const std::string& a_name)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            if (!base) {
                return false;
            }
            bool               female = false;
            RE::TESRace*       race = nullptr;
            RE::BGSTextureSet* faceSet = nullptr;
            try {
                std::ifstream in(PresetJslot(a_name));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (!root.is_object() || !root.contains("srmnpcSexRace") || !root["srmnpcSexRace"].is_object()) {
                    return false;
                }
                const auto& m = root["srmnpcSexRace"];
                female = m.value("female", false);
                race = FormOfKey<RE::TESRace>(m.value("race", std::string()));
                if (root.contains("actor") && root["actor"].is_object()) {
                    faceSet = FormOfKey<RE::BGSTextureSet>(root["actor"].value("headTexture", std::string()));
                }
            } catch (const std::exception&) {
                return false;
            }
            bool changed = false;
            if (base->IsFemale() != female) {
                logger::info("RealMenu: {} [{:08X}] - own look {} was made {}: sex {} -> {}", a_npc->GetDisplayFullName(), a_npc->GetFormID(),
                    a_name, female ? "female" : "male", base->IsFemale() ? "female" : "male", female ? "female" : "male");
                if (female) {
                    base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                } else {
                    base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                }
                base->AddChange(RE::TESNPC::ChangeFlags::kGender);
                NewSkeletonForSex(a_npc, "own look");  // 0.5.44
                changed = true;
            }
            if (race && a_npc->GetRace() != race) {
                logger::info("RealMenu: {} [{:08X}] - own look {} was made on {}: race {} -> {}", a_npc->GetDisplayFullName(), a_npc->GetFormID(),
                    a_name, race->GetFormEditorID(), a_npc->GetRace() ? a_npc->GetRace()->GetFormEditorID() : "none", race->GetFormEditorID());
                a_npc->SwitchRace(race, false);
                changed = true;
            }
            if (race && base->race != race) {  // as SetRecordRace (0.4.152): the record's race too
                base->race = race;
                changed = true;
            }
            if (changed) {
                base->AddChange(RE::TESNPC::ChangeFlags::kRace);
                // 4th test (user 2026-12-03 21:28): head male-looking until RaceMenu opened - its face texture set stayed
                // the plugin's male one (skee's LoadCharacterEx does not set it; the menu sets the race default at open)
                if (faceSet && base->headRelatedData && base->headRelatedData->faceDetails != faceSet) {
                    logger::info("RealMenu: {} - face texture set {:08X} -> {:08X} (its look file's)", a_npc->GetDisplayFullName(),
                        base->headRelatedData->faceDetails ? base->headRelatedData->faceDetails->GetFormID() : 0, faceSet->GetFormID());
                    base->headRelatedData->faceDetails = faceSet;
                    base->AddChange(RE::TESNPC::ChangeFlags::kFace);
                }
            }
            return changed;
        }

        // 0.4.280 (user video 2026-12-03 21-28-22: Sven's hair went blonde after a Done in a new game): the look file's hair
        // colour is only painted on by skee - the record kept its plugin colour form, which RaceMenu shows and Done wrote
        // into the file. The record gets the file's colour (our own colour form) when its colour form differs.
        void PutLookHairColor(RE::Actor* a_npc, const std::string& a_name)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            auto head = base ? base->headRelatedData : nullptr;
            if (!head || !head->hairColor) {
                return;  // no colour form (0.4.266: colour baked in the head) - skee's mapped preset colours the hair
            }
            std::uint32_t value = 0;
            try {
                std::ifstream in(PresetJslot(a_name));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (!root.is_object() || !root.contains("actor") || !root["actor"].is_object() || !root["actor"].contains("hairColor") ||
                    !root["actor"]["hairColor"].is_number_unsigned()) {
                    return;
                }
                value = root["actor"]["hairColor"].get<std::uint32_t>() & 0xFFFFFF;
            } catch (const std::exception&) {
                return;
            }
            const auto& c = head->hairColor->color;
            const auto  now = static_cast<std::uint32_t>(c.red) << 16 | static_cast<std::uint32_t>(c.green) << 8 | static_cast<std::uint32_t>(c.blue);
            if (now == value) {
                return;
            }
            auto form = NpcHairForm(base);
            if (!form) {
                return;
            }
            form->color.red = static_cast<std::uint8_t>(value >> 16);
            form->color.green = static_cast<std::uint8_t>(value >> 8);
            form->color.blue = static_cast<std::uint8_t>(value);
            form->color.alpha = 0;
            head->hairColor = form;
            base->AddChange(RE::TESNPC::ChangeFlags::kFace);
            logger::info("RealMenu: {} - hair colour {:06X} -> {:06X} (its look file's)", a_npc->GetDisplayFullName(), now, value);
        }

        void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why)
        {
            PutLookHairColor(a_npc, a_name);
            if (!PutLookSexRace(a_npc, a_name)) {
                ApplyOwnLook(a_npc, a_name, a_why, 0);
                return;
            }
            // 0.4.280: as Reset NPC (0.4.150) - the game gets 1 s to finish the switch, then the race overlay goes and the
            // look goes on; the actor is rebuilt after it (1st try rebuilt BEFORE the look: user 2026-12-03, Sven's head stayed
            // male - the record still had the male Nord head parts; skee's load swaps them). Its 3D load in between skips the look.
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownLookApplied.insert(a_name);
            }
            std::thread([handle = a_npc->GetHandle(), a_name, why = std::string(a_why)]() {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                SKSE::GetTaskInterface()->AddTask([handle, a_name, why]() {
                    auto npc = handle.get();
                    if (!npc || g_active) {
                        std::lock_guard lock(g_ownLookLock);
                        g_ownLookApplied.erase(a_name);  // her next 3D load tries again
                        return;
                    }
                    ClearRaceOverlay(npc->GetActorBase(), "own look's sex / race put back");
                    // 3rd test (user 2026-12-03 21:17: head still male): SwitchRace's race-overlay part list (male Nord
                    // parts) still built the head - erased, so the head comes from the record's parts skee's load sets
                    EraseOverlayParts(npc->GetActorBase(), npc->GetDisplayFullName());
                    RaceSwitch::ErinReverify(npc.get(), "own look's sex / race put back");
                    ApplyOwnLook(npc.get(), a_name, why + ", after its sex / race", 0, true);
                });
            }).detach();
        }

        // 0.4.98, Done (after her rebuild was asked for): a new own preset goes on her with skee (mapped preset) - or,
        // if a save step failed, its half-made files are removed (an incomplete preset would load as a blank look).
        void FinishOwnPresetNow(RE::Actor* a_npc, const std::string& a_name, bool a_ddsWritten, const std::string& a_old = {});

        // 0.4.251 (user 2026-11-29 09:20: High Elf brown / black face after Done; log 'incomplete (no face tint file ...dds)'
        // while a .dds of that minute was in Overwrite): skee's tint export writes the .dds a moment AFTER this check ran.
        // A colour export started this Done -> wait for its file (100 ms steps, 3 s max) before checking.
        void FinishOwnPreset(RE::Actor* a_npc)
        {
            if (!std::exchange(g_ownPresetNew, false)) {
                return;
            }
            const auto name = g_ownPreset;
            const auto old = std::exchange(g_ownPresetOld, std::string());  // 0.4.260: the version this Done replaces
            if (!g_tintFileWritten || FileReadable(PresetDds(name))) {
                FinishOwnPresetNow(a_npc, name, g_tintFileWritten, old);
                return;
            }
            const auto handle = a_npc ? a_npc->GetHandle() : RE::ActorHandle();
            g_ownFinishPending = name;  // 0.4.258: a reopen on this actor waits for this finish (Open)
            g_ownFinishActor = a_npc ? a_npc->GetFormID() : 0;
            g_ownFinishNow = false;
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownTrusted.insert(name);  // 0.4.259: skee's export ran this Done - a reopen during the wait finds the preset
                g_ownLookDone.erase(name);  // set again when this Done's LoadCharacterEx answers (OpenAfterOwnPreset waits on it)
            }
            std::thread([handle, name, old]() {
                int waited = 0;
                // 0.5.25: 1 s at most (skee's export ran in this Done; the menu's colours stay on until the file is), and the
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
        // 0.4.260: a_old = the own preset version this Done replaces: its files go once the new one is complete; kept (and
        // still hers) when the new one is not.
        void FinishOwnPresetNow(RE::Actor* a_npc, const std::string& a_name, bool a_ddsWritten, const std::string& a_old)
        {
            const auto name = a_name;
            if (a_ddsWritten) {
                std::lock_guard lock(g_ownLookLock);
                g_ownTrusted.insert(name);  // 0.4.259: later checks (reopen, 3D loads) trust skee's export too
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
            // 0.4.199: her look from the last Done (kept aside by StartOwnPreset): back if this one failed, else dropped
            bool       restored = false;
            const bool failed = !check(nullptr);
            for (const auto& file : { PresetJslot(name), PresetDds(name) }) {
                std::error_code ec;
                auto            prev = file;
                prev = SideFile(prev, "prev");  // 0.4.262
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
                prev = SideFile(prev, "prev");  // 0.4.262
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
                    g_ownTrusted.erase(name);  // 0.4.259
                }
                ReleaseDoneTint("own preset not kept");  // 0.4.256
                return;
            }
            if (restored) {
                logger::warn("RealMenu: its own preset {} could not be saved complete - its look from the last Done is kept", name);
            }
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownLookFiles.insert(OwnStem(name));
            }
            if (!a_old.empty() && a_old != name) {  // 0.4.260: the version this Done replaces goes
                std::error_code ec;
                for (const auto& file : { PresetJslot(a_old), PresetDds(a_old) }) {
                    std::filesystem::remove(file, ec);
                    auto prev = file;
                    prev = SideFile(prev, "prev");  // 0.4.262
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
            KeepShownHairColor(a_npc, name);  // 0.4.266: before her own look goes on (skee recolours her hair from it)
            MarkBakedHead(a_npc, name);  // 0.4.204: before her own look goes on (its rebuild picks the head)
            {
                auto base = a_npc->GetActorBase();  // 0.5.24: its FaceGen head shape as sculpt (ShapeAtDone)
                ShapeAtDone(a_npc, name, base && g_bakedHeads.contains(base->GetFormID()));
            }
            ApplyOwnLook(a_npc, name, "made at Done");
        }

        // 0.4.98: an NPC with an own preset gets it on her first 3D load after each game load (skee's mapped preset and
        // her body colour are not in the save game). Not during a session.
        class OwnLookSink : public RE::BSTEventSink<RE::TESObjectLoadedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                if (!a_event || !a_event->loaded || g_active) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                AdoptLater(RE::TESForm::LookupByID<RE::Actor>(a_event->formID));  // 0.5.30: a patcher's actor-load look
                {
                    std::lock_guard lock(g_ownLookLock);
                    if (g_ownLookFiles.empty()) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                }
                auto       actor = RE::TESForm::LookupByID<RE::Actor>(a_event->formID);
                const auto name = OwnPresetName(actor);
                if (name.empty()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                {
                    std::lock_guard lock(g_ownLookLock);
                    if (!g_ownLookFiles.contains(OwnStem(name)) || g_ownLookApplied.contains(name)) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                }
                if (OwnPresetComplete(name)) {
                    logger::info("RealMenu: {} [{:08X}] 3D loaded - own look {} goes on", actor->GetDisplayFullName(), actor->GetFormID(), name);
                    ApplyOwnLook(actor, name, "3D loaded");
                } else {
                    logger::warn("RealMenu: {} [{:08X}] 3D loaded - own look {} is incomplete on disk, not put on", actor->GetDisplayFullName(), actor->GetFormID(), name);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // 0.4.98, kDataLoaded: own presets on disk (0.4.99: ShowRaceMenu_*.jslot in CharGen\Exported).
        void FindOwnLooks()
        {
            std::size_t count = 0;
            try {
                const std::filesystem::path dir("Data/SKSE/Plugins/CharGen/Exported");
                if (std::filesystem::exists(dir)) {
                    std::lock_guard lock(g_ownLookLock);
                    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
                        const auto file = PathText(entry.path().filename());
                        if (IsOwnLookFile(file) && Lower(PathText(entry.path().extension())) == ".jslot") {
                            g_ownLookFiles.insert(PathText(entry.path().stem()));
                            ReadBakedHeadMark(entry.path());  // 0.4.204
                            ++count;
                        }
                    }
                }
            } catch (const std::exception& e) {
                logger::warn("RealMenu: own NPC looks not listed - {}", e.what());
            }
            std::size_t baked = 0;
            {
                std::lock_guard lock(g_ownLookLock);
                baked = g_bakedHeads.size();
            }
            logger::info("RealMenu: {} own NPC look(s) (default NPCs' colours) found, {} with its original head (baked FaceGen head kept)", count, baked);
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
            if (number < 0 || !a_npc) {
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
                const auto  path = PresetPath(preset);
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
                backup = SideFile(backup, "bak");  // 0.4.262
                if (!std::filesystem::exists(backup)) {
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

        // Diagnostic (0.4.14): the actor's face 1 s after the last Skin Texture change (after Erin / skee changed it).
        void LogFaceLater(RE::ActorHandle a_actor, float a_value)
        {
            static std::atomic<std::uint32_t> ticket{ 0 };
            const auto                        mine = ++ticket;
            std::thread([a_actor, a_value, mine]() {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                if (ticket != mine) {
                    return;  // a newer change logs instead
                }
                SKSE::GetTaskInterface()->AddTask([a_actor, a_value]() {
                    auto actor = a_actor.get();
                    if (!actor) {
                        return;
                    }
                    LogFace(actor.get(), std::format("1 s after Skin Texture {}", a_value));
                    SkinTrace::Dump3D(actor.get(), std::format("1 s after Skin Texture {}", a_value));  // 0.4.254
                });
            }).detach();
        }

        // Her face's current tint texture (null if none / not a FaceGen face).
        RE::NiSourceTexture* FaceTint(RE::Actor* a_actor)
        {
            auto f = FaceOf(a_actor);
            if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return nullptr;
            }
            return static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture.get();
        }

        // Main thread (0.4.60): her preset's tint file put on her face through a one-off copy. The game keeps a loaded
        // texture by its path, so after Restore the head rebuild found the session's Vicky.dds still in memory and kept it
        // (user screenshot). The file is copied to Textures\CharGen\Exported\ShowRaceMenuNPC\<name>_<n>.dds (0.5.34; was SRMNPC) (a path never loaded
        // before), loaded, and put on her face; older copies are deleted. False if face / file / load is missing.
        bool PutFreshTint(RE::Actor* a_npc, const std::string& a_preset)
        {
            static std::uint32_t counter = 0;
            auto                 f = FaceOf(a_npc);
            if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return false;
            }
            const auto      file = std::filesystem::path("Data/Textures/CharGen/Exported") / PathOf(a_preset + ".dds");
            const auto      dir = std::filesystem::path("Data/Textures/CharGen/Exported/ShowRaceMenuNPC");  // 0.5.34: was SRMNPC
            const auto      name = std::format("{}_{}.dds", PathText(PathOf(a_preset).filename()), ++counter);
            std::error_code ec;
            if (!std::filesystem::exists(file, ec)) {
                return false;
            }
            std::filesystem::create_directories(dir, ec);
            for (const auto& old : std::filesystem::directory_iterator(dir, ec)) {  // copies of earlier calls
                std::error_code ignore;
                std::filesystem::remove(old.path(), ignore);
            }
            std::filesystem::copy_file(file, dir / name, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                logger::warn("RealMenu: tint file copy failed - {}", ec.message());
                return false;
            }
            RE::NiPointer<RE::NiTexture> tex;
            const auto                   path = std::format("Textures\\CharGen\\Exported\\ShowRaceMenuNPC\\{}", name);
            RE::BSShaderManager::GetTexture(path.c_str(), true, tex, false);
            auto source = tex ? netimmerse_cast<RE::NiSourceTexture*>(tex.get()) : nullptr;
            if (!source) {
                logger::warn("RealMenu: {} not loaded - its face keeps its tint", path);
                return false;
            }
            static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture = RE::NiPointer<RE::NiSourceTexture>(source);
            REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup1{ Addr::Game(kFaceShaderSetup1) };
            REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup2{ Addr::Game(kFaceShaderSetup2) };
            setup1(f.shader, f.geo);
            setup2(f.shader, f.geo);
            logger::info("RealMenu: its face tint read fresh from {} ({})", PathText(file), path);
            return true;
        }

        // After Restore / a Done that wrote her tint file (0.4.60): for 8 s her face is checked every 0.5 s; whenever a head
        // rebuild (ours, Lazy Followers' preset apply on 3D load) put the in-memory <preset>.dds back, the fresh copy goes on.
        // 0.4.268 (user video 2026-12-03 01-21-35: Ciel Erin -> Imperial, Done, open again = Erin's cheek blush on the
        // Imperial face; log: 'menu opened ... tint Textures\CharGen\Exported\Ciel.dds'): the game keeps the FIRST
        // Ciel.dds it loaded (Erin's, from the first session) by its path, so every later head build showed it.
        // a_session: while a RaceMenu session on her is open (the whole session; the menu's own rebuilds read the old
        // one again). a_onlyPresetPath: only the in-memory <preset>.dds is replaced (a Done that wrote no colours).
        void WatchFreshTint(RE::Actor* a_npc, const std::string& a_preset, bool a_session, bool a_onlyPresetPath)
        {
            static std::atomic<std::uint32_t> ticket{ 0 };
            const auto                        mine = ++ticket;
            const auto                        handle = a_npc->GetHandle();
            std::string                       presetPath = "\\chargen\\exported\\" + Lower(a_preset) + ".dds";
            std::ranges::replace(presetPath, '/', '\\');
            std::thread([mine, handle, a_preset, a_session, a_onlyPresetPath, presetPath]() {
                for (int i = 0; ticket == mine && (a_session ? i < 14400 : i < 16); ++i) {  // session: up to 2 h
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    if (a_session && !g_active) {
                        return;
                    }
                    SKSE::GetTaskInterface()->AddTask([mine, handle, a_preset, a_session, a_onlyPresetPath, presetPath]() {
                        auto npc = handle.get();
                        if (ticket != mine || g_active != a_session || !npc || (a_session && npc.get() != SessionNpc().get())) {
                            return;
                        }
                        const auto now = Lower(TexName(FaceTint(npc.get())));
                        if (now.find("\\showracemenunpc\\") != std::string::npos || now.find("\\srmnpc\\") != std::string::npos ||
                            now == "player face tint") {
                            return;  // already the fresh copy (or a session's live render)
                        }
                        if ((a_session || a_onlyPresetPath) && !now.ends_with(presetPath)) {
                            return;  // not the in-memory preset file (her session render, a FaceGen file)
                        }
                        // The in-memory <preset>.dds, or the game's own render of her default tints (no file name).
                        PutFreshTint(npc.get(), a_preset);
                    });
                }
            }).detach();
        }

        // 0.4.151 (user videos 2026-11-19 20-58-14 / 20-59-53): in a session the player's face showed HER colours (Orc
        // green, Dark Elf grey): UpdatePlayerTints (954AE0) rendered her tint list into the ONE shared render target
        // "Player face tint" that the player's face uses too. Now, while the session's redirects are on (g_slots[1]),
        // every UpdatePlayerTints call renders her list into a texture of her own, made the way the game's NPC head build
        // makes one (new NiSourceTexture + render texture of the face tint size, ApplyMasksToRenderTarget), and puts it
        // on her face. The player's render target is never touched in a session. Dropped at the session's end (g_ownTint).

        // Main thread: her session tint list rendered into her own texture, put on her face. False if she has no face.
        bool RenderOwnTint()
        {
            auto npc = SessionNpc();
            auto f = FaceOf(npc.get());
            if (!npc || !g_shadow || !f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return false;
            }
            // 0.5.38 (user 2026-12-10, Mjoll's 1024 x 1024 colours file): the texture is made at the size BakedTint draws
            // its colours file at; the game's own render always gets the game's size (made again when the size changes).
            const auto gameW = *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth));
            const auto gameH = *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight));
            auto       makeTint = [](std::uint32_t a_w, std::uint32_t a_h) {
                static const RE::BSFixedString                                       name("ShowRaceMenuNPC face tint");
                REL::Relocation<RE::NiSourceTexture* (*)(const RE::BSFixedString*)> make{ Addr::Game(kNewSourceTexture) };
                REL::Relocation<void* (*)(void*, std::uint32_t, std::uint32_t)>     target{ Addr::Game(kNewTintTarget) };
                g_ownTint.reset();
                RE::NiPointer<RE::NiSourceTexture> tex(make(&name));
                if (!tex) {
                    return false;
                }
                auto data = target(reinterpret_cast<void*>(Addr::Game(kTintRenderer)), a_w, a_h);
                if (!data) {
                    logger::warn("RealMenu: its own tint texture ({} x {}) not made", a_w, a_h);
                    return false;
                }
                *reinterpret_cast<void**>(reinterpret_cast<std::byte*>(tex.get()) + kTexRenderData) = data;
                g_ownTint = tex;
                g_ownTintW = a_w;
                g_ownTintH = a_h;
                logger::info("RealMenu: its own tint texture made ({} x {}) - the player's face tint stays the player's", a_w, a_h);
                return true;
            };
            std::uint32_t w = gameW, h = gameH;
            BakedTint::DrawSizeFor(g_shadowRace, g_shadowFemale, w, h);
            if ((!g_ownTint || g_ownTintW != w || g_ownTintH != h) && !makeTint(w, h)) {
                return false;
            }
            REL::Relocation<void* (*)(void*)>                      listOf{ Addr::Game(kTintListOf) };
            REL::Relocation<bool (*)(void*, RE::NiSourceTexture*)> apply{ Addr::Game(kApplyMasks) };
            // 0.5.19 (0.5.22 back, user: replacer NPCs): a colours file its layers don't match - the edits on top of the file
            Probe::HeapCheck("before a colour render");  // 0.5.28
            if (!BakedTint::Render(listOf(g_shadow + TintListOffset()), g_ownTint.get(), g_shadowRace, g_shadowFemale)) {
                if ((g_ownTintW != gameW || g_ownTintH != gameH) && !makeTint(gameW, gameH)) {
                    return false;
                }
                if (!apply(listOf(g_shadow + TintListOffset()), g_ownTint.get())) {
                    return false;
                }
            }
            Probe::HeapCheck("after a colour render");
            auto facegen = static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat);
            if (facegen->tintTexture.get() != g_ownTint.get()) {
                facegen->tintTexture = g_ownTint;
            }
            return true;
        }

        // UpdatePlayerTints (954AE0, MinHook): in a session her own texture instead of the player's render target.
        struct PlayerTintRender
        {
            static std::uint32_t Thunk()
            {
                if (g_slots && g_slots[1]) {
                    // 0.4.236 (user video 2026-11-28 18-20-40: still red back on Breton; log: 0.4.235's check fired, then
                    // RaceMenu's own colour refresh came through here and put the render back; Done then exported it):
                    // head + colours her original -> her FaceGen face is left as it is (Done copies her FaceGen file then)
                    if (!ShowsBakedLook()) {
                        RenderOwnTint();
                    }
                    return 0;  // never the shared target in a session (it is the player's face)
                }
                return Original();
            }
            static inline std::uint32_t (*Original)() = nullptr;
        };

        // Hooks UpdatePlayerTints at its start (bytes checked).
        void HookPlayerTintRender()
        {
            const auto                addr = Addr::Game(kUpdatePlayerTints);
            std::vector<std::uint8_t> bytes;
            for (std::string_view hex = Addr::Expect(kUpdatePlayerTints, kUpdatePlayerTintsBytes); hex.size() >= 2; hex.remove_prefix(2)) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
            }
            const auto init = MH_Initialize();
            if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
                logger::warn("RealMenu: UpdatePlayerTints not as expected (another mod hooks it?) - in a session the player's face shows its colours");
                return;
            }
            if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&PlayerTintRender::Thunk),
                    reinterpret_cast<void**>(&PlayerTintRender::Original)) != MH_OK ||
                MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
                logger::warn("RealMenu: UpdatePlayerTints could not be hooked - in a session the player's face shows its colours");
            }
        }

        // 0.4.153 (Frida + user video 2026-11-19 21-55-22): every tint render, also one into her own texture or the
        // texture of a new NPC head (42BD90), passes the GPU's shared "Player face tint" target - the player's face
        // showed each of her renders (Orc green, Dark Elf grey) until the player's list was rendered there again. In a
        // session, right after any render into a texture of its own the player's own list is queued into the shared
        // target, in the same frame, so the player's face never shows her colours.
        // 0.4.224 (user video 2026-11-28 13-40-04: player's face bronze after Teleport to Me of an own-preset NPC, 8 s
        // after Done): outside a session / RepaintPlayerFor window too - any NPC head render (3D load, cell change,
        // teleport) hit the shared target. Each render is followed by its own repaint (skipping one in a frame would
        // leave the last NPC's colours there); outside a session only while the player has 3D.
        struct TintRenderRepaint
        {
            static bool Thunk(void* a_list, RE::NiSourceTexture* a_target)
            {
                const auto result = Original(a_list, a_target);
                if (a_target && !g_holdRepaint) {
                    if (g_slots && g_slots[1]) {  // in a session: right after her render, same frame (0.4.153, tested)
                        RepaintPlayerTint();
                    } else if (auto player = RE::PlayerCharacter::GetSingleton(); player && player->Get3D()) {
                        // 0.4.228 (crash 2026-11-28 15:07:55, Ciel's head on a loader thread, skee+7631F released a dead
                        // tint texture): outside a session NPC heads are built on loader threads - the player's render
                        // there ran beside the main thread. Now queued to the main thread, one per burst (also inside
                        // the RepaintPlayerFor windows after resets / Done, which ran it inline before).
                        static std::atomic<bool> queued{ false };
                        if (!queued.exchange(true)) {
                            SKSE::GetTaskInterface()->AddTask([]() {
                                queued = false;
                                RepaintPlayerTint();
                                static bool logged = false;
                                if (!std::exchange(logged, true)) {
                                    logger::info("RealMenu: player's face tint repainted (main thread) after an NPC tint render outside a session (logged once)");
                                }
                            });
                        }
                    }
                }
                return result;
            }
            static inline bool (*Original)(void*, RE::NiSourceTexture*) = nullptr;
        };

        // 0.4.177 (user 2026-11-23: Reset NPC changed the player's head tint; his own RaceMenu fixed it): for a_seconds
        // the player's repaint also follows NPC renders made outside a session (her reset rebuilds + clean load).
        void RepaintPlayerFor(int a_seconds, std::string_view a_why)
        {
            const auto until = (std::chrono::steady_clock::now() + std::chrono::seconds(a_seconds)).time_since_epoch().count();
            if (until > g_repaintUntil.load()) {
                g_repaintUntil = until;
            }
            logger::info("RealMenu: {} - the player's face tint is repainted after its renders for {} s", a_why, a_seconds);
        }

        // 0.4.153: the real player's own tint list queued into the shared "Player face tint" target (not redirected).
        void RepaintPlayerTint()
        {
            auto player = *reinterpret_cast<std::byte**>(Addr::Game(kPlayerGlobal));
            if (!player || !TintRenderRepaint::Original) {
                return;
            }
            REL::Relocation<void* (*)(void*)> listOf{ Addr::Game(kTintListOf) };
            if (auto own = listOf(player + TintListOffset())) {
                TintRenderRepaint::Original(own, nullptr);  // null target = the shared "Player face tint"
            }
        }

        // Hooks ApplyMasksToRenderTarget at its start (bytes checked).
        void HookTintRenderRepaint()
        {
            const auto                addr = Addr::Game(kApplyMasks);
            std::vector<std::uint8_t> bytes;
            for (std::string_view hex = Addr::Expect(kApplyMasks, kApplyMasksBytes); hex.size() >= 2; hex.remove_prefix(2)) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
            }
            const auto init = MH_Initialize();
            if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
                logger::warn("RealMenu: ApplyMasksToRenderTarget not as expected (another mod hooks it?) - in a session the player's face shows its colours");
                return;
            }
            if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&TintRenderRepaint::Thunk),
                    reinterpret_cast<void**>(&TintRenderRepaint::Original)) != MH_OK ||
                MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
                logger::warn("RealMenu: ApplyMasksToRenderTarget could not be hooked - in a session the player's face shows its colours");
                return;
            }
            logger::info("RealMenu: tint renders hooked - in a session the player's own colours go back on its face target after each NPC render");
        }

        // 0.4.203 (user 2026-11-26: Face Part shows the high poly head she didn't pick, until Done): an NPC with no
        // skee preset gets her baked FaceGen head on every rebuild (skee UsePreprocessedHead true, no race overlay) -
        // the menu's Face Part / preset parts only showed after Done. After the session's first edit her baked head
        // is refused, so the game builds it from her current parts (the same path as with a skee preset / after Done).
        struct BakedHeadSkip
        {
            static bool Thunk(RE::TESNPC* a_npc, void* a_out, void* a_arg)
            {
                if (g_active && g_sessionEdited && a_npc && !BakedHeadWanted(a_npc)) {  // 0.4.204: her original head is wanted
                    if (auto npc = SessionNpc(); npc) {
                        auto base = npc->GetActorBase();
                        if (base && (a_npc == base || a_npc == base->faceNPC)) {
                            static bool logged = false;
                            if (!logged) {
                                logged = true;
                                logger::info("RealMenu: its baked FaceGen head skipped in the session - head built from its current parts (logged once)");
                            }
                            return false;
                        }
                    }
                }
                return Original(a_npc, a_out, a_arg);
            }
            static inline bool (*Original)(RE::TESNPC*, void*, void*) = nullptr;
        };

        // Hooks the baked FaceGen head load at its start (bytes checked).
        void HookBakedHead()
        {
            const auto                addr = Addr::Game(kLoadBakedHead);
            std::vector<std::uint8_t> bytes;
            for (std::string_view hex = Addr::Expect(kLoadBakedHead, kLoadBakedHeadBytes); hex.size() >= 2; hex.remove_prefix(2)) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
            }
            const auto init = MH_Initialize();
            if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
                logger::warn("RealMenu: baked head load not as expected (another mod hooks it?) - an NPC with no preset shows its baked head until Done");
                return;
            }
            if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&BakedHeadSkip::Thunk),
                    reinterpret_cast<void**>(&BakedHeadSkip::Original)) != MH_OK ||
                MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
                logger::warn("RealMenu: baked head load could not be hooked - an NPC with no preset shows its baked head until Done");
                return;
            }
            logger::info("RealMenu: baked head load hooked - in a session its edited head parts show before Done");
        }

        // Main thread, session: her face gets the live tint (0.4.151: her own texture, PlayerTintRender) unless it
        // already shows it (0.4.23).
        // 0.4.235 (user video 2026-11-28 18-09-13 + Skin log 18:09:52: back on Breton her face showed the plugin's render of
        // her 35 record layers - redder than her baked FaceGen colours): main thread, session - her head and colours are her
        // original (BakedHeadWanted, 0.4.204), so her baked FaceGen face is her look and no render goes over it.
        bool ShowsBakedLook()
        {
            auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            auto base = npc ? npc->GetActorBase() : nullptr;
            if (!base || !BakedHeadWanted(base)) {
                return false;
            }
            static bool logged = false;
            if (!std::exchange(logged, true)) {
                logger::info("RealMenu: its head and colours are its original again - its FaceGen colours shown, no render over them (logged once)");
            }
            return true;
        }

        void LiveTint()
        {
            static RE::NiSourceTexture* live = nullptr;  // the tint texture the last render put on her face (compare only)
            auto                        npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            if (!npc) {
                return;
            }
            if (!g_makeupChanged && !g_tintEdited) {
                return;  // 0.4.51: no colour edited - her own tint file stays (the render can differ from it)
            }
            const auto now = FaceTint(npc.get());
            const bool dirty = g_tintListDirty.exchange(false);  // 0.4.231: same texture, new list - render anyway
            if (ShowsBakedLook()) {
                // 0.4.235: her own FaceGen colours, no render over them; a render still on her face (the race before) ->
                // her head is built once more, the head build hook gives her the baked FaceGen head and its colours
                static RE::NiSourceTexture* rebuiltFor = nullptr;
                const std::string name = now && now->name.c_str() ? now->name.c_str() : "";
                std::string       low = name;
                for (auto& c : low) {
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                }
                static auto lastRebuild = std::chrono::steady_clock::time_point{};
                const auto  nowTime = std::chrono::steady_clock::now();
                if (now && low.find("facegendata") == std::string::npos && rebuiltFor != now &&
                    nowTime - lastRebuild > std::chrono::seconds(2)) {  // at most one rebuild per 2 s (no loop)
                    rebuiltFor = now;
                    lastRebuild = nowTime;
                    // 0.4.251 (user 2026-11-29 09:22, Erin -> Breton: 'face slider 0 = 0' right after this rebuild): skee copies
                    // its in-memory preset's face sliders onto her at every head build - still the last race's (Erin: all 0)
                    // until the preset load's own sync a few ms later. Her face sliders go into skee's preset first.
                    SyncMappedFace(npc->GetActorBase());
                    if (RebuildHead(npc.get())) {
                        logger::info("RealMenu: its face still had a render ({}) - head built again for its FaceGen colours", name);
                    }
                }
                return;
            }
            if (now && now == live && !dirty) {
                return;
            }
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();
            live = FaceTint(npc.get());
            if (dirty) {
                static bool logged = false;
                if (!std::exchange(logged, true)) {
                    logger::info("RealMenu: its tint list changed (race / sex) - its face colours rendered again (logged once)");
                }
            }
        }

        // After a Skin Texture change (0.4.24): live tint now, then checked every frame for 3 s (Erin / skee swap her
        // face a few frames later and bring the old tint back). A newer change restarts the watch.
        void WatchLiveTint()
        {
            static std::atomic<std::uint32_t> ticket{ 0 };
            const auto                        mine = ++ticket;
            LiveTint();
            std::thread([mine]() {
                for (int i = 0; i < 180 && ticket == mine && g_active; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(16));
                    SKSE::GetTaskInterface()->AddTask(LiveTint);
                }
            }).detach();
        }

        // 0.5.33 (user video 2026-12-05 18-31-44: Complexion broke Bijin Adrianne's skin - face lighter than its neck, its
        // eye makeup gone): the race's complexions (Imperial female: FemaleHead.dds + one detail map each - freckles, age)
        // share one skin texture and differ only in the detail map. Such a pick keeps the replacer's baked skin (diffuse /
        // normal / subsurface / specular put back) under the complexion's detail map. A complexion with a skin texture of
        // its own (no other complexion of the race shares it) is the user's: the baked face is not put back any more.
        void BakedTexturesComplexion(RE::Actor* a_npc)
        {
            if (!g_bakedTex) {
                return;
            }
            auto        f = FaceOf(a_npc);
            auto        set = f.mat ? f.mat->textureSet.get() : nullptr;
            const auto  diffuse = TexKeyOf(set ? set->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr);
            auto        race = a_npc ? a_npc->GetRace() : nullptr;
            auto        base = a_npc ? a_npc->GetActorBase() : nullptr;
            auto        face = race && base ? race->faceRelatedData[base->IsFemale() ? 1 : 0] : nullptr;
            auto        sets = face ? face->faceDetailsTextureSets : nullptr;
            std::size_t sharing = 0;
            for (std::uint32_t i = 0; sets && !diffuse.empty() && i < sets->size(); ++i) {
                auto other = (*sets)[i];
                if (other && TexKeyOf(other->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse)) == diffuse) {
                    ++sharing;
                }
            }
            if (sharing >= 2) {
                logger::info("RealMenu: Complexion only changes the detail map ({} of the race's complexions share '{}') - its baked skin stays under it",
                    sharing, diffuse);
                PartTexturesLater(a_npc->GetHandle(), 50);
                return;
            }
            BakedTexturesFaceDropped();
        }

        struct SetFaceDetails
        {
            static void Thunk(RE::RaceSexMenu* a_menu, float a_value, std::uint32_t a_id)
            {
                auto                            npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                RE::NiPointer<RE::BSTextureSet> before;
                if (npc) {
                    if (auto f = FaceOf(npc.get()); f.mat) {
                        before = f.mat->textureSet;
                    }
                }
                Original(a_menu, a_value, a_id);
                if (npc) {
                    BakedTexturesComplexion(npc.get());  // 0.5.29; 0.5.33: a detail-only complexion keeps the baked skin
                    LogFaceLater(npc->GetHandle(), a_value);
                } else if (auto player = RE::PlayerCharacter::GetSingleton()) {
                    LogFaceLater(player->GetHandle(), a_value);
                }
                if (!npc || !before) {
                    return;
                }
                auto f = FaceOf(npc.get());
                if (!f.geo || !f.shader || !f.mat) {
                    return;
                }
                auto        now = f.mat->textureSet.get();
                const char* diffuse = now ? now->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr;
                if (diffuse && *diffuse) {
                    return;
                }
                using Load = void (*)(RE::BSShaderMaterial*, std::uint64_t, RE::BSTextureSet*, bool);
                auto load = reinterpret_cast<Load>((*reinterpret_cast<std::uintptr_t**>(f.mat))[8]);  // OnLoadTextureSet
                f.mat->diffuseTexture.reset();
                load(f.mat, 0, before.get(), true);
                REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup1{ Addr::Game(kFaceShaderSetup1) };
                REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup2{ Addr::Game(kFaceShaderSetup2) };
                setup1(f.shader, f.geo);
                setup2(f.shader, f.geo);
                LogFace(npc.get(), std::format("Skin Texture {}: the race's set has no files - her own face kept", a_value));
                SetErinSkin(npc, static_cast<std::int32_t>(a_value));
                WatchLiveTint();
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Hooks the ChangeFaceDetails handler's call (bytes checked: a plain call to 955B80).
        void HookSetFaceDetails()
        {
            const auto   site = Addr::Game(kFaceDetailsCall);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
                site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kSetFaceDetails)) {
                logger::warn("RealMenu: Skin Texture call not as expected (another mod hooks it?) - not hooked");
                return;
            }
            SetFaceDetails::Original = SKSE::GetTrampoline().write_call<5>(site, SetFaceDetails::Thunk);
        }

        // Main thread (0.4.46): only a_npc's head rebuilt from her TESNPC (face morphs / parts) - flags Head | Face, then
        // Update3DModel (the game's head build, no body / skin reload). False if she has no middle-high process.
        bool RebuildHead(RE::Actor* a_npc)
        {
            auto process = a_npc->GetActorRuntimeData().currentProcess;
            if (!process || !process->middleHigh) {
                return false;
            }
            process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kHead);
            process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kFace);
            process->Update3DModel(a_npc);
            return true;
        }

        // After the last Weight / face slider change (0.4.42 - 0.4.46): Weight (0.25 s): her 3D rebuilt (neck fits the
        // weight); face sliders (0.15 s): only her head rebuilt (0.4.46, smaller hitch), full rebuild if that fails.
        void RebuildLater(const char* a_what, bool a_headOnly)
        {
            static std::atomic<std::uint32_t> tickets[2]{};  // own wait per kind: a face slider keeps Weight's rebuild
            auto&                             ticket = tickets[a_headOnly ? 1 : 0];
            const auto                        mine = ++ticket;
            std::thread([&ticket, mine, a_what, a_headOnly]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_headOnly ? 150 : 250));
                if (ticket != mine || !g_active) {
                    return;
                }
                SKSE::GetTaskInterface()->AddTask([a_what, a_headOnly]() {
                    auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                    if (!npc) {
                        return;
                    }
                    SyncMappedFace(npc->GetActorBase());  // else skee puts its old face values back (0.4.44)
                    if (a_headOnly && RebuildHead(npc.get())) {
                        static bool logged = false;
                        if (!logged) {
                            logged = true;
                            logger::info("RealMenu: {} changed - its head is rebuilt (logged once)", a_what);
                        }
                        WatchLiveTint();
                        return;
                    }
                    logger::info("RealMenu: {} changed - it is rebuilt", a_what);
                    npc->DoReset3D(true);
                    WatchLiveTint();
                });
            }).detach();
        }

        void SyncFaceLater();

        // The Weight slider's neck morph (0.4.65): runs on her face like on the player's, then her face node is
        // refreshed onto the mesh (432550, as the main loop does for the player) - no full rebuild. The body part of
        // the handler (Update3DModel flags 0x13) already runs on her. 0.4.41-0.4.64 skipped it and rebuilt her.
        // The menu's delta (old - new) is FLT_MAX on the first change (the slider's old value is never set: the open-time
        // apply is skipped, 0.4.3) - that broke her face in 0.4.40. Then the delta comes from her own weight:
        // g_neckWeight (declared at the top) = her weight her face's neck was last morphed / built for.
        std::uint32_t g_neckSteps = 0;  // diagnostic (0.4.78): our part of a Weight step in this session
        double        g_neckMs = 0.0, g_neckMaxMs = 0.0, g_neckRefreshMs = 0.0;

        struct WeightNeckMorph
        {
            static void Thunk(void* a_faceNode, std::uint32_t a_type, std::uint32_t a_arg, float a_delta)
            {
                if (!g_active) {
                    Original(a_faceNode, a_type, a_arg, a_delta);
                    return;
                }
                auto npc = SessionNpc();
                auto base = npc ? npc->GetActorBase() : nullptr;
                if (!a_faceNode || !base) {
                    RebuildLater("Weight", false);  // no face node: the old way
                    return;
                }
                const float now = base->weight / 100.0f;  // the handler wrote the new weight already (slider * 100)
                const float delta = (a_delta >= -1.0f && a_delta <= 1.0f) ? a_delta : g_neckWeight - now;  // menu's if sane
                g_neckWeight = now;
                const auto start = std::chrono::steady_clock::now();
                Original(a_faceNode, a_type, a_arg, delta);
                const auto mid = std::chrono::steady_clock::now();
                FaceNodeUpdate(a_faceNode);
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                ++g_neckSteps;
                g_neckMs += ms;
                g_neckMaxMs = std::max(g_neckMaxMs, ms);
                g_neckRefreshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mid).count();
                static int logged = 0;
                if (logged < 5) {
                    ++logged;
                    logger::info("RealMenu: Weight {:.2f} - neck morph {:.3f} (menu's {:.3f}) shown live on its face (no rebuild, first 5 logged)",
                        now, delta, a_delta);
                }
                SyncFaceLater();  // weight into skee's preset in memory too
                // 0.5.74 diagnostic (user video 2026-12-11 02-17-52, Claude's screenshots: the body goes paler for about 1 s after
                // a Weight step, then back): its body shader colours 0.1 / 0.5 / 1.5 s after the first step of a burst
                static auto lastDump = std::chrono::steady_clock::time_point{};
                if (const auto t = std::chrono::steady_clock::now(); t - lastDump > std::chrono::seconds(3)) {
                    lastDump = t;
                    for (const int after : { 100, 500, 1500 }) {
                        SkinTrace::Dump3DLater(npc->GetHandle(), std::format("{:.1f} s after a Weight step", after / 1000.0), after);
                    }
                }
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // 0.3 s after the last face slider change (0.4.64): her face / weight into skee's preset in memory (no rebuild),
        // so a later head build (hair, Weight, Done) keeps the session's face sliders (0.4.44).
        void SyncFaceLater()
        {
            static std::atomic<std::uint32_t> ticket{};
            const auto                        mine = ++ticket;
            std::thread([mine]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                if (ticket != mine || !g_active) {
                    return;
                }
                SKSE::GetTaskInterface()->AddTask([]() {
                    auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                    if (npc) {
                        SyncMappedFace(npc->GetActorBase());
                        ShapeSnapshot(npc.get());  // 0.5.24: the baked head's shape with this slider edit
                    }
                });
            }).detach();
        }

        // A face slider's morph on her loaded face (0.4.64): the game's push runs (it morphs her face's base data),
        // then her face node is refreshed onto the mesh like the main loop does for the player - live, no rebuild.
        // 0.4.43-0.4.63 skipped the push and rebuilt her head instead (0.22 s freeze per step).
        struct FaceMorph
        {
            static void Thunk(void* a_manager, void* a_faceNode, RE::TESNPC* a_npc, void* a_names, float a_delta)
            {
                Original(a_manager, a_faceNode, a_npc, a_names, a_delta);
                if (!g_active) {
                    return;
                }
                if (!a_faceNode) {
                    RebuildLater("A face slider", true);  // no face node: the old way
                    return;
                }
                FaceNodeUpdate(a_faceNode);
                static bool logged = false;
                if (!logged) {
                    logged = true;
                    logger::info("RealMenu: A face slider changed - shown live on its face (no rebuild, logged once)");
                }
                SkinLogSoon("1 s after a face slider");  // 0.4.224: face paint follows / frozen after live slider morphs
                SyncFaceLater();
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Hooks the face morph calls of the face slider apply and (0.4.286) of the preset slider apply - Eye Shape /
        // Nose Type / Mouth Shape (bytes checked: plain calls to 42B610).
        void HookFaceMorph()
        {
            for (const auto off : { kFaceMorphCall1, kFaceMorphCall2, kPresetMorphCall1, kPresetMorphCall2 }) {
                const auto   site = Addr::Game(off);
                std::int32_t rel = 0;
                std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
                if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
                    site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kFaceMorph)) {
                    logger::warn("RealMenu: face slider morph call {:X} not as expected (another mod hooks it?) - not hooked", off);
                    continue;
                }
                FaceMorph::Original = SKSE::GetTrampoline().write_call<5>(site, FaceMorph::Thunk);
            }
        }

        // Her body colour = the session's Skin Tone (0.4.51): RaceMenu's way (skee ApplyPreset: SetSkinFromTint from
        // the skin tone tint, then the skin recoloured). Her TESNPC's bodyTintColor was the default 128 grey.
        // Her Skin Tone tint entry (0.4.52): from the shadow list, remembered (the list can be gone at the session's end).
        RE::TintMask* SkinTone()
        {
            static_assert(sizeof(TintEntry) <= 0x18);
            if (auto list = ShadowTints()) {
                for (auto tint : *list) {
                    if (tint && tint->type == 6) {  // TintMask::Type::kSkinTone
                        std::memcpy(g_skinTone.data(), tint, sizeof(TintEntry));
                        g_hasSkinTone = true;
                        break;
                    }
                }
            }
            return g_hasSkinTone ? reinterpret_cast<RE::TintMask*>(g_skinTone.data()) : nullptr;
        }

        // 0.4.117: her paint colours (Body / Hands / Feet / Face [OvlN] node overrides, key 7) put back. The skin colour
        // update (skee's UpdateModelSkin hook) writes the skin colour into EVERY FaceGenRGBTint shape of her 3D - the
        // paint overlays too. For the player RaceMenu.psc repairs that after each colour pick (RSM_TintColorChange ->
        // RSM_ShadersInvalidated -> InvalidateShaders); in a session we take that event over, so we do the same calls.
        // One call list at a time; asks made meanwhile run it once more after.
        void ReapplyPaints(RE::Actor* a_npc)
        {
            static std::atomic<bool> busy{ false };
            static std::atomic<bool> again{ false };
            if (!a_npc || a_npc->IsPlayerRef()) {
                return;
            }
            if (busy.exchange(true)) {
                again = true;
                return;
            }
            const auto handle = a_npc->GetHandle();
            auto       chain = Papyrus::Chain::Make();
            for (const char* fn : { "ApplyOverrides", "ApplyNodeOverrides", "ApplySkinOverrides" }) {
                chain->Then([handle, fn](Papyrus::Done d) {
                    auto actor = handle.get();
                    return actor && Papyrus::CallStatic("NiOverride", fn, d, static_cast<RE::TESObjectREFR*>(actor.get()));
                });
            }
            chain->ThenDo([handle]() {
                busy = false;
                if (again.exchange(false)) {
                    SKSE::GetTaskInterface()->AddTask([handle]() {
                        if (auto actor = handle.get()) {
                            ReapplyPaints(actor.get());
                        }
                    });
                }
            });
            chain->Run();
            static bool logged = false;
            if (!logged) {
                logged = true;
                logger::info("RealMenu: paint colours put back after a skin colour update (NiOverride.ApplyNodeOverrides, logged once)");
            }
        }

        // 0.4.117: paints again 1 and 3 s after Done / her own look - her rebuild and the preset (skee, Lazy Followers)
        // recolour her skin after End.
        void ReapplyPaintsLater(RE::Actor* a_npc)
        {
            if (!a_npc) {
                return;
            }
            std::thread([handle = a_npc->GetHandle()]() {
                for (int s : { 1, 2 }) {
                    std::this_thread::sleep_for(std::chrono::seconds(s));
                    SKSE::GetTaskInterface()->AddTask([handle]() {
                        if (auto actor = handle.get(); actor && !g_active) {
                            ReapplyPaints(actor.get());
                        }
                    });
                }
            }).detach();
        }

        void ApplyBodyTint(RE::Actor* a_npc)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            auto tone = base ? SkinTone() : nullptr;
            if (!tone) {
                logger::info("RealMenu: no Skin Tone in its tint list - body colour left as it is");
                return;
            }
            RE::NiColorA result{};
            base->SetSkinFromTint(&result, tone, true);
            // 0.5.39 (user 2026-12-10: face slightly off from the body): a face shown from its colours file (BakedTint) - the
            // body takes the file's neck skin colour (times the Skin Tone change), so face and body match
            std::uint8_t fromFace[3]{};
            if (g_shadow && BakedTint::BodyColor(a_npc, reinterpret_cast<void* (*)(void*)>(Addr::Game(kTintListOf))(g_shadow + TintListOffset()),
                                g_shadowRace, g_shadowFemale, fromFace)) {
                base->bodyTintColor.red = fromFace[0];
                base->bodyTintColor.green = fromFace[1];
                base->bodyTintColor.blue = fromFace[2];
                g_bodyFromFace = static_cast<std::uint32_t>(fromFace[0]) << 16 | static_cast<std::uint32_t>(fromFace[1]) << 8 | fromFace[2];
                g_bodyFromFaceActor = a_npc->GetFormID();
                g_bodyFromFaceRace = a_npc->GetRace();
                g_bodyFromFaceFemale = base->IsFemale();
            } else if (g_bodyFromFaceActor == a_npc->GetFormID()) {
                g_bodyFromFaceActor = 0;  // 0.5.68: no match now (another race / sex) - the Skin Tone's colour is its body colour
            }
            a_npc->UpdateSkinColor();
            ReapplyPaints(a_npc);  // 0.4.117: the update above recoloured her paints too
            if (!g_bodyTintLogged) {  // once per session (0.4.57: colour picker drags call this many times a second)
                g_bodyTintLogged = true;
                const auto now = TintColor(reinterpret_cast<const TintEntry*>(tone));
                logger::info("RealMenu: its body colour = Skin Tone {:08X} (body tint {},{},{}{})", now, base->bodyTintColor.red,
                    base->bodyTintColor.green, base->bodyTintColor.blue,
                    g_bodyFromFaceActor == a_npc->GetFormID() ? " - from its colours file's neck skin, to match its face" : "");
            }
        }

        // 0.5.104 (user video 2026-12-16 01-17-54, Kitana: 0.5.103 body right after leaving, still dark INSIDE RaceMenu; log:
        // 'body tint 168,134,109' at the session start, QNAM 473327 again at 'menu opened'): RaceSexMenu's own open code
        // (its player reads point at the NPC) sets the body colour from the Skin Tone again. Main thread, after each 3D
        // rebuild in the menu: the face-matched body colour of this session (ApplyBodyTint) goes back on when it was replaced.
        void KeepBodyFromFace(RE::Actor* a_npc)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            if (!base || g_bodyFromFaceActor != a_npc->GetFormID() || a_npc->GetRace() != g_bodyFromFaceRace || base->IsFemale() != g_bodyFromFaceFemale) {
                return;
            }
            const auto r = static_cast<std::uint8_t>(g_bodyFromFace >> 16), g = static_cast<std::uint8_t>(g_bodyFromFace >> 8),
                       b = static_cast<std::uint8_t>(g_bodyFromFace);
            auto& now = base->bodyTintColor;
            if (now.red == r && now.green == g && now.blue == b) {
                return;
            }
            logger::info("RealMenu: {} - its body colour {:02X}{:02X}{:02X} was set again by the menu - its face-matched {:06X} put back",
                a_npc->GetDisplayFullName(), now.red, now.green, now.blue, g_bodyFromFace);
            now.red = r;
            now.green = g;
            now.blue = b;
            a_npc->UpdateSkinColor();
            ReapplyPaints(a_npc);
        }

        // Colour lag on an NPC (0.4.71, user video 11-46-47; the player has none): every colour slider / picker event
        // rendered her face tint (954AE0), repainted her body or re-coloured her hair at once - several times a frame
        // while dragging. Now the events only mark what changed; one task per frame does each job once. A session's
        // counts and render times are logged when it ends (LogColourStats).
        std::atomic<bool> g_coloursQueued{ false };
        bool              g_tintDirty = false;   // main thread
        bool              g_bodyDirty = false;
        bool              g_hairDirty = false;
        std::uint32_t     g_colourEvents = 0;    // this session: colour events / renders done / their time
        std::uint32_t     g_colourRenders = 0;
        double            g_colourMs = 0.0;
        double            g_colourMaxMs = 0.0;

        void ColoursSoon(bool a_tint, bool a_body, bool a_hair)
        {
            g_tintDirty = g_tintDirty || a_tint;
            g_bodyDirty = g_bodyDirty || a_body;
            g_hairDirty = g_hairDirty || a_hair;
            ++g_colourEvents;
            SkinLogSoon("1 s after a colour edit");  // 0.4.85
            if (g_coloursQueued.exchange(true)) {
                return;
            }
            SKSE::GetTaskInterface()->AddTask([]() {
                g_coloursQueued = false;
                const bool tint = std::exchange(g_tintDirty, false);
                const bool body = std::exchange(g_bodyDirty, false);
                const bool hair = std::exchange(g_hairDirty, false);
                auto       npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                if (!npc) {
                    return;
                }
                const auto start = std::chrono::steady_clock::now();
                if (tint) {
                    REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
                    updatePlayerTints();
                }
                if (body) {
                    ApplyBodyTint(npc.get());  // puts her paint colours back too (0.4.117)
                } else if (tint) {
                    ReapplyPaints(npc.get());  // 0.4.117: like RaceMenu.psc after a player's colour pick
                }
                if (hair) {
                    npc->UpdateHairColor();
                }
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                ++g_colourRenders;
                g_colourMs += ms;
                g_colourMaxMs = std::max(g_colourMaxMs, ms);
            });
        }

        // Session end: how many colour events came in and what their renders cost (then reset).
        void LogColourStats()
        {
            if (g_colourEvents) {
                logger::info("RealMenu: colours - {} event(s), {} render(s), {:.1f} ms each on average, longest {:.1f} ms", g_colourEvents,
                    g_colourRenders, g_colourRenders ? g_colourMs / g_colourRenders : 0.0, g_colourMaxMs);
            }
            g_colourEvents = g_colourRenders = 0;
            g_colourMs = g_colourMaxMs = 0.0;
            if (g_neckSteps) {
                logger::info("RealMenu: Weight - {} step(s), its neck morph + face refresh took {:.1f} ms each on average (refresh alone {:.1f}), longest {:.1f} ms",
                    g_neckSteps, g_neckMs / g_neckSteps, g_neckRefreshMs / g_neckSteps, g_neckMaxMs);
            }
            g_neckSteps = 0;
            g_neckMs = g_neckMaxMs = g_neckRefreshMs = 0.0;
        }

        // The menu's LoadSliders / Skin Tone slider set the body colour with the player's skin tone mask (null in a
        // session -> default grey for an NPC): her Skin Tone is passed instead (0.4.52 / 0.4.54).
        struct LoadSkin
        {
            static void Thunk(RE::TESNPC* a_npc, RE::NiColorA* a_result, RE::TintMask* a_mask, bool a_fromTint, std::uint64_t a_arg5)
            {
                if (!a_mask && g_active) {
                    auto npc = SessionNpc();
                    if (npc && npc->GetActorBase() == a_npc) {
                        if (auto tone = SkinTone()) {
                            a_mask = tone;
                            static bool logged = false;
                            if (!logged) {
                                logged = true;
                                logger::info("RealMenu: the menu's body colour load gets its Skin Tone (logged once)");
                            }
                        }
                    }
                }
                Original(a_npc, a_result, a_mask, a_fromTint, a_arg5);
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // LoadSliders / the Skin Tone slider paint the body colour onto the player's 3D (not redirected): in a session
        // onto her (0.4.53 / 0.4.54).
        struct PaintSkin
        {
            static void Thunk(RE::Actor* a_actor, RE::NiColorA* a_color)
            {
                if (g_active && a_actor == RE::PlayerCharacter::GetSingleton()) {
                    if (auto npc = SessionNpc()) {
                        Original(npc.get(), a_color);
                        return;
                    }
                }
                Original(a_actor, a_color);
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // The menu's tint render after a colour slider / picker (0.4.51): marks the session's colours as edited.
        struct EditTint
        {
            static std::uint32_t Thunk()
            {
                if (g_active) {
                    if (!g_tintEdited.exchange(true)) {
                        logger::info("RealMenu: a colour was edited - its face gets the live tint from now on");
                    }
                    ColoursSoon(true, true, false);  // 0.4.71: one render per frame; Skin Tone may have changed (body)
                    return 0;                        // the handlers ignore the result
                }
                return Original();
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Hooks the tint render calls (bytes checked: plain calls to 954AE0).
        void HookTintRenders()
        {
            const auto check = [](std::uintptr_t a_off) {
                const auto   site = Addr::Game(a_off);
                std::int32_t rel = 0;
                std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
                const bool ok = Addr::Supported() && *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 &&
                                site + 5 + static_cast<std::intptr_t>(rel) == Addr::Game(kUpdatePlayerTints);
                if (!ok) {
                    logger::warn("RealMenu: tint render call {:X} not as expected (another mod hooks it?) - not hooked", a_off);
                }
                return ok;
            };
            for (const auto off : kEditTintCalls) {
                if (check(off)) {
                    EditTint::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(off), EditTint::Thunk);
                }
            }
            // Body colour / body paint calls of LoadSliders and the Skin Tone slider (0.4.52 - 0.4.54): plain calls to
            // SetSkinFromTint / 436000 (both sites of a kind call the same function: one Original each).
            const auto callsTo = [](std::uintptr_t a_off, std::uintptr_t a_target) {
                const auto   site = Addr::Game(a_off);
                std::int32_t rel = 0;
                std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
                const bool ok = Addr::Supported() && *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 &&
                                site + 5 + static_cast<std::intptr_t>(rel) == Addr::Game(a_target);
                if (!ok) {
                    logger::warn("RealMenu: body colour call {:X} not as expected (another mod hooks it?) - not hooked", a_off);
                }
                return ok;
            };
            for (const auto off : kLoadSkinCalls) {
                if (callsTo(off, kSetSkinFromTint)) {
                    LoadSkin::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(off), LoadSkin::Thunk);
                }
            }
            for (const auto off : kPaintSkinCalls) {
                if (callsTo(off, kPaintSkin)) {
                    PaintSkin::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(off), PaintSkin::Thunk);
                }
            }
        }

        // 0.4.165 (double brows / eyes split in a session, gone at Done; Frida facenode_watch: her face node held the old
        // AND the new brow / eye mesh). The menu's head part apply 954EA0 takes the old part from the slider's old value
        // (+0x130); in a session that is FLT_MAX until the slider's first change (open-time apply skipped, 0.4.3), so
        // old = null and the 3D swap 4362B0 adds the new mesh without taking the old one off. Here: the part of the new
        // part's type she had before the change becomes the old part.
        // 0.5.118 (1.7.104, user: hair change = two hairs; Frida 2026-12-17): on 1.7 the unset old value is 0, not FLT_MAX,
        // so the menu passed list[0] (0000UBE_HairNoneFemale) as the old part, not null - the NPC's real hair + its extras
        // stayed. Now its own part of that type replaces any menu old part that is not it (on 1.6 / SE they are the same).
        struct PartApplyOld
        {
            static void Thunk(void* a_menu, std::uint32_t a_list, std::uint32_t a_slider, RE::BGSHeadPart** a_old, RE::BGSHeadPart** a_new)
            {
                auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                auto base = npc ? npc->GetActorBase() : nullptr;
                std::vector<RE::BGSHeadPart*> before;
                if (base && base->headParts) {
                    before.assign(base->headParts, base->headParts + std::max<std::int8_t>(base->numHeadParts, 0));
                }
                Original(a_menu, a_list, a_slider, a_old, a_new);
                if (!base || !a_old || !a_new || !*a_new) {
                    return;
                }
                // 0.5.123 (user 2026-12-17: two hairs again on 0.5.122; log 'old HairLineFemaleDremora01 ... the menu's old
                // part: HairFemaleDremora01'): a hair's extra hairline can be typed Hair too, and 0.5.118 took the first
                // part of the type - the extra - over the menu's right one. The menu's old part stays when it is on the
                // NPC; else the NPC's part of that type that is no other part's extra (then any part of that type).
                // 0.5.125 (user 2026-12-17: two hairs on Delphine; log 'old HairLineFemaleDremora01 ... the menu's old part:
                // HairFemaleDremora01' right after HairFemaleDremora01 was picked): after a hair change the record can hold
                // only the hair's Hair-typed hairline, not the hair itself - so "on the NPC" is also checked on its 3D head.
                auto faceNode = npc->GetFaceNode();
                auto shown = [faceNode](RE::BGSHeadPart* a_part) {
                    return faceNode && a_part && !a_part->formEditorID.empty() && faceNode->GetObjectByName(a_part->formEditorID) != nullptr;
                };
                if (*a_old && (std::ranges::find(before, *a_old) != before.end() || shown(*a_old))) {
                    return;
                }
                const auto type = (*a_new)->type.get();
                auto       isExtra = [&before](RE::BGSHeadPart* a_part) {
                    for (auto other : before) {
                        if (other && other != a_part && std::find(other->extraParts.begin(), other->extraParts.end(), a_part) != other->extraParts.end()) {
                            return true;
                        }
                    }
                    return false;
                };
                RE::BGSHeadPart* pick = nullptr;
                for (const bool mainOnly : { true, false }) {
                    for (auto part : before) {
                        if (part && part != *a_new && part->type.get() == type && (!mainOnly || !isExtra(part))) {
                            pick = part;
                            break;
                        }
                    }
                    if (pick) {
                        break;
                    }
                }
                // 0.5.125: the record may hold only a hair's hairline - then the hair shown with it on the 3D head is the old part.
                if (pick && !isExtra(pick)) {
                    for (auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                        if (part && part != pick && part != *a_new && part->type.get() == type &&
                            std::find(part->extraParts.begin(), part->extraParts.end(), pick) != part->extraParts.end() && shown(part)) {
                            pick = part;
                            break;
                        }
                    }
                }
                if (pick) {
                    const auto menuOld = *a_old;
                    *a_old = pick;
                    logger::info("RealMenu: head part change - old {} taken off its head with the new {} (the menu's old part: {})",
                        pick->GetFormEditorID(), (*a_new)->GetFormEditorID(), menuOld ? menuOld->GetFormEditorID() : "none");
                }
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // 0.5.109 (SE port): Skyrim SE 1.5.97's ChangeHeadPart handler (8B1C50) has 954EA0 inlined - no call to hook.
        // The same fix in two parts: its TESNPC::ChangeHeadPart call (8B1D38 -> 365BF0) notes the part of the new part's
        // type the NPC had before; its 3D swap call (8B1D8D -> 3DC3C0(actor, old, new), AE 4362B0) gets that part as the
        // old one when the menu has none. RVAs of 1.5.97 (Docs\se-1597-structure.md 3.3).
        constexpr std::uintptr_t kPartChangeCallSE = 0x8B1D38;
        constexpr std::uintptr_t kPartChangeSE = 0x365BF0;  // TESNPC::ChangeHeadPart (SKSE 2.0.20)
        constexpr std::uintptr_t kPartSwapCallSE = 0x8B1D8D;
        constexpr std::uintptr_t kPartSwapSE = 0x3DC3C0;
        RE::BGSHeadPart*         g_partOldSE = nullptr;  // main thread: set by PartChangeSE, used by the swap right after

        // SE: TESNPC::ChangeHeadPart from the menu - the session NPC's old part of the new part's type is noted.
        struct PartChangeSE
        {
            static void Thunk(RE::TESNPC* a_npc, RE::BGSHeadPart* a_new)
            {
                g_partOldSE = nullptr;
                auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                if (npc && a_npc && a_new && npc->GetActorBase() == a_npc && a_npc->headParts) {
                    const auto type = a_new->type.get();
                    for (std::int8_t i = 0; i < a_npc->numHeadParts; ++i) {
                        if (auto part = a_npc->headParts[i]; part && part != a_new && part->type.get() == type) {
                            g_partOldSE = part;
                            break;
                        }
                    }
                }
                Original(a_npc, a_new);
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // SE: the menu's 3D head part swap - the noted part is taken off when the menu has no old part (as PartApplyOld).
        struct PartSwapSE
        {
            static void Thunk(RE::Actor* a_actor, RE::BGSHeadPart* a_old, RE::BGSHeadPart* a_new)
            {
                auto noted = std::exchange(g_partOldSE, nullptr);
                if (!a_old && a_new && noted && noted != a_new) {
                    a_old = noted;
                    logger::info("RealMenu: head part change - old {} taken off its head with the new {} (the menu had no old part)",
                        noted->GetFormEditorID(), a_new->GetFormEditorID());
                }
                Original(a_actor, a_old, a_new);
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // SE: both calls hooked if they are the plain calls expected (bytes checked).
        void HookPartApplySE()
        {
            auto plain = [](std::uintptr_t a_site, std::uintptr_t a_target) {
                const auto   site = Addr::Here(a_site);
                std::int32_t rel = 0;
                std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
                return *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 && site + 5 + static_cast<std::intptr_t>(rel) == Addr::Here(a_target);
            };
            if (!plain(kPartChangeCallSE, kPartChangeSE) || !plain(kPartSwapCallSE, kPartSwapSE)) {
                logger::warn("RealMenu: SE head part change calls not as expected (another mod hooks them?) - not hooked");
                return;
            }
            PartChangeSE::Original = SKSE::GetTrampoline().write_call<5>(Addr::Here(kPartChangeCallSE), PartChangeSE::Thunk);
            PartSwapSE::Original = SKSE::GetTrampoline().write_call<5>(Addr::Here(kPartSwapCallSE), PartSwapSE::Thunk);
        }

        // Hooks the ChangeHeadPart handler's call to 954EA0 (bytes checked: a plain call). 0.5.109: on SE the two calls
        // above instead.
        void HookPartApplyOld()
        {
            if (Addr::IsSE()) {
                HookPartApplySE();
                return;
            }
            const auto   site = Addr::Game(kPartApplyCall);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
                site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kPartApply)) {
                logger::warn("RealMenu: head part apply call not as expected (another mod hooks it?) - not hooked");
                return;
            }
            PartApplyOld::Original = SKSE::GetTrampoline().write_call<5>(site, PartApplyOld::Thunk);
        }

        // 0.5.130 (user 2026-12-17, 1.7.104: CTD after Done on Serana / Anima Nera again on 0.5.129 - crash-05-22-28 in
        // MuFacialExpressionExtended's face update, same game path as 0.5.126's): Anima Nera's head part mesh femalehead.nif
        // (and femalebrows.nif) is a STATIC BSTriShape; its baked FaceGen nif uses BSDynamicTriShape. A runtime head build
        // gives the static shape face morph data (FMD), and the game's head morph apply 42FCC0 (1.7 437050, ID 26917) casts
        // it with AsDynamicTriShape and locks +0x168 of the null result. Its sister 4307F0 / 437990 checks for null; this
        // one does not. Its only caller is the jmp in the morph dispatcher 42FC60 (ID 26915) +0x1C (SE 3D63B0 +0x1C ->
        // 3D6410); that jmp now goes here: a shape that is not dynamic is skipped (it keeps its built shape), else the game's.
        struct HeadMorphGuard
        {
            static void Thunk(void* a_data, RE::NiAVObject* a_geo, float a_value)
            {
                if (a_geo && !a_geo->AsDynamicTriShape()) {
                    static std::atomic_bool logged{ false };
                    if (!logged.exchange(true)) {
                        logger::info("RealMenu: face morph on {} skipped - its mesh is not a dynamic mesh (the game would crash; logged once)",
                            a_geo->name.empty() ? "?" : a_geo->name.c_str());
                    }
                    return;
                }
                Original(a_data, a_geo, a_value);
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Redirects the morph dispatcher's jmp to the head morph apply (bytes checked: a plain jmp to it, its start as expected).
        void HookHeadMorphGuard()
        {
            std::uintptr_t site = 0;
            std::uintptr_t target = 0;
            if (Addr::IsSE()) {
                site = Addr::Here(0x3D63CC);
                target = Addr::Here(0x3D6410);
            } else if (const auto dispatch = Addr::ById(26915), apply = Addr::ById(26917); dispatch && apply) {
                site = dispatch + 0x1C;
                target = apply;
            }
            std::int32_t rel = 0;
            if (site) {
                std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            }
            constexpr std::uint8_t kStart[] = { 0x48, 0x85, 0xD2, 0x0F, 0x84 };  // test rdx, rdx; je (same in 1.5.97 / 1.6 / 1.7)
            if (!site || *reinterpret_cast<const std::uint8_t*>(site) != 0xE9 || site + 5 + static_cast<std::intptr_t>(rel) != target ||
                std::memcmp(reinterpret_cast<const void*>(target), kStart, sizeof(kStart)) != 0) {
                logger::warn("RealMenu: face morph guard not added (game code not as expected) - an NPC head with a static mesh can crash after Done");
                return;
            }
            HeadMorphGuard::Original = SKSE::GetTrampoline().write_branch<5>(site, HeadMorphGuard::Thunk);
            logger::info("RealMenu: face morph guard added - static head meshes are skipped instead of crashing the game");
        }

        // Hooks the ChangeWeight handler's neck morph call (bytes checked: a plain call to 432D50).
        void HookWeightNeck()
        {
            const auto   site = Addr::Game(kWeightNeckCall);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
                site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kNeckMorph)) {
                logger::warn("RealMenu: Weight neck morph call not as expected (another mod hooks it?) - not hooked");
                return;
            }
            WeightNeckMorph::Original = SKSE::GetTrampoline().write_call<5>(site, WeightNeckMorph::Thunk);
        }

        // LoadSliders' race check for the head part lists (0.4.82): in a session a hair is valid for any race, so her
        // Hair list holds every hair of her sex (ErinRace opens other hairs to Erin only for an Erin player).
        struct PartValidRace
        {
            static bool Thunk(RE::BGSHeadPart* a_part, RE::TESRace* a_race)
            {
                if (g_active && a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kHair) {
                    return true;
                }
                if (g_active && a_part && g_ownSessionParts.contains(a_part)) {  // 0.5.12: its own parts are always listed
                    return true;
                }
                return Original(a_part, a_race);
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Hooks LoadSliders' head part race check call (bytes checked: a plain call to 389960).
        void HookPartValidRace()
        {
            const auto   site = Addr::Game(kPartRaceCall);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
                site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kPartValidRace)) {
                logger::warn("RealMenu: head part race check call not as expected (another mod hooks it?) - Hair list stays race-filtered");
                return;
            }
            PartValidRace::Original = SKSE::GetTrampoline().write_call<5>(site, PartValidRace::Thunk);
        }

        // 0.4.120: the player's tint list reset (749E90: frees every mask, then builds the race's defaults from Actor
        // +0x1F8). LoadSliders calls it directly when it gets no NPC (9564DC: every reload - race / sex change, Presets
        // tab) on "the player" = our shadow block in a session, whose race is null: her whole list was freed and left
        // empty (0.4.119 log: 'preset loaded - 0 of 108 tints ... (0 layers)'; the 95A25F sex change crash). Skipped
        // for the shadow block; RaceSwitch rebuilds her list itself on a race / sex change.
        struct ResetPlayerTints
        {
            static void Thunk(std::byte* a_actor)
            {
                if (g_active.load() && g_shadow && a_actor == g_shadow) {
                    static std::atomic<bool> logged{ false };
                    if (!logged.exchange(true)) {
                        logger::info("RealMenu: the menu's tint list reset skipped for it (logged once)");
                    }
                    return;
                }
                Original(a_actor);
            }
            static inline void (*Original)(std::byte*) = nullptr;
        };

        // Hooks the tint list reset at its entry (MinHook, bytes checked).
        void HookResetPlayerTints()
        {
            constexpr std::uintptr_t kResetPlayerTints = 0x749E90;
            const auto               target = reinterpret_cast<void*>(Addr::Game(kResetPlayerTints));
            const auto               bytes = Hex(Addr::Expect(kResetPlayerTints, "488bc45741544155"));
            const auto               init = MH_Initialize();
            if (std::memcmp(target, bytes.data(), bytes.size()) != 0 || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                MH_CreateHook(target, reinterpret_cast<void*>(&ResetPlayerTints::Thunk), reinterpret_cast<void**>(&ResetPlayerTints::Original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RealMenu: tint list reset not hooked - a slider reload empties its colours");
            }
        }

        // 0.4.271 (user 2026-12-03: 'an NPC with a small height - start the camera at their head level'). Frida
        // (Tools\menu_camera_writer.js, 02:22): the RaceMenu camera's place is written by 950550 (every frame) and 95052E;
        // 95C550 (camera data 20182C0, out = xyz + rotation) blends two FIXED zoom points (copied from 31AF1A8 / 31AF1C8 by
        // 951E60) - made for a normal-height human, the actor's size is never read. In an NPC session the height it gives
        // is moved by how much lower (or higher) the actor's head is than at scale 1: head height above the 3D root x
        // (1 - 1 / root scale). Scale 1 = no change. Kept per session (head sway would move the camera).
        // 0.4.275 (user 2026-12-03, video 14-12-30: NPC sex change zooms the camera out, never the player): made ONCE per
        // session - a new value on a sex / race change (Delphine F 0.95 / M 1.0) and the 0 while her 3D was rebuilt (no
        // head) moved RaceMenu's own camera spot, and RaceMenu Enhancer drops its face zoom when that spot moves.
        struct MenuCameraHeight
        {
            static void Thunk(void* a_data, float* a_out)
            {
                Original(a_data, a_out);
                if (a_out && g_active.load()) {
                    a_out[2] += Offset();
                }
            }

            // The height change for the session's actor (0 if none / no head / scale 1).
            static float Offset()
            {
                const auto session = g_session.load();
                if (session == g_madeIn) {
                    return g_offset;  // 0.4.275: kept for the whole session
                }
                auto npc = SessionNpc();
                auto root = npc ? npc->Get3D(false) : nullptr;
                auto head = root ? root->GetObjectByName("NPC Head [Head]") : nullptr;
                if (!head) {
                    return 0.0f;  // no 3D yet: made on a later frame
                }
                const float scale = root->world.scale;
                const float height = head->world.translate.z - root->world.translate.z;
                g_madeIn = session;
                g_offset = (scale > 0.01f && height > 1.0f && std::abs(scale - 1.0f) >= 0.01f) ? height - height / scale : 0.0f;
                logger::info("RealMenu: menu camera for {} - head {:.1f} above its feet, scale {:.3f}: camera height {:+.1f}",
                    npc->GetDisplayFullName(), height, scale, g_offset);
                return g_offset;
            }

            static inline void (*Original)(void*, float*) = nullptr;
            static inline std::uint32_t g_madeIn = 0;  // 0.4.275: the session (g_session) the offset was made in
            static inline float         g_offset = 0.0f;
        };

        // Hooks the RaceMenu camera's place (95C550, MinHook, bytes checked).
        void HookMenuCameraHeight()
        {
            if (Addr::IsSE()) {  // 0.5.109: SE's twin (8BCB40) returns the height instead of writing it out - not hooked
                logger::info("RealMenu: Skyrim SE - menu camera height for tall / short NPCs not adjusted (AE only)");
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

        // 0.4.275 (user 2026-12-03, video 14-12-30 + Frida Tools\sexzoom_writer.js: an NPC sex change zooms the camera
        // out, the player's does not). The menu's AdvanceMovie (9514B0) reloads after ChangeSex / ChangeRace (menu
        // +0x1A3 / +0x1A4) and at 95173D asks for a camera move (from 31AF138 = now, to 31AF140 = a zoom point picked
        // by the menu's own zoom flag +0x1A4); 950C90 starts it on a later frame (951205) and clears both. On the NPC
        // that move put RaceMenu's camera at a far spot and RaceMenu Enhancer's face zoom was gone. For a_ms after a
        // sex / race change in an NPC session the request is dropped right after AdvanceMovie: the camera stays.
        std::atomic<std::int64_t> g_cameraHoldUntil{ 0 };  // steady_clock ms; 0 = no hold

        // Now in steady_clock milliseconds.
        std::int64_t NowMs()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        // The menu's AdvanceMovie: a camera move it asked for during a hold is dropped.
        struct MenuAdvanceMovie
        {
            static void Thunk(void* a_menu, float a_interval, std::uint32_t a_time)
            {
                auto from = reinterpret_cast<void**>(Addr::Game(kCameraMoveFrom));
                auto to = reinterpret_cast<void**>(Addr::Game(kCameraMoveTo));
                const bool askedBefore = *from || *to;
                Original(a_menu, a_interval, a_time);
                if (askedBefore || !(*from || *to) || !g_active.load()) {
                    return;
                }
                const auto until = g_cameraHoldUntil.load();
                if (until == 0 || NowMs() > until) {
                    return;
                }
                *from = nullptr;
                *to = nullptr;
                logger::info("RealMenu: RaceMenu's camera move after the sex / race change dropped - the camera stays where it was");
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
                logger::warn("RealMenu: menu AdvanceMovie not hooked - an NPC sex / race change may zoom the camera out");
            }
        }

        // Hooks the open-time LoadSliders call (bytes checked: a plain call to 956340).
        void HookOpenLoadSliders()
        {
            const auto site = Addr::Game(kOpenLoadSliders);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
                site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kLoadSliders)) {
                logger::warn("RealMenu: open-time LoadSliders call not as expected (another mod hooks it?) - not hooked");
                return;
            }
            OpenLoadSliders::Original = SKSE::GetTrampoline().write_call<5>(site, OpenLoadSliders::Thunk);
            // 0.4.67: every other LoadSliders (reloads: the game's 9515EF / 953B94 / 953B51 and skee's ReloadSliders) at its
            // entry (MinHook).
            const auto init = MH_Initialize();  // may be done already (Probe / Anims) -> MH_ERROR_ALREADY_INITIALIZED
            auto       target = reinterpret_cast<void*>(Addr::Game(kLoadSliders));
            if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                MH_CreateHook(target, reinterpret_cast<void*>(&ReloadLoadSliders::Thunk), reinterpret_cast<void**>(&ReloadLoadSliders::Original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RealMenu: LoadSliders entry not hooked - a preset load may reset its colours");
            }
        }
    }

    void HoldMenuCamera(int a_ms)
    {
        if (g_active.load()) {
            g_cameraHoldUntil = NowMs() + a_ms;
        }
    }

    void Install()
    {
        SKSE::AllocTrampoline(1024);  // 0.4.165: was 512, one more call hook
        g_slots = static_cast<std::uintptr_t*>(SKSE::GetTrampoline().allocate(16));
        g_slots[0] = 0;
        g_slots[1] = 0;
        SafeStep("HookOpenLoadSliders", [] { HookOpenLoadSliders(); });
        SafeStep("HookResetPlayerTints", [] { HookResetPlayerTints(); });  // 0.4.120
        SafeStep("HookMenuCameraHeight", [] { HookMenuCameraHeight(); });  // 0.4.271
        SafeStep("HookMenuAdvanceMovie", [] { HookMenuAdvanceMovie(); });  // 0.4.275
        SafeStep("HookSetFaceDetails", [] { HookSetFaceDetails(); });
        SafeStep("HookWeightNeck", [] { HookWeightNeck(); });
        SafeStep("HookPartApplyOld", [] { HookPartApplyOld(); });   // 0.4.165: old part taken off on a slider's first change
        SafeStep("HookHeadMorphGuard", [] { HookHeadMorphGuard(); });  // 0.5.130: static head meshes (Anima Nera) no CTD
        SafeStep("HookPartValidRace", [] { HookPartValidRace(); });  // 0.4.82: all hairs in her Hair list
        SafeStep("KeepRaceLabels", [] { KeepRaceLabels(); });     // 0.4.83: label values before any save
        SafeStep("HookFaceMorph", [] { HookFaceMorph(); });
        SafeStep("HookTintRenders", [] { HookTintRenders(); });
        SafeStep("HookPlayerTintRender", [] { HookPlayerTintRender(); });  // 0.4.151
        SafeStep("HookTintRenderRepaint", [] { HookTintRenderRepaint(); });  // 0.4.153
        SafeStep("HookBakedHead", [] { HookBakedHead(); });  // 0.4.203
        SafeStep("HookHeadBuild", [] { HookHeadBuild(); });  // 0.4.204
        SafeStep("VanillaRaceMorph::Install", [] { VanillaRaceMorph::Install(); });  // 0.4.245: EFM fix B1
        SafeStep("ErinPositioner::Install", [] { ErinPositioner::Install(); });  // 0.4.208
        SafeStep("KeepOwnLooks", [] { KeepOwnLooks(); });  // 0.4.71: Reset NPC
        SafeStep("MigrateSideFiles", [] { MigrateSideFiles(); });  // 0.4.262: older "<file>.srmnpc.<kind>" side files get their SRMNPC_ names
        SafeStep("FindOwnLooks", [] { FindOwnLooks(); });  // 0.4.98: default NPCs' own presets
        static OwnLookSink ownLookSink;
        RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESObjectLoadedEvent>(&ownLookSink);
        static MenuSink sink;
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        }
        static DoneTintSink doneTintSink;  // 0.4.256
        if (auto source = SKSE::GetNiNodeUpdateEventSource()) {
            source->AddEventSink(&doneTintSink);
        }
    }

    bool Active()
    {
        return g_active.load();
    }

    void NoteEdit(std::string_view a_what)
    {
        if (!g_active || !g_opened || std::chrono::steady_clock::now() - g_openedAt < std::chrono::milliseconds(1500)) {
            return;
        }
        if (!g_sessionEdited.exchange(true)) {
            logger::info("RealMenu: first edit in this session ({})", a_what);
        }
        // 0.5.66 (Frida 2026-12-10): RaceMenu's extra sliders (Expressions etc.) morph the baked head's FOD through skee, not
        // the game's face slider push (FaceMorph -> SyncFaceLater) - the baked shape is retaken 0.5 s after any edit too.
        static std::atomic<std::uint32_t> ticket{};
        const auto                        mine = ++ticket;
        std::thread([mine]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            if (ticket != mine || !g_active) {
                return;
            }
            SKSE::GetTaskInterface()->AddTask([]() {
                if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                    ShapeSnapshot(npc.get());
                }
            });
        }).detach();
    }

    bool SaveSwitchPreset(RE::Actor* a_actor, const std::string& a_name)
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
            SkeeSaveJson(path, a_actor);
            if (!std::filesystem::exists(jslot, ec)) {
                logger::warn("RealMenu: race / sex look not written ({})", path);
                return false;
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
                        // 0.4.127: the picked Makeup texture too ("texture" stays the original so the colour still finds
                        // its layer in the race's new list) - ApplySwitchTextures puts it back after the load
                        // (Abelone 2026-11-19: freckles came back as the race's FemaleHeadWarPaint_01)
                        if (it != g_texOrig.end()) {
                            tints.back()["srmnpcTexture"] = tint->texture->textureName.c_str();
                        }
                    }
                    ++index;
                }
                root["tintInfo"] = tints;
                // 0.4.247 (item 2): the look saved now is the actor's original - tagged, so coming back to it is known
                // without a colour compare (the tag rides in the kept look's text, also in the co-save)
                if (LookIsOriginal(npc->GetActorBase(), nullptr, "race look saved")) {
                    root["srmnpcOriginal"] = true;
                    logger::info("RealMenu: race look {} kept as the actor's ORIGINAL look", a_name);
                } else {
                    root.erase("srmnpcOriginal");
                }
                std::ofstream out(jslot, std::ios::trunc);
                out << root.dump(3);
            }
            return true;
        } catch (const std::exception& e) {
            logger::warn("RealMenu: race / sex look not kept - {}", e.what());
            return false;
        }
    }

    std::string LfErinPresetOf(RE::Actor* a_actor)
    {
        return a_actor ? LfErinPreset(a_actor) : std::string();
    }

    void TintsToRaceDefaults(std::string_view a_why)
    {
        if (g_active.load() && g_opened.load()) {
            RebuildShadowTints(a_why, true, true);  // 0.4.214: her record's colours left out (race defaults)
            return;
        }
        if (g_active.load()) {
            return;
        }
        // 0.4.190 (user 2026-11-26, live 11:54: player UBE male first visit / Default Race/Sex Reset kept 12 visible
        // layers - the female's makeup, lips, skin colour): the clean load has no tintInfo and skee writes only the
        // preset's tints, so nothing reset the player's list. Now the game's own reset (749E90, as LoadSliders does
        // it: masks freed, race defaults built from the actor's race) runs, her face is re-rendered, her skin colour
        // follows the new Skin Tone and RaceMenu.psc saves its copy (its LoadTints would bring the old one back).
        auto player = RE::PlayerCharacter::GetSingleton();
        auto base = player ? player->GetActorBase() : nullptr;
        if (!base || !player->GetRace()) {
            return;
        }
        const auto before = PlayerTints()->size();
        int        visibleBefore = 0;
        for (auto tint : *PlayerTints()) {
            visibleBefore += tint && tint->alpha > 0.0f ? 1 : 0;
        }
        REL::Relocation<void (*)(RE::PlayerCharacter*)> reset{ Addr::Game(0x749E90) };
        reset(player);
        TintEntry* skin = nullptr;
        int        visible = 0;
        for (auto tint : *PlayerTints()) {
            if (tint && !skin && tint->type == 6) {
                skin = tint;
            }
            visible += tint && tint->alpha > 0.0f ? 1 : 0;
        }
        REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
        updatePlayerTints();
        if (skin) {
            RE::NiColorA result{};
            base->SetSkinFromTint(&result, reinterpret_cast<RE::TintMask*>(skin), true);
            player->UpdateSkinColor();
        }
        SKSE::ModCallbackEvent save{ "RSM_RequestTintSave", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&save);
        logger::info("RealMenu: player's colours / makeup back to {}'s defaults ({}): {} layers, {} visible -> {} layers, {} visible; RaceMenu's copy saved",
            player->GetRace()->GetFormEditorID(), a_why, before, visibleBefore, PlayerTints()->size(), visible);
    }

    void TintsFromRecord(std::string_view a_why)
    {
        if (g_active.load() && g_opened.load()) {
            RebuildShadowTints(a_why, true, false, true);  // forced: picked Makeup textures off, record colours on (0.5.87: + template body colour)
        }
    }

    void TintsFollowRace(std::string_view a_why)
    {
        if (g_active.load() && g_opened.load()) {
            RebuildShadowTints(a_why);
            FaceSetFollowsRace("race change");  // 0.4.154
        }
    }

    void GuardPlayerReloads(int a_ms)
    {
        g_playerReloadGuardUntil = a_ms > 0 ? (std::chrono::steady_clock::now() + std::chrono::milliseconds(a_ms)).time_since_epoch().count() : 0;
    }

    void RescanOwnLooks(std::string_view a_why)
    {
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownLookFiles.clear();
            g_bakedHeads.clear();  // 0.4.204: read again with the files
        }
        logger::info("RealMenu: own looks read again ({})", a_why);
        FindOwnLooks();
    }

    void KeepOwnLooksAgain();  // below (0.5.18)

    void OwnLooksGameLoading()
    {
        KeepOwnLooksAgain();  // 0.5.18: once, at the first game load / new game
        RestoreAdoptedLooks();  // 0.5.30: looks adopted in the last loaded save are its own only
        std::lock_guard lock(g_ownLookLock);
        g_ownLookApplied.clear();
        g_ownLookDone.clear();
    }

    // 0.4.189 (user 2026-11-26: Tuthul showed her old look after a load, no 'own look' line in the log): the 3D-loaded
    // event alone missed her. 3 s after each game load every loaded NPC with an own preset whose LoadCharacterEx has
    // not answered yet gets it (again). A second call while the first is still on its way only rebuilds her once more.
    void OwnLooksAfterLoad()
    {
        // 0.4.201: runs with no own look on disk too (the guard below looks for NPCs whose look file is missing)
        std::thread([]() {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            SKSE::GetTaskInterface()->AddTask([]() {
                if (g_active) {
                    return;
                }
                auto lists = RE::ProcessLists::GetSingleton();
                if (!lists) {
                    return;
                }
                int        checked = 0, put = 0, missing = 0, adopted = 0;
                const auto lf = LfFollowers();
                for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
                    for (auto& handle : *handles) {
                        auto actor = handle.get();
                        if (!actor || actor->IsDeleted() || !actor->Is3DLoaded()) {
                            continue;
                        }
                        // 0.5.100 (Japanese game CTD here: a C++ exception from one NPC ended the game): each NPC on its own - an
                        // exception is logged and the next NPC is checked
                        try {
                            adopted += AdoptPatchedLook(actor.get(), "3 s after the game load") ? 1 : 0;  // 0.5.30
                            const auto name = OwnPresetName(actor.get());
                            bool       wanted = false;
                            bool       hasFile = false;
                            {
                                std::lock_guard lock(g_ownLookLock);
                                hasFile = !name.empty() && g_ownLookFiles.contains(OwnStem(name));
                                wanted = hasFile && !g_ownLookDone.contains(name);
                            }
                            // 0.4.201 guard (user 2026-11-26: "make sure this doesn't happen again"): a default NPC on another race /
                            // sex than her plugin's in this save (a session changed it) with no look file of hers = her face can
                            // show wrong - a warning (log + Logging page Plugin status) instead of finding it by eye
                            auto base = actor->GetActorBase();
                            auto race = actor->GetRace();
                            if (!name.empty() && !hasFile && base && race && !lf.contains(actor->GetFormID()) && !lf.contains(base->GetFormID())) {
                                const auto own = OwnRaceSex(base);
                                if (own && (own->first != race->GetFormID() || own->second != (base->GetSex() == RE::SEX::kFemale))) {
                                    ++missing;
                                    logger::warn("RealMenu: after the game load - {} [{:08X}] is on another race / sex than its plugin's ({} {}) but has no look file - its face may look wrong: open RaceMenu on it and press Done, or Reset NPC",
                                        actor->GetDisplayFullName(), actor->GetFormID(), race->GetFormEditorID(),
                                        base->GetSex() == RE::SEX::kFemale ? "female" : "male");
                                }
                            }
                            if (!wanted) {
                                continue;
                            }
                            ++checked;
                            if (!OwnPresetComplete(name)) {
                                logger::warn("RealMenu: after the game load - {} [{:08X}] own look {} is incomplete on disk, not put on", actor->GetDisplayFullName(), actor->GetFormID(), name);
                                continue;
                            }
                            logger::info("RealMenu: after the game load - {} [{:08X}] has no own look on yet, {} goes on it", actor->GetDisplayFullName(), actor->GetFormID(), name);
                            ApplyOwnLook(actor.get(), name, "after the game load");
                            ++put;
                        } catch (const std::exception& e) {
                            logger::error("RealMenu: after the game load - [{:08X}] skipped: {}", actor->GetFormID(), e.what());
                        } catch (...) {
                            logger::error("RealMenu: after the game load - [{:08X}] skipped: unknown error", actor->GetFormID());
                        }
                    }
                }
                logger::info("RealMenu: after the game load - {} loaded NPC(s) still without their own look, {} put on, {} with a missing look file, "
                             "{} patched look(s) adopted", checked, put, missing, adopted);
            });
        }).detach();
    }

    RE::BSTSmartPointer<RE::BSScript::Object> RaceMenuScript()
    {
        RE::BSTSmartPointer<RE::BSScript::Object> object;
        auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        auto data = RE::TESDataHandler::GetSingleton();
        auto quest = data ? data->LookupForm<RE::TESQuest>(0x800, "RaceMenu.esp") : nullptr;
        if (!policy || !quest) {
            return object;
        }
        const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
        if (handle == policy->EmptyHandle()) {
            return object;
        }
        RE::BSSpinLockGuard lock(vm->attachedScriptsLock);
        const auto          it = vm->attachedScripts.find(handle);
        if (it == vm->attachedScripts.end()) {
            return object;
        }
        for (auto& script : it->second) {
            auto o = script.get();
            if (o && o->type && o->type->GetName() && _stricmp(o->type->GetName(), "RaceMenu") == 0) {
                object.reset(o);
                break;
            }
        }
        return object;
    }

    void GuardTintTypes(std::string_view a_moment)
    {
        auto object = RaceMenuScript();
        auto types = object ? object->GetVariable("_tintTypes") : nullptr;
        if (!types) {
            logger::warn("RealMenu: RaceMenu's _tintTypes not found ({}, script {}) - pale-face guard skipped", a_moment,
                object ? "found" : "NOT found");
            return;
        }
        const auto raw = static_cast<int>(types->GetType().GetRawType());
        if (types->GetType().GetRawType() != RE::BSScript::TypeInfo::RawType::kIntArray) {
            logger::warn("RealMenu: RaceMenu's _tintTypes has type {} (not int[]) ({}) - pale-face guard skipped", raw, a_moment);
            return;
        }
        auto array = types->GetArray();
        if (!array || array->empty()) {
            // 0.4.90 (0.4.89 log: "not found" at every call): None - LoadDefaults reads 0 from it on every load.
            // 0.5.57 (user video 2026-12-10 12-07-29: the player's Makeup tab empty after an NPC session until a preset load):
            // [0] alone left every other type 0, so RaceMenu's Makeup list (UpdateColors: type;;colour;;texture per layer)
            // showed nothing - now each entry is the type of the player's layer at that index, as RaceMenu's SaveTints writes it
            std::vector<std::int32_t> fresh(128, 0);
            std::size_t               filled = 0;
            if (auto list = PlayerTints()) {
                for (std::uint32_t i = 0; i < list->size() && i < fresh.size(); ++i) {
                    if (auto tint = (*list)[i]) {
                        fresh[i] = static_cast<std::int32_t>(tint->type);
                        ++filled;
                    }
                }
            }
            if (fresh[0] == 0) {
                fresh[0] = kSkinToneType;
            }
            RE::BSScript::PackValue(types, fresh);
            logger::info("RealMenu: RaceMenu's _tintTypes was {} - now int[128] from the player's {} layer types, [0] = {} ({})",
                array ? "empty" : "None", filled, fresh[0], a_moment);
            return;
        }
        auto&      first = (*array)[0];
        const auto value = first.IsInt() ? first.GetSInt() : -1;
        if (value != 0) {
            logger::info("RealMenu: RaceMenu's _tintTypes ok ({} entries, [0] = {}) ({})", array->size(), value, a_moment);
            return;
        }
        first.SetSInt(kSkinToneType);
        logger::info("RealMenu: RaceMenu's _tintTypes[0] was 0 - set to {} (Skin Tone) so the next load keeps its colour copy ({})",
            kSkinToneType, a_moment);
    }

    RE::NiPointer<RE::Actor> SessionActor()
    {
        return g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
    }

    bool HoldPlayerReset3D(RE::Actor* a_actor, bool a_updateWeight)
    {
        if (const auto held = g_holdResetOf.load(); held && a_actor && a_actor->GetFormID() == held) {
            logger::info("RealMenu: Reset NPC - skee's rebuild of it held back (clean load; its 3D is already its own look)");
            return true;
        }
        if (!g_active || !a_actor || a_actor != RE::PlayerCharacter::GetSingleton()) {
            return false;
        }
        if (a_updateWeight) {
            g_playerResetWeight = true;
        }
        if (!g_playerResetHeld.exchange(true)) {
            logger::info("RealMenu: a 3D rebuild of the player held back until the session ends");
        }
        return true;
    }

    bool SkipNameEntry(const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_count)
    {
        static std::atomic<bool> skipping{ false };  // ShowTextEntry swallowed, its ShowTextEntryField follows at once
        if (!g_active || !a_method) {
            return false;
        }
        // 0.4.96: the field call right after it would open the (virtual) keyboard text input with no box shown.
        if (std::strcmp(a_method, "ShowTextEntryField") == 0) {
            return skipping.load();
        }
        if (std::strcmp(a_method, "ShowTextEntry") != 0 || a_count < 1 || !a_args[0].IsBool() || !a_args[0].GetBool()) {
            return false;
        }
        skipping = true;
        // Next frame (not inside the game's own call). 0.4.95 sent ChangeName() = the box's Cancel: back to the menu,
        // stuck (user). The menu closes only on an accepted name (95A660 writes it to HER base - site 95A690 - and sets
        // the menu's done flag +0x1A1): so her own current name is sent - nothing changes.
        SKSE::GetTaskInterface()->AddTask([]() {
            skipping = false;
            auto        npc = SessionNpc();
            auto        base = npc ? npc->GetActorBase() : nullptr;
            if (npc) {  // 0.5.66: its baked head's shape with every edit, still in the menu
                const auto moved = ShapeSnapshot(npc.get());
                if (moved >= 0) {
                    logger::info("RealMenu: {} - baked head shape retaken at Done pressed ({} vertices moved since the last one)", npc->GetDisplayFullName(), moved);
                }
            }
            const char* own = base ? base->GetFullName() : nullptr;
            const std::string name = own && own[0] ? own : (npc ? npc->GetDisplayFullName() : "");
            auto         menu = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME);
            auto         movie = menu ? menu->uiMovie.get() : nullptr;
            RE::GFxValue delegate;
            if (name.empty() || !movie || !movie->GetVariable(&delegate, "_global.gfx.io.GameDelegate") || !delegate.IsObject()) {
                logger::warn("RealMenu: name box skip - no name / GameDelegate, the menu may not close");
                return;
            }
            RE::GFxValue args[2];
            args[0] = "ChangeName";
            movie->CreateArray(&args[1]);
            args[1].PushBack(RE::GFxValue(name.c_str()));
            delegate.Invoke("call", nullptr, args, 2);
            logger::info("RealMenu: Done on an NPC - name box skipped, its own name '{}' kept", name);
        });
        return true;
    }

    bool FillMakeupList(RE::GFxMovie* a_movie, const RE::GFxValue* a_args, std::uint32_t a_count)
    {
        auto list = g_active && g_opened ? ShadowTints() : nullptr;
        if (!list || !a_movie || !a_args || a_count < 1 || !a_args[0].IsString()) {
            return false;
        }
        auto       npc = SessionNpc();
        auto       base = npc ? npc->GetActorBase() : nullptr;
        auto       hair = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
        // 0.5.41 (user video 2026-12-05 23-17-30: Delphine's Hair Color box black, her hair blonde): no hair colour form ->
        // the colour her hair shows (the box was 0 = black); no hair mesh with a hair tint either -> black as before.
        // 0.5.27 (user video 2026-12-09 20-01-16, Eudora: box black, hair light): a colour form whose colour is not what the
        // hair shows (SkyPatcher copyVisualStyle puts the template's form back on each load; the hair shows its look's
        // colour from skee) -> the shown colour, and once per session the session hair colour is set to it (else Done
        // would save the form's colour)
        // 0.5.28 (user video 2026-12-09 20-16-35: 0.5.27 never fired - the list is built right after the menu's head rebuild,
        // when the hair still shows the FORM's colour; skee recolours it from the look a moment later, and Done then saved the
        // form's 101212 = black hair): with its own look on, that look file's actor.hairColor is the colour its hair shows
        // (skee puts it on every head build); the meshes are read only without one
        std::optional<std::uint32_t> shown;
        if (!g_ownPreset.empty() && g_lfPreset == g_ownPreset) {
            try {
                std::ifstream in(PresetJslot(g_ownPreset));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (root.is_object() && root.contains("actor") && root["actor"].is_object() && root["actor"].contains("hairColor") &&
                    root["actor"]["hairColor"].is_number_unsigned()) {
                    shown = root["actor"]["hairColor"].get<std::uint32_t>() & 0xFFFFFF;
                }
            } catch (const std::exception&) {
            }
        }
        if (!shown) {
            shown = ShownHairColor(npc.get());
        }
        const std::uint32_t formRgb = hair ? std::uint32_t(hair->color.red) << 16 | std::uint32_t(hair->color.green) << 8 | hair->color.blue : 0u;
        auto       channelsDiffer = [](std::uint32_t a, std::uint32_t b) {
            for (int sh : { 16, 8, 0 }) {
                if (std::abs(static_cast<int>((a >> sh) & 0xFF) - static_cast<int>((b >> sh) & 0xFF)) > 3) {
                    return true;
                }
            }
            return false;
        };
        // 0.5.32 (user video 2026-12-09 21-38-40: a preset's hair colour needed two loads): only before the session's first
        // edit - after a preset load / Hair Color pick the form IS the wanted colour; the look file is still the old look's
        const bool formWrong = hair && shown && !g_sessionEdited.load() && channelsDiffer(formRgb, *shown);
        const auto hairColor = 0xFF000000u | (hair && !formWrong ? formRgb : shown.value_or(formRgb));
        if (formWrong) {
            static std::uint32_t fixedSession = 0;
            if (std::exchange(fixedSession, g_session.load()) != g_session.load()) {
                logger::info("RealMenu: {} - hair colour form {:08X} is {:06X} but its hair shows {:06X} - the Hair Color box and its session "
                             "hair colour use the shown colour",
                    npc->GetDisplayFullName(), hair->GetFormID(), formRgb, *shown);
                SKSE::GetTaskInterface()->AddTask([rgb = *shown]() {
                    if (auto session = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                        SetSessionHairColor(session.get(), rgb);
                    }
                });
            }
        }
        std::vector<std::string> entries;
        entries.push_back(std::format("128;;{};;", static_cast<std::int32_t>(hairColor)));  // RaceMenu.psc: TINT_TYPE_HAIR first
        for (auto tint : *list) {
            if (tint) {
                entries.push_back(std::format("{};;{};;{}", tint->type, static_cast<std::int32_t>(TintColor(tint)),
                    tint->texture ? tint->texture->textureName.c_str() : ""));
            }
        }
        // UI.InvokeStringA: one string argument per array element (string[128]) - replaced in place.
        auto args = const_cast<RE::GFxValue*>(a_args);
        for (std::uint32_t i = 0; i < a_count; ++i) {
            RE::GFxValue value;
            // Unused slots as RaceMenu.psc sends them (0.4.76). An empty string here made the panel see a tint of type
            // NaN, and its SetSliderColors searched the whole slider list once for every such slot (~100 x) - the
            // 0.13 s freeze per colour slider step on an NPC.
            a_movie->CreateString(&value, i < entries.size() ? entries[i].c_str() : "0;;0;;");
            args[i] = value;
        }
        static bool logged = false;
        if (!logged) {
            logged = true;
            logger::info("RealMenu: Makeup list = its {} tints (was the player's; {} slots)", entries.size() - 1, a_count);
        }
        return true;
    }

    namespace
    {
        // 0.4.133: a head part as it can be saved in a preset. ErinRace makes a runtime copy of each part it morphs,
        // editor ID "ErinMorphs<n>_<original editor ID>*<n>" (ErinRace.log: ErinMorphs1_aaErin2SGBrows09_Highpoly*21),
        // in its own ID range (BFFxxx, not stable between game runs): that copy gives the original part, found by its
        // editor ID (null if it can't be found). Any other part is returned as it is.
        RE::BGSHeadPart* ErinRealPart(RE::BGSHeadPart* a_part)
        {
            const std::string_view id = a_part ? a_part->GetFormEditorID() : "";
            const auto             star = id.rfind('*');
            const auto             under = id.find('_');
            if (!id.starts_with("ErinMorphs") || star == std::string_view::npos || under == std::string_view::npos || under + 1 >= star) {
                return a_part;
            }
            const std::string original(id.substr(under + 1, star - under - 1));
            auto              real = RE::TESForm::LookupByEditorID<RE::BGSHeadPart>(original);
            logger::info("RealMenu: Erin runtime head part {} [{:08X}] -> {} {}", id, a_part->GetFormID(), original,
                real ? std::format("[{:08X}] kept for the preset", real->GetFormID()) : std::string("not found - not kept"));
            return real;
        }
    }

    RE::BGSHeadPart* ErinRealPartOf(RE::BGSHeadPart* a_part)
    {
        return ErinRealPart(a_part);
    }

    void HeadPartChanged(RE::TESNPC* a_npc, RE::BGSHeadPart* a_part)
    {
        if (!g_active || !a_npc) {
            return;
        }
        auto npc = SessionNpc();
        if (npc && npc->GetActorBase() == a_npc) {
            // Only real parts from a plugin (Erin makes runtime parts with no file) and only after the menu is open.
            // 0.4.133: Erin's runtime copies DO carry ErinRace.esm (IDs BFFxxx, new each game run) - saved into Ciel's
            // preset at Done after a race switch, her face / eyes / brows were wrong after the next load. The real part
            // the copy was made from is kept instead; none found = not kept (the preset's own part stays).
            if (g_opened && a_part && !a_part->IsExtraPart() && a_part->GetFile(0)) {
                if (auto real = ErinRealPart(a_part)) {
                    g_partsChanged[static_cast<std::uint32_t>(real->type.get())] = real;
                }
            }
            SKSE::GetTaskInterface()->AddTask(WatchLiveTint);
            if (a_part && EyesOrBrows(static_cast<int>(a_part->type.underlying())) && g_shape && g_shape->base == a_npc) {
                // 0.5.90: the baked eye / brow placement onto the new part. 0.5.91 (user: 'speed it up' - the eye showed ~150 ms
                // in the wrong place): the next main thread task (its 3D goes on in the same menu step), then every frame
                SKSE::GetTaskInterface()->AddTask([]() { ShapeOnPartSwap(60); });
            } else if (a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kEyes) {  // 0.5.92: runtime head - its saved placement
                SKSE::GetTaskInterface()->AddTask([h = npc->GetHandle()]() { EyesFromLook(h, 60); });
            }
            FacePaintFollowSoon();  // 0.4.225: face paint onto her new face mesh
            SkinLogSoon("1 s after a head part change");  // 0.4.85
        }
    }

    namespace
    {
        // 0.4.242 (user: a walking actor walks in place in RaceMenu NPC). RaceMenu freezes the actor's AI but keeps
        // animating the actor, so a walk at open plays in place (0.4.107-0.4.116 failed). APMF's movement block (MIT, idea only; Frida
        // 2026-11-28: a walking guard stood still in < 0.5 s, walked on 0.5 s after the release): the actor's move goal
        // parked on the actor's own spot + mover locked, BEFORE the menu opens. The actor's package stays. Main thread only.
        RE::ActorHandle g_holdNpc;

        namespace HoldFn
        {
            // Actor::SetDontMove(bool) - locks the mover (alone it leaves a walk in place).
            void SetDontMove(RE::Actor* a_actor, bool a_dontMove)
            {
                static REL::Relocation<void (*)(RE::Actor*, bool)> func{ REL::RelocationID(36490, 37489) };
                func(a_actor, a_dontMove);
            }

            // Actor::KeepOffsetFromActor(target, offset, angle, catchUpRadius, followRadius) - the actor's move goal.
            void KeepOffsetFromActor(RE::Actor* a_actor, const RE::ActorHandle& a_target, const RE::NiPoint3& a_offset,
                const RE::NiPoint3& a_angle, float a_catchUp, float a_follow)
            {
                static REL::Relocation<void (*)(RE::Actor*, const RE::ActorHandle&, const RE::NiPoint3&, const RE::NiPoint3&, float, float)> func{
                    REL::RelocationID(36870, 37894)
                };
                func(a_actor, a_target, a_offset, a_angle, a_catchUp, a_follow);
            }

            // Actor::ClearKeepOffsetFromActor() - the actor's move goal back to its package.
            void ClearKeepOffsetFromActor(RE::Actor* a_actor)
            {
                static REL::Relocation<void (*)(RE::Actor*)> func{ REL::RelocationID(36871, 37895) };
                func(a_actor);
            }
        }

        // 0.4.246 (user video 2026-11-28 23-18-45: Embry sat on the ground - the menu camera aimed at a standing head):
        // an actor sitting / sleeping / in furniture (sit-sleep state not normal) is taken out of it at once
        // (Actor::StopInteractingQuick, Frida 2026-11-28: Embry sitting 3 -> 0 at once, stayed 0). Returns true when it was.
        bool StandUp(RE::Actor* a_npc)
        {
            const auto state = a_npc ? a_npc->AsActorState()->GetSitSleepState() : RE::SIT_SLEEP_STATE::kNormal;
            if (state == RE::SIT_SLEEP_STATE::kNormal) {
                return false;
            }
            a_npc->StopInteractingQuick(true);
            logger::info("RealMenu: {} was sitting / sleeping / in furniture (state {}) - stood up before the menu", a_npc->GetDisplayFullName(),
                static_cast<int>(state));
            return true;
        }

        // Holds a moving actor still (goal = its own spot, mover locked). A standing actor is left alone (2026-11-15 rule:
        // the actor's idle is kept). 0.4.246: one just stood up (a_force) is held too, so its AI does not sit it down again
        // before the menu opens. Returns true when the actor is now held.
        // 0.4.249 (user video 2026-11-29 00-08-26: Delphine walked in place - reopened 1.6 s after Done released her, her AI
        // had started a walk, IsMoving still false so she was not held): EVERY actor is held now (no idle reset - a
        // standing actor keeps its idle).
        bool HoldStill(RE::Actor* a_npc, bool a_force = false)
        {
            if (!a_npc) {
                return false;
            }
            // 0.4.251 (user video 2026-11-29 09-20-23: Delphine in an idle action - hands out at the fire - walked out of the
            // camera in the menu; user: 'doesn't do any actions and just plays the idle'): her current idle action is
            // stopped and her graph goes to the default standing idle (replaces the 2026-11-15 'keep her idle' rule).
            if (auto process = a_npc->GetActorRuntimeData().currentProcess) {
                process->StopCurrentIdle(a_npc, true);
            }
            const bool idleReset = a_npc->NotifyAnimationGraph("IdleForceDefaultState");
            const RE::ActorHandle self = a_npc->GetHandle();
            const RE::NiPoint3    zero{ 0.0f, 0.0f, 0.0f };
            HoldFn::KeepOffsetFromActor(a_npc, self, zero, zero, 20.0f, 10.0f);
            HoldFn::SetDontMove(a_npc, true);
            g_holdNpc = self;
            logger::info("RealMenu: {} {} - held still before the menu (move goal = the actor's own spot + DontMove; idle action stopped, default idle {})",
                a_npc->GetDisplayFullName(), a_force ? "just stood up" : a_npc->IsMoving() ? "was moving" : "standing", idleReset ? "on" : "NOT taken");
            return true;
        }

        std::set<RE::FormID> g_frozen;  // 0.5.39: actors frozen with the Freeze NPC Toggle hotkey (main thread)
        std::set<RE::FormID> g_frozenShown;  // 0.5.107: a copy for the Actors table's Frozen column (any thread, g_frozenLock)
        std::mutex           g_frozenLock;

        // 0.5.107: g_frozen copied for other threads (after every change, main thread).
        void SyncFrozenShown()
        {
            std::lock_guard lock(g_frozenLock);
            g_frozenShown = g_frozen;
        }

        // Lets a held actor go again (its package moves it on). Safe to call when nobody is held.
        void ReleaseHold()
        {
            if (!g_holdNpc) {
                return;
            }
            if (auto npc = g_holdNpc.get(); npc && g_frozen.contains(npc->GetFormID())) {  // 0.5.39: stays frozen (hotkey)
                logger::info("RealMenu: {} stays frozen after the menu (Freeze NPC Toggle hotkey)", npc->GetDisplayFullName());
                g_holdNpc.reset();
                return;
            }
            if (auto npc = g_holdNpc.get()) {
                HoldFn::ClearKeepOffsetFromActor(npc.get());
                HoldFn::SetDontMove(npc.get(), false);
                logger::info("RealMenu: {} released (the actor moves with its own AI again)", npc->GetDisplayFullName());
            }
            g_holdNpc.reset();
        }

        // Chain step: waits until the held actor has stopped (checked every 100 ms on the main thread, 1.5 s max), so
        // the menu opens on a standing pose. Nobody held: goes on at once.
        void WaitStopped(Papyrus::Done a_done, int a_left)
        {
            auto  npc = g_holdNpc.get();
            float speed = 0.0f;  // 0.4.249: the animation's walk speed too (a walk starts before IsMoving says so)
            if (npc) {
                npc->GetGraphVariableFloat("Speed", speed);
            }
            const bool moving = npc && (npc->IsMoving() || speed > 5.0f);
            if (!moving || a_left <= 0) {
                if (npc) {
                    logger::info("RealMenu: {} {} (animation speed {:.0f}) - opening the menu", npc->GetDisplayFullName(),
                        moving ? "still moving after 1.5 s" : "stands still", speed);
                }
                a_done(Papyrus::Variable{});
                return;
            }
            std::thread([a_done, a_left]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                SKSE::GetTaskInterface()->AddTask([a_done, a_left]() { WaitStopped(a_done, a_left - 1); });
            }).detach();
        }

        // 0.5.34 step watch: one bone sample, offsets in the actor root's own frame (turning does not count).
        struct StepSample
        {
            std::chrono::steady_clock::time_point t;
            RE::NiPoint3                          pos;   // actor position (travel)
            RE::NiPoint3                          left;  // left foot - root
            RE::NiPoint3                          right; // right foot - root
            float                                 headZ = 0.0f;
        };

        // 0.5.34 step watch state (main thread only).
        struct StepWatchState
        {
            RE::NiAVObject*         root = nullptr;  // compared only, never dereferenced once stale
            std::deque<StepSample>  samples;
            std::string             state;           // last logged state
            std::string             pending;         // a new state waiting for kStepHold
            std::chrono::steady_clock::time_point pendingSince;
            std::chrono::steady_clock::time_point stepSince;
            double                  steppingSecs = 0.0;
        };
        StepWatchState g_stepWatch;

        constexpr float kStepLift = 3.0f;    // BOTH feet rise / fall more than this (units) in 1 s = stepping (Frida step_watch.js)
        constexpr float kStepWalk = 40.0f;   // the actor travelled more than this in 1 s = walking
        constexpr auto  kStepHold = std::chrono::milliseconds(400);  // a new state must last this long before it is logged

        // Offset of a_p from a_root in a_root's own frame (R^T * d).
        RE::NiPoint3 InRootFrame(const RE::NiTransform& a_root, const RE::NiPoint3& a_p)
        {
            const auto  d = a_p - a_root.translate;
            const auto& m = a_root.rotate.entry;
            return { m[0][0] * d.x + m[1][0] * d.y + m[2][0] * d.z, m[0][1] * d.x + m[1][1] * d.y + m[2][1] * d.z,
                m[0][2] * d.x + m[1][2] * d.y + m[2][2] * d.z };
        }

        std::string MoveStateText(RE::Actor* a_actor);  // 0.4.257, defined further down

        // Main thread, every 50 ms of a session: samples the actor's feet / head, logs its state when it changes.
        void StepWatchTick(RE::Actor* a_actor)
        {
            auto&      w = g_stepWatch;
            const auto now = std::chrono::steady_clock::now();
            auto       root = a_actor->Get3D(false);
            if (!root) {
                w.root = nullptr;
                w.samples.clear();
                return;
            }
            if (root != w.root) {  // new 3D (DoReset3D / rebuild): its bones are new
                if (w.root) {
                    logger::info("RealMenu: step watch - {}: new 3D (rebuild), state was {}", a_actor->GetDisplayFullName(),
                        w.state.empty() ? "unknown" : w.state);
                }
                w.root = root;
                w.samples.clear();
            }
            auto lf = root->GetObjectByName("NPC L Foot [Lft ]");
            auto rf = root->GetObjectByName("NPC R Foot [Rft ]");
            auto hd = root->GetObjectByName("NPC Head [Head]");
            if (!lf || !rf) {
                return;
            }
            const auto& rw = root->world;
            w.samples.push_back({ now, a_actor->GetPosition(), InRootFrame(rw, lf->world.translate), InRootFrame(rw, rf->world.translate),
                hd ? hd->world.translate.z - rw.translate.z : 0.0f });
            while (!w.samples.empty() && now - w.samples.front().t > std::chrono::seconds(1)) {
                w.samples.pop_front();
            }
            if (w.samples.size() < 10 || now - w.samples.front().t < std::chrono::milliseconds(800)) {
                return;
            }
            float lzMin = 1e9f, lzMax = -1e9f, rzMin = 1e9f, rzMax = -1e9f, hMin = 1e9f, hMax = -1e9f, moved = 0.0f;
            for (const auto& s : w.samples) {
                lzMin = (std::min)(lzMin, s.left.z);
                lzMax = (std::max)(lzMax, s.left.z);
                rzMin = (std::min)(rzMin, s.right.z);
                rzMax = (std::max)(rzMax, s.right.z);
                hMin = (std::min)(hMin, s.headZ);
                hMax = (std::max)(hMax, s.headZ);
                moved = (std::max)(moved, s.pos.GetDistance(w.samples.front().pos));
            }
            const float lz = lzMax - lzMin, rz = rzMax - rzMin;
            const std::string state = moved > kStepWalk ? "walking" : (lz > kStepLift && rz > kStepLift) ? "STEPPING IN PLACE" : "still";
            if (state == w.state) {
                w.pending.clear();
                return;
            }
            if (w.pending != state) {
                w.pending = state;
                w.pendingSince = now;
                return;
            }
            if (now - w.pendingSince < kStepHold) {
                return;
            }
            if (w.state == "STEPPING IN PLACE") {
                w.steppingSecs += std::chrono::duration<double>(now - w.stepSince).count();
            }
            if (state == "STEPPING IN PLACE") {
                w.stepSince = now;
            }
            w.state = state;
            w.pending.clear();
            logger::info("RealMenu: step watch - {}: {} (feet lift {:.1f} / {:.1f}, head bob {:.1f}, moved {:.1f} in 1 s; {})",
                a_actor->GetDisplayFullName(), state, lz, rz, hMax - hMin, moved, MoveStateText(a_actor));
        }

        // 0.5.34 (user 2026-12-05, walk in place hunt): any thread; watches the session actor's steps until the session
        // ends (g_session changes), then logs how long it stepped in place.
        void StartStepWatch(RE::ActorHandle a_actor, std::uint32_t a_session)
        {
            SKSE::GetTaskInterface()->AddTask([]() { g_stepWatch = StepWatchState{}; });
            std::thread([a_actor, a_session]() {
                while (g_active && g_session == a_session) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    SKSE::GetTaskInterface()->AddTask([a_actor, a_session]() {
                        auto actor = a_actor.get();
                        if (actor && g_active && g_session == a_session) {
                            StepWatchTick(actor.get());
                        }
                    });
                }
                SKSE::GetTaskInterface()->AddTask([a_actor]() {
                    auto& w = g_stepWatch;
                    if (w.state == "STEPPING IN PLACE") {
                        w.steppingSecs += std::chrono::duration<double>(std::chrono::steady_clock::now() - w.stepSince).count();
                    }
                    auto actor = a_actor.get();
                    logger::info("RealMenu: step watch - {}: session over, stepped in place {:.1f} s in total", actor ? actor->GetDisplayFullName() : "?",
                        w.steppingSecs);
                });
            }).detach();
        }
    }

    namespace
    {
        // 0.5.62 (user videos 2026-12-10 14-16-15 / 14-21-35: Expressions on Nyrified Riverwood Delphine moved only her mouth):
        // RaceMenu's Expressions sliders (COtR addon's sliders\Trixter.ini: female EXPR_<name>, male EXPR1_<name>) move morphs of
        // the extra tris a morphs.ini names for a part's face slider (chargen) tri path. Nyrified's head (3832 vertices, HPH
        // mesh) names the vanilla path, whose expression tri has 996 vertices - skee skips a tri of another vertex count
        // (TRIFile::Apply), so only the vanilla mouth moved. Here: a part with no expression tri of its own vertex count gets a
        // copy of its OWN expression tri (the game's dialogue faces) with the morphs renamed EXPR_ / EXPR1_, named in a
        // morphs.ini in its plugin's FaceGenMorphs folder (skee reads <plugin>\morphs.ini of every loaded plugin, lines add up).
        // 0.5.127: '#' - skee 0.5.0 does not take ';' as a comment (skee.log 'ReadMorphs Error - Line (1) ... no left-hand side');
        // files written before start with kExprMarkOld (still ours: read past / deleted the same way)
        constexpr const char* kExprMark = "# ShowRaceMenu NPC - expressions for replacer heads (written at game start)";
        constexpr const char* kExprMarkOld = "; ShowRaceMenu NPC - expressions for replacer heads (written at game start)";
        // 0.5.74-0.5.80: first line of our old files in FaceGenMorphs\<plugin>\ (a plugin's BSA list copied loose) - deleted
        // at plugin load since 0.5.81
        constexpr const char* kBsaCopyMark = "# ShowRaceMenu NPC - loose copy of this plugin's morphs.ini from its BSA (RaceMenu reads loose ones only)";
        // 0.5.81: first line of Meshes\ShowRaceMenuNPC\morphs.ini (plugins' BSA-only morph lists, CopyBsaMorphInis)
        constexpr const char* kListMark = "# ShowRaceMenu NPC - RaceMenu morph lists of plugins whose list is only in their BSA (written at game start)";

        // 0.5.81 (user 2026-12-11: our morph lists in a ShowRaceMenuNPC folder, not in other plugins' FaceGenMorphs folders):
        // skee64 0.4.20 FaceMorphInterface::ReadMorphs (re-notes 'skee 0.4.20 morph lists') is hooked; at its first call
        // (LoadMods, kDataLoaded) it also reads our two list files. skee takes the 3 path strings BY VALUE and destroys them -
        // each part is <= 15 chars, so the text stays inside the string object (no heap block crosses the two DLLs' runtimes).
        // 0.5.109: its address per RaceMenu build: Skee::Get().readMorphs (0.4.20 B9120, 0.4.16 5C270).
        using ReadMorphsFn = void (*)(void* a_this, std::string* a_fixedPath, std::string* a_modName, std::string* a_fileName);
        ReadMorphsFn g_readMorphs = nullptr;    // skee's original (MinHook trampoline)
        void*        g_morphInterface = nullptr;  // skee's FaceMorphInterface - set at its first ReadMorphs

        // one of our list files: its path (fixedPath + modName + fileName for skee) and its Data path for writing
        struct ListFile
        {
            std::string_view a, b, c;
            const char*      data;
        };
        constexpr ListFile kBsaList{ "Meshes\\ShowRace", "MenuNPC\\", "morphs.ini", "Data/meshes/ShowRaceMenuNPC/morphs.ini" };
        constexpr ListFile kExprList{ "Meshes\\ShowRace", "MenuNPC\\", "expressions.ini", "Data/meshes/ShowRaceMenuNPC/expressions.ini" };
        static_assert(kBsaList.a.size() <= 15 && kBsaList.b.size() <= 15 && kBsaList.c.size() <= 15 && kExprList.c.size() <= 15,
            "skee frees these strings - they must fit std::string's inline buffer");

        // skee reads one of our list files into its morph map (duplicates are ignored there).
        void ReadOurList(void* a_this, const ListFile& a_file)
        {
            if (!g_readMorphs || !a_this) {
                return;
            }
            alignas(std::string) std::byte raw[3][sizeof(std::string)];
            auto* fixedPath = ::new (static_cast<void*>(raw[0])) std::string(a_file.a);
            auto* modName = ::new (static_cast<void*>(raw[1])) std::string(a_file.b);
            auto* fileName = ::new (static_cast<void*>(raw[2])) std::string(a_file.c);
            if (fixedPath->capacity() > 15 || modName->capacity() > 15 || fileName->capacity() > 15) {
                std::destroy_at(fixedPath);  // not inline (another STL?) - never handed to skee
                std::destroy_at(modName);
                std::destroy_at(fileName);
                logger::warn("RealMenu: morph list {} not read - its path strings are not inline", a_file.data);
                return;
            }
            g_readMorphs(a_this, fixedPath, modName, fileName);  // skee destroys all three (inline text - nothing freed)
        }

        // skee's ReadMorphs (one call per plugin in LoadMods): our lists first, once.
        void ReadMorphsHook(void* a_this, std::string* a_fixedPath, std::string* a_modName, std::string* a_fileName)
        {
            if (!g_morphInterface && a_this) {
                g_morphInterface = a_this;
                ReadOurList(a_this, kBsaList);
                ReadOurList(a_this, kExprList);
                logger::info("RealMenu: RaceMenu reads our morph lists (Meshes\\ShowRaceMenuNPC\\morphs.ini + expressions.ini)");
            }
            g_readMorphs(a_this, a_fixedPath, a_modName, a_fileName);
        }

        // a_path (relative to Data\Meshes) read fully: header ints, the geometry bytes, the morphs (name, multiplier, data).
        struct TriMorph
        {
            std::string       name;
            float             mult = 0.0f;
            std::vector<char> data;
        };
        struct TriFile
        {
            std::array<std::uint32_t, 14> head{};  // vertex count, tris, quads, ?, ?, uv verts, flags, morphs, mods, mod verts, 4 x ?
            std::vector<char>             geometry;
            std::vector<TriMorph>         morphs;
        };

        // 0.5.62b (crash 2026-12-10 14:38:04, 0xC0000409 stack cookie): NiBinaryStream::read(T*, count) reads count * sizeof(T)
        // bytes - every read here goes through char* with a byte count (uint32 / float pointers read 4x too much).
        std::optional<TriFile> ReadTri(const std::string& a_path)
        {
            GameFile inFile(std::format("Meshes\\{}", a_path));
            auto& in = *inFile;
            char                         magic[8]{};
            TriFile                      tri;
            if (!in.good() || !in.read(magic, 8) || std::memcmp(magic, "FRTRI003", 8) != 0 || !in.read(reinterpret_cast<char*>(tri.head.data()), sizeof(tri.head))) {
                return std::nullopt;
            }
            const auto n = tri.head[0], tris = tri.head[1], quads = tri.head[2], uv = tri.head[5], morphs = tri.head[7];
            if (quads != 0 || n == 0 || morphs > 512) {
                return std::nullopt;  // skee's reader assumes no quads too
            }
            tri.geometry.resize(static_cast<std::size_t>(n) * 12 + static_cast<std::size_t>(tris) * 12 * 2 + static_cast<std::size_t>(uv) * 8);
            if (!tri.geometry.empty() && !in.read(tri.geometry.data(), static_cast<std::uint32_t>(tri.geometry.size()))) {
                return std::nullopt;
            }
            for (std::uint32_t i = 0; i < morphs; ++i) {
                std::uint32_t len = 0;
                TriMorph      m;
                if (!in.read(reinterpret_cast<char*>(&len), 4) || len == 0 || len > 256) {
                    return std::nullopt;
                }
                std::string name(len, '\0');
                if (!in.read(name.data(), len) || !in.read(reinterpret_cast<char*>(&m.mult), 4)) {
                    return std::nullopt;
                }
                m.name = name.c_str();  // stops at its trailing zero
                m.data.resize(static_cast<std::size_t>(n) * 6);
                if (!in.read(m.data.data(), static_cast<std::uint32_t>(m.data.size()))) {
                    return std::nullopt;
                }
                tri.morphs.push_back(std::move(m));
            }
            return tri;
        }

        // A tri with any EXPR / EXPR1 morph (an expression tri for RaceMenu's Expressions sliders) and its vertex count.
        bool HasExprMorphs(const std::string& a_path, std::uint32_t& a_vertices)
        {
            const auto tri = ReadTri(a_path);
            if (!tri) {
                return false;
            }
            a_vertices = tri->head[0];
            return std::ranges::any_of(tri->morphs, [](const TriMorph& a_m) { return _strnicmp(a_m.name.c_str(), "EXPR", 4) == 0; });
        }

        // a_tri with every morph renamed a_prefix + name (no modifiers), into a_out. False if it can't be written.
        bool WriteExprTri(const TriFile& a_tri, const char* a_prefix, const std::filesystem::path& a_out)
        {
            std::error_code ec;
            std::filesystem::create_directories(a_out.parent_path(), ec);
            std::ofstream out(a_out, std::ios::binary | std::ios::trunc);
            if (!out) {
                return false;
            }
            auto head = a_tri.head;
            head[8] = 0;  // no modifiers
            head[9] = 0;
            out.write("FRTRI003", 8);
            out.write(reinterpret_cast<const char*>(head.data()), sizeof(head));
            out.write(a_tri.geometry.data(), static_cast<std::streamsize>(a_tri.geometry.size()));
            for (const auto& m : a_tri.morphs) {
                const std::string name = std::string(a_prefix) + m.name;
                const auto        len = static_cast<std::uint32_t>(name.size() + 1);
                out.write(reinterpret_cast<const char*>(&len), 4);
                out.write(name.c_str(), len);
                out.write(reinterpret_cast<const char*>(&m.mult), 4);
                out.write(m.data.data(), static_cast<std::streamsize>(m.data.size()));
            }
            return static_cast<bool>(out);
        }

        // Main thread, kDataLoaded (end of FillMissingMorphs). The work itself (AddReplacerExpressions catches any error).
        void AddReplacerExpressionsImpl()
        {
            const auto start = std::chrono::steady_clock::now();
            const std::filesystem::path root("Data/meshes/actors/character/facegenmorphs");
            // chargen path (lower case) -> the vertex counts of the expression tris morph lists give it (our expressions left out)
            std::unordered_map<std::string, std::set<std::uint32_t>> covered;
            std::unordered_map<std::string, std::vector<std::string>> listed;  // 0.5.87: chargen path (lower) -> its list entries (mods' + BSA lists)
            std::error_code                                            ec;
            // 0.5.81: one morph list file read for 'extension' lines (a mod's own FaceGenMorphs\<plugin>\morphs.ini, or our BSA lists)
            auto scanList = [&](const std::filesystem::path& a_ini) {
                std::ifstream in(a_ini);
                std::string   line;
                bool          first = true;
                while (std::getline(in, line)) {
                    if (std::exchange(first, false) && (line.starts_with(kExprMark) || line.starts_with(kExprMarkOld) || line.starts_with(kBsaCopyMark))) {
                        return;  // an old file of ours (deleted at plugin load; left only if that failed)
                    }
                    const auto low = Lower(line);
                    const auto eq = low.find('=');
                    if (low.rfind("extension", 0) != 0 || eq == std::string::npos) {
                        continue;
                    }
                    std::vector<std::string> items;
                    std::stringstream        ss(line.substr(eq + 1));
                    for (std::string item; std::getline(ss, item, ',');) {
                        item.erase(0, item.find_first_not_of(" \t"));
                        item.erase(item.find_last_not_of(" \t\r") + 1);
                        if (!item.empty()) {
                            items.push_back(item);
                        }
                    }
                    if (items.size() < 2) {
                        continue;
                    }
                    auto& list = listed[Lower(items[0])];  // 0.5.87: every list entry, for same-mesh paths below
                    for (std::size_t i = 1; i < items.size(); ++i) {
                        if (std::ranges::none_of(list, [&](const std::string& a_e) { return _stricmp(a_e.c_str(), items[i].c_str()) == 0; })) {
                            list.push_back(items[i]);
                        }
                    }
                    auto& counts = covered[Lower(items[0])];
                    for (std::size_t i = 1; i < items.size(); ++i) {
                        std::uint32_t n = 0;
                        if (HasExprMorphs("actors\\character\\FaceGenMorphs\\morphs\\" + items[i], n)) {
                            counts.insert(n);
                        }
                    }
                }
            };
            if (std::filesystem::is_directory(root, ec)) {
                for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
                    try {  // 0.5.62b: each folder in its own try
                        std::error_code fec;
                        if (const auto ini = it->path() / "morphs.ini"; it->is_directory(fec) && std::filesystem::exists(ini, fec)) {
                            scanList(ini);
                        }
                    } catch (const std::exception& e) {
                        logger::warn("RealMenu: Expressions for replacer heads - a FaceGenMorphs folder skipped ({})", e.what());
                    }
                }
            }
            scanList(kBsaList.data);  // 0.5.81: plugins' BSA-only lists (CopyBsaMorphInis)
            // 0.5.87 (user videos 2026-12-11 06-57-19 / 06-59-08, Chooey's Eudora: RaceMenu's extra sliders barely move its face):
            // its face part's chargen tri 'CCAssets\Head\FemaleHeadCharGen.tri' (3832, HPH mesh) has no list - every add-on
            // (HPH, ECE, RaceMenu, COtR, LDD) lists 'KL\High Poly Head\FemaleHeadCharGen.tri'. A face / eyes / brows chargen path
            // with no list gets the list of a listed path of the same part type whose tri has the same mesh (vertex count and
            // reference vertices close, mean < 1.5 like 0.5.64 - another vertex order would tear it). Lines go in expressions.ini.
            std::vector<std::string> sameMeshLines;
            int                      sameMesh = 0;
            {
                using HT = RE::BGSHeadPart::HeadPartType;
                using HM = RE::BGSHeadPart::MorphIndices;
                struct PathInfo
                {
                    std::string path;
                    HT          type;
                };
                std::map<std::string, PathInfo> paths;  // chargen path (lower) -> as written + part type
                for (auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                    const auto type = part ? part->type.get() : HT::kMisc;
                    const char* chargen = part ? part->morphs[HM::kChargenMorph].GetModel() : nullptr;
                    if (part && chargen && *chargen && (type == HT::kFace || type == HT::kEyes || type == HT::kEyebrows)) {
                        paths.emplace(Lower(chargen), PathInfo{ chargen, type });
                    }
                }
                std::unordered_map<std::string, std::uint32_t>      counts;  // tri vertex count (0 = unreadable)
                std::unordered_map<std::string, std::vector<float>> refs;    // tri reference vertices
                auto vertexCount = [&](const std::string& a_key, const std::string& a_path) {
                    if (auto it = counts.find(a_key); it != counts.end()) {
                        return it->second;
                    }
                    std::uint32_t                count = 0;
                    GameFile inFile(std::format("Meshes\\{}", a_path));
                    auto& in = *inFile;
                    char                         head[12]{};
                    if (in.good() && in.read(head, 12) && std::memcmp(head, "FRTRI003", 8) == 0) {
                        std::memcpy(&count, head + 8, 4);
                    }
                    counts.emplace(a_key, count);
                    return count;
                };
                auto refVerts = [&](const std::string& a_key, const std::string& a_path) -> const std::vector<float>& {
                    if (auto it = refs.find(a_key); it != refs.end()) {
                        return it->second;
                    }
                    std::vector<float> v;
                    if (auto tri = ReadTri(a_path)) {
                        v.resize(static_cast<std::size_t>(tri->head[0]) * 3);
                        std::memcpy(v.data(), tri->geometry.data(), v.size() * sizeof(float));
                    }
                    return refs.emplace(a_key, std::move(v)).first->second;
                };
                for (const auto& [key, info] : paths) {
                    if (listed.contains(key)) {
                        continue;  // it has a list of its own
                    }
                    const auto n = vertexCount(key, info.path);
                    if (n == 0) {
                        continue;
                    }
                    const std::string* best = nullptr;
                    double             bestMean = 1.5;
                    for (const auto& [other, otherInfo] : paths) {
                        const auto l = listed.find(other);
                        if (other == key || otherInfo.type != info.type || l == listed.end() || l->second.empty() || vertexCount(other, otherInfo.path) != n) {
                            continue;
                        }
                        const auto& mine = refVerts(key, info.path);
                        const auto& theirs = refVerts(other, otherInfo.path);
                        if (mine.empty() || mine.size() != theirs.size()) {
                            continue;
                        }
                        double sum = 0.0;
                        for (std::size_t i = 0; i + 2 < mine.size(); i += 3) {
                            const double dx = mine[i] - theirs[i], dy = mine[i + 1] - theirs[i + 1], dz = mine[i + 2] - theirs[i + 2];
                            sum += std::sqrt(dx * dx + dy * dy + dz * dz);
                        }
                        const double mean = sum / static_cast<double>(n);
                        if (mean < bestMean) {
                            bestMean = mean;
                            best = &other;
                        }
                    }
                    if (!best) {
                        continue;
                    }
                    const auto& entries = listed.at(*best);
                    std::string line;
                    for (const auto& e : entries) {  // skee reads at most 1023 chars a line - several lines of one path add up
                        if (!line.empty() && line.size() + e.size() + 2 > 900) {
                            sameMeshLines.push_back(std::move(line));
                            line.clear();
                        }
                        line += (line.empty() ? "extension = " + info.path : std::string()) + ", " + e;
                    }
                    if (!line.empty()) {
                        sameMeshLines.push_back(std::move(line));
                    }
                    auto& got = covered[key];  // its new list may hold expression tris - no copy of ours then
                    for (const auto& e : entries) {
                        std::uint32_t c = 0;
                        if (HasExprMorphs("actors\\character\\FaceGenMorphs\\morphs\\" + e, c)) {
                            got.insert(c);
                        }
                    }
                    ++sameMesh;
                    logger::info("RealMenu: RaceMenu sliders for '{}' ({} vertices) - no morph list names it; '{}' has the same mesh (mean {:.2f}): "
                                 "its {} list entries used",
                        info.path, n, paths.at(*best).path, bestMean, entries.size());
                }
            }
            // 0.5.64 (user screenshot 2026-12-10: Delphine's face TORN after Done with Expressions): NYRFemaleHead and
            // OCR_npcasset_head_nordrace both name the vanilla chargen path with 3832 vertices; 0.5.62-0.5.63 made ONE tri for
            // that path from the first part (OCR's) - its vertices are in another order, so its moves tore Nyrified's head (skee
            // applies a tri to every head of that path and vertex count). Now every part of a path + vertex count is collected,
            // and a tri is made only when all their expression tris have the same mesh (reference vertices close).
            struct Cand
            {
                RE::BGSHeadPart*    part = nullptr;
                std::string         expr, chargen, folder, name;
                bool                female = false;
                std::vector<float>  verts;  // the expression tri's reference vertices
            };
            std::map<std::string, std::vector<Cand>> groups;   // chargen path + vertex count -> its parts
            std::map<std::string, TriFile>           firstTri;  // group -> the first part's tri
            int                                      made = 0, mixed = 0;
            using M = RE::BGSHeadPart::MorphIndices;
            using T = RE::BGSHeadPart::HeadPartType;
            for (auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                const auto type = part ? part->type.get() : T::kMisc;
                if (!part || (type != T::kFace && type != T::kEyes && type != T::kEyebrows)) {
                    continue;
                }
                const char* expr = part->morphs[M::kDefaultMorph].GetModel();
                const char* chargen = part->morphs[M::kChargenMorph].GetModel();
                auto        file = part->GetFile(0);
                if (!expr || !*expr || !chargen || !*chargen || !file) {
                    continue;
                }
                auto tri = ReadTri(expr);
                if (!tri || tri->morphs.empty()) {
                    continue;
                }
                const auto n = tri->head[0];
                const auto key = Lower(chargen);
                if (auto it = covered.find(key); it != covered.end() && it->second.contains(n)) {
                    continue;  // RaceMenu add-ons cover it already
                }
                Cand c;
                c.part = part;
                c.expr = expr;
                c.chargen = chargen;
                c.folder = file->GetFilename();
                c.female = part->flags.all(RE::BGSHeadPart::Flag::kFemale);
                const char* edid = part->GetFormEditorID();
                for (const char ch : std::string(edid ? edid : "")) {
                    c.name += std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' ? ch : '_';
                }
                if (c.name.empty()) {
                    c.name = std::format("{:08X}", part->GetFormID());
                }
                c.verts.resize(static_cast<std::size_t>(n) * 3);
                std::memcpy(c.verts.data(), tri->geometry.data(), c.verts.size() * sizeof(float));
                const auto gkey = key + "|" + std::to_string(n);
                if (!firstTri.contains(gkey)) {
                    firstTri.emplace(gkey, std::move(*tri));
                }
                groups[gkey].push_back(std::move(c));
            }
            // 0.5.81: our lines (chargen path + our tri), all in one file of ours
            std::vector<std::string> lines;
            // 0.5.82: the tris those lines name (as written - lower case, '\\'), for the clean-up below
            std::set<std::wstring> usedTris;
            auto triKey = [](const std::filesystem::path& a_tri) {
                auto key = a_tri.lexically_normal().native();
                std::ranges::transform(key, key.begin(), [](wchar_t a_c) { return static_cast<wchar_t>(std::towlower(a_c)); });
                return key;
            };
            for (const auto& [gkey, cands] : groups) {
                const auto& first = cands.front();
                std::string other;
                for (const auto& c : cands) {
                    if (_stricmp(c.expr.c_str(), first.expr.c_str()) == 0) {
                        continue;
                    }
                    double sum = 0.0;
                    for (std::size_t i = 0; i + 2 < c.verts.size(); i += 3) {
                        const double dx = c.verts[i] - first.verts[i], dy = c.verts[i + 1] - first.verts[i + 1], dz = c.verts[i + 2] - first.verts[i + 2];
                        sum += std::sqrt(dx * dx + dy * dy + dz * dz);
                    }
                    const double mean = sum / std::max<std::size_t>(1, c.verts.size() / 3);
                    if (mean > 1.5) {  // another mesh (vertex order) - its moves would tear this one
                        other = std::format("{} ({:.1f} units apart on average)", c.name, mean);
                        break;
                    }
                }
                if (!other.empty()) {
                    ++mixed;
                    logger::info("RealMenu: Expressions for replacer heads - '{}' ({} vertices) is used by heads of different meshes ({} vs {}) - no "
                                 "expression tri for it (it would tear one of them)",
                        first.chargen, first.verts.size() / 3, first.name, other);
                    continue;
                }
                const auto n = static_cast<std::uint32_t>(first.verts.size() / 3);
                const auto rel = std::format("ShowRaceMenuNPC\\{}\\{}_{}.tri", first.folder, first.name, n);
                const auto triPath = root / "morphs" / std::filesystem::path(std::u8string(rel.begin(), rel.end()));
                if (!WriteExprTri(firstTri.at(gkey), first.female ? "EXPR_" : "EXPR1_", triPath)) {
                    continue;
                }
                lines.push_back(std::format("extension = {}, {}", first.chargen, rel));
                usedTris.insert(triKey(triPath));
                ++made;
                logger::info("RealMenu: head part {} [{:08X}] (+{} more on its path) - no expression tri of its {} vertices for '{}': its own '{}' "
                             "renamed {}* for RaceMenu's Expressions",
                    first.name, first.part->GetFormID(), cands.size() - 1, n, first.chargen, first.expr, first.female ? "EXPR_" : "EXPR1_");
            }
            std::string text = std::string(kExprMark) + "\n";
            if (!sameMeshLines.empty()) {  // 0.5.87
                text += "# same-mesh lists: chargen paths no list names get the list of a path with the same mesh\n";
                for (const auto& l : sameMeshLines) {
                    text += l + "\n";
                }
                text += "# expressions for replacer heads\n";
            }
            for (const auto& l : lines) {
                text += l + "\n";
            }
            std::string was;
            {
                std::ifstream old(kExprList.data);
                was.assign(std::istreambuf_iterator<char>(old), std::istreambuf_iterator<char>());
            }
            bool changed = false;
            if (was != text) {
                std::filesystem::create_directories(std::filesystem::path(kExprList.data).parent_path(), ec);
                std::ofstream out(kExprList.data, std::ios::trunc);
                out << text;
                changed = static_cast<bool>(out);
            }
            // 0.5.81: skee read the file before this (its kDataLoaded ran first) - it reads the new one now; a slider loads
            // its tri when used, so lines added after LoadMods work (re-notes)
            const bool readNow = changed && g_morphInterface;
            if (readNow) {
                ReadOurList(g_morphInterface, kExprList);
            }
            // 0.5.82 (user 2026-12-11: 27 of 55 tris in our folder named by nothing - left from earlier starts): a tri in
            // FaceGenMorphs\morphs\ShowRaceMenuNPC\ that expressions.ini does not name is deleted (RaceMenu loads only named
            // ones). Only when expressions.ini on disk is this start's list. Empty folders: RemoveEmptyMorphFolders, next step.
            int unused = 0;
            if (changed || was == text) {
                const auto ours = root / "morphs" / "ShowRaceMenuNPC";
                std::vector<std::filesystem::path> stale;
                if (std::filesystem::is_directory(ours, ec)) {
                    for (auto it = std::filesystem::recursive_directory_iterator(ours, ec); !ec && it != std::filesystem::recursive_directory_iterator();
                         it.increment(ec)) {
                        std::error_code fec;
                        if (it->is_regular_file(fec) && _wcsicmp(it->path().extension().c_str(), L".tri") == 0 && !usedTris.contains(triKey(it->path()))) {
                            stale.push_back(it->path());
                        }
                    }
                }
                for (const auto& tri : stale) {
                    std::error_code rec;
                    if (std::filesystem::remove(tri, rec)) {
                        ++unused;
                    }
                }
            }
            logger::info("RealMenu: Expressions for replacer heads - {} expression tri(s) made{}{}{}, {} ({:.0f} ms)", made,
                sameMesh ? std::format(", {} chargen path(s) given a same-mesh list", sameMesh) : std::string(),
                mixed ? std::format(", {} path(s) left out (heads of different meshes share them)", mixed) : std::string(),
                unused ? std::format(", {} unused tri(s) of earlier starts deleted", unused) : std::string(),
                !changed       ? "expressions.ini unchanged" :
                readNow        ? "expressions.ini written - RaceMenu read it again now" :
                g_readMorphs   ? "expressions.ini written - RaceMenu reads it with its lists" :
                                 "expressions.ini written - NOT read (the RaceMenu hook is off)",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        }

        // 0.5.78: one LZ4 block (BSA v105 file data is an LZ4 frame of these) appended to a_out. False = broken data.
        bool Lz4Block(const std::uint8_t* a_src, std::size_t a_n, std::string& a_out)
        {
            std::size_t i = 0;
            while (i < a_n) {
                const std::uint8_t token = a_src[i++];
                std::size_t        len = token >> 4;
                if (len == 15) {
                    for (std::uint8_t b = 255; b == 255;) {
                        if (i >= a_n) {
                            return false;
                        }
                        b = a_src[i++];
                        len += b;
                    }
                }
                if (len > a_n - i) {
                    return false;
                }
                a_out.append(reinterpret_cast<const char*>(a_src + i), len);
                i += len;
                if (i >= a_n) {
                    break;  // the last sequence has no match part
                }
                if (a_n - i < 2) {
                    return false;
                }
                const std::size_t off = a_src[i] | (static_cast<std::size_t>(a_src[i + 1]) << 8);
                i += 2;
                std::size_t match = token & 15;
                if (match == 15) {
                    for (std::uint8_t b = 255; b == 255;) {
                        if (i >= a_n) {
                            return false;
                        }
                        b = a_src[i++];
                        match += b;
                    }
                }
                match += 4;
                if (off == 0 || off > a_out.size() || a_out.size() + match > (64u << 20)) {
                    return false;
                }
                const std::size_t from = a_out.size() - off;
                for (std::size_t k = 0; k < match; ++k) {
                    a_out.push_back(a_out[from + k]);  // byte by byte: a match may overlap what it writes
                }
            }
            return true;
        }

        // 0.5.78: an LZ4 frame (magic 184D2204) -> a_out. False = not a frame / broken.
        bool Lz4Frame(const std::string& a_in, std::string& a_out)
        {
            const auto*       d = reinterpret_cast<const std::uint8_t*>(a_in.data());
            const std::size_t n = a_in.size();
            if (n < 7 || d[0] != 0x04 || d[1] != 0x22 || d[2] != 0x4D || d[3] != 0x18) {
                return false;
            }
            const std::uint8_t flg = d[4];
            std::size_t        i = 6 + ((flg & 0x08) ? 8 : 0) + ((flg & 0x01) ? 4 : 0) + 1;  // FLG BD [content size] [dict id] HC
            while (i + 4 <= n) {
                std::uint32_t bs = 0;
                std::memcpy(&bs, d + i, 4);
                i += 4;
                if (bs == 0) {
                    return true;  // end mark
                }
                const std::size_t size = bs & 0x7FFFFFFF;
                if (size > n - i) {
                    return false;
                }
                if (bs & 0x80000000) {
                    a_out.append(reinterpret_cast<const char*>(d + i), size);  // stored block
                } else if (!Lz4Block(d + i, size, a_out)) {
                    return false;
                }
                i += size + ((flg & 0x10) ? 4 : 0);  // block checksum
            }
            return false;
        }

        // 0.5.78: a morphs.ini found in a BSA
        struct BsaIni
        {
            std::string folder;  // plugin folder as the BSA names it (lower case)
            std::string bsa;     // BSA file name (log)
            std::string text;    // its lines, '\n' line ends, no BOM
        };

        // 0.5.78: every Data\*.bsa (SSE v105) read with our own reader - not the game's file system, which is not up yet at
        // plugin load. Returns lower-case plugin folder -> Meshes\actors\character\FaceGenMorphs\<plugin>\morphs.ini in it
        // (the first BSA in name order wins if two have one).
        std::map<std::string, BsaIni> ReadBsaMorphInis(int& a_bsas, int& a_otherVersion, int& a_broken)
        {
            constexpr std::string_view    kPrefix = "meshes\\actors\\character\\facegenmorphs\\";
            std::map<std::string, BsaIni> found;
            std::vector<std::filesystem::path> files;
            std::error_code               ec;
            for (std::filesystem::directory_iterator it("Data", ec), end; !ec && it != end; it.increment(ec)) {
                if (it->is_regular_file(ec) && _wcsicmp(it->path().extension().c_str(), L".bsa") == 0) {
                    files.push_back(it->path());
                }
            }
            std::ranges::sort(files);
            for (const auto& path : files) {
                const auto u8name = path.filename().u8string();  // UTF-8: a name the code page can't hold must not throw
                const std::string bsaName(u8name.begin(), u8name.end());
                std::ifstream f(path, std::ios::binary);
                char          h[36];
                if (!f.read(h, sizeof(h)) || std::memcmp(h, "BSA\0", 4) != 0) {
                    continue;
                }
                std::uint32_t v[8];  // version, folder offset, archive flags, folders, files, folder names, file names, file flags
                std::memcpy(v, h + 4, sizeof(v));
                const auto [ver, offset, aflags, folderCount, fileCount, folderNames, fileNames, fflags] =
                    std::tuple{ v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7] };
                (void)fflags;
                if (ver != 105) {
                    ++a_otherVersion;  // 103 / 104 = Oldrim archives (the game does not read them right either)
                    continue;
                }
                // 0.5.79: the file type flags are not checked - RaceMenu.bsa has junk there (F7F0FF04, no 'meshes' bit) and was
                // skipped, so its RaceMenu.esp copy was deleted as stale (log 04:50 '1 old copies deleted')
                if (!(aflags & 1) || !(aflags & 2)) {
                    ++a_broken;  // no folder / file names stored - can't be searched
                    continue;
                }
                ++a_bsas;
                // folder names: the header's total leaves out each name's length byte (+1 per folder)
                const std::uint64_t size = static_cast<std::uint64_t>(folderCount) * 25 + folderNames + static_cast<std::uint64_t>(fileCount) * 16;
                if (size > (256ull << 20)) {
                    ++a_broken;
                    continue;
                }
                std::string block(static_cast<std::size_t>(size), '\0');
                f.seekg(offset);
                if (!f.read(block.data(), static_cast<std::streamsize>(size))) {
                    ++a_broken;
                    continue;
                }
                // folder records (hash, count, pad, offset) -> then per folder: name (length byte incl. 0, chars) + file records
                struct Want
                {
                    std::string                                  folder;
                    std::uint32_t                                firstFile;
                    std::vector<std::pair<std::uint32_t, std::uint32_t>> recs;  // size, offset
                };
                std::vector<Want> wants;
                std::size_t       p = static_cast<std::size_t>(folderCount) * 24;
                std::uint32_t     fileIndex = 0;
                bool              bad = false;
                for (std::uint32_t k = 0; k < folderCount && !bad; ++k) {
                    std::uint32_t count = 0;
                    std::memcpy(&count, block.data() + static_cast<std::size_t>(k) * 24 + 8, 4);
                    if (p >= block.size()) {
                        bad = true;
                        break;
                    }
                    const std::size_t len = static_cast<std::uint8_t>(block[p++]);
                    if (len > block.size() - p || static_cast<std::uint64_t>(count) * 16 > block.size() - p - len) {
                        bad = true;
                        break;
                    }
                    std::string name(block.data() + p, len ? len - 1 : 0);
                    p += len;
                    const std::string low = Lower(name);
                    if (low.starts_with(kPrefix) && low.size() > kPrefix.size() && low.find('\\', kPrefix.size()) == std::string::npos &&
                        low.substr(kPrefix.size()) != "morphs") {
                        Want w{ low.substr(kPrefix.size()), fileIndex, {} };
                        for (std::uint32_t r = 0; r < count; ++r) {
                            std::uint32_t rs = 0, ro = 0;
                            std::memcpy(&rs, block.data() + p + r * 16 + 8, 4);
                            std::memcpy(&ro, block.data() + p + r * 16 + 12, 4);
                            w.recs.emplace_back(rs, ro);
                        }
                        wants.push_back(std::move(w));
                    }
                    p += static_cast<std::size_t>(count) * 16;
                    fileIndex += count;
                }
                if (bad) {
                    ++a_broken;
                    continue;
                }
                if (wants.empty()) {
                    continue;
                }
                std::string names(fileNames, '\0');  // file names block follows the folder block
                if (!f.read(names.data(), fileNames)) {
                    ++a_broken;
                    continue;
                }
                std::vector<std::string_view> nameList;
                for (std::size_t s = 0; s < names.size();) {
                    const auto e = names.find('\0', s);
                    nameList.emplace_back(names.data() + s, (e == std::string::npos ? names.size() : e) - s);
                    if (e == std::string::npos) {
                        break;
                    }
                    s = e + 1;
                }
                for (const auto& w : wants) {
                    if (found.contains(w.folder)) {
                        continue;
                    }
                    for (std::uint32_t r = 0; r < w.recs.size(); ++r) {
                        const auto idx = w.firstFile + r;
                        if (idx >= nameList.size() || nameList[idx].size() != 10 || _strnicmp(nameList[idx].data(), "morphs.ini", 10) != 0) {
                            continue;
                        }
                        auto [rawSize, dataOffset] = w.recs[r];
                        const bool compressed = ((aflags & 4) != 0) != ((rawSize & 0x40000000) != 0);
                        rawSize &= 0x3FFFFFFF;
                        if (rawSize > (16u << 20)) {
                            ++a_broken;
                                    break;
                        }
                        std::string data(rawSize, '\0');
                        f.clear();
                        f.seekg(dataOffset);
                        if (!f.read(data.data(), rawSize)) {
                            ++a_broken;
                                    break;
                        }
                        if (aflags & 0x100) {  // file data starts with its full path (length byte + chars)
                            const std::size_t skip = data.empty() ? 0 : 1 + static_cast<std::uint8_t>(data[0]);
                            data.erase(0, std::min(skip, data.size()));
                        }
                        std::string text;
                        if (compressed) {
                            if (data.size() < 4 || !Lz4Frame(data.substr(4), text)) {  // u32 original size, then the frame
                                ++a_broken;
                                            break;
                            }
                        } else {
                            text = std::move(data);
                        }
                        if (text.starts_with("\xEF\xBB\xBF")) {
                            text.erase(0, 3);
                        }
                        std::erase(text, '\r');
                        if (!text.empty() && text.back() != '\n') {
                            text += '\n';
                        }
                        if (!text.empty()) {
                            found[w.folder] = BsaIni{ w.folder, bsaName, std::move(text) };
                        }
                        break;
                    }
                }
            }
            return found;
        }

        // 0.5.62b: never lets an error out (an uncaught one at kDataLoaded ends the game, 0xC0000409).
        void AddReplacerExpressions()
        {
            try {
                AddReplacerExpressionsImpl();
            } catch (const std::exception& e) {
                logger::error("RealMenu: Expressions for replacer heads stopped - {}", e.what());
            } catch (...) {
                logger::error("RealMenu: Expressions for replacer heads stopped - unknown error");
            }
        }

        // 0.5.77 (user 2026-12-11: empty folders left in Overwrite): CopyBsaMorphInis deletes our old morphs.ini but kept its
        // folder. After the morph list work: empty plugin folders in FaceGenMorphs and empty folders in our tri folder
        // (FaceGenMorphs\morphs\ShowRaceMenuNPC) are deleted, deepest first. An empty folder does nothing for skee.
        void RemoveEmptyMorphFolders()
        {
            const std::filesystem::path root("Data/meshes/actors/character/facegenmorphs");
            std::error_code             ec;
            if (!std::filesystem::is_directory(root, ec)) {
                return;
            }
            std::vector<std::filesystem::path> dirs;
            for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
                if (it->is_directory(ec)) {
                    dirs.push_back(it->path());  // plugin folders (and 'morphs')
                }
            }
            const auto ours = root / "morphs" / "ShowRaceMenuNPC";
            if (std::filesystem::is_directory(ours, ec)) {
                for (auto it = std::filesystem::recursive_directory_iterator(ours, ec); !ec && it != std::filesystem::recursive_directory_iterator();
                     it.increment(ec)) {
                    if (it->is_directory(ec)) {
                        dirs.push_back(it->path());
                    }
                }
                dirs.push_back(ours);
            }
            std::ranges::sort(dirs, [](const auto& a, const auto& b) { return a.native().size() > b.native().size(); });  // deepest first
            int removed = 0;
            for (const auto& dir : dirs) {
                std::error_code dec;
                if (std::filesystem::is_empty(dir, dec) && !dec && std::filesystem::remove(dir, dec)) {
                    ++removed;
                }
            }
            if (removed) {
                logger::info("RealMenu: {} empty morph folder(s) deleted", removed);
            }
        }
    }

    // 0.5.78 (user 2026-12-11: one start, not three): plugin load (SKSEPluginLoad) - the game's file system is not up yet,
    // skee reads the morph lists at kDataLoaded (LoadMods). skee gets only LOOSE morphs.ini files in practice, so the lists that
    // are only in a plugin's BSA (High Poly Head, ECE, RaceMenu.esp) are read from the BSAs with our own reader. 0.5.81: written
    // into ONE file of ours, Meshes\ShowRaceMenuNPC\morphs.ini, which skee reads through our ReadMorphs hook; our old files in
    // FaceGenMorphs\<plugin>\ (0.5.62-0.5.80) are deleted (at plugin load a deleted file does not hide a BSA list this start).
    // A plugin with its own loose morphs.ini (a mod's file) is left out - skee reads that one.
    void CopyBsaMorphInis()
    {
        try {
            const auto                  start = std::chrono::steady_clock::now();
            int                         bsas = 0, otherVersion = 0, broken = 0;
            const auto                  found = ReadBsaMorphInis(bsas, otherVersion, broken);
            const std::filesystem::path root("Data/meshes/actors/character/facegenmorphs");
            int                         old = 0, used = 0, mods = 0;
            std::string                 names;
            std::error_code             ec;
            if (std::filesystem::is_directory(root, ec)) {
                for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
                    try {
                        const auto      ini = it->path() / "morphs.ini";
                        std::error_code fec;
                        if (!it->is_directory(fec) || !std::filesystem::exists(ini, fec)) {
                            continue;
                        }
                        std::string first;
                        {
                            std::ifstream in(ini);
                            std::getline(in, first);
                        }
                        if ((first.starts_with(kExprMark) || first.starts_with(kExprMarkOld) || first.starts_with(kBsaCopyMark)) && std::filesystem::remove(ini, fec)) {
                            ++old;
                        }
                    } catch (...) {
                        // a folder name the code page can't hold - left alone
                    }
                }
            }
            std::string text = std::string(kListMark) + "\n";
            for (const auto& [key, ini] : found) {
                const auto loose = root / std::filesystem::path(std::u8string(ini.folder.begin(), ini.folder.end())) / "morphs.ini";
                if (std::filesystem::exists(loose, ec)) {
                    ++mods;  // the mod's own loose list (it wins over the BSA in game too) - skee reads it
                    continue;
                }
                text += std::format("\n# {} ({})\n", ini.folder, ini.bsa) + ini.text;
                ++used;
                names += " " + ini.folder;
            }
            std::string was;
            {
                std::ifstream in(kBsaList.data);
                was.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            bool written = false;
            if (was != text) {
                std::filesystem::create_directories(std::filesystem::path(kBsaList.data).parent_path(), ec);
                std::ofstream out(kBsaList.data, std::ios::trunc);
                out << text;
                written = static_cast<bool>(out);
                if (!written) {
                    logger::warn("RealMenu: could not write {}", kBsaList.data);
                }
            }
            logger::info("RealMenu: BSA-only RaceMenu morph lists (read from {} BSA file(s) at plugin load) - {} in Meshes\\ShowRaceMenuNPC\\morphs.ini{}{} "
                         "({}), {} left out (a mod's own loose morphs.ini), {} old file(s) of ours deleted from FaceGenMorphs{}{} ({:.0f} ms)",
                bsas, used, used ? ":" : "", names, written ? "written" : "unchanged", mods, old,
                otherVersion ? std::format(", {} BSA(s) not SSE v105 skipped", otherVersion) : std::string(),
                broken ? std::format(", {} BSA(s) / lists unreadable", broken) : std::string(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        } catch (const std::exception& e) {
            logger::warn("RealMenu: BSA morph lists not copied - {}", e.what());
        } catch (...) {
            logger::warn("RealMenu: BSA morph lists not copied - unknown error");
        }
    }

    // 0.5.81: kPostLoad (skee64.dll is loaded, its LoadMods runs at kDataLoaded): hooks skee's ReadMorphs so it reads our lists.
    void InstallMorphListHook()
    {
        const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
        if (!module) {
            logger::warn("RealMenu: skee64.dll not loaded - our RaceMenu morph lists are not read");
            return;
        }
        const auto readMorphs = Skee::Get().readMorphs;
        if (!Skee::CodeIs(readMorphs, Skee::Get().readMorphsBytes)) {
            logger::warn("RealMenu: skee64 code differs at +{:X} (not RaceMenu 0.4.20 / 0.4.16?) - our RaceMenu morph lists are not read "
                         "(High Poly Head / ECE extra sliders, Expressions on replacer heads)",
                readMorphs);
            return;
        }
        const auto init = MH_Initialize();  // the other hooks accept MH_ERROR_ALREADY_INITIALIZED
        auto       target = reinterpret_cast<void*>(module + readMorphs);
        if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(target, reinterpret_cast<void*>(&ReadMorphsHook), reinterpret_cast<void**>(&g_readMorphs)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            logger::error("RealMenu: skee ReadMorphs hook FAILED - our RaceMenu morph lists are not read");
            return;
        }
        logger::info("RealMenu: skee ReadMorphs hooked (skee64+{:X}) - RaceMenu reads Meshes\\ShowRaceMenuNPC\\morphs.ini + expressions.ini", readMorphs);
    }

    void FillMissingMorphs()
    {
        auto dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            return;
        }
        const auto                                     start = std::chrono::steady_clock::now();
        std::unordered_map<std::string, std::uint32_t> vertices;  // lower-case path -> its tri's vertex count (0 = missing)
        auto triVertices = [&](const char* a_path) -> std::uint32_t {
            if (!a_path || !*a_path) {
                return 0;
            }
            const auto key = Lower(a_path);
            if (auto it = vertices.find(key); it != vertices.end()) {
                return it->second;
            }
            std::uint32_t               count = 0;
            GameFile inFile(key.starts_with("meshes\\") ? std::string(a_path) : std::format("Meshes\\{}", a_path));
            auto& in = *inFile;
            char                        head[12]{};
            if (in.good() && in.read(head, 12) && std::memcmp(head, "FRTRI", 5) == 0) {
                std::memcpy(&count, head + 8, 4);
            }
            vertices.emplace(key, count);
            return count;
        };
        using M = RE::BGSHeadPart::MorphIndices;
        constexpr M::MorphIndex kSlots[] = { M::kRaceMorph, M::kChargenMorph };
        auto&       parts = dh->GetFormArray<RE::BGSHeadPart>();
        // expression tri (lower case) -> a part's race / chargen tri that is there (the first part found)
        std::unordered_map<std::string, std::array<std::string, M::kTotal>> donors;
        for (auto part : parts) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            if (!expr || !*expr) {
                continue;
            }
            auto& donor = donors[Lower(expr)];
            for (auto slot : kSlots) {
                const char* path = part->morphs[slot].GetModel();
                if (donor[slot].empty() && triVertices(path) > 0) {
                    donor[slot] = path;
                }
            }
        }
        int fixed = 0;
        for (auto part : parts) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            const auto  count = triVertices(expr);
            auto        donor = count ? donors.find(Lower(expr)) : donors.end();
            if (donor == donors.end()) {
                continue;
            }
            for (auto slot : kSlots) {
                const char* path = part->morphs[slot].GetModel();
                const auto& use = donor->second[slot];
                if (!path || !*path || triVertices(path) > 0 || use.empty() || triVertices(use.c_str()) != count) {
                    continue;
                }
                const std::string was = path;
                part->morphs[slot].SetModel(use.c_str());
                ++fixed;
                logger::info("RealMenu: head part {} [{:08X}] - its {} morphs '{}' are not installed - '{}' used ({} vertices, like its expression morphs '{}')",
                    part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", was, use, count, expr);
            }
        }
        // 0.5.38 (user 2026-12-10, Lionheart - SerketHetyt's Mjoll Overhaul: face sliders did nothing): a part that names NO
        // race / face slider tri at all (only its expression tri, 3832 vertices = High Poly Head) gets the one an installed
        // part of the same type and the same vertex count names - the part whose expression tri has the same file name
        // first. Only where such parts name one (vanilla hair / hairlines name none, so they stay as they are).
        auto fileOf = [](const char* a_path) {
            const auto low = Lower(a_path ? a_path : "");
            const auto cut = low.find_last_of("\\/");
            return cut == std::string::npos ? low : low.substr(cut + 1);
        };
        std::map<std::tuple<int, std::uint32_t, int>, std::string>              byMesh;  // (type, vertices, slot) -> tri
        std::map<std::tuple<int, std::uint32_t, int, std::string>, std::string> byName;  // + expression tri file name
        for (auto part : parts) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            const auto  count = triVertices(expr);
            if (!count) {
                continue;
            }
            const int type = static_cast<int>(part->type.get());
            for (auto slot : kSlots) {
                const char* path = part->morphs[slot].GetModel();
                if (path && *path && triVertices(path) == count) {
                    byMesh.emplace(std::tuple{ type, count, static_cast<int>(slot) }, path);
                    byName.emplace(std::tuple{ type, count, static_cast<int>(slot), fileOf(expr) }, path);
                }
            }
        }
        // 0.5.71: a tri's reference vertices, centred (0.5.24-style placement offsets, e.g. 120 z, don't count)
        std::unordered_map<std::string, std::vector<RE::NiPoint3>> refs;
        auto triRef = [&](const std::string& a_path) -> const std::vector<RE::NiPoint3>& {
            const auto key = Lower(a_path);
            if (auto it = refs.find(key); it != refs.end()) {
                return it->second;
            }
            std::vector<RE::NiPoint3> out;
            GameFile inFile(key.starts_with("meshes\\") ? a_path : std::format("Meshes\\{}", a_path));
            auto& in = *inFile;
            char                        head[64]{};
            std::uint32_t               n = 0;
            if (in.good() && in.read(head, 64) && std::memcmp(head, "FRTRI003", 8) == 0) {
                std::memcpy(&n, head + 8, 4);
                if (n > 0 && n < 200000) {
                    out.resize(n);
                    if (!in.read(reinterpret_cast<char*>(out.data()), n * sizeof(RE::NiPoint3))) {
                        out.clear();
                    }
                }
            }
            if (!out.empty()) {
                RE::NiPoint3 mid{};
                for (const auto& v : out) {
                    mid += v;
                }
                mid = mid / static_cast<float>(out.size());
                for (auto& v : out) {
                    v -= mid;
                }
            }
            return refs.emplace(key, std::move(out)).first->second;
        };
        // same vertex order: mean distance of the centred reference vertices <= 1.5 (0.5.64's limit)
        auto sameOrder = [&](const std::string& a_a, const std::string& a_b) {
            const auto& a = triRef(a_a);
            const auto& b = triRef(a_b);
            if (a.empty() || a.size() != b.size()) {
                return false;
            }
            double sum = 0.0;
            for (std::size_t i = 0; i < a.size(); ++i) {
                sum += a[i].GetDistance(b[i]);
            }
            return sum / static_cast<double>(a.size()) <= 1.5;
        };
        int added = 0, refit = 0;
        using T = RE::BGSHeadPart::HeadPartType;
        for (auto part : parts) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            const auto  count = part ? triVertices(expr) : 0;
            // only face / eyes / brows - hair, hairlines and scalps are fitted to vanilla shapes and keep naming none
            const auto partType = part ? part->type.get() : T::kMisc;
            if (!count || (partType != T::kFace && partType != T::kEyes && partType != T::kEyebrows)) {
                continue;
            }
            const int type = static_cast<int>(partType);
            for (auto slot : kSlots) {
                const char* path = part->morphs[slot].GetModel();
                // 0.5.71 (user video 2026-12-11 00-53-05, Nyrified Delphine: face sliders moved only the eyes, the face came apart):
                // NYRFemaleHead (3832 vertices, High Poly Head order) names the VANILLA FemaleHeadCharGen.tri (996) - the game skips
                // a tri of another vertex count, so the head never moved. A named tri with another vertex count than the part's
                // expression tri is replaced like a missing one (same vertex order checked).
                const auto named = path && *path ? triVertices(path) : 0u;
                if (path && *path && (named == 0 || named == count)) {
                    continue;  // named (installed or filled above) - or missing with nothing to fill it
                }
                std::string use;
                if (auto it = byName.find({ type, count, static_cast<int>(slot), fileOf(expr) }); it != byName.end()) {
                    use = it->second;
                } else if (auto it2 = byMesh.find({ type, count, static_cast<int>(slot) }); it2 != byMesh.end()) {
                    use = it2->second;
                }
                if (use.empty()) {
                    continue;
                }
                if (named) {
                    if (!sameOrder(use, expr)) {
                        logger::info("RealMenu: head part {} [{:08X}] - its {} morphs '{}' have {} vertices, its mesh {} - '{}' not used (other vertex order)",
                            part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", path, named, count, use);
                        continue;
                    }
                    const std::string was = path;
                    part->morphs[slot].SetModel(use.c_str());
                    ++refit;
                    logger::info("RealMenu: head part {} [{:08X}] - its {} morphs '{}' have {} vertices, its mesh {} - '{}' used (same vertex order)",
                        part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", was, named, count, use);
                    continue;
                }
                part->morphs[slot].SetModel(use.c_str());
                ++added;
                logger::info("RealMenu: head part {} [{:08X}] names no {} morphs - '{}' used ({} vertices, like its expression morphs '{}')",
                    part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", use, count, expr);
            }
        }
        // (0.5.44's RaceMenu morphs.ini fill was removed in 0.5.54 - made for Redguarddiaspora heads, now not supported)
        logger::info("RealMenu: missing head part morph files - {} filled in, {} added to parts that name none, {} of the wrong "
                     "vertex count replaced, from parts of the same mesh ({} tri files checked, {:.0f} ms)",
            fixed, added, refit, vertices.size(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        AddReplacerExpressions();  // 0.5.62: after the fills (the chargen paths are final now)
        try {
            RemoveEmptyMorphFolders();  // 0.5.77: after both (they may delete or fill folders)
        } catch (...) {
        }
    }

    namespace
    {
        // 0.5.25: the bytes at a 1.6.1170 RVA (mapped to this build) are a_hex (no other mod hooked / another build).
        bool CodeIs(std::uintptr_t a_rva, std::string_view a_hex)
        {
            const auto addr = Addr::Game(a_rva);
            a_hex = Addr::Expect(a_rva, a_hex);  // 0.5.109: the 1.5.97 bytes on SE
            for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
                const auto want = static_cast<std::uint8_t>(std::stoi(std::string(a_hex.substr(i, 2)), nullptr, 16));
                if (reinterpret_cast<const std::uint8_t*>(addr)[i / 2] != want) {
                    return false;
                }
            }
            return true;
        }

        // 0.5.25: one NiStream in a_mem (constructed by the game's own constructor); FreeStream destroys it (vtable [0], no free).
        struct alignas(16) StreamMem
        {
            std::byte mem[0x680];
        };
        RE::NiStream* NewStream(StreamMem& a_mem)
        {
            reinterpret_cast<void (*)(void*)>(Addr::Game(kNiStreamCtor))(a_mem.mem);
            return reinterpret_cast<RE::NiStream*>(a_mem.mem);
        }
        void FreeStream(RE::NiStream* a_stream)
        {
            auto vtbl = *reinterpret_cast<void***>(a_stream);
            reinterpret_cast<void (*)(RE::NiStream*, std::uint32_t)>(vtbl[0])(a_stream, 0);
        }

        // 0.5.25 (user: point 1, parts that exist only in a baked FaceGen head, Chooey's hair): the shape a_shape of the baked
        // FaceGen nif a_faceGen ("Meshes\..." - loose or archive) is saved on its own as a head part nif at a_out: a new root
        // with the shape and its skin bones (taken out of the loaded file, as skee's ExportHead builds its root). Main thread.
        bool ExtractBakedShape(const std::string& a_faceGen, const std::string& a_shape, const std::filesystem::path& a_out)
        {
            GameFile inFile(a_faceGen);
            auto& in = *inFile;
            if (!in.good()) {
                return false;
            }
            StreamMem loadMem;
            auto      load = NewStream(loadMem);
            bool      ok = false;
            if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
                auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get());
                auto found = root ? root->GetObjectByName(RE::BSFixedString(a_shape.c_str())) : nullptr;
                auto geo = found ? found->AsGeometry() : nullptr;
                if (geo) {
                    RE::NiPointer<RE::NiNode>     out(RE::NiNode::Create(4));
                    RE::NiPointer<RE::NiAVObject> keep(geo);
                    out->name = RE::BSFixedString(a_shape.c_str());
                    auto skin = geo->GetGeometryRuntimeData().skinInstance.get();
                    const auto bones = skin && skin->skinData ? skin->skinData->bones : 0u;
                    std::set<RE::NiAVObject*> moved;
                    for (std::uint32_t i = 0; skin && skin->bones && i < bones; ++i) {
                        auto bone = skin->bones[i];
                        if (!bone || !moved.insert(bone).second) {
                            continue;
                        }
                        RE::NiPointer<RE::NiAVObject> hold(bone);
                        if (bone->parent) {
                            bone->parent->DetachChild(bone);
                        }
                        out->AttachChild(bone, true);
                    }
                    if (geo->parent) {
                        geo->parent->DetachChild(geo);
                    }
                    out->AttachChild(geo, true);
                    if (skin) {
                        skin->rootParent = out.get();
                    }
                    std::error_code ec;
                    std::filesystem::create_directories(a_out.parent_path(), ec);
                    StreamMem saveMem;
                    auto      save = NewStream(saveMem);
                    reinterpret_cast<void (*)(RE::NiStream*, RE::NiObject*)>(Addr::Game(kNiStreamInsert))(save, out.get());
                    ok = save->Save3(PathText(a_out).c_str());
                    // 0.5.26 (user crash 2026-12-09 19:52: Serana's head build 15 s later, BSLightingShaderProperty dtor on a
                    // FaceGen material with a null vtable): the loaded file's shaders / materials go into the game's shared
                    // material pool - freeing them here left the pool pointing at freed memory. Everything loaded or built
                    // here is kept for the game run (only in a run that extracts: once per part file).
                    static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;
                    keepAlive.emplace_back(load->topObjects[0]);
                    keepAlive.emplace_back(out.get());
                    FreeStream(save);
                    logger::info("RealMenu: shape '{}' of {} saved on its own as {} ({} bone(s)): {}", a_shape, a_faceGen, PathText(a_out), moved.size(),
                        ok ? "ok" : "FAILED");
                }
            }
            FreeStream(load);
            return ok && std::filesystem::exists(a_out);
        }

        // 0.5.42: the tri shapes under a_obj - how many, and the vertices of the first one.
        void CountShapes(RE::NiAVObject* a_obj, int& a_shapes, std::uint32_t& a_first)
        {
            if (!a_obj) {
                return;
            }
            if (auto tri = netimmerse_cast<RE::BSTriShape*>(a_obj)) {
                if (a_shapes++ == 0) {
                    a_first = tri->GetTrishapeRuntimeData().vertexCount;
                }
                return;
            }
            if (auto node = a_obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    CountShapes(child.get(), a_shapes, a_first);
                }
            }
        }

        // 0.5.42 (user video 2026-12-10 05-40-42, Bagrak: FemaleMouthOrc names the vanilla MouthOrcFemale.nif, 348 vertices, but
        // a COtR tri of 8566): the REAL vertex count of a mesh ("Meshes\..." or relative), read by loading it with the game's
        // NiStream (as ExtractBakedShape; what it loads is kept for the game run, 0.5.26). Main thread; 0 = can't be read.
        std::uint32_t MeshVertices(const std::string& a_path)
        {
            static std::unordered_map<std::string, std::uint32_t> cache;  // lower-case path -> vertices
            if (a_path.empty()) {
                return 0;
            }
            const std::string path = Lower(a_path).starts_with("meshes\\") ? a_path : "Meshes\\" + a_path;
            const auto        key = Lower(path);
            if (auto it = cache.find(key); it != cache.end()) {
                return it->second;
            }
            std::uint32_t count = 0;
            if (CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
                GameFile inFile(path);
                auto& in = *inFile;
                if (in.good()) {
                    StreamMem mem;
                    auto      load = NewStream(mem);
                    if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
                        // 0.5.46 (crash 2026-12-10 06:42:59: a Tullius hairline mesh has several shapes - its first one's 897 vertices
                        // are not its part's): a mesh with more than one shape counts as unknown (0)
                        int           shapes = 0;
                        std::uint32_t first = 0;
                        CountShapes(netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get()), shapes, first);
                        count = shapes == 1 ? first : 0;
                        static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;
                        keepAlive.emplace_back(load->topObjects[0]);
                    }
                    FreeStream(load);
                }
            }
            cache.emplace(key, count);
            return count;
        }
    }

    void FillMissingMeshes()
    {
        auto dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            return;
        }
        // 0.5.34 (user: our folders named ShowRaceMenuNPC, not SRMNPC): the old folders go (extracted parts are made again
        // below in the new one; the face tint copies are temporary)
        for (const char* old : { "Data/meshes/SRMNPC", "Data/Textures/CharGen/Exported/SRMNPC" }) {
            std::error_code ec;
            if (std::filesystem::exists(old, ec)) {
                const auto gone = std::filesystem::remove_all(old, ec);
                logger::info("RealMenu: old folder {} removed ({} file(s) / folder(s){}) - now ShowRaceMenuNPC", old, gone,
                    ec ? ", " + ec.message() : std::string());
            }
        }
        const auto start = std::chrono::steady_clock::now();
        // "Meshes\<path>" as the game opens it (loose file or archive)
        auto meshPath = [](const char* a_path) {
            const std::string path(a_path);
            return Lower(path).starts_with("meshes\\") ? path : std::format("Meshes\\{}", path);
        };
        std::unordered_map<std::string, bool> there;  // lower-case model path -> installed
        auto installed = [&](const char* a_path) {
            const auto key = Lower(a_path);
            if (auto it = there.find(key); it != there.end()) {
                return it->second;
            }
            GameFile inFile(meshPath(a_path));
            auto& in = *inFile;
            const bool                   ok = in.good();
            there.emplace(key, ok);
            return ok;
        };
        std::unordered_map<std::string, std::uint32_t> vertices;  // lower-case tri path -> vertex count (0 = missing)
        auto triVertices = [&](const char* a_path) -> std::uint32_t {
            if (!a_path || !*a_path) {
                return 0;
            }
            const auto key = Lower(a_path);
            if (auto it = vertices.find(key); it != vertices.end()) {
                return it->second;
            }
            std::uint32_t               count = 0;
            GameFile inFile(meshPath(a_path));
            auto& in = *inFile;
            char                        head[12]{};
            if (in.good() && in.read(head, 12) && std::memcmp(head, "FRTRI", 5) == 0) {
                std::memcpy(&count, head + 8, 4);
            }
            vertices.emplace(key, count);
            return count;
        };
        using M = RE::BGSHeadPart::MorphIndices;
        // a part's vertex count from its morph files (expression first; its mesh has the same vertices)
        auto partVertices = [&](RE::BGSHeadPart* a_part) -> std::uint32_t {
            for (auto slot : { M::kDefaultMorph, M::kRaceMorph, M::kChargenMorph }) {
                if (const auto n = triVertices(a_part->morphs[slot].GetModel())) {
                    return n;
                }
            }
            return 0;
        };
        auto fileName = [](const char* a_path) {
            const auto path = Lower(a_path);
            const auto cut = path.find_last_of("\\/");
            return cut == std::string::npos ? path : path.substr(cut + 1);
        };
        auto& parts = dh->GetFormArray<RE::BGSHeadPart>();
        int                      checked = 0, missing = 0, fixed = 0;
        std::vector<std::string> left;  // 0.5.18: one summary line, not a warning each (134 in the user's list: Erin, hair packs)
        std::vector<std::pair<RE::BGSHeadPart*, std::string>> toExtract;  // 0.5.25: no donor - try its NPC's baked FaceGen nif
        for (auto part : parts) {
            const char* model = part ? part->GetModel() : nullptr;
            if (!model || !*model) {
                continue;
            }
            ++checked;
            if (installed(model)) {
                continue;
            }
            ++missing;
            const auto count = partVertices(part);
            if (!count) {
                toExtract.emplace_back(part, std::format("{} ({}, no morph file)", part->GetFormEditorID(), model));
                continue;
            }
            // donor: same type, installed mesh, same vertex count; best: same mesh file name (femalehead.nif -> High Poly
            // Head's femaleHead.nif), same sex flags, same extra-part flag
            const auto       want = fileName(model);
            const bool       female = part->flags.all(RE::BGSHeadPart::Flag::kFemale);
            const bool       male = part->flags.all(RE::BGSHeadPart::Flag::kMale);
            const bool       extra = part->IsExtraPart();
            RE::BGSHeadPart* best = nullptr;
            int              bestScore = -1;
            for (auto other : parts) {
                const char* path = other && other != part ? other->GetModel() : nullptr;
                if (!path || !*path || other->type.get() != part->type.get() || partVertices(other) != count || !installed(path)) {
                    continue;
                }
                // 0.5.42 (Bagrak): the donor's REAL mesh must have that count (its morph files may be for another mesh)
                if (const auto real = MeshVertices(path); real && real != count) {
                    continue;
                }
                int score = fileName(path) == want ? 4 : 0;
                score += other->flags.all(RE::BGSHeadPart::Flag::kFemale) == female && other->flags.all(RE::BGSHeadPart::Flag::kMale) == male ? 2 : 0;
                score += other->IsExtraPart() == extra ? 1 : 0;
                if (score > bestScore) {
                    best = other;
                    bestScore = score;
                }
            }
            if (!best) {
                toExtract.emplace_back(part, std::format("{} ({}, no installed part of its type with {} vertices)", part->GetFormEditorID(), model, count));
                continue;
            }
            const std::string was = model;
            part->SetModel(best->GetModel());
            ++fixed;
            logger::info("RealMenu: head part {} [{:08X}] - its mesh '{}' is not installed - '{}' of {} [{:08X}] used ({} vertices, same "
                         "as its morph files)",
                part->GetFormEditorID(), part->GetFormID(), was, best->GetModel(), best->GetFormEditorID(), best->GetFormID(), count);
        }
        // 0.5.25: a part with no donor is taken out of the baked FaceGen nif of an NPC that uses it (the nif has every head part
        // as its own shape, named after the part) - saved once as Data\meshes\ShowRaceMenuNPC\Extracted\<plugin>\<part>.nif (0.5.34; was SRMNPC)
        int extracted = 0;
        std::vector<std::pair<RE::BGSHeadPart*, std::string>> unresolved;  // 0.5.29: no donor, nothing to extract
        std::set<std::filesystem::path>                       extractedInUse;  // 0.5.37: the files a part points to this run
        const bool streamOk = CodeIs(kNiStreamCtor, kNiStreamCtorBytes) && CodeIs(kNiStreamInsert, kNiStreamInsertBytes);
        if (!toExtract.empty() && streamOk) {
            std::unordered_map<RE::BGSHeadPart*, std::string> source;  // part -> a baked nif that has it
            std::unordered_set<RE::BGSHeadPart*>              want;
            for (const auto& [part, why] : toExtract) {
                want.insert(part);
            }
            for (auto npc : dh->GetFormArray<RE::TESNPC>()) {
                auto file = npc && npc->headParts ? npc->GetFile(0) : nullptr;
                if (!file || source.size() == want.size()) {
                    continue;
                }
                std::string faceGen;
                auto        consider = [&](RE::BGSHeadPart* a_part) {
                    if (!a_part || !want.contains(a_part) || source.contains(a_part)) {
                        return;
                    }
                    if (faceGen.empty()) {
                        faceGen = std::format("Meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(),
                            npc->GetLocalFormID());
                        if (!installed(faceGen.c_str())) {
                            faceGen = "-";
                        }
                    }
                    if (faceGen != "-") {
                        source.emplace(a_part, faceGen);
                    }
                };
                for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
                    if (auto part = npc->headParts[i]) {
                        consider(part);
                        for (auto extra : part->extraParts) {
                            consider(extra);
                        }
                    }
                }
            }
            for (const auto& [part, why] : toExtract) {
                auto it = source.find(part);
                auto file = part->GetFile(0);
                if (it == source.end() || !file) {
                    unresolved.emplace_back(part, why + ", no baked FaceGen nif uses it");
                    continue;
                }
                std::string name;
                for (const char c : std::string(part->GetFormEditorID())) {
                    name += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? c : '_';
                }
                const auto model = std::format("ShowRaceMenuNPC\\Extracted\\{}\\{}.nif", file->GetFilename(), name);  // 0.5.34: was SRMNPC
                const auto out = std::filesystem::path("Data/meshes") / PathOf(std::format("ShowRaceMenuNPC/Extracted/{}/{}.nif", file->GetFilename(), name));
                bool had = std::filesystem::exists(out);
                // 0.5.37 (user: when do the extracted meshes get cleared): a loose source nif newer than the extracted file
                // (its mod updated) -> taken out again. In an archive (BSA) the date can't be read - kept as it is.
                if (had) {
                    std::error_code ec;
                    const auto      src = std::filesystem::path("Data") / PathOf(it->second);
                    const auto      srcTime = std::filesystem::last_write_time(src, ec);
                    std::error_code ec2;
                    const auto      outTime = std::filesystem::last_write_time(out, ec2);
                    if (!ec && !ec2 && srcTime > outTime) {
                        logger::info("RealMenu: {} is newer than {} - its shape is taken out again", it->second, PathText(out));
                        had = false;
                    }
                }
                if (!had && !ExtractBakedShape(it->second, part->GetFormEditorID(), out)) {
                    unresolved.emplace_back(part, why + ", its shape not found / not saved from " + it->second);
                    continue;
                }
                const std::string was = part->GetModel();
                part->SetModel(model.c_str());
                extractedInUse.insert(out.lexically_normal());
                ++extracted;
                logger::info("RealMenu: head part {} [{:08X}] - its mesh '{}' is not installed - its shape from {} used ({}{})", part->GetFormEditorID(),
                    part->GetFormID(), was, it->second, model, had ? ", extracted earlier" : "");
            }
        } else if (!toExtract.empty()) {
            logger::warn("RealMenu: the game's nif stream code is not as expected - parts without a mesh are not taken out of baked FaceGen heads");
            unresolved = toExtract;
        }
        // 0.5.37 (user: clean up at start): extracted files no part points to this run (its mod gone / the mesh now shipped /
        // the part not used by any baked head any more) are deleted; empty folders too. Not when the stream check failed
        // (nothing could be extracted - their parts are left as they were).
        if (streamOk) {
            const std::filesystem::path root("Data/meshes/ShowRaceMenuNPC/Extracted");
            std::error_code             ec;
            int                         removed = 0;
            if (std::filesystem::exists(root, ec)) {
                std::vector<std::filesystem::path> stale;
                for (auto it = std::filesystem::recursive_directory_iterator(root, ec); !ec && it != std::filesystem::recursive_directory_iterator();
                     it.increment(ec)) {
                    if (it->is_regular_file(ec) && !extractedInUse.contains(it->path().lexically_normal())) {
                        stale.push_back(it->path());
                    }
                }
                for (const auto& file : stale) {
                    std::error_code rec;
                    if (std::filesystem::remove(file, rec)) {
                        ++removed;
                        logger::info("RealMenu: extracted {} is no longer needed - deleted", PathText(file));
                    }
                }
                std::vector<std::filesystem::path> dirs;
                for (auto it = std::filesystem::recursive_directory_iterator(root, ec); !ec && it != std::filesystem::recursive_directory_iterator();
                     it.increment(ec)) {
                    if (it->is_directory(ec)) {
                        dirs.push_back(it->path());
                    }
                }
                std::ranges::sort(dirs, [](const auto& a, const auto& b) { return PathText(a).size() > PathText(b).size(); });  // deepest first
                for (const auto& dir : dirs) {
                    std::error_code dec;
                    if (std::filesystem::is_empty(dir, dec) && !dec) {
                        std::filesystem::remove(dir, dec);
                    }
                }
                if (removed) {
                    logger::info("RealMenu: {} extracted mesh file(s) no longer needed - deleted", removed);
                }
            }
        }
        // 0.5.29 (user: point 2 - 'it should at least find some head close to its vertex count'): last resort for a face,
        // eyes or brows part (a hair / beard / accessory from another mesh would look wrong, those stay as they are): the
        // installed part of its type with the closest vertex count (same sex flags + file name break ties), and that part's
        // morph files too - a .tri only fits the mesh it was made for, so the sliders work on the borrowed mesh instead of
        // breaking it. The face then shows; its exact shape is the borrowed part's.
        int closest = 0;
        for (const auto& [part, why] : unresolved) {
            const auto type = part->type.get();
            if (type != RE::BGSHeadPart::HeadPartType::kFace && type != RE::BGSHeadPart::HeadPartType::kEyes &&
                type != RE::BGSHeadPart::HeadPartType::kEyebrows) {
                left.push_back(why);
                continue;
            }
            const auto       count = partVertices(part);
            if (!count) {
                left.push_back(why);  // no morph file = vertex count unknown: "closest" would be a random pick (Erin's runtime brows)
                continue;
            }
            const auto       want = fileName(part->GetModel());
            const bool       female = part->flags.all(RE::BGSHeadPart::Flag::kFemale);
            const bool       male = part->flags.all(RE::BGSHeadPart::Flag::kMale);
            RE::BGSHeadPart* best = nullptr;
            std::int64_t     bestDiff = 0;
            int              bestScore = -1;
            std::uint32_t    bestCount = 0;
            for (auto other : parts) {
                const char* path = other && other != part ? other->GetModel() : nullptr;
                if (!path || !*path || other->type.get() != type || other->IsExtraPart() != part->IsExtraPart() || !installed(path)) {
                    continue;
                }
                const auto n = partVertices(other);
                if (!n) {
                    continue;  // only a donor whose morph files are there (they come with it)
                }
                const std::int64_t diff = std::llabs(static_cast<std::int64_t>(n) - static_cast<std::int64_t>(count));
                int score = fileName(path) == want ? 2 : 0;
                score += other->flags.all(RE::BGSHeadPart::Flag::kFemale) == female && other->flags.all(RE::BGSHeadPart::Flag::kMale) == male ? 4 : 0;
                if (!best || diff < bestDiff || (diff == bestDiff && score > bestScore)) {
                    best = other;
                    bestDiff = diff;
                    bestScore = score;
                    bestCount = n;
                }
            }
            if (!best) {
                left.push_back(why + ", no installed part of its type to borrow");
                continue;
            }
            const std::string was = part->GetModel();
            part->SetModel(best->GetModel());
            using M2 = RE::BGSHeadPart::MorphIndices;
            for (auto slot : { M2::kDefaultMorph, M2::kRaceMorph, M2::kChargenMorph }) {
                part->morphs[slot].SetModel(best->morphs[slot].GetModel());
            }
            ++closest;
            logger::info("RealMenu: head part {} [{:08X}] - its mesh '{}' is not installed, no exact match and no baked FaceGen nif - the "
                         "closest installed part {} [{:08X}] used with its own morph files ({} vertices, wanted {}) - its shape is that part's",
                part->GetFormEditorID(), part->GetFormID(), was, best->GetFormEditorID(), best->GetFormID(), bestCount, count);
        }
        logger::info("RealMenu: missing head part meshes - {} of {} filled in from installed parts of the same vertex count, {} taken out of "
                     "baked FaceGen heads, {} from the closest installed part ({} parts checked, {:.0f} ms)",
            fixed, missing, extracted, closest, checked,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        if (!left.empty()) {
            // most are parts nothing uses (a mod's leftovers / an optional pack not installed); a used one shows no mesh
            // when that NPC's head is rebuilt (RaceMenu)
            std::string names;
            for (std::size_t i = 0; i < left.size() && i < 10; ++i) {
                names += (i ? "; " : "") + left[i];
            }
            logger::info("RealMenu: {} head part(s) with no mesh installed left as they are (nothing to fill in from): {}{}", left.size(),
                names, left.size() > 10 ? std::format("; ... {} more", left.size() - 10) : "");
        }
    }

    bool DropShiftedSculpt(const std::filesystem::path& a_jslot, std::string_view a_name)
    {
        try {
            std::ifstream in(a_jslot);
            if (!in) {
                return false;
            }
            auto root = nlohmann::ordered_json::parse(in, nullptr, false);
            in.close();
            if (!root.is_object() || !root.contains("morphs") || !root["morphs"].is_object()) {
                return false;
            }
            auto& morphs = root["morphs"];
            if (!morphs.contains("sculpt") || !morphs["sculpt"].is_array()) {
                return false;
            }
            const auto div = static_cast<double>(morphs.value("sculptDivisor", 10000) > 0 ? morphs.value("sculptDivisor", 10000) : 10000);
            auto        kept = nlohmann::ordered_json::array();
            std::string dropped;
            for (const auto& h : morphs["sculpt"]) {
                bool shifted = false;
                if (h.is_object() && h.contains("data") && h["data"].is_array() && h["data"].size() >= 20) {
                    for (int axis = 1; axis <= 3 && !shifted; ++axis) {
                        double      lo = 0.0, hi = 0.0, sum = 0.0;
                        std::size_t n = 0;
                        for (const auto& d : h["data"]) {
                            if (!d.is_array() || d.size() < 4 || !d[axis].is_number()) {
                                continue;
                            }
                            const double v = d[axis].get<double>() / div;
                            lo = n == 0 ? v : std::min(lo, v);
                            hi = n == 0 ? v : std::max(hi, v);
                            sum += v;
                            ++n;
                        }
                        const double avg = n ? sum / static_cast<double>(n) : 0.0;
                        shifted = n >= 20 && std::abs(avg) > 5.0 && (hi - lo) < 0.25 * std::abs(avg);
                    }
                }
                if (shifted) {
                    dropped += std::format(" '{}'", h.value("host", std::string("?")));
                } else {
                    kept.push_back(h);
                }
            }
            if (dropped.empty()) {
                return false;
            }
            morphs["sculpt"] = std::move(kept);
            std::ofstream out(a_jslot, std::ios::trunc);
            out << root.dump(3);
            logger::info("RealMenu: {} - sculpt that only moved a whole part taken out (0.5.24-0.5.31 bug):{}", a_name, dropped);
            return true;
        } catch (const std::exception& e) {
            logger::warn("RealMenu: {} - sculpt not checked ({})", a_name, e.what());
            return false;
        }
    }

    void SetSessionHairColor(RE::Actor* a_actor, std::uint32_t a_rgb)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        if (!a_actor || npc.get() != a_actor) {
            return;
        }
        ApplyHairColor(std::to_string(a_rgb));
        if (auto base = a_actor->GetActorBase()) {
            SetMappedHairColor(base, a_rgb);
        }
    }

    void SetSessionHairNone(RE::Actor* a_actor, std::uint32_t a_rgb)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!a_actor || npc.get() != a_actor || !base || !base->headRelatedData) {
            return;
        }
        base->headRelatedData->hairColor = nullptr;
        if (auto node = a_actor->GetFaceNode()) {
            const RE::NiColor color{ ((a_rgb >> 16) & 0xFF) / 255.0f, ((a_rgb >> 8) & 0xFF) / 255.0f, (a_rgb & 0xFF) / 255.0f };
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                    static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor = color;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }
    }

    int DedupeErinParts(RE::Actor* a_actor, std::string_view a_why, bool a_rebuild)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base || !base->headParts || base->numHeadParts <= 0) {
            return 0;
        }
        // ErinRace names its copies "ErinMorphs<n>_<part>*<serial>[*<serial>]" - the last serial grows with each copy
        auto serial = [](RE::BGSHeadPart* a_part) {
            const std::string_view id = a_part && a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "";
            const auto             star = id.rfind('*');
            return star == std::string_view::npos ? -1 : std::atoi(std::string(id.substr(star + 1)).c_str());
        };
        auto isCopy = [](RE::BGSHeadPart* a_part) {
            const std::string_view id = a_part && a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "";
            return id.starts_with("ErinMorphs");
        };
        std::map<std::uint32_t, RE::BGSHeadPart*> newest;  // type -> newest copy (types other than "misc" 0)
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            auto part = base->headParts[i];
            const auto type = part ? static_cast<std::uint32_t>(part->type.get()) : 0u;
            if (!part || type == 0 || !isCopy(part)) {
                continue;
            }
            if (auto& best = newest[type]; !best || serial(part) > serial(best)) {
                best = part;
            }
        }
        std::set<RE::BGSHeadPart*> drop;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            auto part = base->headParts[i];
            const auto type = part ? static_cast<std::uint32_t>(part->type.get()) : 0u;
            if (part && type != 0 && isCopy(part) && newest[type] != part) {
                drop.insert(part);
                for (auto extra : part->extraParts) {
                    drop.insert(extra);
                }
            }
        }
        for (const auto& [type, keep] : newest) {  // an extra part the kept copy uses itself stays
            for (auto extra : keep->extraParts) {
                drop.erase(extra);
            }
        }
        if (drop.empty()) {
            return 0;
        }
        std::vector<RE::BGSHeadPart*> keep;
        std::string                   gone;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            auto part = base->headParts[i];
            if (drop.contains(part)) {
                if (part && part->type.get() != RE::BGSHeadPart::HeadPartType::kMisc) {
                    gone += std::format(" {}", part->GetFormEditorID() ? part->GetFormEditorID() : "?");
                }
                continue;
            }
            keep.push_back(part);
        }
        auto parts = RE::calloc<RE::BGSHeadPart*>(std::max<std::size_t>(1, keep.size()));  // the old array is left alone
        std::copy(keep.begin(), keep.end(), parts);
        const int removed = base->numHeadParts - static_cast<int>(keep.size());
        base->headParts = parts;
        base->numHeadParts = static_cast<std::int8_t>(keep.size());
        logger::info("RealMenu: {} [{:08X}] - {} old ErinRace head part copies taken off ({}):{}", a_actor->GetDisplayFullName(),
            a_actor->GetFormID(), removed, a_why, gone);
        if (a_rebuild && a_actor->Is3DLoaded()) {
            a_actor->DoReset3D(false);  // her head rebuilt with one of each
        }
        return removed;
    }

    bool IsTempLookFile(std::string_view a_path)
    {
        return a_path.find("SRMNPC_Switch_") != std::string_view::npos || a_path.find("SRMNPC_Undo_") != std::string_view::npos;
    }

    bool IsOwnLookFile(std::string_view a_fileName)
    {
        // 0.4.262: Reset NPC's clean preset "SRMNPC_<Name> <form ID> Clean" is not an own look either
        const bool clean = a_fileName.find(" Clean.") != std::string_view::npos || a_fileName.ends_with(" Clean");
        return a_fileName.starts_with("ShowRaceMenu_") || (a_fileName.starts_with("SRMNPC_") && !IsTempLookFile(a_fileName) && !clean);
    }

    std::filesystem::path SideFile(const std::filesystem::path& a_file, std::string_view a_kind)
    {
        const auto name = PathText(a_file.filename());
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

    bool IsChildActor(RE::Actor* a_actor)
    {
        auto race = a_actor ? a_actor->GetRace() : nullptr;
        return race && race->IsChildRace();
    }

    namespace
    {
        // 0.4.258 (user video 2026-12-02 10-31-07, log 10:31:20: menu reopened on Delphine 2.4 s after a Dark Elf Done -
        // her own preset still waited for skee's .dds, so the session took Dark Elf's DEFAULT colours, then the preset
        // landed in the middle of the session): main thread - a reopen on the actor whose Done finish is pending cuts the
        // wait short and opens the menu once the preset is on (its LoadCharacterEx returned) or 3 s pass. True = deferred.
        bool OpenAfterOwnPreset(RE::Actor* a_npc)
        {
            if (g_ownFinishPending.empty() || !a_npc || a_npc->GetFormID() != g_ownFinishActor) {
                return false;
            }
            const auto name = g_ownFinishPending;
            g_ownFinishNow = true;
            logger::info("RealMenu: {} - its own preset {} from the last Done is not on yet: the menu opens after it", a_npc->GetDisplayFullName(), name);
            std::thread([handle = a_npc->GetHandle(), name]() {
                for (int left = 30; left > 0; --left) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    bool done = false;
                    {
                        std::lock_guard lock(g_ownLookLock);
                        done = g_ownLookDone.contains(name);
                    }
                    if (done) {
                        break;
                    }
                }
                SKSE::GetTaskInterface()->AddTask([handle]() {
                    if (auto npc = handle.get()) {
                        g_ownFinishPending.clear();  // never deferred twice
                        Open(npc.get());
                    }
                });
            }).detach();
            return true;
        }
    }

    std::string UnsupportedLook(RE::Actor* a_npc)
    {
        return UnsupportedLook(a_npc ? a_npc->GetActorBase() : nullptr);
    }

    std::string UnsupportedLook(RE::TESNPC* a_base)
    {
        // plugins whose head parts are fitted to each NPC (their own face morph files per NPC, a baked face, parts whose
        // meshes the mod does not ship) - RaceMenu can't edit those faces (user 2026-12-10, Delphine / Bagrak tests)
        static constexpr std::array<std::string_view, 1> kBlocked{ "RedguarddiasporaRefinedSeries.esp" };
        auto base = a_base;
        for (auto npc : { base, base ? base->faceNPC : nullptr }) {
            for (std::int8_t i = 0; npc && npc->headParts && i < npc->numHeadParts; ++i) {
                auto part = npc->headParts[i];
                auto file = part ? part->GetFile(0) : nullptr;
                if (!file) {
                    continue;
                }
                const std::string_view name = file->GetFilename();
                for (const auto blocked : kBlocked) {
                    if (name.size() == blocked.size() && _strnicmp(name.data(), blocked.data(), name.size()) == 0) {
                        return std::string(blocked);
                    }
                }
            }
        }
        return {};
    }

    bool MadeWhilePlaying(RE::Actor* a_npc)
    {
        return a_npc && !a_npc->IsPlayerRef() && a_npc->GetActorBase() && OwnSuffix(a_npc).empty() && LfField(a_npc, "Preset").empty();
    }

    bool MadeWhilePlaying(RE::TESNPC* a_base, RE::FormID a_ref)
    {
        return a_base && a_base->GetFormID() >= 0xFF000000 && (a_ref == 0 || a_ref >= 0xFF000000);
    }

    void Open(RE::Actor* a_npc)
    {
        if (MadeWhilePlaying(a_npc)) {  // 0.5.73 (user): not edited for now - no look file can be kept for it
            logger::info("RealMenu: {} [{:08X}] was made while playing (base {:08X}) - RaceMenu not opened (not supported for now)",
                a_npc->GetDisplayFullName(), a_npc->GetFormID(), a_npc->GetActorBase()->GetFormID());
            const auto note = std::format("ShowRaceMenu NPC: {} was made while playing - not supported", a_npc->GetDisplayFullName());
            RE::DebugNotification(note.c_str());
            return;
        }
        // 0.5.53 (user 2026-12-10: "block this type of mod ... too buggy" - Redguarddiaspora's per-NPC fitted heads, used by
        // Women of Skyrim Refined): not opened, a message says why
        if (const auto mod = UnsupportedLook(a_npc); !mod.empty()) {
            logger::info("RealMenu: {} [{:08X}] - its face uses head parts from {} (fitted to each NPC) - RaceMenu not opened (not supported)",
                a_npc->GetDisplayFullName(), a_npc->GetFormID(), mod);
            const auto note = std::format("ShowRaceMenu NPC: {} uses {} head parts - not supported", a_npc->GetDisplayFullName(), mod);
            RE::DebugNotification(note.c_str());
            return;
        }
        if (IsChildActor(a_npc)) {  // 0.4.244 (user): children are never edited
            logger::info("RealMenu: {} [{:08X}] is a child actor - not opened", a_npc->GetDisplayFullName(), a_npc->GetFormID());
            RE::DebugNotification("ShowRaceMenu NPC: child actors can't be edited");
            return;
        }
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base || !a_npc->Is3DLoaded()) {
            RE::DebugNotification("ShowRaceMenu NPC: the NPC is not loaded");
            return;
        }
        if (g_active || RE::UI::GetSingleton()->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            logger::warn("RealMenu: a session / RaceMenu is already open");
            return;
        }
        if (!Check()) {
            RE::DebugNotification("ShowRaceMenu NPC: real RaceMenu mode not available (see log)");
            return;
        }
        if (OpenAfterOwnPreset(a_npc)) {
            return;  // 0.4.258: opened again once the last Done's own preset is on
        }
        g_shape.reset();  // 0.5.24: a new session keeps its own FaceGen head shape
        BakedTexturesLoad(nullptr, nullptr);  // 0.5.29: its own look's are read below
        logger::info("RealMenu: opening the real RaceMenu on {} [{:08X}]", a_npc->GetDisplayFullName(), a_npc->GetFormID());
        PrepareBakedHair(a_npc);  // 0.5.69: its baked FaceGen hair for runtime head builds (race switch, extra sliders)
        Logging::NoteRecent(a_npc->GetFormID(), base->GetFormID());  // 0.5.43: Recent tab
        Anims::Install();  // RaceMenu Enhancer idle buttons -> the NPC (0.4.62; once)

        g_texOrig.clear();
        g_makeupChanged = false;
        g_tintEdited = false;
        g_tintFileWritten = false;
        g_hasSkinTone = false;
        g_bodyTintLogged = false;
        g_bodyFromFaceActor = 0;  // 0.5.39: set again by this session's ApplyBodyTint if its colours file gives the body colour
        {
            auto pb = RE::PlayerCharacter::GetSingleton()->GetActorBase();
            g_playerHairAtOpen = pb && pb->headRelatedData ? pb->headRelatedData->hairColor : nullptr;
        }
        SessionPlayerTintsKeep();  // 0.4.58
        DetachTemplateFace(a_npc, "RaceMenu opened");  // 0.4.215: else her head stays her template's
        g_shadow = MakeShadow(base);
        SkinToneFromTemplate(a_npc, "session start");  // 0.5.24: before its colours are noted as original
        g_shadowRace = a_npc->GetRace();  // 0.4.119
        g_shadowFemale = base->GetSex() == RE::SEX::kFemale;
        g_tintsOriginal.clear();
        g_tintsTagged.clear();  // 0.4.247
        NoteOriginalColours(a_npc, "session start");  // 0.4.246: the list is still her record's (before any preset colours)
        g_openRace = g_shadowRace;  // 0.4.141
        g_openFemale = g_shadowFemale;
        g_presetLoaded = false;  // 0.4.142
        g_lfPreset = LfField(a_npc, "Preset");
        KeepLfRace(a_npc, g_lfPreset);  // 0.4.139 (Lazy Followers only: g_lfPreset is still the LF preset here)
        g_ownPreset.clear();
        g_ownPresetNew = false;
        if (g_lfPreset.empty()) {  // 0.4.98: a default NPC - her own preset, if an earlier Done made one
            g_ownPreset = OwnPresetName(a_npc);
            if (!g_ownPreset.empty() && OwnPresetComplete(g_ownPreset)) {
                g_lfPreset = g_ownPreset;
                logger::info("RealMenu: its own preset {} (from an earlier Done)", g_ownPreset);
            }
            // 0.5.15 (user: Reset NPC changed its OBody preset): its OBody sliders from before its first edit - from its
            // own look file when an earlier Done kept them there, else as it has them now
            g_obodyAtOpen = nullptr;
            if (!g_ownPreset.empty()) {
                if (std::ifstream in(PresetJslot(g_ownPreset)); in) {
                    const auto old = nlohmann::ordered_json::parse(in, nullptr, false);
                    if (old.is_object() && old.contains("srmnpcOBody") && old["srmnpcOBody"].is_array()) {
                        g_obodyAtOpen = old["srmnpcOBody"];
                    }
                }
                if (g_obodyAtOpen.is_null()) {
                    g_obodyAtOpen = RaceSwitch::OBodyMorphs(a_npc);
                }
                logger::info("RealMenu: its OBody body before the edit: {} slider value(s)", g_obodyAtOpen.size());
            }
        }
        if (!g_lfPreset.empty()) {
            LoadPresetTints(g_lfPreset);
        } else if (!g_ownPreset.empty() && !OnPluginRace(a_npc)) {
            // 0.4.252 (user video 2026-11-29 09-45-35: whole body brown / black on High Elf - 'body colour = Skin Tone
            // 42A95452', an eye-socket colour): no own preset to load and not on her plugin race - her list was built with
            // her RECORD layers matched by index on another race's list (0.4.214 issue at session start). Race defaults.
            if (auto list = reinterpret_cast<RE::BSTArray<void*>*>(g_shadow + TintListOffset())) {
                const auto layers = base->tintLayers;
                const auto recordRace = base->race;
                base->tintLayers = nullptr;
                if (auto race = a_npc->GetRace()) {
                    base->race = race;  // as RebuildShadowTints: the race the actor has now
                }
                REL::Relocation<void (*)(RE::TESNPC*, RE::BSTArray<void*>*)> build{ Addr::Game(kBuildNpcTints) };
                build(base, list);
                base->race = recordRace;
                base->tintLayers = layers;
                logger::info("RealMenu: no own preset and not on its plugin race - its colour list uses {}'s default colours ({} layers)",
                    a_npc->GetRace() ? a_npc->GetRace()->GetFormEditorID() : "?", list->size());
            }
        }
        {
            // 0.4.204: a default NPC with no own preset yet, or one made with her original head + colours, shows her
            // baked head whenever her head is back to her plugin's (race, sex, parts, face sliders) and colours unchanged
            std::lock_guard lock(g_ownLookLock);
            g_bakedSession = !g_ownPreset.empty() && (g_lfPreset.empty() || g_bakedHeads.contains(base->GetFormID()));
        }
        g_doneColoursChanged = false;
        g_tintsAtOpen = ShadowColors();
        {
            // 0.5.19 (0.5.22 back, user: replacer NPCs - keep the baked colours): its colours file vs its colour layers
            REL::Relocation<void* (*)(void*)> listOf{ Addr::Game(kTintListOf) };
            nlohmann::ordered_json            saved;  // 0.5.26: its baked colours from an earlier Done (its own look file)
            if (!g_ownPreset.empty()) {
                if (std::ifstream in(PresetJslot(g_ownPreset)); in) {
                    const auto old = nlohmann::ordered_json::parse(in, nullptr, false);
                    if (old.is_object() && old.contains("srmnpcBakedTint")) {
                        saved = old["srmnpcBakedTint"];
                    }
                    BakedTexturesLoad(old, base);  // 0.5.29
                }
            }
            BakedTint::Begin(a_npc, listOf(g_shadow + TintListOffset()), *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth)),
                *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight)), saved);
        }
        ApplyBodyTint(a_npc);  // 0.4.51: her body colour from her Skin Tone (was the default grey)
        {
            std::lock_guard lock(g_lock);
            g_npc = a_npc->GetHandle();
        }
        g_slots[0] = reinterpret_cast<std::uintptr_t>(a_npc);
        g_slots[1] = reinterpret_cast<std::uintptr_t>(g_shadow);
        g_opened = false;
        g_sessionEdited = false;  // 0.4.102
        g_partsChanged.clear();
        g_erinSkin = -1;
        g_neckWeight = a_npc->GetActorBase() ? a_npc->GetActorBase()->weight / 100.0f : 0.0f;  // 0.4.65: her face's neck
        g_spineAtOpen = GraphBool(a_npc, "bHeadTrackSpine");
        g_isNpcAtOpen = GraphBool(a_npc, "IsNPC");
        logger::info("RealMenu: its bHeadTrackSpine / IsNPC before the session: {} / {}", g_spineAtOpen, g_isNpcAtOpen);
        OpenOwnParts(a_npc);  // 0.5.12: before the menu builds its lists
        if (auto mgr = RE::BGSSaveLoadManager::GetSingleton()) {
            g_playerIdAtOpen = mgr->currentPlayerID;  // 0.5.94
        }
        g_active = true;
        const auto session = ++g_session;  // 0.4.146
        StartStepWatch(a_npc->GetHandle(), session);  // 0.5.34: logs when the actor steps in place
        FaceSetFollowsRace("session start");  // 0.4.155: before the menu builds her head
        SetRaceLabels(a_npc);  // 0.4.83: Complexion / Facial Hair labels for her race (put back in End)
        if constexpr (kProfileFreezes) {
            Profile::Start();  // diagnostic: what the game's threads run during long frames of this session
        }
        PatchSites(true);
        const auto refs = RedirectRefs();
        const auto raceDisp = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&a_npc->GetActorRuntimeData().race) - reinterpret_cast<std::uintptr_t>(a_npc));
        PatchSkeeCode(true, raceDisp);
        logger::info("RealMenu: {} player reads + {} skee / FLICK variable(s) now point at the NPC; skee code patched: {} (race at +{:X})",
            Sites().size(), refs, g_skeePatched, raceDisp);

        // RaceMenu's Papyrus plugins: the NPC as their target (RaceMenuBase.OnReceiveTargetActor), then the menu.
        auto chain = Papyrus::Chain::Make();
        HairPos::AddSessionStartSteps(*chain, a_npc);  // Hair Positioner on the NPC (0.5.59: own script or the patched one)
        AddTargetActorSteps(*chain, a_npc);
        const bool stood = StandUp(a_npc);  // 0.4.246: sitting / in furniture -> standing
        if (HoldStill(a_npc, stood)) {  // 0.4.242: a walking actor stops before the menu (no walk in place)
            chain->Then([](Papyrus::Done a_done) {
                SKSE::GetTaskInterface()->AddTask([a_done]() { WaitStopped(a_done, 15); });
                return true;
            });
        }
        chain->Then([](Papyrus::Done a_done) {
            const bool ok = Papyrus::CallStatic("Game", "ShowRaceMenu", a_done);
            if (!ok) {
                logger::error("RealMenu: could not call Game.ShowRaceMenu - undoing");
                SKSE::GetTaskInterface()->AddTask(End);
            }
            return ok;
        });
        chain->Run();

        // While the session runs: catch skee / FLICK variables set after the first scan (lazy singletons).
        std::thread([session]() {
            while (g_active && g_session == session) {  // 0.4.146: a quick Done + reopen does not leave two loops
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                SKSE::GetTaskInterface()->AddTask([session]() {
                    if (!g_active || g_session != session) {
                        return;
                    }
                    if (const auto n = RedirectRefs()) {
                        logger::info("RealMenu: {} more skee / FLICK variable(s) now point at the NPC", n);
                    }
                });
            }
        }).detach();

        // Safety: the menu never opened -> undo.
        std::thread([session]() {
            std::this_thread::sleep_for(std::chrono::seconds(10));
            SKSE::GetTaskInterface()->AddTask([session]() {
                if (g_active && !g_opened && g_session == session) {  // 0.4.146: only this session (not a reopened one)
                    logger::warn("RealMenu: RaceSex Menu did not open within 10 s - undoing");
                    End();
                }
            });
        }).detach();
    }

    namespace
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
                // 0.4.272 (user: reset a far NPC without spawning her): not loaded -> no rebuild; her next 3D load builds
                // the restored look (Lazy Followers applies her preset on 3D load)
                if (!npc->Is3DLoaded()) {
                    logger::info("RealMenu: restore - its look re-applied (not loaded - shown on its next 3D load)");
                    return;
                }
                npc->DoReset3D(true);
                logger::info("RealMenu: restore - its look re-applied and rebuilt");
                RepaintPlayerFaceLater();  // 0.4.61: the player's face too (it went pale after a Restore)
                if (!a_preset.empty()) {
                    WatchFreshTint(npc.get(), a_preset);  // 0.4.60: the restored file, not the game's in-memory copy
                }
            };
            if (a_preset.empty() || !std::filesystem::exists(PresetJslot(a_preset))) {
                rebuild();
                return;
            }
            // 0.4.144 (user: Reset Lazy Follower left the session's body (no OBody preset), paints and an extra tattoo):
            // flags 0 = face only; 15 = + node overrides / overlays (1, reverted first), body morphs (2, cleared first),
            // transforms (4), skin overrides (8) - the whole restored preset, like a full Lazy Followers apply.
            constexpr std::int32_t kWholeLook = 1 | 2 | 4 | 8;
            const bool ok = Papyrus::CallStatic("CharGen", "LoadCharacterEx", [rebuild, a_preset](const Papyrus::Variable& a_v) {
                logger::info("RealMenu: restore - CharGen.LoadCharacterEx({}, whole look: paints, body, transforms) returned {}", a_preset,
                    a_v.IsBool() ? (a_v.GetBool() ? "true" : "false") : "?");
                SKSE::GetTaskInterface()->AddTask(rebuild);
            }, a_npc, a_npc->GetRace(), RE::BSFixedString(a_preset), kWholeLook);
            if (!ok) {
                logger::warn("RealMenu: restore - could not call CharGen.LoadCharacterEx - 3D rebuild only");
                rebuild();
            }
        }
    }

    namespace
    {
        // 0.4.152 (user video 2026-11-19 21-20-27, Ciel: snout face after Reset Lazy Follower): a session that ended on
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

        // 0.4.139 (user 2026-11-19: Reset Lazy Follower = her race from before the edits): her race from RaceBackup (file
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
            const bool recordOther = SetRecordRace(base, race, "Reset Lazy Follower");  // 0.4.152
            const bool changed = actorOther || recordOther;
            if (changed && base) {
                base->AddChange(RE::TESNPC::ChangeFlags::kRace);  // 0.4.134: the save keeps it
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
    }

    void RestoreErinSkin(RE::Actor* a_npc)
    {
        if (!a_npc || g_active) {
            logger::info("RealMenu: Reset Lazy Follower - {}", a_npc ? "a RaceMenu session is open" : "no target");
            return;
        }
        // 0.5.11 (user: log said 'Reset Lazy Follower' for a normal NPC): the kind is named from the start - a Lazy
        // Follower has a Lazy Followers preset (else the Reset NPC branch below runs)
        const bool        lfReset = !LfField(a_npc, "Preset").empty() || !LfErinPreset(a_npc).empty();
        const std::string kind = lfReset ? "Reset Lazy Follower" : "Reset NPC";
        logger::info("RealMenu: {} on {} [{:08X}] (preset '{}')", kind, a_npc->GetDisplayFullName(), a_npc->GetFormID(),
            LfField(a_npc, "Preset"));  // 0.4.140
        const bool erinBefore = IsErinRace(a_npc->GetRace());  // 0.4.264: still Erin -> the skin load also updates the body
        const bool loaded = a_npc->Is3DLoaded();  // 0.4.272: not loaded = reset without spawning (data now, look on her next load)
        SkinTrace::Dump3D(a_npc, std::format("{} (before)", kind));  // 0.4.254: head vs body skin (oskin-structure.md 7.1)
        SkinTrace::Dump3DLater(a_npc->GetHandle(), std::format("5 s after {}", kind), 5000);
        RaceSwitch::ForgetActor(a_npc->GetFormID(), kind);  // 0.4.131: her other race / sex looks go too
        Logging::RescanSoon(3000);  // 0.4.91: Logging page lists show her new state
        if (loaded) {
            RepaintPlayerFor(20, kind);  // 0.4.177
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
            if (const auto& name = lfPreset; !name.empty()) {
                for (const auto& file : { PresetJslot(name), std::filesystem::path("Data/Textures/CharGen/Exported") / PathOf(name + ".dds") }) {
                    auto backup = file;
                    backup = SideFile(backup, "bak");  // 0.4.262
                    if (std::filesystem::exists(backup)) {
                        std::filesystem::copy_file(backup, file, std::filesystem::copy_options::overwrite_existing);
                        // 0.4.128: the file is the original again - its backup goes, so the Logging page shows her as
                        // "LF Default" (LfSaved = a backup exists); the next save over it makes a new one (BackupOnce)
                        std::error_code ec;
                        std::filesystem::remove(backup, ec);
                        logger::info("RealMenu: {} restored from {} (backup {})", PathText(file), PathText(backup), ec ? "kept: " + ec.message() : "removed");
                        ++colours;
                    }
                }
            }
            const bool raceBack = RestoreLfRace(a_npc, lfPreset);  // 0.4.139
            FaceSetFitsRace(a_npc, "Reset Lazy Follower");  // 0.4.163: before her look is re-applied / rebuilt
            if (raceBack && !colours) {
                colours = 1;  // 0.4.140: her look is reloaded on the race put back (no backups: the early returns below)
            }
            const auto preset = LfErinPreset(a_npc);
            // 0.4.162: her Erin skin back (ErinRace drops it while she is on another race; the reset brought nothing back -
            // user video 2026-11-20 09-42-35, ErinRace.log 'Registered Erin Skin -1' after the reset). 1.5 s later, after
            // the file writes / rebuild below; only the skin part of her Erin preset.
            if (loaded) {  // 0.4.272: not loaded -> her Erin preset (skin restored in its file below) loads with her 3D
                RaceSwitch::LoadErinSkinLater(a_npc, preset, "Reset Lazy Follower", erinBefore);  // 0.4.264: UpdateSkin only if she stayed Erin
            }
            if (preset.empty()) {
                if (colours) {
                    RE::DebugNotification("ShowRaceMenu NPC: preset restored");
                    ReapplyLook(a_npc, lfPreset);
                    return;
                }
                RE::DebugNotification("ShowRaceMenu NPC: no Lazy Followers Erin preset for it");
                logger::info("RealMenu: restore Erin skin - no Lazy Followers Erin preset for {:08X}", a_npc->GetFormID());
                return;
            }
            const auto path = PresetPath(preset);
            auto       backup = path;
            backup = SideFile(backup, "bak");  // 0.4.262
            std::string saved, text;
            if (!ReadFile(backup, saved) || !ReadFile(path, text)) {
                if (colours) {
                    RE::DebugNotification("ShowRaceMenu NPC: preset restored");
                    ReapplyLook(a_npc, lfPreset);
                    return;
                }
                RE::DebugNotification("ShowRaceMenu NPC: its Erin skin was never changed (no backup)");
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
            std::error_code ec;  // 0.4.128: SkinID is all this mod writes there - original again, backup goes (Logging: LF Default)
            std::filesystem::remove(backup, ec);
            logger::info("RealMenu: Erin skin restored to {} in {} (from {}, backup {})", skin, PathText(path), PathText(backup),
                ec ? "kept: " + ec.message() : "removed");
            RE::DebugNotification(std::format("ShowRaceMenu NPC: Erin skin restored ({}){}", skin, colours ? " + preset" : "").c_str());
            ReapplyLook(a_npc, colours ? lfPreset : std::string());  // Erin applies its preset again on her 3D load
        } catch (const std::exception& e) {
            logger::warn("RealMenu: restore Erin skin - {}", e.what());
        }
    }

    namespace
    {
        // Reset NPC (0.4.71, user): a session on an NPC with no Lazy Followers preset leaves its edits on her base NPC
        // in memory (head parts, face morphs, hair colour, face texture, weight, body colour) and in skee (mapped
        // preset, sculpt / custom morphs) - nothing put them back. Like Lazy Followers NG's Remove: every NPC's own
        // head data is kept as loaded from its plugins (kDataLoaded, before any save) and written back by ResetNpc.
        struct OwnLook
        {
            std::vector<RE::BGSHeadPart*> parts;
            std::vector<RE::BGSHeadPart*> gameParts;  // 0.4.146: the game's types (< 7) of parts, sorted (for the compare)
            bool                          hasFace = false;
            RE::TESNPC::FaceData          face{};
            bool                          hasHead = false;
            RE::BGSColorForm*             hairColor = nullptr;
            RE::BGSTextureSet*            faceDetails = nullptr;
            float                         weight = 50.0f;
            RE::Color                     bodyTint{};
            RE::TESRace*                  race = nullptr;  // 0.4.149: her plugin race + sex (Reset NPC puts them back)
            bool                          female = false;
            std::string                   name;  // 0.4.175: her plugin name (a follower mod / the menu's close renames the record)
            bool                          chargenFace = false;  // 0.4.182: ACTOR_BASE_DATA kIsChargenFacePreset as her plugin has it
        };
        std::unordered_map<RE::FormID, OwnLook> g_ownLooks;  // base NPC -> its own look (written at kDataLoaded only)
        // 0.5.30 (user: point 3, patchers like SkyPatcher): the looks as taken before the first game load (every data-load
        // patch in), and the NPCs whose look was adopted after a save load (a patch made then) - put back on the next load
        std::unordered_map<RE::FormID, OwnLook> g_ownLooksBase;
        std::unordered_set<RE::FormID>          g_adopted;

        const OwnLook* OwnLookOf(RE::TESNPC* a_npc);  // below (0.4.215: used by the restores)

        // The kept look back on a_npc (main thread; a shown head: DoReset3D in the same task). False = none kept.
        bool RestoreOwnLook(RE::TESNPC* a_npc)
        {
            const auto own = OwnLookOf(a_npc);  // 0.4.215: a template's look for a base made from one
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
            const auto     stem = std::format("SRMNPC_{} {:08X} Clean", name, a_npc ? a_npc->GetFormID() : 0);  // 0.4.207: + form ID; 0.4.262: SRMNPC_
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
            // 0.4.207: clean presets left by older builds ("Clean.jslot", "<Name> Clean.jslot") or a broken-off reset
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

        // 0.4.207 (user: nothing left in Overwrite): the clean preset of a_key (CleanPresetKey) deleted once Reset NPC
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
        // 0.4.150 (user screenshot 20:32: white shiny face after the reset): the head data + DoReset3D ran in the same task
        // as SwitchRace; the game finishes the switch later and leaves the race overlay (originalRace) on her record ->
        // runtime head, no FaceGen tint. Now ResetNpc waits 1 s after a change, then clears the overlay (ClearRaceOverlay)
        // before her head data and the rebuild, so the game uses her baked FaceGen head again.
        bool RestoreOwnRaceAndBody(RE::Actor* a_actor, RE::TESNPC* a_npc)
        {
            const auto kept = OwnLookOf(a_npc);  // 0.4.215: a template's look for a base made from one
            if (!a_actor || !kept) {
                return false;
            }
            bool changed = false;
            const auto& own = *kept;
            RaceSwitch::ClearBody(a_actor);
            RaceSwitch::ResetTng(a_actor);  // 0.4.202
            if (a_npc->IsFemale() != own.female) {
                logger::info("RealMenu: Reset NPC - sex {} -> {}", a_npc->IsFemale() ? "female" : "male", own.female ? "female" : "male");
                if (own.female) {
                    a_npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                } else {
                    a_npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                }
                a_npc->AddChange(RE::TESNPC::ChangeFlags::kGender);
                NewSkeletonForSex(a_actor, "Reset NPC");  // 0.5.44
                changed = true;
            }
            if (own.race && a_actor->GetRace() != own.race) {
                logger::info("RealMenu: Reset NPC - race {} -> {} (its plugin's)", a_actor->GetRace() ? a_actor->GetRace()->GetFormEditorID() : "none",
                    own.race->GetFormEditorID());
                a_actor->SwitchRace(own.race, false);
                a_npc->AddChange(RE::TESNPC::ChangeFlags::kRace);
                changed = true;
            }
            if (SetRecordRace(a_npc, own.race, "Reset NPC")) {  // 0.4.152: her record may hold another race than her actor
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
    }

    namespace
    {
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
            h.chargenFace = a_npc->IsPreset();  // 0.4.182
            return h;
        }

        // 0.5.30: two kept looks are the same (head parts in order, face sliders, hair colour, skin texture, weight, body
        // colour, race, sex).
        bool SameLook(const OwnLook& a, const OwnLook& b)
        {
            return a.parts == b.parts && a.hasFace == b.hasFace && (!a.hasFace || std::memcmp(&a.face, &b.face, sizeof(a.face)) == 0) &&
                   a.hairColor == b.hairColor && a.faceDetails == b.faceDetails && std::fabs(a.weight - b.weight) < 0.01f &&
                   a.bodyTint == b.bodyTint && a.race == b.race && a.female == b.female;
        }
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
        // 0.5.30: which NPCs a data-load patcher changed (their record now differs from the plugins' own)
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

    namespace
    {
        // The NPC's head data is still her kept own look. Head parts: only the game's types (< 7) are compared -
        // race mods add their own per-NPC extra parts (Erin ears / tail / horn) on 3D load.
        // 0.4.146: cheap fields first, head parts last without heap use (was two lists built + sorted per NPC: the
        // Modified list of ~14k NPCs took ~14 ms on the main thread).
        bool SameAsOwnLook(RE::TESNPC* a_npc, const OwnLook& a_own)
        {
            if (std::fabs(a_npc->weight - a_own.weight) >= 0.01f || !(a_npc->bodyTintColor == a_own.bodyTint)) {
                return false;
            }
            if (a_npc->race != a_own.race || a_npc->IsFemale() != a_own.female) {  // 0.4.149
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

        // 0.4.204 (user 2026-11-27: race A -> B -> A gave Tuthul a hair gap - his head rebuilt at runtime with Expressive
        // Facegen Morphs' head race morphs, the vanilla hairline not; his baked FaceGen head fits): the original head is
        // shown again whenever his head is back to his plugin's.

        // The kept own look of a_npc (a leveled actor's made-up base: its face NPC's). Null if none.
        const OwnLook* OwnLookOf(RE::TESNPC* a_npc)
        {
            auto it = a_npc ? g_ownLooks.find(a_npc->GetFormID()) : g_ownLooks.end();
            if (auto face = it == g_ownLooks.end() ? TemplateOf(a_npc) : nullptr; face) {  // 0.4.215: also a detached one
                it = g_ownLooks.find(face->GetFormID());
            }
            return it == g_ownLooks.end() ? nullptr : &it->second;
        }

        // 0.5.30 (user: point 3 - patchers like SkyPatcher, 'so we don't fix every follower mod'): SkyPatcher re-applies its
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

        // 0.5.30: actors whose 3D just loaded, checked ~1.5 s later (a patcher's actor-load change comes after the event).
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
                                        // 0.5.31: its own skin has no body for the race it has now (kept on another race)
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

        // 0.5.12 (user 2026-12-07, Serana Re-Imagined): a replacer's own head parts are often not playable (its head,
        // eyes, hair: DATA flag 'playable' off), so RaceMenu's lists don't hold them and a slider moved away can't go
        // back. For the session its parts (now + its plugin look) are made playable (in memory) and pass the menu's race
        // check (PartValidRace); End takes the flag off again. Extra parts (hairlines) come with their main part.
        void OpenOwnParts(RE::Actor* a_npc)
        {
            CloseOwnParts();
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            if (!base) {
                return;
            }
            std::vector<RE::BGSHeadPart*> parts;
            for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                parts.push_back(base->headParts ? base->headParts[i] : nullptr);
            }
            if (auto own = OwnLookOf(base)) {
                parts.insert(parts.end(), own->parts.begin(), own->parts.end());
            }
            std::string names;
            for (auto part : parts) {
                if (!part || part->flags.all(RE::BGSHeadPart::Flag::kIsExtraPart) || !g_ownSessionParts.insert(part).second) {
                    continue;
                }
                if (!part->flags.all(RE::BGSHeadPart::Flag::kPlayable)) {
                    part->flags.set(RE::BGSHeadPart::Flag::kPlayable);
                    g_madePlayable.push_back(part);
                    names += std::format("{}{}", names.empty() ? "" : ", ", part->GetFormEditorID());
                }
            }
            if (!g_madePlayable.empty()) {
                logger::info("RealMenu: {} - its own non-playable head part(s) listed in the menu for this session: {}", base->GetName(), names);
            }
        }

        // 0.5.12: the parts OpenOwnParts made playable back to not playable (session end).
        void CloseOwnParts()
        {
            for (auto part : g_madePlayable) {
                part->flags.reset(RE::BGSHeadPart::Flag::kPlayable);
            }
            g_madePlayable.clear();
            g_ownSessionParts.clear();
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
            std::ranges::sort(out);
            out.erase(std::unique(out.begin(), out.end()), out.end());
            return out;
        }

        // 0.4.246: two colour lists alike, allowing 1 step per channel (alpha goes through skee's 0..255 and back).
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

        bool HeadIsOwn(RE::TESNPC* a_npc, std::string* a_why = nullptr);  // below

        // 0.4.247 (user: make the guard stronger, item 1): THE decision 'the session actor shows its original look' -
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
                why = "head not its plugin's: " + (a_npc ? head : std::string("no record"));  // 0.4.248: which part differs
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

        // 0.4.252: a_npc is on its plugin race + sex (unknown plugin look: true - nothing to correct).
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
        // 0.4.248 (user 2026-11-29 00:08: guard said 'head not its plugin's' in later sessions - which part?): a_why gets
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
            // 0.4.287 (user video 2026-12-04 15-21-21: neck gap after Weight + Done): the baked FaceGen head's neck fits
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
                        return LookIsOriginal(a_npc, nullptr, "head build");  // 0.4.247: the one decision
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

        std::vector<std::pair<std::string, float>> LookExpressions(const std::string& a_name, bool* a_others);  // below (0.5.67)

        // Done, her new own preset complete: marked (jslot field 'srmnpcBakedHead' {file, id}) when the session may show
        // her baked head, her head is her own and no colour changed - else the mark is taken off.
        void MarkBakedHead(RE::Actor* a_npc, const std::string& a_name)
        {
            auto       base = a_npc ? a_npc->GetActorBase() : nullptr;
            auto       file = base && base->GetFormID() < 0xFF000000 ? base->GetFile(0) : nullptr;
            std::string why = "its plugin is unknown";
            bool        mark = file && LookIsOriginal(base, &why, "Done");  // 0.4.247: the one decision
            try {
                const auto    path = PresetJslot(a_name);
                std::ifstream in(path);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object()) {
                    return;
                }
                // 0.5.62 (user: Expressions lost after Done): RaceMenu's extra face sliders (skee 'custom' morphs) are not in the
                // record's face data. 0.5.67 (user video 21-40-33: its own hair lost after Done - a runtime head takes the
                // record's hair part, Nyr's long hair is only in the baked head): Expressions alone keep the baked head (they
                // go on it after each load, ExpressionsOnBaked); any other extra slider still means a runtime head.
                if (mark) {
                    bool       others = false;
                    const auto exprs = LookExpressions(a_name, &others);
                    if (others) {
                        mark = false;
                        why = "a RaceMenu extra face slider other than Expressions is set";
                    } else if (!exprs.empty()) {
                        why += std::format(" + {} Expression(s), put on its baked head", exprs.size());
                    }
                }
                if (mark) {
                    const auto local = file->IsLight() ? base->GetFormID() & 0xFFF : base->GetFormID() & 0xFFFFFF;
                    root["srmnpcBakedHead"] = { { "file", file->GetFilename() }, { "id", local } };
                } else {
                    root.erase("srmnpcBakedHead");
                }
                // 0.4.233 (user: follower / replacer mods): the mod that last changed her record when this look was made
                if (file) {
                    const auto local = file->IsLight() ? base->GetFormID() & 0xFFF : base->GetFormID() & 0xFFFFFF;
                    auto       winner = base->GetFile(-1);
                    root["srmnpcMadeFor"] = { { "file", file->GetFilename() }, { "id", local },
                        { "winner", winner ? std::string(winner->GetFilename()) : std::string() } };
                }
                std::ofstream out(path, std::ios::trunc);
                out << root.dump(3);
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

        // 0.4.233 (user: follower / replacer mods): a look made when another mod was the last to change her record -
        // that mod was added / removed / moved since. Warned once per look and game run (Plugin status).
        void CheckMadeFor(const nlohmann::json& a_root, const std::filesystem::path& a_jslot)
        {
            static std::unordered_set<std::string> warned;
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
            if (!warned.insert(PathText(a_jslot.stem())).second) {
                return;
            }
            logger::warn("RealMenu: {}'s look ({}) was made when {} was the last mod changing it - now it is {} (a mod added / removed / moved): its look may not fit it; Reset NPC gives it its new plugin look",
                npc->GetName() ? npc->GetName() : "?", PathText(a_jslot.stem()), then, nowName);
        }

        // An own preset's mark read (FindOwnLooks; the caller holds g_ownLookLock).
        void ReadBakedHeadMark(const std::filesystem::path& a_jslot)
        {
            try {
                std::ifstream in(a_jslot);
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (root.is_object()) {
                    CheckMadeFor(root, a_jslot);  // 0.4.233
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

        // 0.5.67: RaceMenu's Expressions (skee 'custom' morphs named EXPR*) of a look file, name -> value (non-zero only).
        // a_others: set when the look has another non-zero extra slider (those need a runtime head).
        std::vector<std::pair<std::string, float>> LookExpressions(const std::string& a_name, bool* a_others)
        {
            std::vector<std::pair<std::string, float>> out;
            try {
                std::ifstream in(PresetJslot(a_name));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (!root.is_object() || !root.contains("morphs") || !root["morphs"].is_object() || !root["morphs"].contains("custom") ||
                    !root["morphs"]["custom"].is_array()) {
                    return out;
                }
                for (const auto& m : root["morphs"]["custom"]) {
                    if (!m.is_object() || !m.contains("name") || !m["name"].is_string() || !m.contains("value") || !m["value"].is_number()) {
                        continue;
                    }
                    const auto name = m["name"].get<std::string>();
                    const auto value = m["value"].get<float>();
                    if (std::fabs(value) <= 0.001f) {
                        continue;
                    }
                    if (value > 0.0f && Lower(name).starts_with("expr")) {
                        out.emplace_back(name, value);
                    } else if (a_others) {
                        *a_others = true;
                    }
                }
            } catch (const std::exception&) {
            }
            return out;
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

        // 0.5.67 (user videos 2026-12-10 21-36-57 / 21-40-33): skee applies the extra sliders only in a RUNTIME head build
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

        // 0.5.67: after a baked head load of a_npc - its loaded actors get their look's Expressions (300 ms later: the head is
        // on its actor then, before the session's 1 s shape snapshot; tried again up to 10 times while no actor has a face).
        void ExpressionsOnBakedLater(RE::TESNPC* a_npc, int a_tries = 10)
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

        // 0.5.69: vertices of the shape a_shape in the baked FaceGen nif a_faceGen (0 = none / not one tri shape). Main thread.
        std::uint32_t BakedShapeVertices(const std::string& a_faceGen, const std::string& a_shape)
        {
            static std::unordered_map<std::string, std::uint32_t> cache;
            const auto key = Lower(a_faceGen + "|" + a_shape);
            if (auto it = cache.find(key); it != cache.end()) {
                return it->second;
            }
            std::uint32_t count = 0;
            if (CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
                GameFile inFile(a_faceGen);
                auto& in = *inFile;
                if (in.good()) {
                    StreamMem mem;
                    auto      load = NewStream(mem);
                    if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
                        auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get());
                        auto found = root ? root->GetObjectByName(RE::BSFixedString(a_shape.c_str())) : nullptr;
                        if (auto tri = found ? netimmerse_cast<RE::BSTriShape*>(found) : nullptr) {
                            count = tri->GetTrishapeRuntimeData().vertexCount;
                        }
                        static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;  // 0.5.26: its materials stay in the game's pool
                        keepAlive.emplace_back(load->topObjects[0]);
                    }
                    FreeStream(load);
                }
            }
            cache.emplace(key, count);
            return count;
        }

        // 0.5.71: the hair tint baked into the shape a_shape of the FaceGen nif a_faceGen, as a hair colour (halved like
        // ShownHairColor: the game draws a hair colour form at twice its value). Main thread.
        std::optional<std::uint32_t> BakedHairTint(const std::string& a_faceGen, const std::string& a_shape)
        {
            static std::unordered_map<std::string, std::optional<std::uint32_t>> cache;
            const auto key = Lower(a_faceGen + "|" + a_shape);
            if (auto it = cache.find(key); it != cache.end()) {
                return it->second;
            }
            std::optional<std::uint32_t> value;
            if (CodeIs(kNiStreamCtor, kNiStreamCtorBytes)) {
                GameFile inFile(a_faceGen);
                auto& in = *inFile;
                if (in.good()) {
                    StreamMem mem;
                    auto      load = NewStream(mem);
                    if (load->Load1(&in) && load->topObjects.size() > 0 && load->topObjects[0]) {
                        auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get());
                        auto found = root ? root->GetObjectByName(RE::BSFixedString(a_shape.c_str())) : nullptr;
                        auto geo = found ? found->AsGeometry() : nullptr;
                        auto prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
                        auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                        auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                        if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                            const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                            auto half = [](float v) { return static_cast<std::uint32_t>(std::clamp(v * 255.0f / 2.0f + 0.5f, 0.0f, 255.0f)); };
                            value = half(c.red) << 16 | half(c.green) << 8 | half(c.blue);
                        }
                        static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;  // 0.5.26: its materials stay in the game's pool
                        keepAlive.emplace_back(load->topObjects[0]);
                    }
                    FreeStream(load);
                }
            }
            cache.emplace(key, value);
            return value;
        }

        // 0.5.71: the hair colour its baked FaceGen head shows (its plugin hair part's shape), if its nif has one. Main thread.
        std::optional<std::uint32_t> BakedHairColorOf(RE::TESNPC* a_base, const std::vector<RE::BGSHeadPart*>& a_parts)
        {
            auto face = a_base ? TemplateOf(a_base) : nullptr;
            auto source = face ? face : a_base;
            auto file = source && source->GetFormID() < 0xFF000000 ? source->GetFile(0) : nullptr;
            if (!file) {
                return std::nullopt;
            }
            const auto faceGen = std::format("Meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(), source->GetLocalFormID());
            for (auto part : a_parts) {
                const char* id = part && part->type == RE::BGSHeadPart::HeadPartType::kHair ? part->GetFormEditorID() : nullptr;
                if (id && *id) {
                    if (auto rgb = BakedHairTint(faceGen, id)) {
                        return rgb;
                    }
                }
            }
            return std::nullopt;
        }

        std::mutex                                                                      g_hairSwapLock;   // the maps below
        std::mutex                                                                      g_hairBuildLock;  // a head build that swaps
        std::unordered_map<RE::TESNPC*, std::vector<std::pair<RE::BGSHeadPart*, std::string>>> g_hairSwaps;
        std::unordered_set<RE::BGSHeadPart*>                                            g_hairSwapParts;

        // 0.5.69 (user 2026-12-10: Delphine's long hair -> Nyr's generic ponytail after any runtime head build - race switch,
        // extra sliders): a hair part (or a hair's extra part) whose own mesh differs from the shape of that name in the NPC's
        // baked FaceGen nif (Nyrified: one shared HDPT 'Nyr\hair\hair.nif', each NPC's real hair only in its FaceGen nif) -
        // the baked shape is saved on its own (ExtractBakedShape, once) and used as the part's mesh during THIS NPC's runtime
        // head builds (HeadBuild). 0.5.25 did this only for parts whose mesh is missing. Main thread.
        void PrepareBakedHair(RE::Actor* a_npc)
        {
            auto base = a_npc ? a_npc->GetActorBase() : nullptr;
            if (!base || !base->headParts || !CodeIs(kNiStreamCtor, kNiStreamCtorBytes) || !CodeIs(kNiStreamInsert, kNiStreamInsertBytes)) {
                return;
            }
            auto face = TemplateOf(base);
            auto source = face ? face : base;
            auto file = source->GetFormID() < 0xFF000000 ? source->GetFile(0) : nullptr;
            std::vector<std::pair<RE::BGSHeadPart*, std::string>> swaps;
            if (file) {
                const auto faceGen = std::format("Meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(),
                    source->GetLocalFormID());
                using M = RE::BGSHeadPart::MorphIndices;
                std::vector<RE::BGSHeadPart*> hairParts;
                for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                    auto part = base->headParts[i];
                    // hair parts + their extras; also an extra part the record lists itself (Nyr's hair line)
                    if (part && (part->type == RE::BGSHeadPart::HeadPartType::kHair || part->IsExtraPart())) {
                        hairParts.push_back(part);
                        for (auto extra : part->extraParts) {
                            if (extra) {
                                hairParts.push_back(extra);
                            }
                        }
                    }
                }
                std::set<RE::BGSHeadPart*> seen;  // a part listed twice (record + extra) swaps once
                // 0.5.70: done again when its hair parts changed (0.5.69 kept the first result for the whole game run)
                std::vector<RE::BGSHeadPart*> sig(hairParts.begin(), hairParts.end());
                std::ranges::sort(sig);
                sig.erase(std::unique(sig.begin(), sig.end()), sig.end());
                {
                    static std::unordered_map<RE::TESNPC*, std::vector<RE::BGSHeadPart*>> done;
                    std::lock_guard lock(g_hairSwapLock);
                    if (auto it = done.find(base); it != done.end() && it->second == sig) {
                        return;
                    }
                    done[base] = sig;
                }
                std::string checked;
                for (auto part : hairParts) {
                    if (!seen.insert(part).second) {
                        continue;
                    }
                    const char* model = part->GetModel();
                    const char* id = part->GetFormEditorID();
                    auto        partFile = part->GetFile(0);
                    if (!model || !*model || !id || !*id || !partFile) {
                        continue;
                    }
                    bool morphs = false;  // a part with face slider tris needs its own mesh (vertex order)
                    for (auto slot : { M::kRaceMorph, M::kChargenMorph }) {
                        const char* tri = part->morphs[slot].GetModel();
                        morphs = morphs || (tri && *tri);
                    }
                    const auto baked = morphs ? 0u : BakedShapeVertices(faceGen, id);
                    const auto own = baked ? MeshVertices(model) : 0u;
                    checked += std::format(" {} (mesh {}, baked {})", id, morphs ? std::string("face slider tri - kept") : std::to_string(own),
                        baked);
                    if (!baked || own == baked) {
                        continue;  // not in its baked nif / its own mesh (same vertex count)
                    }
                    std::string name;
                    for (const char c : std::string(id)) {
                        name += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? c : '_';
                    }
                    const auto rel = std::format("ShowRaceMenuNPC\\Extracted\\{}\\{:08X}_{}.nif", file->GetFilename(), source->GetLocalFormID(), name);
                    const auto out = std::filesystem::path("Data/meshes") /
                                     PathOf(std::format("ShowRaceMenuNPC/Extracted/{}/{:08X}_{}.nif", file->GetFilename(), source->GetLocalFormID(), name));
                    if (!std::filesystem::exists(out) && !ExtractBakedShape(faceGen, id, out)) {
                        logger::warn("RealMenu: {} - hair part {}: its baked FaceGen shape could not be saved - runtime heads use '{}'",
                            a_npc->GetDisplayFullName(), id, model);
                        continue;
                    }
                    logger::info("RealMenu: {} - hair part {}: its mesh '{}' ({} vertices) is not its baked FaceGen hair ({} vertices) - "
                                 "runtime head builds of it use {}",
                        a_npc->GetDisplayFullName(), id, model, own, baked, rel);
                    swaps.emplace_back(part, rel);
                }
                logger::info("RealMenu: {} - hair parts vs its baked FaceGen nif {}:{}", a_npc->GetDisplayFullName(), faceGen,
                    checked.empty() ? std::string(" none") : checked);
            }
            std::lock_guard lock(g_hairSwapLock);
            for (const auto& [part, model] : swaps) {
                g_hairSwapParts.insert(part);
            }
            g_hairSwaps[base] = std::move(swaps);
        }

        // 0.5.69: a_npc's swaps (any thread) and whether its build must wait for other swapping builds (it uses a swapped part).
        std::vector<std::pair<RE::BGSHeadPart*, std::string>> HairSwapsFor(RE::TESNPC* a_npc, bool& a_lock)
        {
            std::lock_guard lock(g_hairSwapLock);
            a_lock = false;
            if (g_hairSwapParts.empty() || !a_npc || !a_npc->headParts) {
                return {};
            }
            for (std::int8_t i = 0; i < a_npc->numHeadParts && !a_lock; ++i) {
                if (auto part = a_npc->headParts[i]) {
                    a_lock = g_hairSwapParts.contains(part) || std::ranges::any_of(part->extraParts, [](auto* e) { return g_hairSwapParts.contains(e); });
                }
            }
            auto it = g_hairSwaps.find(a_npc);
            return it == g_hairSwaps.end() ? std::vector<std::pair<RE::BGSHeadPart*, std::string>>{} : it->second;
        }

        // Head build 3BCAB0 (npc, out, ?) - its start hooked (0.4.204): an NPC whose baked head is wanted gets it
        // loaded here, before skee's UsePreprocessedHead (a mapped preset) or a race overlay sends her to a runtime build.
        struct HeadBuild
        {
            static std::uint64_t Thunk(RE::TESNPC* a_npc, void* a_out, void* a_arg)
            {
                auto race = a_npc ? a_npc->race : nullptr;
                // the race's FaceGen head flag, as 3BCAB0 reads it (+0x108 bit 1)
                if (race && (*reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const std::byte*>(race) + 0x108) & 2) &&
                    BakedHeadWanted(a_npc)) {
                    auto load = BakedHeadSkip::Original ? BakedHeadSkip::Original :
                                                          reinterpret_cast<bool (*)(RE::TESNPC*, void*, void*)>(Addr::Game(kLoadBakedHead));
                    // 0.5.19 (user: Chooey's Eudora face shape in RaceMenu): a head detached from its template face (open,
                    // DetachTemplateFace) loads the TEMPLATE's baked head - faceNPC is null then, and the NPC's own file
                    // (EudoraFernFollwer.esp 00000D64.nif) is the follower's old face, not the SkyPatcher look (800)
                    auto face = TemplateOf(a_npc);
                    if (load(face ? face : a_npc, a_out, a_arg)) {
                        {
                            std::lock_guard lock(g_bakedShownLock);  // 0.5.23
                            g_bakedShown.insert(a_npc);
                        }
                        ShapeOnHeadBuild(a_npc, true);  // 0.5.24
                        ExpressionsOnBakedLater(a_npc);  // 0.5.67
                        static RE::TESNPC* last = nullptr;  // log changes only
                        if (std::exchange(last, a_npc) != a_npc) {
                            logger::info("RealMenu: {} [{:08X}] - its head is its original: baked FaceGen head loaded (not built at runtime)",
                                a_npc->GetName() ? a_npc->GetName() : "?", a_npc->GetFormID());
                        }
                        return 1;
                    }
                }
                {
                    std::lock_guard lock(g_bakedShownLock);  // 0.5.23: a runtime build (or another race's FaceGen head)
                    g_bakedShown.erase(a_npc);
                }
                Probe::HeapCheck("before a head build");  // 0.5.28
                // 0.5.69: its baked FaceGen hair as its hair part's mesh for this build only (PrepareBakedHair)
                bool       mustLock = false;
                const auto swaps = HairSwapsFor(a_npc, mustLock);
                std::unique_lock build(g_hairBuildLock, std::defer_lock);
                if (mustLock) {
                    build.lock();
                }
                std::vector<std::pair<RE::BGSHeadPart*, std::string>> back;
                for (const auto& [part, model] : swaps) {
                    back.emplace_back(part, part->GetModel() ? part->GetModel() : "");
                    part->SetModel(model.c_str());
                }
                const auto result = Original(a_npc, a_out, a_arg);
                for (auto it = back.rbegin(); it != back.rend(); ++it) {
                    it->first->SetModel(it->second.c_str());
                }
                if (build.owns_lock()) {
                    build.unlock();
                }
                Probe::HeapCheck("after a head build (game + skee)");
                ShapeOnHeadBuild(a_npc, false);  // 0.5.24: its FaceGen head shape as sculpt
                PartTexturesAfterHeadBuild(a_npc);  // 0.4.239: head part texture sets after a runtime head build
                KeepDoneTintAfterHeadBuild(a_npc);  // 0.4.256: the menu's colours after Done until the preset's file is on
                return result;
            }
            static inline std::uint64_t (*Original)(RE::TESNPC*, void*, void*) = nullptr;
        };

        // Hooks the head build at its start (bytes checked; skee patches it further in, at +0x58 / +0x81).
        void HookHeadBuild()
        {
            const auto                addr = Addr::Game(kHeadBuild);
            std::vector<std::uint8_t> bytes;
            for (std::string_view hex = Addr::Expect(kHeadBuild, kHeadBuildBytes); hex.size() >= 2; hex.remove_prefix(2)) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
            }
            const auto init = MH_Initialize();
            if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
                logger::warn("RealMenu: head build not as expected (another mod hooks it?) - an NPC back to its own head is built at runtime");
                return;
            }
            if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&HeadBuild::Thunk),
                    reinterpret_cast<void**>(&HeadBuild::Original)) != MH_OK ||
                MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
                logger::warn("RealMenu: head build could not be hooked - an NPC back to its own head is built at runtime");
                return;
            }
            logger::info("RealMenu: head build hooked - an NPC whose head is its plugin's again gets its baked FaceGen head");
        }

        // 0.4.245 (user: fix B1, efm-structure.md 4): Expressive Facegen Morphs replaces the vanilla race morph files
        // (*Races.tri). An NPC's baked FaceGen head was made with the vanilla ones; her RUNTIME head (race switch, real
        // edit) takes the EFM race shape, the scalp moves and the head shows through her hair (no hair has a race morph).
        // NPC runtime heads now get the vanilla race morph again: the mod ships vanilla copies (from the game's
        // Skyrim - Meshes0/1.bsa) under meshes\ShowRaceMenuNPC\Vanilla\<original path>. Face sliders (chargen .tri, EFM_*
        // sliders) and the player are not touched. Path: 42B910 (load one head part, 5 args, arg 4 = the TESNPC) calls
        // 42E120(model, raceName, TESModelTri* raceTri, &out, weight) - the only caller - at 42BA34; 42B910's two callers
        // are 42B88A (in 42B800) and 4360D0 (in 4360C3).
        namespace VanillaRaceMorph
        {
            constexpr std::uintptr_t kLoadPart = 0x42B910;           // ID 26836
            constexpr std::uintptr_t kRaceMorph = 0x42E120;          // ID 26882
            constexpr std::uintptr_t kRaceMorphCall = 0x42BA34;      // in 42B910
            constexpr std::uintptr_t kLoadPartCalls[] = { 0x42B88A, 0x4360D0 };
            constexpr std::string_view kFolder = "ShowRaceMenuNPC\\Vanilla\\";

            thread_local RE::TESNPC* t_npc = nullptr;  // the record whose head part 42B910 is loading (this thread)

            std::unordered_map<std::string, RE::BSFixedString> g_paths;  // lower-case original path -> our copy's path (filled once at Install, read only after)
            std::atomic<std::uint32_t>                        g_used{ 0 };

            // A head part model path in one form: lower case, backslashes, without a leading "meshes\".
            std::string Key(std::string_view a_path)
            {
                std::string key(a_path);
                std::ranges::transform(key, key.begin(), [](char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
                if (key.starts_with("meshes\\")) {
                    key.erase(0, 7);
                }
                return key;
            }

            // Wraps 42B910: notes which NPC's head part is loading on this thread.
            struct LoadPart
            {
                static std::uint64_t Thunk(void* a_faceGen, void* a_node, RE::BGSHeadPart* a_part, RE::TESNPC* a_npc, bool a_flag)
                {
                    auto* const prev = t_npc;
                    t_npc = a_npc;
                    const auto ret = Original(a_faceGen, a_node, a_part, a_npc, a_flag);
                    t_npc = prev;
                    return ret;
                }
                static inline REL::Relocation<decltype(Thunk)> Original;
            };

            // Wraps 42E120: an NPC (not the player) gets the vanilla copy of the race morph when the mod ships one.
            struct RaceMorph
            {
                static bool Thunk(void* a_model, RE::BSFixedString* a_raceName, RE::TESModelTri* a_tri, void* a_out, float a_weight, std::uint8_t a_unk)
                {
                    auto* const player = RE::PlayerCharacter::GetSingleton();
                    auto* const playerBase = player ? player->GetActorBase() : nullptr;
                    if (t_npc && playerBase && t_npc != playerBase && a_tri && a_tri->model.c_str() && *a_tri->model.c_str()) {
                        const auto key = Key(a_tri->model.c_str());
                        if (const auto it = g_paths.find(key); it != g_paths.end()) {
                            alignas(RE::TESModelTri) std::byte copy[sizeof(RE::TESModelTri)];
                            std::memcpy(copy, a_tri, sizeof(copy));  // same object, only the path differs (+0x8)
                            std::memcpy(copy + 0x8, &it->second, sizeof(RE::BSFixedString));  // TESModel::model at +0x8
                            if (g_used.fetch_add(1) < 3) {
                                logger::info("RealMenu: vanilla race morph for {:08X}: {} -> meshes\\{}", t_npc->GetFormID(), a_tri->model.c_str(),
                                    it->second.c_str());
                            }
                            return Original(a_model, a_raceName, reinterpret_cast<RE::TESModelTri*>(copy), a_out, a_weight, a_unk);
                        }
                    }
                    return Original(a_model, a_raceName, a_tri, a_out, a_weight, a_unk);
                }
                static inline REL::Relocation<decltype(Thunk)> Original;
            };

            // True when a_site is a plain `call a_target` (E8 rel32).
            bool PlainCall(std::uintptr_t a_site, std::uintptr_t a_target)
            {
                std::int32_t rel = 0;
                std::memcpy(&rel, reinterpret_cast<const void*>(a_site + 1), 4);
                return *reinterpret_cast<const std::uint8_t*>(a_site) == 0xE8 && a_site + 5 + static_cast<std::intptr_t>(rel) == a_target;
            }

            // Lists the shipped vanilla copies and hooks the three calls (bytes checked; nothing hooked if one differs).
            void Install()
            {
                const std::filesystem::path root = std::filesystem::path("Data") / "meshes" / "ShowRaceMenuNPC" / "Vanilla";
                std::error_code             ec;
                for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
                    if (!it->is_regular_file(ec) || Key(PathText(it->path().extension())) != ".tri") {
                        continue;
                    }
                    const auto rel = Key(PathText(std::filesystem::relative(it->path(), root, ec)));
                    if (!ec && !rel.empty()) {
                        g_paths.emplace(rel, RE::BSFixedString(std::string(kFolder) + rel));
                    }
                }
                if (g_paths.empty()) {
                    // 0.4.285: no log - the .tri copies are not shipped (0.4.284), so a missing folder is normal
                    return;
                }
                // 0.4.247 (0.4.245 log 23:03: 'calls not as expected' - B1 never ran): RaceMenu's skee64 hooks this very
                // call (SKEEHooks.cpp ApplyRaceMorph_Hooked, Write5Call at 42B910 + 0x124: calls 42E120, then adds its
                // own race morphs by the tri path). A call into skee64.dll is accepted - ours goes in front of it.
                const auto raceCall = Addr::Game(kRaceMorphCall);
                const auto skee = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
                bool       viaSkee = false;
                bool       ok = Addr::Supported() && *reinterpret_cast<const std::uint8_t*>(raceCall) == 0xE8;
                if (ok && !PlainCall(raceCall, Addr::Game(kRaceMorph))) {
                    std::int32_t rel = 0;
                    std::memcpy(&rel, reinterpret_cast<const void*>(raceCall + 1), 4);
                    const auto dest = raceCall + 5 + static_cast<std::intptr_t>(rel);
                    HMODULE    owner = nullptr;
                    // SKSE's branch trampoline: the call goes to a `jmp [rip+0]` stub next to the exe - follow it once
                    std::uintptr_t target = dest;
                    if (*reinterpret_cast<const std::uint16_t*>(dest) == 0x25FF) {
                        std::int32_t disp = 0;
                        std::memcpy(&disp, reinterpret_cast<const void*>(dest + 2), 4);
                        target = *reinterpret_cast<const std::uintptr_t*>(dest + 6 + static_cast<std::intptr_t>(disp));
                    }
                    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                        reinterpret_cast<LPCWSTR>(target), &owner);
                    viaSkee = skee && owner == reinterpret_cast<HMODULE>(skee);
                    ok = viaSkee;
                    if (!ok) {
                        logger::warn("RealMenu: race morph call at 42BA34 goes to {:X} (not the game, not skee64) - not hooked", target);
                    }
                }
                for (const auto site : kLoadPartCalls) {
                    if (ok && !PlainCall(Addr::Game(site), Addr::Game(kLoadPart))) {
                        logger::warn("RealMenu: head part load call at {:X} not a plain call to 42B910 - not hooked", site);
                        ok = false;
                    }
                }
                if (!ok) {
                    logger::warn("RealMenu: head part load / race morph calls not as expected (another mod hooks them?) - NPC runtime heads keep the installed race shape");
                    return;
                }
                RaceMorph::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(kRaceMorphCall), RaceMorph::Thunk);
                LoadPart::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(kLoadPartCalls[0]), LoadPart::Thunk);
                SKSE::GetTrampoline().write_call<5>(Addr::Game(kLoadPartCalls[1]), LoadPart::Thunk);
                logger::info("RealMenu: {} vanilla race morphs - NPC runtime heads use the vanilla race shape (player unchanged){}", g_paths.size(),
                    viaSkee ? "; in front of RaceMenu's own race morph hook" : "");
            }
        }
    }

    namespace
    {
        // 0.4.101: a default NPC has her own preset (colours / makeup kept by this mod, 0.4.98).
        bool HasOwnPreset(RE::Actor* a_actor)
        {
            const auto name = OwnPresetName(a_actor);
            if (name.empty()) {
                return false;
            }
            std::lock_guard lock(g_ownLookLock);
            return g_ownLookFiles.contains(OwnStem(name));
        }

        // This mod saved over the Lazy Follower's preset (a .srmnpc.bak of her RaceMenu / Erin preset exists).
        bool LfSaved(const std::pair<std::string, std::string>& a_presets)
        {
            std::error_code ec;
            if (!a_presets.first.empty()) {
                auto jslot = PresetJslot(a_presets.first);
                jslot = SideFile(jslot, "bak");  // 0.4.262
                if (std::filesystem::exists(jslot, ec)) {
                    return true;
                }
            }
            if (!a_presets.second.empty()) {
                auto erin = PresetPath(a_presets.second);
                erin = SideFile(erin, "bak");  // 0.4.262
                return std::filesystem::exists(erin, ec);
            }
            return false;
        }
    }

    std::vector<std::string> LookStates(const std::vector<RE::Actor*>& a_actors, std::vector<bool>* a_lf)
    {
        const auto lf = LfFollowers();
        std::vector<std::string> out;
        for (auto actor : a_actors) {
            auto base = actor ? actor->GetActorBase() : nullptr;
            if (a_lf) {
                a_lf->push_back(false);
            }
            if (!base) {
                out.emplace_back("?");
                continue;
            }
            auto it = lf.find(actor->GetFormID());
            if (it == lf.end()) {
                it = lf.find(base->GetFormID());
            }
            if (it != lf.end() && (!it->second.first.empty() || !it->second.second.empty())) {
                if (a_lf) {
                    a_lf->back() = true;
                }
                out.emplace_back(LfSaved(it->second) ? "Modified" : "LF Default");  // 0.4.85: was "Default preset" (user)
                continue;
            }
            auto npc = base;
            auto own = g_ownLooks.find(npc->GetFormID());
            if (own == g_ownLooks.end()) {  // a leveled actor's made-up base: its face NPC's record
                npc = base->GetRootFaceNPC();
                if (npc == base) {
                    npc = TemplateOf(base);  // 0.4.215: detached from it
                }
                own = npc ? g_ownLooks.find(npc->GetFormID()) : g_ownLooks.end();
            }
            // 0.4.177 (user 2026-11-23, video 16-19-04: 5443 NPCs never opened listed Modified): Modified = this mod saved
            // her look (any edit + Done writes her own preset, 0.4.102). The compare with her plugin record (0.4.84) and
            // the shown-paint check (0.4.101) also caught what the save / other mods change on records and overlays.
            if (HasOwnPreset(actor)) {
                out.emplace_back("Modified");
                continue;
            }
            {
                std::lock_guard lock(g_editedThisRunLock);  // 0.5.72: made while playing, edited this game run
                if (actor && g_editedThisRun.contains(actor->GetFormID())) {
                    out.emplace_back("Modified");
                    continue;
                }
            }
            out.emplace_back(own == g_ownLooks.end() ? "?" : "Default");
        }
        return out;
    }

    std::vector<ModifiedForm> ModifiedForms()
    {
        std::vector<ModifiedForm>    out;
        std::unordered_set<RE::FormID> lfBases;
        for (const auto& [id, presets] : LfFollowers()) {
            if (presets.first.empty() && presets.second.empty()) {
                continue;
            }
            auto form = RE::TESForm::LookupByID(id);
            auto actor = form ? form->As<RE::Actor>() : nullptr;
            auto base = actor ? actor->GetActorBase() : form ? form->As<RE::TESNPC>() : nullptr;
            if (base) {
                lfBases.insert(base->GetFormID());
            }
            if (LfSaved(presets)) {
                out.push_back({ id, true });
            }
        }
        // 0.4.177: record changes alone no longer count (only this mod's own presets below); logged as a count only.
        std::size_t differ = 0;
        for (const auto& [id, own] : g_ownLooks) {
            auto npc = lfBases.contains(id) ? nullptr : RE::TESForm::LookupByID<RE::TESNPC>(id);
            if (npc && !SameAsOwnLook(npc, own)) {
                ++differ;
            }
        }
        logger::info("RealMenu: Modified list - {} NPC record(s) differ from their plugin look (save / other mods; not counted as Modified)", differ);
        {
            // 0.5.72: actors made while playing edited this game run (while they still exist)
            std::lock_guard lock(g_editedThisRunLock);
            for (const auto id : g_editedThisRun) {
                if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && !actor->IsDeleted()) {
                    out.push_back({ id, false });
                }
            }
        }
        // 0.4.101: default NPCs with their own preset (file name ends "_<plugin>_<local id>").
        std::vector<std::string> stems;
        {
            std::lock_guard lock(g_ownLookLock);
            stems.assign(g_ownLookFiles.begin(), g_ownLookFiles.end());
        }
        if (auto handler = RE::TESDataHandler::GetSingleton(); handler && !stems.empty()) {
            for (const auto& stem : stems) {
                const auto last = stem.rfind('_');
                if (last == std::string::npos || last + 1 >= stem.size()) {
                    continue;
                }
                const auto local = static_cast<RE::FormID>(std::strtoul(stem.c_str() + last + 1, nullptr, 16));
                const auto head = Lower(stem.substr(0, last));
                for (auto file : handler->files) {
                    if (!file || !head.ends_with("_" + Lower(std::string(file->GetFilename())))) {
                        continue;
                    }
                    auto id = handler->LookupFormID(local, file->GetFilename());
                    // 0.5.14 (user 2026-12-05: the Whiterun Guard [000D0FF4] edited, not in the Modified tab): OwnSuffix
                    // names the file GetFile(0) gives (here USSEP), but the form ID can belong to an earlier plugin
                    // (Skyrim.esm) - then the ID under each plugin is tried, the form whose first file is this one taken
                    if (!id || !RE::TESForm::LookupByID(id)) {
                        id = 0;
                        for (auto other : handler->files) {
                            const auto cand = other ? handler->LookupFormID(local, other->GetFilename()) : 0;
                            auto       form = cand ? RE::TESForm::LookupByID(cand) : nullptr;
                            auto       first = form ? form->GetFile(0) : nullptr;
                            if (first && _stricmp(first->GetFilename().data(), file->GetFilename().data()) == 0) {
                                id = cand;
                                break;
                            }
                        }
                    }
                    if (id && std::none_of(out.begin(), out.end(), [id](const ModifiedForm& a_m) { return a_m.id == id; })) {
                        out.push_back({ id, false });
                    } else if (!id) {
                        logger::info("RealMenu: Modified list - own look {} names no form found now", stem);
                    }
                    break;
                }
            }
        }
        return out;
    }

    namespace
    {
        // 0.5.36 missing parts: per look file, its write time and the lines found (main thread; files change only at Done).
        std::mutex                                                                                  g_missingLock;
        std::unordered_map<std::string, std::pair<std::filesystem::file_time_type, std::vector<std::string>>> g_missingCache;
        std::unordered_map<std::string, bool>                                                       g_dataFileSeen;  // lower path -> exists
        std::unordered_set<std::string>                                                             g_missingWarned;  // logged once each

        // 0.5.36: a file the game can load (loose or in a BSA), a_root "textures" / "meshes" put in front when missing.
        bool DataFileExists(std::string a_path, std::string_view a_root)
        {
            std::ranges::replace(a_path, '/', '\\');
            while (!a_path.empty() && a_path.front() == '\\') {
                a_path.erase(0, 1);
            }
            auto low = Lower(a_path);
            if (low.starts_with("data\\")) {
                a_path.erase(0, 5);
                low.erase(0, 5);
            }
            if (!low.starts_with(std::string(a_root) + "\\")) {
                a_path = std::format("{}\\{}", a_root, a_path);
                low = std::format("{}\\{}", a_root, low);
            }
            if (auto it = g_dataFileSeen.find(low); it != g_dataFileSeen.end()) {
                return it->second;
            }
            GameFile inFile(a_path);
            auto& in = *inFile;
            const bool ok = in.good();
            g_dataFileSeen.emplace(low, ok);
            return ok;
        }

        // 0.5.36: the form of a skee identifier "Mod.esp|1099BC"; a_why gets the reason when there is none.
        RE::TESForm* IdentifierForm(const std::string& a_id, std::string& a_why)
        {
            const auto bar = a_id.find('|');
            auto       dh = RE::TESDataHandler::GetSingleton();
            if (bar == std::string::npos || !dh) {
                a_why = "not readable";
                return nullptr;
            }
            const auto mod = a_id.substr(0, bar);
            auto       file = dh->LookupModByName(mod);
            if (!file || file->compileIndex == 0xFF) {
                a_why = std::format("its mod {} is not loaded", mod);
                return nullptr;
            }
            auto local = static_cast<RE::FormID>(std::strtoul(a_id.c_str() + bar + 1, nullptr, 16));
            local = file->IsLight() ? local & 0xFFF : local & 0xFFFFFF;  // skee writes ID & 0xFFFFFF (re-notes: light plugins)
            auto form = RE::TESForm::LookupByID(dh->LookupFormID(local, mod));
            if (!form) {
                a_why = std::format("{} has no such record now", mod);
            }
            return form;
        }

        // 0.5.36: name of a head part type for the list.
        const char* PartTypeName(RE::BGSHeadPart* a_part)
        {
            switch (a_part ? a_part->type.get() : RE::BGSHeadPart::HeadPartType::kMisc) {
            case RE::BGSHeadPart::HeadPartType::kFace:
                return "Head";
            case RE::BGSHeadPart::HeadPartType::kEyes:
                return "Eyes";
            case RE::BGSHeadPart::HeadPartType::kHair:
                return "Hair";
            case RE::BGSHeadPart::HeadPartType::kFacialHair:
                return "Facial hair";
            case RE::BGSHeadPart::HeadPartType::kScar:
                return "Scar";
            case RE::BGSHeadPart::HeadPartType::kEyebrows:
                return "Brows";
            default:
                return "Head part";
            }
        }

        // 0.5.36: what a look file (.jslot) names that the game does not have: head parts (mod / record / mesh), the Skin
        // Texture set, visible makeup / tint layer textures, overlay textures, face textures. One line each.
        std::vector<std::string> MissingInLook(const std::filesystem::path& a_jslot)
        {
            std::vector<std::string> out;
            std::ifstream            in(a_jslot);
            if (!in) {
                return out;
            }
            const auto root = nlohmann::json::parse(in, nullptr, false);
            if (!root.is_object()) {
                return out;
            }
            std::unordered_set<std::string> seen;
            auto add = [&](std::string a_line) {
                if (seen.insert(a_line).second) {
                    out.push_back(std::move(a_line));
                }
            };
            auto str = [](const nlohmann::json& a_j, const char* a_key) {
                return a_j.is_object() && a_j.contains(a_key) && a_j[a_key].is_string() ? a_j[a_key].get<std::string>() : std::string();
            };
            if (root.contains("headParts") && root["headParts"].is_array()) {
                for (const auto& e : root["headParts"]) {
                    const auto id = str(e, "formIdentifier");
                    if (id.empty()) {
                        continue;
                    }
                    std::string why;
                    auto        form = IdentifierForm(id, why);
                    auto        part = form ? form->As<RE::BGSHeadPart>() : nullptr;
                    if (!form) {
                        add(std::format("Head part {} - {}", id, why));
                    } else if (!part) {
                        add(std::format("Head part {} - that record is not a head part now", id));
                    } else if (const char* model = part->GetModel(); model && *model && !DataFileExists(model, "meshes")) {
                        add(std::format("{} {} ({}) - its mesh {} is not installed", PartTypeName(part), part->GetFormEditorID(), id, model));
                    }
                }
            }
            if (root.contains("actor") && root["actor"].is_object()) {
                if (const auto id = str(root["actor"], "headTexture"); !id.empty()) {
                    std::string why;
                    if (!IdentifierForm(id, why)) {
                        add(std::format("Skin Texture set {} - {}", id, why));
                    }
                }
            }
            if (root.contains("tintInfo") && root["tintInfo"].is_array()) {
                for (const auto& e : root["tintInfo"]) {
                    const auto tex = str(e, "texture");
                    const auto color = e.is_object() && e.contains("color") && e["color"].is_number() ? e["color"].get<std::int64_t>() : 0;
                    if (!tex.empty() && ((color >> 24) & 0xFF) != 0 && !DataFileExists(tex, "textures")) {  // shown layers only
                        add(std::format("Makeup / colour layer texture {} - not installed", tex));
                    }
                }
            }
            if (root.contains("overrides") && root["overrides"].is_array()) {
                for (const auto& node : root["overrides"]) {
                    const auto name = str(node, "node");
                    if (!node.is_object() || !node.contains("values") || !node["values"].is_array()) {
                        continue;
                    }
                    for (const auto& v : node["values"]) {
                        const auto tex = str(v, "data");
                        if (tex.size() > 4 && Lower(tex).ends_with(".dds") && !DataFileExists(tex, "textures")) {
                            add(std::format("Overlay texture on {} {} - not installed", name, tex));
                        }
                    }
                }
            }
            if (root.contains("faceTextures") && root["faceTextures"].is_array()) {
                for (const auto& e : root["faceTextures"]) {
                    if (const auto tex = str(e, "texture"); !tex.empty() && !DataFileExists(tex, "textures")) {
                        add(std::format("Face texture {} - not installed", tex));
                    }
                }
            }
            return out;
        }

        // 0.5.36: the newest own look file (stem) of an NPC record that has no actor loaded ("" = none).
        std::string OwnStemOfNpc(RE::TESNPC* a_npc)
        {
            auto file = a_npc && a_npc->GetFormID() < 0xFF000000 ? a_npc->GetFile(0) : nullptr;
            if (!file) {
                return {};
            }
            const auto local = file->IsLight() ? a_npc->GetFormID() & 0xFFF : a_npc->GetFormID() & 0xFFFFFF;
            const auto suffix = std::format("_{}_{:06X}", file->GetFilename(), local);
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
            return best;
        }
    }

    std::vector<std::vector<std::string>> MissingParts(const std::vector<RE::Actor*>& a_actors, const std::vector<RE::TESNPC*>& a_npcs)
    {
        std::vector<std::vector<std::string>> out(a_actors.size());
        const auto                            lf = LfFollowers();
        std::lock_guard                       lock(g_missingLock);
        for (std::size_t i = 0; i < a_actors.size(); ++i) {
            auto actor = a_actors[i];
            auto npc = actor ? actor->GetActorBase() : i < a_npcs.size() ? a_npcs[i] : nullptr;
            if (!npc) {
                continue;
            }
            // its look file: a Lazy Follower's RaceMenu preset, else this mod's own look file
            std::filesystem::path jslot;
            auto                  it = actor ? lf.find(actor->GetFormID()) : lf.end();
            if (it == lf.end()) {
                it = lf.find(npc->GetFormID());
            }
            if (it != lf.end() && !it->second.first.empty()) {
                jslot = PresetJslot(it->second.first);
            } else {
                std::string stem;
                if (actor) {
                    stem = OwnPresetName(actor);
                    std::lock_guard ownLock(g_ownLookLock);
                    if (!g_ownLookFiles.contains(OwnStem(stem))) {
                        stem.clear();
                    }
                } else {
                    stem = OwnStemOfNpc(npc);
                }
                if (stem.empty()) {
                    continue;
                }
                jslot = PresetJslot(stem);
            }
            std::error_code ec;
            const auto      time = std::filesystem::last_write_time(jslot, ec);
            if (ec) {
                continue;
            }
            const auto key = Lower(PathText(jslot));
            auto       cached = g_missingCache.find(key);
            if (cached == g_missingCache.end() || cached->second.first != time) {
                cached = g_missingCache.insert_or_assign(key, std::make_pair(time, MissingInLook(jslot))).first;
            }
            out[i] = cached->second.second;
            const auto who = std::format("{} [{:08X}]", npc->GetName() ? npc->GetName() : "?", actor ? actor->GetFormID() : npc->GetFormID());
            for (const auto& line : out[i]) {
                if (g_missingWarned.insert(who + line).second) {  // Plugin Status > Warning (once per run)
                    logger::warn("Missing part: {} - {} (look file {})", who, line, PathText(jslot.filename()));
                }
            }
        }
        return out;
    }

    namespace
    {
        // 0.4.257: the held actor's movement state for the log - animation Speed / Direction, IsMoving, current package.
        std::string MoveStateText(RE::Actor* a_actor)
        {
            float speed = 0.0f;
            float direction = 0.0f;
            a_actor->GetGraphVariableFloat("Speed", speed);
            a_actor->GetGraphVariableFloat("Direction", direction);
            auto package = a_actor->GetCurrentPackage();
            return std::format("animation speed {:.0f}, direction {:.2f}, IsMoving {}, package {:08X}", speed, direction,
                a_actor->IsMoving(), package ? package->GetFormID() : 0u);
        }

        // 0.4.257 (user 2026-12-02, video 02-23-12: Delphine walked in place from the menu's open, although the hold before
        // the menu logged 'stands still (animation speed 0)'): RaceSexMenu rebuilds the actor's whole 3D right after it
        // opens (DoReset3D(true) from SkyrimSE+95499B, every open) - a new animation graph, so the default idle set by
        // HoldStill is gone. Any thread: 0.3 s after a rebuild of the held session actor its graph goes to the default
        // idle again; its movement state is logged before, and 1 s / 3 s after.
        void IdleAfterRebuild(RE::ActorHandle a_actor)
        {
            std::thread([a_actor]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                SKSE::GetTaskInterface()->AddTask([a_actor]() {
                    auto actor = a_actor.get();
                    if (!actor || !g_active || actor != g_holdNpc.get()) {
                        return;
                    }
                    KeepBodyFromFace(actor.get());  // 0.5.104: the menu's own body colour gone again
                    const auto before = MoveStateText(actor.get());
                    const bool idle = actor->NotifyAnimationGraph("IdleForceDefaultState");
                    logger::info("RealMenu: {} 3D rebuilt in the menu ({}) - default idle {}", actor->GetDisplayFullName(), before,
                        idle ? "on" : "NOT taken");
                });
                for (int s : { 1, 2 }) {  // 1 s and 3 s after
                    std::this_thread::sleep_for(std::chrono::seconds(s));
                    SKSE::GetTaskInterface()->AddTask([a_actor, s]() {
                        auto actor = a_actor.get();
                        if (actor && g_active && actor == g_holdNpc.get()) {
                            logger::info("RealMenu: {} {} s after its rebuild in the menu: {}", actor->GetDisplayFullName(), s == 1 ? 1 : 3,
                                MoveStateText(actor.get()));
                        }
                    });
                }
            }).detach();
        }
    }

    void AfterReset3D(RE::Actor* a_actor)
    {
        if (g_slots && g_slots[1] && a_actor && reinterpret_cast<RE::Actor*>(g_slots[0]) == a_actor && (g_tintEdited || g_makeupChanged)) {
            WatchLiveTint();  // 0.4.151: after her rebuild (skee puts her saved tint file back) her session colours again
        }
        if (a_actor && g_holdNpc && a_actor == g_holdNpc.get().get()) {
            IdleAfterRebuild(a_actor->GetHandle());  // 0.4.257: open / race change rebuilds drop the default idle
        }
    }

    std::optional<std::pair<RE::FormID, bool>> OwnRaceSex(RE::TESNPC* a_npc)
    {
        const auto it = a_npc ? g_ownLooks.find(a_npc->GetFormID()) : g_ownLooks.end();
        if (it == g_ownLooks.end() || !it->second.race) {
            return std::nullopt;
        }
        return std::make_pair(it->second.race->GetFormID(), it->second.female);
    }

    // 0.5.97 (user video 2026-12-11 10-00-27, Lazy Follower Ciel: Erin > Breton > Done, then back to Erin in the next session =
    // Erin race defaults): a Lazy Follower on the race its preset was made for (<preset>.race.bak) and its record's sex gets
    // its look from before this mod's first save over its preset (SRMNPC_<preset>.jslot.bak = what Reset Lazy Follower puts
    // back; no backup = the preset was never saved over, it is the original). a_dds = its face colours backup (may not exist).
    bool LfOriginalLook(RE::Actor* a_npc, nlohmann::ordered_json& a_out, std::filesystem::path& a_dds)
    {
        auto       base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        const auto preset = base ? LfField(a_npc, "Preset") : std::string();
        if (preset.empty()) {
            return false;
        }
        std::string key;
        {
            std::ifstream in(RaceBackup(preset));
            std::getline(in, key);
        }
        key.erase(key.find_last_not_of(" \t\r\n") + 1);
        auto race = key.empty() ? nullptr : FormOfKey<RE::TESRace>(key);
        if (!race || a_npc->GetRace() != race) {
            return false;
        }
        if (const auto own = OwnLookOf(base); own && own->female != base->IsFemale()) {
            return false;  // not on its record's sex
        }
        auto jslot = SideFile(PresetJslot(preset), "bak");
        auto dds = SideFile(PresetDds(preset), "bak");
        std::error_code ec;
        if (!std::filesystem::exists(jslot, ec)) {
            jslot = PresetJslot(preset);  // never saved over by this mod: the preset itself
            dds = PresetDds(preset);
        }
        try {
            std::ifstream in(jslot);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            if (!root.is_object() || !root.contains("headParts")) {
                return false;
            }
            a_out = std::move(root);
            a_dds = dds;
            logger::info("RealMenu: {} - back on its Lazy Followers race {}: its original look from {}", a_npc->GetDisplayFullName(),
                race->GetFormEditorID(), PathText(jslot));
            return true;
        } catch (...) {
            return false;
        }
    }

    bool OwnLookInto(RE::Actor* a_npc, nlohmann::ordered_json& a_root, std::optional<std::uint32_t>& a_hairRgb)
    {
        auto base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        const auto own = base ? OwnLookOf(base) : nullptr;
        // 0.5.50-0.5.51 also gave a sibling race its own look - removed in 0.5.52 (user: warped face on Breton DZ, video 10-41-51)
        if (!own || !own->race || a_npc->GetRace() != own->race || base->IsFemale() != own->female || !a_root.is_object()) {
            return false;
        }
        if (!LfField(a_npc, "Preset").empty()) {
            return false;  // a Lazy Follower: its default look is its LF preset (Reset Lazy Follower)
        }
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
        // 0.5.71 (user video 2026-12-11 00-53-05, Delphine back on Breton: blonde hair): its colour form (5C5850) is not what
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
        const auto back = PutBackLostParts(base, own->parts);
        PrepareBakedHair(a_npc);  // its plugin hair parts again: its baked FaceGen hair for the rebuild
        bool       wait = false;
        const bool swaps = !HairSwapsFor(base, wait).empty();
        if ((back > 0 || swaps) && g_active) {
            RebuildLater("its plugin head parts put back (back on its plugin race)", true);
        }
        return back;
    }

    namespace
    {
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
    }

    void RebuildSessionNpcSoon(const char* a_why)
    {
        if (g_active) {
            RebuildLater(a_why, false);  // 0.25 s: skee preset synced, DoReset3D(true), live tint watched
        }
    }

    void ResetNpc(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base || g_active || a_npc->IsPlayerRef()) {
            return;
        }
        const std::string name = a_npc->GetDisplayFullName();
        if (!LfField(a_npc, "Preset").empty()) {
            RE::DebugNotification("ShowRaceMenu NPC: it is a Lazy Follower - use Reset Lazy Follower");
            logger::info("RealMenu: Reset NPC - {} [{:08X}] has a Lazy Followers preset, not reset", name, a_npc->GetFormID());
            return;
        }
        RaceSwitch::ForgetActor(a_npc->GetFormID(), "Reset NPC");  // 0.4.131: her other race / sex looks go too
        if (!OwnLookOf(base)) {  // 0.4.215: a base made from a template: the template's look
            RE::DebugNotification("ShowRaceMenu NPC: no original look kept for this NPC");
            logger::info("RealMenu: Reset NPC - no own look kept for {} [{:08X}] (base {:08X}: made while playing)", name, a_npc->GetFormID(), base->GetFormID());
            return;
        }
        logger::info("RealMenu: Reset NPC - {} [{:08X}] (base {:08X})", name, a_npc->GetFormID(), base->GetFormID());
        SkinTrace::Dump3D(a_npc, "Reset NPC (before)");  // 0.4.254: head vs body skin (oskin-structure.md 7.1)
        SkinTrace::Dump3DLater(a_npc->GetHandle(), "5 s after Reset NPC", 5000);
        if (a_npc->Is3DLoaded()) {
            RepaintPlayerFor(20, "Reset NPC");  // 0.4.177
        } else {  // 0.4.272 (user: reset without spawning her)
            logger::info("RealMenu: Reset NPC - {} is not loaded: reset without spawning, shown on its next 3D load", name);
        }
        // 0.5.15 (user: Reset NPC changed its OBody preset - ClearBody takes OBody's sliders + marker off, OBody then gives
        // it a new random preset): its OBody sliders from before its first edit (own look file), else as it has them now,
        // go back on after the clear
        auto obody = std::make_shared<nlohmann::ordered_json>(RaceSwitch::OBodyMorphs(a_npc));
        if (const auto own = OwnPresetName(a_npc); !own.empty()) {
            if (std::ifstream in(PresetJslot(own)); in) {
                const auto old = nlohmann::ordered_json::parse(in, nullptr, false);
                if (old.is_object() && old.contains("srmnpcOBody") && old["srmnpcOBody"].is_array()) {
                    *obody = old["srmnpcOBody"];
                }
            }
        }
        if (const auto own = OwnPresetName(a_npc); !own.empty()) {  // 0.4.98: her own preset (colours) goes too
            // 0.4.260: every version of it (one per Done; normally only the newest is left)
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
                g_ownTrusted.erase(preset);  // 0.4.259
                if (had) {
                    logger::info("RealMenu: Reset NPC - its own preset {} deleted", preset);
                }
            }
        }
        Logging::RescanSoon(3000);  // 0.4.91: Logging page lists show her new state
        const auto handle = a_npc->GetHandle();
        auto       chain = Papyrus::Chain::Make();
        // 0.4.105: no Disable / Enable (she blinked out and came back ~1.4 m away). 0.4.106 (user video 17-12-14: her
        // head went blue for a moment): the clean preset was loaded on her SHOWN head first (skee rebuilt it with no
        // tint file). Now like Reset Lazy Follower: her preset cleared and her own look put back with ONE rebuild in
        // place (record write + DoReset3D in the same task, as skee does); then the clean load (erases skee's sculpt /
        // custom morphs) with her own head parts and skee's rebuild of her held back, so nothing on screen changes.
        // 0.4.100: her paints (face / body / hand / feet overlay textures + colours = skee node overrides) go too.
        chain->Then([a_npc](Papyrus::Done d) {
            return Papyrus::CallStatic("NiOverride", "RemoveAllReferenceNodeOverrides", d, static_cast<RE::TESObjectREFR*>(a_npc));
        });
        chain->Then([base](Papyrus::Done d) { return Papyrus::CallStatic("CharGen", "ClearPreset", d, base); });
        // 0.4.149: her race / sex back + body sliders / transforms off first; 0.4.150: after a race / sex change the game
        // gets 1 s to finish the switch before her head data, the overlay clear and the rebuild.
        auto switched = std::make_shared<std::atomic<bool>>(false);
        chain->Then([handle, base, switched, obody](Papyrus::Done d) {
            SKSE::GetTaskInterface()->AddTask([handle, base, switched, obody, d]() {
                if (auto actor = handle.get()) {
                    *switched = RestoreOwnRaceAndBody(actor.get(), base);
                    const auto put = RaceSwitch::PutOBodyMorphs(actor.get(), *obody);  // 0.5.15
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
                ClearRaceOverlay(base, "Reset NPC");  // 0.4.150: else a runtime head with no FaceGen tint
                const bool ok = RestoreOwnLook(base);
                ReattachTemplateFace(base, "Reset NPC");  // 0.4.215: her head is her template's again
                // 0.4.175: her plugin name back on the record (kept in the save)
                if (auto it = g_ownLooks.find(base->GetFormID()); it != g_ownLooks.end() && !it->second.name.empty()) {
                    const char* now = base->GetFullName();
                    if (!now || it->second.name != now) {
                        logger::info("RealMenu: Reset NPC - record name '{}' -> '{}' (its plugin's)", now ? now : "", it->second.name);
                        base->fullName = it->second.name;
                        base->AddChange(RE::TESNPC::ChangeFlags::kFullName);
                    }
                }
                if (actor) {
                    RaceSwitch::ErinReverify(actor.get(), "Reset NPC");  // 0.4.188: her race leftovers are gone now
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
                auto npc = handle.get();  // 0.4.146: her handle, not a pointer (she may unload during the wait)
                if (!npc) {
                    RemoveCleanPreset(clean);  // 0.4.207
                    return false;
                }
                g_holdResetOf = id;  // released in the task below, whatever the load did
                // 0.4.232 (user video 2026-11-28 16-35-15: body paint stayed after Reset, grey in RaceMenu): flag 1 =
                // overrides - skee's ApplyPreset first removes ALL her node overrides and reverts her paint shapes (after
                // her rebuild, which the earlier RemoveAllReferenceNodeOverrides + revert came before); the clean preset adds none
                if (!Papyrus::CallStatic("CharGen", "LoadCharacterEx", d, npc.get(), npc->GetRace(), RE::BSFixedString(clean), std::int32_t(1))) {
                    RemoveCleanPreset(clean);  // 0.4.207
                    return false;
                }
                return true;
            });
            chain->Then([base, clean](Papyrus::Done d) {
                RemoveCleanPreset(clean);  // 0.4.207: loaded (LoadCharacterEx has returned)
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
                        RaceSwitch::ErinReverify(npc.get(), "Reset NPC, before the last rebuild");  // 0.4.188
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
        // 0.4.100: overlay nodes already on her 3D shown blank again (their overrides are gone).
        // 0.4.272: only on a loaded 3D (no nodes to revert otherwise; her next 3D is built without the removed overrides)
        chain->Then([handle](Papyrus::Done d) {
            auto npc = handle.get();
            return npc && npc->Is3DLoaded() && Papyrus::CallStatic("NiOverride", "RevertOverlays", d, static_cast<RE::TESObjectREFR*>(npc.get()));
        });
        chain->Then([handle](Papyrus::Done d) {
            auto npc = handle.get();
            return npc && npc->Is3DLoaded() && Papyrus::CallStatic("NiOverride", "RevertHeadOverlays", d, static_cast<RE::TESObjectREFR*>(npc.get()));
        });
        chain->ThenDo([name]() {
            logger::info("RealMenu: Reset NPC - {} done (3D rebuilt)", name);
            SKSE::GetTaskInterface()->AddTask([name]() { RE::DebugNotification(std::format("ShowRaceMenu NPC: {} reset", name).c_str()); });
        });
        chain->Run();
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
                    if (!base || !now || preset.empty() || LfSaved(presets)) {
                        continue;  // a preset this plugin wrote over is her look from later - not the original's race question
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
                    if (fits.empty() || fits.contains(now)) {
                        continue;  // her race fits her preset (or the preset says nothing)
                    }
                    // which of them: kept before the first edit > the preset's own race > the save's kept look of one of
                    // them > the one named like her race now (NordRace -> 00UBE_NordRace)
                    RE::TESRace* race = nullptr;
                    std::string  from;
                    if (std::string key; ReadFile(RaceBackup(preset), key)) {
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
                    logger::info("RealMenu: old save (no preset files in it) - {} [{:08X}] race {} -> {} ({}): its preset {} is made for it",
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
                    // 0.4.173 (user: her OBody body did not come back): her whole preset again on the new race, like Reset
                    // Lazy Follower (paints, body morphs / OBody, transforms), and her Erin skin if she has an Erin preset
                    ReapplyLook(actor, preset);
                    RaceSwitch::LoadErinSkinLater(actor, presets.second, "old save");
                }
            });
        }).detach();
    }

    namespace
    {
        // 0.5.39: worn items a toggle hotkey took off - whose, and which (main thread). 0.5.45: one for Outfit Toggle, one
        // for Helmet Toggle.
        struct TakenOff
        {
            RE::ActorHandle                 actor;
            std::vector<RE::TESObjectARMO*> items;
        };
        TakenOff g_outfit;
        TakenOff g_helmet;

        // 0.5.40 (user video 2026-12-10 05-09-07: nothing came off - log 'outfit off (5 piece(s))'): RaceMenu pauses the
        // game, so the equip change waited for the actor's next update. Its model is redrawn now (flag kModel + the game's
        // Update3DModel, as RebuildHead does for the head).
        void ShowEquipChange(RE::Actor* a_actor)
        {
            auto process = a_actor ? a_actor->GetActorRuntimeData().currentProcess : nullptr;
            if (!process || !process->middleHigh) {
                return;
            }
            process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kModel);
            process->Update3DModel(a_actor);
        }
    }

    namespace
    {
        // 0.5.96 (user 2026-12-11: a frozen actor should be let go when you go to a new cell): the area the player is in - its
        // interior cell, else its worldspace (walking over exterior cell borders is the same area). 0 = none.
        RE::FormID PlayerArea()
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            auto cell = player ? player->GetParentCell() : nullptr;
            if (!cell) {
                return 0;
            }
            if (cell->IsInteriorCell()) {
                return cell->GetFormID();
            }
            auto world = player->GetWorldspace();
            return world ? world->GetFormID() : cell->GetFormID();
        }

        RE::FormID g_freezeArea = 0;  // 0.5.96: the area the freezes were made in (main thread)

        // 0.5.96: every actor frozen with the hotkey let go (the hold RaceMenu keeps on its actor stays). Main thread.
        void ReleaseFrozen(std::string_view a_why)
        {
            if (g_frozen.empty()) {
                return;
            }
            int released = 0;
            for (const auto id : g_frozen) {
                auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!actor || (g_active && g_holdNpc && g_holdNpc.get().get() == actor)) {
                    continue;
                }
                HoldFn::ClearKeepOffsetFromActor(actor);
                HoldFn::SetDontMove(actor, false);
                ++released;
            }
            logger::info("RealMenu: {} actor(s) frozen with the hotkey let go ({})", released, a_why);
            g_frozen.clear();
            SyncFrozenShown();
        }

        // 0.5.96: the player entered a cell - another area (interior <-> exterior, another interior or worldspace) lets the
        // frozen actors go.
        class FreezeCellSink : public RE::BSTEventSink<RE::BGSActorCellEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::BGSActorCellEvent* a_event, RE::BSTEventSource<RE::BGSActorCellEvent>*) override
            {
                if (a_event && a_event->flags.get() == RE::BGSActorCellEvent::CellFlag::kEnter) {
                    SKSE::GetTaskInterface()->AddTask([]() {
                        const auto area = PlayerArea();
                        if (!g_frozen.empty() && area != 0 && area != g_freezeArea) {
                            ReleaseFrozen("you went to another area");
                        }
                        g_freezeArea = area;
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    // 0.5.39 (user 2026-12-10: 'hard to target the NPC because they keep walking'): Freeze NPC Toggle hotkey - the same
    // hold RaceMenu NPC uses at open (move goal = its own spot + DontMove, idle action stopped, default idle), kept until
    // the key is pressed again on it (a RaceMenu session on it does not let it go). Main thread. True = frozen now.
    bool IsFrozen(RE::FormID a_ref)
    {
        std::lock_guard lock(g_frozenLock);
        return g_frozenShown.contains(a_ref);
    }

    bool ToggleFreeze(RE::Actor* a_npc)
    {
        if (!a_npc || a_npc->IsPlayerRef()) {
            return false;
        }
        const auto id = a_npc->GetFormID();
        if (g_frozen.erase(id) > 0) {
            SyncFrozenShown();  // 0.5.107
            if (g_holdNpc && g_holdNpc.get().get() == a_npc && g_active) {
                logger::info("RealMenu: {} unfrozen - RaceMenu still holds it until the menu closes", a_npc->GetDisplayFullName());
                return false;
            }
            HoldFn::ClearKeepOffsetFromActor(a_npc);
            HoldFn::SetDontMove(a_npc, false);
            logger::info("RealMenu: {} unfrozen (Freeze NPC Toggle hotkey) - its AI moves it again", a_npc->GetDisplayFullName());
            return false;
        }
        StandUp(a_npc);
        if (auto process = a_npc->GetActorRuntimeData().currentProcess) {
            process->StopCurrentIdle(a_npc, true);
        }
        a_npc->NotifyAnimationGraph("IdleForceDefaultState");
        const RE::ActorHandle self = a_npc->GetHandle();
        const RE::NiPoint3    zero{ 0.0f, 0.0f, 0.0f };
        HoldFn::KeepOffsetFromActor(a_npc, self, zero, zero, 20.0f, 10.0f);
        HoldFn::SetDontMove(a_npc, true);
        g_frozen.insert(id);
        SyncFrozenShown();  // 0.5.107
        g_freezeArea = PlayerArea();  // 0.5.96: let go when you go to another area
        static FreezeCellSink sink;
        static bool           listening = false;
        if (auto player = RE::PlayerCharacter::GetSingleton(); player && !std::exchange(listening, true)) {
            Addr::PlayerCellEvents(player)->AddEventSink(&sink);  // 0.5.116: +0x2E0 on 1.7.104
        }
        logger::info("RealMenu: {} frozen (Freeze NPC Toggle hotkey) - move goal = its own spot + DontMove", a_npc->GetDisplayFullName());
        return true;
    }

    namespace
    {
        // 0.5.45: what a_taken holds goes back on its actor. Main thread.
        void PutBack(TakenOff& a_taken, std::string_view a_what, std::string_view a_why)
        {
            auto actor = a_taken.actor.get();
            auto equip = RE::ActorEquipManager::GetSingleton();
            if (actor && equip && !a_taken.items.empty()) {
                for (auto armor : a_taken.items) {
                    equip->EquipObject(actor.get(), armor, nullptr, 1, nullptr, false, false, false, true);  // not queued: the menu pauses the game
                }
                ShowEquipChange(actor.get());  // 0.5.40
                logger::info("RealMenu: {} - {} back on ({} piece(s), {})", actor->GetDisplayFullName(), a_what, a_taken.items.size(), a_why);
            }
            a_taken.actor.reset();
            a_taken.items.clear();
        }

        // 0.5.39 / 0.5.45: the menu's actor (the NPC in a session, else you) takes off its worn playable armor that a_pick
        // accepts, or puts back what this toggle took off. Main thread. True = off now.
        // 0.5.98: a_npcOnly = a non-playable piece counts too when it accepts it (Serana's hood is not playable)
        bool ToggleWorn(TakenOff& a_taken, std::string_view a_what, const std::function<bool(RE::TESObjectARMO*)>& a_pick,
            const std::function<bool(RE::TESObjectARMO*)>& a_npcOnly = {})
        {
            auto actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
            auto equip = RE::ActorEquipManager::GetSingleton();
            if (!actor || !equip) {
                return false;
            }
            if (a_taken.actor && a_taken.actor.get().get() == actor.get() && !a_taken.items.empty()) {
                PutBack(a_taken, a_what, "hotkey");
                return false;
            }
            PutBack(a_taken, a_what, "another actor");  // a different actor's pieces back on first
            std::vector<RE::TESObjectARMO*> worn;
            for (auto& [object, data] : actor->GetInventory([](RE::TESBoundObject& a_o) { return a_o.IsArmor(); })) {
                auto armor = object ? object->As<RE::TESObjectARMO>() : nullptr;
                const bool playable = armor && armor->GetPlayable() && armor->GetName() && *armor->GetName();
                if (armor && data.second && data.second->IsWorn() && (playable || (a_npcOnly && a_npcOnly(armor))) && a_pick(armor)) {
                    worn.push_back(armor);
                }
            }
            for (auto armor : worn) {
                equip->UnequipObject(actor.get(), armor, nullptr, 1, nullptr, false, false, false, true);  // not queued: the menu pauses the game
            }
            ShowEquipChange(actor.get());  // 0.5.40
            a_taken.actor = actor->GetHandle();
            a_taken.items = std::move(worn);
            logger::info("RealMenu: {} - {} off ({} piece(s), hotkey)", actor->GetDisplayFullName(), a_what, a_taken.items.size());
            return !a_taken.items.empty();
        }
    }

    // 0.5.39 (user 2026-12-10): Outfit Toggle hotkey while RaceMenu is open - every playable worn armor piece off / back on.
    bool ToggleOutfit()
    {
        return ToggleWorn(g_outfit, "outfit", [](RE::TESObjectARMO*) { return true; });
    }

    // 0.5.45 (user 2026-12-10): Helmet Toggle hotkey while RaceMenu is open - worn pieces on the head slots (head, hair,
    // circlet, ears: helmets, hoods, circlets) off / back on.
    // 0.5.98 (user 2026-12-11: a hood did not count - Serana's DLC1SeranaHood is NOT playable, the toggle took playable pieces
    // only): a non-playable head piece counts when it has the game's head keyword ArmorHelmet (0006C0EE) or ClothingHead
    // (0010CD11) - not wigs / skin pieces on the same slots, which have neither.
    bool ToggleHelmet()
    {
        using S = RE::BGSBipedObjectForm::BipedObjectSlot;
        return ToggleWorn(
            g_helmet, "helmet",
            [](RE::TESObjectARMO* a_armor) {
                return a_armor->HasPartOf(S::kHead) || a_armor->HasPartOf(S::kHair) || a_armor->HasPartOf(S::kCirclet) || a_armor->HasPartOf(S::kEars);
            },
            [](RE::TESObjectARMO* a_armor) {
                for (std::uint32_t i = 0; a_armor->keywords && i < a_armor->numKeywords; ++i) {
                    if (auto kw = a_armor->keywords[i]; kw && (kw->GetFormID() == 0x0006C0EE || kw->GetFormID() == 0x0010CD11)) {
                        return true;
                    }
                }
                return false;
            });
    }

    // 0.5.39: what Outfit Toggle / Helmet Toggle took off goes back on (RaceMenu closing). Main thread.
    void RestoreOutfit(std::string_view a_why)
    {
        PutBack(g_helmet, "helmet", a_why);
        PutBack(g_outfit, "outfit", a_why);
    }
}
