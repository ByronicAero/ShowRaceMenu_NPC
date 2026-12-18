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

#include "TextUtil.h"  // text / file-name helpers (also used by the tests)
#include "Util.h"      // shared small helpers

namespace logger = SKSE::log;
using namespace std::literals;

// Why: Nexus CTD (call [rax], rax 0) after ExtractBakedShape saved a Pandorable hair.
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

// Runs one step of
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
