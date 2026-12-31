// Internal.h - what the files of the RealMenu folder (and RealMenu.cpp) share: types, the session's state, and the functions
// used by more than one of them, listed by the file they are in. Other files use RealMenu.h.
//
// A function that is not listed here is only used in its own file.
#pragma once

#include "Addresses.h"

#include "RealMenu.h"

#include "Addr.h"

#include "AddOns.h"
#include "Anims.h"
#include "BakedTint.h"
#include "BodyLights.h"
#include "BorrowFace.h"
#include "GlobalLooks.h"
#include "GlobalLooksCore.h"
#include "LookCache.h"
#include "SharePackCore.h"
#include "HairPos.h"
#include "CameraEase.h"
#include "HeadTilt.h"
#include "LookGuard.h"
#include "EyeMatch.h"
#include "FacePaints.h"
#include "FaceSliders.h"
#include "FitsHead.h"
#include "TabSearch.h"
#include "LookFiles.h"
#include "LookPack.h"
#include "Papyrus.h"
#include "PluginLooks.h"
#include "Probe.h"
#include "RaceList.h"
#include "RaceSwitch.h"
#include "Hotkey.h"
#include "Logging.h"
#include "Skee.h"
#include "SKSEMenuFramework.h"
#include "Status.h"
#include "Teleport.h"
#include "SkinHair.h"
#include "SkinHorns.h"
#include "PartColours.h"
#include "SkinTrace.h"
#include "Tint.h"

#include <Windows.h>
#include <MinHook.h>
#include <intrin.h>

#include <cmath>
#include <filesystem>
#include <array>
#include <deque>
#include <fstream>
#include <optional>
#include <sstream>
#include <thread>

namespace RealMenu
{
    // One player read: rva of the instruction, its size, where its disp32 is, original bytes, which slot.
    struct Site
    {
        std::uint32_t rva;
        std::uint8_t  size;
        std::uint8_t  dispOffset;
        const char*   bytes;
        bool          shadow;
    };

    constexpr const char*                   kOriginalModEvent = "SRMNPC_RealSendModEvent";  // skse.SendModEvent kept under this name
    constexpr const char*                   kOriginalSavePreset = "SRMNPC_RealSavePreset";  // CharGen.SavePreset kept under this name

    // The player's colours for the slider reloads after a race / sex change (ColoursForNewRace); UI thread. Every reload
    // in the first 0.9 s gets them: RaceMenu's late reload for the look of the race before (0.5 s after its load) resets
    // the colours again when the race is changed twice quickly. A race that loads slowly has its first reload later.
    struct ReloadColours
    {
        std::string                           look;  // saved look file's name, "" = the race's defaults
        std::chrono::steady_clock::time_point changed;
        bool                                  used = false;
    };

    using util::Hex;  // shared: include/Util.h

    // One tintInfo entry of a preset the menu loaded (0.4.141: + its index in the saving actor's list).
    struct PresetTint
    {
        std::uint32_t color = 0;
        std::string   texture;
        int           index = -1;  // -1 = none
    };

    struct OwnLook;

    using PartMeshes = std::vector<std::pair<RE::BGSHeadPart*, std::string>>;  // head part -> the mesh its NPC's runtime head builds use

    using util::Lower;  // shared: include/Util.h

    constexpr const char* kPartKind = "srmnpcKind";  // look file, each head part: "Hair", "Brow"... for the missing parts list

    constexpr const char* kLfSex = "srmnpcLfSex";    // its sex after the edit ("female") and before the first one ("from")
    constexpr const char* kLfRace = "srmnpcLfRace";  // the race a Lazy Follower's preset was last edited on

    using util::TexName;  // shared: include/Util.h

    using util::FaceOf;  // shared: include/Util.h

    // A tint list entry (the game's TintMask): texture, colour, alpha, type.
    struct TintEntry
    {
        RE::TESTexture* texture;  // 00
        std::uint8_t    red;      // 08
        std::uint8_t    green;    // 09
        std::uint8_t    blue;     // 0A
        std::uint8_t    pad0B;    // 0B
        float           alpha;    // 0C
        std::uint32_t   type;     // 10
    };

    // One layer of the player's tint list as it was before her RaceMenu opened (0.4.55).
    struct KeptTint
    {
        bool          valid = false;
        std::uint8_t  red = 0;
        std::uint8_t  green = 0;
        std::uint8_t  blue = 0;
        std::uint8_t  pad = 0;
        float         alpha = 0.0f;
        std::string   texture;
    };

    // 0.5.29 (user video 2026-12-05 17-18-54, Bijin Adrianne Avenicci: face look + brow / hair colour changed at Done and
    // on a sex change): a replacer's FaceGen nif has its own texture paths per head part shape (Bijin's face diffuse
    // 'bijin npcs 2\femalehead.dds') and its own hair tint (362424); the head the game builds from the record gets the
    // record's (vanilla FemaleHead.dds; hair colour 2F2924 x 2 = 5E5248). Kept from the baked head (shape name = head
    // part editor ID, on its race + sex): diffuse / normal / subsurface / specular paths, put back after every runtime
    // build (session + own look, PartTexturesFollow), saved in the look file ('srmnpcBakedTextures'). The face shape is
    // the user's once Skin Texture is picked. The face's detail map is kept too (a runtime head takes the record's
    // complexion detail map, a replacer's baked face has its own - another one tints the whole face); it is the
    // user's once a Complexion is picked. The face tint stays the runtime head's.
    struct BakedTextures
    {
        std::string                                        race;  // race editor ID
        bool                                               female = false;
        std::string                                        face;  // the face shape's name
        bool                                               faceDropped = false;
        std::string                                        detail;  // the face shape's detail map path
        bool                                               detailDropped = false;
        std::map<std::string, std::array<std::string, 4>> shapes;  // name -> paths of kBakedSlots
        std::map<std::string, std::array<std::string, 5>> glows;   // name -> glow map path, emissive r g b, mult
        std::map<std::string, std::uint32_t>              hairTints;  // hair coloured shape's name -> its tint (RGB)
    };

    constexpr const char* kPartMeshes = "srmnpcPartMeshes";  // look file / preset: those meshes [{part "plugin|id", name, mesh}]
    constexpr const char* kSkin = "srmnpcSkin";              // look file / preset: the body skin as "plugin|id", "race" = the race's
    constexpr const char* kSkinRace = "srmnpcSkinRace";      // look file: the race that skin is used on
    constexpr const char* kLfLook = "srmnpcLfLook";          // Lazy Followers preset: has such data (this mod), for this race + sex
    constexpr const char* kSkinPieces = "srmnpcSkinPieces";  // look file / preset: extra skin pieces (horns) as "plugin|id"
    constexpr const char* kSize = "srmnpcSize";              // preset: the saved NPC's whole size (scale x race height x NPC height)
    constexpr const char* kHornsOff = "srmnpcHornsOff";      // look file / preset: the horns of its body skin are hidden
    constexpr const char* kNpcHeight = "srmnpcNpcHeight";    // look file: the NPC height it got from a preset

    // 0.5.23 / 0.5.24 (user: replacer NPCs, plan B - 'freely edit them'; video 11-46-03: 0.5.23 kept nothing - the hair was
    // changed in the session, so the head was a runtime build already at Done): a replacer's head shape is sculpted into
    // its FaceGen file only; the head the game builds from the record (part change, Done) lost it.
    //  - While its baked FaceGen head shows in a session, its FaceGen base vertices (FOD: the file's shape + the
    //    session's slider edits) are kept up to date (1 s after the baked head loads, 0.3 s after each face slider / Weight).
    //  - Its first runtime head build: sculpt = kept baked - runtime, per part (shape name = head part editor ID, same
    //    vertex count). In the session it is added onto every runtime head's FOD (face node refreshed) - the shape stays.
    //  - Done: the sculpt goes into its own look (skee jslot morphs.sculpt, added to skee's own; host = the part's tri
    //    path, skee GetHostByPart); the look's load gives skee the sculpt for every later head build. Done while the
    //    baked head still shows: computed after the look's runtime build, written, look loaded again.
    // a shape's FaceGen base vertices + its local transform (to its parent, the face node).
    struct FodShape
    {
        std::vector<RE::NiPoint3> verts;
        RE::NiTransform           local;
        // Head parts are skinned -
        // the game places their vertices with the head bone's skin-to-bone transform, not the shape's local one. Kept
        // when the shape is skinned to 'NPC Head [Head]' (else its first bone).
        RE::NiTransform           bind;
        bool                      hasBind = false;
        const void*               fod = nullptr;  // its FOD extra data block
    };

    using FodMap = std::unordered_map<std::string, FodShape>;

    // 0.5.92 (user video 2026-12-11 08-15-12, Eudora: Hiraya HE-B-*L / TW3 / GSPoses eyes still too high - split eyes / own
    // eyeball meshes with other vertex counts, and no fix at all on a runtime head after a Done): the baked eye's placement
    // as points (a rebuilt eye's vertices in head-bone space, else local) with each point's move to the baked eye. Every
    // vertex of ANY eye shape (eyes parts + their extra parts) takes the move of its nearest point. Saved in the look file
    // ('srmnpcEyePlacement', with the race + sex it was measured on) - runtime heads after Done / in the world get it too.
    struct EyePoint
    {
        RE::NiPoint3 pos;
        RE::NiPoint3 move;
    };

