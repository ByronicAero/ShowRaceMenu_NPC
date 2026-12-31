// Probe - logging only. Finds out what the game's half of RaceMenu does, so the plugin can do it for an NPC.
// Watched: the real RaceMenu ("RaceSex Menu"). 0.4.147: the cosmetic-menu panel (UIExtensions, 0.3.x) is removed.
//  - panel -> game: FxDelegate::Callback hook (both menus have an FxDelegate), e.g. ChangeHeadPart(request, value, slider id).
//  - game -> panel (0.1.1): hooks on the movie vtable (GFxMovie::Invoke / InvokeArgs / SetVariable), arrays and
//    objects opened 3 levels deep - this is how the game fills the panel's tabs (sliders, race list, head parts).
//  - The game's menu data 1 s after the real RaceMenu opens (head part lists, sliders of the player's race / sex
//    with callback name, type, value; face sliders only counted). Layout from SKSE 2.2.6 GameMenus.h.
//  - game -> panel at object level (0.1.2, MinHook): GFxValue Invoke / SetMember on panel objects; InvokeFmt (0.1.3).
// Repeated calls (slider drags) are folded: the first one and every 50th are logged, then a "repeated N x" line.
// Not logged: PlaySound, CurrentTime, RaceMenu's own RSM_Add* lists.

#include "Probe.h"

#include "BodyLights.h"

#include "Addr.h"
#include "HairFit.h"
#include "Hotkey.h"
#include "PartColours.h"
#ifdef SRMNPC_LAG_RECORDER
#    include "Profile.h"
#endif
#include "RaceSwitch.h"
#include "RealMenu.h"
#include "SculptLines.h"

#include <MinHook.h>

#include <Windows.h>

namespace Probe
{
    namespace
    {
        // The heap check on or off. It stops every thread for about 10 ms, twice per head part or colour step and twice a second: only for
        // hunting a crash with a broken heap (0xC0000374).
        constexpr bool kCheckHeap = false;

        std::mutex  g_heapLock;     // HeapCheck state
        bool        g_heapBroken = false;
        bool        g_heapLogged = false;
        std::string g_heapLastOk;   // where the last good check was
        std::chrono::steady_clock::time_point g_heapLastOkAt;
    }

