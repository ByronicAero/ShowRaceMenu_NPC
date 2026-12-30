// JointFix - see JointFix.h.

#include "JointFix.h"

#include "HeightFixCore.h"
#include "Papyrus.h"
#include "Upkeep.h"

#include <nlohmann/json.hpp>

#include <map>
#include <mutex>
#include <thread>

namespace JointFix
{
    namespace
    {
        constexpr const char*  kScript = "MuJointFixUtil";
        constexpr const char*  kSwitch = "ToggleFixes";
        constexpr std::int32_t kHeight = 4;  // its number for the height fix
        constexpr auto         kAgain = std::chrono::seconds(2);

        std::mutex        g_sceneLock;
        HeightFix::Scenes g_scenes;

        // Main thread, one character near the player.
        struct Feet
        {
            std::vector<const void*>              worn;  // the meshes on it when `lifts` was read (compared only)
            bool                                  lifts = false;
            bool                                  off = false;  // switched off by us
            std::chrono::steady_clock::time_point asked;
        };
        std::map<RE::FormID, Feet> g_feet;

        // A mesh under a_root lifts the whole body ("SDTA", the bone 'NPC'). High heels say it another way: Mu Joint Fix knows those.
        bool Lifts(RE::NiAVObject* a_root)
        {
            static const RE::BSFixedString kList("SDTA");
            bool                           out = false;
            RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
                const auto extra = a_object->GetExtraData(kList);
                const auto list = extra ? netimmerse_cast<RE::NiStringExtraData*>(extra) : nullptr;
                const auto entries = list && list->value ? nlohmann::json::parse(list->value, nullptr, false) : nlohmann::json();
                for (const auto& entry : entries.is_array() ? entries : nlohmann::json::array()) {
                    if (entry.is_object() && entry.contains("name") && entry["name"] == "NPC" && entry.contains("pos") && entry["pos"].is_array() &&
                        entry["pos"].size() == 3 && entry["pos"][2].is_number() && entry["pos"][2].get<float>() > 0.1f) {
                        out = true;
                    }
                }
                return out ? RE::BSVisit::BSVisitControl::kStop : RE::BSVisit::BSVisitControl::kContinue;
            });
            return out;
        }

        // Main thread: a_actor's height fix as its feet need it.
        void Check(RE::Actor* a_actor, bool a_scene)
        {
            const auto root = a_actor && a_actor->Is3DLoaded() ? a_actor->Get3D(false) : nullptr;
            const auto& biped = root ? a_actor->GetBiped2() : RE::BSTSmartPointer<RE::BipedAnim>();
            if (!root || !biped) {
                return;
            }
            std::vector<const void*> worn{ root };
            for (const auto& piece : biped->objects) {
                worn.push_back(piece.partClone.get());
            }
            auto& feet = g_feet[a_actor->GetFormID()];
            if (feet.worn != worn) {  // the look through its meshes only when they changed
                feet.worn = std::move(worn);
                feet.lifts = Lifts(root);
            }
            const auto now = std::chrono::steady_clock::now();
            const auto what = HeightFix::Decide(feet.lifts, feet.off, now - feet.asked >= kAgain, a_scene);
            if (what == HeightFix::Do::kNothing) {
                return;
            }
            if (!Papyrus::HasFunction(kScript, kSwitch)) {
                static bool told = false;
                if (!std::exchange(told, true)) {
                    logger::warn("JointFix: Mu Joint Fix has no {}.{} - a character with a bird race's feet can float", kScript, kSwitch);
                }
                return;
            }
            const bool on = what == HeightFix::Do::kOn;
            if (!Papyrus::CallStatic(kScript, kSwitch, {}, a_actor, kHeight, on)) {
                return;
            }
            feet.asked = now;
            if (feet.off == on) {
                feet.off = !on;
                logger::info("JointFix: {} [{:08X}] - Mu Joint Fix's height fix {}", a_actor->GetDisplayFullName(), a_actor->GetFormID(),
                    on ? "on again" : "off, its feet lift it by themselves");
            }
        }

        // The start and end of OStim / SexLab scenes.
        class SceneSink : public RE::BSTEventSink<SKSE::ModCallbackEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
            {
                if (a_event && !a_event->eventName.empty()) {
                    std::lock_guard lock(g_sceneLock);
                    g_scenes.Event(a_event->eventName.c_str(), a_event->strArg.empty() ? std::string() : a_event->strArg.c_str());
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void GameLoading()
    {
        std::lock_guard lock(g_sceneLock);
        g_scenes.Clear();
    }

    void Start()
    {
        if (!GetModuleHandleW(L"MuJointFix.dll")) {
            return;
        }
        static SceneSink sink;
        SKSE::GetModCallbackEventSource()->AddEventSink(&sink);
        logger::info("JointFix: Mu Joint Fix found - its height fix goes off while a character's feet lift it by themselves");
        std::thread([]() {
            auto waiting = std::make_shared<std::atomic<bool>>(false);
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                if (waiting->exchange(true)) {
                    continue;  // never more than one in the queue
                }
                SKSE::GetTaskInterface()->AddTask([waiting]() {
                    *waiting = false;
                    if (!Papyrus::GameReady()) {
                        return;
                    }
                    const Upkeep::Run run;
                    bool              scene = false;
                    {
                        std::lock_guard lock(g_sceneLock);
                        scene = g_scenes.Running();
                    }
                    Check(RE::PlayerCharacter::GetSingleton(), scene);
                    if (const auto lists = RE::ProcessLists::GetSingleton()) {
                        for (auto& handle : lists->highActorHandles) {
                            Check(handle.get().get(), scene);
                        }
                    }
                });
            }
        }).detach();
    }
}
