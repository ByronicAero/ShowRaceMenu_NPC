#pragma once

// TextUtil - text and file-name helpers with no game code, so the test program (tests\Tests.cpp) can check them.
// Needs only the C++ standard library and the Windows API (<windows.h> or CommonLib, included before this file).

#include <chrono>
#include <cctype>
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

    // Now in steady_clock milliseconds.
    inline std::int64_t NowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
}
