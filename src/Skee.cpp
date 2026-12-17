// Skee - 0.5.109 (SE port, user 2026-12-16): skee64.dll addresses per RaceMenu build. 0.4.20 values = the ones
// RealMenu.cpp / SkinTrace.cpp used before (REA of the installed 0.4.20 dll); 0.4.16 values = REA of the RaceMenu SE
// 0.4.16 dll (Tools\se1597\skee0416.txt, sha 255c0db0...). Differences in 0.4.16: SaveJsonPreset has no actor (saves
// *g_thePlayer), the mapped preset map is its own global with no lock, the SaveJsonPreset patch replaces the tint loop's
// first compare with a jump past the loop, no Parts panel race read.
// 0.5.110 (user 2026-12-16: SE loads UBE 2.0's own skee64.dll - FileVersion 4.0.0.0, 2022, md5 f44b9a36...; some sliders
// don't read on UBE): a third set for it (REA, Tools\se1597\skee0416.txt 'UBE'). Same shape as 0.4.16 (player-only save,
// own preset map, no lock), other RVAs. RaceMenu 0.4.16 Memory Leak Hotfix only redirects one vtable entry - no checked bytes.
// 0.5.113 (user 2026-12-16: a GOG version; no GOG game here): RaceMenu 0.4.20's GOG build (Tools\RaceMenu Anniversary
// Edition v0-4-20-0 GOG...7z, skee64 sha d53c48e5...) = the Steam 0.4.20 code shifted (+0x2B0 mostly, sigmatch + byte
// search, Tools\se1597\skee0416.txt 'GOG'): same patches / offsets, same interfaces (version 2), globals at the same RVAs
// except g_thePlayer.
// 0.5.119 (user 2026-12-17: remove the GOG version for now - untestable here): the GOG set is gone; its values stay in
// Docs\history.md (450) and Tools\se1597\skee0416.txt 'GOG'. A GOG skee64 now gets the "not a known build" warning.
// 0.5.127 (user 2026-12-17: warn users): with RaceMenu 0.5.0 a warning in Plugin Status - its paints and Export Head do not work.
// 0.5.114 (1.7.104 port step 1): RaceMenu 0.5.0 beta skee64 (8.2 MB, CommonLibSSE-NG build, version independent - the
// same dll for AE 1.6 and 1.7; skee64.pdb ships with it; Docs\ae-1704-structure.md "RaceMenu 0.5.0 skee map"). It gets
// the player from CommonLib's PlayerCharacter::GetSingleton (a static holding the game's player global address - our
// player redirect scan covers it, like FLICK) and the race from Actor::GetRace -> no race patches; only the two
// "actor == player" tint branches (SaveJsonPreset, ApplyPresetData) as before. Its preset map lock is a std::mutex.

#include "Skee.h"

#include <Windows.h>

namespace Skee
{
    namespace
    {
        // skee64 0.4.20 code that reads PlayerCharacter-only data off its g_thePlayer (scan of skee64.dll, re-notes
        // "skee player reads"). Race reads (+0xB40) get the NPC's race offset; SaveJsonPreset's / ApplyPresetData's
        // player tint branches become jumps past them (0.4.49).
        constexpr Patch kPatches0420[] = {
            { 0x08DA49, "488b81400b0000", 3, nullptr },       // mov rax, [rcx+0xB40]
            { 0x08DBBE, "488bb9400b0000", 3, nullptr },       // mov rdi, [rcx+0xB40]
            { 0x08E91C, "4d8b8424400b0000", 4, nullptr },     // mov r8, [r12+0xB40] (GetSex hook: head part set)
            { 0x0BE0A9, "488b93400b0000", 3, nullptr },       // mov rdx, [rbx+0xB40] (FaceMorphInterface::LoadSliders)
            { 0x120734, "4d8b80400b0000", 3, nullptr },       // mov r8, [r8+0xB40] (Parts panel)
            { 0x121EFF, "4d8b80400b0000", 3, nullptr },       // mov r8, [r8+0xB40] (slider part data)
            { 0x0774B5, "0f85d4000000", 0, "e9d500000090" },  // jne -> jmp past the player tint branch
            { 0x076847, "756e", 0, "eb6e" },                  // ApplyPresetData: jne -> jmp past player->tintMasks writes
        };

