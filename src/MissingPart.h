#pragma once

#include <string>

// One thing a saved look names that the game does not have, as the lists show it: "Hair - KSHairdosSMP.esp isn't enabled or
// missing data" (plugin in red) or "Makeup - not installed: <file>" (no plugin).
struct MissingPart
{
    std::string kind;    // "Hair", "Brow", "Makeup"...
    std::string plugin;  // "" for a texture
    std::string text;    // what follows
    std::string detail;  // only for the log: IDs, mesh files
    std::string layer;   // a makeup texture nobody picked (as TintKey): the race may name it itself

    std::string Line() const { return kind + " - " + plugin + text; }
};
