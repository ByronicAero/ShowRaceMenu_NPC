# ShowRaceMenu NPC

Use the real RaceMenu on NPCs, live.

This SKSE plugin opens the game's own RaceMenu on an NPC instead of on you. Sliders, presets, makeup, overlays and
RaceMenu add-ons all work on the NPC just like they do on your character, and you see the changes while you drag.
There's no stand-in and nothing gets copied onto the player. While the menu is open, everything RaceMenu reads about
"the player" is pointed at the NPC, and it all goes back to normal when you close it.

Version 1.0. One DLL works on Skyrim SE 1.5.97, AE 1.6.1170 and 1.7.104. I've tested it with my own load orders on
those three, so if something acts up in yours, please let me know (see Reporting a problem below). Other 1.6 builds
should load it too through Address Library, but I haven't tested them. If some part of the game code doesn't match
what the plugin expects, that part just switches itself off and you'll see it listed under Plugin status.

Please make a save before you try it.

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

## RaceMenu 0.5.0 has a few bugs of its own

RaceMenu 0.5.0 is still a beta. Paints don't show up and Export Head doesn't save anything. This happens on your own
character too, so it's not something ShowRaceMenu NPC causes. Your NPC's face colours still get saved. If you're on
0.5.0 you'll see a note about this in Plugin status as well.

## Optional mods

You don't need any of these. If you have them, the plugin handles them, and Plugin status shows which ones it found.

| Mod | Version I tested | What the plugin does for it |
|---|---|---|
| Lazy Followers NG | 1.5.5 | edits go into the follower's preset, Reset Lazy Follower, original look back on its own race, shared inventory hooks |
| UBE 2.0 | U.0.7 | keeps UBE's face textures right after race changes and resets |
| Erin Race | 1.4.28 | Erin skin, eyes and parts when you switch to Erin, Erin's positioner sliders work on the NPC |
| High Poly Head | 1.4 | head part swaps work properly, its extra sliders show up in RaceMenu |
| RaceMenu Enhancer (needs FLICK) | 3.0.2 | camera and idle buttons work on the NPC (the pause button still pauses you) |
| The New Gentleman | 4.2.7 | size and addon per NPC, kept per race and sex |
| Expressive Facegen Morphs | 1.0 | edited NPC heads keep the vanilla head shape, so vanilla hair still fits |

## Recommended

