#pragma once

// RaceSwitch\Internal.h - what RaceSwitch.cpp and the files in RaceSwitch\ share: types, state, and in which file each function is.
// Only they include it; the rest of the plugin uses RaceSwitch.h.

#include "RaceSwitch.h"
#include "SkeeTransform.h"

#include "Addr.h"
#include "ColourStore.h"
#include "ColourStoreCore.h"
#include "GlobalLooks.h"
#include "GlobalLooksCore.h"
#include "HairPos.h"
#include "Hotkey.h"

#include "LookFiles.h"
#include "LookPack.h"
#include "LookPackCore.h"
#include "Papyrus.h"
#include "PartColours.h"
#include "MeshBones.h"
#include "PlainHair.h"
#include "Probe.h"
#include "RaceList.h"
#include "RealMenu.h"
#include "Skee.h"
#include "Status.h"
#include "Teleport.h"
#include "SkinTrace.h"

#include <MinHook.h>
#include <Windows.h>

#include <charconv>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <fstream>
#include <optional>
#include <set>
#include <thread>

namespace RaceSwitch
{
    // One actor's race + sex.
    struct Key
    {
        RE::FormID ref = 0;
        RE::FormID race = 0;
        bool       female = false;
        auto       operator<=>(const Key&) const = default;
    };

    // skee's IBodyMorphInterface::MorphValueVisitor.
    class IMorphValueVisitor
    {
    public:
        virtual void Visit(RE::TESObjectREFR* a_ref, const char* a_name, const char* a_key, float a_value) = 0;
    };

    // skee's IBodyMorphInterface (IPluginInterface first), up to ApplyBodyMorphs.
    class IBodyMorph
    {
    public:
        virtual ~IBodyMorph() = default;
        virtual std::uint32_t GetVersion() = 0;
        virtual void          Revert() = 0;
        virtual void          SetMorph(RE::TESObjectREFR* a_ref, const char* a_name, const char* a_key, float a_value) = 0;
        virtual float         GetMorph(RE::TESObjectREFR* a_ref, const char* a_name, const char* a_key) = 0;
        virtual void          ClearMorph(RE::TESObjectREFR* a_ref, const char* a_name, const char* a_key) = 0;
        virtual float         GetBodyMorphs(RE::TESObjectREFR* a_ref, const char* a_name) = 0;
        virtual void          ClearBodyMorphNames(RE::TESObjectREFR* a_ref, const char* a_name) = 0;
        virtual void          VisitMorphs(RE::TESObjectREFR* a_ref, void* a_visitor) = 0;
        virtual void          VisitKeys(RE::TESObjectREFR* a_ref, const char* a_name, void* a_visitor) = 0;
        virtual void          VisitMorphValues(RE::TESObjectREFR* a_ref, IMorphValueVisitor& a_visitor) = 0;
        virtual void          ClearMorphs(RE::TESObjectREFR* a_ref) = 0;
        virtual void          ApplyVertexDiff(RE::TESObjectREFR* a_ref, RE::NiAVObject* a_root, bool a_erase) = 0;
        virtual void          ApplyBodyMorphs(RE::TESObjectREFR* a_ref, bool a_deferUpdate) = 0;
    };

