#pragma once

// GlobalLooksCore - the Full Global version: which looks of a loaded save are used and which stay as they are on the drive.
// No game code (checked by tests\Tests.cpp); src\GlobalLooks.cpp does the rest.
//
// The looks on the drive are the ones of every save. A save's own copy is used only for an NPC that has none on the drive.
// An NPC that was reset (its "_<plugin>_<id>" is in the list of resets) gets the copy back too: the plugin then runs
// Reset NPC on it, which needs that file and deletes it.

#include "LookFiles.h"

#include <nlohmann/json.hpp>

namespace GlobalLooks
{
    // A look on the drive: its name, its .jslot text, both files there.
    struct DriveLook
    {
        std::string name;
        std::string text;
        bool        complete = false;
    };

    struct Plan
    {
        std::set<std::string> skip;   // files of the save (paths as the save has them) that are not used
        std::set<std::string> aside;  // looks on the drive that go: leftovers of a reset NPC, or incomplete and the save has a whole one
        std::set<std::string> other;  // looks on the drive this save does not know: their body data is not in the save either
    };

    // What has to happen to an edited NPC's record so that the save written now has nothing of the look in it.
    struct RecordClean
    {
        bool dropRace = false;  // its 'race changed' mark goes (else something else changed the race: that is the save's)
        bool flipSex = false;   // its original sex has to be on the record while the save is written (it is also in the base data)
    };

    // a_now: the record, a_look: what the look was made on, a_own: the plugin's (race form ID, female).
    inline RecordClean CleanFor(std::pair<std::uint32_t, bool> a_now, std::pair<std::uint32_t, bool> a_look, std::pair<std::uint32_t, bool> a_own)
    {
        return { a_now.first == a_look.first || a_now.first == a_own.first, a_now.second != a_own.second && a_now.second == a_look.second };
    }

    // A Lazy Follower's race has to be made to fit its preset file after this load. a_saved: the number of the preset file's
    // contents the save was made with (none: it was not an edited one), a_now: the file on the drive, a_edited: edited by us.
    inline bool FollowerBehind(std::optional<std::uint64_t> a_saved, std::uint64_t a_now, bool a_edited)
    {
        return a_saved ? *a_saved != a_now : a_edited;
    }

    // Lazy Followers NG asks for the race of a follower with an edited look (form IDs, 0 = none / not known). a_slot: the race it
    // has for the follower, a_look: the one the look was edited on, a_original: the one before the edits.
    struct FollowerRace
    {
        std::uint32_t race = 0;      // to put on; 0 = the slot's
        std::uint32_t original = 0;  // not 0: the slot has the edited race (an older version put it there), this goes back in
    };
    inline FollowerRace RaceFor(std::uint32_t a_slot, std::uint32_t a_look, std::uint32_t a_original)
    {
        if (!a_look) {
            return {};
        }
        if (a_slot == a_look) {
            return { a_look, a_original != a_look ? a_original : 0 };
        }
        return { !a_original || a_slot == a_original ? a_look : 0, 0 };  // else another race was picked in Lazy Followers NG
    }

    // The sex an edited Lazy Follower gets: a_now = as Lazy Followers NG has it, a_look = the edit's, a_from = before the edit. An edit that
    // changed it counts as long as Lazy Followers NG has the one from before.
    inline bool SexFor(bool a_now, bool a_look, bool a_from) { return a_now == a_from ? a_look : a_now; }

    // The sex a save gets for it: the one from before the edit while the edit's is on, else as it is.
    inline bool SexForSave(bool a_now, bool a_look, bool a_from) { return a_now == a_look ? a_from : a_now; }

    // "_<plugin>_<id>" -> plugin file name + form ID in it; "" when it is none.
    inline std::pair<std::string, std::uint32_t> FormOfOwner(const std::string& a_owner)
    {
        if (!LookFiles::HasOwnSuffix(a_owner) || !a_owner.starts_with('_') || a_owner.size() < 13) {
            return {};
        }
        return { a_owner.substr(1, a_owner.size() - 8), static_cast<std::uint32_t>(std::strtoul(a_owner.substr(a_owner.size() - 6).c_str(), nullptr, 16)) };
    }

