#pragma once

// TextUtil - text and file-name helpers with no game code, so the test program (tests\Tests.cpp) can check them.
// Needs only the C++ standard library and the Windows API (<windows.h> or CommonLib, included before this file).

#include <charconv>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Why: a Russian setup crashed at start (std::system_error 1113 'No mapping for the Unicode character exists in the target
// multi-byte code page'): path::string() throws when a file name (NPC names in preset files) has a character the ANSI code
// page can't hold. Same text as .string() when that works (CP_ACP); otherwise the code page's nearest / default character -
// never throws. Use it instead of .string() on every path.
inline std::string PathText(const std::filesystem::path& a_path)
{
    const auto& w = a_path.native();
    if (w.empty()) {
        return {};
    }
    const int   len = static_cast<int>(w.size());
    const int   n = ::WideCharToMultiByte(CP_ACP, 0, w.data(), len, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
    if (n <= 0 || ::WideCharToMultiByte(CP_ACP, 0, w.data(), len, out.data(), n, nullptr, nullptr) != n) {
        const auto u8 = a_path.u8string();  // not expected - UTF-8 then
        return std::string(u8.begin(), u8.end());
    }
    return out;
}

// Why: a Japanese game crashed 3 s after a load (std::system_error 1113 from path(std::string) on the Japanese name of a
// Whiterun guard): MSVC's std::string -> path conversion uses the ANSI code page STRICTLY and throws on a name the code page
// can't hold (game strings of some languages are UTF-8). The counterpart of PathText.
// True if a_text converts with the ANSI code page (what path(std::string) / PathText use) - such text never throws.
inline bool PathSafe(std::string_view a_text)
{
    return a_text.empty() ||
           ::MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0) > 0;
}

// A path from narrow text that never throws: ANSI code page (same file names as before), else UTF-8, else the ANSI code
// page leniently. Use it instead of std::filesystem::path(<std::string>) / "path / <std::string>" on runtime text.
inline std::filesystem::path PathOf(std::string_view a_text)
{
    if (a_text.empty()) {
        return {};
    }
    const int len = static_cast<int>(a_text.size());
    for (const auto [page, flags] : { std::pair{ UINT(CP_ACP), DWORD(MB_ERR_INVALID_CHARS) }, std::pair{ UINT(CP_UTF8), DWORD(MB_ERR_INVALID_CHARS) },
             std::pair{ UINT(CP_ACP), DWORD(0) } }) {
        if (const int n = ::MultiByteToWideChar(page, flags, a_text.data(), len, nullptr, 0); n > 0) {
            std::wstring wide(static_cast<std::size_t>(n), L'\0');
            if (::MultiByteToWideChar(page, flags, a_text.data(), len, wide.data(), n) == n) {
                return std::filesystem::path(std::move(wide));
            }
        }
    }
    return {};
}

// True if the text converts to the ANSI code page exactly (no letter replaced). The log file is opened through its ANSI
// name, so a Documents path that fails this needs its short (8.3) name (main.cpp LogFileText).
inline bool AnsiExact(const std::wstring& a_text)
{
    if (a_text.empty() || ::GetACP() == CP_UTF8) {
        return true;  // a UTF-8 code page holds every letter
    }
    BOOL      lossy = FALSE;
    const int n = ::WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0, nullptr, &lossy);
    return n > 0 && !lossy;
}

namespace util
{
    // Lower-case copy (ASCII).
    inline std::string Lower(std::string a_text)
    {
        for (auto& c : a_text) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return a_text;
    }

    // A texture path of one of OSkin NG's skin packs (textures\\OSkin\\<pack>\\...), in any spelling the game uses.
    inline bool IsOSkinPath(std::string_view a_path)
    {
        auto path = Lower(std::string(a_path));
        std::ranges::replace(path, '/', '\\');
        for (const std::string_view start : { std::string_view("data\\"), std::string_view("textures\\") }) {
            if (path.starts_with(start)) {
                path.erase(0, start.size());
            }
        }
        return path.starts_with("oskin\\");
    }

