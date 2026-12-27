#pragma once

// TabSearch - whether a text typed into RaceMenu's search box names one of its tabs. No game code: checked by tests\Tests.cpp.
// <windows.h> or CommonLib is included before this file.

#include <string>
#include <string_view>

namespace TabSearch
{
    // UTF-8 text in small letters, '_' as a space, without the '$' of a text that is still to be translated.
    inline std::wstring Plain(std::string_view a_text)
    {
        if (a_text.starts_with('$')) {
            a_text.remove_prefix(1);
        }
        const int    size = static_cast<int>(a_text.size());
        const int    count = size > 0 ? ::MultiByteToWideChar(CP_UTF8, 0, a_text.data(), size, nullptr, 0) : 0;
        std::wstring out(static_cast<std::size_t>(count > 0 ? count : 0), L'\0');
        if (count <= 0) {
            return out;
        }
        ::MultiByteToWideChar(CP_UTF8, 0, a_text.data(), size, out.data(), count);
        ::CharLowerBuffW(out.data(), static_cast<DWORD>(out.size()));
        for (auto& c : out) {
            if (c == L'_') {
                c = L' ';
            }
        }
        return out;
    }

    // What was typed, in small letters. RaceMenu's sliders and tab say "Brow": "eyebrow" means that too, from "eyeb" on.
    inline std::wstring Words(std::string_view a_typed)
    {
        constexpr std::wstring_view kLong = L"eyebrow";
        auto                        typed = Plain(a_typed);
        for (auto at = typed.find(kLong); at != std::wstring::npos; at = typed.find(kLong, at)) {
            typed.erase(at, 3);
            if (at + 4 < typed.size() && typed[at + 4] == L's') {
                typed.erase(at + 4, 1);
            }
        }
        for (std::size_t size = kLong.size() - 1; size >= 4; --size) {
            if (typed.ends_with(kLong.substr(0, size))) {
                typed.replace(typed.size() - size, size, L"brow");
                break;
            }
        }
        return typed;
    }

    // a_typed is somewhere in a_name (a slider's), as RaceMenu's own search does it.
    inline bool InName(std::string_view a_typed, std::string_view a_name)
    {
        const auto typed = Words(a_typed);
        return !typed.empty() && Plain(a_name).find(typed) != std::wstring::npos;
    }

    // Without the spaces at its end.
    inline std::wstring Typed(std::string_view a_typed)
    {
        auto typed = Words(a_typed);
        while (typed.ends_with(L' ')) {
            typed.pop_back();
        }
        return typed;
    }

    // Fewer than three letters would name half of all tabs.
    inline bool LongEnough(std::string_view a_typed) { return Typed(a_typed).size() >= 3; }

    // How a typed text names a tab, the better the higher.
    enum class Match
    {
        kNone,
        kStart,  // the start of its name or of a word in it: "hai" -> HAIR
        kWord,   // a whole word (or more) of it: "paint" -> BODY PAINT, "body 2" -> UBE_BODY_2
        kWhole   // its name
    };

    inline Match Names(std::string_view a_typed, std::string_view a_tab)
    {
        const auto typed = Typed(a_typed);
        const auto tab = Plain(a_tab);
        if (!LongEnough(a_typed)) {
            return Match::kNone;
        }
        if (typed == tab) {
            return Match::kWhole;
        }
        auto best = Match::kNone;
        for (auto at = tab.find(typed); at != std::wstring::npos; at = tab.find(typed, at + 1)) {
            if (at == 0 || tab[at - 1] == L' ') {
                const auto end = at + typed.size();
                if (end == tab.size() || tab[end] == L' ') {
                    return Match::kWord;
                }
                best = Match::kStart;
            }
        }
        return best;
    }
}
