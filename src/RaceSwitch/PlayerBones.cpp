// PlayerBones - your own character's RaceMenu bone sizes, positions and turns (body scales, height, heels) while RaceMenu is open on an NPC.
// RaceMenu Enhancer 4's Presets panel clears them on the player before it changes the race or sex for a preset, also when an NPC is open.
//   open    every value of the player is kept
//   close   and before a game save: if they were cleared, they go back and the bones are drawn again
// RaceMenu 0.4.16 has no such list (g_transform is empty there); Enhancer leaves its values alone too.

#include "Internal.h"

#include "PlayerBonesCore.h"

namespace RaceSwitch
{
    namespace
    {
        constexpr std::string_view kMeshKey = "internal";  // skee's key for what a mesh brings itself

        // One key of a bone with all its values.
        struct Bone
        {
            bool                                  first = false, female = false;
            std::string                           node, key;
            std::optional<INiTransform::Position> position;
            std::optional<INiTransform::Rotation> rotation;
            std::optional<float>                  scale;
            std::optional<std::uint32_t>          mode;
        };
        using Bones = std::map<std::tuple<bool, bool, std::string, std::string>, Bone>;  // first person, female, bone, key

        // Collects every value of one skeleton.
        class Collector : public INiTransform::NodeVisitor
        {
        public:
            Collector(Bones& a_out, bool a_first, bool a_female) :
                out(a_out), first(a_first), female(a_female) {}
            bool VisitPosition(const char* a_node, const char* a_key, INiTransform::Position& a_v) override { return Set(a_node, a_key, &Bone::position, a_v); }
            bool VisitRotation(const char* a_node, const char* a_key, INiTransform::Rotation& a_v) override { return Set(a_node, a_key, &Bone::rotation, a_v); }
            bool VisitScale(const char* a_node, const char* a_key, float a_v) override { return Set(a_node, a_key, &Bone::scale, a_v); }
            bool VisitScaleMode(const char* a_node, const char* a_key, std::uint32_t a_v) override { return Set(a_node, a_key, &Bone::mode, a_v); }

        private:
            // False: go on with the next one.
            template <class T, class V>
            bool Set(const char* a_node, const char* a_key, T a_field, const V& a_value)
            {
                if (a_node && a_key) {
                    auto& b = out[{ first, female, a_node, a_key }];
                    b.first = first;
                    b.female = female;
                    b.node = a_node;
                    b.key = a_key;
                    b.*a_field = a_value;
                }
                return false;
            }
            Bones& out;
            bool   first, female;
        };

        Bones       g_kept;             // main thread; empty = no NPC session
        RE::FormID  g_shoes = 0;        // what the player wore on the feet then

        // Everything the player has now, both skeletons and both sexes (a clear takes all of them).
        Bones Now(RE::Actor* a_player)
        {
            Bones out;
            for (const bool first : { false, true }) {
                for (const bool female : { false, true }) {
                    Collector collector(out, first, female);
                    g_transform->VisitNodes(a_player, first, female, collector);
                }
            }
            return out;
        }

        RE::FormID Shoes(RE::Actor* a_player)
        {
            const auto worn = a_player->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kFeet);
            return worn ? worn->GetFormID() : 0;
        }
    }

    void PlayerBonesKeep()
    {
        PlayerBonesForget();
        const auto player = RE::PlayerCharacter::GetSingleton();
        if (!g_transform || !player) {
            return;
        }
        g_kept = Now(player);
        g_shoes = Shoes(player);
        logger::info("PlayerBones: {} bone value(s) of the player kept while RaceMenu is open on an NPC", g_kept.size());
    }

    void PlayerBonesBack(std::string_view a_when)
    {
        const auto player = RE::PlayerCharacter::GetSingleton();
        const auto base = player ? player->GetActorBase() : nullptr;
        if (g_kept.empty() || !g_transform || !base) {
            return;
        }
        const auto                          now = Now(player);
        std::vector<PlayerBonesCore::Value> values;
        std::vector<Bone*>                  bones;
        for (auto& [id, bone] : g_kept) {
            values.push_back({ now.contains(id), bone.key == kMeshKey });
            bones.push_back(&bone);
        }
        const auto gone = static_cast<std::size_t>(std::ranges::count_if(values, [](const auto& v) { return !v.there; }));
        const auto back = PlayerBonesCore::GoBack(values, Shoes(player) == g_shoes);
        if (back.empty()) {
            logger::info("PlayerBones: {} - {} of the player's {} bone value(s) gone, nothing to put back", a_when, gone, values.size());
            return;
        }
        std::set<std::pair<bool, std::string>> draw;
        for (const auto i : back) {
            auto&       b = *bones[i];
            const char *node = b.node.c_str(), *key = b.key.c_str();
            if (b.position) {
                g_transform->AddNodeTransformPosition(player, b.first, b.female, node, key, *b.position);
            }
            if (b.rotation) {
                g_transform->AddNodeTransformRotation(player, b.first, b.female, node, key, *b.rotation);
            }
            if (b.scale) {
                g_transform->AddNodeTransformScale(player, b.first, b.female, node, key, *b.scale);
            }
            if (b.mode) {
                g_transform->AddNodeTransformScaleMode(player, b.first, b.female, node, key, *b.mode);
            }
            if (b.female == base->IsFemale()) {
                draw.emplace(b.first, b.node);
            }
        }
        if (player->Is3DLoaded()) {
            for (const auto& [first, node] : draw) {
                g_transform->UpdateNodeTransforms(player, first, base->IsFemale(), node.c_str());
            }
        }
        logger::info("PlayerBones: {} - the player's bone values were cleared in the session, {} of {} put back", a_when, back.size(), values.size());
    }

    void PlayerBonesForget()
    {
        g_kept.clear();
        g_shoes = 0;
    }
}
