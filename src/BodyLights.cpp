// BodyLights.cpp - the Weight slider builds the body and everything worn anew at each step. The game connects new meshes to the
// lights around them only when it goes through its queue, so they were drawn without a torch's or lamp's light until then: the body
// flashed grey while the face, which stays, kept its light. Here the new meshes are connected to the lights the old ones had.
// The same for the body the player's own RaceMenu builds as it opens (Opens / Opened).
// The game's own function is used; it takes a mesh that is connected already, so its queue may do the same later.

#include "BodyLights.h"

#include "Addr.h"

#include <chrono>
#include <thread>

namespace BodyLights
{
    namespace
    {
        constexpr std::uintptr_t kAttachGeometry = 0x1509760;  // BSLight::AttachGeometry(BSLight*, BSGeometry*)
        constexpr std::uintptr_t kIsInRange = 0x1509A70;       // BSLight::IsInRange(BSLight*, NiBound*, NiLight*, float)

        constexpr std::uintptr_t kSceneSlot = 0x2033060;       // the world's ShadowSceneNode* (CommonLib's ID for it is another object)
        constexpr std::uintptr_t kSceneRead = 0x6E3F51;        // Update3DModel: mov rdi, [kSceneSlot]

        using Clock = std::chrono::steady_clock;

        std::vector<RE::BSLight*> g_lights;  // lights on the body before the step. Only compared, never read before Alive() finds them
        RE::FormID                g_of = 0;  // whose
        Clock::time_point         g_until;   // new meshes are looked for until then
        bool                      g_running = false;
        std::vector<const RE::BSLight*> g_sceneBefore;  // all lights of the scene as RaceMenu opened (compared only)
        int                       g_newLogged = 0;  // log lines of this opening
        Clock::time_point         g_newUntil;    // until then a light that is not one of them counts as noted

        // The game build is the known one and nothing has changed the two functions.
        bool Usable()
        {
            static const bool usable = []() {
                if (!Addr::Mapped(kAttachGeometry) || !Addr::Mapped(kIsInRange) || !Addr::Mapped(kSceneSlot) || !Addr::Mapped(kSceneRead)) {
                    return false;
                }
                constexpr std::uint8_t attach[]{ 0x40, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x30 };
                constexpr std::uint8_t range[]{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30 };
                // As the game has it, or another plugin's hook at its start (jmp): calling it goes through that hook, as the game's calls do
                const auto fine = [](std::uintptr_t a_at, const std::uint8_t* a_bytes, std::size_t a_size, const char* a_name) {
                    const auto code = reinterpret_cast<const std::uint8_t*>(Addr::Game(a_at));
                    if (std::memcmp(code, a_bytes, a_size) == 0) {
                        return true;
                    }
                    const bool hooked = code[0] == 0xE9 || (code[0] == 0xFF && code[1] == 0x25);
                    logger::info("BodyLights: {} starts with {:02X} {:02X} {:02X} {:02X} - {}", a_name, code[0], code[1], code[2], code[3],
                        hooked ? "hooked by another plugin, used through it" : "not known");
                    return hooked;
                };
                const bool attachFine = fine(kAttachGeometry, attach, sizeof(attach), "AttachGeometry");
                const bool rangeFine = fine(kIsInRange, range, sizeof(range), "IsInRange");
                // The game reads its scene from the place we do
                const auto   read = reinterpret_cast<const std::uint8_t*>(Addr::Game(kSceneRead));
                std::int32_t disp = 0;
                std::memcpy(&disp, read + 3, sizeof(disp));
                const bool sceneFine = read[0] == 0x48 && read[1] == 0x8B && read[2] == 0x3D && reinterpret_cast<std::uintptr_t>(read) + 7 + disp == Addr::Game(kSceneSlot);
                if (!sceneFine) {
                    logger::info("BodyLights: the game's scene is not read where expected");
                }
                const bool same = attachFine && rangeFine && sceneFine;
                if (same) {
                    logger::info("BodyLights: a body built anew by the Weight slider keeps its lights");
                } else {
                    logger::warn("BodyLights: the game's light functions are not as expected (another mod changes them?) - the body can flash grey while Weight is moved");
                }
                return same;
            }();
            return usable;
        }