    // HeapValidate on the process heap during an NPC session; logs the first check that fails.
    void HeapCheck([[maybe_unused]] std::string_view a_where)
    {
        if constexpr (!kCheckHeap) {
            return;
        }
        // during a session and 20 s after it (Done's look write / reload)
        static std::atomic<std::int64_t> lastActive{ 0 };
        const auto tick = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (RealMenu::Active()) {
            lastActive = tick;
        } else if (lastActive.load() == 0 || tick - lastActive.load() > 20000) {
            return;
        }
        std::lock_guard lock(g_heapLock);
        if (g_heapBroken) {
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        const bool ok = ::HeapValidate(::GetProcessHeap(), 0, nullptr) != FALSE;
        const auto now = std::chrono::steady_clock::now();
        const auto ms = std::chrono::duration<double, std::milli>(now - start).count();
        if (ok) {
            if (!std::exchange(g_heapLogged, true)) {
                logger::info("HeapCheck: process heap OK at '{}' ({:.0f} ms) - checked at each session step from now", a_where, ms);
            }
            g_heapLastOk = std::string(a_where);
            g_heapLastOkAt = now;
            return;
        }
        g_heapBroken = true;
        const auto since = std::chrono::duration<double, std::milli>(now - g_heapLastOkAt).count();
        logger::error("HeapCheck: process heap BROKEN at '{}' - last OK at '{}' {:.0f} ms before (the game will crash soon)", a_where,
            g_heapLastOk.empty() ? "-" : g_heapLastOk, g_heapLastOk.empty() ? 0.0 : since);
    }

    namespace
    {
        // Scaleform call trace (panel -> game / game -> panel) on or off (0.4.48: off - it stuttered slider drags).
        constexpr bool kTraceSwf = false;

        // Menu data + player head dumps 1 s after every RaceMenu open / head part change (~100 log lines per open):
        // only with the Logging page's Logging checkbox on.
        bool Dumps()
        {
            return Hotkey::GetOption(Hotkey::Option::kDetailedLog);
        }

        // ------------------------------------------------------------------
        // The game's RaceSex menu (SKSE 2.2.6 skse64/GameMenus.h, Skyrim 1.6.1170; same offsets on 1.5.97).
        // ------------------------------------------------------------------

        // One slider of the menu (RaceMenuSlider, 0x138 bytes). callback = the Scaleform call it makes.
        struct RaceMenuSlider
        {
            float         min;           // 000
            float         max;           // 004
            float         value;         // 008
            float         interval;      // 00C
            std::uint32_t filterFlag;    // 010
            std::uint32_t type;          // 014 - see kSliderTypes
            const char*   name;          // 018
            char          callback[260]; // 020
            std::uint32_t index;         // 124
            std::uint32_t id;            // 128
            std::uint32_t unk12C;        // 12C
            std::uint32_t unk130;        // 130
            std::uint8_t  unk134;        // 134
            std::uint8_t  pad135[3];     // 135
        };
        static_assert(sizeof(RaceMenuSlider) == 0x138);
        static_assert(offsetof(RaceMenuSlider, index) == 0x124);

        // The sliders of one race (per sex).
        struct RaceComponent
        {
            RE::TESRace*                   race;     // 00
            RE::BSTArray<RaceMenuSlider>   sliders;  // 08
            std::uint32_t                  unk20;    // 20
            std::uint32_t                  pad24;    // 24
        };
        static_assert(sizeof(RaceComponent) == 0x28);

        constexpr std::uintptr_t kHeadPartsOffset = 0x40;   // BSTArray<BGSHeadPart*>[7]
        constexpr std::uintptr_t kSliderDataOffset = 0x140; // BSTArray<RaceComponent>[2] (male, female)
        constexpr std::uintptr_t kRaceIndexOffset = 0x188;  // std::uint32_t

        constexpr std::array<const char*, 7>  kHeadPartLists{ "hairline", "head", "eyes", "hair", "beard", "scars", "brows" };
        constexpr std::array<const char*, 11> kSliderTypes{ "HeadPart", "Unk1", "DoubleMorph", "Preset", "TintingMask",
            "HairColorPreset", "Unk6", "Unused7", "Unk8", "Unk9", "Unk10" };

        std::atomic<bool> g_raceSexOpen{ false };

        // ------------------------------------------------------------------
        // Log helpers
        // ------------------------------------------------------------------

        std::string FormText(const RE::TESForm* a_form)
        {
            if (!a_form) {
                return "none";
            }
            const char* edid = a_form->GetFormEditorID();
            return std::format("{} [{:08X}]", edid && *edid ? edid : "?", a_form->GetFormID());
        }

        std::string ValueText(const RE::GFxValue& a_v)
        {
            if (a_v.IsUndefined()) {
                return "undefined";
            }
            if (a_v.IsNull()) {
                return "null";
            }
            if (a_v.IsBool()) {
                return a_v.GetBool() ? "true" : "false";
            }
            if (a_v.IsNumber()) {
                return std::format("{}", a_v.GetNumber());
            }
            if (a_v.IsString()) {
                const char* s = a_v.GetString();
                return std::format("\"{}\"", s ? s : "");
            }
            if (a_v.IsStringW()) {
                return "wstring";
            }
            if (a_v.IsDisplayObject()) {
                return "[movie clip]";
            }
            if (a_v.IsArray()) {
                return std::format("[array of {}]", a_v.GetArraySize());
            }
            if (a_v.IsObject()) {
                return "[object]";
            }
            return "?";
        }

        // Like ValueText, but opens arrays (first 6 elements) and plain objects (first 30 members) a_depth levels deep.
        std::string DeepText(const RE::GFxValue& a_v, int a_depth)
        {
            if (a_depth <= 0 || a_v.IsDisplayObject()) {
                return ValueText(a_v);
            }
            if (a_v.IsArray()) {
                const auto  n = a_v.GetArraySize();
                std::string out = std::format("[{}: ", n);
                for (std::uint32_t i = 0; i < n && i < 6; ++i) {
                    RE::GFxValue e;
                    a_v.GetElement(i, &e);
                    out += (i ? ", " : "") + DeepText(e, a_depth - 1);
                }
                return out + (n > 6 ? ", ...]" : "]");
            }
            if (a_v.IsObject()) {
                std::string out = "{";
                int         count = 0;
                a_v.VisitMembers([&](const char* a_name, const RE::GFxValue& a_member) {
                    if (++count <= 30) {
                        out += std::format("{}{}={}", count > 1 ? ", " : "", a_name ? a_name : "?", DeepText(a_member, a_depth - 1));
                    }
                });
                return out + (count > 30 ? std::format(", ... ({} members)}}", count) : "}");
            }
            return ValueText(a_v);
        }

        std::string ArgsText(const RE::GFxValue* a_args, std::uint32_t a_count, int a_depth = 0)
        {
            std::string out;
            for (std::uint32_t i = 0; a_args && i < a_count && i < 16; ++i) {
                if (i) {
                    out += ", ";
                }
                out += DeepText(a_args[i], a_depth);
            }
            if (a_count > 16) {
                out += std::format(", ... ({} args)", a_count);
            }
            return out;
        }

        // Logs one Scaleform call; folds repeats of the same method (slider drags). PlaySound is left out.
        void LogCall(std::string_view a_who, const char* a_method, const std::string& a_argsText)
        {
            // Noise: sounds, the movie clock, RaceMenu's own script lists (RSM_Add*: overlays / categories / sliders).
            if (a_method && (std::strcmp(a_method, "PlaySound") == 0 || std::strcmp(a_method, "CurrentTime") == 0 ||
                                std::strstr(a_method, ".RSM_Add") != nullptr)) {
                return;
            }
            static std::mutex  lock;
            static std::string last;
            static unsigned    repeats = 0;
            std::lock_guard    guard(lock);
            const std::string  key = std::format("{} {}", a_who, a_method ? a_method : "(null)");
            if (key == last) {
                ++repeats;
                if (repeats % 50 != 0) {
                    return;
                }
            } else {
                if (repeats > 0) {
                    logger::info("  ({} repeated {} x)", last, repeats);
                }
                last = key;
                repeats = 0;
            }
            logger::info("{}({})", key, a_argsText);
        }

        // ------------------------------------------------------------------
        // Dumps
        // ------------------------------------------------------------------

        // The player's own face data (what the game menu edits): head parts, face morphs / parts, tints, hair colour.
        void DumpPlayer(std::string_view a_why)
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            auto npc = player ? player->GetActorBase() : nullptr;
            if (!npc) {
                return;
            }
            logger::info("PLAYER ({}): race {}, sex {}, weight {:.1f}", a_why, FormText(player->GetRace()), npc->IsFemale() ? "female" : "male", npc->weight);
            for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) {
                auto hp = npc->headParts[i];
                logger::info("  head part {}: {} type {}", i, FormText(hp), hp ? static_cast<int>(hp->type.get()) : -1);
            }
            if (auto fd = npc->faceData) {
                std::string morphs;
                for (auto m : fd->morphs) {
                    morphs += std::format("{:.2f} ", m);
                }
                std::string parts;
                for (auto p : fd->parts) {
                    parts += std::format("{} ", p);
                }
                logger::info("  face morphs: {}", morphs);
                logger::info("  face parts (presets): {}", parts);
            } else {
                logger::info("  no face data");
            }
            logger::info("  tint layers: {}", npc->tintLayers ? npc->tintLayers->size() : 0);
            logger::info("  hair colour: {}", npc->headRelatedData ? FormText(npc->headRelatedData->hairColor) : "none");
        }

