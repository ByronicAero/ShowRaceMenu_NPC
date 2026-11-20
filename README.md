# ShowRaceMenu - NPC (Beta)

An SKSE plugin that opens the game's **real RaceMenu** on an NPC. Every slider, preset, makeup layer, overlay and
RaceMenu add-on works on her the way it works on your own character - no stand-in, no copy of her look onto the
player. The menu's reads of "the player" are pointed at the NPC while it is open and put back when it closes.

[![ShowRaceMenu - NPC demo video](https://img.youtube.com/vi/ZmpA5dgkrYI/maxresdefault.jpg)](https://youtu.be/ZmpA5dgkrYI)

*Click the picture to watch the demo on YouTube.*

**Beta.** Version 0.4.173. Built and tested on Skyrim **AE 1.6.1170** with one load order. It uses CommonLibSSE-NG
with Address Library; every game address is mapped through the Address Library file of the build it runs on, so other
1.6 builds should load it, but they are not tested - a part whose game code differs turns itself off and shows up under
**Plugin status** (see below). Save before using it.

## Requirements

| Mod | Version (tested) |
|---|---|
| Skyrim Anniversary Edition | 1.6.1170 |
| SKSE64 | 2.2.6 |
| Address Library for SKSE Plugins | 13.0 (All in one, AE) |
| SKSE Menu Framework | 3.23 |
| RaceMenu | 0.4.20 (AE) - only this version (its skee64.dll offsets are checked) |

Works with (optional; each has its own handling, used only when that mod is installed - Plugin status lists which are found):

| Mod | Version (tested) | What the plugin does for it |
|---|---|---|
| Lazy Followers NG | 1.3.4 | edits are saved into her preset; Reset Lazy Follower; per-save copies of her preset files |
| UBE 2.0 | - | UBE face texture set kept right on race changes / resets |
| Erin Race | 1.4.28 | Erin skin / eyes on a switch to Erin |
| High Poly Head | 1.4 | head part swaps (old mesh taken off) |
| Mu Skeleton Editor | 0.6.3 | bone keys taken off / put back on race changes |
| Hair Positioner | 2.5 | edits the NPC (needs a script patch, not in this repository) |
| RaceMenu Enhancer + FLICK | 2.3.1 / 1.8.2 | camera and idle buttons on the NPC |

## Using it

SKSE Menu Framework section **ShowRaceMenu NPC**:

- **Logging page**: pick the NPC (crosshair or console selection), **Open REAL RaceMenu on NPC**, **Reset Lazy
  Follower** / **Reset NPC**, the Actors list (scan, Modified tab), and **Plugin status** (versions, every warning since
  the game started, which of the mods above are installed).
- **Hotkeys page** (each with Clear):
  - Show RaceMenu (yourself), Show RaceMenu on NPC (the NPC under the crosshair), Reset Lazy Follower, Reset NPC.
  - **RaceMenu Reset Look**: inside RaceMenu, the race you are on goes back to how it looked when the menu opened
    (undoes a wrong preset). Works in your own RaceMenu too.
  - **RaceMenu Leave**: inside RaceMenu, race, sex and look go back to the menu's start, then the menu closes.

Inside the menu: race / sex changes keep each race's own look (also after Done, in the save), presets load onto her,
face sliders and Weight move her live.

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

CommonLibSSE-NG, MinHook, spdlog and nlohmann-json are downloaded on the first run. The DLL is
`build/release/package/SKSE/Plugins/ShowRaceMenuNPC.dll`. The folder path must not contain `&`.

Game addresses are written as 1.6.1170 RVAs; `src/AddrTable.inl` maps them to Address Library IDs (Address Library ID of
the function / data each address belongs to + the offset inside it). A new game address needs a row there.

## Layout

| Folder | What |
|---|---|
| `src` | `main.cpp` (SKSE messages), `RealMenu.cpp` (the redirected RaceMenu session: player reads, skee, tints, Done / resets), `RaceSwitch.cpp` (race / sex looks, co-save, Reset Look / Leave), `Edit.cpp` (target), `Menu.cpp` / `Logging.cpp` (pages), `Hotkey.cpp`, `Probe.cpp` (menu hooks), `HairPos.cpp` (Hair Positioner), `Anims.cpp` (Enhancer idles), `Tint.cpp`, `SkinTrace.cpp` (skin log), `Status.cpp` (Plugin status), `Addr.cpp` + `AddrTable.inl` (game addresses), `Papyrus.cpp`, `Profile.cpp` (off) |
| `include` | precompiled header, SKSE Menu Framework header |

## License

GNU General Public License v3.0 - see `LICENSE`. You may use, change and share this mod; if you release a version
built from this code (a fork, a fix, a plugin that includes parts of it), its source must be released too, under the
same license, with the credits kept. The libraries it is built with keep their own licenses (`THIRD-PARTY-NOTICES.md`).

## Credits

- Made by Byronic, with Claude (Anthropic's AI assistant) assisting with the code, reverse engineering and testing
  analysis.
- CommonLibSSE-NG, SKSE, SKSE Menu Framework, RaceMenu by expired (skee64), Address Library, and the mods listed above.
- Third-party code compiled into the DLL: see `THIRD-PARTY-NOTICES.md`.