        // skee64 0.4.16 (SE): the same reads at +0xB38 (SE PlayerCharacter), no Parts panel; SaveJsonPreset has no
        // actor test - its tint loop's first compare (cmp [r12+0xB20], esi) becomes jmp 62329 (past the loop).
        constexpr Patch kPatches0416[] = {
            { 0x03BC11, "488b81380b0000", 3, nullptr },               // mov rax, [rcx+0xB38]
            { 0x03BD64, "488b91380b0000", 3, nullptr },               // mov rdx, [rcx+0xB38]
            { 0x03C945, "4d8b87380b0000", 3, nullptr },               // mov r8, [r15+0xB38] (GetSex hook: head part set)
            { 0x06013F, "488b93380b0000", 3, nullptr },               // mov rdx, [rbx+0xB38] (FaceMorphInterface::LoadSliders)
            { 0x0C627E, "4d8b86380b0000", 3, nullptr },               // mov r8, [r14+0xB38] (slider part data)
            { 0x0621A6, "4139b424200b0000", 0, "e97e010000909090" },  // SaveJsonPreset: jmp 62329 past the player tint loop
            { 0x05B773, "7566", 0, "eb66" },                          // ApplyPresetData: jne -> jmp past player->tintMasks writes
        };

        // skee64 UBE 2.0 (SE): the same five race reads + the two tint branches (save: jmp 65048 past its tint loop).
        constexpr Patch kPatchesUBE[] = {
            { 0x03E711, "488b81380b0000", 3, nullptr },               // mov rax, [rcx+0xB38]
            { 0x03E867, "488bb9380b0000", 3, nullptr },               // mov rdi, [rcx+0xB38]
            { 0x03F40A, "4d8b87380b0000", 3, nullptr },               // mov r8, [r15+0xB38] (GetSex hook: head part set)
            { 0x0632EF, "488b93380b0000", 3, nullptr },               // mov rdx, [rbx+0xB38] (FaceMorphInterface::LoadSliders)
            { 0x0C995E, "4d8b86380b0000", 3, nullptr },               // mov r8, [r14+0xB38] (slider part data)
            { 0x064ED0, "4183bf200b000000", 0, "e973010000909090" },  // SaveJsonPreset: jmp 65048 past the player tint loop
            { 0x05E6A7, "756b", 0, "eb6b" },                          // ApplyPresetData: jne -> jmp past player->tintMasks writes
        };

        // skee64 0.5.0: no race reads (Actor::GetRace on the redirected player); the two tint branches, jne -> jmp.
        constexpr Patch kPatches050[] = {
            { 0x271BFE, "0f85b1000000", 0, "e9b200000090" },  // SaveJsonPreset: actor == player -> jmp 271CB5 past its tint loop
            { 0x270BA8, "0f856b010000", 0, "e96c01000090" },  // ApplyPresetData: jne -> jmp 270D19 past player tintMasks writes
        };

        constexpr Set k0420{
            "0.4.20",
            kPatches0420,
            0xC6F30, "48895c2410574883ec50",
            0x8CE80, "4885c90f8494040000488bc4488958104889701848897820",
            0x77130, "48895c24085556574154415541564157", true, 0x238470,
            0xF0224, "488d0d45821400e8405cf8ff",
            0x238470 + 0x18, 0x238470 + 8,
            0x149FE0, "48895c2418564883ec20",
            0xF2A10, "4885d20f84c100000048895c2408574883ec30488bfa",
            0xD6930, "4889742410574883ec20488b0587161800488bfa488bf148",
            0x238950,
            0xB9120, "40555356574154415541564157488dac2468faffff4881ec",
            0x257FC8,
            0, 0, nullptr, nullptr, 0, nullptr, 0, false,  // interfaces version 2 (RaceSwitch)
        };

        constexpr Set k0416{
            "0.4.16",
            kPatches0416,
            0x74E60, "48895c2410574883ec50",
            0x3B020, "4885c90f843804000048895c2410488974241848897c2420",
            0x61780, "488bc448895808488970184889782055", false, 0x1CAB10,
            0x5ADB9, "488d0d70fe1600e8ab100100",  // AssignMappedPreset 5AD90: lea rcx, map 1CAC30; call
            0x1CAC30 + 8, 0,
            0xED8C0, "48895c2418564883ec20",
            0x99760, "4885d2740c488d0d24f41100",  // native -> OverlayInterface::AddOverlays 82590
            0x81D30, "4889742410574883ec20488b0557931400488bfa488bf148",
            0x1B8B90,
            0x5C270, "40555356574154415541564157488dac2428fbffff4881ec",
            0x1CB098,
            // 0.5.111: Overlay v1 vtable 172780 slots 8 / 11 (strings Body / Hands / Feet / Face [Ovl%d] vs Face only);
            // NiOverride.RemoveAllReferenceNodeOverrides -> 86170(1CAE20, handle of the refr, VM type 0x3D)
            0x812E0, 0x81B00, "4885d20f846c07000048895c24084889", "4885d20f841702000048895c24084889",
            0x86170, "48895c240848896c2418488974242048", 0x1CAE20, true,
        };