    struct EyePlacement
    {
        std::vector<EyePoint> points;
        bool                  bound = false;  // points in head-bone space (skinned shapes)
        std::uint32_t         race = 0;       // race + sex it was measured on (0 = any)
        bool                  female = false;
    };

    struct ShapeKeep
    {
        struct Part
        {
            std::string                                         host;
            std::size_t                                         vertices = 0;
            std::vector<std::pair<std::uint32_t, RE::NiPoint3>> deltas;
            int                                                 type = -1;  // head part type (eyes / brows go on any part of it)
        };
        RE::TESNPC*                                                 base = nullptr;
        RE::ActorHandle                                             actor;
        RE::FormID                                                  race = 0;  // race + sex of the baked head
        bool                                                        female = false;
        FodMap                                                      baked;     // latest baked FOD per shape
        std::optional<float>                                        weight;    // the weight (0 - 1) its neck is for; none = as the actor's
        std::unordered_map<std::string, int>                        bakedTypes;  // baked shape name -> its head part type
        std::map<std::pair<int, std::size_t>, Part>                 typed;       // eyes / brows (type, vertices) -> shape, any part
        std::set<const void*>                                       bakedFods;   // FOD blocks of the baked head (never moved)
        FodMap                                                      own;         // its own fitted eyes + lashes as the baked head showed them last
        std::vector<RE::NiPointer<RE::NiExtraData>>                 held;        // the FOD blocks noted here: a new one can't get an old one's address
        EyePlacement                                                eyes;        // eye placement (any eye mesh)
        bool                                                        computed = false;
        std::unordered_map<std::string, Part>                       parts;     // shape name -> sculpt
        std::string                                                 donePreset;  // Done with the baked head on
        std::set<const void*>                                       injected;  // FOD blocks the sculpt was added to
        std::chrono::steady_clock::time_point                       notBefore{};  // not computed before (a preset's own rebuild first)
    };

    // A fitted head's sockets are its own: its own eyes (FittedPart) are the measure for COtR's, which have another mesh of the same form.
    struct FittedEye
    {
        RE::FormID                  base = 0;
        RE::BGSHeadPart*            part = nullptr;  // its own eyes
        FodShape                    shape;           // as they were shown last
        std::optional<EyePlacement> place;           // how COtR's eyes go into the sockets
    };

    // An own fitted eye's way from where a runtime build puts it to its place, for the look file at Done.
    struct OwnEyeSculpt
    {
        RE::TESNPC*     base = nullptr;
        ShapeKeep::Part part;
    };

    constexpr const char* kImported = "srmnpcImported";  // look file: imported, its NPC's own body not noted yet

    // A Lazy Follower's look with what a preset brought (body skin, horns, height, textures, eyes): kept in its Lazy
    // Followers preset file (kLfLook), put on again whenever its head is built / its 3D loads - Lazy Followers loads the
    // preset itself, RaceMenu knows only the rest of it. Main thread.
    struct LfLook
    {
        std::string                     preset;
        std::filesystem::file_time_type time;
        bool                            has = false;
        RE::FormID                      race = 0;
        bool                            female = false;
        RaceSwitch::BodySkin            skin;
        PartMeshes                      meshes;
        std::optional<float>            height;
        std::optional<std::uint32_t>    body;  // body colour, RRGGBB
        bool                            hornsOff = false;
        PartColours::Colours            colours;  // beard / eyebrows
    };

    // What a replacer's preset gives the player besides skee's data: eye placement, face textures, face colours file, body
    // skin (an NPC gets them from ReplacerLookFrom + its look file). Used on the race + sex it was loaded on, kept in the
    // save (RaceSwitch 'PLLK'), gone with the next preset without such data. Main thread.
    struct PlayerLook
    {
        nlohmann::ordered_json                data;  // as in the save
        std::string                           race;  // race editor ID
        bool                                  female = false;
        std::optional<BakedTextures>          textures;
        nlohmann::ordered_json                tint;  // BakedTint baseline, null = none
        RaceSwitch::BodySkin                  skin;
        PartMeshes                            meshes;
        EyePlacement                          eyes;
        std::optional<FittedEye>              ownEye;   // the preset's own fitted eyes as they are shown: the measure for COtR's
        EyePlacement                          fitEyes;  // how COtR's eyes go into their sockets
        std::map<std::string, FodShape>       bakedEyes;  // the preset's eye shapes, until the placement is measured
        std::map<std::string, FodShape>       bakedParts;  // its other face shapes, until the difference to the player's head is measured
        std::map<std::string, int>            bakedTypes;  // ... and their head part types
        std::map<std::string, ShapeKeep::Part> shape;     // that difference per part: put on every head built for the player
        std::chrono::steady_clock::time_point notBefore{};  // eyes not measured before (RaceMenu's own rebuild first)
    };

    constexpr const char*                                     kOwnFaceFile = "SRMNPC_Undo_PlayerFace";  // only while it is saved / put back

    // After a race / sex change the old body stays on screen until the new one is loaded: no new skin colour on it.
    struct OldBody
    {
        RE::NiAVObject*                       root = nullptr;  // the old 3D, only compared
        std::chrono::steady_clock::time_point until;
    };

    using util::NowMs;  // shared: include/Util.h

    // a_path (relative to Data\Meshes) read fully: header ints, the geometry bytes, the morphs (name, multiplier, data).
    struct TriMorph
    {
        std::string       name;
        float             mult = 0.0f;
        std::vector<char> data;
    };

    struct TriFile
    {
        std::array<std::uint32_t, 14> head{};  // vertex count, tris, quads, ?, ?, uv verts, flags, morphs, mods, mod verts, 4 x ?
        std::vector<char>             geometry;
        std::vector<TriMorph>         morphs;
    };

    // One NiStream in a_mem (constructed by the game's own constructor); FreeStream destroys it (vtable [0], no free).
    struct alignas(16) StreamMem
    {
        std::byte mem[0x680];
    };

    // Head part look-ups FillMissingMeshes repeats for every part: installed meshes and morph file vertex counts (cached).
    struct MeshLookup
    {
        std::unordered_map<std::string, bool>          there;     // lower-case model path -> installed
        std::unordered_map<std::string, std::uint32_t> vertices;  // lower-case tri path -> vertex count (0 = missing)

        // "Meshes\<path>" as the game opens it (loose file or archive).
        static std::string MeshPath(const char* a_path)
        {
            const std::string path(a_path);
            return Lower(path).starts_with("meshes\\") ? path : std::format("Meshes\\{}", path);
        }

        // True if the mesh file is there (loose or in an archive).
        bool Installed(const char* a_path)
        {
            const auto key = Lower(a_path);
            if (auto it = there.find(key); it != there.end()) {
                return it->second;
            }
            GameFile   inFile(MeshPath(a_path));
            auto&      in = *inFile;
            const bool ok = in.good();
            there.emplace(key, ok);
            return ok;
        }

        // Vertex count of a .tri file (0 = missing / not a tri).
        std::uint32_t TriVertices(const char* a_path)
        {
            if (!a_path || !*a_path) {
                return 0;
            }
            const auto key = Lower(a_path);
            if (auto it = vertices.find(key); it != vertices.end()) {
                return it->second;
            }
            std::uint32_t count = 0;
            GameFile      inFile(MeshPath(a_path));
            auto&         in = *inFile;
            char          head[12]{};
            if (in.good() && in.read(head, 12) && std::memcmp(head, "FRTRI", 5) == 0) {
                std::memcpy(&count, head + 8, 4);
            }
            vertices.emplace(key, count);
            return count;
        }

        // A part's vertex count from its morph files (expression first; its mesh has the same vertices).
        std::uint32_t PartVertices(RE::BGSHeadPart* a_part)
        {
            using M = RE::BGSHeadPart::MorphIndices;
            for (auto slot : { M::kDefaultMorph, M::kRaceMorph, M::kChargenMorph }) {
                if (const auto n = TriVertices(a_part->morphs[slot].GetModel())) {
                    return n;
                }
            }
            return 0;
        }

        // Lower-case file name of a model path.
        static std::string FileName(const char* a_path)
        {
            const auto path = Lower(a_path);
            const auto cut = path.find_last_of("\\/");
            return cut == std::string::npos ? path : path.substr(cut + 1);
        }
    };

    // A head part whose own mesh is not installed: its mesh is taken out of an NPC's baked head when the part is loaded for the
    // first time (MakePartMesh), and kept for later game runs.
    struct PartMesh
    {
        enum State
        {
            kWaits,
            kReady,
            kFailed
        };
        std::string           faceGen;  // the baked head that has it
        std::string           model;    // its file, below the Meshes folder
        std::filesystem::path file;     // the same on the drive
        std::atomic<int>      state{ kWaits };
        std::atomic<bool>     madeNow{ false };  // in this game run
        std::vector<std::pair<std::string, float>> sliders;  // the NPC's face sliders to take out of the shape (WithoutSliders)
    };

    // Reset NPC (0.4.71, user): a session on an NPC with no Lazy Followers preset leaves its edits on her base NPC
    // in memory (head parts, face morphs, hair colour, face texture, weight, body colour) and in skee (mapped
    // preset, sculpt / custom morphs) - nothing put them back. Like Lazy Followers NG's Remove: every NPC's own
    // head data is kept as loaded from its plugins (kDataLoaded, before any save) and written back by ResetNpc.
    struct OwnLook
    {
        std::vector<RE::BGSHeadPart*> parts;
        std::vector<RE::BGSHeadPart*> gameParts;  // the game's types (< 7) of parts, sorted (for the compare)
        bool                          hasFace = false;
        RE::TESNPC::FaceData          face{};
        bool                          hasHead = false;
        RE::BGSColorForm*             hairColor = nullptr;
        RE::BGSTextureSet*            faceDetails = nullptr;
        float                         weight = 50.0f;
        RE::Color                     bodyTint{};
        RE::TESRace*                  race = nullptr;  // her plugin race + sex (Reset NPC puts them back)
        bool                          female = false;
        std::string                   name;  // her plugin name (a follower mod / the menu's close renames the record)
        bool                          chargenFace = false;  // ACTOR_BASE_DATA kIsChargenFacePreset as her plugin has it
    };

