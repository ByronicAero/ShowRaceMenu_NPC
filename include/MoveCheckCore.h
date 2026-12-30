#pragma once

// MoveCheckCore - finds the place MoveCheck.cpp changes, by the code there (the same in Skyrim 1.5.97, 1.6.1170 and 1.7.104 but for registers and
// distances). No game code: checked by tests\Tests.cpp.

#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace MoveCheckCore
{
    struct Place
    {
        std::size_t from;  // the first byte of the text building
        std::size_t to;    // the first one after it
    };

    // mov byte [rbp+X], 0 / cmp [list count], i / jbe / lea r8, "\t" / mov edx, 260 / lea rcx, [rbp+X] / call strcat_s, and behind it the last
    // loop's own way out: cmp [rsi+518h], ebx / jbe. None or more than one: nullopt.
    inline std::optional<Place> Find(std::span<const std::uint8_t> a_code)
    {
        constexpr std::size_t  kLength = 0x260;
        constexpr std::uint8_t kSize[] = { 0xBA, 0x04, 0x01, 0x00, 0x00, 0x48, 0x8D, 0x8D };
        constexpr std::uint8_t kOut[] = { 0x39, 0x9E, 0x18, 0x05, 0x00, 0x00, 0x76 };
        std::optional<Place>   found;
        if (a_code.size() < kLength) {
            return found;
        }
        const auto* const code = a_code.data();
        const std::size_t end = a_code.size() - kLength;
        for (std::size_t at = 0; at < end; ++at) {
            const auto next = static_cast<const std::uint8_t*>(std::memchr(code + at, 0xC6, end - at));
            if (!next) {
                break;
            }
            at = static_cast<std::size_t>(next - code);
            const auto* p = code + at;
            if (p[1] != 0x85 || p[6] != 0 || p[7] != 0x39 || (p[8] != 0x5F && p[8] != 0x7B) || p[9] != 0x28 || p[10] != 0x76) {
                continue;
            }
            bool text = false;
            for (std::size_t i = 12; i < 24 && !text; ++i) {  // a few empty bytes can be in between
                text = p[i] == 0x4C && p[i + 1] == 0x8D && p[i + 2] == 0x05 && std::memcmp(p + i + 7, kSize, sizeof(kSize)) == 0 &&
                       std::memcmp(p + i + 15, p + 2, 4) == 0 && p[i + 19] == 0xFF && p[i + 20] == 0x15;
            }
            if (!text) {
                continue;
            }
            std::size_t out = 0;
            for (std::size_t i = 24; i + sizeof(kOut) < kLength - 0x80 && !out; ++i) {
                if (std::memcmp(p + i, kOut, sizeof(kOut)) == 0 && p[i + sizeof(kOut)] < 0x80) {
                    out = i + sizeof(kOut) + 1 + p[i + sizeof(kOut)];
                }
            }
            constexpr std::uint8_t kAfter[] = { 0x48, 0x83, 0x7C, 0x24 };
            if (!out || out + sizeof(kAfter) > kLength || std::memcmp(p + out, kAfter, sizeof(kAfter)) != 0) {
                continue;
            }
            if (found) {
                return std::nullopt;
            }
            found = Place{ at, at + out };
        }
        return found;
    }
}