    // skee's IOverrideInterface (IPluginInterface first, RaceMenu 0.4.20 = version 2), up to
    // RemoveAllNodeOverridesByReference (slot 26). Unused slots are placeholders - only the order matters.
    class IOverride
    {
    public:
        class GetVariant
        {
        public:
            virtual void Int(std::int32_t a_value) = 0;
            virtual void Float(float a_value) = 0;
            virtual void String(const char* a_value) = 0;
            virtual void Bool(bool a_value) = 0;
            virtual void TextureSet(const RE::BGSTextureSet* a_value) = 0;
        };
        class SetVariant
        {
        public:
            enum class Type
            {
                kNone,
                kInt,
                kFloat,
                kString,
                kBool,
                kTextureSet
            };
            virtual Type               GetType() = 0;
            virtual std::int32_t       Int() = 0;
            virtual float              Float() = 0;
            virtual const char*        String() = 0;
            virtual bool               Bool() = 0;
            virtual RE::BGSTextureSet* TextureSet() = 0;
        };
        virtual ~IOverride() = default;
        virtual std::uint32_t GetVersion() = 0;
        virtual void          Revert() = 0;
        virtual void          Armor03() = 0;  // HasArmorAddonNode .. RemoveAllArmorOverridesByNode (slots 3-16)
        virtual void          Armor04() = 0;
        virtual void          Armor05() = 0;
        virtual void          Armor06() = 0;
        virtual void          Armor07() = 0;
        virtual void          Armor08() = 0;
        virtual void          Armor09() = 0;
        virtual void          Armor10() = 0;
        virtual void          Armor11() = 0;
        virtual void          Armor12() = 0;
        virtual void          Armor13() = 0;
        virtual void          Armor14() = 0;
        virtual void          Armor15() = 0;
        virtual void          Armor16() = 0;
        virtual bool          HasNodeOverride(RE::TESObjectREFR*, bool, const char*, std::uint16_t, std::uint8_t) = 0;
        virtual void          AddNodeOverride(RE::TESObjectREFR*, bool a_female, const char* a_node, std::uint16_t a_key, std::uint8_t a_index, SetVariant&) = 0;
        virtual bool          GetNodeOverride(RE::TESObjectREFR*, bool a_female, const char* a_node, std::uint16_t a_key, std::uint8_t a_index, GetVariant&) = 0;
        virtual void          RemoveNodeOverride(RE::TESObjectREFR*, bool a_female, const char* a_node, std::uint16_t a_key, std::uint8_t a_index) = 0;
        virtual void          Node21() = 0;  // SetNodeProperties .. RemoveAllNodeOverrides (slots 21-25)
        virtual void          Node22() = 0;
        virtual void          Node23() = 0;
        virtual void          Node24() = 0;
        virtual void          Node25() = 0;
        virtual void          RemoveAllNodeOverridesByReference(RE::TESObjectREFR* a_ref) = 0;
        virtual void          Node27() = 0;  // RemoveAllNodeOverridesByNode
        virtual bool          HasSkinOverride(RE::TESObjectREFR*, bool, bool, std::uint32_t, std::uint16_t, std::uint8_t) = 0;
        virtual void          AddSkinOverride(RE::TESObjectREFR*, bool a_female, bool a_first, std::uint32_t a_slots, std::uint16_t a_key, std::uint8_t a_index, SetVariant&) = 0;
        virtual bool          GetSkinOverride(RE::TESObjectREFR*, bool a_female, bool a_first, std::uint32_t a_slots, std::uint16_t a_key, std::uint8_t a_index, GetVariant&) = 0;
        virtual void          RemoveSkinOverride(RE::TESObjectREFR*, bool a_female, bool a_first, std::uint32_t a_slots, std::uint16_t a_key, std::uint8_t a_index) = 0;
    };

    // One override value, read from skee and given back to it.
    class OverrideValue : public IOverride::GetVariant, public IOverride::SetVariant
    {
    public:
        void Int(std::int32_t a_v) override { value = a_v; }
        void Float(float a_v) override { value = a_v; }
        void String(const char* a_v) override { value = std::string(a_v ? a_v : ""); }
        void Bool(bool a_v) override { value = a_v; }
        void TextureSet(const RE::BGSTextureSet* a_v) override { value = const_cast<RE::BGSTextureSet*>(a_v); }

        Type                GetType() override { return static_cast<Type>(value.index()); }  // the variant's order is Type's
        std::int32_t        Int() override { return std::get<std::int32_t>(value); }
        float               Float() override { return std::get<float>(value); }
        const char*         String() override { return std::get<std::string>(value).c_str(); }
        bool                Bool() override { return std::get<bool>(value); }
        RE::BGSTextureSet*  TextureSet() override { return std::get<RE::BGSTextureSet*>(value); }

        std::variant<std::monostate, std::int32_t, float, std::string, bool, RE::BGSTextureSet*> value;
    };

    // skee's IOverlayInterface (version 2), up to RevertHeadOverlays (slot 9). Its last bool is named
    // "defer" in the header but is "immediate" in skee's code: false = queued SKSE task.
    class IOverlay
    {
    public:
        virtual ~IOverlay() = default;
        virtual std::uint32_t GetVersion() = 0;
        virtual void          Revert() = 0;
        virtual bool          HasOverlays(RE::TESObjectREFR* a_ref) = 0;
        virtual void          AddOverlays(RE::TESObjectREFR* a_ref, bool a_immediate) = 0;
        virtual void          RemoveOverlays(RE::TESObjectREFR* a_ref, bool a_immediate) = 0;
        virtual void          RevertOverlays(RE::TESObjectREFR* a_ref, bool a_resetDiffuse, bool a_immediate) = 0;
        virtual void          RevertOverlay(RE::TESObjectREFR*, const char*, std::uint32_t, std::uint32_t, bool, bool) = 0;
        virtual void          EraseOverlays(RE::TESObjectREFR* a_ref, bool a_immediate) = 0;
        virtual void          RevertHeadOverlays(RE::TESObjectREFR* a_ref, bool a_resetDiffuse, bool a_immediate) = 0;
    };