        // The world's scene, only if it really is one (null: not used).
        RE::ShadowSceneNode* Scene()
        {
            const auto& module = REL::Module::get();
            const auto  scene = *reinterpret_cast<RE::ShadowSceneNode**>(Addr::Game(kSceneSlot));
            if (!scene) {
                return nullptr;
            }
            static RE::ShadowSceneNode* known = nullptr;  // looked at once
            if (scene == known) {
                return scene;
            }
            const auto vtable = *reinterpret_cast<const std::uintptr_t*>(scene);
            const auto data = module.segment(REL::Segment::rdata);
            const bool inGame = vtable >= data.address() && vtable < data.address() + data.size();
            const auto rtti = inGame ? scene->GetRTTI() : nullptr;
            if (!rtti || !rtti->name || std::strcmp(rtti->name, "ShadowSceneNode") != 0) {
                static bool logged = false;
                if (!std::exchange(logged, true)) {
                    logger::warn("BodyLights: the game's scene was not found - the body can flash grey while Weight is moved");
                }
                return nullptr;
            }
            known = scene;
            return scene;
        }

        // a_fn(mesh, its light list) for each mesh of a_npc that can be lit.
        void EachMesh(RE::Actor* a_npc, const std::function<void(RE::BSGeometry*, RE::BSShaderPropertyLightData*)>& a_fn)
        {
            const auto root = a_npc ? a_npc->Get3D(false) : nullptr;
            if (!root) {
                return;
            }
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
                const auto effect = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                const auto shader = effect ? netimmerse_cast<RE::BSLightingShaderProperty*>(effect) : nullptr;
                if (shader && shader->lightData) {
                    a_fn(a_geo, shader->lightData);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }

        // The noted lights that are still in the scene.
        std::vector<RE::BSLight*> Alive()
        {
            std::vector<RE::BSLight*> out;
            const auto                scene = Scene();
            if (!scene) {
                return out;
            }
            const auto& data = scene->GetRuntimeData();
            const bool  alsoNew = Clock::now() < g_newUntil;
            for (const auto* lights : { &data.activeLights, &data.unk148 }) {  // point lights, shadow lights
                const bool takeNew = alsoNew && lights == &data.activeLights;
                for (const auto& light : *lights) {
                    if (light && light->light && (std::ranges::find(g_lights, light.get()) != g_lights.end() ||
                                                     (takeNew && std::ranges::find(g_sceneBefore, light.get()) == g_sceneBefore.end()))) {
                        out.push_back(light.get());
                    }
                }
            }
            return out;
        }

        // Connects each mesh of a_npc to those of a_lights it lacks. Returns how many meshes got one.
        int Attach(RE::Actor* a_npc, const std::vector<RE::BSLight*>& a_lights)
        {
            using Attach_t = void (*)(RE::BSLight*, RE::BSGeometry*);
            const auto attach = reinterpret_cast<Attach_t>(Addr::Game(kAttachGeometry));
            int        meshes = 0;
            EachMesh(a_npc, [&](RE::BSGeometry* a_geo, RE::BSShaderPropertyLightData* a_data) {
                bool any = false;
                for (auto light : a_lights) {
                    if (std::ranges::find(a_data->lights, light) != a_data->lights.end()) {
                        continue;
                    }
                    attach(light, a_geo);
                    any = true;
                }
                meshes += any ? 1 : 0;
            });
            return meshes;
        }

        // Connects each mesh of a_npc to the noted lights it lacks. Returns how many meshes got one.
        int Connect(RE::Actor* a_npc)
        {
            auto       lights = Alive();
            const auto root = a_npc->Get3D(false);
            if (lights.empty() || !root) {
                return 0;
            }
            using InRange_t = bool (*)(RE::BSLight*, const RE::NiBound*, RE::NiLight*, float);
            const auto inRange = reinterpret_cast<InRange_t>(Addr::Game(kIsInRange));
            // By the whole actor: a new mesh has no place in the world yet
            std::erase_if(lights, [&](RE::BSLight* a_light) { return root->worldBound.radius > 0.0f && !inRange(a_light, &root->worldBound, a_light->light.get(), 1.0f); });
            return Attach(a_npc, lights);
        }

        // The next frames: gear comes back a little later than the body.
        void Follow(RE::ActorHandle a_npc)
        {
            std::thread([a_npc]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(8));
                SKSE::GetTaskInterface()->AddTask([a_npc]() {
                    const auto npc = a_npc.get();
                    if (!npc || npc->GetFormID() != g_of || !npc->Is3DLoaded() || Clock::now() > g_until) {
                        g_running = false;
                        return;
                    }
                    const int meshes = Connect(npc.get());
                    if (meshes && Clock::now() < g_newUntil && g_newLogged < 6) {
                        ++g_newLogged;
                        logger::info("BodyLights: {} - {} mesh(es) connected to a light after RaceMenu opened ({} on it before, {} now)", npc->GetDisplayFullName(),
                            meshes, g_lights.size(), Alive().size());
                    }
                    Follow(a_npc);
                });
            }).detach();
        }
    }

    void Before(RE::Actor* a_npc)
    {
        if (!a_npc || !Usable()) {
            return;
        }
        if (g_of != a_npc->GetFormID()) {
            g_of = a_npc->GetFormID();
            g_lights.clear();
        }
        std::vector<RE::BSLight*> now;
        EachMesh(a_npc, [&](RE::BSGeometry*, RE::BSShaderPropertyLightData* a_data) {
            for (auto light : a_data->lights) {
                if (light && std::ranges::find(now, light) == now.end()) {
                    now.push_back(light);
                }
            }
        });
        if (!now.empty()) {
            g_lights = std::move(now);
        }
    }

    void Opens(RE::Actor* a_player)
    {
        g_newUntil = {};
        const auto scene = a_player && Usable() ? Scene() : nullptr;
        if (!scene) {
            return;
        }
        g_lights.clear();
        Before(a_player);
        g_sceneBefore.clear();
        for (const auto& light : scene->GetRuntimeData().activeLights) {
            g_sceneBefore.push_back(light.get());
        }
        g_newLogged = 0;
        g_newUntil = Clock::now() + std::chrono::seconds(4);
    }

    void Opened(RE::Actor* a_player)
    {
        if (!a_player || !Usable() || Clock::now() >= g_newUntil) {
            return;
        }
        const int meshes = Connect(a_player);
        logger::info("BodyLights: {} - RaceMenu opened: {} new mesh(es) connected to {} light(s) at once", a_player->GetDisplayFullName(), meshes, Alive().size());
        g_until = g_newUntil;
        if (!std::exchange(g_running, true)) {
            Follow(a_player->GetHandle());
        }
    }

    int Shine(RE::Actor* a_npc, const RE::NiLight* a_light)
    {
        const auto scene = a_npc && a_light && a_npc->Is3DLoaded() && Usable() ? Scene() : nullptr;
        if (!scene) {
            return 0;
        }
        std::vector<RE::BSLight*> found;
        const auto&               data = scene->GetRuntimeData();
        for (const auto* lights : { &data.activeLights, &data.unk148 }) {
            for (const auto& light : *lights) {
                if (light && light->light.get() == a_light) {
                    found.push_back(light.get());
                }
            }
        }
        return found.empty() ? 0 : Attach(a_npc, found);
    }

    void After(RE::Actor* a_npc)
    {
        if (!a_npc || !Usable() || g_lights.empty()) {
            return;
        }
        const int meshes = Connect(a_npc);
        static int logged = 0;
        if (logged < 3) {
            ++logged;
            logger::info("BodyLights: {} - Weight step: {} new mesh(es) connected to {} light(s) at once", a_npc->GetDisplayFullName(), meshes, Alive().size());
        }
        g_until = (std::max)(g_until, Clock::now() + std::chrono::milliseconds(600));
        if (!std::exchange(g_running, true)) {
            Follow(a_npc->GetHandle());
        }
    }
}