    // A follower with an edit of its own: what its look file says about race.
    struct FollowerEdit
    {
        nlohmann::ordered_json root;
        RE::TESRace*           race = nullptr;      // edited on
        RE::TESRace*           original = nullptr;  // before the edits
    };

    // Worn items a toggle hotkey took off - whose, and which (main thread). 0.5.45: one for Outfit Toggle, one
    // for Helmet Toggle.
    struct TakenOff
    {
        RE::ActorHandle                 actor;
        std::vector<RE::TESObjectARMO*> items;
    };

    // ---- What the files share while a session runs. Each one is explained where it is defined. ----

    // RealMenu.cpp
    extern std::mutex g_lock;
    extern std::atomic<bool> g_active;
    extern std::atomic<std::uint32_t> g_session;
    extern std::atomic<std::int64_t> g_playerReloadGuardUntil;
    extern std::optional<ReloadColours> g_reloadColours;
    extern std::atomic<int> g_lookSet;
    extern std::atomic<bool> g_setExtras;
    extern std::atomic<bool> g_opened;
    extern std::map<std::uint32_t, RE::BGSHeadPart*> g_partsChanged;
    extern std::set<RE::BGSHeadPart*> g_ownSessionParts;
    extern std::vector<RE::BGSHeadPart*> g_madePlayable;
    extern RE::BGSHeadPart* g_emptyPart;
    extern decltype(RE::BGSHeadPart::flags) g_emptyPartFlags;
    extern RE::BGSHeadPart* g_sexlessHair;
    extern decltype(RE::BGSHeadPart::flags) g_sexlessHairFlags;
    extern std::map<void*, std::string> g_texOrig;
    extern bool g_makeupChanged;
    extern bool g_tintFileWritten;
    extern std::atomic<bool> g_tintEdited;
    extern std::atomic<bool> g_tintListDirty;
    extern std::array<std::byte, 0x18> g_skinTone;
    extern bool g_hasSkinTone;
    extern bool g_bodyTintLogged;
    extern std::uint32_t g_bodyFromFace;
    extern RE::FormID g_bodyFromFaceActor;
    extern RE::TESRace* g_bodyFromFaceRace;
    extern bool g_bodyFromFaceFemale;
    extern RE::NiPointer<RE::NiSourceTexture> g_ownTint;
    extern std::uint32_t g_ownTintW, g_ownTintH;
    extern std::mutex g_doneTintLock;
    extern RE::NiPointer<RE::NiSourceTexture> g_doneTint;
    extern RE::FormID g_doneTintActor;
    extern RE::FormID g_doneTintBase;
    extern std::uint32_t g_doneTintTicket;
    extern std::string g_doneTintWant;
    extern float g_neckWeight;
    extern bool g_holdRepaint;
    extern std::atomic<std::int64_t> g_repaintUntil;
    extern RE::TESRace* g_shadowRace;
    extern bool g_shadowFemale;
    extern RE::TESRace* g_openRace;
    extern bool g_openFemale;
    extern bool g_presetLoaded;
    extern std::atomic<std::int32_t> g_erinSkin;
    extern std::string g_erinText;
    extern std::string g_lfPreset;
    extern std::string g_ownPreset;
    extern nlohmann::ordered_json g_obodyAtOpen;
    extern std::string g_ownPresetOld;
    extern bool g_ownPresetNew;
    extern std::string g_ownFinishPending;
    extern RE::FormID g_ownFinishActor;
    extern std::atomic<bool> g_ownFinishNow;
    extern std::atomic<bool> g_sessionEdited;
    extern std::chrono::steady_clock::time_point g_openedAt;
    extern std::mutex g_ownLookLock;
    extern std::unordered_set<std::string> g_ownLookFiles;
    extern std::unordered_set<std::string> g_ownNamesUsed;
    extern std::unordered_set<std::string> g_ownLookApplied;
    extern std::unordered_set<std::string> g_ownLookDone;
    extern std::unordered_set<std::string> g_ownTrusted;
    extern std::unordered_set<RE::FormID> g_bakedHeads;
    extern std::mutex g_bakedShownLock;
    extern std::unordered_set<RE::TESNPC*> g_bakedShown;
    extern std::mutex g_editedThisRunLock;
    extern std::unordered_set<RE::FormID> g_editedThisRun;
    extern bool g_bakedSession;
    extern bool g_doneColoursChanged;
    extern std::vector<std::uint32_t> g_tintsAtOpen;
    extern std::vector<std::uint32_t> g_tintsOriginal;
    extern std::vector<std::uint32_t> g_tintsTagged;
    extern std::atomic<bool> g_extraFace;
    extern std::atomic<std::int64_t> g_sessionEndedAt;
    extern std::atomic<RE::FormID> g_holdResetOf;
    extern std::atomic<std::uint32_t> g_npcResets;

    // PlayerReads.cpp
    extern std::uintptr_t* g_slots;
    extern std::vector<std::int32_t> g_original;
    extern bool g_skeePatched;
    extern std::byte* g_shadow;

    // PanelEvents.cpp
    extern std::vector<RE::BSTSmartPointer<RE::BSScript::Object>> g_rmScripts;
    extern std::atomic<bool> g_hornsAtOpen;

    // PresetColours.cpp
    extern PartMeshes g_playerMeshes;
    extern std::set<RE::FormID> g_skinRebuild;

    // BodyColour.cpp
    extern OldBody g_oldBody;

    // BakedTextures.cpp
    extern std::optional<BakedTextures> g_bakedTex;
    extern RE::FormID g_bakedTexBase;
    extern std::unordered_map<std::string, std::optional<BakedTextures>> g_bakedTexLooks;

    // PartMeshes.cpp
    extern std::recursive_mutex g_meshLock;
    extern std::unordered_map<RE::BGSHeadPart*, std::unique_ptr<PartMesh>> g_partMeshes;
    extern std::mutex g_spareLock;
    extern std::unordered_map<std::string, std::string> g_spareOf;
    extern std::unordered_map<std::string, bool> g_canLoadMesh;

    // HeadBuild.cpp
    extern std::uint32_t g_neckSteps;
    extern double g_neckMs, g_neckMaxMs, g_neckRefreshMs;

    // FaceShape.cpp
    extern std::optional<ShapeKeep> g_shape;
    extern std::mutex g_hairBuildLock;
    extern std::unordered_map<const void*, RE::NiPoint3> g_eyesPlaced;
    extern FittedEye g_fittedEye;
    extern std::optional<OwnEyeSculpt> g_ownEyeSculpt;

    // OriginalLook.cpp
    extern std::unordered_map<RE::FormID, OwnLook> g_ownLooks;
    extern std::unordered_set<std::string> g_madeForWarned;

    // SaveLook.cpp
    extern RE::BGSHeadPart* g_fittedLashes;

    // ApplyLook.cpp
    extern bool g_gameLoading;
    extern std::vector<std::pair<RE::ActorHandle, std::string>> g_bodiesEarly;
    extern std::set<RE::FormID> g_lookMissing;
    extern std::set<std::string> g_lookRefused;
    extern std::set<std::string> g_lookOpenWait;

    // Followers.cpp
    extern bool g_lfAsksForLooks;
    extern std::unordered_map<RE::FormID, LfLook> g_lfLooks;

    // PlayerLook.cpp
    extern std::mutex g_playerPresetLock;
    extern std::string g_playerPresetPath;
    extern std::chrono::steady_clock::time_point g_playerPresetAt;
    extern std::shared_ptr<PlayerLook> g_playerLook;

    // ---- Functions used by more than one file ----

    // RealMenu.cpp
    std::size_t TintListOffset();
    RE::NiPointer<RE::Actor> SessionNpc();
    nlohmann::ordered_json BodyToGoBackTo(RE::Actor* a_npc, const nlohmann::ordered_json& a_look);

    // PlayerReads.cpp
    std::span<const Site> Sites();
    std::vector<std::uint8_t> ApplySkipBytes();
    bool Check();
    void PatchSites(bool a_on);
    std::size_t RedirectRefs();
    void RestoreRefs();
    void PatchSkeeCode(bool a_on, std::int32_t a_raceDisp = 0);
    std::byte* MakeShadow(RE::TESNPC* a_npc);

    // PanelEvents.cpp
    bool IsErinRace(const RE::TESRace* a_race);
    void KeepRaceLabels();
    void SetRaceLabels(RE::Actor* a_npc);
    void RestoreRaceLabels();
    void SetRaceMenuTarget(RE::Actor* a_actor);
    void GlowSliderValues(RE::Actor* a_actor, int a_index = -1, double a_strength = -1.0);
    void FixListRedraws();
    void AddTabSearch();
    void InstallModEventFilter();
    void AddTargetActorSteps(Papyrus::Chain& a_chain, RE::TESForm* a_form);
    namespace ErinPositioner
    {
        void Install();
    }

