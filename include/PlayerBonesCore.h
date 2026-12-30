#pragma once

// PlayerBonesCore - which of the player's kept bone values go back (src\RaceSwitch\PlayerBones.cpp). No game code: tests\Tests.cpp checks it.

#include <cstddef>
#include <vector>

namespace PlayerBonesCore
{
    // One kept bone value.
    struct Value
    {
        bool there = false;  // still in RaceMenu's data
        bool mesh = false;   // brought by a worn mesh (high heels), not by RaceMenu or a script
    };

    // The places in a_kept that go back. All at once gone = something cleared the player. A mod or script that takes its own value off
    // leaves the rest: when most are still there nothing goes back. a_sameShoes: false = a mesh's values went with the shoes.
    inline std::vector<std::size_t> GoBack(const std::vector<Value>& a_kept, bool a_sameShoes)
    {
        std::vector<std::size_t> out;
        std::size_t              counted = 0;
        for (std::size_t i = 0; i < a_kept.size(); ++i) {
            if (a_kept[i].mesh && !a_sameShoes) {
                continue;
            }
            ++counted;
            if (!a_kept[i].there) {
                out.push_back(i);
            }
        }
        if (out.size() * 2 <= counted) {
            out.clear();
        }
        return out;
    }
}