    // Mu Skeleton Editor's skee transform key. SOFTBODY's MuSE config puts the Softbody breast bones (Soft_*) on
    // skeletons without them as new nodes (position / rotation = the whole bone). skee keeps transforms per actor +
    // sex, not per race, and draws "skeleton's own transform x every key": on SOFTBODY's Erin skeleton, which has
    // those bones already, the old race's MUSE keys doubled them (live 2026-11-19: 76 of 97 at 2x) = huge chest.
    constexpr const char* kMuseKey = "MUSE";

    // One body slider value (name, key, value).
    struct MorphValue
    {
        std::string name;
        std::string key;
        float       value = 0.0f;
    };

    // Collects every body slider value of an actor.
    class MorphCollector : public IMorphValueVisitor
    {
    public:
        void Visit(RE::TESObjectREFR*, const char* a_name, const char* a_key, float a_value) override
        {
            values.push_back({ a_name ? a_name : "", a_key ? a_key : "", a_value });
        }
        std::vector<MorphValue> values;
    };

    // Bone sizes / places as drawn.
    using Scales = std::map<std::string, float>;  // node name -> drawn local scale (third person 3D)
    using Positions = std::map<std::string, RE::NiPoint3>;  // CME node name -> drawn local position

    // RaceMenu Undo: a whole look as it was.
    struct UndoLook
    {
        Key         key;
        std::string file;
        Scales      scales;
        Positions   positions;
    };

    // RaceMenu Undo: one finished change (a slider step, several sliders at once, a Sculpt action, or a look before + after).
    struct UndoEntry
    {
        bool        slider = false;
        std::string callback;  // slider: the panel's callbackName
        double      sliderId = 0.0;
        double      before = 0.0;
        double      after = 0.0;
        UndoLook    lookBefore;  // look change
        UndoLook    lookAfter;
        bool        sculpt = false;  // a Sculpt tab action - skee's own undo stack index (undo = GoToAction(id - 1))
        int         sculptId = 0;
        std::vector<UndoEntry> sliders;  // several sliders moved at once (SlidersToZero): one step
    };

    using util::Hex;  // shared: include/Util.h

    // The New
    // Gentleman keeps its choices per NPC as keywords - size TheNewGentleman.esp 0xFE1-0xFE5 (category 0-4), addon
    // "TNG_ActorAddnUser:NN" (user pick, NN = TNG's master addon index for her sex) / "..Auto:NN" (TNG's own pick),
    // 0xFF4 = no genitals - and sets them through TNG_PapyrusUtil.SetActorSize / SetActorAddon (-2 = TNG's default,
    // -1 = none, else the index in GetActorAddons' list after its 2 menu entries). A race + sex look now keeps them.
    struct TngLook
    {
        int size = -2;   // 0-4, -2 = no own size (TNG's default)
        int addon = -2;  // >= 0 = user pick (master index), -1 = none, -2 = TNG's own pick
    };

