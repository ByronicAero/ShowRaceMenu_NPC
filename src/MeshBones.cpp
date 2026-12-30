// MeshBones - see MeshBones.h.

#include "MeshBones.h"

#include "RaceSwitch.h"

#include <nlohmann/json.hpp>

#include <map>
#include <set>
#include <thread>

namespace MeshBones
{
    namespace
    {
        // Main thread: the bones of one actor's skeleton (first = first person).
        struct Bones
        {
            std::set<std::string> seen;   // had such a value since the change
            std::set<std::string> clean;  // taken off and drawn again
        };
        std::map<std::pair<RE::FormID, bool>, Bones> g_bones;
        std::atomic<int>                             g_watch{ 0 };  // the newest watch: an older one stops

        // The bones the meshes under a_root bring values for ("SDTA": a list with names, "HH_OFFSET": the height of the whole body).
        std::set<std::string> Brought(RE::NiAVObject* a_root)
        {
            static const RE::BSFixedString kList("SDTA"), kHeight("HH_OFFSET");
            std::set<std::string>          out;
            RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
                if (a_object->GetExtraData(kHeight)) {
                    out.emplace("NPC");
                }
                const auto extra = a_object->GetExtraData(kList);
                const auto list = extra ? netimmerse_cast<RE::NiStringExtraData*>(extra) : nullptr;
                if (list && list->value) {
                    const auto entries = nlohmann::json::parse(list->value, nullptr, false);
                    for (const auto& entry : entries.is_array() ? entries : nlohmann::json::array()) {
                        if (entry.is_object() && entry.contains("name") && entry["name"].is_string()) {
                            out.insert(entry["name"].get<std::string>());
                        }
                    }
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return out;
        }

        // Main thread: the check itself, once.
        void Check(RE::Actor* a_actor)
        {
            const auto base = a_actor->GetActorBase();
            if (!base || !a_actor->Is3DLoaded()) {
                return;
            }
            const auto third = a_actor->Get3D(false);
            for (const bool first : { false, true }) {
                const auto root = first ? a_actor->Get3D(true) : third;
                if (!root || (first && root == third)) {
                    continue;
                }
                auto&      bones = g_bones[{ a_actor->GetFormID(), first }];
                const auto now = RaceSwitch::MeshBoneValues(a_actor, first, base->IsFemale());
                const auto other = RaceSwitch::MeshBoneValues(a_actor, first, !base->IsFemale());  // of the sex before
                bones.seen.insert(now.begin(), now.end());
                bones.seen.insert(other.begin(), other.end());
                if (!other.empty()) {
                    RaceSwitch::TakeOffMeshBones(a_actor, first, !base->IsFemale(), other, false);
                }
                if (bones.seen.empty()) {
                    continue;
                }
                const auto            brought = Brought(root);
                std::set<std::string> left;
                for (const auto& bone : bones.seen) {
                    if (brought.contains(bone)) {
                        bones.clean.erase(bone);
                    } else if (now.contains(bone) || !bones.clean.contains(bone)) {
                        left.insert(bone);
                    }
                }
                if (!left.empty()) {
                    RaceSwitch::TakeOffMeshBones(a_actor, first, base->IsFemale(), left, true);
                    bones.clean.insert(left.begin(), left.end());
                    std::string names;
                    for (const auto& bone : left) {
                        names += std::format(" '{}'", bone);
                    }
                    logger::info("MeshBones: {} [{:08X}]{} - bone values of feet / shoes it no longer has taken off:{}", a_actor->GetDisplayFullName(),
                        a_actor->GetFormID(), first ? " first person" : "", names);
                }
            }
        }
    }

    void Watch(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return;
        }
        std::thread([handle = a_actor->GetHandle(), watch = ++g_watch]() {
            constexpr int kTimes = 60;  // 6 s: a reset puts the look on some seconds after the change
            for (int i = 0; i < kTimes && watch == g_watch.load(); ++i) {
                SKSE::GetTaskInterface()->AddTask([handle, watch, last = i == kTimes - 1]() {
                    if (watch != g_watch.load()) {
                        return;
                    }
                    if (const auto actor = handle.get()) {
                        Check(actor.get());
                    }
                    if (last) {
                        g_bones.clear();
                    }
                });
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }).detach();
    }
}
