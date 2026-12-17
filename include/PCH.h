#pragma once

#include "RE/Skyrim.h"
#include "SKSE/SKSE.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <nlohmann/json.hpp>
#include <spdlog/sinks/basic_file_sink.h>

// Must come after CommonLib: it uses RE::InputEvent and pulls in <windows.h>.
#include "SKSEMenuFramework.h"

namespace logger = SKSE::log;
using namespace std::literals;

// 0.5.80 (user report 2026-12-11: Russian setup, 0.5.10 crashed at start in RealMenu::MigrateSideFiles - std::system_error 1113
// 'No mapping for the Unicode character exists in the target multi-byte code page'): path::string() throws when a file name
// (NPC names in preset files) has a character the ANSI code page can't hold. Same text as .string() when that works (CP_ACP);
// otherwise the code page's nearest / default character - never throws. Use it instead of .string() on every path.
inline std::string PathText(const std::filesystem::path& a_path)
{
    const auto& w = a_path.native();
    if (w.empty()) {
        return {};
    }
    const int   len = static_cast<int>(w.size());
    const int   n = SKSE::WinAPI::WideCharToMultiByte(0, 0, w.data(), len, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
    if (n <= 0 || SKSE::WinAPI::WideCharToMultiByte(0, 0, w.data(), len, out.data(), n, nullptr, nullptr) != n) {
        const auto u8 = a_path.u8string();  // not expected - UTF-8 then
        return std::string(u8.begin(), u8.end());
    }
    return out;
}

// 0.5.100 (GitHub issue 2026-12-16: Japanese game, CTD 3 s after a load - std::system_error 1113 from path(std::string) on the
// Japanese name of a Whiterun guard): MSVC's std::string -> path conversion uses the ANSI code page STRICTLY and throws on a name the
// code page can't hold (game strings of some languages are UTF-8). The counterpart of PathText.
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

// 0.5.99 (Nexus CTD 2026-12-13, bugseee: dll+1B3CA1 'call [rax]', rax 0, after ExtractBakedShape saved a Pandorable hair):
// CommonLib-NG's ~BSResourceNiBinaryStream runs the game dtor (71016), which releases 'stream' but leaves the pointer set, then
// its BSTSmartPointer member releases that freed stream AGAIN (use-after-free; crashes once the memory is reused). A game file
// opened for reading: CommonLib's constructor (game ctor) in our own memory, closed by the game dtor ONLY - one release.
// Use: GameFile file(path); auto& in = *file;  (never RE::BSResourceNiBinaryStream as a local / member).
class GameFile
{
public:
    explicit GameFile(const std::string& a_path) :
        _stream(::new (static_cast<void*>(_mem)) RE::BSResourceNiBinaryStream(a_path))
    {}
    ~GameFile()
    {
        REL::Relocation<void (*)(RE::BSResourceNiBinaryStream*)> dtor{ RE::Offset::BSResourceNiBinaryStream::Dtor };
        dtor(_stream);  // releases the stream + NiBinaryStream base; the C++ member dtors must not run after it
    }
    GameFile(const GameFile&) = delete;
    GameFile& operator=(const GameFile&) = delete;

    RE::BSResourceNiBinaryStream& operator*() const { return *_stream; }

private:
    alignas(RE::BSResourceNiBinaryStream) std::byte _mem[sizeof(RE::BSResourceNiBinaryStream)];
    RE::BSResourceNiBinaryStream* _stream;
};

// 0.5.83 (review 2026-12-11: one exception in a startup step ended the game - the 0.5.10 code page crash): runs one step of
// plugin load / an SKSE message; a C++ exception is logged as an error (also on the Logging page's Plugin status) and the
// next step still runs. A crash that is not a C++ exception (bad memory read) is not caught here.
template <class F>
void SafeStep(const char* a_name, F&& a_step) noexcept
{
    try {
        a_step();
    } catch (const std::exception& e) {
        logger::error("Step '{}' failed - {} (the other steps still ran)", a_name, e.what());
    } catch (...) {
        logger::error("Step '{}' failed - unknown error (the other steps still ran)", a_name);
    }
}
