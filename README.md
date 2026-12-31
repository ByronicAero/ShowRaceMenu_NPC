# ShowRaceMenu NPC

Allow ShowRaceMenu and RaceMenu to edit on a NPC in real time.

**[Download on Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/201902)**

This SKSE plugin opens the game's own RaceMenu on an NPC instead of on you. Sliders, presets, makeup, overlays and
RaceMenu add-ons all work on the NPC just like they do on your character, and you see the changes while you drag.
There's no stand-in and nothing gets copied onto the player. While the menu is open, everything RaceMenu reads about
"the player" is pointed at the NPC, and it all goes back to normal when you close it.

Version 2.0. One DLL works on Skyrim SE 1.5.97, AE 1.6.1170 and 1.7.104. I've tested it with my own load orders on
those three, so if something acts up in yours, please let me know (see Reporting a problem below). Other 1.6 builds
should load it too through Address Library, but I haven't tested them. If some part of the game code doesn't match
what the plugin expects, that part just switches itself off and you'll see it listed under Plugin status.

Please make a save before you try it.

Curious how it does all this? [How it works](HOW-IT-WORKS.md) explains how the mod points RaceMenu at an NPC, and how it
tells races, sexes and NPC replacers apart.

Making a mod that edits NPCs? [Things to watch out for](THINGS-TO-WATCH-OUT-FOR.md) lists the problems I ran into, so you don't have
to find them all yourself.

## Requirements

| Skyrim | SKSE64 | RaceMenu |
|---|---|---|
| SE 1.5.97 | 2.0.20 | 0.4.16 (SE), or the RaceMenu build that comes with UBE 2.0 |
| AE 1.6.1170 | 2.2.6 | 0.4.20 (AE) |
| 1.7.104 | 2.3.1 | 0.5.0 (beta, the only RaceMenu for 1.7) |

You also need these on every version:

