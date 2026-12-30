// MoveCheck - see MoveCheck.h.

#include "MoveCheck.h"

#include "MoveCheckCore.h"

namespace MoveCheck
{
    void Install()
    {
        const auto text = REL::Module::get().segment(REL::Segment::textx);
        const auto place = MoveCheckCore::Find({ reinterpret_cast<const std::uint8_t*>(text.address()), text.size() });
        if (!place) {
            logger::info("MoveCheck: the game's movement check not found as expected (another mod changed it?) - left as it is");
            return;
        }
        const auto from = text.address() + place->from;
        const auto distance = static_cast<std::int32_t>(place->to - place->from - 5);
        std::uint8_t jump[5]{ 0xE9 };  // jmp behind it
        std::memcpy(jump + 1, &distance, sizeof(distance));
        REL::safe_write(from, jump, sizeof(jump));
        logger::info("MoveCheck: a failed movement check no longer ends the game (its unused text at {:X} is left out)", from - REL::Module::get().base());
    }
}