    // RaceSwitch.cpp
    extern IBodyMorph* g_bodyMorph;
    extern INiTransform* g_transform;
    extern IOverride* g_override;
    extern IOverlay* g_overlay;
    extern bool g_paintsV1;
    extern std::mutex g_lock;
    extern std::set<Key> g_saved;
    extern std::optional<Key> g_pending;
    extern std::set<std::string> g_files;
    extern std::atomic<int> g_ticket;
    extern std::set<std::pair<RE::FormID, RE::FormID>> g_oldKeptRaces;
    extern std::set<Key> g_startSaved;
    extern std::map<Key, Scales> g_startScales;
    extern std::map<Key, Positions> g_startPositions;
    extern std::map<Key, RealMenu::HeadNow> g_startHeads;
    extern std::map<Key, std::string> g_startErin;
    extern std::optional<Key> g_resetTo;
    extern std::optional<Key> g_openKey;
    extern std::atomic<bool> g_undoing;
    extern std::atomic<bool> g_leftByUndo;
    Scales ScalesOf(RE::Actor* a_actor);
    Positions PositionsOf(RE::Actor* a_actor);
    void PendScales(const Key& a_key, const Scales& a_want, const Positions& a_pos);
    void SettleScales(RE::Actor* a_actor, const Key& a_key);
    bool Settled(const Key& a_key);
    RE::NiPointer<RE::Actor> Target();
    std::optional<Key> KeyOf(RE::Actor* a_actor);
    std::string KeyText(const Key& a_key);
    std::string FileTints(const std::string& a_name);
    void InOneSecond(std::function<void()> a_fn);
    // Main thread: a_want (+ a_pos) onto the actor's drawn skeleton (+ 3D update). a_what: log text.
    void ApplyScales(const Key& a_key, int a_ticket, const Scales& a_want, const Positions& a_pos, std::string_view a_what);
    void RedrawMovedNodes(const Key& a_key, int a_ticket, const std::set<std::string>& a_nodes, std::string_view a_what);
    bool LoadThroughMenu(const std::string& a_name);
    std::filesystem::path JslotPath(const std::string& a_name);
    void DropWrongHeadTexture(RE::Actor* a_actor, const std::string& a_name);
    bool RaceMenuTransformKey(std::string_view a_key);
    bool BodyShapeMorphKey(std::string_view a_key);
    bool ThirdPerson(const nlohmann::ordered_json& a_entry);
    void StartLookLater(std::optional<Key> a_key, int a_ticket, int a_ms, std::string a_when);
    void TakeOffOldPaints(RE::Actor* a_actor);

    // RaceSwitch\TheNewGentleman.cpp
    void WriteTng(RE::Actor* a_actor, const std::string& a_name);
    // Main thread: a_actor's TNG choices read now; what it gives writes them into a look, on any thread.
    std::function<void(nlohmann::ordered_json&)> TngIntoLook(RE::Actor* a_actor);
    std::optional<TngLook> TngOfFile(const std::string& a_name);
    void TngPreCover(RE::Actor* a_actor);
    void TngRecheckLater(RE::ActorHandle a_actor, int a_ms, std::string a_why);
    void ApplyTngIfCurrent(const Key& a_key, int a_ticket, const std::optional<TngLook>& a_tng, std::string a_why);

    // RaceSwitch\Erin.cpp
    bool IsErinRace(RE::FormID a_race);
    void ErinPresetLater(const Key& a_key, int a_ticket, bool a_savedLook);
    void StartErinLater(const Key& a_key, int a_ticket);

    // RaceSwitch\SaveRecords.cpp
    bool ReadFileBytes(const std::string& a_path, std::string& a_out);
    bool WriteFileBytes(const std::string& a_path, const std::string& a_bytes);
    extern std::atomic<bool> g_saveWritten;

    // RaceSwitch\MenuSwitch.cpp
    bool CallMenu(const char* a_name, std::initializer_list<RE::GFxValue> a_params);
    bool ChangeRaceThroughMenu(RE::FormID a_race, std::string_view a_why);

    // RaceSwitch\Undo.cpp
    extern std::vector<UndoEntry> g_undo;
    extern int g_undoAt;
    extern std::optional<UndoEntry> g_undoOpen;
    extern std::atomic<int> g_editTick;
    extern std::atomic<bool> g_undoApplying;
    extern std::atomic<bool> g_undoBusy;
    extern std::atomic<int> g_undoGo;
    extern std::atomic<int> g_undoQueue;
    void DropFiles(const UndoEntry& a_entry);
    void NoteLookChange(std::string_view a_what, int a_quietMs);

    // RaceSwitch\BodyLooks.cpp
    std::pair<std::size_t, std::size_t> RaceMenuDataLeft(RE::Actor* a_actor, bool a_female);
    std::pair<std::size_t, std::size_t> TakeOffTransforms(RE::Actor* a_actor, bool a_female, bool (*a_match)(std::string_view), bool a_redraw = true);
    std::set<std::string> TakeRaceMenuKeys(RE::Actor* a_actor, bool a_before, bool a_now);
    // With RaceMenu 0.4.16 (no usable NiTransform interface), through its script functions.
    std::set<std::pair<std::string, std::string>> OldTransformKeys(RE::Actor* a_actor, bool a_firstPerson, bool a_female, bool (*a_match)(std::string_view));
    void UpdateOldNode(RE::Actor* a_actor, bool a_firstPerson, bool a_female, const std::string& a_node);
}