- [ShowRaceMenu NG](https://www.nexusmods.com/skyrimspecialedition/mods/173086) by Seb263 (I tested 1.0.5). It keeps
  your stats, skills and level when you change your own race in RaceMenu.
- CBBE 3BA (I tested 2.47). That's the body I tested with. Body sliders work on NPCs through RaceMenu as usual.

## What it does

Everything lives in the ShowRaceMenu NPC section of SKSE Menu Framework. You can also give it its own window with a
hotkey.

### Logging page

The Actors list has four tabs:

- Scan: NPCs near you
- Find: every actor and NPC record
- Recent: the last 30 you edited or picked
- Modified: the NPCs you edited and saved with Done

Each tab has a search box. You can filter by sex, race (including just the races RaceMenu lists), relationship,
location and mod. Ctrl or Shift + click picks several values, right-click excludes one, and the filters are remembered
between games. Each value shows how many NPCs match, and clicking a column header sorts by it (click again to reverse).
"Hide Generic Names" hides the guards, bandits and so on that share a name.

A red "Mis." in the State column means an edited look uses something from a mod you no longer have. The NPC Addon
column shows which plugin actually changed that NPC's look, and the Frozen column shows who's frozen in place.

Right-click an NPC to open RaceMenu on it (pick several and they open one after another), reset it, teleport it to you
or yourself to it, or find out which part of its saved look is missing.

Options (all of them start off, tick the ones you want):

- Ask before loading or saving a preset, and before importing or exporting a head in the Sculpt tab
- Keep Modified NPC into a New Save: your edited NPCs keep their look when you start a new game
- Full Inventory Player / NPC: inventory lists show everything, including hidden items
- Auto Save after Done: the game saves after you finish editing an NPC. Only the mod's last 3 auto saves are kept.
- Safety Mode Toggle: while it's on, edited NPCs show their normal look. Your edits are kept. Use it if the game keeps
  crashing right after loading a save, to check if a saved look is the cause.
- Logging: writes extra detail to the log. Turn it on before you report a problem.

There's also some crash protection built in. If the game crashes twice in a row while a saved look is being put on an
NPC, that look gets held back and the NPC shows its normal look. Click Allow Again to try it again.

When you trade with an NPC, Ctrl + click a weapon, armor, ammo or torch to put it on or take it off the NPC. On your
side of the window, Ctrl + click gives the item to the NPC and equips it. You can change the key on the Hotkeys page
(Inventory Equip Toggle). The NPC might switch back to its own outfit later, that's normal.

Plugin status shows the version, every warning and error since the game started (including missing parts of edited
looks), which of the optional mods are installed, and why RaceMenu isn't answering if that happens.

### Hotkeys page

Every hotkey has a Clear button.

- Open Window (works inside RaceMenu too)
- ShowRaceMenu Player: RaceMenu on yourself
- ShowRaceMenu NPC: RaceMenu on the NPC you're looking at
- Open NPC Inventory: the inventory of the NPC under your crosshair
- Inventory Equip Toggle
- Reset NPC
- Stop RaceMenu Queue
- Freeze NPC Toggle: the NPC in front of you stands still so it's easier to target. It's let go when you go through a
  door, a load screen or into another worldspace.

And while RaceMenu is open (on you or an NPC):

- Outfit Toggle
- Helmet Toggle (helmets, hoods including NPC-only ones like Serana's, circlets)
- Reset Current Look: back to how it looked when you opened the menu, the menu stays open
- Leave: same, but the menu closes
- Undo / Redo (up to 100 steps per session)

### In the menu

- Face sliders, Eye Shape, Nose Type, Mouth Shape, Weight, colours, makeup, paints and body scales all update on the
  NPC while you drag. That includes NPCs with SMP hair and replacer heads like Anima Nera's Serana.
- The Sculpt tab works on the NPC's face, opens fast and stays smooth even with very detailed hair.
- Change race or sex and each one keeps its own look while the menu is open, so you can switch away and come back to
  your edits and colours. When an NPC goes back to its own race and sex it gets its own look back. A new race starts
  with whatever face and parts the game gives that race.
- Presets load onto the NPC.
- NPC replacers keep their face, skin, colours and textures (I tested Northbourne NPCs, Bijin NPCs SE, Chooey's Choice
  Eudora and Nyrified Riverwood Delphine). Parts that only exist inside a replacer's baked head get pulled out of it,
  RaceMenu's extra sliders (High Poly Head, ECE, Expressions) work on its head, and a new eye pick sits where the
  replacer's own eyes were.
- Done saves the look. A regular NPC gets its own look files (`SRMNPC_<name>_<plugin>_<id>.jslot` and `.dds` in
  `CharGen\Exported`), and a Lazy Follower's look goes into its Lazy Followers preset. Reset NPC brings back the
  original look.
- Each save has its own copy of your NPC edits, so save after Done (or turn on Auto Save after Done). A hair colour you
  pick stays after loading, even on NPCs whose hair colour normally comes from their original head.
- Your saves stay with your character in the Load menu. Opening RaceMenu on an NPC doesn't turn you into a new
  character.

### Files the mod makes (in MO2 they end up in Overwrite)

| Path (in Data) | What it is | Safe to delete? |
|---|---|---|
| `meshes\ShowRaceMenuNPC\morphs.ini`, `expressions.ini` | slider lists for RaceMenu | yes, they get made again next start |
| `meshes\ShowRaceMenuNPC\Extracted\` | head part meshes pulled out of replacers' baked heads | yes, made again next start |
| `meshes\actors\character\facegenmorphs\morphs\ShowRaceMenuNPC\` | Expressions files for replacer heads | yes, made again next start |
| `SKSE\Plugins\CharGen\Exported\SRMNPC_*.jslot`, `Textures\CharGen\Exported\SRMNPC_*.dds` | your NPC edits | no, use Reset NPC to remove one |
| `Textures\CharGen\Exported\ShowRaceMenuNPC\` | temporary copies of face colour files, cleaned up on their own | yes |
| `SKSE\Plugins\ShowRaceMenuNPC\ShowRaceMenuNPC.json` | your hotkeys, options and filters | no |

The log is at `Documents\My Games\Skyrim Special Edition\SKSE\ShowRaceMenuNPC.log`. The one from your previous run is
`ShowRaceMenuNPC.old.log`.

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

## Where things are

| Folder | What's in it |
|---|---|
| `src` | `main.cpp` (SKSE messages), `RealMenu.cpp` (the RaceMenu session itself: player reads, RaceMenu's skee64, colours, Done, resets), `RaceSwitch.cpp` (race and sex looks, Reset Look, Leave, Undo), `Edit.cpp` (picking the NPC, the queue), `Menu.cpp` and `Logging.cpp` (the pages), `Hotkey.cpp`, `Probe.cpp` (menu hooks), `HairPos.cpp`, `Anims.cpp` (Enhancer idles), `Tint.cpp`, `SkinTrace.cpp` (skin log), `Status.cpp` (Plugin status), `Teleport.cpp`, `Inventory.cpp`, `BakedTint.cpp` (replacer colours), `AutoSave.cpp`, `Addr.cpp` with `AddrTable*.inl` / `SiteTable*.inl` (game addresses per Skyrim version), `Skee.cpp` (RaceMenu versions, Sculpt tab fixes), `LookGuard.cpp` (crash protection, Safety Mode), `PluginLooks.cpp` (NPC Addon column), `Papyrus.cpp`, `Profile.cpp` (lag sampler, off) |
| `include` | precompiled header, shared helpers (`Util.h`, `TextUtil.h`), `SkseLog.h`, the SKSE Menu Framework header |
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
- Ghidra and Frida, which I used for the reverse engineering
- The authors of all the mods mentioned above
- The libraries compiled into the DLL (MinHook, nlohmann/json, spdlog / {fmt}, DirectXTex, zlib), see
  `THIRD-PARTY-NOTICES.md`
