#pragma once

// RaceList - RaceMenu's Race tab lists playable races only. An NPC with a race of its own mod (Gore, Ms. Marvel) or a hidden one of
// Skyrim's (vampires, old people) stood there without a marked race, and nobody could tell what it is. That race is listed too while
// the menu is open.
namespace RaceList
{
    // a_race has a face to edit but is not playable: the Race tab leaves it out. Never a child race: children are not edited.
    bool Hidden(RE::TESRace* a_race);

    // a_race is Hidden and comes from a mod.
    bool Custom(RE::TESRace* a_race);

    // a_file is one of Skyrim's own five masters.
    bool OfTheGame(const RE::TESFile* a_file);

    // a_race is such a race with Skyrim's human eyes for that sex: normal eyes, eyebrows and beards fit it.
    bool HumanHead(RE::TESRace* a_race, bool a_female);

    // a_part is a pair of eyes, eyebrows, a beard or a scar (also 'no beard' / 'no scar') made for Nords and a_race is a HumanHead race, which is on no list of allowed parts.
    bool NordPartFor(RE::BGSHeadPart* a_part, RE::TESRace* a_race);

    // UI thread, RaceMenu open: a_race (Hidden) at the end of the Race tab. False: not added (no menu, not such a race).
    bool Add(RE::TESRace* a_race);

    // Data loaded: hooks the menu's PostCreate, the one place where the game makes the list.
    void Install();
}