    // MenuHooks.cpp
    void HookMorphFitsShape();
    // Every call of the game's face morph function goes through MorphCall: TriReader can work.
    extern bool g_morphCallsHooked;
    // TriReader.cpp.
    // Main thread, kDataLoaded: on from now. a_covered: face slider file -> vertex counts RaceMenu add-ons have expression files for.
    void StartTriReader(const std::unordered_map<std::string, std::set<std::uint32_t>>& a_covered);
    // UI thread, RaceMenu's list is filled: sliders for an author's own expressions get readable names (SliderFiles.cpp).
    void NameOwnExpressions();
    // Any thread: the .tri file a_path (as a head part names it), read once and kept. Null: not readable.
    std::shared_ptr<const TriFile> TriFileOf(const char* a_path);
    // Any thread: a_steps (x, y, z for each point) times a_weight added to the face data of a_shape; its mesh follows at the next frame.
    // False: not that many points.
    bool MoveFace(RE::BSGeometry* a_shape, const std::vector<float>& a_steps, float a_weight);
    // SliderFiles.cpp, any thread: the movement a_name of the COtR part that a fitted part (its face slider file's name) was made from, for its points.
    std::optional<TriFile> SliderTri(const std::string& a_path);  // the file a_path with its movements, also where those are only in memory
    std::vector<float> CarriedSteps(const std::string& a_carried, const std::string& a_name);

    // BorrowedSliders.cpp.
    constexpr const char* kSeenSliders = "srmnpcSlidersSeen";  // look file: its face sliders were set while they worked on its head
    // kDataLoaded: a_part moves like the same part of a Skyrim head, a_face is the mod's head it goes with / like the COtR part it is from.
    void BorrowForFace(RE::BGSHeadPart* a_part, RE::BGSHeadPart* a_face);
    void BorrowCarried(RE::BGSHeadPart* a_part, const std::string& a_carried);
    void ClearUnseenSliders();
    // Any thread, a morph call's arguments. nullopt: not such a part.
    std::optional<bool> BorrowedMove(const RE::BSFixedString* a_name, RE::TESModelTri* a_tri, void** a_shape, float a_weight);
    // a_face is a mod's head with borrowed sliders.
    bool             BorrowsFace(RE::BGSHeadPart* a_face);
    RE::BGSHeadPart* FaceOfRace(RE::TESRace* a_race, bool a_female);
    RE::BGSHeadPart* FaceOn(RE::TESNPC* a_npc, RE::TESRace* a_race);  // the face a_npc has: its record's, else its race's
    // A .tri file's points with its blinks and lips / its triangles.
    BorrowFace::Head                  HeadFrom(const TriFile& a_tri);
    std::vector<BorrowFace::Triangle> TrianglesOf(const TriFile& a_tri);
    void             ClearFace(RE::TESNPC::FaceData& a_face);

    // Any thread, a morph call's arguments: one of RaceMenu's Expressions moved the part by the part's own expression file (false: that
    // face is not in it). nullopt: not one, or left to RaceMenu.
    std::optional<bool> OwnExpression(const RE::BSFixedString* a_name, RE::TESModelTri* a_tri, void** a_shape, float a_weight);
    extern std::atomic<int> g_madeFilesRound;
    void HookPartWithExpressions();
    RE::NiPointer<RE::BSFaceGenModel> KeptPartMesh(const std::string& a_mesh, const std::string& a_expressions);
    void HookFaceMorph();
    void HookPartApplyOld();
    void HookHeadMorphGuard();
    void HookWeightNeck();
    void HairMarkBack();
    void HookPartValidRace();
    void HookResetPlayerTints();

    // MenuCamera.cpp
    void HookMenuCameraEyes();
    void HookMenuCameraHeight();
    void HoldBlinkSoon(RE::ActorHandle a_actor, bool a_hold, int a_tries = 20);
    void HookMenuAdvanceMovie();

    // NpcControls.cpp
    bool StandUp(RE::Actor* a_npc);
    bool HoldStill(RE::Actor* a_npc, bool a_force = false);
    bool FrozenByUser(RE::FormID a_actor);
    void LetFrozenGo();
    void ReleaseHold();
    void WaitStopped(Papyrus::Done a_done, int a_left);
    void HookHeadAim();
    void StartStepWatch(RE::ActorHandle a_actor, std::uint32_t a_session);
    void PutBack(TakenOff& a_taken, std::string_view a_what, std::string_view a_why);
    namespace PoseHold
    {
        void Install();
    }

    // PresetPrompts.cpp
    std::string LookText(const nlohmann::ordered_json& a_root, const std::filesystem::path& a_file);
    std::string PresetFileName(const std::string& a_path);
    void PresetStatus(const char* a_text);
    void RunConfirmedPreset(const std::string& a_path, bool a_json, bool a_save, bool a_switched = false);
    void InstallLoadPresetFilter(RE::GFxMovieView* a_movie);
    void WrapPresetPreview(RE::GFxMovieView* a_movie, RE::GFxValue& a_chargen);  // CharGen.ReadPreset (PresetPreview.cpp)

    // PresetRace.cpp
    std::filesystem::path PresetJslot(const std::string& a_name);
    std::filesystem::path RaceBackup(const std::string& a_name);
    RE::TESRace* PresetRaceOf(const std::string& a_name);
    void AddRaceLayers(RE::TESRace* a_race, bool a_female, std::set<std::string>& a_out);
    bool PresetNeedsSwitch(const std::string& a_path, RE::TESRace*& a_race, bool& a_female);
    std::string FormKey(const RE::TESForm* a_form);

    // PresetColours.cpp
    void SetTintTexture(TintEntry* a_tint, const std::string& a_path, const std::string& a_original);
    void ApplyMakeup(bool a_color, const std::string& a_value, std::int32_t a_code);
    void ApplyPresetTints(const std::vector<PresetTint>& a_tints);
    void ApplySwitchTextures(const std::string& a_path);
    void LoadPresetTints(const std::string& a_name);
    void SaveTints(RE::Actor* a_npc);

    // SessionColours.cpp
    RE::BGSColorForm* NpcHairForm(RE::TESNPC* a_npc);
    void ShownHairOff(bool a_saved);
    void ApplyHairColor(const std::string& a_value);
    RE::BSTArray<TintEntry*>* ShadowTints();
    void RebuildShadowTints(std::string_view a_why, bool a_force = false, bool a_raceDefaults = false, bool a_pluginLook = false);
    bool FaceSetOff(RE::TESNPC* a_base, RE::TESRace* a_race, std::string_view a_when);
    void FaceSetFitsRace(RE::Actor* a_actor, std::string_view a_when);
    void FaceSetFollowsRace(std::string_view a_when);
    void KeepLookHair(const std::string& a_look);
    bool HairHeld();
    void ForgetLookHair();
    void HoldHairAsNow();
    std::optional<std::uint32_t> PlayerHairColor();
    std::optional<std::uint32_t> HairColorIn(const std::string& a_look);
    void HoldHairOfLook(const std::string& a_path);
    void NoteOwnLookHair(const RE::GFxValue& a_data);
    bool OwnLookHairEvent(const char* a_color);
    bool OtherRaceHairEvent(const char* a_color);
    void HoldPlayerHair();
    RE::BSTArray<TintEntry*>* PlayerTints();
    std::string TintTexture(const TintEntry* a_tint);
    std::vector<KeptTint> KeepPlayerTints();
    int PutBackPlayerTints(const std::vector<KeptTint>& a_kept, TintEntry*& a_skin, bool a_log);
    void SessionPlayerTintsKeep();
    void SessionPlayerTintsBack();
    void PlayerTintsBeforeOpen();
    void PlayerTintsAfterOpen();
    std::string TintKey(const char* a_path);
    std::uint32_t TintColor(const TintEntry* a_tint);
    std::vector<std::uint32_t> ShadowColors();
    std::vector<SkinTrace::Tint> SessionTintInfo();
    void SkinLogSoon(std::string a_moment);
    void FacePaintFollowSoon();
    void PlayerColoursAfterRaceReload();

    // TintRenders.cpp
    void RepaintPlayerFaceLater();
    void PlayerSkinKeepPaints();
    void HookSkinRecolour();
    void LogFace(RE::Actor* a_actor, std::string_view a_when);
    void HoldDoneTint(RE::Actor* a_npc);
    void ReleaseDoneTint(std::string_view a_why);
    void KeepDoneTint(RE::Actor* a_actor, std::string_view a_why);
    void KeepDoneTintAfterHeadBuild(RE::TESNPC* a_npc);
    void LogFaceLater(RE::ActorHandle a_actor, float a_value);
    RE::NiSourceTexture* FaceTint(RE::Actor* a_actor);
    void FreshTintAfterBuild(RE::FormID a_actorOrBase);
    void ForgetEditedTint(RE::Actor* a_npc);
    void WatchFreshTint(RE::Actor* a_npc, const std::string& a_preset, bool a_session = false, bool a_onlyPresetPath = false, RE::NiPointer<RE::NiSourceTexture> a_same = nullptr);
    bool RenderOwnTint();
    void HookPlayerTintRender();
    void RepaintPlayerFor(int a_seconds, std::string_view a_why);
    void RepaintPlayerTint();
    void HookTintRenderRepaint();
    bool ShowsBakedLook();
    void WatchLiveTint();

