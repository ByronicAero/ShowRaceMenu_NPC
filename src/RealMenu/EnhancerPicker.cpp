// EnhancerPicker - RaceMenu Enhancer's part picker on an NPC of the other sex than the player: with pictures, tags and colours.
//   why      it looks a slider up in the menu's slider list of the PLAYER's sex. The menu fills and reads only the list of the sex it edits, so
//            for such an NPC the picker found nothing and showed names alone.
//   how      the NPC's sliders are copied into that list, for the race shown. The picks still go through the menu, on the NPC.
//   undone   before each race or sex change, when the menu starts to use other lists. With RaceMenu the lists themselves are gone.

#include "Internal.h"

namespace RealMenu
{
    namespace
    {
        using Sliders = RE::BSTArray<MenuSlider>;

        // The copy lent last. UI thread.
        struct Lent
        {
            const void*             menu = nullptr;   // compared only
            Sliders*                list = nullptr;   // whose content it is; used only while that menu is open
            const MenuSlider*       ours = nullptr;   // the copy: another block there = the menu has made the list anew
            std::vector<MenuSlider> before;
        };
        Lent g_lent;

        RE::GPtr<RE::IMenu> OpenMenu()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        }

        void Put(Sliders& a_list, const std::vector<MenuSlider>& a_what)
        {
            a_list.clear();
            for (const auto& slider : a_what) {
                a_list.push_back(slider);
            }
        }
    }

    void TakeBackPickerSliders()
    {
        const auto lent = std::exchange(g_lent, {});
        const auto menu = OpenMenu();
        if (menu && menu.get() == lent.menu && lent.list && !lent.list->empty() && lent.list->data() == lent.ours) {
            Put(*lent.list, lent.before);
        }
    }

    void LendPickerSliders()
    {
        static const bool installed = GetModuleHandleW(L"FUCK-RACE.dll") != nullptr;
        TakeBackPickerSliders();
        const auto menu = installed && g_active ? OpenMenu() : nullptr;
        const auto npc = menu ? SessionNpc() : RE::NiPointer<RE::Actor>();
        const auto base = npc ? npc->GetActorBase() : nullptr;
        const auto player = RE::PlayerCharacter::GetSingleton()->GetActorBase();
        if (!base || !player || base->IsFemale() == player->IsFemale()) {
            return;
        }
        const auto at = reinterpret_cast<std::uintptr_t>(menu.get());
        const auto lists = reinterpret_cast<RE::BSTArray<MenuRaceSliders>*>(at + 0x140);  // men, women
        const auto race = *reinterpret_cast<const std::uint32_t*>(at + 0x188);
        auto&      from = lists[base->IsFemale() ? 1 : 0];
        auto&      to = lists[player->IsFemale() ? 1 : 0];
        if (race >= from.size() || race >= to.size() || from[race].race != to[race].race || from[race].sliders.empty()) {
            return;
        }
        auto& list = to[race].sliders;
        g_lent.menu = menu.get();
        g_lent.list = &list;
        g_lent.before.assign(list.begin(), list.end());
        Put(list, std::vector<MenuSlider>(from[race].sliders.begin(), from[race].sliders.end()));
        g_lent.ours = list.data();
        static bool logged = false;
        if (!std::exchange(logged, true)) {
            logger::info("RealMenu: RaceMenu Enhancer's part picker gets the NPC's {} sliders too, it is not of the player's sex ({} there before; logged once)",
                list.size(), g_lent.before.size());
        }
    }
}
