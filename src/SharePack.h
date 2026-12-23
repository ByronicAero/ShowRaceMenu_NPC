#pragma once

// SharePack - Export (Modified tab) / Import (Import tab) of edited NPCs. Export: the chosen NPCs' looks as a pack folder in Data\SKSE\Plugins\
// ShowRaceMenuNPC\Shared (with MO2: in Overwrite, from there a mod of its own). Import: the packs in that folder; the picked NPCs
// get those looks as if they were edited here. What a pack is: SharePackCore.h.

namespace SharePack
{
    // An NPC of a pack as the Import tab lists it.
    struct Entry
    {
        std::string name;
        std::string mod;             // the plugin its record is from
        std::string sex, race, relation, baseId, refId;  // of the NPC here, as the other tables show them ("" = not installed)
        std::string note;            // why it can't be imported / what to know; "" = nothing
        bool        missing = false; // its mod is not installed here
        bool        can = false;
        bool        edited = false;  // has an edit here: the import replaces it
        RE::FormID  record = 0;      // the NPC's record here (0 = not installed)
    };

    struct PackInfo
    {
        std::string        path;  // which one (Import)
        std::string        name;
        std::vector<Entry> npcs;
        std::vector<int>   index;  // place of each in the pack's own list
    };

    // The last thing done, for the line under the buttons.
    struct State
    {
        bool        busy = false;
        bool        ok = true;
        std::string text;
        std::chrono::steady_clock::time_point at{};  // when it was said
    };

    // All of these: any thread.
    void                  Export(const std::vector<RE::FormID>& a_npcs, const std::string& a_name);
    std::string           NameFor(const std::string& a_name);  // the pack's name when a_name is exported now: " (2)" when taken
    void                  Delete(const std::string& a_pack);  // a pack's files (PackInfo::path); its looks go off at the next game start
    void                  ScanPacks();  // the list again; Packs is empty until it is done
    std::vector<PackInfo> Packs();
    bool                  Scanning();
    using Picked = std::vector<std::pair<PackInfo, std::vector<int>>>;  // packs + places in their npcs
    void                  Import(const Picked& a_picked);                // an NPC picked from two packs: the first one
    State                 Now();
}