    // BodyColour.cpp
    void ReapplyPaintsLater(RE::Actor* a_npc);
    void ApplyBodyTint(RE::Actor* a_npc);
    void KeepBodyFromFace(RE::Actor* a_npc);
    void WatchBodyFromFace();
    void ColoursSoon(bool a_tint, bool a_body, bool a_hair);
    void LogColourStats();
    void HookTintRenders();

    // BakedTextures.cpp
    std::optional<BakedTextures> BakedTexturesOfLook(const nlohmann::ordered_json& a_root, RE::TESNPC* a_base);
    nlohmann::ordered_json BakedTexturesJson();
    void BakedTexturesLoad(const nlohmann::ordered_json& a_look, RE::TESNPC* a_base);
    void BakedTexturesForget();
    std::uint32_t TintBytes(const RE::NiColor& a_tint);
    void WatchBakedHair();
    void NoteHairPicked();
    void HairOnBakedHead(RE::ActorHandle a_handle, int a_tries, bool a_reset = false);
    void BakedTexturesSnapshot(RE::Actor* a_npc);
    std::set<std::string> BakedTexturesFollow(RE::Actor* a_npc);
    void PartTexturesFollow(RE::Actor* a_npc);
    void PartTexturesLater(RE::ActorHandle a_npc, int a_ms);
    void PartTexturesAfterHeadBuild(RE::TESNPC* a_npc);
    void HookSetFaceDetails();

    // BakedParts.cpp
    std::map<std::string, std::uint32_t> BakedNifHairTints(RE::TESNPC* a_base);
    std::optional<FodShape> MeshShape(const std::string& a_mesh, const std::string& a_name = {});
    bool BeardOrScar(RE::BGSHeadPart* a_part);
    bool FitBeards(RE::Actor* a_npc);
    bool FitBrows(RE::Actor* a_npc);
    void FitBeardsSoon(RE::ActorHandle a_npc, int a_tries);
    std::optional<std::uint32_t> BakedHairColorOf(RE::TESNPC* a_base, const std::vector<RE::BGSHeadPart*>& a_parts);
    bool FittedPart(RE::BGSHeadPart* a_part);
    void PrepareBakedHair(RE::Actor* a_npc);
    void ForgetMeshFiles();
    void ForgetPresetMeshes();
    PartMeshes PresetMeshes(RE::TESNPC* a_npc);
    bool SetPresetMeshes(RE::TESNPC* a_npc, PartMeshes a_meshes, std::string_view a_why);
    PartMeshes HeadMeshes(RE::TESNPC* a_npc);
    void MeshesInto(nlohmann::ordered_json& a_root, const PartMeshes& a_meshes);
    PartMeshes MeshesFrom(const nlohmann::ordered_json& a_look);
    std::vector<std::pair<RE::BGSHeadPart*, std::string>> HairSwapsFor(RE::TESNPC* a_npc, bool& a_lock);

    // PartMeshes.cpp
    bool CodeIs(std::uintptr_t a_rva, std::string_view a_hex);
    RE::NiStream* NewStream(StreamMem& a_mem);
    void FreeStream(RE::NiStream* a_stream);
    bool ExtractedShape(const std::string& a_faceGen, const std::string& a_shape, const std::filesystem::path& a_out);
    bool ExtractBakedShape(const std::string& a_faceGen, const std::string& a_shape, const std::filesystem::path& a_out, const std::function<void(RE::BSGeometry*)>& a_change = {});
    std::uint32_t VerticesWithSkin(RE::BSTriShape* a_tri);
    std::uint32_t MeshVertices(const std::string& a_path, bool a_skin = false);
    PartMesh* PartMeshOf(RE::BGSHeadPart* a_part);
    void MakePartMesh(RE::BGSHeadPart* a_part);
    void MakePartMeshes(RE::BGSHeadPart* a_part);
    std::string LoadableMesh(const std::string& a_model);
    bool GameCanLoadMesh(const std::string& a_model);
    void WarnPartNeedsRestart(RE::BGSHeadPart* a_part);

    // SliderFiles.cpp
    std::optional<TriFile> ReadTri(const std::string& a_path);
    void MakeCarriedTri(const char* a_chargen);
    bool HasFaceFile(RE::TESNPC* a_npc);
    bool HairColourPicked(RE::TESNPC* a_npc);
    std::vector<RE::NiPoint3> TriPoints(const std::string& a_path);

    // RaceMorph.cpp
    namespace VanillaRaceMorph
    {
        void Install();
    }

    // HeadBuild.cpp
    void HookBakedHead();
    bool RebuildHead(RE::Actor* a_npc);
    void RebuildLater(const char* a_what, bool a_headOnly);
    void SyncFaceLater();
    void HookHeadBuild();

    // EmptyFace.cpp
    void FindEmptyFace();
    bool IsEmptyFace(const RE::TESNPC::FaceData* a_face);
    void OwnFaceData(RE::TESNPC* a_npc);

    // FaceShape.cpp
    bool HeadBind(RE::BSGeometry* a_geo, RE::NiTransform& a_out);
    bool ShapeFitsNow(RE::Actor* a_actor);
    FodMap FodShapes(RE::Actor* a_actor);
    void HeadMeshCheck(RE::Actor* a_actor, std::string_view a_when);
    void HeadMeshCheckLater(RE::ActorHandle a_actor, int a_ms, std::string a_when);
    std::string SculptHost(RE::BGSHeadPart* a_part);
    ShapeKeep::Part ShapeDelta(const FodShape& a_from, const FodShape& a_to, const std::string& a_host, int a_type, float& a_largest, bool& a_bound);
    bool EyesOrBrows(int a_type);
    EyePlacement EyePlacementOf(const FodShape& a_baked, const FodShape& a_runtime, RE::Actor* a_actor);
    std::set<std::string> EyeShapeNames(RE::TESNPC* a_base);
    bool FaceNodeUpdate(void* a_faceNode);
    int PlaceEyes(RE::Actor* a_actor, const EyePlacement& a_place, const std::set<const void*>* a_skip);
    std::string PlacementRaceKey(RE::FormID a_race);
    RE::FormID PlacementRace(const nlohmann::ordered_json& a_look);
    nlohmann::ordered_json EyePlacementJson(const EyePlacement& a_place);
    EyePlacement EyePlacementFrom(const nlohmann::ordered_json& a_look);
    void EyesFromLook(RE::ActorHandle a_handle, int a_tries);
    bool BakedShownNow(RE::TESNPC* a_base);
    long long ShapeSnapshot(RE::Actor* a_actor, bool a_atDone = false);
    void ShapeLater(int a_ms, std::function<void()> a_fn);
    bool WriteShape(const std::string& a_name);
    void ShapeAfterRuntimeBuild(int a_tries);
    void KeepFittedEye(RE::Actor* a_npc);
    bool SculptSaved(RE::Actor* a_actor, const std::string& a_host);
    std::optional<EyePlacement> FitToOwnEyes(const FittedEye& a_own, const FodShape& a_to, RE::BGSHeadPart* a_part, RE::Actor* a_npc);
    RE::BGSHeadPart* EyesOf(RE::TESNPC* a_npc);
    void FittedEyesOnSwap(int a_tries);
    std::optional<nlohmann::ordered_json> FittedPlacementJson();
    void ShapeOnPartSwap(int a_tries);
    void ShapeOnHeadBuild(RE::TESNPC* a_npc, bool a_baked);
    void ShapeAtDone(RE::Actor* a_npc, const std::string& a_name, bool a_bakedStays);

    // FittedParts.cpp
    const OwnLook* OwnLookOf(RE::TESNPC* a_npc);
    bool WornOnRace(RE::BGSHeadPart* a_part, RE::TESRace* a_race, bool a_female);
    const std::vector<RE::BGSHeadPart*>* OwnPartsOf(RE::TESNPC* a_npc);
    bool FittedFaceOn(RE::TESNPC* a_npc);
    void SetRecordParts(RE::TESNPC* a_base, const std::vector<RE::BGSHeadPart*>& a_parts);
    void LashesForBuild(RE::TESNPC* a_base);
    void MouthForBuild(RE::TESNPC* a_base);
    std::optional<FodShape> OwnEyeTarget(RE::Actor* a_npc, RE::BGSHeadPart* a_part);
    void LendLashesToAll(bool a_on);
    void KeepLashes(RE::Actor* a_actor);
    void LashesOnSwap(int a_tries);
    bool LashesWait();
    void LashesPicked();
    void OwnEyeMeshes(RE::TESNPC* a_base);
    void FindFittedLashes();
    bool IsCotrPart(RE::BGSHeadPart* a_part, RE::BGSHeadPart::HeadPartType a_type);
    bool FittedListOnly(RE::BGSHeadPart::HeadPartType a_type);
    void ListFittedParts(RE::TESNPC* a_base);
    bool ForFittedHead(RE::TESNPC* a_base, RE::BGSHeadPart* a_part);
    void OpenOwnParts(RE::Actor* a_npc);
    void RepairHairParts(RE::TESNPC* a_npc, std::string_view a_why);
    bool WholeHair(RE::TESNPC* a_npc, RE::BGSHeadPart* a_hair);
    void PlayerWholeHair();
    std::string PluginMesh(RE::BGSHeadPart* a_part);
    void OpenPlayerParts();
    bool OnlyEarsInFacialSlot(RE::Actor* a_npc);
    void KeepEmptyFacialPart(RE::TESNPC* a_base, const std::string& a_name, std::vector<RE::BGSHeadPart*>& a_before);
    void CloseOwnParts();