        // The game's RaceSex menu data (UI thread, menu open).
        void DumpRaceSexMenu(std::string_view a_why)
        {
            if (REL::Module::IsVR()) {
                return;
            }
            auto                ui = RE::UI::GetSingleton();
            RE::GPtr<RE::IMenu> menu;
            if (ui) {
                menu = ui->GetMenu(RE::RaceSexMenu::MENU_NAME);
            }
            if (!menu) {
                logger::info("MENU DUMP ({}): RaceSex Menu not open", a_why);
                return;
            }
            const auto base = reinterpret_cast<std::uintptr_t>(menu.get());
            const auto raceIndex = *reinterpret_cast<std::uint32_t*>(base + kRaceIndexOffset);
            logger::info("MENU DUMP ({}): raceIndex {}", a_why, raceIndex);

            auto heads = reinterpret_cast<RE::BSTArray<RE::BGSHeadPart*>*>(base + kHeadPartsOffset);
            for (std::size_t l = 0; l < kHeadPartLists.size(); ++l) {
                std::string names;
                for (std::uint32_t i = 0; i < heads[l].size() && i < 12; ++i) {
                    names += FormText(heads[l][i]) + "  ";
                }
                logger::info("  list {}: {} parts: {}{}", kHeadPartLists[l], heads[l].size(), names, heads[l].size() > 12 ? "..." : "");
            }

            auto player = RE::PlayerCharacter::GetSingleton();
            auto npc = player ? player->GetActorBase() : nullptr;
            const auto myRace = player ? player->GetRace() : nullptr;
            const std::uint32_t mySex = npc && npc->IsFemale() ? 1 : 0;

            auto data = reinterpret_cast<RE::BSTArray<RaceComponent>*>(base + kSliderDataOffset);
            for (std::uint32_t sex = 0; sex < 2; ++sex) {
                logger::info("  slider data {}: {} races", sex ? "female" : "male", data[sex].size());
                for (std::uint32_t r = 0; r < data[sex].size(); ++r) {
                    auto& comp = data[sex][r];
                    const bool mine = comp.race == myRace && sex == mySex;
                    logger::info("   [{}] {}: {} sliders{}", r, FormText(comp.race), comp.sliders.size(), mine ? "  <- player" : "");
                    if (!mine) {
                        continue;
                    }
                    // The ~460 face sliders (DoubleMorph) are known from 0.1.0's log: only counted.
                    std::uint32_t morphs = 0;
                    for (std::uint32_t s = 0; s < comp.sliders.size(); ++s) {
                        const auto& sl = comp.sliders[s];
                        if (sl.type == 2) {
                            ++morphs;
                            continue;
                        }
                        const auto cbLen = strnlen(sl.callback, sizeof(sl.callback));
                        logger::info("     slider {}: '{}' callback '{}' type {} index {} id {} filter {:X} value {} ({} .. {} step {})",
                            s, sl.name ? sl.name : "", std::string_view(sl.callback, cbLen),
                            sl.type < kSliderTypes.size() ? kSliderTypes[sl.type] : "?", sl.index, sl.id, sl.filterFlag,
                            sl.value, sl.min, sl.max, sl.interval);
                    }
                    logger::info("     + {} DoubleMorph (face) sliders", morphs);
                }
            }
        }

        // Dumps the menu a_ms later on the UI thread (the game fills its data after the open event).
        void DumpLater(std::string a_why, int a_ms)
        {
            std::thread([why = std::move(a_why), a_ms]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddUITask([why]() {
                    if (g_raceSexOpen.load()) {
                        DumpRaceSexMenu(why);
                        DumpPlayer(why);
                    }
                });
            }).detach();
        }

#ifdef SRMNPC_LAG_RECORDER
        // Which of the panel's own list functions run, how often and how long (Logging checkbox): counted per second while
        // RaceMenu is open. Tells what keeps the panel busy when the lag recorder (Profile) shows time in the page's script.
        struct PanelFn
        {
            const char*   object;  // "" = the slider list itself, else its member
            const char*   name;
            std::uint32_t calls = 0;
            double        ms = 0.0;  // with everything it calls
        };
        PanelFn g_panelFns[] = {
            { "", "UpdateList" }, { "", "InvalidateData" }, { "", "requestUpdate" }, { "", "requestInvalidate" },
            { "", "onScroll" }, { "", "calculateMaxScrollPosition" }, { "", "doSetSelectedIndex" },
            { "scrollbar", "draw" }, { "scrollbar", "updateThumb" }, { "scrollbar", "setScrollProperties" },
        };  // UI thread

        // Counts one panel function, then runs the panel's own.
        class PanelCounter : public RE::GFxFunctionHandler
        {
        public:
            explicit PanelCounter(PanelFn& a_fn) :
                fn(a_fn), kept(std::format("SRMNPC_{}", a_fn.name))
            {}
            void Call(Params& a_params) override
            {
                if (!a_params.thisPtr) {
                    return;
                }
                const auto start = std::chrono::steady_clock::now();
                a_params.thisPtr->Invoke(kept.c_str(), a_params.retVal, a_params.args, a_params.argCount);
                fn.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                ++fn.calls;
            }

        private:
            PanelFn&    fn;
            std::string kept;
        };

        // The slider list of the open RaceMenu. UI thread.
        bool SliderList(RE::GPtr<RE::GFxMovieView>& a_movie, RE::GFxValue& a_list)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            a_movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue panels;
            return a_movie && a_movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") && panels.IsObject() &&
                   panels.GetMember("itemList", &a_list) && a_list.IsObject();
        }

        // Puts the counters around the list's functions. UI thread.
        void CountPanelCalls()
        {
            RE::GPtr<RE::GFxMovieView> movie;
            RE::GFxValue               list;
            if (!SliderList(movie, list)) {
                return;
            }
            std::uint32_t placed = 0;
            for (auto& fn : g_panelFns) {
                fn.calls = 0;
                fn.ms = 0.0;
                RE::GFxValue object = list, original, counter;
                const auto   kept = std::format("SRMNPC_{}", fn.name);
                if ((*fn.object && (!list.GetMember(fn.object, &object) || !object.IsObject())) || object.HasMember(kept.c_str()) ||
                    !object.GetMember(fn.name, &original) || original.IsUndefined()) {
                    continue;
                }
                auto handler = RE::make_gptr<PanelCounter>(fn);
                movie->CreateFunction(&counter, handler.get());
                object.SetMember(kept.c_str(), original);
                object.SetMember(fn.name, counter);
                ++placed;
            }
            logger::info("Panel: {} of {} list functions counted", placed, std::size(g_panelFns));
        }

        // One line with the last second's calls (none = no line), then counts from 0. UI thread.
        void LogPanelCalls()
        {
            std::string log;
            for (auto& fn : g_panelFns) {
                if (fn.calls) {
                    log += std::format(" {}{}{} x{} {:.0f} ms", fn.object, *fn.object ? "." : "", fn.name, fn.calls, fn.ms);
                }
                fn.calls = 0;
                fn.ms = 0.0;
            }
            RE::GPtr<RE::GFxMovieView> movie;
            RE::GFxValue               list;
            if (log.empty() || !SliderList(movie, list)) {
                return;
            }
            for (const auto name : { "_scrollPosition", "_maxScrollPosition", "_selectedIndex" }) {
                RE::GFxValue value;
                if (list.GetMember(name, &value) && value.IsNumber()) {
                    log += std::format(" | {} {}", name, value.GetNumber());
                }
            }
            logger::info("Panel: 1 s:{}", log);
        }

        // Counts from 1 s after RaceMenu opened until it closes.
        void WatchPanelCalls()
        {
            std::thread([]() {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                SKSE::GetTaskInterface()->AddUITask(CountPanelCalls);
                while (g_raceSexOpen.load()) {
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                    SKSE::GetTaskInterface()->AddUITask(LogPanelCalls);
                }
            }).detach();
        }

