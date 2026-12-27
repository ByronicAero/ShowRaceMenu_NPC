// Addresses.h - places in the game's code the RealMenu files use. All are Skyrim 1.6.1170 RVAs; Addr::Game turns one into the
// address in the running game (AddrTable*.inl). The Tools scripts that make those tables read this file.
#pragma once

namespace RealMenu
{
    constexpr std::uintptr_t kPlayerGlobal = 0x31874F8;        // PlayerCharacter* singleton (Address Library 403521)
    constexpr std::uintptr_t kBuildNpcTints = 0x3C17B0;        // (TESNPC*, BSTArray<TintMask*>* out)
    constexpr std::uintptr_t kUpdatePlayerTints = 0x954AE0;    // re-renders the player's face tint
    // Her own tint texture, made like the NPC head build 42BD90 does (42C1E8-42C27B, static RE 2026-11-19).
    constexpr const char*    kUpdatePlayerTintsBytes = "4053" "4883EC50" "48C7442420FEFFFFFF";  // 954AE0 start
    constexpr std::uintptr_t kTintListOf = 0x72CB20;           // (tint list holder +0xB18) -> BSTArray<TintMask*>*
    constexpr std::uintptr_t kApplyMasks = 0x435110;           // ApplyMasksToRenderTarget(list, NiSourceTexture* target)
    constexpr const char*    kApplyMasksBytes = "4053" "55" "56" "57" "4154" "4155" "4156" "4157" "4881EC";  // 435110 start (0.4.153)
    constexpr std::uintptr_t kNewSourceTexture = 0xD2F140;     // (const BSFixedString* name) -> new NiSourceTexture
    constexpr std::uintptr_t kNewTintTarget = 0xE48190;        // (renderer, width, height) -> render texture data
    constexpr std::uintptr_t kTintRenderer = 0x32887C0;        // the renderer object 42C209 passes
    // The game's nif stream. Constructor = the only code writing its vtable (VTABLE_NiStream,
    // ID 237126 = 19ABD98); InsertObject appends to topObjects (+0x258) - both seen in the engine's stream clone D18080.
    // Load1 / Save3 are virtual (CommonLib RE::NiStream).
    constexpr std::uintptr_t kNiStreamCtor = 0xD1EF80;          // NiStream::NiStream(this)
    constexpr const char*    kNiStreamCtorBytes = "48894C2408574883EC40";
    constexpr std::uintptr_t kNiStreamInsert = 0xD1F3E0;        // NiStream::InsertObject(this, NiObject*)
    constexpr const char*    kNiStreamInsertBytes = "40574883EC3048C74424";
    constexpr std::uintptr_t kTintWidth = 0x328C024;           // u32 face tint width (42C203)
    constexpr std::uintptr_t kTintHeight = 0x328C028;          // u32 face tint height (42C1FC)
    constexpr std::size_t    kTexRenderData = 0x48;            // NiSourceTexture -> render texture data (42C215)
    constexpr int            kOwnSliderFiles = 16;             // ReserveMeshFiles / GiveRacesExpressions
    constexpr int            kSpareTris = 96;                  // ReserveMeshFiles / MakeExprTris
    constexpr int            kSpareMeshes = 32;                // ReserveMeshFiles / LoadThroughSpare
    constexpr std::int32_t   kSkinToneType = 6;                // tint type Skin Tone (RaceMenu.psc LoadDefaultTypes slot 0)
    // Head build 3BCAB0 loads the baked FaceGen head here (npc, out, ?) -> false = not loaded (runtime head)
    constexpr std::uintptr_t kLoadBakedHead = 0x3BBE00;
    constexpr const char*    kLoadBakedHeadBytes = "488BC4" "4C894018" "48894808" "55" "56" "57" "4154";  // 3BBE00 start
    // The head build itself (TESNPC*, out, ?) - an NPC back to her own head gets her baked head there
    constexpr std::uintptr_t kHeadBuild = 0x3BCAB0;
    constexpr const char*    kHeadBuildBytes = "4056" "57" "4156" "4883EC40" "48C7442430FEFFFFFF";  // 3BCAB0 start
    constexpr std::uintptr_t kRendererLock = 0xE44550;          // renderer lock (this + 0x27F0 -> EnterCriticalSection)
    constexpr std::uintptr_t kRendererUnlock = 0xE44570;        // renderer unlock (this + 0x27F0 -> LeaveCriticalSection)
    constexpr const char*    kRendererLockBytes = "4881C1F0270000" "48FF25";  // add rcx, 0x27F0; jmp [rip+..] (both)
    // The game's setter of an NPC's race-overlay head part list (TESNPC::SetRace 3B7300 calls it; count 0 =
    // the NPC's list erased). GetNumBaseOverlays (3C1CD0, ID 24792) reads that list in the head build.
    constexpr std::uintptr_t kSetBaseOverlays = 0x3C1D50;
    constexpr const char*    kSetBaseOverlaysBytes = "4885C90F849D020000488BC448894808";
    // skee64 addresses (tint export, face paint install, mapped presets, SaveJsonPreset, overlays, ReadMorphs,
    // the player-read patches) are in Skee.cpp, one set per RaceMenu build (0.4.20 AE / 0.4.16 SE).
    constexpr std::size_t    kShadowSize = 0xC00;              // > every player-only offset the menu uses (0xBE5)
    constexpr std::uintptr_t kApplyJump = 0x959CD1;            // LoadSliders' last loop: `ja` past one slider's apply
    constexpr const char*    kApplyJumpBytes = "0f8720010000";  // ja 0x959DF7
    constexpr std::uintptr_t kFaceDetailsCall = 0x9527B0;      // ChangeFaceDetails handler (952760): call 955B80
    constexpr std::uintptr_t kSetFaceDetails = 0x955B80;       // (menu, value, sliderId): new face texture set
    constexpr std::uintptr_t kPartRaceCall = 0x9566EC;         // LoadSliders' head part list loop: call 389960
    constexpr std::uintptr_t kPartValidRace = 0x389960;        // (BGSHeadPart*, TESRace*): validRaces has the race
    constexpr std::uintptr_t kWeightNeckCall = 0x9525B6;       // ChangeWeight handler (9524D0): call 432D50
    constexpr std::uintptr_t kNeckMorph = 0x432D50;            // (faceNode, 3, 0, delta): neck morph on the face
    constexpr std::uintptr_t kPartApplyCall = 0x95299B;        // ChangeHeadPart handler (952910): call 954EA0
    constexpr std::uintptr_t kPartApply = 0x954EA0;            // (menu, listIndex, slider, &oldPart, &newPart)
    constexpr std::uintptr_t kFaceMorphCall1 = 0x955384;       // face slider apply (955250): call 42B610
    constexpr std::uintptr_t kFaceMorphCall2 = 0x9553F7;
    constexpr std::uintptr_t kPresetMorphCall1 = 0x955605;     // Eye Shape / Nose Type / Mouth Shape apply
    constexpr std::uintptr_t kPresetMorphCall2 = 0x955669;     // (ChangePreset 9529F0 -> 9554A0): old off, new on
    constexpr std::uintptr_t kFaceMorph = 0x42B610;            // (manager, faceNode, npc, morph names, delta)
    constexpr std::uintptr_t kFaceNodeUpdate = 0x432550;       // (BSFaceGenNiNode*, bool force): base morphs -> mesh
    constexpr std::uintptr_t kEditTintCalls[] = { 0x952F3E, 0x952FC3, 0x953030 };  // colour handlers: call 954AE0
    constexpr std::uintptr_t kLoadSkinCalls[] = { 0x959E69, 0x952F25 };  // LoadSliders / Skin Tone slider: call 3B8D80
    constexpr std::uintptr_t kSetSkinFromTint = 0x3B8D80;      // TESNPC::SetSkinFromTint (ID 24710)
    constexpr std::uintptr_t kPaintSkinCalls[] = { 0x959E7C, 0x952F36 };  // the same: 436000(*player, &colour)
    constexpr std::uintptr_t kPaintSkin = 0x436000;            // (actor, NiColorA*): body colour onto her 3D
    constexpr std::uintptr_t kFaceShaderSetup1 = 0x14AD280;    // (shader property, geometry): what 954C90 calls after
    constexpr std::uintptr_t kFaceShaderSetup2 = 0x14AD420;    //   reloading a face texture set
}