| Mod | Version I use |
|---|---|
| Address Library for SKSE Plugins | the one for your game version (I use the All in one) |
| SKSE Menu Framework | 3.23 (that's the Nexus file version, it reports 3.8 to plugins) |

Only the RaceMenu versions above are supported. The plugin checks RaceMenu's code before touching it, so with any
other version the parts that depend on it stay off, and Plugin status tells you which.

## Updating from 1.0

Back up your saves, then replace the old version. You don't need a new game, and your NPC edits stay.

- Before you update, load the save with the NPC edits you like most and save it once. From 2.0 on, every save shows the
  same edits.
- If you use Lazy Followers NG, update it to 1.5.9 too.
- Your edits also show up in new games now, so the option "Keep Modified NPC into a New Save" is gone. Auto Save after
  Done is gone too, because the edits aren't in your saves anymore.
- Don't go back to 1.0 after saving with 2.0, or your NPC edits won't show.

## RaceMenu 0.5.0 has a few bugs of its own

RaceMenu 0.5.0 is still a beta. Paints don't show up and Export Head doesn't save anything. This happens on your own
character too, so it's not something ShowRaceMenu NPC causes. Your NPC's face colours still get saved. If you're on
0.5.0 you'll see a note about this in Plugin status as well.

## Optional mods

You don't need any of these. If you have them, the plugin handles them, and Plugin status shows which ones it found.

| Mod | Version I tested | What the plugin does for it |
|---|---|---|
| Lazy Followers NG | 1.5.10 | edits are kept in their own files and the follower's preset stays original, Reset Lazy Follower, original look back on its own race, shared inventory hooks. Older versions work, but there an edit goes into the follower's preset |
| UBE 2.0 | U.0.7 | keeps UBE's face textures right after race changes and resets |
| Erin Race | 1.4.28 | Erin skin, eyes and parts when you switch to Erin, Erin's positioner sliders work on the NPC |
| High Poly Head | 1.4 | head part swaps work properly, its extra sliders show up in RaceMenu |
| RaceMenu Enhancer (needs FLICK) | 4.0.0 | camera and idle buttons work on the NPC (the pause button still pauses you) |
| Lifecast | 1.8.1 | stays closed while you edit an NPC, because it can only edit your own character. NPCs open in the normal RaceMenu |
| EVG Conditional Idles | 1.51 | its NPC idles (hands covering, cold, tired and so on) pause while RaceMenu is open on an NPC, so nothing hides what you edit |
| OSkin NG | not tested in game yet | skins it gives to you or an NPC are left alone and don't end up in a saved look |
| Mu Dynamic NormalMap | 2.1.13 | the normal maps it makes stay on faces and bodies when you edit an NPC |
| Hair Positioner | 2.6 | works on the NPC, and moved hair stays in place after loading a save |
| The New Gentleman | 4.2.7 | size and addon per NPC, kept per race and sex |
| Expressive Facegen Morphs | 1.0 | its sliders work on the NPC. On another race the head can show through some vanilla hair |

## Recommended

- [ShowRaceMenu NG](https://www.nexusmods.com/skyrimspecialedition/mods/173086) by Seb263 (I tested 1.0.5). It keeps
  your stats, skills and level when you change your own race in RaceMenu.
- CBBE 3BA (I tested 2.47). That's the body I tested with. Body sliders work on NPCs through RaceMenu as usual.

## What it does

Everything lives in the ShowRaceMenu NPC section of SKSE Menu Framework. You can also give it its own window with a
hotkey.

### Logging page

Click Options, Plugin Status or NPCs to hide what's under it, click again to show it. The mod remembers it.
While NPCs is closed, Compatible Mods and Warning show their whole list instead of 5 lines.

The NPC list has five tabs:

- Scan: NPCs near you
- Find: every actor and NPC record. Dead ones have (dead) after their name and can't be brought to you with Teleport to Me
- Recent: the last 30 you edited or picked. Clear Recent empties the list, or right-click an NPC to take just that one off
- Modified: the NPCs you edited and saved with Done. You can export them or reset them all (Reset All) here, or right-click one and pick Reset NPC
- Import: packs with edited NPCs, from you or from other people

Each tab has a search box. You can filter by sex, race (including just the races RaceMenu lists), relationship,
location and mod. Ctrl or Shift + click picks several values, right-click excludes one, and the filters are remembered
between games. Each value shows how many NPCs match, and clicking a column header sorts by it (click again to reverse).
"Hide Generic Names" hides the guards, bandits and so on that share a name.

A red "Modified" in the State column means an edited look uses something from a mod you no longer have. Hover over it to
see what, one row for each part (Hair, Brow, Makeup and so on). An orange "Modified" means the look is held back because the
game crashed twice in a row while loading it. The NPC Addon column shows which plugin actually changed that NPC's look, and
the Frozen column shows who's frozen in place.

Random NPCs like bandits, guards and soldiers are in the list but can't be edited (their Base Form ID starts with FF). The game
keeps them in your save, so an edited look would stay there even without this mod. Reset NPC and Clean Everything still work
on ones you edited with an older version.

Right-click an NPC to open RaceMenu on it (pick several and they open one after another), reset it, freeze it, teleport it
to you or yourself to it. Send Back returns an NPC you brought over.

NPCs with the Location "Not Placed" aren't in the game world yet. You can still use Open RaceMenu, Open Inventory, Teleport
to Me and Reset NPC on them. If Send Back finds no place an NPC came from, it asks before it removes that NPC.

Some followers, like Cubbi, have horns that belong to their body, so the Hair slider can't remove them. Those NPCs get an
NPC Horns slider under Hair in RaceMenu: 0 hides the horns, 1 shows them. Press Done to keep it. Your own character gets
the slider too while you're wearing a preset from one of those NPCs.

### Your edits and your saves

An edited NPC has the same look in all your saves and in new games, always the newest one. The edits are not stored in your
saves. If you take the mod out, your NPCs are back to normal in every save you made with version 2.0. Older saves are
cleaned the next time you load and save them.

Lazy Followers have their newest look in every save too. With Lazy Followers NG 1.5.9 or newer their own presets are never
changed, so without this mod they look like they did before.

Your own character is saved as always. If you loaded an NPC's preset on yourself, use Reset Player before you turn the mod
off, or your face will look wrong.

The mod compresses its own files automatically, so edited NPCs take up little space. In one test, 210 MB of files used
only 19 MB on the drive. Windows shows this as "Size on disk" in the folder's Properties.

### Sharing your NPCs

Export on the Modified tab saves your edited NPCs as a pack. The pack is a folder in
`SKSE\Plugins\ShowRaceMenuNPC\Shared`, and you can turn it into a normal mod. It comes with a list of the mods the looks
need. It never contains files from other mods, so whoever uses the pack needs those mods too.

The Import tab lists every pack you have installed and tells you if something is missing. An imported look belongs to its
pack: turn the pack off and the look is gone, turn it back on and it returns. Lazy Followers can't be exported.

### Clean Everything and Reset Player

Clean Everything resets every NPC you edited, takes an NPC's preset off your own character and deletes the files the mod
made. Presets you saved yourself are kept. It can't be undone, so save a look as a preset first if you want to keep it.

Reset Player gives your own character the look from before the last preset or race change.

Options (Dynamic Head Hair and the three Unisex options start on, the others start off):

- Confirm Presets and Sculpts: asks before loading a preset or importing a head, and before a save or export replaces a file
- Auto Correct Apply Preset: loading a preset on an NPC or yourself first switches to the preset's race and sex.
  Greyed out while RaceMenu Enhancer's own Switch Race/Sex is on (it's slow on NPCs): turn that one off in its Presets panel
- Full Inventory Player / NPC: inventory lists show everything, including hidden items
- Safe Mode: while it's on, edited NPCs show their normal look, and an NPC's look you loaded on your own
  character stays off after a load. Your edits are kept. Use it if the game keeps crashing right after loading a save, to
  check if a saved look is the cause. NPCs you edited can't be edited again until it's off.
- Dynamic Head Hair: normal hairs fit custom races with a bigger or smaller head, like Frieren
- Unisex Hair, Unisex Facial Hair, Unisex Scars: the other sex's parts in RaceMenu's Hair, Facial Hair and Scars sliders
- Logging: writes extra detail to the log. Turn it on before you report a problem.
- Tab Search Symbol: the symbol that takes you to a tab in RaceMenu's search, ! by default. Pick any symbol you like. Clear
  turns it off, Reset puts ! back

There's also some crash protection built in. If the game crashes twice in a row while a saved look is being put on an
NPC, that look gets held back and the NPC shows its normal look. Click Allow Again to try it again.

When you trade with an NPC, Ctrl + click a weapon, armor, ammo or torch to put it on or take it off the NPC. On your
side of the window, Ctrl + click gives the item to the NPC and equips it. You can change the key on the Hotkeys page
(Inventory Equip Toggle). The NPC might switch back to its own outfit later, that's normal.

Plugin status shows the version, every warning and error since the game started (including missing parts of edited
looks), which of the optional mods are installed, and why RaceMenu isn't answering if that happens.

### Hotkeys page

Enter alone can't be a hotkey for use inside RaceMenu, because RaceMenu uses it too. Ctrl + Enter works.

Every hotkey has a Clear button. Safe Mode also has Reset, which puts it back to Alt + F.

- Open Window (works inside RaceMenu too)
- ShowRaceMenu Player: RaceMenu on yourself
- ShowRaceMenu NPC: RaceMenu on the NPC you're looking at
- Open NPC Inventory: the inventory of the NPC under your crosshair
- Inventory Equip Toggle
- Reset NPC
- Reset Player: your own character gets its look back from before the last preset or race change
- Safe Mode (Alt + F): hold it, load the save, and let go once the loading screen shows. Edited NPCs show their normal look
  until you load again
- Stop RaceMenu Queue
- Freeze NPC Toggle: stops the NPC in front of you, animations too, so it's easier to target. It's let go when you go
  through a door, a load screen or into another worldspace.

And while RaceMenu is open (on you or an NPC). They do nothing while a text box is open (name, search, preset name):

- Outfit Toggle
- Helmet Toggle (helmets, hoods including NPC-only ones like Serana's, circlets)
- Reset NPC / Reset Player: resets the one you're editing. It asks first, then RaceMenu closes and opens again
- Leave: back to how it looked when you opened the menu, and the menu closes
- Undo / Redo (up to 100 steps per session)

### In the menu

- Face sliders, Eye Shape, Nose Type, Mouth Shape, Weight, colours, makeup, paints and body scales all update on the
  NPC while you drag. That includes NPCs with SMP hair and replacer heads like Anima Nera's Serana.
- The Sculpt tab works on the NPC's face, opens fast and stays smooth even with very detailed hair.
- Change race or sex and each one keeps its own look while the menu is open, so you can switch away and come back to
  your edits and colours. When an NPC goes back to its own race and sex it gets its own look back. A new race starts
  with whatever face and parts the game gives that race.
- Presets load onto the NPC. A preset you save from an NPC replacer also keeps its face shape, textures, body skin, hair
  meshes and height, and you can load it on another NPC or on your own character. One saved from an Erin NPC also brings
  its Erin skin texture and extra colours when you load it on yourself.
- RaceMenu's search box finds sliders in every tab. Type a tab's name, like hair or paint,
  and you get only what's in that tab. Put a ! in front to go to the tab itself: !mak is enough for Makeup.
  Picking another tab clears the search.
- Facial Hair Color (below Facial Hair) and Brow Color (below Brow Type) work for NPCs and your own character. Both match
  the hair color until you pick another one. Set the slider to 0 to match the hair again. They only show up if you can change
  that part on the character, and Hair Color only if there's more than one hair to pick.
- Some followers, like Cubbi, have extra ears. Those NPCs get an NPC Extra Ears slider under Hair, so you can change them or
  take them off.
- While a preset or a race or sex change is still being put on, RaceMenu waits a moment. If you press Done too early, it
  finishes the look first. Click another race while one is still loading and it comes next. If you click several, the last
  one counts.
- NPCs with a race of their own, like Gore, have that race in the Race tab, so you can change it and go back.
- Some custom races, like Frieren, Loona or Mal0, have hair or eyebrows that ignore Hair Color, or a face that ignores Expressions.
  Hair Color works on NPCs and your own character with the mod, Expressions on NPCs. The eyebrows follow the hair color until you
  pick a Brow Color.
- The Body, Hand, Foot and Face Paint tabs have a slider at the top, like Body Paint Slots. It sets how many paints and tattoos
  fit there, for NPCs and your own character, up to 127. New rows show up right away, without a restart. RaceMenu's files aren't
  changed. RaceMenu's own number is the lowest. More slots can cost FPS, and if you go lower again, paints in the missing
  slots are hidden until you go back up.
- Reset Expressions, at the top of the Expressions tab, sets every expression back to 0. RaceMenu Undo brings them back.
- Unisex Hair, Unisex Facial Hair and Unisex Scars in Options put the parts made for the other sex into RaceMenu's own Hair,
  Facial Hair and Scars sliders, after the normal ones, so a woman can have a beard. They work with RaceMenu's Choose Part and
  RaceMenu Enhancer's part picker too. Changing one counts the next time you open RaceMenu.
- The NPC doesn't blink while you edit it.
- NPC replacers keep their face, skin, colours and textures (I tested Northbourne NPCs, Bijin NPCs SE, Women of
  Skyrim Refined, Chooey's Choice Eudora and Nyrified Riverwood Delphine). Parts that only exist inside a replacer's baked head get pulled out of it,
  RaceMenu's extra sliders (High Poly Head, ECE, Expressions) work on its head, and a new eye pick sits where the
  replacer's own eyes were.
- Done saves the look. A regular NPC gets its own look files (`<name>_<id>.jslot` and `.dds` in the
  `CharGen\ShowRaceMenuNPC` folders), and a Lazy Follower's look goes in the `Followers` folder there. Reset NPC brings back
  the original look.
- You don't have to save the game after Done, the look is already in its files. A hair colour you pick stays after loading,
  even on NPCs whose hair colour normally comes from their original head.
- Your saves stay with your character in the Load menu. Opening RaceMenu on an NPC doesn't turn you into a new
  character.

### RaceMenu fixes and extras

These are about RaceMenu itself, so they work on your own character too, not only on NPCs. RaceMenu's files aren't changed.

**Fixed**

- Search: typing right after RaceMenu opened did nothing.
- Search: a word you left in the search box stayed on when you picked another tab, so that tab only showed the sliders that matched it.
- Presets tab: RaceMenu lagged when you moved the mouse over the files in Load Preset, most of all with sculpted presets.
- Sculpt tab: it took long to open with very detailed hair.
- Sculpt tab: the lines on the preview head flickered between thick and thin.
- The game stopped for a moment when a face with many extra sliders was loaded, like a UBE face.
- A saved face shape made on another head could crash the game.
- Hair Color: the color square changed a moment later than the hair.
- Your character jumped a moment after your own RaceMenu opened, and the skin was too dark until then.

**Added**

- The search finds sliders in every tab. Type ! and the start of a tab's name, like !mak, to go to that tab.
- Undo and Redo, up to 100 steps, with hotkeys.
- Facial Hair Color and Brow Color.
- Paint Slots: more room for paints and tattoos, without a restart.
- Parts made for the other sex in the Hair, Facial Hair and Scars sliders, like a beard for a woman.
- Reset Expressions: one slider that sets every expression back to 0.
- Each race and sex keeps its look while RaceMenu is open, so you can switch away and come back.
- A question before you load a preset or save over one, if you turn on Confirm Presets and Sculpts.

### Files the mod makes (in MO2 they end up in Overwrite)

| Path (in Data) | What it is | Safe to delete? |
|---|---|---|
| `meshes\ShowRaceMenuNPC\morphs.ini`, `expressions.ini` | slider lists for RaceMenu | yes, they get made again next start |
| `meshes\ShowRaceMenuNPC\Extracted\`, `Parts\`, `Spare\` | head part meshes pulled out of replacers' baked heads, and small spare files for new ones | yes, made again when they're needed |
| `meshes\actors\character\facegenmorphs\morphs\ShowRaceMenuNPC\` | Expressions files for replacer heads | yes, made again next start |
| `SKSE\Plugins\CharGen\ShowRaceMenuNPC\*.jslot`, `Textures\CharGen\ShowRaceMenuNPC\*.dds` (before 2.0: `SRMNPC_*` in the `Exported` folders, moved at the next game start) | your NPC edits, Lazy Followers in `Followers` | no, use Reset NPC to remove one |
| `Textures\CharGen\ShowRaceMenuNPC\Saved` | face colours that saves from test versions before 2.0 still use. Nothing new is added, and files no save uses are deleted at the next start | only if you don't need those saves |
| `SKSE\Plugins\CharGen\ShowRaceMenuNPC\Backup\` | original presets of Lazy Followers edited with an older version (Reset Lazy Follower puts them back) | no |
| `SKSE\Plugins\CharGen\ShowRaceMenuNPC\Backup\Packs off\` | imported looks whose pack is turned off | yes, but then import them again |
| `SKSE\Plugins\ShowRaceMenuNPC\Shared\` | the packs you exported | only if you don't need the pack |
| `SKSE\Plugins\ShowRaceMenuNPC\ResetNPCs.txt` | which NPCs you reset, so an older save doesn't bring the edit back | no |
| `SKSE\Plugins\CharGen\ShowRaceMenuNPC\Backup\Looks\` | the last 20 NPC looks that went away because you loaded an older save. To use one, copy it to `CharGen\Presets` and load it in RaceMenu's Presets tab | yes |
| `Textures\CharGen\ShowRaceMenuNPC\Temp\` | temporary copies of face colour files, cleaned up on their own | yes |
| `SKSE\Plugins\ShowRaceMenuNPC\ShowRaceMenuNPC.json` | your hotkeys, options and filters | no |

The log is at `Documents\My Games\Skyrim Special Edition\SKSE\ShowRaceMenuNPC.log`. The one from your previous run is
`ShowRaceMenuNPC.old.log`.

## Crashing

The mod protects your save by itself. If the game crashes twice in a row while loading an edited look, that look is
turned off the next time you load. The NPC shows its normal look and gets an orange "Modified". Your edit isn't deleted.
To try it again, click Allow Again on the Logging page.

- Still crashing? Hold Alt + F while you load the save. This forces Safe Mode, all edited NPCs show their normal look
  until you load again. Your edits aren't deleted.
- If it loads, open the Modified tab and check the red and orange "Modified" in the State column. Hover over them to see
  what's wrong. Install the missing mod, or right-click the NPC and pick Reset NPC.
- Loaded a preset on your own character? Use Reset Player to get your own look back.
- Then save, and load again normally.

## Reporting a problem

1. Tick Logging on the Logging page and do the thing again, so the log has the details.
2. Write down what you did step by step and what you saw.
3. Send me `ShowRaceMenuNPC.log` (after a crash and restart, send `ShowRaceMenuNPC.old.log`) and your load order,
   mainly RaceMenu, your body and head mods and your follower framework. A screenshot of Plugin status helps too.

## Building it yourself

You'll need:

- Visual Studio 2022 or 2026 (or just the Build Tools) with "Desktop development with C++", which includes CMake and
  Ninja
- Git for Windows
- [vcpkg](https://github.com/microsoft/vcpkg), with `VCPKG_ROOT` set to its folder:
  ```
  git clone https://github.com/microsoft/vcpkg
  vcpkg\bootstrap-vcpkg.bat -disableMetrics
  set VCPKG_ROOT=<full path to that vcpkg folder>
  ```

Then open an x64 Native Tools Command Prompt in this folder and run:

```
cmake --preset release
cmake --build --preset release
```

The first run downloads CommonLibSSE-NG, MinHook, spdlog, nlohmann-json, DirectXTex and zlib. You'll find the DLL in
`build/release/package/SKSE/Plugins/ShowRaceMenuNPC.dll`. Keep `&` out of the folder path, it breaks the build.

Game addresses are written as 1.6.1170 addresses. `src/AddrTable.inl` maps them to Address Library IDs, and
`src/AddrTableSE.inl` / `src/AddrTable17.inl` do the same for 1.5.97 and 1.7.104, so a new address needs a row in all
three. `cmake/PatchCommonLib.cmake` teaches CommonLib 3.7 to read the 1.7 Address Library. `tests/Tests.cpp` checks the
small text and file name helpers and doesn't need the game.

## For other modders

Want to open the game's race menu on someone other than the player? The places where Skyrim's race menu reads the player
are in this repository, tested and working:

- 1.6.1170: `src/SiteTable16.inl` (115 places)
- 1.5.97: `src/SiteTableSE.inl`
- 1.7.104: `src/SiteTable17.inl`

`src/RealMenu/PlayerReads.cpp` explains the tables and shows how they are used. `src/Skee.cpp` has the matching places in RaceMenu itself. Use them if they help you, so nobody has to search for them
again. Just keep the credit and the license (GPL-3.0).

## Where things are

| Folder | What's in it |
|---|---|
| `src` | `main.cpp` (SKSE messages), `RealMenu.cpp` (the RaceMenu session itself, from opening to closing) with the `RealMenu` folder (one file per job, listed in `HOW-IT-WORKS.md`; the player reads are in `PlayerReads.cpp`), `RaceSwitch.cpp` (race and sex looks) with the `RaceSwitch` folder (Leave, Undo, body looks, saves), `Edit.cpp` (picking the NPC, the queue), `Menu.cpp` and `Logging.cpp` (the pages), `Hotkey.cpp`, `Probe.cpp` (menu hooks), `HairPos.cpp`, `SkinHair.cpp` and `SkinHorns.cpp` (hair and horns in a body skin), `PartColours.cpp` (own beard and brow colours), `PlainHair.cpp` (hair that ignores the hair colour), `HairFit.cpp` (Dynamic Head Hair: normal hairs on heads of another size), `RaceList.cpp` (custom races in the Race tab), `FacePaints.cpp` (keeps NPCs from turning invisible), `BodyLights.cpp` (no grey flash on Weight), `FaceShading.cpp` (no freeze when RaceMenu puts its sliders on a face), `Anims.cpp` (Enhancer idles), `Tint.cpp`, `SkinTrace.cpp` (skin log), `Status.cpp` (Plugin status), `Teleport.cpp`, `Inventory.cpp`, `BakedTint.cpp` (replacer colours), `GlobalLooks.cpp` (edits the same in every save), `SharePack.cpp` (Export and Import), `CleanSave.cpp` (the save after Clean Everything), `LookPack.cpp` and `ColourStore.cpp` (smaller colour files), `SculptLines.cpp` (Sculpt preview lines), `Addr.cpp` with `AddrTable*.inl` / `SiteTable*.inl` (game addresses per Skyrim version), `Skee.cpp` (RaceMenu versions, Sculpt tab fixes), `LookGuard.cpp` (crash protection, Safe Mode), `AddOns.cpp` (add-ons paused during an NPC edit), `PluginLooks.cpp` (NPC Addon column), `Papyrus.cpp`, `Profile.cpp` (lag sampler, not in the normal build) |
| `include` | precompiled header, shared helpers (`Util.h`, `TextUtil.h`), `SkseLog.h`, the parts of `src` that need no game code (`*Core.h`, `LookFiles.h`, `LookCache.h`, `EyeMatch.h`, `MaskImage.h`, `FaceSliders.h`, `FitsHead.h`, `HeadTilt.h`, `CameraEase.h`, `NifHairTints.h`, `TabSearch.h`, `TintableImage.h`), the SKSE Menu Framework header |
| `tests` | `Tests.cpp` |
| `cmake` | `PatchCommonLib.cmake` (Skyrim 1.7 support for CommonLib 3.7) |

## License

GNU General Public License v3.0, see `LICENSE`. You're free to use, change and share this mod. If you release
something built from this code (a fork, a fix, a plugin that uses parts of it), you have to release its source too,
under the same license, and keep the credits. The libraries it's built with keep their own licenses, see
`THIRD-PARTY-NOTICES.md`.

## Credits

- Made by Byronic. Claude (Anthropic's AI) helped with the code, reverse engineering and going through test results.
- expired6978 for RaceMenu
- The SKSE team for SKSE64
- meh321 for Address Library for SKSE Plugins
- Thiago099 for SKSE Menu Framework
- CharmedBaryon and contributors for CommonLibSSE-NG
- Acro for Erin Race
- Aietos and the OSkin contributors for OSkin NG
- hasaryo for Dynamic Helmet Hair
- qtuna for Hair Positioner, whose code showed how to move one character's hair without changing it for everyone else
- uniwars for the idea behind Safe Mode in Easy NPC Appearance Edit
- Awrawra for the idea behind undoing one slider at a time in Lifecast
- Ghidra and Frida, which I used for the reverse engineering
- Differential Equation for the mathematics in reverse engineering
- The authors of all the mods mentioned above
- The libraries compiled into the DLL (MinHook, nlohmann/json, spdlog / {fmt}, DirectXTex, zlib), see
  `THIRD-PARTY-NOTICES.md`