        constexpr Set kUBE{
            "UBE 2.0 (SE)",
            kPatchesUBE,
            0x78980, "48895c2410574883ec50",
            0x3DB00, "4885c90f845804000048895c2410488974241848897c2420",
            0x64870, "48895c2408488974241848897c242055", false, 0x1DC420,
            0x5DD59, "488d0de0e71700e8cb0b0100",  // AssignMappedPreset 5DD30: lea rcx, map 1DC540; call
            0x1DC540 + 8, 0,
            0, nullptr,
            0x9B430, "4885d2740c488d0dc4be1200",  // native -> OverlayInterface::AddOverlays 86190
            0x85960, "488b05317015004c8bc9483b100f8491000000440fb64214",
            0x1C7300,
            0x5F060, "40555356574154415541564157488dac2418fbffff4881ec",
            0x1DC998,
            // 0.5.111: Overlay v1 vtable 1800B8 slots 8 / 11; RemoveAllReferenceNodeOverrides -> 89490(1DC730, form ID)
            0x84F10, 0x85730, "4885d20f846c07000048895c24084889", "4885d20f841702000048895c24084889",
            0x89490, "48895c240848896c2418895424105657", 0x1DC730, false,
        };

        // RaceMenu 0.5.0 beta (skee64.pdb names): ExportTintMask task +8 / +0x10 as before; InstallFaceOverlayHook (no pdb
        // name, callers UpdateHeadState_*_Hooked) 2B8AE0; PresetInterface g_presetInterface 741B10: std::mutex +8, unordered_map
        // <TESNPC*, shared_ptr<PresetData>> +0x58 (list head +0x60, nodes +0x10 / +0x18 as before); PresetData layout as 0.4.20.
        constexpr Set k050{
            "0.5.0",
            kPatches050,
            0x15DEC0, "48895c24104889742418",
            0x2B8AE0, "4885c90f84ce040000555356574154415541564157488d6c",
            0x2717C0, "488bc448895808555657415441554156", true, 0x741B10,
            0x26FA43, "488d0d1e214d00e821e00000",  // GetMappedPreset: lea rcx, map 741B68; call find
            0x741B10 + 0x60, 0x741B10 + 8,
            0x4D9600, "48895c2410574883ec20488bd9ff1525",  // _Mtx_lock
            0x1D9F30, "4885d2740f4533c0488d0d91845600e9bc48fbffc3cc",
            0x18E500, "48896c2418564883ec20488bea488bf1e86b012000483be8",
            0x7423D0,
            0xC89D0, "40555356574154415541564157488dac24c8feffff4881ec",
            0x778E70,  // CommonLib PlayerCharacter::GetSingleton's static (set on first use)
            0, 0, nullptr, nullptr, 0, nullptr, 0, false,  // interfaces version 2 (RaceSwitch)
            0x4D9740, "4883ec2883694c017511c74148ffffff",  // _Mtx_unlock
        };
    }

    // skee64.dll's base.
    std::uintptr_t Base()
    {
        return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
    }

    // Byte check at skee64 + a_rva.
    bool CodeIs(std::uintptr_t a_rva, const char* a_hex)
    {
        const auto base = Base();
        if (!base || !a_rva || !a_hex) {
            return false;
        }
        const auto* at = reinterpret_cast<const std::uint8_t*>(base + a_rva);
        for (std::size_t i = 0; a_hex[i] && a_hex[i + 1]; i += 2) {
            if (at[i / 2] != static_cast<std::uint8_t>(std::stoul(std::string(a_hex + i, 2), nullptr, 16))) {
                return false;
            }
        }
        return true;
    }

    // The set whose SaveJsonPreset bytes match the loaded dll (once).
    const Set& Get()
    {
        static const Set* set = []() {
            if (!Base()) {
                return &k0420;
            }
            for (const auto* s : { &k0420, &k0416, &kUBE, &k050 }) {
                if (CodeIs(s->saveJson, s->saveJsonBytes)) {
                    logger::info("Skee: skee64.dll is RaceMenu {}", s->name);
                    // 0.5.127 (user 2026-12-17: warn users): RaceMenu 0.5.0 beta's own bugs, on the player too (ae-1704-structure.md)
                    if (s == &k050) {
                        logger::warn("RaceMenu 0.5.0 is a beta and has a few bugs of its own: paints don't show up, and Export Head doesn't save "
                                     "anything. It happens on your own character too, so it isn't ShowRaceMenu NPC. Your NPC's face colours are still saved.");
                    }
                    return s;
                }
            }
            logger::warn("Skee: skee64.dll is not RaceMenu 0.4.20, 0.4.16, 0.5.0 or UBE 2.0's - its features are checked one by one (most stay off)");
            return &k0420;
        }();
        return *set;
    }
}
