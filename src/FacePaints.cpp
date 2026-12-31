// FacePaints - see FacePaints.h. The old head and its bones are never touched: their addresses are only compared.

#include "FacePaints.h"

#include "Hotkey.h"
#include "PaintsAfterLoad.h"
#include "Upkeep.h"

namespace FacePaints
{
    namespace
    {
        // The node a_actor's head meshes hang on, as they name it themselves (null: no head yet).
        RE::NiAVObject* HeadRoot(RE::Actor* a_actor)
        {
            const auto face = a_actor->GetFaceNodeSkinned();
            if (!face) {
                return nullptr;
            }
            for (const auto& child : face->GetChildren()) {
                const auto geo = child ? child->AsGeometry() : nullptr;
                const auto skin = geo ? geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
                if (skin && skin->rootParent == face) {
                    return face;
                }
            }
            return nullptr;
        }

        using Objects = std::unordered_set<const RE::NiAVObject*>;

        // Every object below a_object, itself too.
        void Collect(const RE::NiAVObject* a_object, Objects& a_out)
        {
            if (!a_object || !a_out.insert(a_object).second) {
                return;
            }
            if (const auto node = const_cast<RE::NiAVObject*>(a_object)->AsNode()) {
                for (const auto& child : node->GetChildren()) {
                    Collect(child.get(), a_out);
                }
            }
        }

        RE::NiSkinInstance* SkinOf(RE::NiAVObject* a_object)
        {
            const auto geo = a_object ? a_object->AsGeometry() : nullptr;
            const auto skin = geo ? geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
            return skin && skin->skinData && skin->bones ? skin : nullptr;
        }

        // The bones of a_skin that are not part of the actor any more (a_all = all its objects): gone, or another actor's.
        std::vector<std::uint32_t> LostBones(const RE::NiSkinInstance* a_skin, const Objects& a_all)
        {
            std::vector<std::uint32_t> out;
            for (std::uint32_t i = 0; i < a_skin->skinData->bones; ++i) {
                if (a_skin->bones[i] && !a_all.contains(a_skin->bones[i])) {
                    out.push_back(i);
                }
            }
            return out;
        }

        // A face paint layer made from the head of an actor's last 3D keeps the bones of that 3D. Once their memory is used for something
        // else, whoever looks at them while drawing crashes (BetterDeformation reads their names). They become the bones of the head shown.
        void MendBones(RE::Actor* a_actor, RE::NiAVObject* a_body, RE::NiNode* a_root)
        {
            const auto face = a_actor->GetFaceNodeSkinned();
            Objects    all;
            for (const auto& child : a_root->GetChildren()) {
                const auto layer = child && child->name.c_str() && std::strncmp(child->name.c_str(), "Face [", 6) == 0 ? SkinOf(child.get()) : nullptr;
                if (!layer) {
                    continue;
                }
                const auto          count = layer->skinData->bones;
                RE::NiSkinInstance* head = nullptr;  // the head mesh the layer is a copy of, else one with as many bones
                bool                same = false;
                if (face) {
                    for (const auto& part : face->GetChildren()) {
                        const auto skin = SkinOf(part.get());
                        if (!skin || skin->skinData->bones != count) {
                            continue;
                        }
                        same = same || std::equal(layer->bones, layer->bones + count, skin->bones);
                        if (skin->skinData == layer->skinData) {
                            head = skin;
                        }
                    }
                }
                if (same) {
                    continue;  // the usual case: no walk through all objects
                }
                if (all.empty()) {
                    Collect(a_body, all);
                }
                const auto lost = LostBones(layer, all);
                if (lost.empty()) {
                    continue;
                }
                const auto headBone = a_body->GetObjectByName("NPC Head [Head]");
                int        put = 0;
                for (const auto i : lost) {
                    auto bone = head && head->bones[i] && all.contains(head->bones[i]) ? head->bones[i] : headBone;
                    if (bone) {
                        layer->bones[i] = bone;
                        if (layer->boneWorldTransforms) {
                            layer->boneWorldTransforms[i] = &bone->world;
                        }
                        ++put;
                    }
                }
                logger::info("FacePaints: {} [{:08X}] - {} had {} of {} bones of an earlier body, {} put right", a_actor->GetDisplayFullName(),
                    a_actor->GetFormID(), child->name.c_str(), lost.size(), count, put);
            }
        }

