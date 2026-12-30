#pragma once

// Skee - 0.5.109 (SE port, user 2026-12-16): the skee64.dll (RaceMenu) addresses the plugin uses, one set per RaceMenu
// build: 0.4.20 (AE), 0.4.16 (SE 1.5.97) and UBE 2.0's own SE build (0.5.110). The set is picked once by the bytes of skee's SaveJsonPreset; with neither
// found the 0.4.20 set is returned (every user still checks its bytes, so its feature switches itself off).
// RVAs: re-notes "skee player reads", Tools\se1597\skee0416.txt, Docs\se-1597-structure.md 2b / 2c.
// RaceMenu 0.5.0 beta (version independent, ships skee64.pdb): a 5th set,
// Docs\ae-1704-structure.md "RaceMenu 0.5.0 skee map".

namespace Skee
{
    // One code patch: a race read (disp32 at dispOffset gets the actor's race offset) or a fixed replacement.
    struct Patch
    {
        std::uint32_t rva;
        const char*   bytes;       // original
        std::uint8_t  dispOffset;  // race read: where its disp32 is (0 = fixed replacement below)
        const char*   with;        // fixed replacement, same size
    };

    // Every address of one skee64 build (RVAs in skee64.dll; 0 = not in this build).
    struct Set
    {
        const char*            name;
        std::span<const Patch> patches;
        std::uintptr_t         exportTintRun;  // SKSETaskExportTintMask::Run(task)
        const char*            exportTintBytes;
        std::uintptr_t         installFaceOverlay;  // InstallFaceOverlayHook(refr, bool uninstall)
        const char*            installFaceOverlayBytes;
        std::uintptr_t         saveJson;  // SaveJsonPreset: 0.4.20 (this, path, Actor*) -> true on error; 0.4.16 (this, path), *thePlayer
        const char*            saveJsonBytes;
        bool                   saveHasActor;
        std::uintptr_t         saveThis;       // its this: 0.4.20 PresetInterface, 0.4.16 FaceMorphInterface
        std::uintptr_t         presetRef;      // code that names the mapped preset map (checked before reading it)
        const char*            presetRefBytes;
        std::uintptr_t         presetListHead;  // the mapped preset map's list head (node +0x10 TESNPC*, +0x18 PresetData*)
        std::uintptr_t         presetLock;      // its SimpleLock (0: none, 0.4.16)
        std::uintptr_t         lockFn;          // SimpleLock::Lock
        const char*            lockFnBytes;
        std::uintptr_t         addOverlays;  // Papyrus NiOverride.AddOverlays(StaticFunctionTag*, refr)
        const char*            addOverlaysBytes;
        std::uintptr_t         hasOverlays;  // OverlayInterface::HasOverlays(this, refr)
        const char*            hasOverlaysBytes;
        std::uintptr_t         overlayInterface;
        std::uintptr_t         readMorphs;  // FaceMorphInterface::ReadMorphs(this, 3 std::string by value)
        const char*            readMorphsBytes;
        std::uintptr_t         thePlayer;  // g_thePlayer (pointer to the player slot)
        // Skee builds whose Overlay / Override interfaces are version 1 (0.4.16, UBE): the paint clear on a race
        // change calls their own functions (0: use the version 2 interfaces, 0.4.20).
        std::uintptr_t         revertOverlays;      // OverlayInterface::RevertOverlays(this = overlayInterface, refr, resetDiffuse), immediate
        std::uintptr_t         revertHeadOverlays;  // OverlayInterface::RevertHeadOverlays(this, refr, resetDiffuse), immediate
        const char*            revertBytes;         // first bytes of both (same shape)
        const char*            revertHeadBytes;
        std::uintptr_t         removeNodeOverrides;  // OverrideInterface::RemoveAllReferenceNodeOverrides(this = overrideObject, key)
        const char*            removeNodeOverridesBytes;
        std::uintptr_t         overrideObject;
        bool                   overridesByHandle;  // key = object handle (0.4.16) / form ID (UBE)
        // RaceMenu 0.5.0 guards the mapped preset map with a std::mutex (presetLock = the mutex, lockFn = skee's
        // _Mtx_lock, this = its _Mtx_unlock); 0 = SimpleLock (0.4.20) or no lock.
        std::uintptr_t         unlockFn = 0;
        const char*            unlockFnBytes = nullptr;
        // CDXEditableMesh::BuildAdjacency(this): the Sculpt tab's vertex -> faces list (0: not hooked - 0.4.16 inlines it,
        // UBE not checked). Bytes cover its vertex count +0x20, map +0xB0 and index count +0x38 reads.
        std::uintptr_t         buildAdjacency = 0;
        const char*            buildAdjacencyBytes = nullptr;
        // The same loop inlined into the Sculpt tab's mesh setup (0.5.0 CreateMorphEditor, 0.4.16 Create): its first byte
        // (start bytes checked), the first instruction after it (the bytes just before it checked), and the start's own
        // instructions that put the mesh in rcx (kept, then our call and a jump to the end).
        std::uintptr_t         adjacencyLoop = 0;
        const char*            adjacencyLoopBytes = nullptr;
        std::uintptr_t         adjacencyLoopEnd = 0;
        const char*            adjacencyLoopEndBytes = nullptr;
        const char*            adjacencyLoopMesh = nullptr;
    };

    // The set of the loaded skee64.dll (picked once).
    const Set& Get();

    // Where a skee64 build keeps how many paint slots there are, and its step that builds an actor's paint shapes (RaceMenuOverlayOptions.cpp).
    struct SlotSet
    {
        std::array<std::uintptr_t, 4> numbers{};  // g_numBodyOverlays, Hand, Feet, Face
        std::uintptr_t                build = 0;
        const char*                   buildBytes = nullptr;
        bool                          buildIsTask = false;   // SKSETaskUpdateOverlays::Run(task); else OverlayInterface::AddOverlays(this, refr)
        bool                          listByHandle = false;  // AddOverlays: its list has object handles (0.4.16), else form IDs (UBE)
    };

    // The one for the loaded skee64.dll (all 0: not known).
    const SlotSet& Slots();

    // skee64.dll's base (0: not loaded).
    std::uintptr_t Base();

    // The bytes at skee64 + a_rva are a_hex (false if skee is not loaded or a_rva is 0).
    bool CodeIs(std::uintptr_t a_rva, const char* a_hex);

    // Hooks skee's Sculpt tab mesh setup with a faster equivalent (same result).
    void InstallSculptSpeedup();

    // RaceMenu puts a saved sculpt only on the vertices a head part really has.
    void InstallSculptGuard();
}
