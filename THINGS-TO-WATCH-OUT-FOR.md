# Things to watch out for

When I started this mod there was nothing to look at that did the same thing. Most of what's on this page I found out by
breaking it, testing it in the game, and breaking it again.

If you're making something that edits NPCs, maybe this saves you a few weeks. [HOW-IT-WORKS.md](HOW-IT-WORKS.md) explains
how the mod works. This page is about what goes wrong.

Everything here is from Skyrim 1.5.97, 1.6.1170 and 1.7.104 with RaceMenu 0.4.16, 0.4.20 and 0.5.0. Not every problem
happens on all of them.

**On this page**

1. [If you only read one part](#if-you-only-read-one-part)
2. [Pointing the menu at an NPC](#pointing-the-menu-at-an-npc)
3. [Heads](#heads)
4. [Colours and paints](#colours-and-paints)
5. [Race and sex changes](#race-and-sex-changes)
6. [Saving and loading](#saving-and-loading)
7. [Files and names](#files-and-names)
8. [Game versions and hooks](#game-versions-and-hooks)
9. [Things I tried that don't work](#things-i-tried-that-dont-work)
10. [Before you blame RaceMenu, or yourself](#before-you-blame-racemenu-or-yourself)
11. [If you work with AI](#if-you-work-with-ai)
12. [What to test](#what-to-test)

## If you only read one part

- **It isn't fixed until you saved, closed the game, started it again and loaded.** Lots of things look right in the menu
  and are gone after that.
- **Look at your own character after every NPC you edit.** When something is pointed at the wrong person, it usually lands
  on the player.
- **Test more than one kind of NPC.** A vanilla NPC tells you almost nothing about a replacer or a custom race.
- **The NPC's record isn't what you see on screen.** The head in front of you can have other parts, colours and shapes.
- **Keep a way back.** People will end up with a broken NPC at some point. Give them a reset.

## Pointing the menu at an NPC

| What you see | Why | What worked |
|---|---|---|
| Something you change on the NPC shows up on the player | The game's race menu reads the player in more than a hundred places. RaceMenu's plugin has reads of its own, and its scripts have a target of their own too | All three have to point at the NPC. The game's places are in `src/SiteTable*.inl`, RaceMenu's in `src/Skee.cpp` |
| An add-on still edits the player | Its DLL asks the game for the player by itself, so your redirect never reaches it | Handle it on its own, or pause it while an NPC is edited (`src/AddOns.cpp`) |
| The NPC looks different as soon as the menu opens | The menu puts every slider on again when it opens | Skip that step for NPCs |
| A crash when the menu opens | The menu resets the player's makeup list. An NPC doesn't have one | Give the menu a list you built yourself |
| The player is invisible after you close the menu | A script rebuilt the player while everything still pointed at the NPC | Hold the player's rebuild back until the menu is closed |
| Two hairs, double eyebrows or split eyes | The menu didn't know which part was on the NPC before, so it added the new one and left the old one | Find the old part on the NPC yourself (`PartApplyOld`) |
| A crash right after the menu opened | Something moved the NPC or took it out of the game | Nothing may move, disable or unload the NPC while its menu is open |
| The menu can't be closed | The NPC has no name | Give it one just for closing |
| Your own character loses body scales after you load a preset on an NPC | Another mod's preset panel cleared the player's bones first. It didn't know an NPC was open | Keep a copy of the player's values when the menu opens, and put them back if they're gone (`src/RaceSwitch/PlayerBones.cpp`) |
| RaceMenu's light doesn't light up the NPC | Moving the light isn't enough. The game picks which meshes a light shines on when it comes on or when the meshes are new | Connect the light to the NPC's meshes yourself (`src/BodyLights.cpp`) |
| The camera is too high or too low | The menu aims by the height of the race, not by how tall this NPC is | Add the difference before the camera starts to move. One frame later you see it jump (`src/RealMenu/MenuCamera.cpp`) |
| The camera jerks on its way to the face | It followed the eyes, and the eyes move with the idle | Follow them only while the camera is still on its way, then leave it alone |
| A crash after Done, but only on NPCs and with another mod's panel open | I skip the name box on NPCs. RaceMenu also leaves its Presets tab at that point, and I had skipped that too. The other mod's panel was still open when its pictures were gone | If you skip a step, check what else that step does |

## Heads

This is where most of my time went.

**An NPC has a finished head and a built one.** The finished (baked) head is the file the author exported. The built head is
put together by the game from parts and sliders. RaceMenu needs the built one. On many replacers the real face only exists
in the finished one, so the built head looks like somebody else.

| What you see | Why | What worked |
|---|---|---|
| The NPC's own face doesn't come back after a race change, not even after a reset | The game remembers a list of race head parts for that NPC. As long as the list is there, it never uses the finished head | Clear that list, not only the race |
| A crash after closing the menu on some replacers | The head part is a fixed mesh. The game's own code expects one that can move and doesn't check | A guard in front of the game's function (`HeadMorphGuard`). Check what type a mesh is, not only how many points it has |
| The game freezes for good while a head loads | The game locks the mesh, finds it has fewer points than its slider file, and leaves without unlocking it | The same guard skips those meshes |
| A crash or a torn face after loading a sculpt | The sculpt was made on another head and has more points than this one | Compare the sizes first |
| Several NPCs or a whole race suddenly share a strange face | Thousands of NPCs without face sliders share one empty face in memory. Write into it once and they all get it | Give the NPC its own before you write anything (`src/RealMenu/EmptyFace.cpp`) |
| Hair in strips, or bald | Some hairs come in several pieces, and some replacers only have the real hair in the finished head | Treat the pieces as one hair, and take the real one out of the finished head |
| The eyes are in the wrong place after you teleport the NPC | The NPC gets a new body, and the look isn't put on a second time | Wait for the new body and put the eyes back (`EyesAfterReload`) |
| You take the hair off and there's still hair | It's part of the body skin, not a hair part | `src/SkinHair.cpp` |
| The NPC is invisible with face paints on | The paint layers still belong to the head from before | Move them to the head that's shown (`src/FacePaints.cpp`) |

## Colours and paints

| What you see | Why | What worked |
|---|---|---|
| The player's face has the NPC's colours | The game draws face colours through one texture that the player's face uses. Drawing an NPC's can change what the player shows | Draw the player's again afterwards, and check that nothing else is still reading it |
| A white, silver or purple face | A face texture made for one head on a different head, or a texture that isn't there | Check that the face textures fit the head before you put them on |
| Colours are right in the menu and wrong after closing it | RaceMenu puts its saved colour file and hair colour back each time a head is built | Update what RaceMenu has saved as well, not only what's on screen |
| Body paints turn the colour of the skin | Updating the body colour also recolours the paint layers | Put the paint colours back after every body colour update |
| Hair Color does nothing | The hair isn't set up to take a colour | `src/PlainHair.cpp` |
| A new hair shows the colour from before | The new mesh comes a few frames after you changed the part, sometimes with an old colour. The hairline is a mesh of its own and can be wrong when the hair is right | Look at every piece of the hair for a moment after the change |
| Undo brings back the wrong hair colour | A colour from the color picker isn't in the slider's list. The slider says 0, and 0 is the first colour of the race | Don't remember only the number. Keep the whole look when the slider can't name the colour |
| Body paints are gone after you go to another area (1.5.97) | RaceMenu still has them, but didn't make their shapes for the new body | Check a new body and have RaceMenu make them again (`src/PaintsAfterLoad.cpp`) |
| Lashes don't take a colour | The texture is black. A colour multiplies, and black stays black | A brighter copy of the texture |
| A baked face loses its painted details | The author painted the colour file by hand. The NPC's record doesn't have that | Draw your changes on top of the original file (`src/BakedTint.cpp`) |
| Moving a colour slider lags | In my case it was my own bug: I filled the menu's empty makeup slots with the wrong text | Measure first. I guessed wrong three times |

## Race and sex changes

- **It isn't one step.** The game changes the race, builds a head, RaceMenu adds its part, and your look comes last. That
  takes a second or more. If somebody clicks in between, they get half a look. Make the menu wait (`src/RealMenu/LookHold.cpp`).
- **Old things stay on.** Bone sizes, body sliders and paints of the old race don't leave by themselves. Taking the data away
  isn't enough either: the bones stay where they were until they're put back.
- **Don't touch bones of other mods.** I took off bone data that belonged to another mod once, and it broke the
  player's body until the save was loaded again.
- **A late step can undo something newer.** One of mine ran a second after a sex change and put the old head size back, over a
  preset that had just been loaded. The slider showed the right number and the head was wrong. Every step that comes later has to
  check if it's still wanted.
- **Don't decide the sex by the head alone.** UBE's head has no mark for men or women, so a beard and a scar got lost there. Write
  race and sex into what you save, then you don't have to guess.
- **Don't start the idle over after every rebuild.** The body jumps each time. It's only needed when the NPC gets a new animation
  graph.
- **A correction for one race is wrong for the next.** I tilted a head up to make it look straight ahead. After a race change the
  new head was fine by itself and looked at the sky. Measure again for each race and sex.
- **Two rebuilds at the same moment can crash the game.** If another mod may be changing the same NPC, wait.
- **The race is in two places:** on the NPC in front of you and in its record. Some race mods only look at the record.
- **Custom races can keep their own data** about an NPC. Changing the race back doesn't bring that back.
- **Quests can check race and sex.** Changing how an NPC looks can change what the game thinks it is.

## Saving and loading

| What you see | Why | What worked |
|---|---|---|
| The edit is gone after a load, but only on some NPCs | The game doesn't tell you about every NPC it loads | Also look for loaded NPCs without their look yourself, a few seconds after the load and later on |
| The edit is gone after a restart | The look went on while the game was still loading, and scripts weren't ready. The call was lost without an error | Try again until you get an answer |
| An old save shows a newer look | Your files are the same for all saves, the saves aren't | Decide early: is a look the same everywhere, or per save? I did it per save first and changed it later. That was a lot of work |
| NPCs stay edited after the mod is removed | The game writes face, race and sex into the save by itself, and RaceMenu writes body sliders and paints | Take all of it out while the game saves and put it back right after (`LooksOutOfSave`) |
| The save still has some of it | On my setup the game wrote the save on another thread, so "right after" was too early | Wait until the save is really written |
| Guards and bandits keep the edit forever | The game makes them while you play, and they live in the save | I block editing them |
| One character's look shows up on another | The player has the same ID in every save | Never use the ID alone for anything about the player |

## Files and names

- **Mod Organizer 2 can hide a new file for a few seconds.** A file RaceMenu had just written didn't exist yet when I looked for
  it, and I deleted a good look because of that. Don't delete anything because a file seems to be missing.
- **Don't move files in Mod Organizer while the game is running.** The game loses them.
- **The game only knows loose meshes that were there when it started.** A mesh you write while it runs isn't found, unless
  you tell the game about it.
- **Names aren't always English.** Turning a Russian or Japanese name into a file path the normal way crashed the game, at the
  start for one person and right after loading for another. Use wide or UTF-8 paths everywhere, and that includes the path to your log file.
- **Light plugins need care.** Their IDs contain a place in the load order. Save the plugin name and the short ID, or it's
  wrong the next time somebody adds a mod.
- **Things made while the game runs get a new ID each time.** Never save those IDs.
- **Check your own DLL before a release.** Mine had the path of my user folder in it.

## Game versions and hooks

- **Check the code before you change it.** Compare the bytes with what you expect. If they're different, leave that part off and
  say so somewhere people can see it. A missing feature is better than a crash.
- **An address isn't enough for a new game version.** On 1.7.104 some data had moved inside the game's objects as well.
- **RaceMenu isn't one version either.** UBE 2.0 for 1.5.97 comes with its own RaceMenu plugin, and nothing matched until I added it.
- **CommonLib can be wrong for your version.** I had an ID that doesn't exist on 1.6.1170 and a lock that wasn't where
  it said. Check it against the game.
- **Other mods hook the same places.** If somebody was there before you, call them too. Refusing to install is safe, but then your
  fix is off.
- **The thread that tells you the data is loaded isn't always the one that runs your tasks.** I took it for the main thread, and a part
  that was only allowed to run there never ran.
- **MinHook may be started already.** If it says so, that's fine. I treated it as an error once and several of my hooks were gone.
- **Never wait for the renderer's lock inside a hook or a task.** The game can be waiting for you at the same time, and then
  nothing moves any more.
- **Don't free meshes you loaded yourself.** Their materials are shared with the rest of the game, and it crashes later, somewhere
  else.

## Things I tried that don't work

| What I wanted | What I tried | What happened |
|---|---|---|
| Edit an NPC the easy way | My own small panel | It worked, but it wasn't RaceMenu. Too much was missing |
| The same | Put the NPC's look on the player, edit that, copy it back | I decided against it. It puts your own character at risk, most of all when you change race or sex: the game then really changes the race or sex of your character, not of the NPC |
| Stop an NPC that walks on the spot in the menu | Don't move, restrain, speed 0, stop events, a default idle | All failed. The menu pauses the NPC's mind but keeps playing its walk. **What works:** before the menu opens, make the spot it stands on its walking goal, block its movement, and wait until it stands still (`src/RealMenu/NpcControls.cpp`) |
| Read the face colours back from the graphics card | Straight from the texture | Crashed the graphics driver twice. Copy the colour file if there is one |
| Get a face back to normal | Rebuild only the head | The skin changed colour and the shape stayed |
| Fix the gap at the neck after Weight | RaceMenu's own weight update | No difference |
| Undo | Load the whole look again for every step | Slow, the NPC flickers, and small things like an expression can get lost. Remember the slider instead, or the few sliders that moved together |
| Wait a fixed time for something | Half a second, one second, three seconds | Sometimes enough, sometimes not. Wait for the thing itself where you can |

## Before you blame RaceMenu, or yourself

RaceMenu gets blamed for a lot because it's the name on the screen. Much of what's on this page is Skyrim. The menu that only knows
the player, the shared face texture and the head crash are all in the game's own code.

Your mod will get the same treatment. When somebody reports a problem, these questions helped me the most:

1. Does it also happen on your own character, in the normal RaceMenu? Then it's most likely not the NPC part.
2. Does it still happen with the mod off?
3. Which mod changed this NPC last?
4. Is there a second mod that puts looks on NPCs? Two of them on the same NPC will fight.
5. Can I have the log?

So write a log from the first day. Say what you did, to whom, and what you left out and why. Most of what's on this page was found with mine.

## If you work with AI

Honestly, if you can do a project like this without any AI help, you're either extremely gifted or you have a lot of free time.
Todd should have put this in the game back in SE or AE.

A few things I'd do from the start again:

- **It won't get this right in one go.** The code can look perfect and the face is still pink. Only the game tells you.
- **"Fixed" means nothing until you tested it.** Write down which fixes you really saw working.
- **Check that the fix is really in there.** One of mine was written but never called. It built fine, passed every check and did
  nothing.
- **Keep a list of what failed.** A new session remembers nothing and will happily suggest the same broken idea again.
- **Tell it exactly what you see.** A video and the log of the same moment beat any description.
- **Don't let it guess twice.** After a second wrong guess, measure or look at the running game.
- **Think outside the box.** AI won't always have a great idea, and sometimes it sends you the wrong way while sounding sure. If
  nothing it suggests works, come up with your own methods and have it build those.
- **"Too hard" isn't "impossible".** I was told that using the real RaceMenu on an NPC was too hard. I did it anyway, and that's
  how this mod works now. AI will tell you something is impossible even though you already have a good map. Just test it.

## What to test

Do this with each kind of NPC: a vanilla one, a replacer, a follower with a custom race, and one whose hair or horns are part of the body.

1. Open the menu, change nothing, close it. The NPC has to look the same.
2. Change one thing of each kind: a slider, hair, a colour, a paint, Weight.
3. Go to another race and back. Then the same with sex.
4. Load a preset made for another race.
5. Look at your own character: face, makeup, hair colour, body, body scales, paints.
6. Save, close the game, start it, load.
7. Load an older save, from before the edit.
8. Start a new game.
9. Reset the NPC.
10. Take the mod out and load the save. Everybody should look the way their own mods made them.
11. Do it again with the mods people use together with RaceMenu, and once more when one of them updates. RaceMenu Enhancer 4.0 gave me
    four new bugs in one day.

If you find something that isn't on this page, tell me and I'll add it. And if you use the code, the license is GPL-3.0: keep the
credit and share your source.
