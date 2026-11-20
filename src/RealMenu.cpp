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
// code patches (kSkeePatches). RaceMenu's Papyrus plugins get the NPC like UIExtensions' cosmetic menu sends it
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
#include "HairPos.h"
#include "Profile.h"
#include "Papyrus.h"
#include "RaceSwitch.h"
#include "Logging.h"
#include "SkinTrace.h"
#include "Tint.h"

#include <Windows.h>
#include <MinHook.h>

#include <cmath>
#include <filesystem>
#include <array>
#include <fstream>
#include <optional>
#include <thread>

namespace RealMenu
{
    namespace
    {
        constexpr std::uintptr_t kPlayerGlobal = 0x31874F8;        // PlayerCharacter* singleton (Address Library 403521)
        constexpr std::uintptr_t kBuildNpcTints = 0x3C17B0;        // (TESNPC*, BSTArray<TintMask*>* out)
        constexpr bool           kProfileFreezes = false;          // true: Profile.cpp samples long frames of a session (log 'Profile:')
        constexpr std::uintptr_t kUpdatePlayerTints = 0x954AE0;    // re-renders the player's face tint
        constexpr std::size_t    kTintList = 0xB18;                // PlayerCharacter tint masks (AE)
        // 0.4.151: her own tint texture, made like the NPC head build 42BD90 does (42C1E8-42C27B, static RE 2026-11-19).
        constexpr const char*    kUpdatePlayerTintsBytes = "4053" "4883EC50" "48C7442420FEFFFFFF";  // 954AE0 start
        constexpr std::uintptr_t kTintListOf = 0x72CB20;           // (tint list holder +0xB18) -> BSTArray<TintMask*>*
        constexpr std::uintptr_t kApplyMasks = 0x435110;           // ApplyMasksToRenderTarget(list, NiSourceTexture* target)
        constexpr const char*    kApplyMasksBytes = "4053" "55" "56" "57" "4154" "4155" "4156" "4157" "4881EC";  // 435110 start (0.4.153)
        constexpr std::uintptr_t kNewSourceTexture = 0xD2F140;     // (const BSFixedString* name) -> new NiSourceTexture
        constexpr std::uintptr_t kNewTintTarget = 0xE48190;        // (renderer, width, height) -> render texture data
        constexpr std::uintptr_t kTintRenderer = 0x32887C0;        // the renderer object 42C209 passes
        constexpr std::uintptr_t kTintWidth = 0x328C024;           // u32 face tint width (42C203)
        constexpr std::uintptr_t kTintHeight = 0x328C028;          // u32 face tint height (42C1FC)
        constexpr std::size_t    kTexRenderData = 0x48;            // NiSourceTexture -> render texture data (42C215)
        constexpr std::int32_t   kSkinToneType = 6;                // tint type Skin Tone (RaceMenu.psc LoadDefaultTypes slot 0)
        constexpr std::uintptr_t kSkeeExportTintRun = 0xC6F30;      // skee64 0.4.20 SKSETaskExportTintMask::Run
        constexpr const char*    kSkeeExportTintBytes = "48895c2410574883ec50";
        // skee64 0.4.20 g_presetInterface (+8 SimpleLock, +0x18 mapped preset list head: node +0x10 TESNPC*, +0x18
        // PresetData*; PresetData +4 hairColor), its SimpleLock::Lock, and a code ref checked first (LoadCharacterEx
        // lea rcx, g_presetInterface; call AssignMappedPreset).
        constexpr std::uintptr_t kSkeePresetInterface = 0x238470;
        constexpr std::uintptr_t kSkeeLock = 0x149FE0;
        constexpr std::uintptr_t kSkeePresetRef = 0xF0224;
        constexpr const char*    kSkeePresetRefBytes = "488d0d45821400e8405cf8ff";
        constexpr const char*    kSkeeLockBytes = "48895c2418564883ec20";
        // skee64 0.4.20 PresetInterface::SaveJsonPreset(this, path, Actor*) - returns true on error.
        constexpr std::uintptr_t kSkeeSaveJsonPreset = 0x77130;
        constexpr const char*    kSkeeSaveJsonBytes = "48895c24085556574154415541564157";
        constexpr std::size_t    kShadowSize = 0xC00;              // > every player-only offset the menu uses (0xBE5)
        constexpr std::uintptr_t kOpenLoadSliders = 0x951375;      // ProcessMessage (open): call LoadSliders 956340
        constexpr std::uintptr_t kReloadLoadSliders = 0x9515EF;    // (reference, 0.4.67 hooks the entry) 9514B0: call LoadSliders(menu, 0, 0)
        constexpr std::uintptr_t kReloadLoadSliders2 = 0x953B94;   // 953Bxx (next to race change 953B51): call LoadSliders(menu, 0, 0)
        constexpr std::uintptr_t kRaceLoadSliders = 0x953B51;      // same function, race slider "changed": LoadSliders(menu, race, 1)
        constexpr std::uintptr_t kLoadSliders = 0x956340;
        constexpr std::uintptr_t kApplyJump = 0x959CD1;            // LoadSliders' last loop: `ja` past one slider's apply
        constexpr const char*    kApplyJumpBytes = "0f8720010000";  // ja 0x959DF7
        constexpr const char*    kApplySkipBytes = "e92101000090";  // jmp 0x959DF7; nop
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

        // skee64.dll 0.4.20 (RaceMenu 0.4.20) code that reads PlayerCharacter-only data off its g_thePlayer (scan of
        // skee64.dll, re-notes "skee player reads"). Race reads (+0xB40, skee's `player->race`: extra slider list,
        // head part set, morph slider callbacks) get the NPC's own race offset for the session - 0.4.1 read past the
        // NPC there and skee added none of its extra ("*") sliders. SaveJsonPreset: the "actor == player -> its tint
        // masks (+0xB18)" branch becomes a jump past it; ApplyPresetData's same branch too (0.4.49, preset load crash).
        struct CodePatch
        {
            std::uint32_t rva;
            const char*   bytes;       // original
            std::uint8_t  dispOffset;  // race read: where its disp32 is (0 = fixed replacement below)
            const char*   with;        // fixed replacement, same size
        };
        constexpr CodePatch kSkeePatches[] = {
            { 0x08DA49, "488b81400b0000", 3, nullptr },       // mov rax, [rcx+0xB40]
            { 0x08DBBE, "488bb9400b0000", 3, nullptr },       // mov rdi, [rcx+0xB40]
            { 0x08E91C, "4d8b8424400b0000", 4, nullptr },     // mov r8, [r12+0xB40] (GetSex hook: head part set)
            { 0x0BE0A9, "488b93400b0000", 3, nullptr },       // mov rdx, [rbx+0xB40] (FaceMorphInterface::LoadSliders)
            { 0x120734, "4d8b80400b0000", 3, nullptr },       // mov r8, [r8+0xB40]
            { 0x121EFF, "4d8b80400b0000", 3, nullptr },       // mov r8, [r8+0xB40]
            { 0x0774B5, "0f85d4000000", 0, "e9d500000090" },  // jne -> jmp past the player tint branch
            { 0x076847, "756e", 0, "eb6e" },                  // ApplyPresetData: jne -> jmp past player->tintMasks writes
        };

        // Modules whose data may hold the player global's address (pointed at the NPC slot for the session).
        constexpr std::array<const wchar_t*, 2> kRefModules{ L"skee64.dll", L"FUCK.dll" };
        constexpr const char*                   kOriginalModEvent = "SRMNPC_RealSendModEvent";  // skse.SendModEvent kept under this name
        constexpr const char*                   kOriginalLoadPreset = "SRMNPC_RealLoadPreset";  // skse.plugins.CharGen.LoadPreset kept under this name

