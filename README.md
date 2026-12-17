# ShowRaceMenu NPC

Allow ShowRaceMenu to work on NPC in realtime.

An SKSE plugin that opens the game's **real RaceMenu** on an NPC. Every slider, preset, makeup layer, overlay and
RaceMenu add-on works on the NPC the way it works on your own character, live while you drag - no stand-in, no copy of
the NPC's look onto the player. The menu's reads of "the player" are pointed at the NPC while it is open and put back
when it closes.

**Beta.** Version 0.5.98. Built and tested on Skyrim **AE 1.6.1170** with one load order only (mine). It is not known
yet whether it works fully with other load orders or other versions of the mods below - please report what you find
(see Reporting a problem). It uses CommonLibSSE-NG with Address
Library; every game address is mapped through the Address Library file of the build it runs on, so other 1.6 builds
should load it, but they are not tested - a part whose game code differs turns itself off and shows up under
**Plugin status** (see below). Save before using it.

## Requirements

| Mod | Version (tested) |
|---|---|
| Skyrim Anniversary Edition | 1.6.1170 |
| SKSE64 | 2.2.6 |
| Address Library for SKSE Plugins | 13.0 (All in one, AE) |
| SKSE Menu Framework | 3.23 (Nexus file version; it reports 3.8 to plugins) |
| RaceMenu | 0.4.20 (AE) - only this version (its skee64.dll offsets are checked) |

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
  - Options: Yes / No boxes before loading / saving a preset and importing / exporting a head (Sculpt); **Keep Modified
    NPC into a New Save**; **Full Inventory Player / NPC**; **Auto Save after Done** - off by default; on: a normal game
    save after RaceMenu on an NPC closes with Done and a change (each save keeps its own NPC looks); only this mod's last 3 are kept.
  - In an NPC's trade window: **Ctrl + click** (key: Hotkeys page > Inventory Equip Toggle) a weapon / armor / ammo / torch - on the NPC's side it is equipped /
    taken off on the NPC, on your side it is given and equipped. The NPC may switch back to its own outfit later.
  - **Plugin status**: version, every warning / error since the game started (also missing parts of edited looks),
    which of the mods above are installed.
- **Hotkeys page** (each with Clear): Open Window (also inside RaceMenu), ShowRaceMenu Player (yourself), Open NPC Inventory (the NPC
  under the crosshair), Inventory Equip Toggle, ShowRaceMenu NPC, Reset NPC, Stop RaceMenu Queue,
  **Freeze NPC Toggle** (the NPC in front of you stands still - easier to target; let go again when you go to another area:
  through a door / load screen or into another worldspace),
  and under **Hotkeys when RaceMenu is Open** (yours or an NPC's): **Outfit Toggle**, **Helmet Toggle** (helmets, hoods - also NPC-only ones like Serana's -, circlets), **Reset Current Look** (back to the look
  the menu opened with, menu stays open), **Leave** (same, then the menu closes),
  **Undo / Redo** (up to 100 steps per session).

Inside the menu:

- Face sliders, Eye Shape / Nose Type / Mouth Shape, Weight, colours, makeup, paints and body scales move the NPC live.
- Race / sex changes keep each race's own look while the menu is open (switch away and back = its edits back). Back on
  its own race + sex, an NPC (also a Lazy Follower) gets its own look again; another race starts from that race's defaults.
- Presets load onto the NPC.
- NPC replacers (tested: Northbourne NPCs, Bijin NPCs SE, Chooey's Choice Eudora, Nyrified Riverwood Delphine): the
  replacer's face, skin, colours and textures are kept; head parts whose mesh is only in the replacer's baked head are taken
  out of it; RaceMenu's extra sliders (High Poly Head, ECE, Expressions) work on its head; a picked eye sits where the
  replacer's own eyes sat (also after Done and in the world).
- Done saves the look: a default NPC gets its own look files (`SRMNPC_<name>_<plugin>_<id>.jslot` + `.dds` in
  `CharGen\Exported`); a Lazy Follower's look goes into its Lazy Followers preset. Reset NPC puts the plugin look back.
- Each save keeps its own copy of the NPC looks - save after Done (or turn on Auto Save after Done).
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

1. Write down what you did, step by step, and what you saw.
2. Send `ShowRaceMenuNPC.log` (after a crash + restart: `ShowRaceMenuNPC.old.log`) and your load order (RaceMenu,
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
the function / data each address belongs to + the offset inside it). A new game address needs a row there.

## Layout

| Folder | What |
|---|---|
| `src` | `main.cpp` (SKSE messages), `RealMenu.cpp` (the redirected RaceMenu session: player reads, skee, tints, Done / resets), `RaceSwitch.cpp` (race / sex looks, co-save, Reset Look / Leave / Undo), `Edit.cpp` (target, queue), `Menu.cpp` / `Logging.cpp` (pages), `Hotkey.cpp`, `Probe.cpp` (menu hooks), `HairPos.cpp`, `Anims.cpp` (Enhancer idles), `Tint.cpp`, `SkinTrace.cpp` (skin log), `Status.cpp` (Plugin status), `Teleport.cpp`, `Inventory.cpp` (Open Inventory, full inventory lists), `BakedTint.cpp` (replacer NPCs' baked colours), `AutoSave.cpp` (Auto Save after Done), `Addr.cpp` + `AddrTable.inl` (game addresses), `Papyrus.cpp`, `Profile.cpp` (off) |
| `include` | precompiled header, SKSE Menu Framework header |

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
