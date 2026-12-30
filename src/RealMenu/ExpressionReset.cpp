// ExpressionReset - "Reset Expressions" at the top of RaceMenu's Expressions tab (player + NPC): every slider of that tab back to 0 in one go.
// The sliders are moved the way RaceMenu moves them (RaceSwitch::SlidersToZero), so Done saves it like any other edit, and it is one
// RaceMenu Undo step. The slider itself goes back to 0 at once.

#include "Internal.h"

#include "RaceSwitch.h"

namespace RealMenu
{
    namespace
    {
        constexpr int         kExpressionsTab = 1024;  // RaceMenu's flag of the tab
        constexpr const char* kCallback = kResetExpressions;

        // UI thread: the panel, its list and the entries in it. False: not RaceMenu's own panel.
        bool PanelList(RE::GFxValue& a_panels, RE::GFxValue& a_list, RE::GFxValue& a_entries)
        {
            const auto ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            const auto movie = menu ? menu->uiMovie : nullptr;
            return movie && movie->GetVariable(&a_panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") && a_panels.IsObject() &&
                   a_panels.GetMember("itemList", &a_list) && a_list.IsObject() && a_list.GetMember("entryList", &a_entries) && a_entries.IsArray();
        }

        // Where our slider is in the list, and the first other row of the tab. -1: not there.
        std::pair<int, int> Places(RE::GFxValue& a_entries)
        {
            int own = -1, row = -1;
            for (std::uint32_t i = 0; i < a_entries.GetArraySize() && (own < 0 || row < 0); ++i) {
                RE::GFxValue entry, value;
                if (!a_entries.GetElement(i, &entry) || !entry.IsObject()) {
                    continue;
                }
                if (entry.GetMember("callbackName", &value) && value.IsString() && std::strcmp(value.GetString(), kCallback) == 0) {
                    own = static_cast<int>(i);
                } else if (row < 0 && entry.GetMember("filterFlag", &value) && value.IsNumber() && static_cast<int>(value.GetNumber()) == kExpressionsTab) {
                    row = static_cast<int>(i);
                }
            }
            return { own, row };
        }

        // UI thread: the slider was moved.
        void Reset()
        {
            const int count = RaceSwitch::SlidersToZero(kExpressionsTab);
            RE::GFxValue panels, list, entries, entry;
            if (!PanelList(panels, list, entries)) {
                return;
            }
            if (const int own = Places(entries).first; own >= 0 && entries.GetElement(own, &entry)) {
                entry.SetMember("position", 0.0);
                list.Invoke("requestUpdate");
            }
            if (count > 0) {
                logger::info("RealMenu: Reset Expressions - {} slider(s) back to 0", count);
            }
        }
    }

    void AddExpressionReset()
    {
        RE::GFxValue panels, list, entries;
        if (!PanelList(panels, list, entries) || Places(entries).second < 0) {
            return;  // no Expressions for this race
        }
        if (Places(entries).first < 0) {
            const auto   text = std::format("Reset Expressions;;{};;{};;0;;1;;1;;0", kExpressionsTab, kCallback);
            RE::GFxValue line(text.c_str());
            panels.Invoke("RSM_AddSliders", nullptr, &line, 1);
        }
        const auto [at, row] = Places(entries);
        RE::GFxValue entry;
        if (at > row && row >= 0 && entries.GetElement(at, &entry)) {
            const std::array<RE::GFxValue, 2> out{ RE::GFxValue(static_cast<double>(at)), RE::GFxValue(1.0) };
            entries.Invoke("splice", nullptr, out.data(), out.size());
            const std::array<RE::GFxValue, 3> in{ RE::GFxValue(static_cast<double>(row)), RE::GFxValue(0.0), entry };
            entries.Invoke("splice", nullptr, in.data(), in.size());
        }
        list.Invoke("requestInvalidate");
        static bool logged = false;
        if (!std::exchange(logged, true)) {
            logger::info("RealMenu: Reset Expressions {} RaceMenu's Expressions tab (logged once)", at >= 0 ? "added to" : "could NOT be added to");
        }
    }

    bool ExpressionResetEvent(const std::string& a_event, const RE::GFxValue* a_args, std::uint32_t a_count)
    {
        if (a_event != "RSM_SliderChange" || a_count < 3 || !a_args[1].IsString() || !a_args[2].IsNumber() || std::strcmp(a_args[1].GetString(), kCallback) != 0) {
            return false;
        }
        if (a_args[2].GetNumber() >= 0.5) {
            SKSE::GetTaskInterface()->AddUITask([]() { Reset(); });  // once the slider's own call is through
        }
        return true;
    }
}