#endif  // SRMNPC_LAG_RECORDER

        // The player's head (parts + 3D + tint) a second from now, on the main thread.
        void DumpPlayerHeadLater(std::string a_why)
        {
            std::thread([why = std::move(a_why)]() {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                SKSE::GetTaskInterface()->AddTask([why]() {
                    Probe::DumpHead(RE::PlayerCharacter::GetSingleton(), why);
                });
            }).detach();
        }

        // ------------------------------------------------------------------
        // Hooks
        // ------------------------------------------------------------------

        // True for the movie we watch: the real RaceMenu.
        // By the movie's swf name, not the open flags: the game may fill the panel before the menu-open event.
        // The answer is cached per movie (cache cleared on every menu open / close; movies can reuse addresses).
        std::mutex                                 g_watchLock;
        std::unordered_map<const void*, bool>      g_watchCache;
        thread_local bool                          t_inHook = false;  // our own logging never logs itself

        void ClearWatchCache()
        {
            std::lock_guard lock(g_watchLock);
            g_watchCache.clear();
        }

        bool Watched(RE::GFxMovie* a_movie)
        {
            if (!a_movie || t_inHook) {
                return false;
            }
            {
                std::lock_guard lock(g_watchLock);
                if (auto it = g_watchCache.find(a_movie); it != g_watchCache.end()) {
                    return it->second;
                }
            }
            auto        def = a_movie->GetMovieDef();
            const char* url = def ? def->GetFileURL() : nullptr;
            std::string u(url ? url : "");
            std::ranges::transform(u, u.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const bool watched = u.find("racesex_menu") != std::string::npos;
            std::lock_guard lock(g_watchLock);
            g_watchCache[a_movie] = watched;
            return watched;
        }

        // Sets t_inHook while our logging runs.
        struct InHook
        {
            InHook() { t_inHook = true; }
            ~InHook() { t_inHook = false; }
        };

        // Diagnostic (0.4.74, kept for later use - user): a call into / out of RaceMenu's movie that took 20 ms or more
        // during an NPC session is logged with its name (150 lines per game run at most). It named the colour lag's
        // slow call (RSM_AddTints -> SetSliderColors, 0.4.76).
        // Outside a session it does nothing (no name copy, no clock read) - it runs on every movie call.
        struct SlowCall
        {
            SlowCall(const char* a_kind, const char* a_name) :
                kind(a_kind), on(RealMenu::Active())
            {
                if (on) {
                    name = a_name ? a_name : "";
                    start = std::chrono::steady_clock::now();
                }
            }
            ~SlowCall()
            {
                static std::atomic<int> left{ 150 };
                if (!on) {
                    return;
                }
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                if (ms >= 20.0 && left.fetch_sub(1) > 0) {
                    logger::info("Probe: slow {} '{}' - {:.0f} ms", kind, name, ms);
                }
            }
            const char*                           kind;
            bool                                  on;
            std::string                           name;
            std::chrono::steady_clock::time_point start;
        };

        // Diagnostic (0.4.78): how long the game's ChangeWeight handler takes per Weight slider step, in the player's own
        // RaceMenu and in an NPC session, logged when the menu closes (to compare the two).
        std::uint32_t g_weightSteps = 0;   // main thread
        double        g_weightMs = 0.0, g_weightMaxMs = 0.0;
        bool          g_weightNpc = false;

        // FxDelegate::Callback (vtable slot 1): every Scaleform -> game call (the real RaceMenu and the cosmetic
        // menu both have an FxDelegate). Arg 0 is GameDelegate's request number.
        struct CallbackHook
        {
            static void Thunk(RE::FxDelegate* a_this, RE::GFxMovieView* a_movie, const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_argCount)
            {
                if (Watched(a_movie)) {
                    InHook guard;
                    if constexpr (kTraceSwf) {
                        LogCall("panel -> game", a_method, ArgsText(a_args, a_argCount, 1));
                    }
                    if (Dumps() && g_raceSexOpen.load() && a_method && std::strcmp(a_method, "ChangeHeadPart") == 0) {
                        DumpPlayerHeadLater("1 s after RaceMenu ChangeHeadPart");
                    }
                }
                if (g_raceSexOpen.load() && a_method && RealMenu::HoldsBack(a_method, a_args, a_argCount)) {
                    return;  // a look is still going on
                }
                if (g_raceSexOpen.load() && a_method) {
                    RealMenu::NoteHairCall(a_method);
                    RaceSwitch::NoteMenuCall(a_method, a_args, a_argCount);  // RaceMenu Undo (player + NPC)
                }
                if (g_raceSexOpen.load() && a_method && std::strcmp(a_method, "ChangeWeight") == 0) {
                    const auto npc = RealMenu::Active() ? RealMenu::SessionActor() : RE::NiPointer<RE::Actor>();
                    BodyLights::Before(npc.get());
                    const auto start = std::chrono::steady_clock::now();
                    Original(a_this, a_movie, a_method, a_args, a_argCount);
                    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                    ++g_weightSteps;
                    g_weightMs += ms;
                    g_weightMaxMs = std::max(g_weightMaxMs, ms);
                    g_weightNpc = RealMenu::Active();
                    BodyLights::After(npc.get());
                    if (g_weightNpc) {
                        RealMenu::NoteEdit(a_method);
                    }
                    return;
                }
                if (RealMenu::Active() && a_method && std::strncmp(a_method, "Change", 6) == 0 && std::strcmp(a_method, "ChangeName") != 0) {
                    RealMenu::NoteEdit(a_method);  // a menu slider / part / colour change on the NPC
                }
                SlowCall slow("panel -> game call", a_method);
                Original(a_this, a_movie, a_method, a_args, a_argCount);
                if (g_raceSexOpen.load() && a_method && std::strcmp(a_method, "ChangeHeadPart") == 0) {
                    const auto npc = RealMenu::Active() ? RealMenu::SessionActor() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
                    HairFit::Now(npc.get());
                    if (RealMenu::Active()) {
                        RealMenu::HairColourOnNewPart(npc.get());
                    }
                    PartColours::Now(npc.get());
                }
            }

            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Game -> panel: GFxMovie::Invoke (vtable 0x17). Arrays / objects opened 3 levels deep.
        struct InvokeHook
        {
            static bool Thunk(RE::GFxMovie* a_this, const char* a_method, RE::GFxValue* a_result, const RE::GFxValue* a_args, std::uint32_t a_count)
            {
                // The movie check (lock + map) only for the call we act on, or while tracing.
                const bool ours = a_method && RealMenu::Active() && std::strstr(a_method, ".RSM_AddTints");
                if ((kTraceSwf || ours) && Watched(a_this)) {
                    InHook guard;
                    if constexpr (kTraceSwf) {
                        LogCall("game -> panel Invoke", a_method, ArgsText(a_args, a_count, 3));
                    }
                    // RaceMenu.psc's Makeup list: hers in a real-menu session (0.4.30).
                    if (a_method && std::strstr(a_method, ".RSM_AddTints") && RealMenu::Active()) {
                        RealMenu::FillMakeupList(a_this, a_args, a_count);
                    }
                }
                // No name box after Done on an NPC (if the game ever sends it through the movie's Invoke).
                if (a_method && std::strcmp(a_method, "call") == 0 && a_count >= 1 && a_args[0].IsString() &&
                    RealMenu::SkipNameEntry(a_args[0].GetString(), a_args + 1, a_count - 1)) {
                    return true;
                }
                SlowCall slow("game -> panel Invoke", a_method);
                return Original(a_this, a_method, a_result, a_args, a_count);
            }
            static inline decltype(&Thunk) Original = nullptr;
        };

        // Game -> panel: GFxMovie::InvokeArgs (vtable 0x18, printf-style with a va_list). Only the format is logged.
        struct InvokeArgsHook
        {
            static bool Thunk(RE::GFxMovie* a_this, const char* a_method, RE::GFxValue* a_result, const char* a_fmt, std::va_list a_args)
            {
                if (kTraceSwf && Watched(a_this)) {  // trace only (was a lock + map lookup per call)
                    InHook guard;
                    if constexpr (kTraceSwf) {
                        LogCall("game -> panel InvokeArgs", a_method, std::format("format \"{}\"", a_fmt ? a_fmt : ""));
                    }
                }
                return Original(a_this, a_method, a_result, a_fmt, a_args);
            }
            static inline decltype(&Thunk) Original = nullptr;
        };

        // Game -> panel: GFxMovie::InvokeFmt (vtable 0x16, printf-style with "...") - 0.1.3. Logged, then handed to
        // the original InvokeArgs (what GFx's own InvokeFmt does with its va_list).
        struct InvokeFmtHook
        {
            static bool Thunk(RE::GFxMovie* a_this, const char* a_method, RE::GFxValue* a_result, const char* a_fmt, ...)
            {
                if (kTraceSwf && Watched(a_this)) {  // trace only (was a lock + map lookup per call)
                    InHook guard;
                    if constexpr (kTraceSwf) {
                        LogCall("game -> panel InvokeFmt", a_method, std::format("format \"{}\"", a_fmt ? a_fmt : ""));
                    }
                }
                std::va_list args;
                va_start(args, a_fmt);
                const bool result = InvokeArgsHook::Original(a_this, a_method, a_result, a_fmt, args);
                va_end(args);
                return result;
            }
            static inline decltype(&Thunk) Original = nullptr;
        };

        // Game -> panel: GFxMovie::SetVariable (vtable 0x10).
        struct SetVariableHook
        {
            static bool Thunk(RE::GFxMovie* a_this, const char* a_path, const RE::GFxValue& a_value, RE::GFxMovie::SetVarType a_type)
            {
                if (kTraceSwf && Watched(a_this)) {  // trace only (was a lock + map lookup per call)
                    InHook guard;
                    if constexpr (kTraceSwf) {
                        LogCall("game -> panel SetVariable", a_path, DeepText(a_value, 3));
                    }
                }
                return Original(a_this, a_path, a_value, a_type);
            }
            static inline decltype(&Thunk) Original = nullptr;
        };

        // ObjectInterface (GFxValue's back end) -> its movie: the first member is the GFxMovieRoot (a GFxMovieView).
        RE::GFxMovie* MovieOf(const RE::GFxValue::ObjectInterface* a_iface)
        {
            return a_iface ? *reinterpret_cast<RE::GFxMovie* const*>(a_iface) : nullptr;
        }

        // Game -> panel at object level (0.1.2): GFxValue::Invoke on a panel object, e.g. panel.SetSliders(array).
        // A function hook (MinHook), not a vtable slot: ObjectInterface has no vtable.
        struct ObjInvokeHook
        {
            using Fn = bool (*)(RE::GFxValue::ObjectInterface*, void*, RE::GFxValue*, const char*, const RE::GFxValue*, RE::UPInt, bool);
            static bool Thunk(RE::GFxValue::ObjectInterface* a_this, void* a_data, RE::GFxValue* a_result, const char* a_name, const RE::GFxValue* a_args, RE::UPInt a_count, bool a_isDObj)
            {
                if (kTraceSwf && Watched(MovieOf(a_this))) {  // trace only - this runs for every menu's objects
                    InHook guard;
                    if constexpr (kTraceSwf) {
                        LogCall("game -> panel obj.Invoke", a_name, ArgsText(a_args, static_cast<std::uint32_t>(a_count), 3));
                    }
                }
                SlowCall slow("game -> panel obj.Invoke", a_name);
                return Original(a_this, a_data, a_result, a_name, a_args, a_count, a_isDObj);
            }
            static inline Fn Original = nullptr;
        };

        // Game -> panel at object level: GFxValue::SetMember (e.g. sliderObj.text = "Hair").
        struct ObjSetMemberHook
        {
            using Fn = bool (*)(RE::GFxValue::ObjectInterface*, void*, const char*, const RE::GFxValue&, bool);
            static bool Thunk(RE::GFxValue::ObjectInterface* a_this, void* a_data, const char* a_name, const RE::GFxValue& a_value, bool a_isDObj)
            {
                if (kTraceSwf && Watched(MovieOf(a_this))) {  // trace only - this runs for every menu's objects
                    InHook guard;
                    if constexpr (kTraceSwf) {
                        LogCall("game -> panel obj.SetMember", a_name, DeepText(a_value, 2));
                    }
                }
                return Original(a_this, a_data, a_name, a_value, a_isDObj);
            }
            static inline Fn Original = nullptr;
        };

        // ------------------------------------------------------------------
        // Head probe (0.2.9): how the real RaceMenu changes the player's head vs. what we do to the NPC
        // ------------------------------------------------------------------

        // "SkyrimSE.exe+1234AB" / "skee64.dll+5678" for a code address (who called a hooked function).
        std::string CodeText(const void* a_addr)
        {
            HMODULE mod = nullptr;
            if (!::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    static_cast<LPCSTR>(a_addr), &mod) || !mod) {
                return std::format("{:X}", reinterpret_cast<std::uintptr_t>(a_addr));
            }
            char path[MAX_PATH]{};
            ::GetModuleFileNameA(mod, path, MAX_PATH);
            const std::string full(path);
            const auto        slash = full.find_last_of("\\/");
            return std::format("{}+{:X}", slash == std::string::npos ? full : full.substr(slash + 1),
                reinterpret_cast<std::uintptr_t>(a_addr) - reinterpret_cast<std::uintptr_t>(mod));
        }

        // Only while RaceMenu is open (the hooked functions run all the time in game).
        bool HeadWatch()
        {
            return g_raceSexOpen.load() && Hotkey::GetOption(Hotkey::Option::kDetailedLog);
        }

        // TESNPC::ChangeHeadPart: who changes which head part on which NPC.
        struct ChangeHeadPartHook
        {
            using Fn = void (*)(RE::TESNPC*, RE::BGSHeadPart*);
            static void Thunk(RE::TESNPC* a_this, RE::BGSHeadPart* a_part)
            {
                if (HeadWatch()) {
                    logger::info("HEAD ChangeHeadPart({}, {}) from {}", FormText(a_this), FormText(a_part), CodeText(_ReturnAddress()));
                }
                using Clock = std::chrono::steady_clock;
                const auto start = Clock::now();
                RealMenu::PrepareHeadPart(a_part);
                HeapCheck("before ChangeHeadPart");
                const auto ready = Clock::now();
                Original(a_this, a_part);
                const auto done = Clock::now();
                RealMenu::HeadPartChanged(a_this, a_part);
                if (const auto own = (ready - start) + (Clock::now() - done); HeadWatch() && own > std::chrono::milliseconds(3)) {
                    logger::info("Probe: this mod's part of that head part change took {:.0f} ms", std::chrono::duration<double, std::milli>(own).count());
                }
                HeapCheck("after ChangeHeadPart");
            }
            static inline Fn Original = nullptr;
        };

        // The code address is in SKSE's own DLL: a script asked (Actor.QueueNiNodeUpdate).
        bool FromSkse(const void* a_code)
        {
            HMODULE module = nullptr;
            wchar_t name[MAX_PATH]{};
            return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<const wchar_t*>(a_code), &module) &&
                   GetModuleFileNameW(module, name, MAX_PATH) != 0 && std::filesystem::path(name).filename().wstring().starts_with(L"skse64_");
        }

        // Actor::DoReset3D (SKSE's QueueNiNodeUpdate).
        struct DoReset3DHook
        {
            using Fn = void (*)(RE::Actor*, bool);
            static void Thunk(RE::Actor* a_this, bool a_updateWeight)
            {
                if (HeadWatch()) {
                    logger::info("HEAD DoReset3D({}, {}) from {}", FormText(a_this), a_updateWeight, CodeText(_ReturnAddress()));
                }
                if (RealMenu::HoldPlayerReset3D(a_this, a_updateWeight, FromSkse(_ReturnAddress()))) {
                    return;  // the player during a session (0.4.40): rebuilt at its end
                }
                HeapCheck("before DoReset3D");
                Original(a_this, a_updateWeight);
                HeapCheck("after DoReset3D");
                RealMenu::AfterReset3D(a_this);
                RaceSwitch::NewRace3D(a_this);
                HeapCheck("after AfterReset3D");
                HairFit::Now(a_this);
                PartColours::Now(a_this);  // the menu has put its parts on just before: new meshes, in their mod's colours until the rebuild
            }
            static inline Fn Original = nullptr;
        };

        // AIProcess::Update3DModel: each rebuild of a loaded actor's head ends here, the new one just hung on (some seconds after a save load the
        // player's too). It runs for every actor every frame: nothing but a look at the flags when no head is due.
        struct Update3DModelHook
        {
            using Fn = void (*)(RE::AIProcess*, RE::Actor*);
            static void Thunk(RE::AIProcess* a_this, RE::Actor* a_actor)
            {
                using Flag = RE::RESET_3D_FLAGS;
                const bool head = a_this && a_this->middleHigh && a_this->middleHigh->update3DModel.any(Flag::kHead, Flag::kFace);
                const bool body = a_this && a_this->middleHigh && a_this->middleHigh->update3DModel.any(Flag::kModel, Flag::kSkeleton);
                Original(a_this, a_actor);
                if (head) {
                    HairFit::Now(a_actor);
                }
                if (head || body) {  // a whole new body brings a new head as well
                    PartColours::Now(a_actor);
                }
            }
            static inline Fn Original = nullptr;
        };

        // Name of the FaceGen tint texture on the actor's loaded face (what makes the face lose its tint).
        std::string FaceTintText(RE::Actor* a_actor)
        {
            auto obj = a_actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace);
            auto geo = obj ? obj->AsGeometry() : nullptr;
            if (!geo) {
                return "no loaded face";
            }
            auto prop = geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
            auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            auto mat = shader ? shader->material : nullptr;
            if (!mat || mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return "face without FaceGen material";
            }
            auto tint = static_cast<RE::BSLightingShaderMaterialFacegen*>(mat)->tintTexture.get();
            return tint ? std::format("'{}'", tint->name.c_str()) : "no tint texture";
        }

        // Installs a MinHook detour on a game function given by its Address Library ID.
        template <class Fn>
        bool Detour(REL::RelocationID a_id, Fn a_thunk, Fn& a_original, std::string_view a_what)
        {
            const auto target = reinterpret_cast<void*>(a_id.address());
            if (MH_CreateHook(target, reinterpret_cast<void*>(a_thunk), reinterpret_cast<void**>(&a_original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::error("Could not hook {}", a_what);
                return false;
            }
            return true;
        }

        // FxDelegate::Invoke (ID 82640, FBE900; 0.4.95): the game's calls into a menu's GameDelegate callbacks, e.g.
        // ShowTextEntry after Done. It calls GFx's movie Invoke directly (not through the vtable) - the movie Invoke hook
        // never saw them (0.4.94 test). values[0] is left for the method name; the real arguments start at values[1].
        struct FxInvokeHook
        {
            static void Thunk(RE::GFxMovieView* a_movie, const char* a_method, RE::FxResponseArgsBase& a_args)
            {
                RE::GFxValue* values = nullptr;
                const auto    count = a_args.GetValues(&values);
                if (values && count >= 1 && RealMenu::SkipNameEntry(a_method, values + 1, count - 1)) {
                    return;
                }
                // skee's Sculpt tab history entry (CRGNUITask*: InvokeFunction(view, 'AddAction', {id, type, part...}))
                // -> one RaceMenu Undo step (the panel gets it as usual)
                if (values && count >= 2 && a_method && std::strcmp(a_method, "AddAction") == 0 && values[1].IsObject() && g_raceSexOpen.load()) {
                    RE::GFxValue id;
                    if (values[1].GetMember("id", &id) && id.IsNumber()) {
                        Original(a_movie, a_method, a_args);
                        RaceSwitch::NoteSculptAction(static_cast<int>(id.GetNumber()));
                        return;
                    }
                }
                Original(a_movie, a_method, a_args);
            }
            static inline decltype(&Thunk) Original = nullptr;
        };

        void HookObjects()
        {
            // MinHook may be started already (0.4.177's Erin hook at kPostPostLoad) - that is fine; 0.4.177 took
            // it as a failure and placed none of these hooks (name box at Done, player invisible after an NPC session)
            const auto init = MH_Initialize();
            if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
                logger::error("MinHook did not start - no object hooks");
                return;
            }
            const bool a = Detour(RE::Offset::GFxValue::ObjectInterface::Invoke, &ObjInvokeHook::Thunk, ObjInvokeHook::Original, "ObjectInterface::Invoke");
            bool       b = false;
            if constexpr (kTraceSwf) {  // trace only (it runs for every object of every menu)
                b = Detour(RE::Offset::GFxValue::ObjectInterface::SetMember, &ObjSetMemberHook::Thunk, ObjSetMemberHook::Original, "ObjectInterface::SetMember");
            }
            logger::info("Object hooks: Invoke {}, SetMember {}", a ? "ok" : "FAILED", kTraceSwf ? (b ? "ok" : "FAILED") : "off (no trace)");
            const bool c = Detour(RE::Offset::TESNPC::ChangeHeadPart, &ChangeHeadPartHook::Thunk, ChangeHeadPartHook::Original, "TESNPC::ChangeHeadPart");
            const bool d = Detour(RE::Offset::Actor::DoReset3D, &DoReset3DHook::Thunk, DoReset3DHook::Original, "Actor::DoReset3D");
            const bool u = Detour(RE::Offset::AIProcess::Update3DModel, &Update3DModelHook::Thunk, Update3DModelHook::Original, "AIProcess::Update3DModel");
            logger::info("Head hooks: ChangeHeadPart {}, DoReset3D {}, Update3DModel {}", c ? "ok" : "FAILED", d ? "ok" : "FAILED", u ? "ok" : "FAILED");
            // FxDelegate::Invoke: Address Library ID 82640 on 1.6 / 1.7 (FBE900 on 1.6.1170), ED6AC0 on 1.5.97. The function's
            // first bytes are the same in both and are checked on 1.5.97 before the hook goes in.
            constexpr std::uint8_t kInvokeStart[] = { 0x40, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0xC7, 0x44, 0x24, 0x20, 0xFE, 0xFF, 0xFF, 0xFF, 0x48,
                0x89, 0x5C, 0x24, 0x50, 0x48, 0x89, 0x74, 0x24, 0x60, 0x48, 0x8B, 0xDA, 0x48, 0x8B, 0xF9 };
            bool       e = false;
            const auto invoke = Addr::IsSE() ? Addr::Here(0xED6AC0) : REL::Module::IsAE() ? REL::ID(82640).address() : 0;
            if (invoke && (!Addr::IsSE() || std::memcmp(reinterpret_cast<const void*>(invoke), kInvokeStart, sizeof(kInvokeStart)) == 0)) {
                const auto target = reinterpret_cast<void*>(invoke);
                e = MH_CreateHook(target, reinterpret_cast<void*>(&FxInvokeHook::Thunk), reinterpret_cast<void**>(&FxInvokeHook::Original)) == MH_OK &&
                    MH_EnableHook(target) == MH_OK;
            }
            logger::info("FxDelegate::Invoke hook (name box skip): {}", e ? "ok" : "FAILED");
        }

        std::atomic<bool> g_movieHooked{ false };

        // Swaps one slot of a vtable, keeps the old function.
        template <class T>
        void PatchSlot(std::uintptr_t a_vtbl, std::size_t a_index, T a_thunk, T& a_original)
        {
            const auto slot = a_vtbl + a_index * sizeof(std::uintptr_t);
            a_original = *reinterpret_cast<T*>(slot);
            REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(a_thunk));
        }

        // Hooks the movie vtable (one class, GFxMovieRoot, shared by every menu movie) from any open menu.
        void HookMovies(const RE::BSFixedString& a_menuName)
        {
            if (g_movieHooked.load()) {
                return;
            }
            auto                ui = RE::UI::GetSingleton();
            RE::GPtr<RE::IMenu> menu;
            if (ui) {
                menu = ui->GetMenu(a_menuName);
            }
            if (!menu || !menu->uiMovie) {
                return;
            }
            if (g_movieHooked.exchange(true)) {
                return;
            }
            const auto vtbl = *reinterpret_cast<std::uintptr_t*>(menu->uiMovie.get());
            PatchSlot(vtbl, 0x17, &InvokeHook::Thunk, InvokeHook::Original);
            if constexpr (kTraceSwf) {  // trace only - they log and nothing else
                PatchSlot(vtbl, 0x10, &SetVariableHook::Thunk, SetVariableHook::Original);
                PatchSlot(vtbl, 0x18, &InvokeArgsHook::Thunk, InvokeArgsHook::Original);
                PatchSlot(vtbl, 0x16, &InvokeFmtHook::Thunk, InvokeFmtHook::Original);  // after 0x18: it calls InvokeArgs' original
            }
            logger::info("Movie hooks installed (from '{}', movie vtable RVA {:X})", a_menuName.c_str(), vtbl - REL::Module::get().base());
        }

        // Menu open / close. The first menu that opens also gives us the movie vtable.
        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                ClearWatchCache();
                if (a_event->opening) {
                    HookMovies(a_event->menuName);
                }
                if (a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                    g_raceSexOpen = a_event->opening;
                    logger::info("===== RaceSex Menu {} =====", a_event->opening ? "opened" : "closed");
                    if (auto ui = RE::UI::GetSingleton(); ui && a_event->opening) {
                        SculptLines::Install(ui->GetMenu(a_event->menuName).get());
                    }
                    if (!a_event->opening && g_weightSteps) {
                        logger::info("Probe: Weight slider ({}) - {} step(s), the game's ChangeWeight took {:.1f} ms each on average, longest {:.1f} ms",
                            g_weightNpc ? "NPC session" : "player's own RaceMenu", g_weightSteps, g_weightMs / g_weightSteps, g_weightMaxMs);
                    }
                    if (a_event->opening) {
                        RealMenu::PlayerMenuOpened();
                    }
                    if (!a_event->opening) {
                        RealMenu::PlayerMenuClosed();
                        g_weightSteps = 0;
                        g_weightMs = g_weightMaxMs = 0.0;
                    }
                    if (Dumps() && a_event->opening) {
#ifdef SRMNPC_LAG_RECORDER
                        Profile::Start([] { return g_raceSexOpen.load(); });
                        WatchPanelCalls();
#endif
                        DumpLater("1 s after open", 1000);
                        DumpPlayerHeadLater("1 s after open");
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    // RaceMenu is open (any thread).
    bool RaceMenuOpen()
    {
        return g_raceSexOpen.load();
    }

    void Install()
    {
        static MenuSink sink;
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        }
        // The main menu is up at kDataLoaded: hook the movie vtable now, so nothing of the first RaceMenu is missed.
        for (auto name : { "Main Menu"sv, "Loading Menu"sv, "Cursor Menu"sv, "HUD Menu"sv }) {
            HookMovies(RE::BSFixedString(name));
        }
        HookObjects();
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_FxDelegate[0] };
        CallbackHook::Original = vtbl.write_vfunc(1, CallbackHook::Thunk);
        // The heap checked twice a second during NPC sessions too (other mods' work between our steps)
        if constexpr (kCheckHeap) {
            std::thread([]() {
                for (;;) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    HeapCheck("timer (0.5 s)");
                }
            }).detach();
        }
        logger::info("Probe installed (menu events, FxDelegate::Callback hook)");
    }

    void DumpHead(RE::Actor* a_actor, std::string_view a_why)
    {
        auto npc = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!npc) {
            return;
        }
        logger::info("HEAD DUMP {} ({}): race {}, overlays {}, face template {}", FormText(a_actor), a_why, FormText(a_actor->GetRace()),
            npc->HasOverlays() ? "yes" : "no", FormText(npc->faceNPC));
        for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) {
            auto hp = npc->headParts[i];
            if (!hp) {
                continue;
            }
            std::string extras;
            for (auto x : hp->extraParts) {
                extras += FormText(x) + " ";
            }
            const char* model = hp->GetModel();
            logger::info("  part {}: {} type {} model '{}' extras [{}]", i, FormText(hp), static_cast<int>(hp->type.get()), model ? model : "", extras);
        }
        if (auto face = a_actor->GetFaceNodeSkinned()) {
            std::string kids;
            for (auto& child : face->GetChildren()) {
                if (child) {
                    kids += std::format("{}{} | ", child->name.c_str(), child->GetAppCulled() ? " (hidden)" : "");
                }
            }
            logger::info("  3D face node: {}", kids);
        } else {
            logger::info("  3D face node: none");
        }
        logger::info("  face tint: {}", FaceTintText(a_actor));
    }
}