    // A bone every animation places itself, each frame (body, arms, legs, head; not breasts, weapons or RaceMenu's CME bones).
    inline bool IsPosedBone(std::string_view a_name)
    {
        if (!a_name.starts_with("NPC ")) {
            return false;
        }
        a_name.remove_prefix(4);
        if (a_name.starts_with("L ") || a_name.starts_with("R ")) {
            a_name.remove_prefix(2);
        }
        constexpr std::string_view kBones[] = { "Root", "COM", "Pelvis", "Spine", "Neck", "Head", "Clavicle", "UpperArm", "Forearm", "Hand", "Finger",
            "Thigh", "Calf", "Foot", "Toe" };
        return std::ranges::any_of(kBones, [a_name](std::string_view a_bone) { return a_name.starts_with(a_bone); });
    }

    // Hex text "a1b2..." -> bytes (a last odd digit is ignored).
    inline std::vector<std::uint8_t> Hex(std::string_view a_text)
    {
        std::vector<std::uint8_t> out;
        for (std::size_t i = 0; i + 1 < a_text.size(); i += 2) {
            out.push_back(static_cast<std::uint8_t>(std::stoul(std::string(a_text.substr(i, 2)), nullptr, 16)));
        }
        return out;
    }

    // 64-bit FNV-1a hash of a_data (tells two versions of a file apart; not for security).
    inline std::uint64_t Fnv1a64(std::string_view a_data)
    {
        std::uint64_t h = 14695981039346656037ull;
        for (const unsigned char c : a_data) {
            h = (h ^ c) * 1099511628211ull;
        }
        return h;
    }

    // Numbers as one text: each x 10000, rounded, with a space between ("12345 -7 0"). Keeps a shape's vertices in a preset
    // file small (one text instead of a line per number). 0 for a value that is not a number.
    inline std::string PackNumbers(const std::vector<float>& a_values)
    {
        std::string out;
        out.reserve(a_values.size() * 7);
        char buf[24];
        for (const float v : a_values) {
            const auto n = std::isfinite(v) && std::fabs(v) < 1.0e6f ? std::llround(static_cast<double>(v) * 10000.0) : 0ll;
            const auto end = std::to_chars(buf, buf + sizeof(buf), n).ptr;
            if (!out.empty()) {
                out += ' ';
            }
            out.append(buf, end);
        }
        return out;
    }

    // PackNumbers' text read back. Empty when anything else is in it.
    inline std::vector<float> UnpackNumbers(std::string_view a_text)
    {
        std::vector<float> out;
        const char*        at = a_text.data();
        const char* const  end = at + a_text.size();
        while (at != end) {
            long long  n = 0;
            const auto r = std::from_chars(at, end, n);
            if (r.ec != std::errc() || (r.ptr != end && (*r.ptr != ' ' || r.ptr + 1 == end))) {
                return {};
            }
            out.push_back(static_cast<float>(static_cast<double>(n) / 10000.0));
            at = r.ptr == end ? end : r.ptr + 1;
        }
        return out;
    }

    // An .ini text without its "a_key = ..." lines (key in any case); every other line stays byte for byte.
    inline std::string WithoutIniLine(std::string_view a_text, std::string_view a_key)
    {
        std::string out;
        while (!a_text.empty()) {
            const auto end = a_text.find('\n');
            const auto line = a_text.substr(0, end == std::string_view::npos ? a_text.size() : end + 1);
            a_text.remove_prefix(line.size());
            const auto start = line.find_first_not_of(" \t");
            const auto rest = start == std::string_view::npos ? std::string_view() : line.substr(start);
            const auto after = rest.size() > a_key.size() ? rest.find_first_not_of(" \t", a_key.size()) : std::string_view::npos;
            if (after != std::string_view::npos && rest[after] == '=' && Lower(std::string(rest.substr(0, a_key.size()))) == Lower(std::string(a_key))) {
                continue;
            }
            out += line;
        }
        return out;
    }

    // "Angi, Serana, Ciel and 12 more": the first a_max of a_names.
    inline std::string FirstNames(const std::vector<std::string>& a_names, std::size_t a_max)
    {
        std::string out;
        for (std::size_t i = 0; i < a_names.size() && i < a_max; ++i) {
            out += (out.empty() ? "" : ", ") + a_names[i];
        }
        return a_names.size() > a_max ? std::format("{} and {} more", out, a_names.size() - a_max) : out;
    }

    // Now in steady_clock milliseconds.
    inline std::int64_t NowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
}