        std::uintptr_t*              g_slots = nullptr;  // [0] NPC, [1] shadow block - within 2 GB of the exe
        bool                         g_checked = false;  // sites verified (once)
        bool                         g_ok = false;
        std::vector<std::int32_t>    g_original;         // original disp32 per site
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
        std::map<void*, std::string>              g_texOrig;       // session: tint entry with a new texture -> its original path
        bool                                      g_makeupChanged = false;  // session: a Makeup texture was picked
        bool                                      g_tintFileWritten = false;  // End: her tint .dds was exported (0.4.60)
        std::atomic<bool>                         g_tintEdited{ false };    // session: a colour slider / picker was used (0.4.51)
        std::array<std::byte, 0x18>               g_skinTone{};             // session: her last Skin Tone tint entry (0.4.52)
        bool                                      g_hasSkinTone = false;
        bool                                      g_bodyTintLogged = false;  // session: body colour logged (0.4.57)
        RE::BGSColorForm*                         g_playerHairAtOpen = nullptr;  // the player's own hair colour form at open
        RE::ActorHandle   g_npc;
        std::byte*        g_shadow = nullptr;  // kept after the session (its tint list is the NPC's edited one)
        RE::NiPointer<RE::NiSourceTexture> g_ownTint;  // 0.4.151: session: her own face tint texture (RenderOwnTint)
        // 0.4.164: her weight (0..1) her face's neck was last morphed / built for - set at open, after each Weight step and
        // after a preset load (skee rebuilds her head for the preset's weight). Used for the menu's first (FLT_MAX) delta.
        float g_neckWeight = 0.0f;
        bool g_holdRepaint = false;  // 0.4.159: main thread - while skee exports her face tint at Done, the player's repaint waits
        RE::TESRace*      g_shadowRace = nullptr;  // 0.4.119: race + sex the shadow tint list was built for
        bool              g_shadowFemale = false;
        RE::TESRace*      g_openRace = nullptr;  // 0.4.141: her race + sex when the session opened
        bool              g_openFemale = false;
        bool              g_presetLoaded = false;  // 0.4.142: a preset was loaded in this session (Presets tab / RaceSwitch)
        std::atomic<std::int32_t> g_erinSkin{ -1 };  // Erin skin number set in this session (-1 = none)
        std::string                g_lfPreset;       // her RaceMenu preset name: Lazy Followers' "Preset" or our own (0.4.98), "" = none
        std::string                g_ownPreset;      // 0.4.98: our own preset name for a default NPC ("" = LF NPC / none possible)
        bool                       g_ownPresetNew = false;  // 0.4.98: this session's Done made her own preset (stub written)
        std::atomic<bool>          g_sessionEdited{ false };   // 0.4.102: any slider / part / paint / colour / preset change
        std::chrono::steady_clock::time_point g_openedAt;      // 0.4.102: the menu opened (its own setup calls come first)
        std::mutex                      g_ownLookLock;
        std::unordered_set<std::string> g_ownLookFiles;  // 0.4.98: own presets on disk (names)
        std::unordered_set<std::string> g_ownLookApplied;  // 0.4.98: own presets put on their NPC since the last game load
        std::vector<std::uint32_t> g_tintsAtOpen;     // the tint list's colours when the session opened (ARGB)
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
                logger::info("RealMenu: label {} = '{}' for her race (was '{}')", l.setting, want, l.before ? l.before : "");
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
                    logger::error("RealMenu: game {} - game address {:X} (1.6.1170) not found in this build's Address Library - not patching",
                        version.string("."sv), rva);
                    return false;
                }
            }
            if (!g_slots) {
                logger::error("RealMenu: no pointer slots (trampoline)");
                return false;
            }
            for (const auto& s : kSites) {
                const auto addr = Addr::Game(s.rva);
                const auto want = Hex(s.bytes);
                // 0.4.169: the instruction bytes before the displacement (the displacement itself differs per build;
                // that it reaches the player global is checked next)
                if (want.size() != s.size || std::memcmp(reinterpret_cast<const void*>(addr), want.data(), s.dispOffset) != 0) {
                    logger::error("RealMenu: bytes differ at {:X} - not patching", s.rva);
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
            }
            g_ok = true;
            logger::info("RealMenu: {} player reads checked", std::size(kSites));
            return true;
        }

        // Points every site at its slot (a_on) or back at the player global.
        void PatchSites(bool a_on)
        {
            for (std::size_t i = 0; i < std::size(kSites); ++i) {
                const auto&  s = kSites[i];
                const auto   addr = Addr::Game(s.rva);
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

        // Once: skee64.dll's code at every kSkeePatches row is what the table expects (else none is patched).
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
            for (const auto& p : kSkeePatches) {
                const auto want = Hex(p.bytes);
                if (std::memcmp(reinterpret_cast<const void*>(module + p.rva), want.data(), want.size()) != 0) {
                    logger::warn("RealMenu: skee64 code differs at +{:X} (not RaceMenu 0.4.20?) - skee keeps reading the player's race", p.rva);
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
            for (const auto& p : kSkeePatches) {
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
            for (auto& object : g_rmScripts) {
                auto target = object ? object->GetProperty("_targetActor") : nullptr;
                auto targetBase = object ? object->GetProperty("_targetActorBase") : nullptr;
                if (target && targetBase) {
                    RE::BSScript::PackValue(target, a_actor);
                    RE::BSScript::PackValue(targetBase, base);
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
        void                     ApplyMakeup(bool a_color, const std::string& a_value, std::int32_t a_code);
        // One tintInfo entry of a preset the menu loaded (0.4.141: + its index in the saving actor's list).
        struct PresetTint
        {
            std::uint32_t color = 0;
            std::string   texture;
            int           index = -1;  // -1 = none
        };
        void                     ApplyPresetTints(const std::vector<PresetTint>& a_tints);
        void                     SyncMappedFace(RE::TESNPC* a_npc);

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
            logger::info("RealMenu: {} - her race overlay ({}, overlay parts {}) cleared: her own head parts are used", a_when,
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
        std::vector<SkinTrace::Tint> SessionTintInfo();

        // Main thread: Hair Color picker on her (0.4.37). Her hair colour becomes a colour form of ours (one per NPC,
        // reused) - never RaceMenu's 0x801 form, which is the player's custom hair colour. Kept on close by SaveHairColor.
        void ApplyHairColor(const std::string& a_value)
        {
            auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            auto base = npc ? npc->GetActorBase() : nullptr;
            if (!base || !base->headRelatedData) {
                logger::info("RealMenu: Hair Color picker - she has no head data, ignored");
                return;
            }
            std::int64_t value = 0;
            try {
                value = std::stoll(a_value);
            } catch (...) {
                return;
            }
            static std::map<RE::TESNPC*, RE::BGSColorForm*> forms;
            auto& form = forms[base];
            if (!form) {
                auto factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::BGSColorForm>();
                form = factory ? factory->Create() : nullptr;
                if (!form) {
                    logger::warn("RealMenu: Hair Color picker - no colour form made");
                    return;
                }
                logger::info("RealMenu: Hair Color picker - her own colour form {:08X}", form->GetFormID());
            }
            const auto c = static_cast<std::uint32_t>(value);
            form->color.red = static_cast<std::uint8_t>(c >> 16);
            form->color.green = static_cast<std::uint8_t>(c >> 8);
            form->color.blue = static_cast<std::uint8_t>(c);
            form->color.alpha = 0;
            base->headRelatedData->hairColor = form;
            ColoursSoon(false, false, true);  // 0.4.71: once per frame (was npc->UpdateHairColor() per event)
        }


        // Script slider callbacks whose script edits the player whatever the target (Erin hair / horn / circlet, glow
        // eyes). 0.4.147: moved here from Panel.cpp (cosmetic panel removed).
        constexpr std::array<std::string_view, 4> kPlayerOnlySliders{ "ChangeErinHair", "ChangeErinHorn", "ChangeErinCirclet", "ChangeGlowEyes" };

        // a_callback is one of kPlayerOnlySliders.
        bool PlayerOnlyScriptSlider(std::string_view a_callback)
        {
            return std::ranges::any_of(kPlayerOnlySliders, [&](std::string_view a_p) { return a_callback.starts_with(a_p); });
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
                chargen.Invoke(kOriginalLoadPreset, a_params.retVal, a_params.args, a_params.argCount);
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
                    ApplyPresetTints(list);
                    if (!path.empty()) {
                        ApplySwitchTextures(path);  // 0.4.127: after the colours (they match by the original texture)
                        RestorePresetParts(path);
                    }
                    // 0.4.142 (user: Lina's head shape not the same on Ciel): skee's head build copies her MAPPED preset's
                    // face morphs back onto her (UsePreprocessedHead, skee source) - the loaded preset's went at the
                    // rebuild 0.5 s later and Done saved her old ones. Her new face morphs / parts / weight go into it.
                    g_presetLoaded = true;
                    if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                        ClearRaceOverlay(npc->GetActorBase(), "preset loaded");  // 0.4.143: before skee's rebuild 0.5 s later
                        SyncMappedFace(npc->GetActorBase());
                        // 0.4.164 (neck gap after Lina + Weight on Nord): skee's rebuild builds her neck for the preset's
                        // weight - the first Weight step's delta must start there, not at the weight she had at open.
                        if (auto nb = npc->GetActorBase()) {
                            g_neckWeight = nb->weight / 100.0f;
                        }
                        logger::info("RealMenu: preset loaded - her face morphs / weight copied into skee's preset in memory (neck weight {:.2f})",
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
                logger::warn("RealMenu: RaceSex Menu's skse.plugins.CharGen not found - preset tints not put on her");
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
            logger::info("RealMenu: CharGen.LoadPreset wrapped (a loaded preset's colours go onto her)");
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
            logger::info("RealMenu: skse.SendModEvent wrapped (colour events + player-only script sliders dropped)");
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
            logger::info("RealMenu: her bHeadTrackSpine / IsNPC back to {} / {}", g_spineAtOpen, g_isNpcAtOpen);
            g_spineAtOpen = -1;
            g_isNpcAtOpen = -1;
        }

        // A shadow block whose tint list (+0xB18) is the NPC's: the game's NPC tint builder fills it from her race's
        // tint options and her own tint layers.
        std::byte* MakeShadow(RE::TESNPC* a_npc)
        {
            auto block = static_cast<std::byte*>(RE::malloc(kShadowSize));
            std::memset(block, 0, kShadowSize);
            auto list = new (block + kTintList) RE::BSTArray<void*>();
            REL::Relocation<void (*)(RE::TESNPC*, RE::BSTArray<void*>*)> build{ Addr::Game(kBuildNpcTints) };
            build(a_npc, list);
            logger::info("RealMenu: NPC tint list built - {} masks", list->size());
            return block;
        }

        void RebuildShadowTints(std::string_view a_why, bool a_force = false);
        void RepaintPlayerTint();  // 0.4.159
        void SaveErinSkin(RE::Actor* a_npc);
        void SaveTints(RE::Actor* a_npc);
        void SaveHairColor(RE::Actor* a_npc);
        void SaveLook(RE::Actor* a_npc);
        void AddSkeeOverlays(RE::Actor* a_npc);
        void StartOwnPreset();
        void FinishOwnPreset(RE::Actor* a_npc);
        void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why);
        void SyncMappedFace(RE::TESNPC* a_npc);
        void WatchLiveTint();
        void ApplyBodyTint(RE::Actor* a_npc);
        void ReapplyPaints(RE::Actor* a_npc);
        void ReapplyPaintsLater(RE::Actor* a_npc);
        void LogColourStats();
        void PlayerTintsBeforeOpen();
        void PlayerTintsAfterOpen();
        void SessionPlayerTintsKeep();
        void SessionPlayerTintsBack();
        void WatchFreshTint(RE::Actor* a_npc, const std::string& a_preset);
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

        // Main thread: everything back to the player.
        void End()
        {
            if (!g_active.exchange(false)) {
                return;
            }
            if (auto npc = SessionNpc(); npc && g_opened) {
                const auto tints = SessionTintInfo();
                SkinTrace::Log(npc.get(), "Done pressed (before save)", &tints);  // 0.4.85
                SaveTints(npc.get());  // needs the redirects (her face, skee's g_thePlayer): before they are undone
                ApplyBodyTint(npc.get());  // her body = the session's Skin Tone (0.4.51)
                SaveHairColor(npc.get());
            }
            PatchSites(false);
            RestoreRefs();
            PatchSkeeCode(false);
            RestoreRaceLabels();  // 0.4.83
            g_slots[0] = 0;
            g_slots[1] = 0;
            g_ownTint.reset();  // 0.4.151: her face keeps its own reference until her rebuild
            SKSE::ModCallbackEvent restore{ "RSMDT_SendRestore", "", 0.0f, nullptr };
            SKSE::GetModCallbackEventSource()->SendEvent(&restore);
            SetRaceMenuTarget(RE::PlayerCharacter::GetSingleton());  // RaceMenu.psc ignores RSMDT_SendRestore (0.4.25)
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
            if (auto npc = SessionNpc()) {
                RestoreHeadVars(npc.get());
                if (g_opened) {
                    SaveLook(npc.get());  // redirects undone: skee sees her as an NPC (no player tints)
                }
                SaveErinSkin(npc.get());  // before her 3D reload: Lazy Followers applies the preset again
                AddSkeeOverlays(npc.get());  // 0.4.97: skee re-adds her face paint on the rebuild below (and later 3D loads)
                if (g_opened) {
                    SyncMappedFace(npc->GetActorBase());  // the rebuild keeps the session's face sliders (0.4.44)
                }
                npc->DoReset3D(false);  // her head rebuilt with a texture of her own again
                if (g_opened) {
                    FinishOwnPreset(npc.get());  // 0.4.98: a new own preset goes on her (skee's mapped preset)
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
                }
            }
            // Hair Positioner patch script: her values onto the rebuilt head, then the plugin back to the player.
            HairPos::SendFormEvent("SRMNPC_HPEnd", SessionNpc().get());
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
                if (a_event && !g_active && a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                    // 0.4.136: the player's own RaceMenu - preset loads get the head parts skee skipped (Erin + BDOr hair)
                    SKSE::GetTaskInterface()->AddUITask([]() {
                        auto menu = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME);
                        if (auto movie = menu ? menu->uiMovie.get() : nullptr; movie && !g_active) {
                            InstallLoadPresetFilter(movie);
                        }
                    });
                }
                if (a_event && g_active && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                    if (a_event->opening) {
                        g_opened = true;
                        g_openedAt = std::chrono::steady_clock::now();  // 0.4.102
                        logger::info("RealMenu: RaceSex Menu opened");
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
                                // 0.4.62: her idle is kept (no IdleForceDefaultState any more - user). Enhancer's Stop /
                                // its idles (now on her, Anims) give the full head turn when her own idle limits it.
                                LogFace(npc.get(), "menu opened");  // 0.4.22 diagnostic: fresh load
                                const auto tints = SessionTintInfo();
                                SkinTrace::Log(npc.get(), "menu opened", &tints, true);  // 0.4.85
                                // Head follows the cursor with neck + upper spine, like the player's (0.4.20).
                                const bool set = npc->SetGraphVariableBool("bHeadTrackSpine", true);
                                logger::info("RealMenu: her bHeadTrackSpine on: {} (player's: {})", set,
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
                        logger::info("RealMenu: Weight slider start {:.2f} -> {:.2f} (her record's weight; the sliders were built from {})",
                            slider.value, hers, a_given == base ? "her record" : a_given ? "another record" : "no record (race preset / fallback)");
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
                                  std::memcmp(reinterpret_cast<const void*>(addr), Hex(kApplyJumpBytes).data(), 6) == 0;
                if (skip) {
                    const auto bytes = Hex(kApplySkipBytes);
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
                    const auto bytes = Hex(kApplyJumpBytes);
                    REL::safe_write(addr, bytes.data(), bytes.size());
                    logger::info("RealMenu: sliders loaded - open-time re-apply skipped (the NPC keeps her own parts / colours)");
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
                                  std::memcmp(reinterpret_cast<const void*>(addr), Hex(kApplyJumpBytes).data(), 6) == 0;
                if (skip) {
                    const auto bytes = Hex(kApplySkipBytes);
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
                    logger::info("RealMenu: player's slider reload right after a race / sex look came back - her tints kept");
                    PlayerTintsAfterOpen();
                }
                if (!g_active.load()) {
                    PlayerPresetParts();  // 0.4.137
                }
                if (g_active.load()) {
                    FixWeightSlider(a_menu, a_npc);  // 0.4.70
                }
                if (skip) {
                    const auto bytes = Hex(kApplyJumpBytes);
                    REL::safe_write(addr, bytes.data(), bytes.size());
                    logger::info("RealMenu: sliders reloaded{} - re-apply skipped (her preset's colours stay)", a_flag ? " (race path)" : "");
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
                    logger::info("RealMenu: Erin skin {} not set (ErinRace has {} for her sex)", a_number, *max);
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
                if (entry.is_regular_file() && Lower(entry.path().extension().string()) == ".ec") {
                    files.push_back(entry.path().filename().string());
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
            return g_shadow ? reinterpret_cast<RE::BSTArray<TintEntry*>*>(g_shadow + kTintList) : nullptr;
        }

        // 0.4.119: her tint list built again for her race + sex now, if it is empty or was built for another race / sex
        // (a race / sex change in the menu; the game does this for the player, never for our shadow list - trace
        // 2026-11-18: empty after a race change, then a sex change crashed in the slider reload, 95A25F). The builder
        // reads the TESNPC's race; the menu's ChangeRace sets only her actor race, so the base race is lent for the call.
        // a_force (0.4.168): built again even for the same race + sex (Reset race look: her picked Makeup textures off).
        void RebuildShadowTints(std::string_view a_why, bool a_force)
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
            auto       baseRace = base->race;
            base->race = race;
            REL::Relocation<void (*)(RE::TESNPC*, RE::BSTArray<void*>*)> build{ Addr::Game(kBuildNpcTints) };
            build(base, reinterpret_cast<RE::BSTArray<void*>*>(list));
            base->race = baseRace;
            g_texOrig.clear();  // its entries are new
            g_shadowRace = race;
            g_shadowFemale = female;
            g_tintEdited = true;  // 0.4.151: her saved tint file is the old race's - the live render goes on her face
            logger::info("RealMenu: her tint list built again for {} {} ({}): {} -> {} layers (base race {:08X})", race->GetFormEditorID(),
                female ? "female" : "male", a_why, old, list->size(), baseRace ? baseRace->GetFormID() : 0);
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
            logger::info("RealMenu: her face texture set {:08X} -> {:08X} ({}'s default, {})", now ? now->GetFormID() : 0, pick->GetFormID(),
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
            return reinterpret_cast<RE::BSTArray<TintEntry*>*>(reinterpret_cast<std::byte*>(RE::PlayerCharacter::GetSingleton()) + kTintList);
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
            return std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / (a_name + ".jslot");
        }

        // 0.4.139: the file keeping a Lazy Follower's race from before this mod's first edit ("<plugin>|<hex local id>").
        std::filesystem::path RaceBackup(const std::string& a_name)
        {
            return std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / (a_name + ".race.srmnpc.bak");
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
            jslotBackup += ".srmnpc.bak";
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
            logger::info("RealMenu: her race before any edit kept for Reset Lazy Follower: {} ({}) in {}", race->GetFormEditorID(), key,
                file.string());
        }

        // Tint .dds of a RaceMenu preset (what skee's mapped preset puts on her face).
        std::filesystem::path PresetDds(const std::string& a_name)
        {
            return std::filesystem::path("Data/Textures/CharGen/Exported") / (a_name + ".dds");
        }

        // 0.4.99: our own preset name for a default NPC (skee's mapped preset is per base NPC):
        // "ShowRaceMenu_<name>_<plugin>_<base local id>" (in CharGen\Exported) - an existing file with the same
        // "_<plugin>_<id>" end is used (the NPC's name may have changed). "" for the player or a base made while playing.
        std::string OwnPresetName(RE::Actor* a_npc)
        {
            auto base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
            auto file = base && base->GetFormID() < 0xFF000000 ? base->GetFile(0) : nullptr;
            if (!file) {
                return {};
            }
            const auto local = file->IsLight() ? base->GetFormID() & 0xFFF : base->GetFormID() & 0xFFFFFF;
            const auto suffix = std::format("_{}_{:06X}", file->GetFilename(), local);
            {
                std::lock_guard lock(g_ownLookLock);
                for (const auto& stem : g_ownLookFiles) {
                    if (stem.size() > suffix.size() && Lower(stem.substr(stem.size() - suffix.size())) == Lower(suffix)) {
                        return stem;
                    }
                }
            }
            std::string name;
            for (const char c : std::string(base->GetName() ? base->GetName() : "")) {
                if (std::string_view("<>:\"/\\|?*&").find(c) == std::string_view::npos && static_cast<unsigned char>(c) >= 32) {
                    name += c;
                }
            }
            while (!name.empty() && (name.back() == ' ' || name.back() == '.')) {
                name.pop_back();
            }
            if (name.empty()) {
                name = "NPC";
            }
            return std::format("ShowRaceMenu_{}{}", name, suffix);
        }

        // 0.4.99: file stem of an own preset name (without the folder).
        std::string OwnStem(const std::string& a_name)
        {
            return std::filesystem::path(a_name).filename().string();
        }

        // 0.4.98: her own preset exists and is whole (skee's save went in: head parts) and has its .dds.
        bool OwnPresetComplete(const std::string& a_name)
        {
            try {
                if (a_name.empty() || !std::filesystem::exists(PresetDds(a_name))) {
                    return false;
                }
                std::ifstream in(PresetJslot(a_name));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                return root.is_object() && root.contains("headParts");
            } catch (const std::exception&) {
                return false;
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
                logger::info("RealMenu: Makeup {} type {} #{} - no such entry in her tint list", a_color ? "colour" : "texture", type, index);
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
                    logger::info("RealMenu: a Makeup colour was edited - her face gets the live tint from now on");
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
                    logger::info("RealMenu: preset tint {} not put on her - no free War Paint layer", tint->texture);
                    continue;
                }
                const auto original = g_texOrig.contains(entry) ? g_texOrig[entry] : TintTexture(entry);
                SetTintTexture(entry, tint->texture, original);
                setColor(entry, tint->color);
                used.insert(entry);
                ++swapped;
                logger::info("RealMenu: preset tint {} (preset index {}) put on her War Paint layer {} (was {})", tint->texture, tint->index,
                    std::find(list->begin(), list->end(), entry) - list->begin(), original);
            }
            if (swapped) {
                g_makeupChanged = true;  // like a Makeup tab texture pick (saved on Done)
            }
            matched += swapped;
            logger::info("RealMenu: preset loaded in the menu - {} of {} tints put on her tint list ({} layers, {} with a new texture)", matched,
                a_tints.size(), list->size(), swapped);
            if (!matched) {
                return;
            }
            g_tintEdited = true;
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
            for (const auto& file : { std::filesystem::path("Data") / a_path, std::filesystem::path(a_path) }) {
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
                    logger::info("RealMenu: Makeup texture {} not put back - no layer with {} in her list", picked, original);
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
            for (const auto& file : { std::filesystem::path("Data") / a_path, std::filesystem::path(a_path) }) {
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
                    logger::info("RealMenu: preset part {} ({:08X}, type {}) not put back - not made for {} (only hair crosses races)",
                        part->GetFormEditorID(), part->GetFormID(), static_cast<int>(type), race->GetFormEditorID());
                    continue;
                }
                if (type == RE::BGSHeadPart::HeadPartType::kFace || type == RE::BGSHeadPart::HeadPartType::kEyes ||
                    type == RE::BGSHeadPart::HeadPartType::kHair || type == RE::BGSHeadPart::HeadPartType::kFacialHair ||
                    type == RE::BGSHeadPart::HeadPartType::kEyebrows) {
                    std::erase_if(current, [&](RE::BGSHeadPart* a_old) {
                        if (a_old->type.get() != type || a_old->IsExtraPart()) {
                            return false;
                        }
                        for (auto extra : a_old->extraParts) {
                            std::erase(current, extra);
                        }
                        return true;
                    });
                }
                front.push_back(part);
                for (auto extra : part->extraParts) {
                    if (extra && !has(current, extra) && !has(front, extra)) {
                        front.push_back(extra);
                    }
                }
                logger::info("RealMenu: preset part {} ({:08X}, type {}, {} extra) put back on {} (skee skipped it)",
                    part->GetFormEditorID(), part->GetFormID(), static_cast<int>(type), part->extraParts.size(),
                    session ? "her" : "the player");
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
                    logger::info("RealMenu: preset {} has no tintInfo - tint list = her own tint layers", a_name);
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
                logger::info("RealMenu: {} of {} tints set from preset {} ({} in her tint list)", matched, root["tintInfo"].size(), a_name,
                    ShadowTints() ? ShadowTints()->size() : 0);
            } catch (const std::exception& e) {
                logger::warn("RealMenu: preset tints not read - {}", e.what());
            }
        }

        // "<file>.srmnpc.bak" next to a_file, made once (the original before our first write).
        void BackupOnce(const std::filesystem::path& a_file)
        {
            if (a_file.filename().string().starts_with("ShowRaceMenu_")) {
                return;  // 0.4.98: our own preset (Reset NPC deletes it) - no backup
            }
            auto backup = a_file;
            backup += ".srmnpc.bak";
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
            if (g_lfPreset.empty() && !g_ownPreset.empty() && (coloursChanged || g_sessionEdited)) {
                StartOwnPreset();  // 0.4.98: a default NPC's first edit (0.4.102: any edit) - her own preset from now on
                if (g_ownPresetNew && !coloursChanged) {
                    // 0.4.102: colours as they were - her current face tint file is the preset's .dds (no re-render).
                    std::string error;
                    if (Tint::ExportFaceTint(a_npc, PresetDds(g_ownPreset), error)) {
                        logger::info("RealMenu: her own preset's face tint = her current tint file (colours not edited)");
                    } else {
                        logger::warn("RealMenu: her face tint not copied ({}) - own preset left incomplete", error);
                    }
                }
            }
            if (g_lfPreset.empty() || colors.empty() || (colors == g_tintsAtOpen && !g_makeupChanged)) {
                logger::info("RealMenu: colours {} - nothing saved",
                    !g_lfPreset.empty() || !g_ownPreset.empty() ? "unchanged" : "not kept (no preset possible: NPC made while playing)");
                return;
            }
            try {
                const auto jslot = PresetJslot(g_lfPreset);
                const auto dds = std::filesystem::path("Data/Textures/CharGen/Exported") / (g_lfPreset + ".dds");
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

                const auto skee = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
                const auto want = Hex(kSkeeExportTintBytes);
                if (!skee || std::memcmp(reinterpret_cast<const void*>(skee + kSkeeExportTintRun), want.data(), want.size()) != 0) {
                    logger::warn("RealMenu: skee64 tint export not found (not RaceMenu 0.4.20?) - head colour not saved");
                } else {
                    // SKSETaskExportTintMask: +8 folder, +0x10 file name (no .dds); Run saves *g_thePlayer's face tint.
                    struct ExportTask
                    {
                        void*       vtbl;
                        const char* folder;
                        const char* name;
                    } task{ nullptr, "Data\\Textures\\CharGen\\Exported\\", g_lfPreset.c_str() };
                    REL::Relocation<void (*)(ExportTask*)> run{ skee + kSkeeExportTintRun };
                    run(&task);
                    logger::info("RealMenu: head colour saved by skee to {}", dds.string());
                    g_tintFileWritten = true;
                }
                hold.reset();  // 0.4.159: export done - the player's repaint again (0.4.161: 0.5 s later)

                std::ifstream in(jslot);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
                    logger::info("RealMenu: {} has no tintInfo - colours not written there", jslot.string());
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
                    logger::info("RealMenu: her race / sex changed in the session ({} -> {}) - tintInfo written new from her {} layers",
                        g_openRace ? g_openRace->GetFormEditorID() : "?", g_shadowRace ? g_shadowRace->GetFormEditorID() : "?", fresh.size());
                    root["tintInfo"] = std::move(fresh);
                    written = static_cast<int>(root["tintInfo"].size());
                }
                std::ofstream out(jslot, std::ios::trunc);
                out << root.dump(3);
                logger::info("RealMenu: {} colours written to {}", written, jslot.string());
            } catch (const std::exception& e) {
                logger::warn("RealMenu: colours not saved - {}", e.what());
            }
        }

        // Runs a_fn on skee's in-memory preset of a_npc (PresetData: +0 weight, +4 hairColor, +0x38 vector<SInt32>
        // presets, +0x50 vector<float> morphs) under skee's lock. False if skee is not 0.4.20 or she has none.
        bool WithMappedPreset(RE::TESNPC* a_npc, const std::function<void(std::byte*)>& a_fn)
        {
            const auto skee = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
            const auto ref = Hex(kSkeePresetRefBytes);
            const auto lockCode = Hex(kSkeeLockBytes);
            if (!skee || std::memcmp(reinterpret_cast<const void*>(skee + kSkeePresetRef), ref.data(), ref.size()) != 0 ||
                std::memcmp(reinterpret_cast<const void*>(skee + kSkeeLock), lockCode.data(), lockCode.size()) != 0) {
                logger::warn("RealMenu: skee64 preset map not found (not RaceMenu 0.4.20?) - her preset in memory not updated");
                return false;
            }
            const auto iface = skee + kSkeePresetInterface;
            auto       lock = reinterpret_cast<volatile long*>(iface + 8);  // [0] owner thread id, [1] lock count
            REL::Relocation<void (*)(volatile long*)> lockFn{ skee + kSkeeLock };
            lockFn(lock);
            bool       found = false;
            const auto head = *reinterpret_cast<std::uintptr_t*>(iface + 0x18);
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
            if (static_cast<DWORD>(lock[0]) == GetCurrentThreadId()) {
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
        void SyncMappedFace(RE::TESNPC* a_npc)
        {
            auto face = a_npc ? a_npc->faceData : nullptr;
            if (!face) {
                return;
            }
            WithMappedPreset(a_npc, [a_npc, face](std::byte* a_data) {
                *reinterpret_cast<float*>(a_data) = a_npc->weight;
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
                logger::info("RealMenu: hair colour not kept ({})", g_lfPreset.empty() ? "no Lazy Followers preset" : "she has no hair colour");
                return;
            }
            const auto value = static_cast<std::uint32_t>(color->color.red) << 16 | static_cast<std::uint32_t>(color->color.green) << 8 |
                               static_cast<std::uint32_t>(color->color.blue);
            const bool mapped = SetMappedHairColor(base, value);
            logger::info("RealMenu: hair colour {:06X} {} skee's preset in memory", value, mapped ? "set in" : "- she has no");
            try {
                const auto    jslot = PresetJslot(g_lfPreset);
                std::ifstream in(jslot);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object() || !root.contains("actor") || !root["actor"].is_object()) {
                    logger::info("RealMenu: {} has no actor block - hair colour not written", jslot.string());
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
                logger::info("RealMenu: hair colour {:06X} written to {}", value, jslot.string());
            } catch (const std::exception& e) {
                logger::warn("RealMenu: hair colour not saved - {}", e.what());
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
                logger::info("RealMenu: head part type {} -> {} in her preset", type, ident);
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
            constexpr std::uintptr_t kAddOverlays = 0xF2A10;
            constexpr const char*    kAddOverlaysBytes = "4885d20f84c100000048895c2408574883ec30488bfa";
            constexpr std::uintptr_t kHasOverlays = 0xD6930;
            constexpr const char*    kHasOverlaysBytes = "4889742410574883ec20488b0587161800488bfa488bf148";
            constexpr std::uintptr_t kOverlayInterface = 0x238950;
            static const std::uintptr_t skee = [&]() -> std::uintptr_t {
                const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
                const auto add = Hex(kAddOverlaysBytes);
                const auto has = Hex(kHasOverlaysBytes);
                if (!module || std::memcmp(reinterpret_cast<const void*>(module + kAddOverlays), add.data(), add.size()) != 0 ||
                    std::memcmp(reinterpret_cast<const void*>(module + kHasOverlays), has.data(), has.size()) != 0) {
                    logger::warn("RealMenu: skee64 AddOverlays not found (not RaceMenu 0.4.20?) - NPC face paint may freeze after Done");
                    return 0;
                }
                return module;
            }();
            if (!skee || !a_npc || a_npc->IsPlayerRef()) {
                return;
            }
            using HasOverlays = bool (*)(void*, RE::TESObjectREFR*);
            using AddOverlays = void (*)(void*, RE::TESObjectREFR*);
            if (reinterpret_cast<HasOverlays>(skee + kHasOverlays)(reinterpret_cast<void*>(skee + kOverlayInterface), a_npc)) {
                logger::info("RealMenu: she is in skee's overlay set already - face paint follows her head");
                return;
            }
            reinterpret_cast<AddOverlays>(skee + kAddOverlays)(nullptr, a_npc);
            const bool now = reinterpret_cast<HasOverlays>(skee + kHasOverlays)(reinterpret_cast<void*>(skee + kOverlayInterface), a_npc);
            logger::info("RealMenu: NiOverride.AddOverlays on her - in skee's overlay set now: {}", now ? "yes" : "NO");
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
            const auto skee = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
            const auto ref = Hex(kSkeePresetRefBytes);
            const auto save = Hex(kSkeeSaveJsonBytes);
            if (!skee || std::memcmp(reinterpret_cast<const void*>(skee + kSkeePresetRef), ref.data(), ref.size()) != 0 ||
                std::memcmp(reinterpret_cast<const void*>(skee + kSkeeSaveJsonPreset), save.data(), save.size()) != 0) {
                logger::warn("RealMenu: skee64 preset save not found (not RaceMenu 0.4.20?) - look not saved");
                return;
            }
            try {
                const auto    jslot = PresetJslot(g_lfPreset);
                std::ifstream in(jslot);
                auto          old = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!old.is_object()) {
                    logger::warn("RealMenu: {} not readable - look not saved", jslot.string());
                    return;
                }
                BackupOnce(jslot);
                ClearRaceOverlay(a_npc->GetActorBase(), "Done");  // 0.4.143: skee's save reads the overlay parts while set
                const auto path = std::format("Data\\SKSE\\Plugins\\CharGen\\Exported\\{}.jslot", g_lfPreset);
                REL::Relocation<bool (*)(void*, const char*, RE::Actor*)> saveJson{ skee + kSkeeSaveJsonPreset };
                if (saveJson(reinterpret_cast<void*>(skee + kSkeePresetInterface), path.c_str(), a_npc)) {
                    logger::warn("RealMenu: skee could not write {} - look not saved", path);
                    return;
                }
                std::ifstream again(jslot);
                auto          root = again ? nlohmann::ordered_json::parse(again, nullptr, false) : nlohmann::ordered_json();
                again.close();
                if (!root.is_object()) {
                    std::ofstream out(jslot, std::ios::trunc);  // skee's file unreadable: the old one back
                    out << old.dump(3);
                    logger::warn("RealMenu: skee's {} not readable - old preset kept", jslot.string());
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
                    logger::info("RealMenu: her whole look changed in the session ({}) - skee's whole save kept: {} head parts, weight {}, sculpt{}",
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
                std::ofstream out(jslot, std::ios::trunc);
                out << result.dump(3);
                logger::info("RealMenu: her look saved to {} ({} overrides, {} transforms, {} body morphs, {} head part(s) swapped)",
                    jslot.string(), result.value("overrides", nlohmann::ordered_json::array()).size(),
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
                nlohmann::ordered_json root{ { "srmnpc", "ShowRaceMenu NPC: own look of a default NPC" }, { "tintInfo", tints } };
                std::ofstream          out(jslot, std::ios::trunc);
                out << root.dump(3);
                out.close();
                g_lfPreset = g_ownPreset;
                g_ownPresetNew = true;
                logger::info("RealMenu: her own preset {} started ({} colours)", g_ownPreset, tints.size());
            } catch (const std::exception& e) {
                logger::warn("RealMenu: her own preset not started - {}", e.what());
            }
        }

        // 0.4.98: her own preset put on her like Lazy Followers does (CharGen.LoadCharacterEx, flags 0 = face): skee maps
        // it to her base (its .dds on every head build), sets her body colour from its Skin Tone and rebuilds her head.
        // 0.4.99: Papyrus not ready yet (loading screen): tried again every 2 s, up to 15 times.
        void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why, int a_try)
        {
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownLookApplied.insert(a_name);
            }
            const std::string why(a_why);
            const bool        ok = Papyrus::GameReady() &&
                            Papyrus::CallStatic("CharGen", "LoadCharacterEx", [a_name, why, handle = a_npc->GetHandle()](const Papyrus::Variable& a_v) {
                                logger::info("RealMenu: own look {} put on her ({}) - CharGen.LoadCharacterEx returned {}", a_name, why,
                                    a_v.IsBool() ? (a_v.GetBool() ? "true" : "false") : "?");
                                if (auto actor = handle.get()) {
                                    ReapplyPaintsLater(actor.get());  // 0.4.117: the preset recoloured her skin + paints
                                }
                            }, a_npc, a_npc->GetRace(), RE::BSFixedString(a_name), std::int32_t(0));
            if (ok) {
                return;
            }
            if (a_try >= 15) {
                std::lock_guard lock(g_ownLookLock);
                g_ownLookApplied.erase(a_name);  // her next 3D load tries again
                logger::warn("RealMenu: own look {} - CharGen.LoadCharacterEx could not be called in 30 s", a_name);
                return;
            }
            std::thread([handle = a_npc->GetHandle(), a_name, why, a_try]() {
                std::this_thread::sleep_for(std::chrono::seconds(2));
                SKSE::GetTaskInterface()->AddTask([handle, a_name, why, a_try]() {
                    auto npc = handle.get();
                    if (!npc || g_active) {
                        std::lock_guard lock(g_ownLookLock);
                        g_ownLookApplied.erase(a_name);
                        return;
                    }
                    ApplyOwnLook(npc.get(), a_name, why, a_try + 1);
                });
            }).detach();
        }

        void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why)
        {
            ApplyOwnLook(a_npc, a_name, a_why, 0);
        }

        // 0.4.98, Done (after her rebuild was asked for): a new own preset goes on her with skee (mapped preset) - or,
        // if a save step failed, its half-made files are removed (an incomplete preset would load as a blank look).
        void FinishOwnPreset(RE::Actor* a_npc)
        {
            if (!std::exchange(g_ownPresetNew, false)) {
                return;
            }
            const auto name = g_ownPreset;
            if (!OwnPresetComplete(name)) {
                std::error_code ec;
                std::filesystem::remove(PresetJslot(name), ec);
                std::filesystem::remove(PresetDds(name), ec);
                logger::warn("RealMenu: her own preset {} incomplete - removed, colours not kept", name);
                return;
            }
            {
                std::lock_guard lock(g_ownLookLock);
                g_ownLookFiles.insert(OwnStem(name));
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
                    ApplyOwnLook(actor, name, "3D loaded");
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
                        const auto file = entry.path().filename().string();
                        if (file.starts_with("ShowRaceMenu_") && Lower(entry.path().extension().string()) == ".jslot") {
                            g_ownLookFiles.insert(entry.path().stem().string());
                            ++count;
                        }
                    }
                }
            } catch (const std::exception& e) {
                logger::warn("RealMenu: own NPC looks not listed - {}", e.what());
            }
            logger::info("RealMenu: {} own NPC look(s) (default NPCs' colours) found", count);
        }

        // Full path of an Erin preset file (Erin adds ".ini" when the name has none).
        std::filesystem::path PresetPath(const std::string& a_preset)
        {
            auto path = std::filesystem::path("Data/SKSE/Plugins/ErinRace/Preset") / a_preset;
            if (Lower(path.extension().string()) != ".ini") {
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
                                 "for her, or no game save since it was set)", number, skin, preset);
                    return;
                }
                const auto  path = PresetPath(preset);
                std::string text;
                if (!ReadFile(path, text)) {
                    logger::warn("RealMenu: Erin skin not saved - can't read {}", path.string());
                    return;
                }
                const auto old = text;
                text = WithSkinId(text, skin);
                if (text == old) {
                    logger::info("RealMenu: Erin skin {} ({}) already in her Erin preset {}", number, skin, preset);
                    return;
                }
                auto backup = path;
                backup += ".srmnpc.bak";
                if (!std::filesystem::exists(backup)) {
                    std::filesystem::copy_file(path, backup);
                }
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
                if (!out) {
                    logger::warn("RealMenu: Erin skin not saved - can't write {}", path.string());
                    return;
                }
                logger::info("RealMenu: Erin skin {} ({}) written to her Erin preset {} (backup {})", number, skin, path.string(), backup.string());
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
        // (user screenshot). The file is copied to Textures\CharGen\Exported\SRMNPC\<name>_<n>.dds (a path never loaded
        // before), loaded, and put on her face; older copies are deleted. False if face / file / load is missing.
        bool PutFreshTint(RE::Actor* a_npc, const std::string& a_preset)
        {
            static std::uint32_t counter = 0;
            auto                 f = FaceOf(a_npc);
            if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return false;
            }
            const auto      file = std::filesystem::path("Data/Textures/CharGen/Exported") / (a_preset + ".dds");
            const auto      dir = std::filesystem::path("Data/Textures/CharGen/Exported/SRMNPC");
            const auto      name = std::format("{}_{}.dds", std::filesystem::path(a_preset).filename().string(), ++counter);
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
            const auto                   path = std::format("Textures\\CharGen\\Exported\\SRMNPC\\{}", name);
            RE::BSShaderManager::GetTexture(path.c_str(), true, tex, false);
            auto source = tex ? netimmerse_cast<RE::NiSourceTexture*>(tex.get()) : nullptr;
            if (!source) {
                logger::warn("RealMenu: {} not loaded - her face keeps its tint", path);
                return false;
            }
            static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture = RE::NiPointer<RE::NiSourceTexture>(source);
            REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup1{ Addr::Game(kFaceShaderSetup1) };
            REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup2{ Addr::Game(kFaceShaderSetup2) };
            setup1(f.shader, f.geo);
            setup2(f.shader, f.geo);
            logger::info("RealMenu: her face tint read fresh from {} ({})", file.string(), path);
            return true;
        }

        // After Restore / a Done that wrote her tint file (0.4.60): for 8 s her face is checked every 0.5 s; whenever a head
        // rebuild (ours, Lazy Followers' preset apply on 3D load) put the in-memory <preset>.dds back, the fresh copy goes on.
        void WatchFreshTint(RE::Actor* a_npc, const std::string& a_preset)
        {
            static std::atomic<std::uint32_t> ticket{ 0 };
            const auto                        mine = ++ticket;
            const auto                        handle = a_npc->GetHandle();
            std::thread([mine, handle, a_preset]() {
                for (int i = 0; i < 16 && ticket == mine; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    SKSE::GetTaskInterface()->AddTask([mine, handle, a_preset]() {
                        auto npc = handle.get();
                        if (ticket != mine || g_active || !npc) {
                            return;
                        }
                        const auto now = Lower(TexName(FaceTint(npc.get())));
                        if (now.find("\\srmnpc\\") != std::string::npos || now == "player face tint") {
                            return;  // already the fresh copy (or a session's live render)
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
            if (!g_ownTint) {
                static const RE::BSFixedString                                       name("ShowRaceMenuNPC face tint");
                REL::Relocation<RE::NiSourceTexture* (*)(const RE::BSFixedString*)> make{ Addr::Game(kNewSourceTexture) };
                REL::Relocation<void* (*)(void*, std::uint32_t, std::uint32_t)>     target{ Addr::Game(kNewTintTarget) };
                RE::NiPointer<RE::NiSourceTexture>                                   tex(make(&name));
                if (!tex) {
                    return false;
                }
                const auto w = *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth));
                const auto h = *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight));
                auto       data = target(reinterpret_cast<void*>(Addr::Game(kTintRenderer)), w, h);
                if (!data) {
                    logger::warn("RealMenu: her own tint texture ({} x {}) not made", w, h);
                    return false;
                }
                *reinterpret_cast<void**>(reinterpret_cast<std::byte*>(tex.get()) + kTexRenderData) = data;
                g_ownTint = tex;
                logger::info("RealMenu: her own tint texture made ({} x {}) - the player's face tint stays the player's", w, h);
            }
            REL::Relocation<void* (*)(void*)>                      listOf{ Addr::Game(kTintListOf) };
            REL::Relocation<bool (*)(void*, RE::NiSourceTexture*)> apply{ Addr::Game(kApplyMasks) };
            if (!apply(listOf(g_shadow + kTintList), g_ownTint.get())) {
                return false;
            }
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
                    RenderOwnTint();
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
            for (std::string_view hex = kUpdatePlayerTintsBytes; hex.size() >= 2; hex.remove_prefix(2)) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
            }
            const auto init = MH_Initialize();
            if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
                logger::warn("RealMenu: UpdatePlayerTints not as expected (another mod hooks it?) - in a session the player's face shows her colours");
                return;
            }
            if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&PlayerTintRender::Thunk),
                    reinterpret_cast<void**>(&PlayerTintRender::Original)) != MH_OK ||
                MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
                logger::warn("RealMenu: UpdatePlayerTints could not be hooked - in a session the player's face shows her colours");
            }
        }

        // 0.4.153 (Frida + user video 2026-11-19 21-55-22): every tint render, also one into her own texture or the
        // texture of a new NPC head (42BD90), passes the GPU's shared "Player face tint" target - the player's face
        // showed each of her renders (Orc green, Dark Elf grey) until the player's list was rendered there again. In a
        // session, right after any render into a texture of its own the player's own list is queued into the shared
        // target, in the same frame, so the player's face never shows her colours.
        struct TintRenderRepaint
        {
            static bool Thunk(void* a_list, RE::NiSourceTexture* a_target)
            {
                const auto result = Original(a_list, a_target);
                if (a_target && g_slots && g_slots[1] && !g_holdRepaint) {
                    RepaintPlayerTint();
                }
                return result;
            }
            static inline bool (*Original)(void*, RE::NiSourceTexture*) = nullptr;
        };

        // 0.4.153: the real player's own tint list queued into the shared "Player face tint" target (not redirected).
        void RepaintPlayerTint()
        {
            auto player = *reinterpret_cast<std::byte**>(Addr::Game(kPlayerGlobal));
            if (!player || !TintRenderRepaint::Original) {
                return;
            }
            REL::Relocation<void* (*)(void*)> listOf{ Addr::Game(kTintListOf) };
            if (auto own = listOf(player + kTintList)) {
                TintRenderRepaint::Original(own, nullptr);  // null target = the shared "Player face tint"
            }
        }

        // Hooks ApplyMasksToRenderTarget at its start (bytes checked).
        void HookTintRenderRepaint()
        {
            const auto                addr = Addr::Game(kApplyMasks);
            std::vector<std::uint8_t> bytes;
            for (std::string_view hex = kApplyMasksBytes; hex.size() >= 2; hex.remove_prefix(2)) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
            }
            const auto init = MH_Initialize();
            if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
                logger::warn("RealMenu: ApplyMasksToRenderTarget not as expected (another mod hooks it?) - in a session the player's face shows her colours");
                return;
            }
            if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&TintRenderRepaint::Thunk),
                    reinterpret_cast<void**>(&TintRenderRepaint::Original)) != MH_OK ||
                MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
                logger::warn("RealMenu: ApplyMasksToRenderTarget could not be hooked - in a session the player's face shows her colours");
                return;
            }
            logger::info("RealMenu: tint renders hooked - in a session the player's own colours go back on her face target after each NPC render");
        }

        // Main thread, session: her face gets the live tint (0.4.151: her own texture, PlayerTintRender) unless it
        // already shows it (0.4.23).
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
            if (now && now == live) {
                return;
            }
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();
            live = FaceTint(npc.get());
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
                            logger::info("RealMenu: {} changed - her head is rebuilt (logged once)", a_what);
                        }
                        WatchLiveTint();
                        return;
                    }
                    logger::info("RealMenu: {} changed - she is rebuilt", a_what);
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
                using Update_t = void (*)(void*, bool);
                reinterpret_cast<Update_t>(Addr::Game(kFaceNodeUpdate))(a_faceNode, true);
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                ++g_neckSteps;
                g_neckMs += ms;
                g_neckMaxMs = std::max(g_neckMaxMs, ms);
                g_neckRefreshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mid).count();
                static int logged = 0;
                if (logged < 5) {
                    ++logged;
                    logger::info("RealMenu: Weight {:.2f} - neck morph {:.3f} (menu's {:.3f}) shown live on her face (no rebuild, first 5 logged)",
                        now, delta, a_delta);
                }
                SyncFaceLater();  // weight into skee's preset in memory too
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
                using Update_t = void (*)(void*, bool);
                reinterpret_cast<Update_t>(Addr::Game(kFaceNodeUpdate))(a_faceNode, true);
                static bool logged = false;
                if (!logged) {
                    logged = true;
                    logger::info("RealMenu: A face slider changed - shown live on her face (no rebuild, logged once)");
                }
                SyncFaceLater();
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Hooks both face morph calls of the face slider apply (bytes checked: plain calls to 42B610).
        void HookFaceMorph()
        {
            for (const auto off : { kFaceMorphCall1, kFaceMorphCall2 }) {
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
                logger::info("RealMenu: no Skin Tone in her tint list - body colour left as it is");
                return;
            }
            RE::NiColorA result{};
            base->SetSkinFromTint(&result, tone, true);
            a_npc->UpdateSkinColor();
            ReapplyPaints(a_npc);  // 0.4.117: the update above recoloured her paints too
            if (!g_bodyTintLogged) {  // once per session (0.4.57: colour picker drags call this many times a second)
                g_bodyTintLogged = true;
                const auto now = TintColor(reinterpret_cast<const TintEntry*>(tone));
                logger::info("RealMenu: her body colour = Skin Tone {:08X} (body tint {},{},{})", now, base->bodyTintColor.red,
                    base->bodyTintColor.green, base->bodyTintColor.blue);
            }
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
                logger::info("RealMenu: Weight - {} step(s), her neck morph + face refresh took {:.1f} ms each on average (refresh alone {:.1f}), longest {:.1f} ms",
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
                                logger::info("RealMenu: the menu's body colour load gets her Skin Tone (logged once)");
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
                        logger::info("RealMenu: a colour was edited - her face gets the live tint from now on");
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
                if (!base || !a_old || !a_new || *a_old || !*a_new) {
                    return;
                }
                const auto type = (*a_new)->type.get();
                for (auto part : before) {
                    if (part && part != *a_new && part->type.get() == type) {
                        *a_old = part;
                        logger::info("RealMenu: head part change - old {} taken off her head with the new {} (the menu had no old part)",
                            part->GetFormEditorID(), (*a_new)->GetFormEditorID());
                        return;
                    }
                }
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Hooks the ChangeHeadPart handler's call to 954EA0 (bytes checked: a plain call).
        void HookPartApplyOld()
        {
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
                        logger::info("RealMenu: the menu's tint list reset skipped for her (logged once)");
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
            const auto               bytes = Hex("488bc45741544155");
            const auto               init = MH_Initialize();
            if (std::memcmp(target, bytes.data(), bytes.size()) != 0 || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                MH_CreateHook(target, reinterpret_cast<void*>(&ResetPlayerTints::Thunk), reinterpret_cast<void**>(&ResetPlayerTints::Original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RealMenu: tint list reset not hooked - a slider reload empties her colours");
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
                logger::warn("RealMenu: LoadSliders entry not hooked - a preset load may reset her colours");
            }
        }
    }

    void Install()
    {
        SKSE::AllocTrampoline(1024);  // 0.4.165: was 512, one more call hook
        g_slots = static_cast<std::uintptr_t*>(SKSE::GetTrampoline().allocate(16));
        g_slots[0] = 0;
        g_slots[1] = 0;
        HookOpenLoadSliders();
        HookResetPlayerTints();  // 0.4.120
        HookSetFaceDetails();
        HookWeightNeck();
        HookPartApplyOld();   // 0.4.165: old part taken off on a slider's first change
        HookPartValidRace();  // 0.4.82: all hairs in her Hair list
        KeepRaceLabels();     // 0.4.83: label values before any save
        HookFaceMorph();
        HookTintRenders();
        HookPlayerTintRender();  // 0.4.151
        HookTintRenderRepaint();  // 0.4.153
        KeepOwnLooks();  // 0.4.71: Reset NPC
        FindOwnLooks();  // 0.4.98: default NPCs' own presets
        static OwnLookSink ownLookSink;
        RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESObjectLoadedEvent>(&ownLookSink);
        static MenuSink sink;
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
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
    }

    bool SaveSwitchPreset(RE::Actor* a_actor, const std::string& a_name)
    {
        const auto skee = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
        const auto ref = Hex(kSkeePresetRefBytes);
        const auto save = Hex(kSkeeSaveJsonBytes);
        if (!a_actor || !skee || std::memcmp(reinterpret_cast<const void*>(skee + kSkeePresetRef), ref.data(), ref.size()) != 0 ||
            std::memcmp(reinterpret_cast<const void*>(skee + kSkeeSaveJsonPreset), save.data(), save.size()) != 0) {
            logger::warn("RealMenu: skee64 preset save not found (not RaceMenu 0.4.20?) - race / sex look not kept");
            return false;
        }
        try {
            const auto      jslot = PresetJslot(a_name);
            std::error_code ec;
            std::filesystem::create_directories(jslot.parent_path(), ec);
            std::filesystem::remove(jslot, ec);  // so an old file can't count as written
            const auto path = std::format("Data\\SKSE\\Plugins\\CharGen\\Exported\\{}.jslot", a_name);
            REL::Relocation<bool (*)(void*, const char*, RE::Actor*)> saveJson{ skee + kSkeeSaveJsonPreset };
            saveJson(reinterpret_cast<void*>(skee + kSkeePresetInterface), path.c_str(), a_actor);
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
                    logger::warn("RealMenu: {} not readable - her colours not in it", jslot.string());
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
            RebuildShadowTints(a_why, true);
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

    void OwnLooksGameLoading()
    {
        std::lock_guard lock(g_ownLookLock);
        g_ownLookApplied.clear();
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
            std::vector<std::int32_t> fresh(128, 0);
            fresh[0] = kSkinToneType;
            RE::BSScript::PackValue(types, fresh);
            logger::info("RealMenu: RaceMenu's _tintTypes was {} - now int[128] with [0] = {} (Skin Tone) ({})",
                array ? "empty" : "None", kSkinToneType, a_moment);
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
            logger::info("RealMenu: Reset NPC - skee's rebuild of her held back (clean load; her 3D is already her own look)");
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
            logger::info("RealMenu: Done on an NPC - name box skipped, her own name '{}' kept", name);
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
        const auto hairColor = 0xFF000000u | (hair ? std::uint32_t(hair->color.red) << 16 | std::uint32_t(hair->color.green) << 8 | hair->color.blue : 0u);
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
            logger::info("RealMenu: Makeup list = her {} tints (was the player's; {} slots)", entries.size() - 1, a_count);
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
            SkinLogSoon("1 s after a head part change");  // 0.4.85
        }
    }

    void Open(RE::Actor* a_npc)
    {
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
        logger::info("RealMenu: opening the real RaceMenu on {} [{:08X}]", a_npc->GetDisplayFullName(), a_npc->GetFormID());
        Anims::Install();  // RaceMenu Enhancer idle buttons -> the NPC (0.4.62; once)

        g_texOrig.clear();
        g_makeupChanged = false;
        g_tintEdited = false;
        g_tintFileWritten = false;
        g_hasSkinTone = false;
        g_bodyTintLogged = false;
        {
            auto pb = RE::PlayerCharacter::GetSingleton()->GetActorBase();
            g_playerHairAtOpen = pb && pb->headRelatedData ? pb->headRelatedData->hairColor : nullptr;
        }
        SessionPlayerTintsKeep();  // 0.4.58
        g_shadow = MakeShadow(base);
        g_shadowRace = a_npc->GetRace();  // 0.4.119
        g_shadowFemale = base->GetSex() == RE::SEX::kFemale;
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
                logger::info("RealMenu: her own preset {} (from an earlier Done)", g_ownPreset);
            }
        }
        if (!g_lfPreset.empty()) {
            LoadPresetTints(g_lfPreset);
        }
        g_tintsAtOpen = ShadowColors();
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
        logger::info("RealMenu: her bHeadTrackSpine / IsNPC before the session: {} / {}", g_spineAtOpen, g_isNpcAtOpen);
        g_active = true;
        const auto session = ++g_session;  // 0.4.146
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
            std::size(kSites), refs, g_skeePatched, raceDisp);

        // RaceMenu's Papyrus plugins: the NPC as their target (RaceMenuBase.OnReceiveTargetActor), then the menu.
        auto chain = Papyrus::Chain::Make();
        HairPos::AddFormEventSteps(*chain, "SRMNPC_HPTarget", a_npc);  // Hair Positioner patch script: edit the NPC
        AddTargetActorSteps(*chain, a_npc);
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
                npc->DoReset3D(true);
                logger::info("RealMenu: restore - her look re-applied and rebuilt");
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
            logger::info("RealMenu: {} - her NPC record's race {} -> {}", a_why, a_npc->race ? a_npc->race->GetFormEditorID() : "none",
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
            std::string  from = "her preset's race";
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
                logger::info("RealMenu: Reset Lazy Follower - her race before the edits is not known, kept {}",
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
            logger::info("RealMenu: Reset Lazy Follower - Lazy Followers NG {} her race {}", sent ? "told" : "NOT told (not loaded?)",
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
        logger::info("RealMenu: Reset Lazy Follower on {} [{:08X}] (preset '{}')", a_npc->GetDisplayFullName(), a_npc->GetFormID(),
            LfField(a_npc, "Preset"));  // 0.4.140
        RaceSwitch::ForgetActor(a_npc->GetFormID(), "Reset Lazy Follower");  // 0.4.131: her other race / sex looks go too
        Logging::RescanSoon(3000);  // 0.4.91: Logging page lists show her new state
        try {
            // Colours (0.4.18): her RaceMenu preset's .jslot / .dds back from their backups.
            int        colours = 0;
            const auto lfPreset = LfField(a_npc, "Preset");
            if (const auto& name = lfPreset; !name.empty()) {
                for (const auto& file : { PresetJslot(name), std::filesystem::path("Data/Textures/CharGen/Exported") / (name + ".dds") }) {
                    auto backup = file;
                    backup += ".srmnpc.bak";
                    if (std::filesystem::exists(backup)) {
                        std::filesystem::copy_file(backup, file, std::filesystem::copy_options::overwrite_existing);
                        // 0.4.128: the file is the original again - its backup goes, so the Logging page shows her as
                        // "LF Default" (LfSaved = a backup exists); the next save over it makes a new one (BackupOnce)
                        std::error_code ec;
                        std::filesystem::remove(backup, ec);
                        logger::info("RealMenu: {} restored from {} (backup {})", file.string(), backup.string(), ec ? "kept: " + ec.message() : "removed");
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
            RaceSwitch::LoadErinSkinLater(a_npc, preset, "Reset Lazy Follower");
            if (preset.empty()) {
                if (colours) {
                    RE::DebugNotification("ShowRaceMenu NPC: preset restored");
                    ReapplyLook(a_npc, lfPreset);
                    return;
                }
                RE::DebugNotification("ShowRaceMenu NPC: no Lazy Followers Erin preset for her");
                logger::info("RealMenu: restore Erin skin - no Lazy Followers Erin preset for {:08X}", a_npc->GetFormID());
                return;
            }
            const auto path = PresetPath(preset);
            auto       backup = path;
            backup += ".srmnpc.bak";
            std::string saved, text;
            if (!ReadFile(backup, saved) || !ReadFile(path, text)) {
                if (colours) {
                    RE::DebugNotification("ShowRaceMenu NPC: preset restored");
                    ReapplyLook(a_npc, lfPreset);
                    return;
                }
                RE::DebugNotification("ShowRaceMenu NPC: her Erin skin was never changed (no backup)");
                logger::info("RealMenu: restore Erin skin - no backup {} (skin never saved) or can't read {}", backup.string(), path.string());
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
                    logger::warn("RealMenu: restore Erin skin - can't write {}", path.string());
                    return;
                }
            }
            std::error_code ec;  // 0.4.128: SkinID is all this mod writes there - original again, backup goes (Logging: LF Default)
            std::filesystem::remove(backup, ec);
            logger::info("RealMenu: Erin skin restored to {} in {} (from {}, backup {})", skin, path.string(), backup.string(),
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
        };
        std::unordered_map<RE::FormID, OwnLook> g_ownLooks;  // base NPC -> its own look (written at kDataLoaded only)

        // The kept look back on a_npc (main thread; a shown head: DoReset3D in the same task). False = none kept.
        bool RestoreOwnLook(RE::TESNPC* a_npc)
        {
            auto it = a_npc ? g_ownLooks.find(a_npc->GetFormID()) : g_ownLooks.end();
            if (it == g_ownLooks.end()) {
                return false;
            }
            const auto& h = it->second;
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
            return true;
        }

        // A RaceMenu preset with no morphs, sculpt or tints: loading it makes skee erase the sculpt data and custom face
        // morphs it keeps per base NPC (ClearPreset does not; Lazy Followers NG's Clean.jslot). 0.4.106: it holds
        // a_npc's OWN head parts, so skee's part swap leaves her record as her shown head (no mismatch while the rebuild
        // is held). Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Clean.jslot (written each time) - not in any preset list.
        std::string CleanPresetKey(RE::TESNPC* a_npc)
        {
            static const std::filesystem::path file = "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Clean.jslot";
            nlohmann::json                     mods = nlohmann::json::array({ "Skyrim.esm" });
            nlohmann::json                     parts = nlohmann::json::array();
            if (auto it = a_npc ? g_ownLooks.find(a_npc->GetFormID()) : g_ownLooks.end(); it != g_ownLooks.end()) {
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
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream out(file, std::ios::trunc);
            out << j.dump(2);
            if (!out) {
                return {};
            }
            return "../ShowRaceMenuNPC/Clean";  // CharGen.LoadCharacterEx adds SKSE\Plugins\CharGen\Exported\ + .jslot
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
            auto it = a_npc ? g_ownLooks.find(a_npc->GetFormID()) : g_ownLooks.end();
            if (!a_actor || it == g_ownLooks.end()) {
                return false;
            }
            bool changed = false;
            const auto& own = it->second;
            RaceSwitch::ClearBody(a_actor);
            if (a_npc->IsFemale() != own.female) {
                logger::info("RealMenu: Reset NPC - sex {} -> {}", a_npc->IsFemale() ? "female" : "male", own.female ? "female" : "male");
                if (own.female) {
                    a_npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                } else {
                    a_npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                }
                a_npc->AddChange(RE::TESNPC::ChangeFlags::kGender);
                changed = true;
            }
            if (own.race && a_actor->GetRace() != own.race) {
                logger::info("RealMenu: Reset NPC - race {} -> {} (her plugin's)", a_actor->GetRace() ? a_actor->GetRace()->GetFormEditorID() : "none",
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
            OwnLook h;
            for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) {
                h.parts.push_back(npc->headParts[i]);
            }
            if (npc->faceData) {
                h.hasFace = true;
                h.face = *npc->faceData;
            }
            if (npc->headRelatedData) {
                h.hasHead = true;
                h.hairColor = npc->headRelatedData->hairColor;
                h.faceDetails = npc->headRelatedData->faceDetails;
            }
            for (auto p : h.parts) {
                if (p && p->type.underlying() < 7) {
                    h.gameParts.push_back(p);
                }
            }
            std::ranges::sort(h.gameParts);
            h.weight = npc->weight;
            h.bodyTint = npc->bodyTintColor;
            h.race = npc->race;
            h.female = npc->IsFemale();
            g_ownLooks.emplace(npc->GetFormID(), std::move(h));
        }
        logger::info("RealMenu: own look of {} NPCs kept (Reset NPC gives it back)", g_ownLooks.size());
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

        // 0.4.101: her loaded 3D shows a RaceMenu paint (skee overlay node "... [OvlN]" / "[SOvlN]" with a texture that
        // is not skee's blank default). Paints live in skee's co-save, not in her record. False when not loaded.
        bool HasPaint(RE::Actor* a_actor)
        {
            auto root = a_actor ? a_actor->Get3D(false) : nullptr;
            if (!root) {
                return false;
            }
            bool found = false;
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
                const std::string_view name(a_geo->name.c_str() ? a_geo->name.c_str() : "");
                if (name.find("[Ovl") == std::string_view::npos && name.find("[SOvl") == std::string_view::npos) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto        prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto        shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto        mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                const char* path = mat && mat->textureSet ? mat->textureSet->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr;
                const auto  tex = Lower(path ? path : "");
                if (!tex.empty() && tex.find("default.dds") == std::string::npos) {
                    found = true;
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return found;
        }

        // This mod saved over the Lazy Follower's preset (a .srmnpc.bak of her RaceMenu / Erin preset exists).
        bool LfSaved(const std::pair<std::string, std::string>& a_presets)
        {
            std::error_code ec;
            if (!a_presets.first.empty()) {
                auto jslot = PresetJslot(a_presets.first);
                jslot += ".srmnpc.bak";
                if (std::filesystem::exists(jslot, ec)) {
                    return true;
                }
            }
            if (!a_presets.second.empty()) {
                auto erin = PresetPath(a_presets.second);
                erin += ".srmnpc.bak";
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
                own = npc ? g_ownLooks.find(npc->GetFormID()) : g_ownLooks.end();
            }
            if (HasOwnPreset(actor) || HasPaint(actor)) {  // 0.4.101: colours / makeup / paints are not head data
                out.emplace_back("Modified");
                continue;
            }
            out.emplace_back(own == g_ownLooks.end() ? "?" : SameAsOwnLook(npc, own->second) ? "Default" : "Modified");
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
        for (const auto& [id, own] : g_ownLooks) {
            if (lfBases.contains(id)) {
                continue;
            }
            auto npc = RE::TESForm::LookupByID<RE::TESNPC>(id);
            if (npc && !SameAsOwnLook(npc, own)) {
                out.push_back({ id, false });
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
                    const auto id = handler->LookupFormID(local, file->GetFilename());
                    if (id && std::none_of(out.begin(), out.end(), [id](const ModifiedForm& a_m) { return a_m.id == id; })) {
                        out.push_back({ id, false });
                    }
                    break;
                }
            }
        }
        return out;
    }

    void AfterReset3D(RE::Actor* a_actor)
    {
        if (g_slots && g_slots[1] && a_actor && reinterpret_cast<RE::Actor*>(g_slots[0]) == a_actor && (g_tintEdited || g_makeupChanged)) {
            WatchLiveTint();  // 0.4.151: after her rebuild (skee puts her saved tint file back) her session colours again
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
            RE::DebugNotification("ShowRaceMenu NPC: she is a Lazy Follower - use Reset Lazy Follower");
            logger::info("RealMenu: Reset NPC - {} [{:08X}] has a Lazy Followers preset, not reset", name, a_npc->GetFormID());
            return;
        }
        RaceSwitch::ForgetActor(a_npc->GetFormID(), "Reset NPC");  // 0.4.131: her other race / sex looks go too
        if (!g_ownLooks.contains(base->GetFormID())) {
            RE::DebugNotification("ShowRaceMenu NPC: no original look kept for this NPC");
            logger::info("RealMenu: Reset NPC - no own look kept for {} [{:08X}] (base {:08X}: made while playing)", name, a_npc->GetFormID(), base->GetFormID());
            return;
        }
        logger::info("RealMenu: Reset NPC - {} [{:08X}] (base {:08X})", name, a_npc->GetFormID(), base->GetFormID());
        if (const auto own = OwnPresetName(a_npc); !own.empty()) {  // 0.4.98: her own preset (colours) goes too
            std::error_code ec;
            const bool      had = std::filesystem::remove(PresetJslot(own), ec);
            std::filesystem::remove(PresetDds(own), ec);
            std::lock_guard lock(g_ownLookLock);
            g_ownLookFiles.erase(OwnStem(own));
            g_ownLookApplied.erase(own);
            if (had) {
                logger::info("RealMenu: Reset NPC - her own preset {} deleted", own);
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
        chain->Then([handle, base, switched](Papyrus::Done d) {
            SKSE::GetTaskInterface()->AddTask([handle, base, switched, d]() {
                if (auto actor = handle.get()) {
                    *switched = RestoreOwnRaceAndBody(actor.get(), base);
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
                    return false;
                }
                g_holdResetOf = id;  // released in the task below, whatever the load did
                return Papyrus::CallStatic("CharGen", "LoadCharacterEx", d, npc.get(), npc->GetRace(), RE::BSFixedString(clean), std::int32_t(0));
            });
            chain->Then([base](Papyrus::Done d) { return Papyrus::CallStatic("CharGen", "ClearPreset", d, base); });
            chain->Then([base](Papyrus::Done d) {
                SKSE::GetTaskInterface()->AddTask([base, d]() {
                    RestoreOwnLook(base);  // the load's race defaults / weight 0 back to her own (her 3D already shows it)
                    g_holdResetOf = 0;
                    logger::info("RealMenu: Reset NPC - skee's sculpt / custom morphs erased (clean load, no rebuild)");
                    d(Papyrus::Variable{});
                });
                return true;
            });
        } else {
            logger::warn("RealMenu: Reset NPC - clean RaceMenu preset not written: face sculpt / extra morphs may stay");
        }
        // 0.4.100: overlay nodes already on her 3D shown blank again (their overrides are gone).
        chain->Then([handle](Papyrus::Done d) {
            auto npc = handle.get();
            return npc && Papyrus::CallStatic("NiOverride", "RevertOverlays", d, static_cast<RE::TESObjectREFR*>(npc.get()));
        });
        chain->Then([handle](Papyrus::Done d) {
            auto npc = handle.get();
            return npc && Papyrus::CallStatic("NiOverride", "RevertHeadOverlays", d, static_cast<RE::TESObjectREFR*>(npc.get()));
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
                            from = "her preset's race";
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
                            from = "her look kept in this save";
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
                        logger::info("RealMenu: old save - {} [{:08X}] is {} but her preset {} is for other races; which one is not known - left",
                            actor->GetDisplayFullName(), id, now->GetFormEditorID(), preset);
                        continue;
                    }
                    logger::info("RealMenu: old save (no preset files in it) - {} [{:08X}] race {} -> {} ({}): her preset {} is made for it",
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
}
