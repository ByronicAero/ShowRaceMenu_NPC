// PaintsAfterLoad - see PaintsAfterLoad.h.
//   missing   the look has a paint, its shape is not on the body: RaceMenu's own step makes the shapes again. Twice at most for one body:
//             under clothes without skin there are none, and that is right.
//   a save    while one is written the looks are out of RaceMenu's data. A body loaded meanwhile has empty shapes: made again after it.

#include "PaintsAfterLoad.h"

#include "Addr.h"
#include "RaceMenuOverlayOptions.h"
#include "RaceSwitch.h"

namespace PaintsAfterLoad
{
    namespace
    {
        constexpr std::int64_t kFirstMs = 150;
        constexpr std::int64_t kSecondMs = 1200;

        // A body as it was seen first.
        struct Body
        {
            const RE::NiAVObject* root = nullptr;  // only compared
            std::int64_t          since = 0;
            int                   tries = 0;
            bool                  duringSave = false;
            bool                  done = false;
        };
        std::unordered_map<RE::FormID, Body> g_bodies;  // main thread

        // The paint a_node ("Body [Ovl3]") is in a slot RaceMenu has now.
        bool SlotThere(const std::string& a_node, const RaceMenuOverlayOptions::Numbers& a_numbers)
        {
            const auto at = a_node.find("[Ovl");
            const int  slot = at == std::string::npos ? -1 : std::atoi(a_node.c_str() + at + 4);
            const auto part = a_node.starts_with("Body") ? 0 : a_node.starts_with("Hands") ? 1 : a_node.starts_with("Feet") ? 2 : -1;
            return part >= 0 && slot >= 0 && slot < a_numbers[part];
        }
    }

    void Follow(RE::Actor* a_actor)
    {
        if (!Addr::IsSE()) {
            return;  // RaceMenu for the newer versions makes the shapes itself
        }
        const auto root = a_actor && !a_actor->IsPlayerRef() && a_actor->Is3DLoaded() ? a_actor->Get3D(false) : nullptr;
        if (!root || !RaceMenuOverlayOptions::Available()) {
            return;
        }
        auto& body = g_bodies[a_actor->GetFormID()];
        if (body.root != root) {
            body = { root, util::NowMs() };
        }
        if (body.done) {
            return;
        }
        if (RaceSwitch::LooksHeldForSave()) {
            body.duringSave = true;
            return;
        }
        const auto age = util::NowMs() - body.since;
        const auto ui = RE::UI::GetSingleton();
        if (age < (body.tries == 0 ? kFirstMs : kSecondMs) || !ui || ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return;
        }
        const auto numbers = RaceMenuOverlayOptions::Shown();
        int        paints = 0, missing = 0;
        for (const auto& node : RaceSwitch::LookPaints(a_actor->GetFormID())) {
            if (SlotThere(node, numbers)) {
                ++paints;
                missing += root->GetObjectByName(node) ? 0 : 1;
            }
        }
        const bool empty = std::exchange(body.duringSave, false) && paints > 0;
        if (missing == 0 && !empty) {
            body.done = body.tries > 0 || age >= kSecondMs;  // looked at once more: the shapes can come a moment later
            return;
        }
        if (body.tries >= 2) {
            logger::info("PaintsAfterLoad: {} [{:08X}] - {} of {} paint(s) still not on its body (covered by its clothes?)", a_actor->GetDisplayFullName(),
                a_actor->GetFormID(), missing, paints);
            body.done = true;
            return;
        }
        ++body.tries;
        logger::info("PaintsAfterLoad: {} [{:08X}] - {} of {} paint(s) not on its new body{}, made again (try {})", a_actor->GetDisplayFullName(),
            a_actor->GetFormID(), missing, paints, empty ? " (loaded while the game saved)" : "", body.tries);
        RaceMenuOverlayOptions::BuildAgain(a_actor);
    }
}