    // OriginalLook.cpp
    bool RestoreOwnLook(RE::TESNPC* a_npc);
    std::string CleanPresetKey(RE::TESNPC* a_npc);
    void RemoveCleanPreset(const std::string& a_key);
    bool RestoreOwnRaceAndBody(RE::Actor* a_actor, RE::TESNPC* a_npc);
    Papyrus::Chain::Step WaitStep(int a_ms);
    void KeepOwnLooksAgain();
    bool SameAsOwnLook(RE::TESNPC* a_npc, const OwnLook& a_own);
    bool AdoptPatchedLook(RE::Actor* a_actor, std::string_view a_why);
    void AdoptLater(RE::Actor* a_actor);
    void RestoreAdoptedLooks();
    bool LookIsOriginal(RE::TESNPC* a_npc, std::string* a_why, std::string_view a_where);
    bool OnPluginRace(RE::Actor* a_npc);
    void NoteOriginalColours(RE::Actor* a_npc, std::string_view a_when);
    bool BakedHeadWanted(RE::TESNPC* a_npc);
    void MarkBakedHead(RE::Actor* a_npc, const std::string& a_name);
    std::string MadeForMark(const std::filesystem::path& a_jslot);
    void ReadBakedHeadMark(const std::filesystem::path& a_jslot);
    std::vector<std::pair<std::string, float>> LookExpressions(const std::string& a_name, bool* a_others);
    void ExpressionsOnBakedLater(RE::TESNPC* a_npc, int a_tries = 10);
    const OwnLook* OwnLookHere(RE::Actor* a_npc);

    // SaveLook.cpp
    std::filesystem::path PresetDds(const std::string& a_name);
    std::string OwnSuffix(RE::Actor* a_npc);
    std::string LookOwner(const std::string& suffix);
    int OwnVersion(const std::string& a_stem, std::size_t a_suffixLen);
    bool OwnStemMatches(const std::string& a_stem, const std::string& a_suffix);
    std::string OwnPresetName(RE::Actor* a_npc);
    std::string NewOwnName(RE::TESNPC* base, const std::string& suffix);
    std::string OwnStem(const std::string& a_name);
    std::string NextOwnName(const std::string& suffix, const std::string& a_current);
    bool UsedThisRun(const std::string& a_name);
    bool OwnPresetComplete(const std::string& a_name, std::string* a_why = nullptr);
    void BackupOnce(const std::filesystem::path& a_file);
    std::filesystem::path SavedPresetPath(const std::string& a_path);
    void SessionTintsIntoPreset(const char* a_path);
    bool WithMappedPreset(RE::TESNPC* a_npc, const std::function<void(std::byte*)>& a_fn);
    bool SetMappedHairColor(RE::TESNPC* a_npc, std::uint32_t a_value);
    bool SyncMappedFace(RE::TESNPC* a_npc);
    void SaveHairColor(RE::Actor* a_npc);
    std::optional<std::uint32_t> ShownHairColor(RE::Actor* a_npc);
    std::string FormIdentifier(RE::TESForm* a_form);
    RE::BGSHeadPart* PresetPart(const nlohmann::ordered_json& a_entry);
    int RealErinParts(nlohmann::ordered_json& a_root);
    void AddSkeeOverlays(RE::Actor* a_npc);
    std::string ErinTextOf(const std::string& a_name);
    std::string ErinTextNow(RE::Actor* a_npc, bool a_follower = false);
    void KeepHairPos(RE::Actor* a_npc, const std::string& a_name);
    void SaveLook(RE::Actor* a_npc);
    void StartOwnPreset();
    int PutBackLostParts(RE::TESNPC* a_npc, const std::vector<RE::BGSHeadPart*>& a_before);
    void FinishOwnPreset(RE::Actor* a_npc);
    void ResetRememberedLater(RE::ActorHandle a_npc, const std::string& a_name, int a_try, int a_wait = 0);
    std::filesystem::path PresetPath(const std::string& a_preset);
    bool ReadFile(const std::filesystem::path& a_path, std::string& a_text);
    std::pair<std::size_t, std::size_t> SkinIdLine(const std::string& a_text);
    std::string WithSkinId(std::string a_text, const std::string& a_skin);
    void SaveErinSkin(RE::Actor* a_npc);

    RE::NiPointer<RE::Actor> MenuActor();  // PanelEvents.cpp

    extern std::atomic<RE::FormID> g_npcResetRunning;  // ResetInMenu.cpp
    bool AskYesNo(const std::string& a_text, std::function<void()> a_yes, std::function<void()> a_no);  // PresetPrompts.cpp

    // BeardBrowColours.cpp
    PartColours::Colours PartColoursOf(const nlohmann::ordered_json& a_look);
    void PartColoursInto(nlohmann::ordered_json& a_look, RE::TESNPC* a_npc);
    void PartColoursFromLook(RE::TESNPC* a_npc, const nlohmann::ordered_json& a_look);
    void PartColoursIntoFile(const std::filesystem::path& a_file, RE::Actor* a_actor);  // a look / preset RaceMenu has just written
    void PartColoursFromPreset(const std::string& a_path);  // UI thread, loaded on the menu's actor
    void PartColoursOpened(RE::TESNPC* a_npc);
    void PartColoursAsAtOpen(RE::TESNPC* a_npc);
    void AddPartColourEntries();  // UI thread, with RaceMenu's own script sliders
    void PartColoursFrame();      // each frame of RaceMenu
    void HairPicked();            // UI thread: the user has just picked a hair colour in RaceMenu
    void HairNotPicked();         // UI thread: a preset or look was loaded, or race / sex changed: the hair colours sent now are not the user's
    void LogFeet(RE::Actor* a_actor, std::string_view a_when, std::string a_preset = {});  // FeetLog.cpp
    bool PartColourEvent(const std::string& a_event, const RE::GFxValue* a_args, std::uint32_t a_count);  // true = it was one of ours

    // PaintSlotSliders.cpp (+ PaintSlotsChanged in RealMenu.h)
    void AddExpressionReset();  // UI thread, with RaceMenu's own script sliders (ExpressionReset.cpp)
    bool ExpressionResetEvent(const std::string& a_event, const RE::GFxValue* a_args, std::uint32_t a_count);  // true = it was that slider
    void AddPaintSlotSliders();  // UI thread, with RaceMenu's own script sliders
    bool PaintSlotEvent(const std::string& a_event, const RE::GFxValue* a_args, std::uint32_t a_count);  // true = it was one of ours

    // The menu's slider lists (SKSE GameMenus.h): one slider, and the sliders of one race (per sex).
    struct MenuSlider
    {
        float         min;            // 000
        float         max;            // 004
        float         value;          // 008
        float         interval;       // 00C
        std::uint64_t pad10;          // 010 filter flag, type
        const char*   name;           // 018
        char          callback[260];  // 020
        std::uint32_t index;          // 124 head parts: the number of the list
        std::uint32_t id;             // 128 its place in the race's sliders
        std::uint32_t pad12C;         // 12C
        float         applied;        // 130 the value put on last, FLT_MAX = none yet
        std::uint32_t pad134;         // 134
    };

    static_assert(sizeof(MenuSlider) == 0x138);

    struct MenuRaceSliders
    {
        RE::TESRace*             race;     // 00
        RE::BSTArray<MenuSlider> sliders;  // 08
        std::uint64_t            pad20;    // 20
    };

    static_assert(sizeof(MenuRaceSliders) == 0x28);

    // RealMenu.cpp
    void MenuJustOpened();  // UI thread, any RaceMenu
    std::int64_t OwnMenuAge();       // any thread: ms since the player's own RaceMenu opened; -1: not open
    void HeadFrame();       // NpcControls.cpp, each frame of RaceMenu: the head straight at first
    void MenuTouched();     // any thread: a slider, part, colour or preset was changed in it

    // EnhancerPicker.cpp
    void LendPickerSliders();  // UI thread, after AddUnisexParts (+ TakeBackPickerSliders in RealMenu.h)

    // UnisexParts.cpp
    void UnisexOpened();    // UI thread, RaceMenu has just opened: the options as they are now count until it closes
    void AddUnisexParts();  // UI thread, the panel was filled, before AddPartColourEntries
    int PartSliderRow(RE::BGSHeadPart::HeadPartType a_type);  // UI thread: the panel's row of RaceMenu's slider that picks that part; -1: it has none
    void UnisexFrame();     // each frame of RaceMenu: the sliders follow a part that was not picked in the menu (preset, undo)
    RE::BGSHeadPart* WornPart(RE::TESNPC* a_base, RE::BGSHeadPart::HeadPartType a_type);  // the main part of that type on the record, no extra piece
    bool MenuListsPart(RE::BGSHeadPart* a_part, RE::TESRace* a_race);  // MenuHooks.cpp: a_part is in the menu's list for a_race (sex aside)

