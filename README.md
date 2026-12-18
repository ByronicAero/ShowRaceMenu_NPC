# ShowRaceMenu NPC

Allow ShowRaceMenu to work on NPC in realtime.

An SKSE plugin that opens the game's **real RaceMenu** on an NPC. Every slider, preset, makeup layer, overlay and
RaceMenu add-on works on the NPC the way it works on your own character, live while you drag - no stand-in, no copy of
the NPC's look onto the player. The menu's reads of "the player" are pointed at the NPC while it is open and put back
when it closes.

**Version 1.0.** One DLL for Skyrim **SE 1.5.97**, **AE 1.6.1170** and **1.7.104**. Tested with my own load orders on
those three; please report what you find with yours (see Reporting a problem). It uses CommonLibSSE-NG with Address
Library; every game address is mapped through the Address Library file of the build it runs on, so other 1.6 builds
should load it too, but they are not tested - a part whose game code differs turns itself off and shows up under
**Plugin status** (see below). Save before using it.

## Requirements

| Skyrim | SKSE64 | RaceMenu |
|---|---|---|
| SE 1.5.97 | 2.0.20 | 0.4.16 (SE), or UBE 2.0's own RaceMenu build |
| AE 1.6.1170 | 2.2.6 | 0.4.20 (AE) |
| 1.7.104 | 2.3.1 | 0.5.0 (beta - the only RaceMenu for 1.7) |

Also needed on every version:

| Mod | Version (tested) |
|---|---|
| Address Library for SKSE Plugins | the file for your game version (tested: All in one) |
| SKSE Menu Framework | 3.23 (Nexus file version; it reports 3.8 to plugins) |

Only the RaceMenu builds above are supported: their skee64.dll code is checked byte by byte, and with any other build
the parts that need it turn themselves off (Plugin status says which).

## Known RaceMenu 0.5.0 bugs

RaceMenu 0.5.0 (the only RaceMenu for Skyrim 1.7) is a beta and has a few bugs of its own: paints don't show up, and
Export Head doesn't save anything. It happens on your own character too, so it isn't ShowRaceMenu NPC. Your NPC's face
colours are still saved. If you have RaceMenu 0.5.0, you'll see this note in Plugin Status as well.

## Optional

Each has its own handling, used only when that mod is installed - Plugin status lists which are found.

| Mod | Version (tested) | What the plugin does for it |
|---|---|---|
| Lazy Followers NG | 1.5.5 | edits are saved into the follower's preset; Reset Lazy Follower; back on its own race it gets its original look; inventory hooks shared |
| UBE 2.0 | U.0.7 | UBE face texture set kept right on race changes / resets |
| Erin Race | 1.4.28 | Erin skin / eyes / parts on a switch to Erin, Erin positioner sliders on the NPC |
| High Poly Head | 1.4 | head part swaps (old mesh taken off); its extra sliders (list only in its BSA) read by RaceMenu |
| RaceMenu Enhancer (needs FLICK) | 3.0.2 | camera and idle buttons on the NPC (the pause button still pauses you) |
| The New Gentleman | 4.2.7 | genital size / addon per NPC, kept per race + sex; covered under clothes after a race / sex change |
| Expressive Facegen Morphs | 1.0 | edited NPC heads keep the vanilla head shape (no head through vanilla hair) |

## Recommended

- [ShowRaceMenu NG](https://www.nexusmods.com/skyrimspecialedition/mods/173086) by Seb263 (tested 1.0.5): keeps your
  stats, skills and level when you change your own race in RaceMenu (Show RaceMenu on yourself).
- CBBE 3BA (tested 2.47): the body the mod was tested with (body sliders work on NPCs through RaceMenu as usual).

## Features

SKSE Menu Framework section **ShowRaceMenu NPC** (or its own window with a hotkey):

- **Logging page**
  - Actors list: tabs **Scan** (nearby), **Find** (every actor and NPC record), **Recent** (last 30 edited / picked),
    **Modified** (NPCs you edited and saved with Done); a search box per tab; filters (Sex / Race - also RaceMenu Races / Relations /
    Location / Mod; Ctrl / Shift + click for several values, right-click to exclude, several allowed) - kept between games;
    **Hide Generic Names** (actors sharing a generic name).
    Each filter value shows its count (`Ally (4)`); click a column header to sort by it (again = reverse).
    State column: red **Mis.** when an edited look uses parts / textures whose mod is no longer installed.
    Right-click: Open RaceMenu (several = a queue, with Stop RaceMenu Queue), Reset NPC (several at once), Teleport to Me / to Actor,
    **Find Missing Part** (what of the saved look is not installed).
    **NPC Addon** column: the plugin that really changed the NPC's look; **Frozen** column + filter.
  - Options (all off on a fresh install - tick the ones you want): Yes / No boxes before loading / saving a preset and
    importing / exporting a head (Sculpt); **Keep Modified NPC into a New Save**; **Full Inventory Player / NPC**; **Auto Save
    after Done** - a normal game save after RaceMenu on an NPC closes with Done and a change (each save keeps its own NPC
    looks); only this mod's last 3 are kept; **Safety Mode Toggle** - on: edited NPCs show their normal look (saved looks not
    put on, edits kept) - for checking whether a saved look causes crashes after loading; **Logging** - detailed lines in ShowRaceMenuNPC.log for bug reports.
  - In an NPC's trade window: **Ctrl + click** (key: Hotkeys page > Inventory Equip Toggle) a weapon / armor / ammo / torch - on the NPC's side it is equipped /
    taken off on the NPC, on your side it is given and equipped. The NPC may switch back to its own outfit later.
  - **Plugin status**: version, every warning / error since the game started (also missing parts of edited looks),
    which of the mods above are installed; why RaceMenu is silent if it doesn't answer (read from skse64.log).
  - **Crash safety**: a saved look that was going on when the game crashed twice in a row is held back automatically
    (that NPC shows its normal look; **Allow Again** puts it back).
