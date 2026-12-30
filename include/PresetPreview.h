#pragma once

// PresetPreview - the part of a preset file (.jslot) RaceMenu's Presets tab shows in its list, without the rest (sculpt points, bones, what
// this mod keeps in it). No game code: checked by tests\Tests.cpp.

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace PresetPreview
{
    // Walks over JSON text. Anything it does not know (a comment, a cut off file) makes it fail: then the whole file is used.
    struct Reader
    {
        std::string_view text;
        std::size_t      at = 0;

        void Space()
        {
            while (at < text.size() && (text[at] == ' ' || text[at] == '\n' || text[at] == '\r' || text[at] == '\t')) {
                ++at;
            }
        }

        bool Take(char a_c)
        {
            Space();
            if (at < text.size() && text[at] == a_c) {
                ++at;
                return true;
            }
            return false;
        }

        // Over a string, at its first quote. a_out: gets it too, quotes included.
        bool String(std::string* a_out)
        {
            const auto start = at;
            for (++at; at < text.size(); ++at) {
                if (text[at] == '\\') {
                    ++at;
                } else if (text[at] == '"') {
                    ++at;
                    if (a_out) {
                        a_out->append(text.substr(start, at - start));
                    }
                    return true;
                }
            }
            return false;
        }

        // Over one value. a_out: gets it too, without the space between.
        bool Value(std::string* a_out)
        {
            Space();
            const auto start = at;
            int        deep = 0;
            while (at < text.size()) {
                const char c = text[at];
                if (c == '"') {
                    if (!String(a_out)) {
                        return false;
                    }
                    if (deep == 0) {
                        return true;
                    }
                    continue;
                }
                if (c == '/') {
                    return false;
                }
                if (deep == 0 && (c == ',' || c == '}' || c == ']')) {
                    return at > start;
                }
                const bool space = c == ' ' || c == '\n' || c == '\r' || c == '\t';
                if (deep == 0 && space) {
                    return at > start;
                }
                if (a_out && !space) {
                    a_out->push_back(c);
                }
                ++at;
                if (c == '{' || c == '[') {
                    ++deep;
                } else if ((c == '}' || c == ']') && --deep == 0) {
                    return true;
                }
            }
            return false;
        }

        // Over an object; a_out gets the members a_keep takes, of 'morphs' only the sliders.
        bool Object(std::string& a_out, bool (*a_keep)(std::string_view))
        {
            if (!Take('{')) {
                return false;
            }
            a_out.push_back('{');
            if (Take('}')) {
                a_out.push_back('}');
                return true;
            }
            bool first = true;
            do {
                Space();
                std::string name;
                if (at >= text.size() || text[at] != '"' || !String(&name) || !Take(':')) {
                    return false;
                }
                const std::string_view bare = std::string_view(name).substr(1, name.size() - 2);
                if (!a_keep(bare)) {
                    if (!Value(nullptr)) {
                        return false;
                    }
                    continue;
                }
                a_out.append(first ? "" : ",").append(name).push_back(':');
                first = false;
                Space();
                const bool ok = bare == "morphs" && at < text.size() && text[at] == '{' ?
                                    Object(a_out, [](std::string_view a_n) { return a_n == "default" || a_n == "custom"; }) :
                                    Value(&a_out);
                if (!ok) {
                    return false;
                }
            } while (Take(','));
            if (!Take('}')) {
                return false;
            }
            a_out.push_back('}');
            return true;
        }
    };

    // What the list shows of the preset a_text. None: not a file this can read.
    inline std::optional<std::string> Of(std::string_view a_text)
    {
        Reader      in{ a_text };
        std::string out;
        if (!in.Object(out, [](std::string_view a_name) {
                constexpr std::array<std::string_view, 8> shown{ "version", "mods", "modNames", "headParts", "actor", "tintInfo", "morphs", "bodyMorphs" };
                return std::ranges::find(shown, a_name) != shown.end();
            })) {
            return std::nullopt;
        }
        in.Space();
        return in.at == a_text.size() ? std::optional(std::move(out)) : std::nullopt;
    }
}