    // ApplyLook.cpp
    void ClearRaceOverlay(RE::TESNPC* a_npc, std::string_view a_when);
    RE::TESNPC* TemplateOf(RE::TESNPC* a_npc);
    bool DetachTemplateFace(RE::Actor* a_actor, std::string_view a_why);
    void ReattachTemplateFace(RE::TESNPC* a_base, std::string_view a_why);
    void SkinToneFromTemplate(RE::Actor* a_npc, std::string_view a_why, bool a_pluginLook = false);
    bool RestorePresetParts(const std::string& a_path);
    void ResetLookSets();
    void SkinInto(nlohmann::ordered_json& a_root, const RaceSwitch::BodySkin& a_skin);
    RaceSwitch::BodySkin SkinFrom(const nlohmann::ordered_json& a_look);
    std::optional<float> HeightFrom(RE::Actor* a_npc, const nlohmann::ordered_json& a_preset);
    std::size_t ShownShapeInto(nlohmann::ordered_json& a_root, RE::Actor* a_actor, const std::string& a_race);
    void ReplacerLookInto(nlohmann::ordered_json& a_root);
    void ReplacerLookFrom(const std::string& a_path);
    void BodyColorFromLook(RE::Actor* a_npc, const std::string& a_name);
    void ErinPresetAfterReset(RE::ActorHandle a_actor, const std::string& a_preset, int a_ticks);
    void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why, int a_try, bool a_rebuild = false);
    void EraseOverlayParts(RE::TESNPC* a_npc, std::string_view a_who);
    std::size_t DropEmptyOverlayParts(RE::TESNPC* a_npc);
    void NewSkeletonForSex(RE::Actor* a_actor, std::string_view a_why);
    void NoteBodyBeforeImport(RE::Actor* a_npc, const std::string& a_name);
    void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why);
    bool ResetRemembered(RE::Actor* a_npc, const std::string& a_name, int a_wait = 0);
    void StartOwnLook(RE::Actor* a_actor, const std::string& a_name, const std::string& a_why);
    bool LeaveTurns(const std::string& a_name);
    std::string LookNotOn(RE::Actor* a_npc, bool a_going);
    void WatchForMissedLooks();
    void SetUpLookFolders();
    void SetUpFollowerFolder();
    void FindOwnLooks();

    // LooksAndSaves.cpp
    RE::TESNPC* NpcOfOwner(const std::string& a_owner);
    FollowerEdit FollowerEditOf(const std::string& a_preset);

    // LookList.cpp
    bool LfSaved(const std::pair<std::string, std::string>& a_presets);
    const char* PartTypeName(RE::BGSHeadPart::HeadPartType a_type);
    std::string SuffixOfNpc(RE::TESNPC* a_npc);
    std::string OwnStemOfNpc(RE::TESNPC* a_npc);
    bool LookKeptOff(RE::Actor* a_actor);

    // ResetNpc.cpp
    void ReapplyLook(RE::Actor* a_npc, const std::string& a_preset);
    bool SetRecordRace(RE::TESNPC* a_npc, RE::TESRace* a_race, std::string_view a_why);

    // Followers.cpp
    void SetErinSkin(RE::NiPointer<RE::Actor> a_npc, std::int32_t a_number);
    std::string ErinSkinId(std::int32_t a_number, bool a_female);
    std::unordered_map<RE::FormID, std::pair<std::string, std::string>> LfFollowers();
    std::string LfField(RE::Actor* a_npc, const char* a_field);
    std::string LfErinPreset(RE::Actor* a_npc);
    void KeepLfRace(RE::Actor* a_npc, const std::string& a_preset);
    std::string ExtraLookName(RE::Actor* a_npc);
    bool LfLookFollow(RE::Actor* a_npc);
    void LfLookAfterDone(RE::Actor* a_npc);
    RE::BGSHeadPart* ErinRealPart(RE::BGSHeadPart* a_part);
    void ForgetFollowerBodies();

    // PlayerLook.cpp
    void PlayerPresetParts();
    void ForgetPlayerLooks();
    void KeepPlayerLook(const std::string& a_name);
    void KeepOwnFace(const std::string& a_path);
    void OwnFaceAfterLoad(const std::string& a_path, bool a_ok);
    bool PlayerLookFits(const std::shared_ptr<PlayerLook>& a_look);
    const BakedTextures* PlayerTextures();
    void PlayerHorns(bool a_hide);
    void PlayerOwnTint();
    void KeepPlayerOwnEye(RE::PlayerCharacter* a_player);
    void PlayerLookIntoPreset(const std::string& a_path);
    void PlayerShapeIsOn(RE::NiExtraData* a_fod);
    void PlayerEyesOnSwap(int a_tries);
    void PlayerLookFollow();
    void PlayerComplexionPicked(bool a_detailOnly);
    void PlayerLookFrom(const std::string& a_path);

    // RaceMenu's extra face sliders (skee 'custom' morphs) of a look file's JSON: returns its Expressions (EXPR*), name
    // -> value (non-zero only). a_others: set to whether it has another non-zero extra slider (those need a runtime head).
    template <class Json>
    std::vector<std::pair<std::string, float>> ExpressionsIn(const Json& a_root, bool* a_others)
    {
        std::vector<std::pair<std::string, float>> out;
        if (a_others) {
            *a_others = false;
        }
        if (!a_root.is_object() || !a_root.contains("morphs") || !a_root["morphs"].is_object() || !a_root["morphs"].contains("custom") ||
            !a_root["morphs"]["custom"].is_array()) {
            return out;
        }
        for (const auto& m : a_root["morphs"]["custom"]) {
            if (!m.is_object() || !m.contains("name") || !m["name"].is_string() || !m.contains("value") || !m["value"].is_number()) {
                continue;
            }
            const auto name = m["name"].template get<std::string>();
            const auto value = m["value"].template get<float>();
            if (std::fabs(value) <= 0.001f) {
                continue;
            }
            if (value > 0.0f && Lower(name).starts_with("expr")) {
                out.emplace_back(name, value);
            } else if (a_others) {
                *a_others = true;
            }
        }
        return out;
    }

    // g_extraFace from a look file's JSON.
    template <class Json>
    void NoteExtraFace(const Json& a_root)
    {
        bool others = false;
        ExpressionsIn(a_root, &others);
        g_extraFace = others;
    }

    // The form of a FormKey string (null if not found).
    template <class T>
    T* FormOfKey(const std::string& a_key)
    {
        const auto bar = a_key.find('|');
        if (bar == std::string::npos) {
            return nullptr;
        }
        const auto local = static_cast<RE::FormID>(std::strtoul(a_key.c_str() + bar + 1, nullptr, 16));
        return RE::TESDataHandler::GetSingleton()->LookupForm<T>(LocalIdIn(a_key.substr(0, bar), local), a_key.substr(0, bar));
    }

    // ---- Hooks and watchers another file installs ----

    // SKSE's NiNodeUpdate (sent after an actor's 3D update, e.g. Done's DoReset3D) -> KeepDoneTint, FreshTintAfterBuild.
    class DoneTintSink : public RE::BSTEventSink<SKSE::NiNodeUpdateEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const SKSE::NiNodeUpdateEvent* a_event, RE::BSTEventSource<SKSE::NiNodeUpdateEvent>*) override
        {
            auto actor = a_event && a_event->reference ? a_event->reference->As<RE::Actor>() : nullptr;
            bool held = false;
            if (actor) {
                FreshTintAfterBuild(actor->GetFormID());
                std::lock_guard lock(g_doneTintLock);
                held = g_doneTint && actor->GetFormID() == g_doneTintActor;
            }
            if (held) {
                const auto id = actor->GetFormID();
                SKSE::GetTaskInterface()->AddTask([id]() {
                    KeepDoneTint(RE::TESForm::LookupByID<RE::Actor>(id), "3D updated");
                });
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // An NPC with an own preset gets it on her first 3D load after each game load (skee's mapped preset and
    // her body colour are not in the save game). Not during a session.
    class OwnLookSink : public RE::BSTEventSink<RE::TESObjectLoadedEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
        {
            if (!a_event || !a_event->loaded || g_active) {
                return RE::BSEventNotifyControl::kContinue;
            }
            AdoptLater(RE::TESForm::LookupByID<RE::Actor>(a_event->formID));  // a patcher's actor-load look
            {
                std::lock_guard lock(g_ownLookLock);
                if (g_ownLookFiles.empty()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
            }
            auto       actor = RE::TESForm::LookupByID<RE::Actor>(a_event->formID);
            const auto name = OwnPresetName(actor);
            if (name.empty()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            {
                std::lock_guard lock(g_ownLookLock);
                if (!g_ownLookFiles.contains(OwnStem(name))) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (g_ownLookApplied.contains(name)) {
                    SKSE::GetTaskInterface()->AddTask([h = actor->GetHandle()]() { EyesAfterReload(h, 40); });
                    return RE::BSEventNotifyControl::kContinue;
                }
            }
            if (ResetRemembered(actor, name)) {
                return RE::BSEventNotifyControl::kContinue;
            }
            StartOwnLook(actor, name, "3D loaded");
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    struct WeightNeckMorph
    {
        static void Thunk(void* a_faceNode, std::uint32_t a_type, std::uint32_t a_arg, float a_delta)
        {
            if (!g_active) {
                Original(a_faceNode, a_type, a_arg, a_delta);
                return;
            }
            auto npc = SessionNpc();
            auto base = npc ? npc->GetActorBase() : nullptr;
            if (!a_faceNode || !base) {
                RebuildLater("Weight", false);  // no face node: the old way
                return;
            }
            const float now = base->weight / 100.0f;  // the handler wrote the new weight already (slider * 100)
            const float delta = (a_delta >= -1.0f && a_delta <= 1.0f) ? a_delta : g_neckWeight - now;  // menu's if sane
            g_neckWeight = now;
            const auto start = std::chrono::steady_clock::now();
            Original(a_faceNode, a_type, a_arg, delta);
            const auto mid = std::chrono::steady_clock::now();
            FaceNodeUpdate(a_faceNode);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            ++g_neckSteps;
            g_neckMs += ms;
            g_neckMaxMs = std::max(g_neckMaxMs, ms);
            g_neckRefreshMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mid).count();
            static int logged = 0;
            if (logged < 5) {
                ++logged;
                logger::info("RealMenu: Weight {:.2f} - neck morph {:.3f} (menu's {:.3f}) shown live on its face (no rebuild, first 5 logged)",
                    now, delta, a_delta);
            }
            SyncFaceLater();  // weight into skee's preset in memory too
            // 0.5.74 diagnostic (user video 2026-12-11 02-17-52, Claude's screenshots: the body goes paler for about 1 s after
            // a Weight step, then back): its body shader colours 0.1 / 0.5 / 1.5 s after the first step of a burst
            static auto lastDump = std::chrono::steady_clock::time_point{};
            if (const auto t = std::chrono::steady_clock::now(); t - lastDump > std::chrono::seconds(3)) {
                lastDump = t;
                for (const int after : { 100, 500, 1500 }) {
                    SkinTrace::Dump3DLater(npc->GetHandle(), std::format("{:.1f} s after a Weight step", after / 1000.0), after);
                }
            }
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // The RaceMenu camera's height for the session NPC. The game aims at the actor's feet + 122.2 (128 x an ini value) x the
    // height of its RACE (95C740, made at the open and at each race / sex change); the NPC's own height, the actor's scale,
    // RaceMenu's Height slider (it scales the bone "NPC", everything above the feet) and high heels (they lift that bone)
    // are not in it. 95C550 (camera move,
    // out = xyz + rotation) gives the place each frame: the missing part goes on top.
    struct MenuCameraHeight
    {
        static void Thunk(void* a_move, float* a_out)
        {
            g_move = static_cast<std::byte*>(a_move);
            SwapSpots(g_move);
            Original(a_move, a_out);
            if (a_out) {
                a_out[0] += g_side.x;
                a_out[1] += g_side.y;
                a_out[2] += g_side.z + Offset();
            }
        }

        // One of the menu's two camera spots (close / far): place + rotation.
        using Spot = std::array<float, 7>;

        // A camera move under way that ends (or starts) at a spot from before MakeSpotsAgain goes to the new one.
        static bool SwapSpots(std::byte* a_move)
        {
            bool any = false;
            for (const auto& [was, now] : g_newSpots) {
                for (const std::size_t at : { 0x4, 0x20 }) {
                    if (was != now && std::memcmp(a_move + at, was.data(), 3 * sizeof(float)) == 0) {
                        std::memcpy(a_move + at, now.data(), sizeof(Spot));
                        any = true;
                    }
                }
            }
            return any;
        }

        static inline std::array<std::pair<Spot, Spot>, 2> g_newSpots{};  // before, after; the same = nothing to swap

        static inline bool         g_opening = true;  // the player's menu has not placed its camera yet
        static inline bool         g_byEyes = false;  // ... and took the way of MenuCameraEyes
        static inline std::optional<RE::NiPoint3> g_eyes;  // where the player's eyes were then, if the aim is at them
        static inline RE::NiPoint3 g_side{};          // opened in first person: from the game's aim to the head shown (AimAtShownHead)

        static inline RE::NiPoint3 g_sideGoal{};      // opened in third person: where g_side glides to (EaseSide)
        static inline std::array<CameraEase::Axis, 3> g_sideMove{};

        // g_side at a_side at once, no glide under way.
        static void SetSide(const RE::NiPoint3& a_side)
        {
            g_side = g_sideGoal = a_side;
            g_sideMove = { { { a_side.x, 0.0f }, { a_side.y, 0.0f }, { a_side.z, 0.0f } } };
        }

        // What the offset belongs to: an NPC session, or the player's own RaceMenu.
        static std::uint32_t Session() { return g_active.load() ? g_session.load() : kPlayerMenu; }

        // What RaceMenu's Height slider makes of the actor: the scale of its bone "NPC". While its 3D is being rebuilt: the last one.
        static float BoneScale(RE::Actor* a_actor, std::uint32_t a_session)
        {
            if (a_session != g_boneSession) {
                g_boneSession = a_session;
                g_boneScale = 1.0f;
            }
            static const RE::BSFixedString name("NPC");
            const auto                     root = a_actor->Get3D(false);
            const auto                     bone = root ? root->GetObjectByName(name) : nullptr;
            if (bone && bone != root && std::isfinite(bone->local.scale) && bone->local.scale > 0.0f) {
                g_boneScale = bone->local.scale;
            }
            return g_boneScale;
        }

        // How far high heels lift the actor: the height of its bone "NPC". While its 3D is rebuilt that is 0 for some frames, so
        // a new value counts once it stays for a moment (the first one of a session at once).
        static float Lift(RE::Actor* a_actor, std::uint32_t a_session)
        {
            static const RE::BSFixedString name("NPC");
            const bool                     first = a_session != g_liftSession;
            if (first) {
                g_lift = g_liftNew = 0.0f;
            }
            const auto root = a_actor->Get3D(false);
            const auto bone = root ? root->GetObjectByName(name) : nullptr;
            if (!bone || bone == root) {
                return g_lift;
            }
            const float now = bone->local.translate.z * root->local.scale;
            if (!std::isfinite(now) || std::abs(now) > 60.0f) {
                return g_lift;
            }
            g_liftSession = a_session;
            const auto time = std::chrono::steady_clock::now();
            if (first) {
                g_lift = g_liftNew = now;
            } else if (std::abs(now - g_liftNew) > 0.05f) {
                g_liftNew = now;
                g_liftSince = time;
            } else if (g_lift != g_liftNew && time - g_liftSince > std::chrono::milliseconds(250)) {
                g_lift = g_liftNew;
            }
            return g_lift;
        }

        // The camera's whole height change now.
        static float Offset() { return Height() + PlayerSlider(); }

        // The player's own RaceMenu has just aimed its camera: at the head as it is (the Height slider in it already), or, with the height of an
        // NPC's preset, above the feet.
        static void PlayerAimed()
        {
            const auto player = RE::PlayerCharacter::GetSingleton();
            g_aimedScale = !player || Height() != 0.0f ? 1.0f : BoneScale(player, kPlayerMenu);
        }

        // The player's own RaceMenu: what its Height slider, also one a preset moves, has changed since the camera was aimed.
        static float PlayerSlider()
        {
            const auto player = RE::PlayerCharacter::GetSingleton();
            const auto race = player ? player->GetRace() : nullptr;
            const auto base = player ? player->GetActorBase() : nullptr;
            if (Session() != kPlayerMenu || !race || !base) {
                return 0.0f;
            }
            const float changed = BoneScale(player, kPlayerMenu) - g_aimedScale;
            if (std::abs(changed) < 0.005f) {
                return 0.0f;
            }
            return kHeadHeight * race->data.height[base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale] * changed;
        }

        // The height change for the session's actor, or for the player with the height of an NPC's preset (0 if none).
        static float Height()
        {
            const auto      session = Session();
            auto            npc = session == kPlayerMenu ? RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton()) : SessionNpc();
            auto            base = npc ? npc->GetActorBase() : nullptr;
            if (session == kPlayerMenu && !RaceSwitch::PresetHeight(base)) {
                g_madeIn = session;
                g_offset = 0.0f;
                return 0.0f;
            }
            auto race = npc ? npc->GetRace() : nullptr;
            if (!base || !race) {
                return session == g_madeIn ? g_offset : 0.0f;
            }
            const float raceHeight = race->data.height[base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale];
            const float slider = session == kPlayerMenu ? 1.0f : BoneScale(npc.get(), session);
            const float own = static_cast<float>(npc->GetReferenceRuntimeData().refScale) / 100.0f * base->height * slider;
            const float lift = Lift(npc.get(), session);
            const float offset = (std::abs(own - 1.0f) >= 0.005f ? kHeadHeight * raceHeight * (own - 1.0f) : 0.0f) + lift;
            if (session != g_madeIn || std::abs(offset - g_offset) > 0.01f) {
                logger::info("RealMenu: menu camera for {} - race height {:.3f} (in the game's aim), its own {:.3f} (Height slider {:.2f}), heels {:.1f}: camera height {:+.1f}",
                    npc->GetDisplayFullName(), raceHeight, own, slider, lift, offset);
            }
            g_madeIn = session;
            g_offset = offset;
            return g_offset;
        }

        // The game's camera move data (null: not known yet): +4 from point, +0x20 to point, +0x44 = the move is over and
        // the camera is not placed any more.
        static std::byte* Move() { return Addr::IsSE() ? reinterpret_cast<std::byte*>(Addr::Here(0x2F4E800)) : g_move; }

        static constexpr std::uint32_t kPlayerMenu = 0xFFFFFFFF;
        static constexpr float         kHeadHeight = 122.24f;  // the game's aim above the feet at race height 1
        static inline void (*Original)(void*, float*) = nullptr;
        static inline std::byte*    g_move = nullptr;
        static inline std::uint32_t g_madeIn = 0;  // the session (g_session) the offset was made in
        static inline float         g_offset = 0.0f;
        static inline std::uint32_t g_boneSession = 0;  // the session g_boneScale is from
        static inline float         g_boneScale = 1.0f;
        static inline float         g_aimedScale = 1.0f;  // the player's Height slider as the camera was aimed
        static inline std::uint32_t g_liftSession = 0;  // the session g_lift is from
        static inline float         g_lift = 0.0f;
        static inline float         g_liftNew = 0.0f;   // seen since g_liftSince, not used yet
        static inline std::chrono::steady_clock::time_point g_liftSince{};
    };
}
