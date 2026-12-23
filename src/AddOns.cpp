// AddOns - see AddOns.h. An add-on's listeners (event sinks) are found by the DLL their code is in, so no address of the add-on
// is needed and an update of it does not matter. Nothing of the add-on itself is changed.

#include "AddOns.h"

#include <Windows.h>

namespace AddOns
{
    namespace
    {
        // Lifecast: hides RaceMenu's panel and edits the player's hair, head parts, colours, weight, body and paints directly; it
        // also hides whoever stands between the camera and the player (= the edited NPC).
        constexpr const wchar_t* kPaused[] = { L"Lifecast.dll" };

        bool g_paused = false;

        // a_object's class is from one of the kPaused DLLs.
        bool IsPaused(const void* a_object)
        {
            const auto vtable = a_object ? *static_cast<const void* const*>(a_object) : nullptr;
            HMODULE    module = nullptr;
            if (!vtable || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCWSTR>(vtable), &module)) {
                return false;
            }
            return std::ranges::any_of(kPaused, [&](const wchar_t* a_dll) { return GetModuleHandleW(a_dll) == module; });
        }

        // The paused listeners of one event source, with their place in its list.
        template <class Event>
        struct Listeners
        {
            using Source = RE::BSTEventSource<Event>;
            using Sink = RE::BSTEventSink<Event>;

            std::vector<std::pair<std::uint32_t, Sink*>> taken;

            std::size_t Take(Source* a_source)
            {
                if (!a_source) {
                    return 0;
                }
                RE::BSSpinLockGuard lock(a_source->lock);
                for (std::uint32_t i = 0; i < a_source->sinks.size(); ++i) {
                    if (auto sink = a_source->sinks[i]; IsPaused(sink)) {
                        taken.emplace_back(i, sink);
                    }
                }
                for (const auto& [index, sink] : taken) {
                    a_source->RemoveEventSink(sink);
                }
                return taken.size();
            }

            void GiveBack(Source* a_source)
            {
                if (!a_source) {
                    return;
                }
                RE::BSSpinLockGuard lock(a_source->lock);
                auto&               sinks = a_source->sinks;
                for (const auto& [index, sink] : taken) {  // lowest place first: each lands where it was
                    const auto before = sinks.size();
                    a_source->AddEventSink(sink);
                    if (sinks.size() == before + 1 && index < before) {
                        std::rotate(sinks.begin() + index, sinks.end() - 1, sinks.end());
                    }
                }
                taken.clear();
            }
        };

        Listeners<RE::MenuOpenCloseEvent> g_menus;
        Listeners<RE::InputEvent*>        g_input;

        RE::BSTEventSource<RE::MenuOpenCloseEvent>* Menus()
        {
            auto ui = RE::UI::GetSingleton();
            return ui ? ui->GetEventSource<RE::MenuOpenCloseEvent>() : nullptr;
        }

        RE::BSTEventSource<RE::InputEvent*>* Input() { return RE::BSInputDeviceManager::GetSingleton(); }

        // EVG Conditional Idles: the mod's own on / off switches (its MCM) of the NPC animations, each only plays at 1.
        constexpr const char* kEvgPlugin = "EVGConditionalIdles.esp";
        constexpr RE::FormID  kEvgSwitches[] = {
            0x80A,                       // wading in water
            0xD6C, 0xD6D, 0xD6E,         // cold, injured, shield
            0xD6F, 0xD70, 0xD71,         // tired (2), headache
            0xD72, 0xD73                 // modesty female, male
        };
        std::vector<std::pair<RE::TESGlobal*, float>> g_evgOff;  // switched off for the session, with the value before

        void PauseEvg()
        {
            auto data = RE::TESDataHandler::GetSingleton();
            if (!data || !g_evgOff.empty()) {
                return;
            }
            for (const auto id : kEvgSwitches) {
                if (auto global = data->LookupForm<RE::TESGlobal>(id, kEvgPlugin); global && global->value != 0.0f) {
                    g_evgOff.emplace_back(global, global->value);
                    global->value = 0.0f;
                }
            }
            if (!g_evgOff.empty()) {
                logger::info("AddOns: EVG Conditional Idles - {} NPC animation switch(es) off while RaceMenu is open on an NPC", g_evgOff.size());
            }
        }

        void ResumeEvg()
        {
            if (g_evgOff.empty()) {
                return;
            }
            for (const auto& [global, value] : g_evgOff) {
                if (global->value == 0.0f) {  // else somebody set it since (a loaded game)
                    global->value = value;
                }
            }
            logger::info("AddOns: EVG Conditional Idles - {} NPC animation switch(es) back as they were", g_evgOff.size());
            g_evgOff.clear();
        }
    }

    void Pause()
    {
        PauseEvg();
        if (g_paused || std::ranges::none_of(kPaused, [](const wchar_t* a_dll) { return GetModuleHandleW(a_dll) != nullptr; })) {
            return;
        }
        g_paused = true;
        const auto menus = g_menus.Take(Menus());
        const auto input = g_input.Take(Input());
        if (menus) {
            logger::info("AddOns: Lifecast paused while RaceMenu is open on an NPC - it would edit the player ({} menu, {} input listeners)", menus, input);
        } else {
            logger::warn("Lifecast is installed but could not be paused: while you edit an NPC it may change your own character");
        }
    }

    void Resume()
    {
        ResumeEvg();
        if (!std::exchange(g_paused, false)) {
            return;
        }
        g_menus.GiveBack(Menus());
        g_input.GiveBack(Input());
        logger::info("AddOns: Lifecast works again (NPC session over)");
    }
}
