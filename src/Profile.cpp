// Profile - diagnostic sampler: which code runs in the game's long frames. Only in builds with SRMNPC_LAG_RECORDER
// (CMakeLists.txt), never in a released one. Runs while a RaceMenu is open, only with the
// Logging page's "Logging" checkbox on. A thread of ours looks every 5 ms whether the game is in a long frame (a heartbeat
// task queued with SKSE's task interface has not run for 25 ms; a frame longer than 100 ms is not looked at further: one
// big load would hide the rest). If so it samples every thread of the game: one thread
// at a time is suspended, its instruction pointer and a copy of its stack are read into buffers made beforehand, and it
// is resumed at once. Nothing is allocated, locked or logged while a thread is suspended (a Frida sampler that did
// froze the game). After the resume the copy is searched for return addresses (a value inside a loaded module that
// follows a call instruction), counted per function and per thread. When the session ends the log gets the threads
// whose stack changed most between samples (= the ones doing work in those frames) with the functions / modules seen
// on them. Reading the result: the game's real main thread has WinMain (exe 63E9A6 / 645EA0) on its stack; exe
// functions are named by their start RVA (Tools\disasm.py), our own by build\release dll offsets.

#include "Profile.h"

#include <Psapi.h>
#include <TlHelp32.h>

namespace Profile
{
    namespace
    {
        constexpr std::size_t kStackBytes = 32 * 1024;  // copied per sample
        constexpr auto        kStale = std::chrono::milliseconds(25);
        constexpr auto        kLoad = std::chrono::milliseconds(100);

        // A loaded module's address range.
        struct Mod
        {
            std::uintptr_t base = 0;
            std::uintptr_t end = 0;
            std::string    name;
        };

        // What was seen on one thread.
        struct Seen
        {
            HANDLE                                         handle = nullptr;
            std::uint32_t                                  samples = 0;
            std::unordered_set<std::size_t>                stacks;  // distinct stacks (hash of their return addresses)
            std::unordered_map<std::string, std::uint32_t> self, incl, mods;
        };

        std::atomic<bool>                           g_running{ false };
        std::atomic<std::chrono::steady_clock::rep> g_beat{ 0 };  // last time SKSE ran our heartbeat task
        std::atomic<bool>                           g_beatQueued{ false };

        // Every module loaded now.
        std::vector<Mod> Modules()
        {
            std::vector<Mod>     out;
            std::vector<HMODULE> handles(2048);
            DWORD                needed = 0;
            if (!EnumProcessModules(GetCurrentProcess(), handles.data(), static_cast<DWORD>(handles.size() * sizeof(HMODULE)), &needed)) {
                return out;
            }
            handles.resize(std::min<std::size_t>(handles.size(), needed / sizeof(HMODULE)));
            for (auto h : handles) {
                MODULEINFO info{};
                char       name[MAX_PATH]{};
                if (GetModuleInformation(GetCurrentProcess(), h, &info, sizeof(info)) && GetModuleBaseNameA(GetCurrentProcess(), h, name, sizeof(name))) {
                    const auto base = reinterpret_cast<std::uintptr_t>(info.lpBaseOfDll);
                    out.push_back({ base, base + info.SizeOfImage, name });
                }
            }
            std::sort(out.begin(), out.end(), [](const Mod& a, const Mod& b) { return a.base < b.base; });
            return out;
        }

        // The module an address is in (nullptr = none).
        const Mod* Find(const std::vector<Mod>& a_mods, std::uintptr_t a_addr)
        {
            auto it = std::upper_bound(a_mods.begin(), a_mods.end(), a_addr, [](std::uintptr_t a, const Mod& m) { return a < m.base; });
            if (it == a_mods.begin()) {
                return nullptr;
            }
            --it;
            return a_addr < it->end ? &*it : nullptr;
        }

