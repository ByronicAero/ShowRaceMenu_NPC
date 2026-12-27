// EmptyFace - NPCs without face sliders in their plugin (thousands, and the default characters of UBE's races) share one empty face in
// the game's own data. The game gives an NPC a face of its own before it changes a slider; RaceMenu does not and writes a loaded look into
// the shared one: all of them, and every UBE race picked in RaceMenu, got that NPC's face. Here an NPC gets its own face first, and the
// shared one is put back when something wrote into it.

#include "Internal.h"

namespace RealMenu
{
    using FaceData = RE::TESNPC::FaceData;

    std::atomic<FaceData*> g_emptyFace{ nullptr };  // the shared one. Set once at kDataLoaded

    // A face without any slider, as the game starts it.
    FaceData NoFace()
    {
        FaceData face;
        std::fill(std::begin(face.morphs), std::end(face.morphs), FLT_MAX);
        std::fill(std::begin(face.parts), std::end(face.parts), static_cast<std::uint32_t>(-1));
        return face;
    }

    // a_address is in SkyrimSE.exe's own data, not allocated.
    bool InGameData(const void* a_address)
    {
        const auto data = REL::Module::get().segment(REL::Segment::data);
        const auto at = reinterpret_cast<std::uintptr_t>(a_address);
        return at >= data.address() && at + sizeof(FaceData) <= data.address() + data.size();
    }

    // kDataLoaded, before any look is used: the face most NPCs point to.
    void FindEmptyFace()
    {
        const auto handler = RE::TESDataHandler::GetSingleton();
        if (!handler) {
            return;
        }
        std::map<FaceData*, int> shared;
        for (const auto npc : handler->GetFormArray<RE::TESNPC>()) {
            if (npc && npc->faceData && InGameData(npc->faceData)) {
                ++shared[npc->faceData];
            }
        }
        const auto most = std::ranges::max_element(shared, {}, [](const auto& a_s) { return a_s.second; });
        if (most == shared.end() || most->second < 2) {
            logger::warn("RealMenu: the face NPCs without face sliders share was not found - a UBE race can start with another NPC's face");
            return;
        }
        g_emptyFace = most->first;
        logger::info("RealMenu: {} NPCs without face sliders share one empty face - it is kept empty", most->second);
        KeepFaceEmpty("game start");
    }

    bool IsEmptyFace(const FaceData* a_face)
    {
        return a_face && a_face == g_emptyFace.load();
    }

    // Any thread: the shared face is empty again if something wrote into it.
    void KeepFaceEmpty(std::string_view a_when)
    {
        static const auto none = NoFace();
        const auto        face = g_emptyFace.load();
        if (!face || std::memcmp(face, &none, sizeof(none)) == 0) {
            return;
        }
        static std::atomic<int> logged{ 0 };
        if (logged++ < 5) {
            logger::info("RealMenu: a face was written into the one NPCs without face sliders share ({:.2f} {:.2f} {:.2f} {:.2f} ...) - emptied again ({})",
                face->morphs[0], face->morphs[1], face->morphs[2], face->morphs[3], a_when);
        }
        *face = none;
    }

    // Any thread, before a look's face sliders go on a_npc: it gets a face of its own if it has the shared one.
    void OwnFaceData(RE::TESNPC* a_npc)
    {
        if (!a_npc || !IsEmptyFace(a_npc->faceData)) {
            return;
        }
        if (const auto face = static_cast<FaceData*>(RE::malloc(sizeof(FaceData)))) {
            *face = NoFace();
            a_npc->faceData = face;
        }
    }
}