- **Hotkeys page** (each with Clear): Open Window (also inside RaceMenu), ShowRaceMenu Player (yourself), Open NPC Inventory (the NPC
  under the crosshair), Inventory Equip Toggle, ShowRaceMenu NPC, Reset NPC, Stop RaceMenu Queue,
  **Freeze NPC Toggle** (the NPC in front of you stands still - easier to target; let go again when you go to another area:
  through a door / load screen or into another worldspace),
  and under **Hotkeys when RaceMenu is Open** (yours or an NPC's): **Outfit Toggle**, **Helmet Toggle** (helmets, hoods - also NPC-only ones like Serana's -, circlets), **Reset Current Look** (back to the look
  the menu opened with, menu stays open), **Leave** (same, then the menu closes),
  **Undo / Redo** (up to 100 steps per session).

Inside the menu:

- Face sliders, Eye Shape / Nose Type / Mouth Shape, Weight, colours, makeup, paints and body scales move the NPC live
  (also with SMP hairs and static replacer heads, e.g. Anima Nera's Serana).
- Sculpt tab: on the NPC's face (also faster to open and smooth with very detailed hair).
- Race / sex changes keep each race's own look while the menu is open (switch away and back = its edits and colours
  back). Back on its own race + sex, an NPC (also a Lazy Follower) gets its own look again; another race starts with the
  parts and face the game gives that race.
