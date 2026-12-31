# How ShowRaceMenu NPC works

RaceMenu was made for one character: you. This page explains how the mod gets it to work on somebody else, and how it
figures out what kind of NPC it's dealing with: which race, which sex, and whether a replacer changed the face.

You don't need any of this to use the mod. It's for people who are curious, for modders who want to do something
similar, and for anyone trying to work out why an NPC looks the way it does.

Making something like this yourself? [Things to watch out for](THINGS-TO-WATCH-OUT-FOR.md) is the list of problems I ran into.

**On this page**

1. [The short version](#the-short-version)
2. [Pointing RaceMenu at an NPC](#pointing-racemenu-at-an-npc)
3. [Remembering what the NPC looked like](#remembering-what-the-npc-looked-like)
4. [Race and sex](#race-and-sex)
5. [NPC replacers](#npc-replacers)
6. [Presets](#presets)
7. [What happens when you press Done](#what-happens-when-you-press-done)
8. [What it can't do](#what-it-cant-do)
9. [Where to look in the code](#where-to-look-in-the-code)

## The short version

- RaceMenu keeps asking the game "who is the player?". While the menu is open on an NPC, the mod makes the answer "this
  NPC".
- When the game starts, the mod notes how every NPC looks in your load order. That's how it knows what "normal" is for
  each of them, replacers included.
- Race and sex are read from the NPC itself. Each combination you visit in the menu keeps its own look.
- There's no list of supported replacers. The mod looks at the head parts, meshes and colours an NPC really has and
  works from there.

## Pointing RaceMenu at an NPC

Skyrim's race menu reads the player directly, in more than a hundred places in the game's code. Changing the player for
real would be a mess (your stats, your quests, your camera), so the mod leaves your character alone.

It changes where those places look instead:

1. You pick an NPC and the mod checks that it's loaded and can be edited.
2. The places in the race menu that read the player now read a small slot that holds the NPC. RaceMenu's own plugin
   (`skee64.dll`) gets the same treatment, and its scripts are told that the NPC is their target.
3. The menu opens. As far as RaceMenu can tell, it's a normal session.
4. When you close it, everything goes back to how it was.

Some things only exist on the player, like the list of makeup layers. An NPC doesn't have that, so the mod builds one
from the NPC's own record and hands it to the menu.

The camera and the light need help too. The menu aims the camera by the height of the race, so the mod adds what's missing for an NPC
that is taller or shorter. RaceMenu's script puts its light in front of you, so the mod moves it to the NPC and connects it to the
NPC's meshes.

Other RaceMenu mods don't know that an NPC is open, and some of them still change you. So the mod keeps a copy of your own makeup
colours, hair colour and RaceMenu body scales when the menu opens on an NPC. If something changed them, they go back when it closes.

Before it changes any code, the mod checks that the code is what it expects. If it isn't, because of another game or
RaceMenu version or another mod, that part stays off and shows up under Plugin status.

## Remembering what the NPC looked like

A lot of the mod depends on one question: is this still how the NPC is supposed to look?

To answer it, the mod notes the look of every NPC once your plugins are loaded:

- race and sex
- head parts (face, eyes, brows, hair, scars, beard)
- face sliders
- weight
- hair colour, skin tone and face textures

It reads what the game ended up with after your whole load order, so if a replacer won, the replacer's look is the
"normal" one. It takes these notes a second time right before your first save loads, because tools like SkyPatcher
change NPCs after the plugins are in.

SkyPatcher can also change NPCs later, while you play. If an NPC you never edited suddenly looks different from the
notes, the mod takes the new look as its normal one.

These notes are what Reset NPC goes back to, and what the Modified list compares with.

## Race and sex

### How it knows them

There's no guessing here. The race comes from the NPC standing in front of you, and the sex comes from its record. The
mod compares both with its notes, so it always knows whether an NPC is on the race and sex its plugin gave it or on ones
you picked.

### One look for each race and sex

The mod treats every race and sex combination as its own look. When you change one of them in the menu:

1. The look you have now is saved.
2. The game makes the change.
3. Leftovers of the old race come off: bone scales, body sliders, paints and so on. Without this you'd get things like
   the old head size on the new race, or a chest made for another skeleton.
4. The new race and sex gets its look:

| Where you end up | What the NPC gets |
|---|---|
| Somewhere you've been since you opened the menu | The look you left there |
| Its own race and sex, for the first time | Its own original look |
| A new race or sex | The default face and parts the game has for it |

So you can go Nord, High Elf, Nord, and your Nord is still there.

This takes a moment, and a click in the middle of it could leave you with half a look. So RaceMenu waits until the look is
on. If you click another race in that time, the mod remembers it and changes to it next. Of several clicks the last one counts.

### Which body skin it wears

Many replacers give an NPC its own body skin. That skin is made for one kind of body, so the mod checks if it belongs:

- On the NPC's own race, the skin stays on.
- On a close relative it stays too, if the skin has a body for that race. Close relatives are races whose name is the
  same or starts the same way, like Nord and its vampire version, or "Breton" and "Breton DZ".
- On any other race it's put aside, and the NPC wears that race's normal body. It comes back when the NPC does.

The mod checks this again whenever a saved look goes on, because the look can bring another race with it.

Face textures get a similar check. A face texture made for one head on a different head is how you get white, silver or
purple faces.

### What doesn't change

The voice and the voiced lines stay the same. A Nord you turned into an Argonian will still tell you about being a true
Nord.

## NPC replacers

This is the hard part, and where most of the work went.

### Two kinds of heads

An NPC can have two different heads:

- **The baked head.** A finished face the mod author exported: one mesh file and one colour file for that NPC. This is
  what you normally see.
- **The built head.** The game puts it together from the NPC's head parts and sliders. RaceMenu needs this kind,
  because you can't move sliders on a finished face.

On a vanilla NPC the two look about the same. On a replacer they can be very different, because a lot of the work may
only exist in the baked files. Let the game build that head and you get a stranger with the same name.

### How a replacer is noticed

The mod doesn't check names. It looks for the differences that matter:

| What it checks | What it means |
|---|---|
| A head part's own mesh isn't the shape in the baked head | The real shape only exists in the baked head |
| A head part's mesh isn't installed at all | Same, there's nothing else to use |
| The baked colours don't match the colour layers in the NPC's record | The author painted the face by hand |
| A face part doesn't come with RaceMenu's slider files | Sliders and Expressions wouldn't move it |

It works that way for any replacer, including ones I've never heard of.

The NPC Addon column on the Logging page is separate. For that one the mod reads your plugin files in load order,
compares each version of the NPC, and shows the last plugin that really changed the look. A mod that only changes an
NPC's inventory or AI doesn't count.

### How the face is kept

**As long as you haven't changed the head,** the NPC keeps its baked head. Nothing is rebuilt, so nothing can go wrong.

**When the head has to be built,** the mod carries the replacer's face over:

- **Shape.** It compares the baked face with the built one point by point and saves the difference as a RaceMenu
  sculpt.
- **Hair and other parts.** Parts that only exist in the baked head are copied out of it into their own mesh files.
- **Eyes.** It remembers where the replacer's eyes sat. Pick other eyes and they're moved into the same place, even if
  it's a different eye mesh.
- **Colours.** If the colours were painted by hand, your changes are drawn on top of the original colour file. If the
  game redrew the face from the record instead, the author's work would be gone.
- **Sliders.** Head parts without slider files get matching ones when another part has the same mesh. The Expressions
  sliders use the part's own expression file, the one it talks with.

### Hair and horns that are part of the skin

A few mods attach hair to an NPC's body skin instead of using a hair part. Pick another hair in RaceMenu and you'd see
both. The mod notices this and hides the skin's hair while the NPC wears a different one.

Some followers have horns attached the same way, so no slider in RaceMenu can take them off. For those NPCs the mod adds
its own slider, NPC Horns, under Hair. It only hides them, nothing on the NPC is changed.

### Custom races that leave something out

A race mod can look fine in the game and still miss things only RaceMenu needs. The mod fills these in, for any race:

| What's missing | What you'd see | What the mod does |
|---|---|---|
| The face doesn't name a slider file | The Expressions sliders do nothing | Names the part's own expression file there, and the sliders read it directly |
| The hair or eyebrows aren't set up to take a color | Hair Color does nothing | Gives them a hair's shader once you pick a color. Until then they look the way their mod made them |
| The NPC has no baked colour file | The skin of the last race stays on the face | Draws the face from the NPC's own colour layers |

A face without any expression data can't be fixed this way. There's nothing to use.

### NPCs that all share the same head parts

Redguarddiaspora's NPCs (and mods built on it, like Women of Skyrim Refined) work differently. They all use the same few
head parts, and each NPC's real face only exists in its baked head. On top of that, the head is a COtR head on a normal
Skyrim race, so RaceMenu offers sliders and eyes that don't fit it.

For these NPCs the mod:

- uses the NPC's own baked face, eyes, brows, lashes and mouth whenever the head has to be built
- lists the sliders of the matching COtR race, because those are the ones that move this head
- lists COtR eyes and brows that fit, moves the eyes into the NPC's own sockets and keeps the lashes on
- leaves out face changes that were made for a different mesh, which is what used to tear the teeth apart
- puts the whole hair back when the game drops a piece of it. These hairs come in several pieces, and the game keeps only one
  of them when it loads a save or RaceMenu opens on you

You need the COtR mod installed for the sliders to do something.

## Presets

A RaceMenu preset doesn't say who it was made for. With "Auto Correct Apply Preset" on, the mod works it out before
loading it:

1. **Saved with this mod?** Then race and sex are written in the preset, whether it was saved from an NPC or from your own
   character. Done.
2. **If not, sex comes from the head parts.** Most parts are made for men or for women. Each one votes, and the face
   counts the most.
3. **Race comes from the face.** The mod looks at which races the face part is made for.
4. **Still several left?** Then the preset's file name helps. "Xina_Nord_UBE" is most likely a Nord.
5. **No help there either?** Then it compares the makeup layers, because many races have their own texture names.
6. **Still a tie?** The NPC's own race wins if it's one of them. If not, the same people from the preset's race mod are
   picked, like Nord and Nord UBE.
7. **Nothing clear?** Then the NPC keeps its race. A wrong guess is worse than none.

If race or sex is different, the NPC is switched first and the preset is loaded after that. A preset you load in the middle of a
race or sex change waits until that change is through.

A beard or scar made for the other sex stays on if the preset was made on that sex, so a woman saved with a beard keeps it.

A preset saved from a replacer also takes the face shape, textures, body skin and hair meshes along, so it works on
another NPC or on your own character.

## What happens when you press Done

1. RaceMenu saves the look the way it saves any preset.
2. The mod adds what RaceMenu doesn't know about, like colour layers and where the eyes sit.
3. Both go into the NPC's own files in the `CharGen\ShowRaceMenuNPC` folders.
4. When the NPC loads, the mod puts the look back on. If the NPC gets a new body later, after a teleport or in another area, it
   checks the parts that can get lost there, like the place of the eyes, and body paints on 1.5.97.

The look isn't stored in your save. While the game saves, the mod takes its changes out and puts them back right after.
That's why removing the mod gives you your normal NPCs back.

## What it can't do

- **Random NPCs** like bandits and guards can't be edited. The game makes them up while you play and keeps them in your
  save.
- **Something in a baked colour file that isn't in the record** can't be removed. You can paint over it, but the mod has
  no way of knowing what's underneath.
- **A short flicker when you change race** is normal. The game builds the head first, then the saved look goes on.

## Where to look in the code

### The player reads, if that's what you came for

Open `src/RealMenu/PlayerReads.cpp`. The comment at the top explains how it works, and the code below it does it. The
places themselves are three plain tables, one row per place in the game's code:

| Skyrim | Table |
|---|---|
| 1.6.1170 | `src/SiteTable16.inl` |
| 1.5.97 | `src/SiteTableSE.inl` |
| 1.7.104 | `src/SiteTable17.inl` |

RaceMenu's own reads are in `src/Skee.cpp`, one set per RaceMenu version.

### The session

`src/RealMenu.cpp` is one session from start to end: `Open`, `End`, and `Install` for the hooks. Everything it needs is in
`src/RealMenu/`, one file per job. `Internal.h` in there lists what the files share, and in which file each function is.

| File | What it does |
|---|---|
| `ApplyLook.cpp` | Putting a saved look on an NPC: when it loads, after a race change, several NPCs in turn. |
| `BakedParts.cpp` | Hair, beards and other parts that only exist in a baked FaceGen head, taken out as meshes of their own. |
| `BakedTextures.cpp` | The textures of a baked FaceGen head, put back on the head the game builds for RaceMenu. |
| `BeardBrowColours.cpp` | Facial Hair Color and Brow Color in RaceMenu, and where the picked colours are kept. |
| `FeetLog.cpp` | A log line about how the player's feet stand, before a preset and after Reset Player. |
| `BodyColour.cpp` | Skin tone on the body: colour changes from the menu put on the NPC's body, hands and feet. |
| `BorrowedSliders.cpp` | Face sliders for heads whose mod made none: they move like the Skyrim head that fits them best. |
| `EmptyFace.cpp` | The one empty face all NPCs without face sliders share in the game: kept empty, an edited NPC gets its own. |
| `FaceShape.cpp` | The face shape: sculpt from the baked head, eyes put where the NPC's own were. |
| `FittedParts.cpp` | Which head parts the menu lists for this NPC, and NPCs whose parts are fitted to one face. |
| `Followers.cpp` | Lazy Followers and ErinRace: their presets, skins and head parts. |
| `HeadBuild.cpp` | The game's head build: baked head or built head, and rebuilding it after a change. |
| `LookHold.cpp` | RaceMenu waits while a preset or a race / sex change is still going on; a Done or a race you click in between comes after it. |
| `LookList.cpp` | What the Logging page shows: edited NPCs, missing parts, held back looks. |
| `LooksAndSaves.cpp` | Keeping edits out of the save, looks across saves, and cleaning up old ones. |
| `MenuCamera.cpp` | The menu's camera on the NPC: height, zoom, where it looks, blinking held. |
| `MenuHooks.cpp` | Hooks in the race menu's own code: head part changes, face sliders, head part meshes kept with their expressions, which parts are listed, the player's tint reset. |
| `NpcControls.cpp` | The NPC while its menu is open: standing still, head straight at first and then to the cursor, Freeze NPC, outfit and helmet toggles. |
| `OriginalLook.cpp` | How every NPC looks in the load order (kept at game start), and whether an NPC still looks like that. |
| `PaintSlotSliders.cpp` | The slot sliders at the top of RaceMenu's Body, Hand, Foot and Face Paint tabs. |
| `PanelEvents.cpp` | RaceMenu's panel (its Flash movie and Papyrus scripts): scripts told who their target is, sliders added / hidden, events that would change the player dropped, list redraws, tab search. |
| `PartMeshes.cpp` | Head parts whose mesh is missing or has no slider files: found, extracted, made, and shown to the game. |
| `PlayerLook.cpp` | The player's own look: an NPC's preset used on the player, and Reset Player. |
| `PlayerReads.cpp` | Where Skyrim's race menu reads the player, and how each read is pointed at the NPC. |
| `PresetColours.cpp` | Makeup and colours of a preset: read from its file, put on the session's tint list, written back at Done. |
| `PresetPreview.cpp` | The preset window's list: RaceMenu reads a small copy of a big preset instead of the whole file (`include/PresetPreview.h`). |
| `PresetPrompts.cpp` | Questions before a preset or sculpt is saved, loaded or replaced, and the calls that wait for the answer. |
| `PresetRace.cpp` | Which race and sex a preset was made for (PresetNeedsSwitch). |
| `RaceMorph.cpp` | The race shape on High Poly heads when Expressive Facegen Morphs is installed. |
| `ResetInMenu.cpp` | Reset NPC and Reset Player pressed inside RaceMenu: close, reset, open again (once). |
| `ResetNpc.cpp` | Reset NPC and Reset Lazy Follower: the NPC as its plugins made it. |
| `SaveLook.cpp` | Saving an NPC's look at Done: its file, its name, what RaceMenu's preset format has no place for. |
| `SessionColours.cpp` | The session's tint list and hair colour, the player's own ones kept safe, and what a race change does to them. |
| `SliderFiles.cpp` | RaceMenu's slider files (morphs.ini, .tri): expressions and sliders for head parts that come without them. |
| `TintableTextures.cpp` | Bright copies of black textures, so lashes can take a color. |
| `TriReader.cpp` | Expressions read the .tri file a head part already talks with, for parts no RaceMenu add-on has files for. |
| `EnhancerPicker.cpp` | RaceMenu Enhancer's part picker on an NPC of the other sex than you: with pictures. |
| `UnisexParts.cpp` | Unisex Hair, Unisex Facial Hair and Unisex Scars: the parts of the other sex in RaceMenu's own sliders. |
| `ExpressionReset.cpp` | Reset Expressions at the top of RaceMenu's Expressions tab: every expression back to 0. |
| `TintRenders.cpp` | Drawing the face colours: the NPC's own face texture, the texture held after Done, the player's face kept as it was. |

### Race and sex changes

`src/RaceSwitch.cpp` is the change itself: the look before it is kept, the look for the new race and sex goes on. The rest is in
`src/RaceSwitch/`, one file per job. `Internal.h` in there lists what they share, and in which file each function is.

| File | What it does |
|---|---|
| `BodyLooks.cpp` | Body sliders, bone sizes and body paints that belong to a look: put on, taken off, kept out of the save. |
| `PlayerBones.cpp` | Your own character's RaceMenu bone sizes and positions, kept while RaceMenu is open on an NPC and put back if another mod cleared them. |
| `BodySkins.cpp` | Which body skin and height an NPC has on its race. |
| `Erin.cpp` | ErinRace: its presets, head parts, face shapes and skins when a race changes. |
| `MenuSwitch.cpp` | A race or sex the mod picks through RaceMenu's own list, and Leave and undo. |
| `SaveRecords.cpp` | What the mod writes into SKSE's save file and reads back. |
| `TheNewGentleman.cpp` | The New Gentleman's choices, kept with each race and sex. |
| `Undo.cpp` | RaceMenu Undo and Redo: one slider, several sliders moved at once, a Sculpt step, or the whole look for a race, sex or preset, or a hair colour the slider doesn't have. |

### The rest of the plugin

These are in `src/`. The files there that aren't in this table are in "By topic" below.

| File | What it does |
|---|---|
| `main.cpp` | The start: what is set up when the game loads, and SKSE's messages (save, load, new game). |
| `Edit.cpp` | Which NPC you want to edit, and opening RaceMenu on it once the mod's page has closed. |
| `Menu.cpp` | The mod's pages in SKSE Menu Framework. |
| `Hotkey.cpp` | The hotkeys, and the settings file they are kept in. |
| `Logging.cpp` | The NPC list on the Logging page: who is near, and who has an edit. |
| `Status.cpp` | Plugin status on the Logging page: warnings, errors, and which other mods were found. Also tells if RaceMenu Enhancer's own Switch Race/Sex is on. |
| `Teleport.cpp` | Teleport to Me and Teleport to Actor in the list's right-click menu. |
| `Inventory.cpp` | Opening an NPC's inventory, and the Full Inventory options. |
| `Anims.cpp` | RaceMenu Enhancer's idle buttons, used on the NPC. |
| `HairPos.cpp` | Hair Positioner on an NPC. |
| `AddOns.cpp` | RaceMenu add-ons that have to wait while an NPC is edited. |
| `Papyrus.cpp` | Calling Papyrus functions safely. |
| `Addr.cpp` | Where the game's functions are in each Skyrim version. |
| `LookGuard.cpp` | Holds a saved look back when the game closed twice in a row while it was going on an NPC. |
| `CleanSave.cpp` | The save made after Clean Everything. |
| `SharePack.cpp` | Export and Import of edited NPCs. |
| `LookPack.cpp` | Makes the mod's own face colour files smaller, in the background. |
| `ColourStore.cpp` | Keeps each face colour file once, however many saves use it, and cleans up old ones. |
| `SculptLines.cpp` | Lines in the Sculpt tab that don't flicker. |
| `Probe.cpp` | Watches what the menu and the game say to each other. Other files react to it, and it fills the log. |
| `SkinTrace.cpp` | Log lines about skin, face colours and paints, only with Logging on. |
| `Profile.cpp` | A lag recorder for testing. It's not in the released mod. |

The headers in `include/` are mostly the parts that work without the game, so `tests/Tests.cpp` can check them. Each one says at the
top what it's for. I run those checks with every build.

### By topic

| Topic | File |
|---|---|
| Pointing the race menu at an NPC | `src/RealMenu/PlayerReads.cpp`, `src/SiteTable*.inl` |
| Pointing RaceMenu's plugin at an NPC | `src/Skee.cpp` |
| The original look of every NPC | `src/RealMenu/OriginalLook.cpp` (`KeepOwnLooks`, `AdoptPatchedLook`, `LookIsOriginal`) |
| Race and sex changes | `src/RaceSwitch.cpp` (`AfterChange`) |
| Body skins | `src/RaceSwitch/BodySkins.cpp` (`FitSkinToRace`) |
| Parts pulled out of a baked head | `src/RealMenu/BakedParts.cpp` (`PrepareBakedHair`) |
| Hand painted colours | `src/BakedTint.cpp` |
| Eye placement | `include/EyeMatch.h` |
| Bent legs of bird feet, height of heels after a race change | `src/MeshBones.cpp` |
| The game's crash when a character can't change between animation and movement | `src/MoveCheck.cpp`, `include/MoveCheckCore.h` |
| Mu Joint Fix's height fix off while bird or bat feet are on | `src/JointFix.cpp`, `include/HeightFixCore.h` |
| Hair and horns in the body skin | `src/SkinHair.cpp`, `src/SkinHorns.cpp` |
| A beard and eyebrows in a colour of their own | `src/PartColours.cpp` |
| A hair color on hair that takes none by itself | `src/PlainHair.cpp` |
| Dynamic Head Hair: normal hairs on heads of another size | `src/HairFit.cpp`, `include/HairShell.h` |
| Hairs, beards and scars of the other sex | `src/RealMenu/UnisexParts.cpp`, `src/RealMenu/MenuHooks.cpp` (`PartValidRace`) |
| Heads that share the same parts (Redguarddiaspora) | `src/RealMenu/FittedParts.cpp`, `src/RealMenu/BakedParts.cpp` (`FittedPart`), `src/RealMenu/SliderFiles.cpp` (`GiveFittedHeadSliders`) |
| Light on the body while you move Weight and as your own RaceMenu opens, RaceMenu's light on an NPC | `src/BodyLights.cpp` |
| How many paint slots RaceMenu has | `src/RaceMenuOverlayOptions.cpp`, `include/RaceMenuOverlayOptionsCore.h` |
| No freeze while RaceMenu puts its sliders on a face | `src/FaceShading.cpp` |
| Custom races in the Race tab | `src/RaceList.cpp` |
| Expressions for custom races | `src/RealMenu/SliderFiles.cpp` (`GiveOwnFacesMorphs`, `GiveRacesExpressions`) |
| NPCs that turned invisible after RaceMenu | `src/FacePaints.cpp` |
| Body paints gone after an area change | `src/PaintsAfterLoad.cpp` |
| Which plugin changed an NPC's look | `src/PluginLooks.cpp` |
| Working out a preset's race and sex | `src/RealMenu/PresetRace.cpp` (`PresetNeedsSwitch`) |
| Keeping edits out of your save | `src/RealMenu/LooksAndSaves.cpp` (`LooksOutOfSave`), `src/GlobalLooks.cpp` |

If you build something with this, the license is GPL-3.0. Keep the credit and share your source, that's all I ask.
