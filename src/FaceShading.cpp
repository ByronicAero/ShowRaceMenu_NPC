// FaceShading.cpp - each time a head is built, RaceMenu puts its extra face sliders on it one by one, and queues a task after each
// one that copies the face mesh, works out its normals and sends it to the graphics card (SKSETaskApplyMorphNormals). Only the last
// one is ever seen. With a detailed head and many sliders the game stood still for half a second, on a picture where the new head
// had no makeup, brow colour or paints yet. Here the tasks of one face become a single one behind them, in the same frame.

#include "FaceShading.h"

#include "Skee.h"

#include <atomic>
#include <chrono>
#include <mutex>

namespace FaceShading
{
    namespace
    {
        // RaceMenu's task, as its Run reads it: the face and "copy the changed points into the mesh first".
        struct Task
        {
            const void* const* table;
            RE::NiAVObject*    face;
            bool               points;
        };
        static_assert(offsetof(Task, face) == 0x8 && offsetof(Task, points) == 0x10);
        using Run_t = void (*)(Task*);

        // Where the task's table of functions and its Run are, per RaceMenu build. 0.4.16 has no such task.
        struct Place
        {
            const char*    build;
            std::uintptr_t table;
            std::uintptr_t run;
            const char*    bytes;
        };
        constexpr Place kPlaces[] = {
            { "0.4.20", 0x1E7758, 0xBFED0, "40534883ec6080791000488d59087409488b0bff15" },
            { "UBE 2.0 (SE)", 0x181DE0, 0x6D5F0, "40534883ec6080791000488d59087409488b0bff15" },
            { "0.5.0", 0x6399C0, 0xD1740, "40534883ec6080791000488bd97409488b4908e8" },
        };

        // A face whose one task is queued.
        struct Waiting
        {
            RE::NiPointer<RE::NiAVObject> face;
            bool                          points = false;
            int                           asked = 0;
        };

        Run_t                g_run = nullptr;  // RaceMenu's own
        std::mutex           g_lock;
        std::vector<Waiting> g_waiting;

        // The one task: a_face's shading as RaceMenu does it. Behind all the tasks that were queued when the first one ran.
        void RunOnce(const RE::NiAVObject* a_face)
        {
            Waiting work;
            {
                const std::scoped_lock lock(g_lock);
                const auto             it = std::ranges::find_if(g_waiting, [&](const Waiting& a_w) { return a_w.face.get() == a_face; });
                if (it == g_waiting.end()) {
                    return;
                }
                work = std::move(*it);
                g_waiting.erase(it);
            }
            const auto start = std::chrono::steady_clock::now();
            Task       task{ nullptr, work.face.get(), work.points };
            g_run(&task);
            const float             ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
            static std::atomic<int> logged{ 0 };
            if (work.asked > 10 && logged.fetch_add(1) < 10) {
                logger::info("FaceShading: '{}' - RaceMenu asked {} times, done once in {:.1f} ms (first 10 logged)", work.face->name.c_str() ? work.face->name.c_str() : "?",
                    work.asked, ms);
            }
        }

        // Stands in for the task's Run.
        void Ask(Task* a_task)
        {
            const auto face = a_task->face;
            if (!face) {
                return g_run(a_task);
            }
            {
                const std::scoped_lock lock(g_lock);
                const auto             it = std::ranges::find_if(g_waiting, [&](const Waiting& a_w) { return a_w.face.get() == face; });
                if (it != g_waiting.end()) {
                    it->points = it->points || a_task->points;
                    ++it->asked;
                    return;
                }
                g_waiting.push_back({ RE::NiPointer<RE::NiAVObject>(face), a_task->points, 1 });
            }
            SKSE::GetTaskInterface()->AddTask([face]() { RunOnce(face); });  // g_waiting holds the face
        }
    }

    void Install()
    {
        const std::string_view build = Skee::Get().name;
        const auto             base = Skee::Base();
        const auto             place = std::ranges::find_if(kPlaces, [&](const Place& a_p) { return build == a_p.build; });
        if (!base || place == std::end(kPlaces)) {
            logger::info("FaceShading: not needed with RaceMenu {}", build);
            return;
        }
        const auto slot = base + place->table;
        if (!Skee::CodeIs(place->run, place->bytes) || *reinterpret_cast<const std::uintptr_t*>(slot) != base + place->run) {
            logger::info("FaceShading: skee64 code differs at +{:X} - left as it is (another mod may do it already)", place->run);
            return;
        }
        g_run = reinterpret_cast<Run_t>(base + place->run);
        REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(&Ask));
        logger::info("FaceShading: RaceMenu's face shading is done once per face (skee64+{:X})", place->run);
    }
}