- Presets load onto the NPC.
- NPC replacers (tested: Northbourne NPCs, Bijin NPCs SE, Chooey's Choice Eudora, Nyrified Riverwood Delphine): the
  replacer's face, skin, colours and textures are kept; head parts whose mesh is only in the replacer's baked head are taken
  out of it; RaceMenu's extra sliders (High Poly Head, ECE, Expressions) work on its head; a picked eye sits where the
  replacer's own eyes sat (also after Done and in the world).
- Done saves the look: a default NPC gets its own look files (`SRMNPC_<name>_<plugin>_<id>.jslot` + `.dds` in
  `CharGen\Exported`); a Lazy Follower's look goes into its Lazy Followers preset. Reset NPC puts the plugin look back.
- Each save keeps its own copy of the NPC looks - save after Done (or turn on Auto Save after Done). A hair colour picked
  in RaceMenu is kept after loading, also on NPCs whose hair colour is part of their original head.
- Your saves stay with your character in the Load menu (RaceMenu on an NPC does not make you a new character).

### Files the mod creates (MO2: in Overwrite)

| Path (in Data) | What | Delete? |
|---|---|---|
| `meshes\ShowRaceMenuNPC\morphs.ini`, `expressions.ini` | RaceMenu slider lists (copied from BSAs, Expressions, same-mesh heads) | safe - made again at the next start |
| `meshes\ShowRaceMenuNPC\Extracted\` | head part meshes taken out of replacers' baked heads | safe - made again at the next start |
| `meshes\actors\character\facegenmorphs\morphs\ShowRaceMenuNPC\` | Expressions morph files for replacer heads | safe - made again at the next start |
| `SKSE\Plugins\CharGen\Exported\SRMNPC_*.jslot`, `Textures\CharGen\Exported\SRMNPC_*.dds` | your NPC edits | no - Reset NPC removes them per NPC |
| `Textures\CharGen\Exported\ShowRaceMenuNPC\` | temporary copies of a face colours file (the game keeps an old picture of a rewritten file in memory) - deleted again automatically | safe |
| `SKSE\Plugins\ShowRaceMenuNPC\ShowRaceMenuNPC.json` | hotkeys, options, Actors filters | no (your settings) |

Log: `Documents\My Games\Skyrim Special Edition\SKSE\ShowRaceMenuNPC.log` (the previous run: `ShowRaceMenuNPC.old.log`).

## Reporting a problem

1. Tick **Logging** on the Logging page, then do it again (the log gets the detailed lines).
2. Write down what you did, step by step, and what you saw.
3. Send `ShowRaceMenuNPC.log` (after a crash + restart: `ShowRaceMenuNPC.old.log`) and your load order (RaceMenu,
   body / head mods, follower framework). The Logging page's **Plugin status** list helps too.

## Building

Needs:

- Visual Studio 2022 or 2026 (or its Build Tools) with "Desktop development with C++" (includes CMake and Ninja)
- Git for Windows
- [vcpkg](https://github.com/microsoft/vcpkg), with the `VCPKG_ROOT` environment variable pointing to it:
  ```
  git clone https://github.com/microsoft/vcpkg
  vcpkg\bootstrap-vcpkg.bat -disableMetrics
  set VCPKG_ROOT=<full path to that vcpkg folder>
  ```

Then, in an **x64 Native Tools Command Prompt** opened in this folder:

```
cmake --preset release
cmake --build --preset release
```

CommonLibSSE-NG, MinHook, spdlog, nlohmann-json and DirectXTex are downloaded on the first run. The DLL is
`build/release/package/SKSE/Plugins/ShowRaceMenuNPC.dll`. The folder path must not contain `&`.

Game addresses are written as 1.6.1170 RVAs; `src/AddrTable.inl` maps them to Address Library IDs (Address Library ID of
the function / data each address belongs to + the offset inside it). A new game address needs a row there, and in
`src/AddrTableSE.inl` (1.5.97) and `src/AddrTable17.inl` (1.7.104). `cmake/PatchCommonLib.cmake` lets CommonLib 3.7 read
the 1.7 Address Library (format 5). `build.bat` (not in the repo) also runs `tests/Tests.cpp` before packing.

## Layout

| Folder | What |
|---|---|
| `src` | `main.cpp` (SKSE messages), `RealMenu.cpp` (the redirected RaceMenu session: player reads, skee, tints, Done / resets), `RaceSwitch.cpp` (race / sex looks, co-save, Reset Look / Leave / Undo), `Edit.cpp` (target, queue), `Menu.cpp` / `Logging.cpp` (pages), `Hotkey.cpp`, `Probe.cpp` (menu hooks), `HairPos.cpp`, `Anims.cpp` (Enhancer idles), `Tint.cpp`, `SkinTrace.cpp` (skin log), `Status.cpp` (Plugin status), `Teleport.cpp`, `Inventory.cpp` (Open Inventory, full inventory lists), `BakedTint.cpp` (replacer NPCs' baked colours), `AutoSave.cpp` (Auto Save after Done), `Addr.cpp` + `AddrTable*.inl` / `SiteTable*.inl` (game addresses per Skyrim build), `Skee.cpp` (RaceMenu builds' skee64 addresses, Sculpt tab fixes), `LookGuard.cpp` (crash hold-back, Safety Mode), `PluginLooks.cpp` (NPC Addon column), `Papyrus.cpp`, `Profile.cpp` (off) |
| `include` | precompiled header, shared helpers (`Util.h`, `TextUtil.h`), `SkseLog.h`, SKSE Menu Framework header |
| `tests` | `Tests.cpp` - checks of the plain text / file name helpers (no game needed) |
| `cmake` | `PatchCommonLib.cmake` (Skyrim 1.7 support in CommonLib 3.7) |

## License

GNU General Public License v3.0 - see `LICENSE`. You may use, change and share this mod; if you release a version
built from this code (a fork, a fix, a plugin that includes parts of it), its source must be released too, under the
same license, with the credits kept. The libraries it is built with keep their own licenses (`THIRD-PARTY-NOTICES.md`).

## Credits

- Made by Byronic, with Claude (Anthropic's AI assistant) assisting with the code, reverse engineering and testing
  analysis.
- expired6978 - RaceMenu (skee64)
- SKSE Team - SKSE64
- meh321 - Address Library for SKSE Plugins
- Thiago099 - SKSE Menu Framework
- CharmedBaryon and contributors - CommonLibSSE-NG
- Ghidra and Frida - used for the reverse engineering
- The authors of the mods listed above.
- Third-party code compiled into the DLL (MinHook, nlohmann/json, spdlog / {fmt}, DirectXTex): see `THIRD-PARTY-NOTICES.md`.
