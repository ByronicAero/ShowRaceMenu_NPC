#pragma once

// TabSearch - whether a text typed into RaceMenu's search box names one of its tabs. No game code: checked by tests\Tests.cpp.
// <windows.h> or CommonLib is included before this file.

#include <algorithm>
#include <cwctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

    // Where a text fits a name when the spaces of both are left out: "bodypaint" -> BODY PAINT, "extra tint" -> ExtraTint. Only from the start
    // of a word on, or "sea" would find "Nose Area".
    enum class Spaceless
    {
        kNone,
        kWord,   // at the start of a later word
        kStart,  // at the start of the name
        kWhole
    };

    inline Spaceless FitsSpaceless(std::wstring a_typed, const std::wstring& a_name)
    {
        std::erase(a_typed, L' ');
        std::wstring      name;
        std::vector<bool> starts;  // per letter of `name`: a word starts here
        for (std::size_t i = 0; i < a_name.size(); ++i) {
            if (a_name[i] != L' ') {
                name += a_name[i];
                starts.push_back(i == 0 || a_name[i - 1] == L' ');
            }
        }
        if (a_typed.empty()) {
            return Spaceless::kNone;
        }
        if (a_typed == name) {
            return Spaceless::kWhole;
        }
        for (auto at = name.find(a_typed); at != std::wstring::npos; at = name.find(a_typed, at + 1)) {
            if (starts[at]) {
                return at == 0 ? Spaceless::kStart : Spaceless::kWord;
            }
        }
        return Spaceless::kNone;
    }

    // a_typed is somewhere in a_name (a slider's), as RaceMenu's own search does it. Missing spaces don't matter.
    inline bool InName(std::string_view a_typed, std::string_view a_name)
    {
        const auto typed = Words(a_typed);
        const auto name = Plain(a_name);
        return !typed.empty() && (name.find(typed) != std::wstring::npos || FitsSpaceless(typed, name) != Spaceless::kNone);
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
        if (const auto spaceless = FitsSpaceless(typed, tab); spaceless != Spaceless::kNone) {
            best = spaceless == Spaceless::kWhole ? Match::kWhole : Match::kStart;
        }
        return best;
    }

    // The symbol that means a tab, until the user picks another one.
    inline constexpr std::string_view kSymbol = "!";

    // The last character of a_text when it can be that symbol, else nothing. No letter, number or space: they are searched for. Not '_' (a
    // space in the names of tabs) and '$' (the start of a text to translate).
    inline std::string SymbolIn(std::string_view a_text)
    {
        std::size_t start = a_text.size();
        while (start > 0 && (static_cast<unsigned char>(a_text[start - 1]) & 0xC0) == 0x80) {
            --start;
        }
        if (start == 0) {
            return {};
        }
        const auto last = a_text.substr(start - 1);
        wchar_t    wide[4]{};
        const int  count = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, last.data(), static_cast<int>(last.size()), wide, 4);
        if (count != 1 || wide[0] <= L' ' || wide[0] == 0x7F || wide[0] == L'_' || wide[0] == L'$' || ::IsCharAlphaNumericW(wide[0]) || std::iswspace(wide[0])) {
            return {};
        }
        return std::string(last);
    }

    // "!mak" or "mak!": a tab is meant, not a slider - its name without a_symbol. None: a normal search. In the middle the symbol can be
    // part of a slider's name.
    inline std::optional<std::string> TabMeant(std::string_view a_typed, std::string_view a_symbol)
    {
        const auto first = a_typed.find_first_not_of(' ');
        if (a_symbol.empty() || first == std::string_view::npos) {
            return std::nullopt;
        }
        a_typed = a_typed.substr(first, a_typed.find_last_not_of(' ') - first + 1);
        if (a_typed.starts_with(a_symbol)) {
            a_typed.remove_prefix(a_symbol.size());
        } else if (a_typed.ends_with(a_symbol)) {
            a_typed.remove_suffix(a_symbol.size());
        } else {
            return std::nullopt;
        }
        return std::string(a_typed.substr(std::min(a_typed.find_first_not_of(' '), a_typed.size())));
    }

    // How well the text TabMeant gave names a tab, 0: not at all. One letter is enough. 4 its name, 3 the start of it, 2 the start of a word
    // in it, 1 somewhere in it.
    inline int MeantFits(std::string_view a_meant, std::string_view a_tab)
    {
        const auto typed = Typed(a_meant);
        const auto tab = Plain(a_tab);
        if (typed.empty()) {
            return 0;
        }
        if (typed == tab) {
            return 4;
        }
        int best = 0;
        for (auto at = tab.find(typed); at != std::wstring::npos; at = tab.find(typed, at + 1)) {
            best = std::max(best, at == 0 ? 3 : tab[at - 1] == L' ' ? 2 : 1);
        }
        const auto spaceless = FitsSpaceless(typed, tab);
        return std::max(best, spaceless == Spaceless::kWhole ? 4 : spaceless == Spaceless::kStart ? 3 : spaceless == Spaceless::kWord ? 2 : 0);
    }
}