        // For the log only: any other mesh of the actor with such bones, once per mesh.
        void NoteLostBones(RE::Actor* a_actor, RE::NiAVObject* a_body)
        {
            static std::set<std::pair<RE::FormID, std::string>> noted;
            Objects                                             all;
            Collect(a_body, all);
            for (const auto object : all) {
                const auto skin = SkinOf(const_cast<RE::NiAVObject*>(object));
                const auto lost = skin ? LostBones(skin, all).size() : 0;
                if (lost == 0 || noted.size() >= 200) {
                    continue;
                }
                const char* name = object->name.c_str();
                const char* parent = object->parent ? object->parent->name.c_str() : nullptr;
                if (noted.emplace(a_actor->GetFormID(), name ? name : "").second) {
                    logger::info("FacePaints: {} [{:08X}] - mesh '{}' below '{}' has {} of {} bones that are not part of it (logged once)",
                        a_actor->GetDisplayFullName(), a_actor->GetFormID(), name ? name : "?", parent ? parent : "?", lost, skin->skinData->bones);
                }
            }
        }
    }

    void Follow(RE::Actor* a_actor, bool a_note)
    {
        const auto body = a_actor && a_actor->Is3DLoaded() ? a_actor->Get3D(false) : nullptr;
        const auto root = body ? body->GetObjectByName("NPC Root [Root]") : nullptr;
        const auto node = root ? root->AsNode() : nullptr;
        if (node) {
            MendBones(a_actor, body, node);
            if (a_note) {
                NoteLostBones(a_actor, body);
            }
        }
        const auto head = node ? HeadRoot(a_actor) : nullptr;
        if (!head) {
            return;
        }
        int mended = 0;
        for (const auto& child : node->GetChildren()) {
            const auto geo = child ? child->AsGeometry() : nullptr;
            const auto name = geo ? geo->name.c_str() : nullptr;
            if (!name || std::strncmp(name, "Face [", 6) != 0) {
                continue;
            }
            const auto skin = geo->GetGeometryRuntimeData().skinInstance.get();
            if (skin && skin->rootParent != head) {
                skin->rootParent = head;
                ++mended;
            }
        }
        if (mended > 0) {
            logger::info("FacePaints: {} [{:08X}] - {} face paint layer(s) still on an old head, now on the one it has", a_actor->GetDisplayFullName(),
                a_actor->GetFormID(), mended);
        }
    }

    void Start()
    {
        std::thread([]() {
            auto waiting = std::make_shared<std::atomic<bool>>(false);
            for (std::uint32_t round = 0;; ++round) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (!waiting->exchange(true)) {  // never more than one in the queue
                    SKSE::GetTaskInterface()->AddTask([waiting, note = round % 10 == 0 && Hotkey::GetOption(Hotkey::Option::kDetailedLog)]() {
                        *waiting = false;
                        int npcs = 0;
                        {
                            const Upkeep::Run run;
                            Follow(RE::PlayerCharacter::GetSingleton(), note);
                            if (const auto lists = RE::ProcessLists::GetSingleton()) {
                                for (auto& handle : lists->highActorHandles) {
                                    const auto npc = handle.get();
                                    PaintsAfterLoad::Follow(npc.get());
                                    Follow(npc.get(), note);
                                    ++npcs;
                                }
                            }
                        }
                        Upkeep::Report(Hotkey::GetOption(Hotkey::Option::kDetailedLog), npcs);
                    });
                }
            }
        }).detach();
    }
}
