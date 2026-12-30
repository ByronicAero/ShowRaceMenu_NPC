#pragma once

// MoveCheck - a crash of the game: when a character can't change between animation and movement ("StartMotionDriven"), the game lists all parts
// of its movement in a text of 260 letters. The list is always longer, so the game ends itself. Nothing ever reads that text. It happened as
// RaceMenu opened on an NPC (its idle is stopped for that).
namespace MoveCheck
{
    // Once, all data loaded: the text is no longer made. The rest of the check stays as it is.
    void Install();
}