        // Does a call instruction end right before a_addr (so a_addr can be a return address)? Read through the system
        // (no crash on a page that is not readable).
        bool AfterCall(std::uintptr_t a_addr)
        {
            std::uint8_t b[7]{};
            SIZE_T       read = 0;
            if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(a_addr - 7), b, sizeof(b), &read) || read != sizeof(b)) {
                return false;
            }
            return b[2] == 0xE8 ||                             // call rel32
                   (b[5] == 0xFF && (b[6] & 0x38) == 0x10) ||  // call reg / [reg]
                   (b[4] == 0xFF && (b[5] & 0x38) == 0x10) ||  // call [reg + disp8] (and with SIB)
                   (b[3] == 0xFF && (b[4] & 0x38) == 0x10) ||
                   (b[1] == 0xFF && (b[2] & 0x38) == 0x10) ||  // call [rip / reg + disp32]
                   (b[0] == 0xFF && (b[1] & 0x38) == 0x10);
        }

        // "module+function start" for a code address (the function from the module's unwind data; else the address).
        std::string Where(const Mod& a_mod, std::uintptr_t a_addr)
        {
            DWORD64 imageBase = 0;
            if (auto fn = RtlLookupFunctionEntry(a_addr, &imageBase, nullptr)) {
                return std::format("{}+{:X}", a_mod.name, fn->BeginAddress);
            }
            return std::format("{}+{:X}?", a_mod.name, a_addr - a_mod.base);
        }

        // Handles of the game's threads not opened yet (ours excluded). No thread is suspended while this runs.
        void OpenThreads(std::unordered_map<DWORD, Seen>& a_threads, DWORD a_self)
        {
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (snap == INVALID_HANDLE_VALUE) {
                return;
            }
            THREADENTRY32 entry{};
            entry.dwSize = sizeof(entry);
            const DWORD pid = GetCurrentProcessId();
            for (BOOL ok = Thread32First(snap, &entry); ok; ok = Thread32Next(snap, &entry)) {
                if (entry.th32OwnerProcessID != pid || entry.th32ThreadID == a_self || a_threads.contains(entry.th32ThreadID)) {
                    continue;
                }
                if (HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID)) {
                    a_threads[entry.th32ThreadID].handle = h;
                }
            }
            CloseHandle(snap);
        }

        // The sampler thread of one session. a_taskTid: the thread the session was opened on.
        void Run(DWORD a_taskTid, std::function<bool()> a_open)
        {
            const auto mods = Modules();
            auto       stack = std::make_unique<std::uint8_t[]>(kStackBytes);
            alignas(16) CONTEXT ctx{};

            std::unordered_map<DWORD, Seen>                 threads;
            std::unordered_map<std::uintptr_t, const Mod*>  returns;  // address -> its module if it follows a call, else nullptr
            std::unordered_map<std::uintptr_t, std::string> names;    // address -> "module+function"
            std::uint32_t                                   rounds = 0, freezes = 0;
            bool                                            inFreeze = false;
            double                                          longest = 0.0;
            const auto                                      clock = []() { return std::chrono::steady_clock::now().time_since_epoch().count(); };
            const auto                                      name = [&](const Mod& a_mod, std::uintptr_t a_addr) -> const std::string& {
                auto it = names.find(a_addr);
                if (it == names.end()) {
                    it = names.emplace(a_addr, Where(a_mod, a_addr)).first;
                }
                return it->second;
            };
            g_beat = clock();
            OpenThreads(threads, GetCurrentThreadId());
            auto opened = std::chrono::steady_clock::now();

            while (a_open()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                if (!g_beatQueued.exchange(true)) {
                    SKSE::GetTaskInterface()->AddTask([clock]() {
                        g_beat = clock();
                        g_beatQueued = false;
                    });
                }
                const auto stale = std::chrono::steady_clock::duration(clock() - g_beat.load());
                if (stale < kStale) {
                    inFreeze = false;
                    if (std::chrono::steady_clock::now() - opened > std::chrono::seconds(2)) {
                        OpenThreads(threads, GetCurrentThreadId());  // threads started since
                        opened = std::chrono::steady_clock::now();
                    }
                    continue;
                }
                if (!inFreeze) {
                    inFreeze = true;
                    ++freezes;
                }
                longest = std::max(longest, std::chrono::duration<double, std::milli>(stale).count());
                if (stale > kLoad) {
                    continue;
                }
                ++rounds;

                for (auto& [tid, seen] : threads) {
                    // --- this thread is suspended: system calls only, nothing that can wait on a lock it holds ---
                    std::uintptr_t rip = 0;
                    SIZE_T         got = 0;
                    if (SuspendThread(seen.handle) == static_cast<DWORD>(-1)) {
                        continue;
                    }
                    ctx.ContextFlags = CONTEXT_CONTROL;
                    if (GetThreadContext(seen.handle, &ctx)) {
                        rip = ctx.Rip;
                        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(ctx.Rsp), stack.get(), kStackBytes, &got)) {
                            // the copy ran into the end of the stack: take what is below it, page by page
                            got = 0;
                            const auto first = 0x1000 - (ctx.Rsp & 0xFFF);
                            for (std::size_t off = 0, len = first; off + len <= kStackBytes; off += len, len = 0x1000) {
                                SIZE_T n = 0;
                                if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(ctx.Rsp + off), stack.get() + off, len, &n) || n != len) {
                                    break;
                                }
                                got = off + len;
                            }
                        }
                    }
                    ResumeThread(seen.handle);
                    // --- resumed ---

                    if (!rip) {
                        continue;
                    }
                    ++seen.samples;
                    if (auto m = Find(mods, rip)) {
                        ++seen.self[name(*m, rip)];
                    } else {
                        ++seen.self["(outside the modules)"];
                    }
                    std::size_t                            hash = 0;
                    std::unordered_set<const std::string*> fns;
                    std::unordered_set<const Mod*>         in;
                    for (std::size_t i = 0; i + 8 <= got; i += 8) {
                        std::uintptr_t v = 0;
                        std::memcpy(&v, stack.get() + i, 8);
                        if (v < 0x10000) {
                            continue;
                        }
                        auto it = returns.find(v);
                        if (it == returns.end()) {
                            auto m = Find(mods, v);
                            it = returns.emplace(v, m && v >= m->base + 0x1000 && AfterCall(v) ? m : nullptr).first;
                        }
                        if (!it->second) {
                            continue;
                        }
                        hash = hash * 1099511628211ull ^ v;
                        if (fns.insert(&name(*it->second, v)).second) {
                            ++seen.incl[name(*it->second, v)];
                        }
                        if (in.insert(it->second).second) {
                            ++seen.mods[it->second->name];
                        }
                    }
                    seen.stacks.insert(hash);
                }
            }

            // The result (the main thread writes the log): the threads whose stack changed most, most seen entries first.
            const auto top = [](const std::unordered_map<std::string, std::uint32_t>& a_map, std::size_t a_count) {
                std::vector<std::pair<std::string, std::uint32_t>> v(a_map.begin(), a_map.end());
                std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
                std::string out;
                for (std::size_t i = 0; i < v.size() && i < a_count; ++i) {
                    out += std::format(" {} x{}", v[i].first, v[i].second);
                }
                return out;
            };
            std::vector<std::pair<DWORD, const Seen*>> order;
            for (const auto& [tid, seen] : threads) {
                if (seen.samples) {
                    order.emplace_back(tid, &seen);
                }
            }
            std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.second->stacks.size() > b.second->stacks.size(); });
            std::vector<std::string> lines;
            lines.push_back(std::format("Profile: session had {} long frame(s) (no SKSE task ran for > 25 ms, longest {:.0f} ms), {} sample round(s) over {} thread(s)",
                freezes, longest, rounds, order.size()));
            for (std::size_t t = 0; t < order.size() && t < 6; ++t) {
                const auto& [tid, seen] = order[t];
                if (seen->stacks.size() < 2 && tid != a_taskTid) {
                    break;  // a thread that never moved: waiting
                }
                lines.push_back(std::format("Profile: thread {}{} - {} sample(s), {} different stack(s)", tid, tid == a_taskTid ? " (session's thread)" : "",
                    seen->samples, seen->stacks.size()));
                lines.push_back(std::format("Profile:   {} was at:{}", tid, top(seen->self, 20)));
                lines.push_back(std::format("Profile:   {} modules on its stack:{}", tid, top(seen->mods, 25)));
                const auto all = top(seen->incl, 110);
                for (std::size_t i = 0; i < all.size(); i += 900) {
                    lines.push_back(std::format("Profile:   {} functions on its stack:{}", tid, all.substr(i, 900)));
                }
            }
            for (auto& [tid, seen] : threads) {
                CloseHandle(seen.handle);
            }
            SKSE::GetTaskInterface()->AddTask([lines]() {
                for (const auto& line : lines) {
                    logger::info("{}", line);
                }
            });
            g_running = false;
        }
    }

    void Start(std::function<bool()> a_open)
    {
        if (g_running.exchange(true)) {
            return;
        }
        g_beatQueued = false;
        std::thread(Run, GetCurrentThreadId(), std::move(a_open)).detach();
    }
}