    // Whose look a_name is, "_<plugin>_<id>" in lower case; "" when neither its .jslot nor its name tells.
    inline std::string OwnerOf(const std::string& a_name, std::string_view a_text)
    {
        if (const auto owner = LookFiles::OwnerSuffix(a_text); !owner.empty() && util::Lower(a_name).ends_with(util::Lower(owner))) {
            return util::Lower(owner);
        }
        const auto tilde = a_name.rfind('~');
        const auto end = tilde == std::string::npos ? tilde : a_name.find_first_not_of("0123456789", tilde + 1);
        if (end == std::string::npos || end == tilde + 1 || a_name[end] != '_' || !LookFiles::HasOwnSuffix(a_name)) {
            return {};
        }
        return util::Lower(a_name.substr(end));
    }

    // Two looks of the same NPC.
    inline bool SameNpc(const std::string& a_name, const std::string& a_owner, const std::string& a_other, const std::string& a_otherOwner)
    {
        const auto name = util::Lower(a_name), other = util::Lower(a_other);
        return name == other || (!a_owner.empty() && other.ends_with(a_owner)) || (!a_otherOwner.empty() && name.ends_with(a_otherOwner));
    }

    // a_name is a look of an NPC in the list of resets (lower case owners).
    inline bool WasReset(const std::string& a_name, const std::set<std::string>& a_resets)
    {
        const auto name = util::Lower(a_name);
        return std::ranges::any_of(a_resets, [&](const auto& a_owner) { return !a_owner.empty() && name.ends_with(a_owner); });
    }

    // The look a file of a save belongs to ("" if it is no look of this mod). The oldest saves have "ShowRaceMenu_<...>" names.
    inline std::string NameInSave(const std::string& a_path, std::string& a_ext)
    {
        auto path = PathOf(a_path);
        if (const auto file = PathText(path.filename()); file.starts_with("ShowRaceMenu_")) {
            path.replace_filename(PathOf(std::string(LookFiles::kPrefix) + file.substr(13)));
        }
        return LookFiles::NameOf(LookFiles::Text(path), a_ext);
    }

    // Two .jslot texts made by the same Done (a few notes and the sculpt can be written into the file later).
    inline bool SameVersion(const std::string& a_text, const std::string& a_other)
    {
        if (a_text == a_other) {
            return true;
        }
        const auto one = nlohmann::json::parse(a_text, nullptr, false), two = nlohmann::json::parse(a_other, nullptr, false);
        if (!one.is_object() || !two.is_object()) {
            return false;
        }
        return std::ranges::all_of(std::initializer_list<const char*>{ "headParts", "tintInfo", "bodyMorphs", "transforms" }, [&](const char* a_key) {
            return one.contains(a_key) == two.contains(a_key) && (!one.contains(a_key) || one[a_key] == two[a_key]);
        });
    }

    // a_files: the save's files (path -> bytes), a_named: the .dds files it only names; paths as the save has them.
    inline Plan MakePlan(const std::map<std::string, std::string>& a_files, const std::vector<std::string>& a_named,
        const std::vector<DriveLook>& a_drive, const std::set<std::string>& a_resets)
    {
        struct Saved
        {
            std::string              text, owner;
            std::vector<std::string> paths;
        };
        std::map<std::string, Saved> saved;  // look name -> what the save has of it
        std::string                  ext;
        for (const auto& [path, data] : a_files) {
            if (const auto name = NameInSave(path, ext); !name.empty()) {
                auto& s = saved[name];
                s.paths.push_back(path);
                if (ext == ".jslot") {
                    s.text = data;
                }
            }
        }
        for (const auto& path : a_named) {
            if (const auto name = NameInSave(path, ext); !name.empty()) {
                saved[name].paths.push_back(path);
            }
        }
        for (auto& [name, s] : saved) {
            s.owner = OwnerOf(name, s.text);
        }

        Plan plan;
        for (const auto& look : a_drive) {
            if (WasReset(look.name, a_resets)) {
                if (!saved.contains(look.name)) {
                    plan.aside.insert(look.name);
                }
                continue;
            }
            const auto owner = OwnerOf(look.name, look.text);
            bool       known = false;
            for (const auto& [name, s] : saved) {
                if (!SameNpc(look.name, owner, name, s.owner)) {
                    continue;
                }
                if (look.complete) {
                    plan.skip.insert(s.paths.begin(), s.paths.end());
                    known = known || (name == look.name && SameVersion(look.text, s.text));
                } else if (name != look.name && !s.text.empty()) {
                    plan.aside.insert(look.name);
                }
            }
            if (look.complete && !known) {
                plan.other.insert(look.name);
            }
        }
        return plan;
    }
}
