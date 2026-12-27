// RaceSwitch - 0.4.119: each race + sex keeps its own look while RaceMenu is open (user plan 2026-11-16, "only while
// the menu is open" 2026-11-18). Traced 2026-11-18 (re-notes "Race change"): the menu's Scaleform callbacks ChangeRace
// (952130) and ChangeSex (952380) change "the player" (in a RaceMenu NPC session: her, through RealMenu's redirects);
// the game then reloads the sliders, but RaceMenu's own data (head parts on a sex change, body morphs, scales,
// overlays, colours) carries over to the new race / sex (video 21-25-36: the male's beard on a female Imperial UBE).
// Before each change the actor's look is saved with skee's own save (one file per actor + race + sex); when the change
// lands on a race + sex saved earlier in this menu session, that file is loaded back through RaceMenu's own preset load
// (the Load button's steps - the way that kept makeup right in RaceMenu Race Change Fix 0.3.x). 0.4.121: a first
// visit gets the race's defaults (CleanFirstVisit: the look now minus the old race + sex's RaceMenu data).

#include "RaceSwitch.h"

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
    namespace
    {
        constexpr std::uintptr_t kChangeRace = 0x952130;  // RaceSexMenu "ChangeRace" callback (FxDelegateArgs&)
        constexpr const char*    kChangeRaceBytes = "488bc455488d68a1";
        constexpr std::uintptr_t kChangeSex = 0x952380;  // RaceSexMenu "ChangeSex" callback (FxDelegateArgs&)
        constexpr const char*    kChangeSexBytes = "40574883ec5048c7";

        // One actor's race + sex.
        struct Key
        {
            RE::FormID ref = 0;
            RE::FormID race = 0;
            bool       female = false;
            auto       operator<=>(const Key&) const = default;
        };

        // skee's plugin interfaces (SKSE64Plugins skee64\IPluginInterface.h, RaceMenu 0.4.20; same order, only
        // the calls used here and the ones before them). Got once through skee's interface exchange message.
        constexpr std::uint32_t kSkeeExchange = 0x9E3779B9;

        // skee's InterfaceExchangeMessage: skee writes its interface map into it.
        struct SkeeExchange
        {
            void* map = nullptr;
        };

        // skee's IInterfaceMap.
        class ISkeeMap
        {
        public:
            virtual void* QueryInterface(const char* a_name) = 0;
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

        IBodyMorph* g_bodyMorph = nullptr;  // null: skee not found / other version - body sliders not taken off

        // skee's INiTransformInterface (IPluginInterface first), up to UpdateNodeTransforms (all of it).
        class INiTransform
        {
        public:
            struct Position
            {
                float x, y, z;
            };
            struct Rotation
            {
                float heading, attitude, bank;
            };
            // skee's NodeVisitor: one call per node + key + component.
            class NodeVisitor
            {
            public:
                virtual bool VisitPosition(const char* a_node, const char* a_key, Position& a_position) = 0;
                virtual bool VisitRotation(const char* a_node, const char* a_key, Rotation& a_rotation) = 0;
                virtual bool VisitScale(const char* a_node, const char* a_key, float a_scale) = 0;
                virtual bool VisitScaleMode(const char* a_node, const char* a_key, std::uint32_t a_mode) = 0;
            };
            using Ref = RE::TESObjectREFR*;
            virtual ~INiTransform() = default;
            virtual std::uint32_t GetVersion() = 0;
            virtual void          Revert() = 0;
            virtual bool          HasNodeTransformPosition(Ref, bool, bool, const char*, const char*) = 0;
            virtual bool          HasNodeTransformRotation(Ref, bool, bool, const char*, const char*) = 0;
            virtual bool          HasNodeTransformScale(Ref, bool, bool, const char*, const char*) = 0;
            virtual bool          HasNodeTransformScaleMode(Ref, bool, bool, const char*, const char*) = 0;
            virtual void          AddNodeTransformPosition(Ref, bool, bool, const char*, const char*, Position&) = 0;
            virtual void          AddNodeTransformRotation(Ref, bool, bool, const char*, const char*, Rotation&) = 0;
            virtual void          AddNodeTransformScale(Ref, bool, bool, const char*, const char*, float) = 0;
            virtual void          AddNodeTransformScaleMode(Ref, bool, bool, const char*, const char*, std::uint32_t) = 0;
            virtual Position      GetNodeTransformPosition(Ref, bool, bool, const char*, const char*) = 0;
            virtual Rotation      GetNodeTransformRotation(Ref, bool, bool, const char*, const char*) = 0;
            virtual float         GetNodeTransformScale(Ref, bool, bool, const char*, const char*) = 0;
            virtual std::uint32_t GetNodeTransformScaleMode(Ref, bool, bool, const char*, const char*) = 0;
            virtual bool          RemoveNodeTransformPosition(Ref, bool, bool, const char*, const char*) = 0;
            virtual bool          RemoveNodeTransformRotation(Ref, bool, bool, const char*, const char*) = 0;
            virtual bool          RemoveNodeTransformScale(Ref, bool, bool, const char*, const char*) = 0;
            virtual bool          RemoveNodeTransformScaleMode(Ref, bool, bool, const char*, const char*) = 0;
            virtual bool          RemoveNodeTransform(Ref, bool a_firstPerson, bool a_female, const char* a_node, const char* a_key) = 0;
            virtual void          RemoveAllReferenceTransforms(Ref) = 0;
            virtual bool          GetOverrideNodeTransform(Ref, bool, bool, const char*, const char*, std::uint16_t, RE::NiTransform*) = 0;
            virtual void          UpdateNodeAllTransforms(Ref) = 0;
            virtual void          VisitNodes(Ref a_ref, bool a_firstPerson, bool a_female, NodeVisitor& a_visitor) = 0;
            virtual void          UpdateNodeTransforms(Ref a_ref, bool a_firstPerson, bool a_female, const char* a_node) = 0;
        };

        INiTransform* g_transform = nullptr;  // null: skee not found / other version - MUSE keys not taken off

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

        IOverride* g_override = nullptr;  // null = skee not found / other version - paints not cleared on a race change
        IOverlay*  g_overlay = nullptr;
        bool       g_paintsV1 = false;  // Overlay / Override version 1 (RaceMenu 0.4.16, UBE SE): Skee.cpp's functions
        void       ClearPaintsForSwitch(const Key& a_key);  // 0.4.232, below

        // Mu Skeleton Editor's skee transform key. SOFTBODY's MuSE config puts the Softbody breast bones (Soft_*) on
        // skeletons without them as new nodes (position / rotation = the whole bone). skee keeps transforms per actor +
        // sex, not per race, and draws "skeleton's own transform x every key": on SOFTBODY's Erin skeleton, which has
        // those bones already, the old race's MUSE keys doubled them (live 2026-11-19: 76 of 97 at 2x) = huge chest.
        constexpr const char* kMuseKey = "MUSE";

        // One node's MUSE values (one skeleton: 1st or 3rd person).
        struct MuseNode
        {
            bool                                    firstPerson = false;
            std::string                             node;
            std::optional<INiTransform::Position>   position;
            std::optional<INiTransform::Rotation>   rotation;
            std::optional<float>                    scale;
            std::optional<std::uint32_t>            scaleMode;
        };

        // Collects the MUSE values of one skeleton.
        class MuseCollector : public INiTransform::NodeVisitor
        {
        public:
            explicit MuseCollector(bool a_firstPerson) :
                firstPerson(a_firstPerson) {}
            bool VisitPosition(const char* a_node, const char* a_key, INiTransform::Position& a_position) override
            {
                if (auto n = Get(a_node, a_key)) {
                    n->position = a_position;
                }
                return false;
            }
            bool VisitRotation(const char* a_node, const char* a_key, INiTransform::Rotation& a_rotation) override
            {
                if (auto n = Get(a_node, a_key)) {
                    n->rotation = a_rotation;
                }
                return false;
            }
            bool VisitScale(const char* a_node, const char* a_key, float a_scale) override
            {
                if (auto n = Get(a_node, a_key)) {
                    n->scale = a_scale;
                }
                return false;
            }
            bool VisitScaleMode(const char* a_node, const char* a_key, std::uint32_t a_mode) override
            {
                if (auto n = Get(a_node, a_key)) {
                    n->scaleMode = a_mode;
                }
                return false;
            }
            bool                            firstPerson;
            std::map<std::string, MuseNode> found;

        private:
            // The entry of a node, if the key is MUSE.
            MuseNode* Get(const char* a_node, const char* a_key)
            {
                if (!a_node || !a_key || std::string_view(a_key) != kMuseKey) {
                    return nullptr;
                }
                auto& n = found[a_node];
                n.firstPerson = firstPerson;
                n.node = a_node;
                return &n;
            }
        };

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

        std::mutex            g_lock;
        std::set<Key>         g_saved;    // race + sex looks saved in this menu session
        std::optional<Key>    g_pending;  // a restore queued for this race + sex
        std::set<std::string> g_files;    // files written in this menu session
        std::atomic<int>      g_ticket{ 0 };

        using Scales = std::map<std::string, float>;  // node name -> drawn local scale (third person 3D)
        std::map<Key, Scales> g_scales;                // per saved race + sex, read with its look

        using Positions = std::map<std::string, RE::NiPoint3>;  // CME node name -> drawn local position
        std::map<Key, Positions> g_positions;                    // per saved race + sex, read with its look

        // Actor ref -> races it had a kept look of in an older save (0.4.130-0.5.13 'RSLK' records; only for
        // RealMenu's old-save race rescue). Never written. Under g_lock.
        std::set<std::pair<RE::FormID, RE::FormID>> g_oldKeptRaces;

        // Per race + sex, her look when this NPC session
        // opened on it / first got to it ("_Start" files) - the "Reset race look" hotkey loads it back. Under g_lock.
        std::set<Key>            g_startSaved;
        std::map<Key, Scales>    g_startScales;
        std::map<Key, Positions> g_startPositions;
        std::map<Key, RealMenu::HeadNow> g_startHeads;  // an NPC's head in that look
        std::map<Key, std::string>       g_startErin;   // the player's Erin extras in that look (PlayerErinText)
        std::optional<Key>               g_resetTo;     // g_lock: the change to this race + sex now made brings its start look, not its last one

        // The race + sex the menu opened on (set with its
        // start look) and "this close is an undo" (the session's race / sex looks are not kept then).
        std::optional<Key> g_openKey;  // under g_lock
        std::atomic<bool>  g_undoing{ false };
        std::atomic<bool>  g_leftByUndo{ false };  // the last close was a Leave and undo (RealMenu's End takes it)

        // 0.4.191 / 0.4.194 (user 2026-11-26: RaceMenu Undo / Redo, race + sex too; 0.4.194: per slider move and smooth,
        // like Lifecast's - its idea, GPLv3, none of its code): the menu session's history, one entry per finished gesture.
        // A slider entry keeps the slider's value before / after the gesture (undo = the panel's own slider call with that
        // value: no reload, no rebuild). Any other change (race, sex, preset load, colour picker, makeup, paint, Reset race
        // look) keeps her whole look just before and just after it ("SRMNPC_Undo_<ref>_<n>" files + drawn scales / CME
        // positions; undo = RaceMenu's preset load of it, like Reset race look). Under g_lock (the atomics: any thread).
        constexpr std::size_t kUndoSteps = 100;  // was 25
        struct UndoLook
        {
            Key         key;
            std::string file;
            Scales      scales;
            Positions   positions;
        };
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
        };
        std::vector<UndoEntry>   g_undo;           // entries [0, g_undoAt) are done, the rest can be redone
        int                      g_undoAt = 0;
        int                      g_undoSerial = 0;
        std::optional<UndoEntry> g_undoOpen;       // the gesture still going on (not in g_undo yet)
        std::atomic<int>         g_editTick{ 0 };  // newest change (an entry closes when it stays the newest)
        std::atomic<bool>        g_undoApplying{ false };  // our own slider call / look load: not recorded
        std::atomic<bool>        g_undoBusy{ false };      // an undo / redo look load runs
        std::atomic<int>         g_undoGo{ 0 };            // the running look load (a new one or menu close stops the old)
        std::atomic<int>         g_undoQueue{ 0 };         // presses during a look load (-1 Undo, +1 Redo each)
        void                     MoveUndo(int a_step);
        void                     NoteLookChange(std::string_view a_what, int a_quietMs);

        // Every named node of a 3D tree with its local scale (first of a duplicate name; FSMP's renamed physics nodes
        // skipped, like Race Change Fix 0.3.6).
        void ReadScales(RE::NiAVObject* a_obj, Scales& a_out)
        {
            if (!a_obj) {
                return;
            }
            const std::string_view name = a_obj->name.c_str() ? a_obj->name.c_str() : "";
            if (!name.empty() && !name.starts_with("hdtSSEPhysics_AutoRename")) {
                a_out.emplace(name, a_obj->local.scale);
            }
            if (auto node = a_obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    ReadScales(child.get(), a_out);
                }
            }
        }

        // The actor's drawn node scales now (third person).
        Scales ScalesOf(RE::Actor* a_actor)
        {
            Scales out;
            ReadScales(a_actor ? a_actor->Get3D(false) : nullptr, out);
            return out;
        }

        // Sets the scale of every node named in a_want (first of a duplicate name) whose scale differs; returns the
        // changes as log text and their count.
        int SetScales(RE::NiAVObject* a_obj, const Scales& a_want, std::set<std::string>& a_done, std::string& a_log)
        {
            if (!a_obj) {
                return 0;
            }
            int        changed = 0;
            const auto name = std::string(a_obj->name.c_str() ? a_obj->name.c_str() : "");
            if (auto it = a_want.find(name); it != a_want.end() && a_done.insert(name).second &&
                                             std::abs(a_obj->local.scale - it->second) > 0.001f) {
                if (a_log.size() < 1500) {
                    a_log += std::format(" '{}' {:.3f} -> {:.3f};", name, a_obj->local.scale, it->second);
                }
                a_obj->local.scale = it->second;
                ++changed;
            }
            if (auto node = a_obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    changed += SetScales(child.get(), a_want, a_done, a_log);
                }
            }
            return changed;
        }

        // XPMSE's CME nodes ("CME ..." - offset nodes, not moved by animations) with their local position (first
        // of a duplicate name). Other nodes are left out: animations / physics set their positions every frame.
        void ReadPositions(RE::NiAVObject* a_obj, Positions& a_out)
        {
            if (!a_obj) {
                return;
            }
            const std::string_view name = a_obj->name.c_str() ? a_obj->name.c_str() : "";
            if (name.starts_with("CME ")) {
                a_out.emplace(name, a_obj->local.translate);
            }
            if (auto node = a_obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    ReadPositions(child.get(), a_out);
                }
            }
        }

        // The actor's drawn CME node positions now (third person).
        Positions PositionsOf(RE::Actor* a_actor)
        {
            Positions out;
            ReadPositions(a_actor ? a_actor->Get3D(false) : nullptr, out);
            return out;
        }

        // Sets the position of every node named in a_want (first of a duplicate name) that is off by more than 0.01;
        // returns the changes as log text and their count.
        int SetPositions(RE::NiAVObject* a_obj, const Positions& a_want, std::set<std::string>& a_done, std::string& a_log)
        {
            if (!a_obj) {
                return 0;
            }
            int        changed = 0;
            const auto name = std::string(a_obj->name.c_str() ? a_obj->name.c_str() : "");
            if (auto it = a_want.find(name); it != a_want.end() && a_done.insert(name).second) {
                const auto& now = a_obj->local.translate;
                const auto& want = it->second;
                if (std::abs(now.x - want.x) > 0.01f || std::abs(now.y - want.y) > 0.01f || std::abs(now.z - want.z) > 0.01f) {
                    if (a_log.size() < 1500) {
                        a_log += std::format(" '{}' ({:.2f}, {:.2f}, {:.2f}) -> ({:.2f}, {:.2f}, {:.2f});", name, now.x, now.y, now.z, want.x,
                            want.y, want.z);
                    }
                    a_obj->local.translate = want;
                    ++changed;
                }
            }
            if (auto node = a_obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    changed += SetPositions(child.get(), a_want, a_done, a_log);
                }
            }
            return changed;
        }

        // Main thread: a_want (+ 0.4.135 a_pos) onto the actor's drawn skeleton (+ 3D update). a_what: log text.
        void ApplyScales(const Key& a_key, int a_ticket, const Scales& a_want, const Positions& a_pos, std::string_view a_what);

        // Per race + sex, the
        // drawn scales / CME positions its 1 s put-back (ApplyScales) still has to set. A switch inside that second skipped
        // it and saved the leftovers as that race's look; SaveCurrent now saves these values instead. Under g_lock.
        std::map<Key, std::pair<Scales, Positions>> g_scalesPending;

        // The old race's bone sizes / positions, to be cleared from the shown body when the new race's 3D goes on.
        struct OldBones
        {
            Key                   key{};  // the new race + sex
            int                   ticket = 0;
            std::set<std::string> nodes;
            bool                  known = false;  // the new race has a saved look: its own sizes go on instead
            bool                  start = false;  // that look is its start look (Leave)
            std::int64_t          until = 0;      // NowMs
        };
        std::optional<OldBones> g_oldBones;  // g_lock

        std::map<Key, RealMenu::HeadNow> g_heads;  // g_lock: an NPC's head per race + sex, as it was before the change

        // The put-back of a_key's drawn scales / positions is planned (InOneSecond -> ApplyScales).
        void PendScales(const Key& a_key, const Scales& a_want, const Positions& a_pos)
        {
            std::lock_guard lock(g_lock);
            g_scalesPending[a_key] = { a_want, a_pos };
        }

        using util::Hex;  // shared: include/Util.h

        // The actor the menu edits: the RaceMenu NPC session's NPC, else the player.
        RE::NiPointer<RE::Actor> Target()
        {
            if (RealMenu::Active()) {
                return RealMenu::SessionActor();
            }
            return RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        }

        // 0.4.125 diagnostic (user 2026-11-19: a sex round trip changed Erin's makeup, a later UBE return lost her colours;
        // that log was lost): the player's `Skin: PLAYER` tint line at each switch step. Player only (in a RaceMenu NPC
        // session her list is RealMenu's shadow list). Main / UI thread.
        void TraceTints(const std::string& a_moment)
        {
            if (!RealMenu::Active()) {
                SkinTrace::LogPlayer("RaceSwitch " + a_moment);
            }
        }

        // The same line a_ms later (main thread).
        void TraceTintsLater(std::string a_moment, int a_ms)
        {
            if (RealMenu::Active()) {
                return;
            }
            std::thread([a_moment = std::move(a_moment), a_ms]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddTask([a_moment]() { TraceTints(a_moment); });
            }).detach();
        }

        // Its race + sex now.
        std::optional<Key> KeyOf(RE::Actor* a_actor)
        {
            auto base = a_actor ? a_actor->GetActorBase() : nullptr;
            auto race = a_actor ? a_actor->GetRace() : nullptr;
            if (!base || !race) {
                return std::nullopt;
            }
            return Key{ a_actor->GetFormID(), race->GetFormID(), base->GetSex() == RE::SEX::kFemale };
        }

        // File name (no folder / extension) for one race + sex look.
        std::string FileName(const Key& a_key)
        {
            return std::format("SRMNPC_Switch_{:08X}_{:08X}_{}", a_key.ref, a_key.race, a_key.female ? "F" : "M");
        }

        // Log text for a race + sex.
        std::string KeyText(const Key& a_key)
        {
            auto race = RE::TESForm::LookupByID<RE::TESRace>(a_key.race);
            return std::format("{} [{:08X}] {}", race ? race->GetFormEditorID() : "?", a_key.race, a_key.female ? "female" : "male");
        }

        // 0.4.125 diagnostic: a look file's tint count, visible ones (alpha > 0) and layer 0's colour, as log text.
        std::string FileTints(const std::string& a_name)
        {
            try {
                std::ifstream in(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot"));
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                if (!root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
                    return "no tintInfo";
                }
                std::size_t visible = 0;
                std::string first = "-";
                for (const auto& tint : root["tintInfo"]) {
                    if (!tint.is_object() || !tint.contains("color") || !tint["color"].is_number_unsigned()) {
                        continue;
                    }
                    const auto color = tint["color"].get<std::uint32_t>();
                    if (color >> 24) {
                        ++visible;
                    }
                    if (tint.contains("index") && tint["index"] == 0) {
                        first = std::format("{:08X}", color);
                    }
                }
                return std::format("{} tints, {} visible, layer0 {}", root["tintInfo"].size(), visible, first);
            } catch (const std::exception&) {
                return "tintInfo not readable";
            }
        }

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
        constexpr const char* kTngFile = "TheNewGentleman.esp";
        constexpr const char* kTngField = "srmnpcTng";

        // A TNG keyword (null: TNG not installed).
        RE::BGSKeyword* TngKeyword(RE::FormID a_local)
        {
            auto data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm<RE::BGSKeyword>(a_local, kTngFile) : nullptr;
        }

        // Her TNG choices now (null: TNG not installed / no base).
        std::optional<TngLook> ReadTng(RE::Actor* a_actor)
        {
            auto npc = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!npc || !TngKeyword(0xFE1)) {
                return std::nullopt;
            }
            TngLook tng;
            for (int i = 0; i < 5; ++i) {
                if (auto kw = TngKeyword(0xFE1 + i); kw && npc->HasKeyword(kw)) {
                    tng.size = i;
                }
            }
            if (auto none = TngKeyword(0xFF4); none && npc->HasKeyword(none)) {
                tng.addon = -1;
                return tng;
            }
            npc->ForEachKeyword([&](RE::BGSKeyword& a_kw) {
                const char* id = a_kw.GetFormEditorID();
                if (id && std::string_view(id).starts_with("TNG_ActorAddnUser:")) {
                    try {
                        tng.addon = std::stoi(std::string(id + 18));
                    } catch (...) {
                    }
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return tng;
        }

        // Her TNG choices into a look file (CharGen\Exported\<a_name>.jslot) as "srmnpcTng" {size, addon}.
        void WriteTng(RE::Actor* a_actor, const std::string& a_name)
        {
            const auto tng = ReadTng(a_actor);
            if (!tng) {
                return;
            }
            try {
                const auto    path = std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot");
                std::ifstream in(path);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object()) {
                    return;
                }
                root[kTngField] = { { "size", tng->size }, { "addon", tng->addon } };
                std::ofstream out(path, std::ios::trunc);
                out << root.dump();
            } catch (const std::exception& e) {
                logger::warn("RaceSwitch: TNG choices not written into {} ({})", a_name, e.what());
            }
        }

        // an
        // NPC's hair colour is ONE colour form of ours (RealMenu ApplyHairColor) whose RGB the race / sex looks overwrite;
        // no look file put it back. Now each race / sex look keeps its hair colour RGB ("srmnpcHairColor") and gets it back
        // 1 s after it is loaded; a first visit keeps the hair colour from before the change (as designed: "Kept: hair
        // colour"). NPCs only (the player's hair colour is RaceMenu's own).
        constexpr const char* kHairField = "srmnpcHairColor";
        constexpr const char* kHairNoneField = "srmnpcHairNone";  // no colour form - a_rgb = the hair mesh's own tint

        // a
        // default NPC often has NO hair colour form - her hair colour comes from her baked FaceGen head (mesh tint B8B0A0).
        // So a look keeps either the colour form's RGB, or "none" + the tint her hair meshes show.
        struct HairLook
        {
            bool          none = false;  // no colour form: a_rgb = the hair meshes' tint
            std::uint32_t rgb = 0;
            bool operator==(const HairLook&) const = default;
        };
        std::optional<HairLook> g_hairBefore;  // UI / main thread: the NPC's hair just before the last change

        // The tint the actor's first hair-tinted mesh on its face node shows, as RGB (none: no such mesh).
        std::optional<std::uint32_t> HairMeshRgb(RE::Actor* a_actor)
        {
            auto                         node = a_actor ? a_actor->GetFaceNode() : nullptr;
            std::optional<std::uint32_t> out;
            if (!node) {
                return out;
            }
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                    const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                    auto        byte = [](float v) { return static_cast<std::uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
                    out = byte(c.red) << 16 | byte(c.green) << 8 | byte(c.blue);
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return out;
        }

        // The actor's hair now (none: the player, or neither a colour form nor a hair mesh).
        std::optional<HairLook> HairOf(RE::Actor* a_actor)
        {
            auto base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
            if (!base || !base->headRelatedData) {
                return std::nullopt;
            }
            if (auto hair = base->headRelatedData->hairColor) {
                return HairLook{ false, std::uint32_t(hair->color.red) << 16 | std::uint32_t(hair->color.green) << 8 | hair->color.blue };
            }
            if (const auto mesh = HairMeshRgb(a_actor)) {
                return HairLook{ true, *mesh };
            }
            return std::nullopt;
        }

        // The hair into a look file (kHairField + kHairNoneField).
        void WriteHair(const std::string& a_name, const HairLook& a_hair)
        {
            try {
                const auto    path = std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot");
                std::ifstream in(path);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object()) {
                    return;
                }
                root[kHairField] = a_hair.rgb;
                root[kHairNoneField] = a_hair.none;
                std::ofstream out(path, std::ios::trunc);
                out << root.dump();
            } catch (const std::exception& e) {
                logger::warn("RaceSwitch: hair colour not written into {} ({})", a_name, e.what());
            }
        }

        // A look file's hair (none: saved before 0.4.264 / the player's).
        std::optional<HairLook> HairOfFile(const std::string& a_name)
        {
            try {
                std::ifstream in(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot"));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (root.is_object() && root.contains(kHairField) && root[kHairField].is_number_unsigned()) {
                    const bool none = root.contains(kHairNoneField) && root[kHairNoneField].is_boolean() && root[kHairNoneField].get<bool>();
                    return HairLook{ none, root[kHairField].get<std::uint32_t>() };
                }
                // older look files: skee's own "actor.hairColor" (r << 16 | g << 8 | b), if it wrote one
                if (root.is_object() && root.contains("actor") && root["actor"].is_object() && root["actor"].contains("hairColor") &&
                    root["actor"]["hairColor"].is_number_unsigned()) {
                    return HairLook{ false, root["actor"]["hairColor"].get<std::uint32_t>() & 0xFFFFFF };
                }
            } catch (const std::exception&) {
            }
            return std::nullopt;
        }

        // Main thread: a_rgb back on the actor if it is still on a_key and nothing changed since (a_ticket).
        void HairBackIfCurrent(const Key& a_key, int a_ticket, std::optional<HairLook> a_hair, std::string_view a_why);

        // A look file's TNG choices (null: none in it - saved before 0.4.202 / TNG not installed then).
        std::optional<TngLook> TngOfFile(const std::string& a_name)
        {
            try {
                std::ifstream in(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot"));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (!root.is_object() || !root.contains(kTngField) || !root[kTngField].is_object()) {
                    return std::nullopt;
                }
                return TngLook{ root[kTngField].value("size", -2), root[kTngField].value("addon", -2) };
            } catch (const std::exception&) {
                return std::nullopt;
            }
        }

        // An addon name from TNG's lists without its " (d)" / " (s)" end (GetActorAddons marks dedicated / supported).
        std::string TngName(std::string_view a_name)
        {
            if (a_name.ends_with(" (d)") || a_name.ends_with(" (s)")) {
                a_name.remove_suffix(4);
            }
            return std::string(a_name);
        }

        // A Papyrus string array as strings.
        std::vector<std::string> Strings(const Papyrus::Variable& a_value)
        {
            std::vector<std::string> out;
            if (!a_value.IsArray()) {
                return out;
            }
            auto array = a_value.GetArray();
            for (std::uint32_t i = 0; array && i < array->size(); ++i) {
                out.emplace_back((*array)[i].IsString() ? std::string((*array)[i].GetString()) : std::string());
            }
            return out;
        }

        // Main thread: her TNG size + addon set to a_tng through TNG's Papyrus calls (nothing if they are that already).
        // A user addon is found in her race + sex's list by its name (TNG's master list -> GetActorAddons). a_why: log.
        void ApplyTng(RE::Actor* a_actor, const TngLook& a_tng, std::string a_why)
        {
            const auto now = ReadTng(a_actor);
            if (!now || (now->size == a_tng.size && now->addon == a_tng.addon) || !Papyrus::HasFunction("TNG_PapyrusUtil", "SetActorAddon")) {
                return;
            }
            const auto handle = a_actor->GetHandle();
            const auto name = std::string(a_actor->GetDisplayFullName());
            // Her 3D updated like TNG's menu does (Actor.QueueNiNodeUpdate;
            // 0.4.202 called it on ObjectReference, which has no such function - nothing was redrawn)
            auto redraw = [handle]() {
                if (auto actor = handle.get()) {
                    Papyrus::CallMethod(actor.get(), "Actor", "QueueNiNodeUpdate", [](const Papyrus::Variable&) {});
                }
            };
            const bool addonToo = now->addon != a_tng.addon;
            if (now->size != a_tng.size) {
                Papyrus::CallStatic(
                    "TNG_PapyrusUtil", "SetActorSize",
                    [name, a_tng, a_why, addonToo, redraw](const Papyrus::Variable& a_v) {
                        logger::info("RaceSwitch: TNG size of {} -> {} ({}): TNG answered {}", name, a_tng.size, a_why, a_v.IsInt() ? a_v.GetSInt() : -99);
                        if (!addonToo) {
                            redraw();  // else after the addon
                        }
                    },
                    a_actor, static_cast<std::int32_t>(a_tng.size));
            }
            if (!addonToo) {
                return;
            }
            // the addon set, then her 3D updated (as TNG's own menu does)
            auto setAddon = [handle, name, a_why, redraw](std::int32_t a_choice, std::string a_what) {
                auto actor = handle.get();
                if (!actor) {
                    return;
                }
                Papyrus::CallStatic(
                    "TNG_PapyrusUtil", "SetActorAddon",
                    [name, a_why, a_what, redraw](const Papyrus::Variable& a_v) {
                        const int res = a_v.IsInt() ? a_v.GetSInt() : -99;
                        logger::info("RaceSwitch: TNG addon of {} -> {} ({}): TNG answered {}", name, a_what, a_why, res);
                        redraw();  // also when TNG refused: a size change before it still needs it
                    },
                    actor.get(), a_choice);
            };
            if (a_tng.addon < 0) {
                setAddon(a_tng.addon, a_tng.addon == -1 ? "none" : "TNG's default");
                return;
            }
            const bool female = a_actor->GetActorBase()->GetSex() == RE::SEX::kFemale;
            const int  master = a_tng.addon;
            Papyrus::CallStatic(
                "TNG_PapyrusUtil", "GetAllPossibleAddons",
                [handle, master, setAddon](const Papyrus::Variable& a_all) {
                    const auto all = Strings(a_all);
                    auto       actor = handle.get();
                    if (!actor || master >= static_cast<int>(all.size())) {
                        setAddon(-2, "TNG's default (her saved addon is not in TNG's list now)");
                        return;
                    }
                    const auto want = all[master];
                    Papyrus::CallStatic(
                        "TNG_PapyrusUtil", "GetActorAddons",
                        [want, setAddon](const Papyrus::Variable& a_list) {
                            const auto list = Strings(a_list);
                            for (std::size_t i = 2; i < list.size(); ++i) {  // [0] reset, [1] none (TNG's menu entries)
                                if (TngName(list[i]) == want) {
                                    setAddon(static_cast<std::int32_t>(i - 2), want);
                                    return;
                                }
                            }
                            setAddon(-2, "TNG's default (" + want + " not offered for this race / sex)");
                        },
                        actor.get());
                },
                female);
        }

        // TNG
        // hides them under clothes with its own cover item, decided only on its events (3D load, equip, race switch
        // complete) - a sex / race change in the menu sends none for an NPC. TNG_PapyrusUtil.WhyProblem(actor, 3 =
        // iidCanSeeRep, TNG 4.2.6 source) runs TNG's own full update on the actor (cover item on / off for its sex now).
        // Any thread: a_ms later on the main thread; nothing without TNG / that function.
        // Why: TNG covered the NPC only after Done (TNG answered $TNG_PD2 in the menu, $TNG_PD1 after close).
        // TNG adds its cover item and asks for a QUEUED equip - an NPC's queued equip waits for its AI, frozen while
        // RaceMenu is open. Its cover item in the inventory but not worn -> put on at once (same call as the trade window's
        // Ctrl + click, which works in a paused menu). TNG removes the item when the actor needs no cover.
        void TngCoverNow(RE::Actor* a_actor, std::string_view a_why)
        {
            auto data = RE::TESDataHandler::GetSingleton();
            auto cover = data ? data->LookupForm<RE::TESObjectARMO>(0xAFF, kTngFile) : nullptr;  // TNG Util.h coverID
            auto eq = RE::ActorEquipManager::GetSingleton();
            if (!a_actor || !cover || !eq) {
                return;
            }
            const auto inv = a_actor->GetInventory([cover](RE::TESBoundObject& a_obj) { return &a_obj == cover; });
            const auto it = inv.find(cover);
            if (it == inv.end() || it->second.first <= 0 || (it->second.second && it->second.second->IsWorn())) {
                return;  // no cover needed, or already worn
            }
            eq->EquipObject(a_actor, cover, nullptr, 1, nullptr, false, false, false, true);
            logger::info("RaceSwitch: TNG's cover item put on {} at once ({}; TNG's own equip waits for the AI)", a_actor->GetDisplayFullName(), a_why);
        }

        // BEFORE
        // a race / sex change of a dressed NPC TNG's cover item goes on at once when it wears clothes TNG counts as covering
        // a man (keyword Covering 0xFFD, or RevealingF 0xFFB = reveals women only; TNG Util::IsCovering) - the new body is
        // built with it on. TNG's re-check after the change takes it off again where it is not needed (a woman).
        void TngPreCover(RE::Actor* a_actor)
        {
            auto data = RE::TESDataHandler::GetSingleton();
            auto cover = data ? data->LookupForm<RE::TESObjectARMO>(0xAFF, kTngFile) : nullptr;
            auto covering = TngKeyword(0xFFD);
            auto revealsWomen = TngKeyword(0xFFB);
            auto eq = RE::ActorEquipManager::GetSingleton();
            if (!a_actor || !cover || !covering || !eq) {
                return;
            }
            bool       dressed = false;
            bool       worn = false;
            const auto inv = a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.IsArmor(); });
            for (const auto& [obj, item] : inv) {
                if (!item.second || !item.second->IsWorn()) {
                    continue;
                }
                if (obj == cover) {
                    worn = true;
                } else if (auto armo = obj->As<RE::TESObjectARMO>();
                           armo && (armo->HasKeyword(covering) || (revealsWomen && armo->HasKeyword(revealsWomen)))) {
                    dressed = true;
                }
            }
            if (!dressed || worn) {
                return;
            }
            if (!inv.contains(cover)) {
                a_actor->AddObjectToContainer(cover, nullptr, 1, nullptr);
            }
            eq->EquipObject(a_actor, cover, nullptr, 1, nullptr, false, false, false, true);
            logger::info("RaceSwitch: TNG's cover item put on {} before the change (it wears covering clothes)", a_actor->GetDisplayFullName());
        }

        void TngRecheckLater(RE::ActorHandle a_actor, int a_ms, std::string a_why)
        {
            std::thread([a_actor, a_ms, why = std::move(a_why)]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddTask([a_actor, why]() {
                    auto actor = a_actor.get();
                    if (!actor || actor->IsPlayerRef() || !TngKeyword(0xFE1) || !Papyrus::HasFunction("TNG_PapyrusUtil", "WhyProblem")) {
                        return;
                    }
                    const auto name = std::string(actor->GetDisplayFullName());
                    Papyrus::CallStatic(
                        "TNG_PapyrusUtil", "WhyProblem",
                        [a_actor, name, why](const Papyrus::Variable& a_v) {
                            logger::info("RaceSwitch: TNG re-check of {} ({}): TNG answered '{}'", name, why,
                                a_v.IsString() ? std::string(a_v.GetString()) : std::string("?"));
                            SKSE::GetTaskInterface()->AddTask([a_actor, why]() {
                                if (auto actor = a_actor.get()) {
                                    TngCoverNow(actor.get(), why);
                                }
                            });
                        },
                        actor.get(), static_cast<std::int32_t>(3));
                });
            }).detach();
        }

        // Main thread, 1 s after a look load: a_tng on her if she is still on a_key and nothing changed since (a_ticket).
        // After TNG's own update on the race change (TESSwitchRaceCompleteEvent, player 0.5 s later).
        void ApplyTngIfCurrent(const Key& a_key, int a_ticket, const std::optional<TngLook>& a_tng, std::string a_why)
        {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            if (!a_tng || a_ticket != g_ticket.load() || !now || *now != a_key) {
                return;
            }
            ApplyTng(actor.get(), *a_tng, std::move(a_why));
        }

        void HairBackIfCurrent(const Key& a_key, int a_ticket, std::optional<HairLook> a_hair, std::string_view a_why)
        {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            if (!a_hair || !actor || actor->IsPlayerRef() || a_ticket != g_ticket.load() || !now || *now != a_key) {
                return;
            }
            const auto was = HairOf(actor.get());
            if (was && *was == *a_hair) {
                return;
            }
            if (a_hair->none) {
                RealMenu::SetSessionHairNone(actor.get(), a_hair->rgb);  // no colour form, the mesh tint back
            } else {
                RealMenu::SetSessionHairColor(actor.get(), a_hair->rgb);
            }
            logger::info("RaceSwitch: {} hair {}{:06X} -> {}{:06X} ({})", KeyText(a_key), was && was->none ? "none/" : "", was ? was->rgb : 0u,
                a_hair->none ? "none/" : "", a_hair->rgb, a_why);
        }

        // Before a change: the actor's look saved under its race + sex now (UI thread, inside the menu callback).
        // Returns true if a saved look of a_key exists now (saved now or earlier in this menu session).
        bool SaveCurrent(RE::Actor* a_actor, const Key& a_key)
        {
            {
                std::lock_guard lock(g_lock);
                if (g_pending && *g_pending == a_key) {
                    // its saved look is about to be loaded: the actor still shows the game's defaults - keep the file
                    logger::info("RaceSwitch: {} not saved (its saved look is still being put back)", KeyText(a_key));
                    return g_saved.contains(a_key);
                }
            }
            const auto name = FileName(a_key);
            if (!RealMenu::SaveSwitchPreset(a_actor, name)) {
                return false;
            }
            WriteTng(a_actor, name);
            if (const auto hair = HairOf(a_actor)) {
                WriteHair(name, *hair);
            }
            auto            scales = ScalesOf(a_actor);        // its drawn skeleton too
            auto            positions = PositionsOf(a_actor);
            std::lock_guard lock(g_lock);
            g_saved.insert(a_key);
            g_files.insert(name);
            std::string pendingText;
            if (auto it = g_scalesPending.find(a_key); it != g_scalesPending.end()) {
                // Its put-back did not run yet (changed again within 1 s) - the values it would set are saved
                for (const auto& [node, scale] : it->second.first) {
                    scales[node] = scale;
                }
                for (const auto& [node, position] : it->second.second) {
                    positions[node] = position;
                }
                pendingText = std::format(" - its scale put-back had not run yet: its {} scale(s) / {} position(s) saved instead of the drawn ones",
                    it->second.first.size(), it->second.second.size());
                g_scalesPending.erase(it);
            }
            logger::info("RaceSwitch: {} look saved before the change ({}, {} node scales, {} CME positions, {}){}", KeyText(a_key), name,
                scales.size(), positions.size(), FileTints(name), pendingText);
            g_scales[a_key] = std::move(scales);
            g_positions[a_key] = std::move(positions);
            if (!a_actor->IsPlayerRef()) {
                g_heads[a_key] = RealMenu::HeadOf(a_actor);
            }
            return true;
        }

        // Before the change, her body sliders are taken off, so the
        // new race's body is built with none (like at a new game start) - a body whose .tri has the same slider names
        // (SOFTBODY's Erin body) got the old race's sliders. Her saved look file keeps them for the way back. Returns
        // the values taken off (empty: none / not done).
        std::vector<MorphValue> TakeOffBodySliders(RE::Actor* a_actor, const Key& a_key)
        {
            if (!g_bodyMorph || !a_actor) {
                return {};
            }
            MorphCollector collector;
            g_bodyMorph->VisitMorphValues(a_actor, collector);
            if (!collector.values.empty()) {
                g_bodyMorph->ClearMorphs(a_actor);
                logger::info("RaceSwitch: {} - {} body slider value(s) taken off before the change", KeyText(a_key), collector.values.size());
            }
            return std::move(collector.values);
        }

        // The change did not happen (same race + sex): the body sliders taken off go back on.
        void PutBackBodySliders(RE::Actor* a_actor, const std::vector<MorphValue>& a_values)
        {
            if (!g_bodyMorph || !a_actor || a_values.empty()) {
                return;
            }
            for (const auto& v : a_values) {
                g_bodyMorph->SetMorph(a_actor, v.name.c_str(), v.key.c_str(), v.value);
            }
            g_bodyMorph->ApplyBodyMorphs(a_actor, true);
            logger::info("RaceSwitch: no race / sex change - {} body slider value(s) put back", a_values.size());
        }

        // Before the change, the actor's MUSE transform keys (Mu Skeleton Editor, this sex, both skeletons) are
        // taken off, so the new skeleton is built without them; MuSE puts its own on at the new skeleton's load if its
        // config fits it (log 09:44:54: UBE -> Nord, "Override ... is applied" 65 ms after the change). Her saved look file
        // keeps them for the way back. Returns the values taken off (empty: none / not done).
        std::vector<MuseNode> TakeOffMuse(RE::Actor* a_actor, const Key& a_key)
        {
            if (!g_transform || !a_actor) {
                return {};
            }
            std::vector<MuseNode> nodes;
            for (const bool firstPerson : { false, true }) {
                MuseCollector collector(firstPerson);
                g_transform->VisitNodes(a_actor, firstPerson, a_key.female, collector);
                for (auto& [name, node] : collector.found) {
                    nodes.push_back(std::move(node));
                }
            }
            for (const auto& n : nodes) {
                g_transform->RemoveNodeTransform(a_actor, n.firstPerson, a_key.female, n.node.c_str(), kMuseKey);
            }
            if (!nodes.empty()) {
                logger::info("RaceSwitch: {} - {} Mu Skeleton Editor (MUSE) node transform(s) taken off before the change", KeyText(a_key), nodes.size());
            }
            return nodes;
        }

        // The change did not happen (same race + sex): the MUSE keys taken off go back on (and onto the drawn nodes).
        void PutBackMuse(RE::Actor* a_actor, const Key& a_key, std::vector<MuseNode>& a_nodes)
        {
            if (!g_transform || !a_actor || a_nodes.empty()) {
                return;
            }
            for (auto& n : a_nodes) {
                const auto node = n.node.c_str();
                if (n.position) {
                    g_transform->AddNodeTransformPosition(a_actor, n.firstPerson, a_key.female, node, kMuseKey, *n.position);
                }
                if (n.rotation) {
                    g_transform->AddNodeTransformRotation(a_actor, n.firstPerson, a_key.female, node, kMuseKey, *n.rotation);
                }
                if (n.scale) {
                    g_transform->AddNodeTransformScale(a_actor, n.firstPerson, a_key.female, node, kMuseKey, *n.scale);
                }
                if (n.scaleMode) {
                    g_transform->AddNodeTransformScaleMode(a_actor, n.firstPerson, a_key.female, node, kMuseKey, *n.scaleMode);
                }
                g_transform->UpdateNodeTransforms(a_actor, n.firstPerson, a_key.female, node);
            }
            logger::info("RaceSwitch: no race / sex change - {} MUSE node transform(s) put back", a_nodes.size());
        }

        // Main thread, kDataLoaded: skee's body morph + node transform interfaces through its interface exchange message.
        void FindBodyMorph()
        {
            SkeeExchange msg;
            const auto   messaging = SKSE::GetMessagingInterface();
            if (!messaging || !messaging->Dispatch(kSkeeExchange, &msg, sizeof(msg), "skee") || !msg.map) {
                logger::warn("RaceSwitch: skee's interfaces not found - body sliders are not taken off before a race change");
                Status::ExplainSilentRaceMenu();
                return;
            }
            auto transform = static_cast<INiTransform*>(static_cast<ISkeeMap*>(msg.map)->QueryInterface("NiTransform"));
            const auto transformVersion = transform ? transform->GetVersion() : 0;
            if (transformVersion >= 3) {  // RaceMenu 0.4.20: 3 (VisitNodes / UpdateNodeTransforms)
                g_transform = transform;
                logger::info("RaceSwitch: skee NiTransform interface version {}", transformVersion);
            } else if (transform) {  // RaceMenu 0.4.16 (Skyrim 1.5.97): normal there, so not a warning on the Logging page
                logger::info("RaceSwitch: skee NiTransform interface version {} (RaceMenu 0.4.16) - bone sizes go through its script functions, "
                             "Mu Skeleton Editor keys are not taken off before a race change",
                    transformVersion);
            } else {
                logger::warn("RaceSwitch: skee's NiTransform interface missing - bone sizes may stay after a race change");
            }
            auto morph = static_cast<IBodyMorph*>(static_cast<ISkeeMap*>(msg.map)->QueryInterface("BodyMorph"));
            const auto version = morph ? morph->GetVersion() : 0;
            if (version < 4) {
                logger::warn("RaceSwitch: skee's BodyMorph interface {} (version {}) - body sliders are not taken off before a race change",
                    morph ? "too old" : "missing", version);
                return;
            }
            g_bodyMorph = morph;
            logger::info("RaceSwitch: skee BodyMorph interface version {}", version);
            // Paints (node overrides + overlay shapes) of the old race taken off on an NPC race / sex change
            auto       over = static_cast<IOverride*>(static_cast<ISkeeMap*>(msg.map)->QueryInterface("Override"));
            auto       lay = static_cast<IOverlay*>(static_cast<ISkeeMap*>(msg.map)->QueryInterface("Overlay"));
            const auto overVersion = over ? over->GetVersion() : 0;
            const auto layVersion = lay ? lay->GetVersion() : 0;
            if (overVersion == 2 && layVersion == 2) {  // RaceMenu 0.4.20; the slot order is checked only for this version
                g_override = over;
                g_overlay = lay;
                logger::info("RaceSwitch: skee Override / Overlay interfaces version 2 - an NPC's paints stay with their race");
            } else if (const auto& sk = Skee::Get(); overVersion == 1 && layVersion == 1 && sk.revertOverlays &&
                                                       Skee::CodeIs(sk.revertOverlays, sk.revertBytes) &&
                                                       Skee::CodeIs(sk.revertHeadOverlays, sk.revertHeadBytes) &&
                                                       Skee::CodeIs(sk.removeNodeOverrides, sk.removeNodeOverridesBytes)) {
                g_paintsV1 = true;  // RaceMenu 0.4.16 / UBE's skee - the same three calls by their own addresses
                logger::info("RaceSwitch: skee Override / Overlay interfaces version 1 (RaceMenu {}) - an NPC's paints stay with their race",
                    sk.name);
            } else {
                logger::warn("RaceSwitch: skee Override / Overlay interfaces version {} / {} (expected 2) - an NPC's paints are not taken off on a race change",
                    overVersion, layVersion);
            }
        }

        // Runs a_fn on the main thread 1 s from now (after RaceMenu's slider reload, 0.5 s after a preset load).
        void InOneSecond(std::function<void()> a_fn)
        {
            std::thread([fn = std::move(a_fn)]() {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                SKSE::GetTaskInterface()->AddTask(fn);
            }).detach();
        }

        void ApplyScales(const Key& a_key, int a_ticket, const Scales& a_want, const Positions& a_pos, std::string_view a_what)
        {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            auto       root = actor ? actor->Get3D(false) : nullptr;
            if (a_ticket != g_ticket.load() || !now || *now != a_key || !root) {
                return;
            }
            {
                std::lock_guard lock(g_lock);
                g_scalesPending.erase(a_key);  // done now
            }
            std::set<std::string> done;
            std::string           log;
            const int             changed = SetScales(root, a_want, done, log);
            // a preset's position keys (Erin: RMX_Leg
            // CME L / R Hip +-1.5) stay on the bones after skee drops them, like scales
            std::set<std::string> donePos;
            std::string           logPos;
            const int             moved = a_pos.empty() ? 0 : SetPositions(root, a_pos, donePos, logPos);
            if (changed || moved) {
                RE::NiUpdateData data;
                root->Update(data);
            }
            logger::info("RaceSwitch: {} {}: {} node scale(s) set{}", KeyText(a_key), a_what, changed, log);
            if (!a_pos.empty()) {
                logger::info("RaceSwitch: {} {}: {} CME node position(s) set{}", KeyText(a_key), a_what, moved, logPos);
            }
        }

        // a_want / a_pos on the shown skeleton now (ApplyScales does the same later and settles the pending put-back).
        void DrawScales(RE::Actor* a_actor, const Scales& a_want, const Positions& a_pos)
        {
            auto root = a_actor->Get3D(false);
            if (!root) {
                return;
            }
            std::set<std::string> done, donePos;
            std::string           log, logPos;
            const int             changed = SetScales(root, a_want, done, log);
            const int             moved = SetPositions(root, a_pos, donePos, logPos);
            if (changed || moved) {
                RE::NiUpdateData data;
                root->Update(data);
            }
        }

        // With RaceMenu 0.4.16 (no usable NiTransform interface), through its script functions; defined with OldSkee below.
        std::set<std::pair<std::string, std::string>> OldTransformKeys(RE::Actor* a_actor, bool a_firstPerson, bool a_female, bool (*a_match)(std::string_view));
        void RemoveOldTransform(RE::Actor* a_actor, bool a_firstPerson, bool a_female, const std::string& a_node, const std::string& a_key);
        void UpdateOldNode(RE::Actor* a_actor, bool a_firstPerson, bool a_female, const std::string& a_node);

        std::pair<std::size_t, std::size_t> TakeOffTransforms(RE::Actor* a_actor, bool a_female, bool (*a_match)(std::string_view), bool a_redraw = true);  // below

        // a RaceMenu position /
        // rotation key taken out on a first visit (Ciel.jslot: RMXPlugin 'CME Neck [Neck]' z -3.5) stays on the drawn
        // bone - skee only redraws a node when asked. skee's UpdateNodeTransforms draws the node again from its skeleton
        // base and the keys left (none of RaceMenu's), both persons. With no key left on the actor at all skee does nothing, the bone
        // stays where it was (a head height carried to the next race): a key that moves nothing is there while it draws.
        // A bone the animation places is put back where it was at once: at its skeleton base (body centre: 0) for a frame, the whole body
        // dropped to the floor, and the game aimed the head's look at that spot until the mouse moved.
        // Logs the third person position before / after.
        void RedrawMovedNodes(const Key& a_key, int a_ticket, const std::set<std::string>& a_nodes, std::string_view a_what)
        {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            auto       root = actor ? actor->Get3D(false) : nullptr;
            if (a_nodes.empty() || a_ticket != g_ticket.load() || !now || *now != a_key || !root) {
                return;
            }
            std::string log;
            for (const auto& node : a_nodes) {
                auto        obj = root->GetObjectByName(node);
                const auto  before = obj ? obj->local.translate : RE::NiPoint3{};
                const auto  turn = obj ? obj->local.rotate : RE::NiMatrix3{};
                for (const bool first : { false, true }) {
                    if (!g_transform) {
                        UpdateOldNode(actor.get(), first, a_key.female, node);
                        continue;
                    }
                    constexpr const char*  kNothing = "SRMNPCRedraw";
                    INiTransform::Position none{ 0.0f, 0.0f, 0.0f };
                    g_transform->AddNodeTransformPosition(actor.get(), first, a_key.female, node.c_str(), kNothing, none);
                    g_transform->UpdateNodeTransforms(actor.get(), first, a_key.female, node.c_str());
                    g_transform->RemoveNodeTransform(actor.get(), first, a_key.female, node.c_str(), kNothing);
                }
                if (obj) {
                    if (util::IsPosedBone(node)) {
                        obj->local.translate = before;
                        obj->local.rotate = turn;
                    }
                    const auto after = obj->local.translate;
                    log += std::format("; '{}' {:.2f} {:.2f} {:.2f} -> {:.2f} {:.2f} {:.2f}", node, before.x, before.y, before.z, after.x, after.y, after.z);
                }
            }
            RE::NiUpdateData data;
            root->Update(data);
            logger::info("RaceSwitch: {} {}: {} node(s) that lost a RaceMenu position / rotation drawn again by skee{}", KeyText(a_key), a_what,
                a_nodes.size(), log);
        }

        // 0.4.122 diagnostic (Erin's big chest after a switch, SOFTBODY): the drawn nodes whose scale is not 1.
        void LogOddScales(const Key& a_key, int a_ticket, std::string_view a_what)
        {
            auto actor = Target();
            const auto now = KeyOf(actor.get());
            if (a_ticket != g_ticket.load() || !now || *now != a_key) {
                return;
            }
            std::string log;
            int         odd = 0;
            for (const auto& [name, scale] : ScalesOf(actor.get())) {
                if (std::abs(scale - 1.0f) > 0.001f) {
                    if (++odd <= 40) {
                        log += std::format(" '{}' {:.3f};", name, scale);
                    }
                }
            }
            logger::info("RaceSwitch: {} {}: {} node(s) with scale not 1{}", KeyText(a_key), a_what, odd, log);
        }

        // 3 times a sex change back came 12 ms
        // after this mod put a race + sex's saved look back (LoadThroughMenu) - not the user (the panel's own ChangeSex
        // call with an old value; source not traced). A ChangeSex in the first 250 ms after a put-back is ignored.
        std::atomic<std::int64_t> g_putBackAt{ 0 };  // steady_clock ms of the last LoadThroughMenu; 0 = none

        using util::NowMs;  // shared: include/Util.h

        // RaceMenu's own preset load (its Load button: PresetEditor.onLoadFile + RaceMenu.onLoadPreset, racesex_menu.swf):
        // skse.plugins.CharGen.LoadPreset(path, data, true) applies the preset and fills `data` (tints, hair colour), then
        // a "loadedPreset" event on the preset editor makes RaceMenu save / reload its tints and sliders. In a RaceMenu
        // NPC session CharGen.LoadPreset is RealMenu's filter (puts the tints on her list). UI thread.
        bool LoadThroughMenu(const std::string& a_name)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie : nullptr;
            if (!movie) {
                logger::warn("RaceSwitch: RaceSex Menu movie not found - look not put back");
                return false;
            }
            RE::GFxValue charGen, panels, editor;
            if (!movie->GetVariable(&charGen, "_global.skse.plugins.CharGen") || !charGen.IsObject() ||
                !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("presetEditor", &editor) || !editor.IsObject()) {
                logger::warn("RaceSwitch: RaceMenu's preset load not found in the menu - look not put back");
                return false;
            }
            // a bad mouth sculpt (0.5.24-0.5.31) kept in an earlier look file taken out first
            RealMenu::DropShiftedSculpt(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot"), a_name);
            const auto   path = std::format("SKSE\\Plugins\\CharGen\\Exported\\{}.jslot", a_name);
            RE::GFxValue data;
            movie->CreateObject(&data);
            RE::GFxValue args[3];
            args[0] = path.c_str();
            args[1] = data;
            args[2] = true;  // JSON preset
            RE::GFxValue failed;
            if (!charGen.Invoke("LoadPreset", &failed, args, 3)) {
                logger::warn("RaceSwitch: CharGen.LoadPreset could not be called - look not put back");
                return false;
            }
            const bool ok = !(failed.IsBool() && failed.GetBool());  // true = error (swf: success = !result)
            RE::GFxValue event;
            movie->CreateObject(&event);
            event.SetMember("type", "loadedPreset");
            event.SetMember("name", a_name.c_str());
            event.SetMember("success", ok);
            event.SetMember("data", data);
            editor.Invoke("dispatchEvent", nullptr, &event, 1);
            g_putBackAt = NowMs();
            logger::info("RaceSwitch: CharGen.LoadPreset({}) {}", path, ok ? "ok" : "FAILED");
            return ok;
        }

        std::size_t MuseFromNow(nlohmann::ordered_json& a_root, const nlohmann::ordered_json& a_now);

        // A switch look file's path.
        std::filesystem::path JslotPath(const std::string& a_name)
        {
            return std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot");
        }

        // A switch look file read as JSON (null: missing / not readable).
        nlohmann::ordered_json ReadJslot(const std::string& a_name)
        {
            std::ifstream in(JslotPath(a_name));
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            return root.is_object() ? root : nlohmann::ordered_json();
        }

        // 0.4.156 (user video 2026-11-19 22-36-21: UBE races with a saved look silver again 0.3 s after the change, first
        // visits fine): a look saved while her face texture set was wrong (0003B522, vanilla model-space normals) put that
        // set back with its "headTexture". Before a saved look is loaded, a headTexture ("Plugin.esp|0ABCDE") that is
        // not one of her race's face texture sets (her sex) is taken out of the file: the right set (RealMenu
        // FaceSetFollowsRace, at the change) stays. A set the race has (a picked Complexion) is kept.
        void DropWrongHeadTexture(RE::Actor* a_actor, const std::string& a_name)
        {
            auto base = a_actor ? a_actor->GetActorBase() : nullptr;
            auto race = a_actor ? a_actor->GetRace() : nullptr;
            auto face = base && race ? race->faceRelatedData[base->GetSex() == RE::SEX::kFemale ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
            const bool none = RealMenu::NoFaceSetOn(base, race);  // the race has no set at all: any is wrong
            if (!face || (!face->faceDetailsTextureSets && !none)) {
                return;
            }
            try {
                auto root = ReadJslot(a_name);
                if (root.is_null() || !root.contains("actor") || !root["actor"].is_object() || !root["actor"].contains("headTexture") ||
                    !root["actor"]["headTexture"].is_string()) {
                    return;
                }
                const auto text = root["actor"]["headTexture"].get<std::string>();
                const auto bar = text.find('|');
                RE::BGSTextureSet* set = nullptr;
                if (bar != std::string::npos) {
                    const auto id = static_cast<RE::FormID>(std::stoul(text.substr(bar + 1), nullptr, 16));
                    if (auto data = RE::TESDataHandler::GetSingleton()) {
                        set = data->LookupForm<RE::BGSTextureSet>(RealMenu::LocalIdIn(text.substr(0, bar), id), text.substr(0, bar));
                    }
                }
                const auto sets = face->faceDetailsTextureSets;
                if (set && !none && std::find(sets->begin(), sets->end(), set) != sets->end()) {
                    return;  // one of her race's
                }
                root["actor"].erase("headTexture");
                std::ofstream out(JslotPath(a_name), std::ios::trunc);
                out << root.dump();
                logger::info("RaceSwitch: {} - its saved head texture {} is not one of {}'s face sets: taken out of the look (the race's stays)",
                    a_name, text, race->GetFormEditorID());
            } catch (const std::exception& e) {
                logger::warn("RaceSwitch: {} - head texture not checked ({})", a_name, e.what());
            }
        }

        // The file to load for a race + sex saved earlier: its saved look with the MUSE keys of the actor NOW
        // (after the change: Mu Skeleton Editor's own for this skeleton). A file saved on a skeleton that had stale MUSE
        // keys (a save already showing the doubled Erin chest) would bring them back. Returns the file name to load.
        std::string WithMuseNow(RE::Actor* a_actor, const Key& a_key)
        {
            const auto saved = FileName(a_key);
            if (!g_transform) {
                return saved;
            }
            const auto nowName = saved + "_Now";
            if (!RealMenu::SaveSwitchPreset(a_actor, nowName)) {
                return saved;
            }
            {
                std::lock_guard lock(g_lock);
                g_files.insert(nowName);
            }
            try {
                auto       root = ReadJslot(saved);
                const auto now = ReadJslot(nowName);
                if (root.is_null() || now.is_null()) {
                    logger::warn("RaceSwitch: {} - look files not readable, MUSE keys not taken from now", KeyText(a_key));
                    return saved;
                }
                const auto added = MuseFromNow(root, now);
                const auto loadName = saved + "_Load";
                std::ofstream out(JslotPath(loadName), std::ios::trunc);
                out << root.dump();
                out.close();
                {
                    std::lock_guard lock(g_lock);
                    g_files.insert(loadName);
                }
                std::size_t total = 0;  // the saved ones are kept too
                for (const auto& e : root["transforms"]) {
                    if (e.is_object() && e.contains("keys") && e["keys"].is_array()) {
                        total += std::ranges::count_if(e["keys"], [](const auto& k) {
                            return k.is_object() && k.contains("name") && k["name"].is_string() && k["name"].template get<std::string>() == kMuseKey;
                        });
                    }
                }
                logger::info("RaceSwitch: {} - saved look loaded with {} MUSE key(s): {} it has now + {} of its saved ones", KeyText(a_key),
                    total, added, total - added);
                return loadName;
            } catch (const std::exception& e) {
                logger::warn("RaceSwitch: {} - MUSE keys not taken from now ({})", KeyText(a_key), e.what());
                return saved;
            }
        }

        // UI thread, shortly after a change: the race + sex's saved look back, if nothing changed since.
        void Restore(const Key& a_key, int a_ticket)
        {
            {
                std::lock_guard lock(g_lock);
                if (g_pending && *g_pending == a_key) {
                    g_pending.reset();
                }
            }
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            auto       ui = RE::UI::GetSingleton();
            if (a_ticket != g_ticket.load() || !now || *now != a_key || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                logger::info("RaceSwitch: {} not put back (changed again / menu closed)", KeyText(a_key));
                return;
            }
            TraceTints("0.3 s after the change, before its look is loaded");
            const auto file = WithMuseNow(actor.get(), a_key);
            if (!actor->IsPlayerRef()) {
                DropWrongHeadTexture(actor.get(), file);
            }
            if (LoadThroughMenu(file)) {
                // The menu's slider reload 0.5 s after this load reset the player's tints to race defaults
                // (UBE return 2026-11-19 11:32: 12 -> 2 visible, DDDDDD) - that reload keeps them now
                RealMenu::GuardPlayerReloads(2500);
                logger::info("RaceSwitch: {} look put back ({})", KeyText(a_key), FileTints(file));
                if (!actor->IsPlayerRef()) {
                    std::vector<RE::BGSHeadPart*> parts;
                    {
                        std::lock_guard lock(g_lock);
                        if (const auto it = g_heads.find(a_key); it != g_heads.end()) {
                            parts = it->second.parts;
                        }
                    }
                    RealMenu::PutBackLeftOutParts(actor.get(), parts);  // before the rebuild that comes with the load
                }
                TraceTints("right after its look was loaded");
                TraceTintsLater("1.5 s after its look was loaded", 1500);
                TraceTintsLater("4 s after its look was loaded", 4000);
                // Skee only rewrites nodes that still
                // have an override, a node whose override went (the other race's) keeps its old scale (skee source,
                // Race Change Fix 0.3.6 - Erin's spine 0.9 on UBE). Its drawn scales from before the change go back on
                // 1 s later, after RaceMenu's slider reload (Race Change Fix 0.3.7, tested: body right).
                Scales    want;
                Positions pos;
                {
                    std::lock_guard lock(g_lock);
                    if (auto it = g_scales.find(a_key); it != g_scales.end()) {
                        want = it->second;
                    }
                    if (auto it = g_positions.find(a_key); it != g_positions.end()) {
                        pos = it->second;
                    }
                }
                PendScales(a_key, want, pos);
                InOneSecond([a_key, a_ticket, want = std::move(want), pos = std::move(pos), tng = TngOfFile(file), hair = HairOfFile(file)]() {
                    ApplyScales(a_key, a_ticket, want, pos, "1 s after its look came back");
                    ApplyTngIfCurrent(a_key, a_ticket, tng, "race / sex look back");
                    HairBackIfCurrent(a_key, a_ticket, hair, "its look came back");
                });
            }
        }

        // A transform key RaceMenu's own sliders write (XPMSE RaceMenu plugin: RMX_Head / RMX_Spine / RMX_Leg ...,
        // RSMPlugin, RMXPlugin). Other mods' keys (MUSE = Mu Skeleton Editor, RMWHide, NodeDestination) are kept.
        // XPMSE's other RaceMenu plugins too -
        // Females RMFPlugin / RMFPlugin_Breasts / RMFPlugin_Butt / RMFMagic* / RMFShout*, SoS genitals SoSPlugin +
        // SoS_Thickness, Beast RMBPlugin (also ErinRace's ears), Weapons RMWPlugin, Camera RMCPlugin (XPMSSE 5.06 sources).
        bool RaceMenuTransformKey(std::string_view a_key)
        {
            return a_key.starts_with("RMX_") || a_key.starts_with("RMF") || a_key == "RSMPlugin" || a_key == "RMXPlugin" ||
                   a_key == "RMBPlugin" || a_key == "RMWPlugin" || a_key == "RMCPlugin" || a_key == "SoSPlugin" ||
                   a_key == "SoS_Thickness";
        }

        // A body morph key that is the body SHAPE: OBody's preset (the female body on a male in the 2026-11-18 test) and
        // RaceMenu's body slider plugins. XPMSE / HairPositioner / BeardPositioner flags are kept.
        bool BodyShapeMorphKey(std::string_view a_key)
        {
            std::string lower(a_key);
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return lower == "obody" || lower.find("racemenu") != std::string::npos;
        }

        // A jslot transform entry of the third person skeleton (firstPerson false / missing).
        bool ThirdPerson(const nlohmann::ordered_json& a_entry)
        {
            return !a_entry.contains("firstPerson") || !a_entry["firstPerson"].is_boolean() || !a_entry["firstPerson"].get<bool>();
        }

        // A transform key's values hold a scale (skee NiTransform value key 30; 31 = position, 32 = rotation).
        bool HasScale(const nlohmann::ordered_json& a_key)
        {
            if (!a_key.contains("values") || !a_key["values"].is_array()) {
                return false;
            }
            for (const auto& value : a_key["values"]) {
                if (value.is_object() && value.contains("key") && value["key"].is_number() && value["key"].get<int>() == 30) {
                    return true;
                }
            }
            return false;
        }

        // a transform key's values hold a position (31) or rotation (32).
        bool HasMove(const nlohmann::ordered_json& a_key)
        {
            if (!a_key.contains("values") || !a_key["values"].is_array()) {
                return false;
            }
            for (const auto& value : a_key["values"]) {
                if (value.is_object() && value.contains("key") && value["key"].is_number() &&
                    (value["key"].get<int>() == 31 || value["key"].get<int>() == 32)) {
                    return true;
                }
            }
            return false;
        }

        // Removes the keys a_drop matches from a jslot "transforms" / "bodyMorphs" list (each entry: {..., "keys": [...]})
        // and the entries left without keys. Returns the number of keys removed. a_scaleNodes (transforms): third person
        // nodes that lost a scale and keep no override at all. a_moveNodes (0.4.268): nodes (any person) that lost a
        // position / rotation key.
        std::size_t DropKeys(nlohmann::ordered_json& a_list, const char* a_keyField, bool (*a_drop)(std::string_view),
            std::set<std::string>* a_scaleNodes = nullptr, std::set<std::string>* a_moveNodes = nullptr)
        {
            std::size_t dropped = 0;
            if (!a_list.is_array()) {
                return 0;
            }
            auto out = nlohmann::ordered_json::array();
            for (auto& entry : a_list) {
                if (!entry.is_object() || !entry.contains("keys") || !entry["keys"].is_array()) {
                    out.push_back(entry);
                    continue;
                }
                auto keys = nlohmann::ordered_json::array();
                for (auto& key : entry["keys"]) {
                    if (key.is_object() && key.contains(a_keyField) && key[a_keyField].is_string() && a_drop(key[a_keyField].get<std::string>())) {
                        ++dropped;
                        if (a_scaleNodes && ThirdPerson(entry) && entry.contains("node") && entry["node"].is_string() && HasScale(key)) {
                            a_scaleNodes->insert(entry["node"].get<std::string>());
                        }
                        if (a_moveNodes && entry.contains("node") && entry["node"].is_string() && HasMove(key)) {
                            a_moveNodes->insert(entry["node"].get<std::string>());
                        }
                    } else {
                        keys.push_back(key);
                    }
                }
                if (!keys.empty()) {
                    entry["keys"] = keys;
                    out.push_back(entry);
                }
            }
            if (a_scaleNodes) {  // a node with another override left: skee sets its scale itself
                for (const auto& entry : out) {
                    if (entry.is_object() && ThirdPerson(entry) && entry.contains("node") && entry["node"].is_string()) {
                        a_scaleNodes->erase(entry["node"].get<std::string>());
                    }
                }
            }
            a_list = out;
            return dropped;
        }

        // a_root's MUSE transform keys replaced with a_now's (same node + skeleton: the key joins that entry).
        // 0.4.132 (user 2026-11-19: hips / legs wider after Erin -> UBE; log: UBE had 194 MUSE keys, came back with the
        // 118 Mu Skeleton Editor had re-added by then - 76 lost, and the next save kept that): the saved file's own MUSE
        // keys stay; a node's key Mu Skeleton Editor has NOW replaces the saved one of that node. The saved file holds
        // this race + sex's own keys (the keys are taken off before every change since 0.4.124).
        // Returns the number of MUSE keys taken from now.
        std::size_t MuseFromNow(nlohmann::ordered_json& a_root, const nlohmann::ordered_json& a_now)
        {
            if (!a_root.contains("transforms") || !a_root["transforms"].is_array()) {
                a_root["transforms"] = nlohmann::ordered_json::array();
            }
            auto& list = a_root["transforms"];
            if (!a_now.contains("transforms") || !a_now["transforms"].is_array()) {
                return 0;
            }
            // the saved MUSE key of each node Mu Skeleton Editor has a key for now goes (the one from now replaces it)
            for (const auto& entry : a_now["transforms"]) {
                if (!entry.is_object() || !entry.contains("node") || !entry["node"].is_string() || !entry.contains("keys") ||
                    !entry["keys"].is_array()) {
                    continue;
                }
                const bool hasMuse = std::ranges::any_of(entry["keys"], [](const auto& k) {
                    return k.is_object() && k.contains("name") && k["name"].is_string() && k["name"].template get<std::string>() == kMuseKey;
                });
                if (!hasMuse) {
                    continue;
                }
                for (auto& e : list) {
                    if (e.is_object() && e.contains("node") && e["node"] == entry["node"] && ThirdPerson(e) == ThirdPerson(entry) &&
                        e.contains("keys") && e["keys"].is_array()) {
                        auto& keys = e["keys"];
                        keys.erase(std::remove_if(keys.begin(), keys.end(), [](const auto& k) {
                            return k.is_object() && k.contains("name") && k["name"].is_string() && k["name"].template get<std::string>() == kMuseKey;
                        }), keys.end());
                    }
                }
            }
            std::size_t added = 0;
            for (const auto& entry : a_now["transforms"]) {
                if (!entry.is_object() || !entry.contains("node") || !entry["node"].is_string() || !entry.contains("keys") ||
                    !entry["keys"].is_array()) {
                    continue;
                }
                const auto node = entry["node"].get<std::string>();
                for (const auto& key : entry["keys"]) {
                    if (!key.is_object() || !key.contains("name") || !key["name"].is_string() || key["name"].get<std::string>() != kMuseKey) {
                        continue;
                    }
                    nlohmann::ordered_json* target = nullptr;
                    for (auto& e : list) {
                        if (e.is_object() && e.contains("node") && e["node"].is_string() && e["node"].get<std::string>() == node &&
                            ThirdPerson(e) == ThirdPerson(entry) && e.contains("keys") && e["keys"].is_array()) {
                            target = &e;
                            break;
                        }
                    }
                    if (target) {
                        (*target)["keys"].push_back(key);
                    } else {
                        auto copy = entry;
                        copy["keys"] = nlohmann::ordered_json::array({ key });
                        list.push_back(copy);
                    }
                    ++added;
                }
            }
            return added;
        }

        // 0.4.177 diagnostic (user 2026-11-23: UBE player F -> M had two eyelash sets, one under the brows): her head parts
        // of the face types (face 1, eyes 2, hair 3, facial hair 4 = UBE lashes, scars 5, brows 6) + Hair Positioner's
        // facial-hair offsets (body morph key HairPositioner, HPOS_B_*) not at 0, one log line.
        void LogFaceParts(RE::Actor* a_actor, std::string_view a_when)
        {
            auto base = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!base) {
                return;
            }
            std::string parts;
            for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
                auto part = base->headParts[i];
                const auto type = part ? static_cast<int>(part->type.underlying()) : -1;
                if (part && type >= 1 && type <= 6) {
                    parts += std::format(" {}:{}", type, part->GetFormEditorID() ? part->GetFormEditorID() : "?");
                }
            }
            std::string offsets;
            if (g_bodyMorph) {
                MorphCollector collector;
                g_bodyMorph->VisitMorphValues(a_actor, collector);
                for (const auto& v : collector.values) {
                    if (v.key == "HairPositioner" && v.name.starts_with("HPOS_B_") && v.value != 0.0f) {
                        offsets += std::format(" {}={:.3f}", v.name, v.value);
                    }
                }
            }
            logger::info("RaceSwitch: {} - face parts{} | HairPositioner facial hair{}", a_when, parts.empty() ? " none" : parts,
                offsets.empty() ? " none" : offsets);
        }

        // UI thread, 0.3 s after a FIRST visit to a race + sex (0.4.121, user: the old look must not carry over): the
        // actor's look now is saved, everything that belongs to the old race + sex is taken out, and it is loaded back
        // through RaceMenu's own preset load. skee's load (ApplyPresetData) puts the race's default head parts on first,
        // then replaces face, colours, sculpt, paints, transforms and body morphs with the file's (skee source) - so a file
        // without them = the race's defaults; other mods' transforms / morph flags (taken from the look NOW, after the
        // change) stay. Kept: weight, hair colour, and the head parts + face sliders the game itself gave the new race at
        // the change (user: the same face as without this mod - an empty part list made skee pick the race list's FIRST
        // hair / beard / scar, other parts than the game's, and zeroed sliders = another face 0.3 s later, a flicker).
        void CleanFirstVisit(const Key& a_key, int a_ticket)
        {
            {
                std::lock_guard lock(g_lock);
                if (g_pending && *g_pending == a_key) {
                    g_pending.reset();
                }
            }
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            auto       ui = RE::UI::GetSingleton();
            if (a_ticket != g_ticket.load() || !now || *now != a_key || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                logger::info("RaceSwitch: {} not cleaned (changed again / menu closed)", KeyText(a_key));
                return;
            }
            TraceTints("0.3 s after the change, first visit, before the clean load");
            const auto name = FileName(a_key) + "_Clean";
            if (!RealMenu::SaveSwitchPreset(actor.get(), name)) {
                return;
            }
            logger::info("RaceSwitch: {} first visit - look now saved, cleaning it", KeyText(a_key));
            {
                std::lock_guard lock(g_lock);
                g_files.insert(name);
            }
            const auto            path = std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(name + ".jslot");
            std::set<std::string> scaleNodes;  // nodes whose RaceMenu scale is taken out
            std::set<std::string> moveNodes;   // nodes whose RaceMenu position / rotation is taken out
            bool                         ownLook = false;  // back on its plugin race + sex - its plugin look
            bool                         lfLook = false;   // a Lazy Follower back on its original race - its original look
            std::optional<std::uint32_t> ownHair;
            try {
                std::ifstream in(path);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object()) {
                    logger::warn("RaceSwitch: {} not readable - {} not cleaned", PathText(path), KeyText(a_key));
                    return;
                }
                // a Lazy Follower back on its original race + sex - its whole original look (parts, face, colours,
                // body, RaceMenu transforms) is the first-visit file, its face colours file next to it
                nlohmann::ordered_json original;
                std::filesystem::path  originalDds;
                if (RealMenu::LfOriginalLook(actor.get(), original, originalDds)) {
                    lfLook = true;
                    if (original.contains("actor") && original["actor"].is_object() && original["actor"].contains("hairColor") &&
                        original["actor"]["hairColor"].is_number_integer()) {
                        ownHair = static_cast<std::uint32_t>(original["actor"]["hairColor"].get<std::int64_t>()) & 0xFFFFFF;
                    }
                    std::ofstream out(path, std::ios::trunc);
                    out << original.dump();
                    out.close();
                    std::error_code ec;
                    const auto      dds = std::filesystem::path("Data/Textures/CharGen/Exported") / PathOf(name + ".dds");
                    if (std::filesystem::exists(originalDds, ec)) {
                        std::filesystem::copy_file(originalDds, dds, std::filesystem::copy_options::overwrite_existing, ec);
                    }
                    logger::info("RaceSwitch: {} first visit - its Lazy Followers original look instead of the race's defaults{}", KeyText(a_key),
                        ec ? std::string(" (face colours file not copied)") : std::string());
                }
                if (!lfLook) {
                root["faceTextures"] = nlohmann::ordered_json::array();  // race's skin texture
                root["tintInfo"] = nlohmann::ordered_json::array();      // colours: the race's (her list is rebuilt already)
                root["overrides"] = nlohmann::ordered_json::array();     // paints / overlays
                root["skinOverrides"] = nlohmann::ordered_json::array();
                if (root.contains("actor") && root["actor"].is_object()) {
                    root["actor"].erase("headTexture");
                }
                if (root.contains("morphs") && root["morphs"].is_object()) {
                    auto& morphs = root["morphs"];
                    morphs["custom"] = nlohmann::ordered_json::array();  // RaceMenu's extra face sliders
                    morphs.erase("sculpt");  // the game's face sliders ("default") stay as the change left them
                }
                // An NPC back on its plugin race + sex gets its plugin
                // head parts / face / weight / hair colour / skin texture instead of the race's defaults
                ownLook = RealMenu::OwnLookInto(actor.get(), root, ownHair);
                if (ownLook) {
                    root["srmnpcLookSet"] = 0;  // its own baked textures / face shape, not a loaded preset's (RealMenu LookSet)
                }
                const auto transforms = root.contains("transforms") ? DropKeys(root["transforms"], "name", RaceMenuTransformKey, &scaleNodes, &moveNodes) : 0;
                const auto body = root.contains("bodyMorphs") ? DropKeys(root["bodyMorphs"], "key", BodyShapeMorphKey) : 0;
                std::ofstream out(path, std::ios::trunc);
                out << root.dump();
                out.close();
                logger::info("RaceSwitch: {} first visit - old look taken out ({} RaceMenu transform keys, {} body shape morphs){}",
                    KeyText(a_key), transforms, body, ownLook ? " - its own plugin look instead of the race's defaults" : "");
                }  // not for a Lazy Follower's original look
            } catch (const std::exception& e) {
                logger::warn("RaceSwitch: {} not cleaned - {}", KeyText(a_key), e.what());
                return;
            }
            // The player's colours / makeup too (the clean file has no tints).
            // The NPC too - the list built at the change carried her record's
            // colours (Imperial cheeks / lips on the Dark Elf); now the race's defaults, like the player.
            if (ownLook) {
                RealMenu::TintsFromRecord("first visit back on its plugin race + sex");  // its plugin colours
            } else {
                RealMenu::TintsToRaceDefaults("first visit");
            }
            if (!LoadThroughMenu(name)) {
                return;
            }
            if (ownLook) {
                RealMenu::PutBackOwnParts(actor.get());  // parts skee's load dropped (Nyr's hair line, scar)
            }
            TraceTints("right after the first visit's clean load");
            TraceTintsLater("1.5 s after the first visit's clean load", 1500);
            TraceTintsLater("4 s after the first visit's clean load", 4000);
            // a node whose RaceMenu scale was taken out (and has no other override) keeps the old scale on the
            // drawn skeleton (skee rewrites only nodes with overrides) -> 1, the XPMSE bone default (Race Change Fix 0.3.8
            // assumption). Plus the diagnostic for Erin's big chest (SOFTBODY): nodes not at scale 1 after it.
            {
                std::lock_guard lock(g_lock);
                if (g_oldBones && g_oldBones->ticket == a_ticket) {  // cleared at the change: checked once more with the rest
                    moveNodes.insert(g_oldBones->nodes.begin(), g_oldBones->nodes.end());
                }
            }
            Scales want;
            for (const auto& node : scaleNodes) {
                want.emplace(node, 1.0f);
            }
            PendScales(a_key, want, {});
            // Its plugin hair colour on its own race + sex (none kept: the colour from before the change, as before)
            // a Lazy Follower's original hair colour too
            auto hair = (ownLook || lfLook) && ownHair ? std::optional<HairLook>(HairLook{ false, *ownHair }) : g_hairBefore;
            InOneSecond([a_key, a_ticket, want = std::move(want), moveNodes = std::move(moveNodes), hair, ownLook]() {
                ApplyScales(a_key, a_ticket, want, {}, "1 s after the first visit (RaceMenu scales taken out -> 1)");
                RedrawMovedNodes(a_key, a_ticket, moveNodes, "1 s after the first visit");
                HairBackIfCurrent(a_key, a_ticket, hair,
                    ownLook ? "first visit back on its plugin race + sex: its plugin hair colour" :
                              "first visit keeps the hair colour from before the change");
                ApplyTngIfCurrent(a_key, a_ticket, TngLook{}, "first visit: TNG's defaults");
                LogOddScales(a_key, a_ticket, "1 s after the first visit");
                LogFaceParts(Target().get(), std::format("{} 1 s after the first visit", KeyText(a_key)));
            });
        }

        // MuErinRace's interface (ERIN::ErinRaceInterface, asked like Lazy Followers NG does: SKSE message 'MUER'
        // to "MuErinRace", it writes the pointer). vtable [1] version, [3] LoadErinExtraPresetForActor(actor, path) ->
        // bool (path relative to Data/SKSE/Plugins), [5] re-verify the actor (Erin keeps its "is Erin" answer per actor).
        void*                   g_erin = nullptr;

        bool IsErinRace(RE::FormID a_race);  // below

        // Skyrim 1.7.104: ErinRace crashes on an empty entry in the head part list the game keeps for a race-changed NPC, and
        // entries go empty some time after an Erin preset went on. Kept clean, Erin presets work there (as Lazy Followers
        // NG does); the only 1.7 version it was tested on.
        bool ErinNeedsCleanList()
        {
            static const bool on = REL::Module::get().version() == REL::Version(1, 7, 104, 0);
            return on;
        }

        // Main thread, before an Erin preset goes on a_actor: its list cleaned now, then ~100 times a second for as long as it is
        // loaded and on an Erin race.
        void WatchErinParts(RE::Actor* a_actor, std::string_view a_why)
        {
            static std::set<RE::FormID> watched;  // main thread
            static bool                 running = false;
            if (!ErinNeedsCleanList() || !a_actor || a_actor->IsPlayerRef()) {
                return;
            }
            auto base = a_actor->GetActorBase();
            logger::info("RaceSwitch: {} - Erin preset goes on {} [{:08X}] (race-change list: {} parts, {} empty taken out)", a_why,
                a_actor->GetDisplayFullName(), a_actor->GetFormID(), base && base->HasOverlays() ? base->GetNumBaseOverlays() : 0,
                RealMenu::CleanOverlayParts(base));
            watched.insert(a_actor->GetFormID());
            if (std::exchange(running, true)) {
                return;
            }
            std::thread([]() {
                auto busy = std::make_shared<std::atomic<bool>>(false);
                auto done = std::make_shared<std::atomic<bool>>(false);
                while (!*done) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    if (busy->exchange(true)) {
                        continue;  // the game did not get to the last one yet
                    }
                    SKSE::GetTaskInterface()->AddTask([busy, done]() {
                        std::erase_if(watched, [](RE::FormID a_id) {
                            auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
                            auto race = actor && actor->Is3DLoaded() ? actor->GetRace() : nullptr;
                            if (!race || !IsErinRace(race->GetFormID())) {
                                return true;
                            }
                            if (const auto gone = RealMenu::CleanOverlayParts(actor->GetActorBase()); gone > 0) {
                                static int logged = 0;
                                if (logged++ < 60) {
                                    logger::info("RaceSwitch: {} [{:08X}] - {} empty head part entries taken out (ErinRace would crash on them)",
                                        actor->GetDisplayFullName(), a_id, gone);
                                }
                            }
                            return false;
                        });
                        if (watched.empty()) {
                            running = false;
                            *done = true;
                        }
                        *busy = false;
                    });
                }
            }).detach();
        }
        constexpr std::uint32_t kErinRequest = 'MUER';
        constexpr std::uint32_t kErinMinVersion = 6;

        // An ErinRace race (ErinRace.esm or an "ErinRace..." editor ID, like Lazy Followers NG checks).
        bool IsErinRace(RE::FormID a_race)
        {
            auto race = RE::TESForm::LookupByID<RE::TESRace>(a_race);
            if (!race) {
                return false;
            }
            auto       file = race->GetFile(0);
            const auto id = race->GetFormEditorID();
            return (file && _stricmp(file->fileName, "ErinRace.esm") == 0) || (id && _strnicmp(id, "ErinRace", 8) == 0);
        }

        // 0.4.132 (user 2026-11-19: Ciel back on Erin had no Erin preset - skin etc. - until Lazy Followers' Apply; before
        // LF NG 1.3.2 its snap-back loaded it by chance): main thread, 1.5 s after a change to an Erin race in a RaceMenu
        // NPC session (after the look load + RaceMenu's slider reload), her Lazy Followers Erin preset .ini is loaded
        // with Erin's own call, the way Lazy Followers does it. Nothing for a non-LF NPC or one without an Erin preset.
        // 0.4.160 (user video 2026-11-20 09-19-54: Ciel's eyes right after her saved Erin look loaded, blank white 1 s
        // later = this preset load: Ciel_Erin _CBBE 3BA.ini (ErinRace - Overwrite, 2026-11-14) has eye tint 2|0|1
        // ffffffff): only on a first visit to Erin - a saved Erin look (this session's or kept in the save) already
        // carries her Erin eyes / parts, the preset on top painted the eyes over. 0.4.162 (user video 2026-11-20
        // 09-42-35: wrong Erin skin texture after 0.4.160 - ErinRace.log 'Registered Erin Skin -1' everywhere; ErinRace
        // drops her skin while she is on another race): with a saved look ONLY the preset's skin is loaded.
        void ErinPresetLater(const Key& a_key, int a_ticket, bool a_savedLook)
        {
            auto actor = Target();
            if (!g_erin || !RealMenu::Active() || !actor || actor->IsPlayerRef() || !IsErinRace(a_key.race)) {
                return;
            }
            const auto preset = RealMenu::LfErinPresetOf(actor.get());
            if (preset.empty()) {
                // no Lazy Follower: the Erin extra preset it had on before it left Erin in this session (ErinRace drops the skin)
                if (a_savedLook) {
                    std::thread([a_key, a_ticket]() {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                        SKSE::GetTaskInterface()->AddTask([a_key, a_ticket]() {
                            auto       actor = Target();
                            const auto now = KeyOf(actor.get());
                            if (a_ticket == g_ticket.load() && now && *now == a_key && RealMenu::Active() &&
                                LoadErinText(actor.get(), RealMenu::SessionErinPreset(), "back on Erin")) {
                                RealMenu::RebuildSessionNpcSoon("Erin extra preset");
                            }
                        });
                    }).detach();
                }
                return;
            }
            std::thread([a_key, a_ticket, preset, a_savedLook]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                SKSE::GetTaskInterface()->AddTask([a_key, a_ticket, preset, a_savedLook]() {
                    auto       actor = Target();
                    const auto now = KeyOf(actor.get());
                    auto       ui = RE::UI::GetSingleton();
                    if (a_ticket != g_ticket.load() || !now || *now != a_key || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME) ||
                        !actor->Is3DLoaded()) {
                        logger::info("RaceSwitch: {} - Erin preset {} not loaded (changed again / menu closed)", KeyText(a_key), preset);
                        return;
                    }
                    const auto path = "ErinRace\\Preset\\" + preset;
                    auto       vtbl = *reinterpret_cast<void***>(g_erin);
                    WatchErinParts(actor.get(), "race change to Erin");
                    if (a_savedLook) {
                        // vtbl[7] LoadErinExtraPresetForActor(actor, path, mask), mask 2 = skin (SkinID) only
                        // (Lazy Followers NG lf-internals); no re-verify [5] - her eyes / extra tints stay the saved look's.
                        reinterpret_cast<void (*)(void*, RE::Actor*, const char*, std::uint32_t)>(vtbl[7])(g_erin, actor.get(), path.c_str(), 2);
                        logger::info("RaceSwitch: {} - its saved Erin look came back: only the Erin skin of {} loaded (eyes / tints kept)",
                            KeyText(a_key), preset);
                        return;
                    }
                    reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, actor.get());
                    const bool ok = reinterpret_cast<bool (*)(void*, RE::Actor*, const char*)>(vtbl[3])(g_erin, actor.get(), path.c_str());
                    logger::info("RaceSwitch: {} - its Lazy Followers Erin preset {} loaded: {} (false can still be loaded - see ErinRace.log)",
                        KeyText(a_key), preset, ok);
                    // ErinRace shows its skin at once, but its face shape and colours only at the next head build. Not in 0.25 s:
                    // the new skin on the old face shape has no eye lines until then.
                    RealMenu::RebuildSessionNpcNow("Erin preset");
                });
            }).detach();
        }

        // RaceMenuErin's
        // slider calls Papyrus ErinRace.LoadExtraPreset(name) - no actor; its native MuErinRace+219F30 loads onto the
        // PLAYER (REA 2026-11-25: LoadErinExtraPresetFile +275F70 with Erin's preset manager only). In a RaceMenu NPC
        // session the picked preset goes onto HER through Erin's interface instead ([5] re-verify, [3] load for actor,
        // like a first visit to Erin above). SaveExtraPreset stays the player's (no actor version in the interface).
        constexpr std::uintptr_t kErinLoadExtraPreset = 0x219F30;  // MuErinRace.dll 1.4.28 RVA
        constexpr const char*    kErinLoadExtraPresetBytes = "48895C2408" "4889742418" "57" "4881EC80000000";

        // Papyrus native ErinRace.LoadExtraPreset (static, string by value: the callee frees it - same here).
        struct ErinLoadExtraPresetHook
        {
            static bool Thunk(void* a_tag, RE::BSFixedString a_name)
            {
                auto actor = RealMenu::Active() ? RealMenu::SessionActor() : nullptr;
                if (!actor || actor->IsPlayerRef() || !g_erin) {
                    return Original(a_tag, a_name);
                }
                const std::string name = a_name.c_str() ? a_name.c_str() : "";
                if (name.empty()) {
                    return false;
                }
                const auto handle = actor->GetHandle();
                SKSE::GetTaskInterface()->AddTask([handle, name]() {
                    auto actor = handle.get();
                    if (!actor || !RealMenu::Active() || !actor->Is3DLoaded()) {
                        logger::info("RaceSwitch: Erin extra preset {} not loaded on it (session closed / no 3D)", name);
                        return;
                    }
                    const auto path = "ErinRace\\Preset\\" + name;
                    SkinTrace::Dump3D(actor.get(), "Erin extra preset " + name + " (before)");  // eyes / skin before vs after
                    SkinTrace::Dump3DLater(handle, "2 s after Erin extra preset " + name, 2000);
                    auto       vtbl = *reinterpret_cast<void***>(g_erin);
                    WatchErinParts(actor.get(), "Erin Extra Preset Load");
                    reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, actor.get());
                    const bool ok = reinterpret_cast<bool (*)(void*, RE::Actor*, const char*)>(vtbl[3])(g_erin, actor.get(), path.c_str());
                    RealMenu::NoteErinPreset(name);  // kept in its look at Done
                    RealMenu::NoteEdit("Erin extra preset");
                    logger::info("RaceSwitch: Erin Extra Preset Load in a session - {} loaded on {} [{:08X}], not the player: {} (see ErinRace.log)",
                        name, actor->GetDisplayFullName(), actor->GetFormID(), ok);
                    // The interface load only
                    // registers it in ErinRace (log 'Registered Erin Skin 20', 'Extra preset ... Loaded'); ErinRace puts
                    // skin / tri morphs on the mesh at her next head build ('Facegen NiNode Update' -> 'Re do tri
                    // morphs'), which came only at Done. Her rebuild now follows the load, like after Weight.
                    RealMenu::RebuildSessionNpcSoon("Erin extra preset");
                });
                return true;
            }
            static inline bool (*Original)(void*, RE::BSFixedString) = nullptr;
        };

        // Hooks MuErinRace's LoadExtraPreset native (bytes checked: version 1.4.28's code only).
        void HookErinExtraPreset()
        {
            const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"MuErinRace.dll"));
            if (!module) {
                return;
            }
            const auto bytes = Hex(kErinLoadExtraPresetBytes);
            const auto target = reinterpret_cast<void*>(module + kErinLoadExtraPreset);
            if (std::memcmp(target, bytes.data(), bytes.size()) != 0) {
                logger::warn("RaceSwitch: ErinRace's LoadExtraPreset not as in 1.4.28 - Erin Extra Preset Load stays the player's in NPC sessions");
                return;
            }
            const auto init = MH_Initialize();
            if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                MH_CreateHook(target, reinterpret_cast<void*>(&ErinLoadExtraPresetHook::Thunk),
                    reinterpret_cast<void**>(&ErinLoadExtraPresetHook::Original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RaceSwitch: ErinRace's LoadExtraPreset could not be hooked");
                return;
            }
            logger::info("RaceSwitch: Erin Extra Preset Load hooked - in an NPC session it loads on it");
        }

        // 0.4.267 (user 2026-12-02, videos 19-52-48 / 21-12-28: Ciel two Erin heads / lashes / brows after Reset Lazy
        // Follower from another race; Frida watchpoint 21:12:57: written by MuErinRace+1E10C2): ErinRace's
        // HeadPartManager::ChangeTriMorph (+1E03A0) keeps per actor (map this+6D8, key form ID) the list of its head part
        // copies and copies that list over the record's head parts whenever the COUNT is the same - it never checks the
        // parts. After a reset the record has its own parts again, same count, so the old list (copies of an earlier
        // look, two heads) came back. Now, before each ChangeTriMorph: if a cached part is not the record's part or
        // ErinRace's copy of it (by editor ID "ErinMorphs<n>_<original>*<n>"), the cached list is emptied (end = begin)
        // and ErinRace builds it again from the record, as it does after any count change.
        constexpr std::uintptr_t kErinChangeTriMorph = 0x1E03A0;  // MuErinRace.dll 1.4.28 RVA
        constexpr const char*    kErinChangeTriMorphBytes = "48895C2420" "5556574154415541564157" "488DAC24E0FBFFFF";
        constexpr std::uintptr_t kErinTriMapFind = 0x1FDE00;  // unordered_map<FormID, ...>::find -> node (value at +0x18)
        constexpr const char*    kErinTriMapFindBytes = "48895C2418" "48896C2420" "565741564883EC30";

        // A head part's original editor ID: an ErinRace copy gives the part it was copied from.
        std::string_view ErinBaseId(RE::BGSHeadPart* a_part)
        {
            const std::string_view id = a_part ? a_part->GetFormEditorID() : "";
            const auto             star = id.rfind('*');
            const auto             under = id.find('_');
            if (!id.starts_with("ErinMorphs") || star == std::string_view::npos || under == std::string_view::npos || under + 1 >= star) {
                return id;
            }
            return id.substr(under + 1, star - under - 1);
        }

        // After Reset Lazy Follower back to Erin the head part
        // list was right (one head *45) but the face stayed broken (mouth open, eyes rolled) until the user did console
        // disable / enable. Her 3D was built at the reset, BEFORE ErinRace made its copies (~4 s later); nothing builds it
        // again. Now one disable / enable (what fixed it by hand). 0.4.270 (user video 01-56-10: 'slow', face right only
        // ~10 s after the reset): no longer after ErinRace's copies (+1 s, then ErinRace's setup ran a second time) but
        // right after the reset's Erin skin load (~1.8 s); the fresh load gets ErinRace's normal setup once, like a game
        // load. 10 s fallback if the skin load did not run. Only for the actor of that reset (g_freshPending), once.
        std::atomic<RE::FormID> g_freshPending{ 0 };

        // Disable + enable of a_id a_delayMs from now, if it is still the pending actor (any thread).
        void ReloadAfterErinSetup(RE::FormID a_id, std::string a_why, int a_delayMs = 1000)
        {
            RE::FormID expected = a_id;
            if (a_id == 0 || !g_freshPending.compare_exchange_strong(expected, 0)) {
                return;  // not pending (done already / another actor)
            }
            std::thread([a_id, why = std::move(a_why), a_delayMs]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_delayMs));
                SKSE::GetTaskInterface()->AddTask([a_id, why]() {
                    auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
                    if (!actor || !actor->Is3DLoaded() || actor->IsDisabled()) {
                        return;
                    }
                    logger::info("RaceSwitch: {} [{:08X}] disabled / enabled once ({}) - its 3D built fresh, ErinRace's setup runs on it",
                        actor->GetDisplayFullName(), a_id, why);
                    auto chain = Papyrus::Chain::Make();
                    chain->Then([actor](Papyrus::Done d) { return Papyrus::CallMethod(actor, "ObjectReference", "Disable", d, false); });
                    chain->Then([actor](Papyrus::Done d) { return Papyrus::CallMethod(actor, "ObjectReference", "Enable", d, false); });
                    chain->Run();
                });
            }).detach();
        }

        // MuErinRace HeadPartManager::ChangeTriMorph(triName, actor, force).
        struct ErinChangeTriMorphHook
        {
            static std::uint64_t Thunk(void* a_manager, void* a_triName, RE::Actor* a_actor, std::uint64_t a_force)
            {
                DropStaleCache(a_manager, a_actor);
                const auto result = Original(a_manager, a_triName, a_actor, a_force);
                DoublesAfter(a_manager, a_actor);
                return result;
            }

            // 0.4.270 (user video 2026-12-03 01-56-10, Skin3D 01:56:33: heads *3 + *24 again after ErinRace's own rebuild;
            // colourless lashes): ErinRace's rebuild (cache count != record count) can itself put old copies next to new
            // ones - the check before the call never sees that. After the call the record is checked again; when parts
            // were taken out, ErinRace's cached list is set to the clean record (shrunk in place: raw pointers, capacity
            // kept), so its next copy over the record keeps it clean.
            static void DoublesAfter(void* a_manager, RE::Actor* a_actor)
            {
                auto npc = a_actor && a_manager && Find ? a_actor->GetActorBase() : nullptr;
                if (!npc || npc->HasOverlays() || !npc->headParts || npc->numHeadParts <= 0 || !DropDoubleParts(npc, a_actor)) {
                    return;
                }
                const std::uint32_t id = a_actor->GetFormID();
                auto                node = Find(reinterpret_cast<std::uint8_t*>(a_manager) + 0x6D8, &id);
                if (!node) {
                    return;
                }
                auto&      begin = *reinterpret_cast<RE::BGSHeadPart***>(node + 0x40);
                auto&      end = *reinterpret_cast<RE::BGSHeadPart***>(node + 0x48);
                const auto count = static_cast<std::ptrdiff_t>(npc->numHeadParts);
                if (!begin || end - begin < count) {
                    return;
                }
                for (std::ptrdiff_t i = 0; i < count; ++i) {
                    begin[i] = npc->headParts[i];
                }
                end = begin + count;
                logger::info("RaceSwitch: ErinRace's cached head parts of {} [{:08X}] set to the cleaned record ({} parts)",
                    a_actor->GetDisplayFullName(), id, count);
            }

            // a copy's serial (the number after its last '*'; 0 for an original).
            static int Serial(RE::BGSHeadPart* a_part)
            {
                const std::string_view id = a_part ? a_part->GetFormEditorID() : "";
                const auto             star = id.rfind('*');
                if (!id.starts_with("ErinMorphs") || star == std::string_view::npos) {
                    return 0;
                }
                int value = 0;
                std::from_chars(id.data() + star + 1, id.data() + id.size(), value);
                return value;
            }

            // the
            // record held OLD ErinRace copies (*2 lashes, *3 head, *4, *21 brows) next to new ones (*23, *24, *42) - two
            // heads. A list that holds one original part twice (as original and / or copies) is cut down to one per
            // original: the original if the list has it (ErinRace copies it again), else the newest copy. Returns true
            // if parts were taken out (the record is compacted in place, count lowered).
            static bool DropDoubleParts(RE::TESNPC* a_npc, RE::Actor* a_actor)
            {
                const auto count = static_cast<int>(a_npc->numHeadParts);
                std::map<std::string, int, std::less<>> keep;  // original editor ID -> slot kept
                for (int i = 0; i < count; ++i) {
                    auto part = a_npc->headParts[i];
                    const auto base = ErinBaseId(part);
                    if (!part || base.empty()) {
                        continue;
                    }
                    auto it = keep.find(base);
                    if (it == keep.end()) {
                        keep.emplace(std::string(base), i);
                        continue;
                    }
                    auto       held = a_npc->headParts[it->second];
                    const auto heldSerial = Serial(held);
                    const auto mySerial = Serial(part);
                    // an original (serial 0) wins; between copies the newest
                    if (heldSerial != 0 && (mySerial == 0 || mySerial > heldSerial)) {
                        it->second = i;
                    }
                }
                std::set<int> kept;
                for (const auto& [base, slot] : keep) {
                    kept.insert(slot);
                }
                std::string dropped;
                int         out = 0;
                for (int i = 0; i < count; ++i) {
                    auto       part = a_npc->headParts[i];
                    const auto base = ErinBaseId(part);
                    if (part && !base.empty() && !kept.contains(i)) {
                        dropped += std::format(" '{}'", part->GetFormEditorID());
                        continue;
                    }
                    a_npc->headParts[out++] = part;
                }
                if (out == count) {
                    return false;
                }
                for (int i = out; i < count; ++i) {
                    a_npc->headParts[i] = nullptr;
                }
                a_npc->numHeadParts = static_cast<std::int8_t>(out);
                logger::info("RaceSwitch: {} [{:08X}] had head parts twice (old + new ErinRace copies) - {} -> {} parts, taken out:{}",
                    a_actor->GetDisplayFullName(), a_actor->GetFormID(), count, out, dropped);
                return true;
            }

            // Empties ErinRace's cached copy list of a_actor when it is not exactly the record's head parts.
            // Exact (pointer per slot), was "same original" - an OLD copy of the same original passed that
            // check, so the old copies came back after a reset (0.4.267 never fired). ErinRace writes its list over the
            // record, so a list that differs from the record means someone else (reset, preset, menu) changed it.
            static void DropStaleCache(void* a_manager, RE::Actor* a_actor)
            {
                auto npc = a_actor && a_manager && Find ? a_actor->GetActorBase() : nullptr;
                if (!npc || npc->HasOverlays() || !npc->headParts || npc->numHeadParts <= 0) {
                    return;  // overlay heads: ErinRace reads another list - left alone
                }
                const bool          cut = DropDoubleParts(npc, a_actor);
                const std::uint32_t id = a_actor->GetFormID();
                auto node = Find(reinterpret_cast<std::uint8_t*>(a_manager) + 0x6D8, &id);
                if (!node) {
                    return;
                }
                auto& begin = *reinterpret_cast<RE::BGSHeadPart***>(node + 0x40);  // value +0x28
                auto& end = *reinterpret_cast<RE::BGSHeadPart***>(node + 0x48);    // value +0x30
                const auto count = static_cast<std::ptrdiff_t>(npc->numHeadParts);
                if (!begin || end - begin != count) {
                    return;  // ErinRace builds it again by itself
                }
                for (std::ptrdiff_t i = 0; i < count; ++i) {
                    auto cached = begin[i];
                    auto own = npc->headParts[i];
                    if (cached == own) {
                        continue;
                    }
                    logger::info("RaceSwitch: ErinRace's cached head parts of {} [{:08X}] are not the record's (slot {}: '{}' cached, record has '{}'{}) - "
                                 "cache emptied, ErinRace makes its copies again from the record",
                        a_actor->GetDisplayFullName(), id, i, cached ? cached->GetFormEditorID() : "none", own ? own->GetFormEditorID() : "none",
                        cut ? ", doubles taken out" : "");
                    end = begin;
                    return;
                }
            }

            static inline std::uint64_t (*Original)(void*, void*, RE::Actor*, std::uint64_t) = nullptr;
            static inline std::uint8_t* (*Find)(void*, const std::uint32_t*) = nullptr;
        };

        // Hooks MuErinRace's ChangeTriMorph (bytes of it and of the map find checked: version 1.4.28's code only).
        void HookErinTriMorph()
        {
            const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"MuErinRace.dll"));
            if (!module) {
                return;
            }
            const auto bytes = Hex(kErinChangeTriMorphBytes);
            const auto findBytes = Hex(kErinTriMapFindBytes);
            const auto target = reinterpret_cast<void*>(module + kErinChangeTriMorph);
            const auto find = reinterpret_cast<void*>(module + kErinTriMapFind);
            if (std::memcmp(target, bytes.data(), bytes.size()) != 0 || std::memcmp(find, findBytes.data(), findBytes.size()) != 0) {
                logger::warn("RaceSwitch: ErinRace's ChangeTriMorph not as in 1.4.28 - its old head part copies are not checked");
                return;
            }
            ErinChangeTriMorphHook::Find = reinterpret_cast<std::uint8_t* (*)(void*, const std::uint32_t*)>(find);
            const auto init = MH_Initialize();
            if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                MH_CreateHook(target, reinterpret_cast<void*>(&ErinChangeTriMorphHook::Thunk),
                    reinterpret_cast<void**>(&ErinChangeTriMorphHook::Original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RaceSwitch: ErinRace's ChangeTriMorph could not be hooked");
                return;
            }
            logger::info("RaceSwitch: ErinRace ChangeTriMorph hooked - an old cached head part list is dropped, not put back");
        }

        // The start look's file name of a race + sex.
        std::string StartName(const Key& a_key)
        {
            return FileName(a_key) + "_Start";
        }

        // What shapes the actor in a look file, for the log: the game's face sliders + shapes, RaceMenu's extra sliders, sculpts and the
        // bones each mod moves (first ones named) - shows what is left of the race before.
        void LogFaceShape(const Key& a_key, const std::string& a_name)
        {
            try {
                std::ifstream in(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot"));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (!root.is_object()) {
                    return;
                }
                std::string text;
                if (root.contains("morphs") && root["morphs"].is_object()) {
                    const auto& morphs = root["morphs"];
                    if (morphs.contains("default") && morphs["default"].is_object()) {
                        text += std::format("sliders {} shapes {}", morphs["default"].value("morphs", nlohmann::json()).dump(),
                            morphs["default"].value("presets", nlohmann::json()).dump());
                    }
                    if (morphs.contains("custom") && morphs["custom"].is_array()) {
                        text += std::format(" | extra {}", morphs["custom"].size());
                        for (std::size_t i = 0; i < morphs["custom"].size() && i < 25; ++i) {
                            text += std::format(" {}={:.2f}", morphs["custom"][i].value("name", std::string("?")), morphs["custom"][i].value("value", 0.0f));
                        }
                    }
                    if (morphs.contains("sculpt") && morphs["sculpt"].is_array()) {
                        for (const auto& part : morphs["sculpt"]) {
                            text += std::format(" | sculpt {}", part.value("host", std::string("?")));
                        }
                    }
                }
                std::map<std::string, std::vector<std::string>> bones;
                if (root.contains("transforms") && root["transforms"].is_array()) {
                    for (const auto& node : root["transforms"]) {
                        if (node.contains("keys") && node["keys"].is_array()) {
                            for (const auto& key : node["keys"]) {
                                bones[key.value("name", std::string("?"))].push_back(node.value("node", std::string("?")));
                            }
                        }
                    }
                }
                for (const auto& [mod, nodes] : bones) {
                    text += std::format(" | bones {} {}:", mod, nodes.size());
                    for (std::size_t i = 0; i < nodes.size() && i < 8; ++i) {
                        text += " " + nodes[i];
                    }
                }
                logger::info("RaceSwitch: {} shape now - {}", KeyText(a_key), text);
            } catch (const std::exception& e) {
                logger::info("RaceSwitch: {} shape not logged ({})", KeyText(a_key), e.what());
            }
        }

        // 0.4.166, UI thread: her look now kept as a_key's start look (once per menu session). a_when: log text.
        void SaveStartLook(RE::Actor* a_actor, const Key& a_key, std::string_view a_when)
        {
            {
                std::lock_guard lock(g_lock);
                if (g_startSaved.contains(a_key)) {
                    return;
                }
            }
            const auto name = StartName(a_key);
            if (!RealMenu::SaveSwitchPreset(a_actor, name)) {
                return;
            }
            WriteTng(a_actor, name);
            if (const auto hair = HairOf(a_actor)) {
                WriteHair(name, *hair);
            }
            auto            scales = ScalesOf(a_actor);
            auto            positions = PositionsOf(a_actor);
            auto            head = a_actor->IsPlayerRef() ? RealMenu::HeadNow{} : RealMenu::HeadOf(a_actor);
            auto            erin = a_actor->IsPlayerRef() ? PlayerErinText() : std::string();
            std::lock_guard lock(g_lock);
            g_startErin[a_key] = std::move(erin);
            g_startHeads[a_key] = std::move(head);
            g_startSaved.insert(a_key);
            g_files.insert(name);
            g_startScales[a_key] = std::move(scales);
            g_startPositions[a_key] = std::move(positions);
            logger::info("RaceSwitch: {} - its look kept for Reset race look ({}, {})", KeyText(a_key), a_when, FileTints(name));
            LogFaceShape(a_key, name);
        }

        // a_ms later (UI thread) the look is kept as the start look of the race + sex the actor has then - if this
        // is still the same step (a_ticket) and RaceMenu is open (0.4.167: the player's own RaceMenu too). a_key null: whatever she has then.
        void StartLookLater(std::optional<Key> a_key, int a_ticket, int a_ms, std::string a_when)
        {
            std::thread([a_key, a_ticket, a_ms, a_when = std::move(a_when)]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddUITask([a_key, a_ticket, a_when]() {
                    auto       actor = Target();
                    const auto now = KeyOf(actor.get());
                    auto       ui = RE::UI::GetSingleton();
                    if (a_ticket != g_ticket.load() || !now || (a_key && *now != *a_key) || !ui ||
                        !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                        return;
                    }
                    SaveStartLook(actor.get(), *now, a_when);
                    if (!a_key) {
                        std::lock_guard lock(g_lock);
                        g_openKey = *now;  // the menu's start race + sex (Leave and undo goes back to it)
                    }
                });
            }).detach();
        }

        std::set<std::string> TakeRaceMenuKeys(RE::Actor* a_actor, bool a_before, bool a_now);  // below, with the other key helpers

        // Right after a change: the old race's RaceMenu bone keys come off the actor (its look saved before the change has them).
        // Left on until its new look loads, they put the old head / body size on the new race for a second. The bones
        // themselves are drawn again in NewRace3D - the old race's body is still the one shown now.
        void TakeOffOldBones(RE::Actor* a_actor, const Key& a_before, const Key& a_now, int a_ticket, bool a_known, bool a_start)
        {
            const auto nodes = TakeRaceMenuKeys(a_actor, a_before.female, a_now.female);
            logger::info("RaceSwitch: {} - {} bone(s) of the old race's RaceMenu sizes / positions cleared at the change", KeyText(a_now), nodes.size());
            std::lock_guard lock(g_lock);
            g_oldBones = OldBones{ a_now, a_ticket, nodes, a_known, a_start, NowMs() + 1200 };
        }

        // A look file has RaceMenu's extra face sliders or a sculpt.
        bool HasFaceShape(const nlohmann::ordered_json& a_look)
        {
            if (!a_look.is_object() || !a_look.contains("morphs") || !a_look["morphs"].is_object()) {
                return false;
            }
            const auto& morphs = a_look["morphs"];
            return (morphs.contains("custom") && morphs["custom"].is_array() && !morphs["custom"].empty()) ||
                   (morphs.contains("sculpt") && morphs["sculpt"].is_array() && !morphs["sculpt"].empty());
        }

        // RaceMenu keeps the extra face sliders + sculpt per NPC, not per race: the first head after a change was built with the race
        // before's, the right ones came with the look's load 0.3 s later and the rebuild after it. Here they go into RaceMenu's data
        // before that first head is built: a_look's (its face parts, sliders, sculpt, weight), or none (null: a first visit).
        // Everything else in the file is what the NPC has right now, so nothing else changes. Only when either race has such data.
        void FaceShapeAtOnce(RE::Actor* a_actor, const Key& a_before, const Key& a_key, const nlohmann::ordered_json* a_look)
        {
            try {
                const auto folder = std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported");
                const auto read = [&](const std::string& a_name) {
                    std::ifstream in(folder / PathOf(a_name + ".jslot"));
                    return in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                };
                if (!(a_look && HasFaceShape(*a_look)) && !HasFaceShape(read(FileName(a_before)))) {
                    return;
                }
                auto         ui = RE::UI::GetSingleton();
                auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
                auto         movie = menu ? menu->uiMovie : nullptr;
                RE::GFxValue charGen;
                if (!movie || !movie->GetVariable(&charGen, "_global.skse.plugins.CharGen") || !charGen.IsObject() || !charGen.HasMember(RealMenu::kOriginalLoadPreset)) {
                    return;
                }
                const auto name = FileName(a_key) + "_Face";
                if (!RealMenu::SaveSwitchPreset(a_actor, name)) {
                    return;
                }
                {
                    std::lock_guard lock(g_lock);
                    g_files.insert(name);
                }
                auto root = read(name);
                if (!root.is_object()) {
                    return;
                }
                if (a_look) {
                    for (const char* part : { "headParts", "morphs", "actor", "faceTextures" }) {
                        if (a_look->contains(part)) {
                            root[part] = (*a_look)[part];
                        }
                    }
                } else if (root.contains("morphs") && root["morphs"].is_object()) {
                    root["morphs"]["custom"] = nlohmann::ordered_json::array();
                    root["morphs"].erase("sculpt");
                }
                root["tintInfo"] = nlohmann::ordered_json::array();  // the colours are on already
                {
                    std::ofstream out(folder / PathOf(name + ".jslot"), std::ios::trunc);
                    out << root.dump();
                }
                RealMenu::DropShiftedSculpt(folder / PathOf(name + ".jslot"), name);
                // RaceMenu's own function, without its 'preset loaded' event: no slider reload and no rebuild follow
                const auto   path = std::format("SKSE\\Plugins\\CharGen\\Exported\\{}.jslot", name);
                RE::GFxValue data, failed, args[3];
                movie->CreateObject(&data);
                args[0] = path.c_str();
                args[1] = data;
                args[2] = true;
                const bool called = charGen.Invoke(RealMenu::kOriginalLoadPreset, &failed, args, 3);
                logger::info("RaceSwitch: {} - {} before its head is built: {}", KeyText(a_key),
                    a_look ? "its own extra face sliders + sculpt put on" : "the old race's extra face sliders + sculpt taken off",
                    called && !(failed.IsBool() && failed.GetBool()) ? "ok" : "FAILED");
            } catch (const std::exception& e) {
                logger::warn("RaceSwitch: {} - face shape not changed before its head is built ({})", KeyText(a_key), e.what());
            }
        }

        // A Lazy Follower just came back to the race its preset is for, first time in this menu: its original colours, head and
        // hair colour go on before the new head is built. The rest comes with the look's load 0.3 s later (CleanFirstVisit); until
        // the rebuild after that the race's default head (Erin: bald) was shown. False: not such a follower.
        bool LfLookAtOnce(RE::Actor* a_actor, const Key& a_before, const Key& a_key, int a_ticket, std::string_view a_what)
        {
            nlohmann::ordered_json look;
            std::filesystem::path  dds;
            if (!RealMenu::LfOriginalLook(a_actor, look, dds)) {
                return false;
            }
            const auto name = FileName(a_key) + "_Clean";  // CleanFirstVisit writes it again
            {
                std::ofstream out(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(name + ".jslot"), std::ios::trunc);
                out << look.dump();
            }
            {
                std::lock_guard lock(g_lock);
                g_files.insert(name);
            }
            RealMenu::ColoursForNewRace(name);
            RealMenu::FaceFollowsRace(a_actor, a_what);
            FaceShapeAtOnce(a_actor, a_before, a_key, &look);
            RealMenu::PutHead(a_actor, RealMenu::HeadFromLook(a_actor, look), "its Lazy Followers look at the race / sex change");
            HairBackIfCurrent(a_key, a_ticket, HairOfFile(name), "its Lazy Followers look at the race / sex change");
            return true;
        }

        // After a change (UI thread, the handler has run): her tint list follows (RaceMenu NPC session), and 0.3 s later
        // (after the game's slider reload; Race Change Fix restored at TESSwitchRaceCompleteEvent, ~0.3 s after the change
        // - a 1 s delay lost the makeup there) a race + sex saved earlier in this menu session gets its look back, a first
        // visit gets the race's defaults (0.4.121).
        // a_saved: the look before the change was saved (its bone keys may come off).
        void AfterChange(RE::Actor* a_actor, const Key& a_before, std::string_view a_what, bool a_saved)
        {
            const auto now = KeyOf(a_actor);
            if (!now || *now == a_before) {
                // 0.4.177 diagnostic (user 2026-11-23: the first sex change snaps the slider back / the first race pick is
                // refused): a menu change call that changed nothing shows here
                bool pending = false;
                {
                    std::lock_guard lock(g_lock);
                    pending = g_pending.has_value();
                }
                logger::info("RaceSwitch: {} called - the game's handler changed nothing (still {}){}", a_what, KeyText(a_before),
                    pending ? " - a look is still being put back" : "");
                return;
            }
            // an Erin follower's Erin preset comes 1.5 s after it, with a new head
            RealMenu::HoldMenu(!a_actor->IsPlayerRef() && IsErinRace(now->race) ? 2400 : 1000, a_what);
            PartColours::Put(a_actor->GetActorBase(), {});  // like the hair colour: the look of the new race + sex brings its own
            RealMenu::TintsFollowRace(a_what);
            int  ticket = 0;
            bool known = false;
            bool start = false;  // Leave made this change: its start look goes on instead of its last one
            {
                std::lock_guard lock(g_lock);
                start = g_resetTo && *g_resetTo == *now && g_startSaved.contains(*now);
                if (start) {
                    g_resetTo.reset();
                }
                known = start || g_saved.contains(*now);  // this menu session only (no looks from earlier sessions)
                g_pending = *now;
                ticket = ++g_ticket;
            }
            if (a_saved) {
                TakeOffOldBones(a_actor, a_before, *now, ticket, known, start);
            }
            const auto look = start ? StartName(*now) : FileName(*now);
            RealMenu::ColoursForNewRace(known ? look : std::string());  // its colours at once, the rest of its look below
            if (!a_actor->IsPlayerRef() && !known && LfLookAtOnce(a_actor, a_before, *now, ticket, a_what)) {
                g_hairBefore = HairOf(a_actor);
            } else if (!a_actor->IsPlayerRef()) {
                // the hair colour too (it came 1 s later); a first visit back on its plugin race + sex gets its plugin's with its look
                const bool ownFirst = !known && RealMenu::OwnFaceAtOnce(a_actor);
                if (ownFirst) {
                    FaceShapeAtOnce(a_actor, a_before, *now, nullptr);
                }
                if (!known && !ownFirst) {
                    RealMenu::FaceFollowsRace(a_actor, a_what);
                    FaceShapeAtOnce(a_actor, a_before, *now, nullptr);
                    // the race's own hair colour, as the player gets it - not the old race's
                    if (const auto color = RealMenu::RaceHairColor(a_actor)) {
                        g_hairBefore = HairLook{ false, *color };
                    }
                }
                if (known) {
                    RealMenu::HeadNow head;
                    {
                        std::lock_guard lock(g_lock);
                        auto&           heads = start ? g_startHeads : g_heads;
                        if (auto it = heads.find(*now); it != heads.end()) {
                            head = it->second;
                        }
                    }
                    {
                        std::ifstream in(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(look + ".jslot"));
                        if (const auto saved = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json(); saved.is_object()) {
                            FaceShapeAtOnce(a_actor, a_before, *now, &saved);
                        }
                    }
                    RealMenu::PutHead(a_actor, head, "at the race / sex change");  // before its new head is built, no start face first
                }
                if (!ownFirst) {
                    HairBackIfCurrent(*now, ticket, known ? HairOfFile(look) : g_hairBefore, "at the race / sex change");
                }
            }
            logger::info("RaceSwitch: {} -> {} ({}): {} in 0.3 s", KeyText(a_before), KeyText(*now), a_what,
                start ? "its look from the start goes back on" : known ? "its saved look (this menu session) goes back on" : "first visit - the old look is taken out");
            // Why: light brows on a UBE race, only after an Erin visit in the same session.
            // ErinRace keeps its 'is Erin' answer per actor and puts Erin colours on her head parts at every rebuild -
            // after leaving Erin it is asked again, once her look (and the race overlay clear) is on (as Reset, 0.4.188)
            const bool fromErin = IsErinRace(a_before.race) && !IsErinRace(now->race);
            std::thread([key = *now, ticket, known, start, fromErin]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                if (fromErin) {
                    std::thread([]() {
                        std::this_thread::sleep_for(std::chrono::milliseconds(500));
                        SKSE::GetTaskInterface()->AddTask([]() {
                            if (auto actor = Target()) {
                                ErinReverify(actor.get(), "race change away from Erin");
                            }
                        });
                    }).detach();
                }
                SKSE::GetTaskInterface()->AddUITask([key, ticket, known, start]() {
                    // Marks where a hang is (2026-11-19 11:24 freeze on a sex change came before this step)
                    logger::info("RaceSwitch: {} - the 0.3 s step starts", KeyText(key));
                    Probe::HeapCheck("race / sex 0.3 s step start");
                    if (auto actor = Target()) {
                        NewRace3D(actor.get());  // again: its 3D may have come after the rebuild call
                    }
                    ClearPaintsForSwitch(key);  // before this race's look (its own paints) goes on
                    Probe::HeapCheck("after ClearPaintsForSwitch");
                    if (start) {
                        if (ticket == g_ticket.load() && KeyOf(Target().get()) == key) {
                            ResetRaceLook();
                            logger::info("RaceSwitch: back to its look at the menu's open (race + sex + look)");
                        }
                    } else if (known) {
                        Restore(key, ticket);
                    } else {
                        CleanFirstVisit(key, ticket);
                    }
                    Probe::HeapCheck(known ? "after Restore (saved look back)" : "after CleanFirstVisit");
                });
            }).detach();
            ErinPresetLater(*now, ticket, known);  // an Erin LF follower's Erin preset (0.4.160: first visit only)
            // Once its look is on (0.3 s load, 1 s scales, Erin skin 1.5 s) it becomes this race's start look
            StartLookLater(*now, ticket, 2000, "first time on this race + sex in this session");
        }

        // An NPC's paints off with RaceMenu 0.4.16 / UBE's skee: its node overrides and what its paint shapes show, textures too (the
        // script function RevertOverlays leaves the texture on in these versions).
        void TakeOffOldPaints(RE::Actor* a_actor)
        {
            // Version 1 skee (0.4.16 / UBE SE): node overrides keyed by object handle (0.4.16) or form ID (UBE);
            // its overlay reverts run at once (no queued task in these builds) - this is the UI task, as on AE
            const auto& sk = Skee::Get();
            const auto  skee = Skee::Base();
            if (sk.overridesByHandle) {
                auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
                auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
                if (!policy) {
                    return;
                }
                const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(RE::FormType::Reference), a_actor);
                reinterpret_cast<void (*)(void*, RE::VMHandle)>(skee + sk.removeNodeOverrides)(reinterpret_cast<void*>(skee + sk.overrideObject), handle);
            } else {
                reinterpret_cast<void (*)(void*, RE::FormID)>(skee + sk.removeNodeOverrides)(reinterpret_cast<void*>(skee + sk.overrideObject),
                    a_actor->GetFormID());
            }
            using Revert = void (*)(void*, RE::TESObjectREFR*, bool);
            reinterpret_cast<Revert>(skee + sk.revertOverlays)(reinterpret_cast<void*>(skee + sk.overlayInterface), a_actor, true);
            reinterpret_cast<Revert>(skee + sk.revertHeadOverlays)(reinterpret_cast<void*>(skee + sk.overlayInterface), a_actor, true);
        }

        // 0.4.232 (user video 2026-11-28 16-35-15: Delphine's chest body paint on the next race; LoadPreset only ADDS a
        // look's paints): an NPC's paints (skee node overrides: face / body / hand / feet paint) taken off and her paint
        // shapes reverted (queued, before the load's own queued paint update), so only the new race's own look - saved with
        // its paints - brings any back. The old race's paints are in its look saved before the change. Not for the player
        // (RaceMenu's own behaviour: paints stay across races).
        void ClearPaintsForSwitch(const Key& a_key)
        {
            auto actor = Target();
            if ((!g_paintsV1 && (!g_override || !g_overlay)) || !actor || actor->IsPlayerRef()) {
                return;
            }
            if (g_paintsV1) {
                TakeOffOldPaints(actor.get());
            } else {
                g_override->RemoveAllNodeOverridesByReference(actor.get());
                g_overlay->RevertOverlays(actor.get(), true, false);
                g_overlay->RevertHeadOverlays(actor.get(), true, false);
            }
            logger::info("RaceSwitch: {} - the old race's paints taken off it (this race's own look brings its paints back)", KeyText(a_key));
        }

        // Shared body of both hooks: save, body sliders (0.4.123) + MUSE keys (0.4.124) off - only with a saved look to
        // bring them back - run the game's handler, then restore if known.
        void AroundChange(void (*a_original)(void*), void* a_args, std::string_view a_what)
        {
            auto                    actor = Target();
            const auto              before = KeyOf(actor.get());
            std::vector<MorphValue> takenOff;
            std::vector<MuseNode>   museOff;
            RealMenu::GuardPlayerReloads(0);  // a new change's reload must not keep the old race + sex's tints
            if (before) {
                TraceTints(std::format("before the {} ({})", a_what, KeyText(*before)));
            }
            g_hairBefore = HairOf(actor.get());  // a first visit keeps it
            Probe::HeapCheck("race / sex change start");
            const bool saved = actor && before && SaveCurrent(actor.get(), *before);
            if (actor && actor->IsPlayerRef()) {
                RealMenu::KeepOwnFaceForChange();  // with its body sliders still on
            }
            if (saved) {
                takenOff = TakeOffBodySliders(actor.get(), *before);
                museOff = TakeOffMuse(actor.get(), *before);
            }
            Probe::HeapCheck("after saving the old look + body sliders / MUSE off");
            if (actor && !actor->IsPlayerRef()) {
                TngPreCover(actor.get());  // the new body is built with TNG's cover on
            }
            a_original(a_args);
            if (actor) {
                FitSkinToRace(actor.get(), a_what);  // before the 0.3 s step's look load rebuilds its body
            }
            Probe::HeapCheck("after the game's race / sex change");
            TraceTints(std::format("right after the {} (game handler done)", a_what));
            if (actor && before) {
                const auto now = KeyOf(actor.get());
                if (!now || *now == *before) {
                    PutBackBodySliders(actor.get(), takenOff);
                    PutBackMuse(actor.get(), *before, museOff);
                }
                AfterChange(actor.get(), *before, a_what, saved);
                if (!actor->IsPlayerRef()) {
                    TngRecheckLater(actor->GetHandle(), 1500, std::format("after the {}", a_what));  // TNG's cover item
                }
            }
            Probe::HeapCheck("after AfterChange");
        }

        // The menu's ChangeRace callback.
        struct ChangeRaceHook
        {
            static void Thunk(void* a_args)
            {
                RealMenu::HoldMenuCamera(4000);  // its reload's camera move keeps the zoom
                RealMenu::KeepFaceEmpty("race change");  // UBE races start with it
                AroundChange(Original, a_args, "race change");
            }
            static inline void (*Original)(void*) = nullptr;
        };

        // The menu's ChangeSex callback.
        struct ChangeSexHook
        {
            static void Thunk(void* a_args)
            {
                const auto since = NowMs() - g_putBackAt.load();
                if (g_putBackAt.load() != 0 && since >= 0 && since < 250) {  // the snap-back
                    logger::info("RaceSwitch: sex change {} ms after a look was put back - ignored (not the user: it undid the change)", since);
                    return;
                }
                RealMenu::HoldMenuCamera(4000);  // its reload's camera move keeps the zoom
                RealMenu::KeepFaceEmpty("sex change");
                AroundChange(Original, a_args, "sex change");
            }
            static inline void (*Original)(void*) = nullptr;
        };

        // Her NPC record's race + sex marked as changed, so the save
        // stores what she has now. A switch to her plugin's own race (Ciel: Nord) dropped the record's race change flag
        // and the switch back did not set it again: the save kept no race, every load built her 3D as Nord (Mu Skeleton
        // Editor's IsSkeleton = the human skeleton -> SOFTBODY's doubled breast bones) until Lazy Followers set Erin.
        void MarkRaceForSave(const std::set<RE::FormID>& a_refs)
        {
            for (const auto id : a_refs) {
                auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                auto npc = actor && !actor->IsPlayerRef() ? actor->GetActorBase() : nullptr;
                if (!npc || !RealMenu::LookStaysInSave(actor)) {
                    continue;  // nothing of an NPC's look goes into the save
                }
                npc->AddChange(RE::TESNPC::ChangeFlags::kRace | RE::TESNPC::ChangeFlags::kGender);
                logger::info("RaceSwitch: menu closed - {} [{:08X}]: race {} + sex kept in the save", npc->GetName(), id,
                    npc->race ? npc->race->GetFormEditorID() : "none");
            }
        }

        // Forgets the menu session; on close its files are deleted (0.5.14: its race / sex looks are not kept).
        void ResetSession(bool a_deleteFiles)
        {
            std::set<std::string> files;
            std::set<RE::FormID>   touched;  // NPCs of this session (MarkRaceForSave)
            {
                std::lock_guard lock(g_lock);
                ++g_ticket;
                RealMenu::GuardPlayerReloads(0);
                if (!a_deleteFiles) {
                    g_undoing = false;  // a new menu: an undo that never closed the old one is over
                    g_leftByUndo = false;
                }
                if (a_deleteFiles && g_undoing.exchange(false)) {
                    // 0.4.167 Leave and undo
                    logger::info("RaceSwitch: menu closed by Leave and undo");
                    g_leftByUndo = true;  // RealMenu's End saves nothing either
                } else if (a_deleteFiles) {
                    g_leftByUndo = false;
                    for (const auto& key : g_saved) {
                        touched.insert(key.ref);
                    }
                }
                g_saved.clear();
                g_pending.reset();
                g_startSaved.clear();
                g_startScales.clear();
                g_startPositions.clear();
                g_startHeads.clear();
                g_startErin.clear();
                g_resetTo.reset();
                g_openKey.reset();
                g_undo.clear();
                g_undoAt = 0;
                g_undoOpen.reset();
                g_scalesPending.clear();
                g_oldBones.reset();
                g_heads.clear();
                ++g_undoGo;
                ++g_editTick;
                g_undoBusy = false;
                g_undoApplying = false;
                g_undoQueue = 0;
                files.swap(g_files);
            }
            if (!a_deleteFiles) {
                return;
            }
            if (auto actor = Target(); actor && !actor->IsPlayerRef()) {
                touched.insert(actor->GetFormID());  // a session without a switch also repairs a save that lost her race
            }
            MarkRaceForSave(touched);
            for (const auto& name : files) {
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(name + ".jslot"), ec);
                std::filesystem::remove(std::filesystem::path("Data/Textures/CharGen/Exported") / PathOf(name + ".dds"), ec);
            }
            if (!files.empty()) {
                logger::info("RaceSwitch: menu closed - {} race / sex look file(s) deleted", files.size());
            }
        }

        // RaceSex Menu opened / closed: a new menu session.
        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                    ResetSession(!a_event->opening);
                    if (a_event->opening) {
                        // The look at the menu's start (after the open-time steps) for Reset race look (0.4.167: player too)
                        StartLookLater(std::nullopt, g_ticket.load(), 1500, "session start");
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // 0.4.130 co-save: one record per kept race + sex look (0.5.14: no longer written; older saves' records are
        // read for their actor + race only).
        constexpr std::uint32_t kSaveId = 'SRMN';
        constexpr std::uint32_t kLookRecord = 'RSLK';
        constexpr std::uint32_t kLookVersion = 3;  // newest version written (0.4.135); 1-3 are read

        // Windows' own compression (Cabinet.dll, Windows 8+; CommonLib builds for Windows 7 headers, so the
        // calls are looked up at run time). Null entries: not available - looks are written plain.
        struct Cabinet
        {
            using Create = BOOL(WINAPI*)(DWORD, void*, void**);
            using Run = BOOL(WINAPI*)(void*, const void*, SIZE_T, void*, SIZE_T, SIZE_T*);
            using Close = BOOL(WINAPI*)(void*);
            Create createCompressor = nullptr;
            Run    compress = nullptr;
            Close  closeCompressor = nullptr;
            Create createDecompressor = nullptr;
            Run    decompress = nullptr;
            Close  closeDecompressor = nullptr;
        };

        // The Cabinet.dll calls (looked up once).
        const Cabinet& CabinetCalls()
        {
            static const Cabinet calls = [] {
                Cabinet c;
                if (auto dll = LoadLibraryW(L"cabinet.dll")) {
                    c.createCompressor = reinterpret_cast<Cabinet::Create>(GetProcAddress(dll, "CreateCompressor"));
                    c.compress = reinterpret_cast<Cabinet::Run>(GetProcAddress(dll, "Compress"));
                    c.closeCompressor = reinterpret_cast<Cabinet::Close>(GetProcAddress(dll, "CloseCompressor"));
                    c.createDecompressor = reinterpret_cast<Cabinet::Create>(GetProcAddress(dll, "CreateDecompressor"));
                    c.decompress = reinterpret_cast<Cabinet::Run>(GetProcAddress(dll, "Decompress"));
                    c.closeDecompressor = reinterpret_cast<Cabinet::Close>(GetProcAddress(dll, "CloseDecompressor"));
                }
                return c;
            }();
            return calls;
        }

        constexpr DWORD kXpressHuff = 4;  // COMPRESS_ALGORITHM_XPRESS_HUFF
        // Largest unpacked file taken from a save; more = broken co-save record (no huge allocation). A look's text is ~100 KB.
        // A face colour .dds is as large as its texture: 4096 x 4096 uncompressed = 64 MB + header, 8192 with mipmaps ~341 MB.
        constexpr std::uint32_t kMaxLookText = 64u << 20;
        constexpr std::uint32_t kMaxLookDds = 512u << 20;

        // A look's text compressed (XPRESS Huffman) - JSON shrinks ~10x. Empty on failure (the caller writes it plain).
        std::string Pack(const std::string& a_text)
        {
            const auto& cab = CabinetCalls();
            void*       handle = nullptr;
            if (!cab.createCompressor || !cab.compress || !cab.closeCompressor || !cab.createCompressor(kXpressHuff, nullptr, &handle)) {
                return {};
            }
            SIZE_T need = 0;
            cab.compress(handle, a_text.data(), a_text.size(), nullptr, 0, &need);
            std::string out(need, '\0');
            const bool  ok = need && cab.compress(handle, a_text.data(), a_text.size(), out.data(), out.size(), &need);
            cab.closeCompressor(handle);
            if (!ok) {
                return {};
            }
            out.resize(need);
            return out;
        }

        // Packed text back (a_size = the original length).
        bool Unpack(const std::string& a_packed, std::uint32_t a_size, std::string& a_text)
        {
            const auto& cab = CabinetCalls();
            void*       handle = nullptr;
            if (!cab.createDecompressor || !cab.decompress || !cab.closeDecompressor || !cab.createDecompressor(kXpressHuff, nullptr, &handle)) {
                return false;
            }
            a_text.assign(a_size, '\0');
            SIZE_T     got = 0;
            const bool ok = cab.decompress(handle, a_packed.data(), a_packed.size(), a_text.data(), a_text.size(), &got) && got == a_size;
            cab.closeDecompressor(handle);
            return ok;
        }

        // Writes a value's bytes into the open record.
        template <class T>
        bool WriteValue(SKSE::SerializationInterface* a_intfc, const T& a_value)
        {
            return a_intfc->WriteRecordData(&a_value, sizeof(T));
        }

        // Writes a string (length, then bytes) into the open record.
        bool WriteText(SKSE::SerializationInterface* a_intfc, const std::string& a_text)
        {
            const auto size = static_cast<std::uint32_t>(a_text.size());
            return WriteValue(a_intfc, size) && (!size || a_intfc->WriteRecordData(a_text.data(), size));
        }

        // Reads a string written by WriteText. 0.4.146: a length past a_max (the record's size) = broken record (no
        // huge allocation from a damaged save).
        bool ReadText(SKSE::SerializationInterface* a_intfc, std::string& a_text, std::uint32_t a_max)
        {
            std::uint32_t size = 0;
            if (a_intfc->ReadRecordData(&size, sizeof(size)) != sizeof(size) || size > a_max) {
                return false;
            }
            a_text.resize(size);
            return !size || a_intfc->ReadRecordData(a_text.data(), size) == size;
        }

        // 0.4.171 (user: an older save showed Vicky with a look from later - her Lazy Followers preset files live outside
        // the save, one copy for every save): each preset file this plugin wrote over (the ones with a "<file>.srmnpc.bak"
        // original next to them: her .jslot, face colour .dds, Erin preset .ini) goes into the save, and on load comes back
        // before Lazy Followers applies it. A save that has the file list but not a file = made before that file was
        // edited: its original goes back (and the backup goes, like Reset Lazy Follower). Saves from before 0.4.171 (no
        // list) are left alone.
        constexpr std::uint32_t kFileListRecord = 'PFHD';  // the list is in this save (count of files)
        constexpr std::uint32_t kFileRecord = 'PFIL';      // one file: path, packed flag, size, bytes
        constexpr std::uint32_t kFileVersion = 1;
        // Backups are "SRMNPC_<file>.bak" (RealMenu::SideFile)
        std::atomic<bool>       g_oldSave{ false };  // the last load had no preset file list

        // Every edited preset file (path as "Data/..." with '/'): the files with a .srmnpc.bak, except the race note.
        std::vector<std::string> EditedPresetFiles()
        {
            return LookFiles::BackedUp();
        }

        // A whole file as bytes (false: not readable).
        bool ReadFileBytes(const std::string& a_path, std::string& a_out)
        {
            std::ifstream in(a_path, std::ios::binary);
            if (!in) {
                return false;
            }
            a_out.assign(std::istreambuf_iterator<char>(in), {});
            return true;
        }

        // Writes a whole file (false: not written).
        bool WriteFileBytes(const std::string& a_path, const std::string& a_bytes)
        {
            std::ofstream out(a_path, std::ios::binary | std::ios::trunc);
            out.write(a_bytes.data(), static_cast<std::streamsize>(a_bytes.size()));
            return static_cast<bool>(out);
        }

        // 0.4.201 (user 2026-11-26: Tuthul's face broken after loading a save made before a Reset NPC - the reset had
        // deleted her own look files, which every save shares): default NPCs' own looks (RealMenu, "SRMNPC_*" / older "ShowRaceMenu_*" .jslot in
        // CharGen\Exported + .dds in Textures\CharGen\Exported) go into each save too. kOwnListRecord marks a save that has
        // them: on its load own looks made after it are set aside (".srmnpc.later"), so the save shows its own looks only.
        constexpr std::uint32_t kOwnListRecord = 'POWN';
        // set-aside own looks are "SRMNPC_<file>.later" (RealMenu::SideFile)

        constexpr std::uint32_t kPlayerLookRecord = 'PLLK';  // what a replacer's preset gave the player (RealMenu::PlayerLookForSave)

        constexpr std::uint32_t kPartColourRecord = 'PLBC';  // the player's own beard / eyebrow colour (RealMenu::PlayerPartColoursForSave)
        constexpr std::uint32_t kOwnFaceRecord = 'PLOF';  // the player's own look from before an NPC's preset (RealMenu::OwnFaceForSave): size, packed text

        // Every own look file now (path as "Data/..." with '/').
        std::vector<std::string> OwnLookFiles()
        {
            std::vector<std::string> out;
            for (const auto& name : LookFiles::Names()) {
                out.push_back(LookFiles::Text(LookFiles::Jslot(name)));
            }
            for (const auto& name : LookFiles::Names(true)) {
                out.push_back(LookFiles::Text(LookFiles::Dds(name)));
            }
            return out;
        }

        // Every save keeps a full copy of its own look
        // files and puts them back on its load, so a look set aside on loading an older save is never needed again.
        // Deletes every set-aside own look file ("SRMNPC_<own look file>.later") in both look folders; returns the count.
        int DeleteSetAsideLooks()
        {
            int gone = 0;
            for (const auto& path : LookFiles::SetAside()) {
                if (LookFiles::KeepRemoved(path, PathText(path.filename()))) {
                    logger::info("RaceSwitch: {} - a copy kept in {}", PathText(path.filename()), LookFiles::kRemoved);
                }
                std::error_code ec;
                if (std::filesystem::remove(path, ec)) {
                    ++gone;
                } else if (ec) {
                    logger::warn("RaceSwitch: {} not deleted ({})", PathText(path), ec.message());
                }
            }
            return gone;
        }

        constexpr std::uint32_t kFollowerRecord = 'LFVR';  // edited Lazy Followers presets: count, then name + number of the contents each

        std::map<std::string, std::uint64_t> g_followerFiles;  // ... of the loaded save (main thread / load callback)

        // The number of a Lazy Followers preset's contents (0: no file).
        std::uint64_t PresetNumber(const std::string& a_preset)
        {
            std::string data;
            return ReadFileBytes(std::string(LookFiles::kOldLooks) + "/" + a_preset + ".jslot", data) && !data.empty() ?
                       ColourStore::ContentId(data.data(), data.size()) :
                       0;
        }

        // Game save: no look files at all - the ones on the drive count in every save. Only which version of a follower's edited
        // preset the save goes with (its race is in Lazy Followers' own save data). No kFileListRecord / kOwnListRecord: the
        // version with looks per save would take an empty list for 'none' and undo the edits.
        void SaveFollowerVersions(SKSE::SerializationInterface* a_intfc)
        {
            std::vector<std::pair<std::string, std::uint64_t>> list;
            for (const auto& path : EditedPresetFiles()) {
                if (path.starts_with(LookFiles::kOldLooks) && path.ends_with(".jslot")) {
                    const auto name = PathText(PathOf(path).stem());
                    list.emplace_back(name, PresetNumber(name));
                }
            }
            bool ok = a_intfc->OpenRecord(kFollowerRecord, kFileVersion) && WriteValue(a_intfc, static_cast<std::uint32_t>(list.size()));
            for (const auto& [name, id] : list) {
                ok = ok && WriteText(a_intfc, name) && WriteValue(a_intfc, id);
            }
            if (!ok) {
                logger::warn("RaceSwitch: the versions of {} edited Lazy Followers preset(s) not written to this save", list.size());
            }
            logger::info("RaceSwitch: no look files in this save; it goes with {} edited Lazy Followers preset(s)", list.size());
        }

        // Game load, after the records were read: the save's preset files back on disk (0.4.171).
        // a_refs: face colour files the save only names (path -> stored file).
        // a_leftovers: own looks that go (GlobalLooks), which keeps all others that are not in the save.
        void LoadPresetFiles(bool a_hasList, const std::map<std::string, std::string>& a_files, const std::map<std::string, ColourStore::Ref>& a_refs,
            bool a_hasOwnList, const std::vector<std::string>& a_leftovers)
        {
            g_oldSave = !a_hasList;  // RealMenu::RescueOldSaveRaces after the load
            if (!a_hasList) {
                logger::info("RaceSwitch: no look files in this save - the ones on the drive are used");
                return;
            }
            int put = 0;
            for (const auto& [path, data] : a_files) {
                std::string now;
                const bool  have = ReadFileBytes(path, now);
                if (have && !LookFiles::IsOwnPath(path)) {
                    continue;  // a Lazy Follower's preset: the file on the drive counts in every save
                }
                if (have && (now == data || (LookPack::MadeFrom(now.data(), now.size()) != 0 &&
                                             LookPack::MadeFrom(now.data(), now.size()) == LookPack::FileId(data.data(), data.size())))) {
                    continue;  // the same, or this save's file made smaller since (LookPack)
                }
                std::error_code ec;
                const auto      backup = RealMenu::SideFile(path, "bak");
                // No backup of our own files (own looks, SRMNPC_*): they are no original, and their backup name
                // was read back without the prefix ("Sven_..." files)
                const bool ours = LookFiles::IsOwnPath(path) || PathText(PathOf(path).filename()).starts_with("SRMNPC_");
                if (have && !ours && !std::filesystem::exists(backup, ec)) {
                    std::filesystem::create_directories(backup.parent_path(), ec);
                    std::filesystem::copy_file(PathOf(path), backup, ec);  // reset since that save: what is there now is the original
                }
                if (have && ours && LookFiles::KeepRemoved(PathOf(path), PathText(PathOf(path).filename()))) {
                    logger::info("RaceSwitch: {} - the look it had now: a copy kept in {}", path, LookFiles::kRemoved);
                }
                std::filesystem::create_directories(PathOf(path).parent_path(), ec);
                if (WriteFileBytes(path, data)) {
                    ++put;
                    logger::info("RaceSwitch: {} - put back as it was in this save", path);
                }
            }
            const auto inSave = [&](const std::string& a_path) { return a_files.contains(a_path) || a_refs.contains(a_path); };
            int        plain = 0;
            for (const auto& [path, ref] : a_refs) {
                const auto now = ColourStore::Of(PathOf(path));
                if (now && (now->id == ref.id || !LookFiles::IsOwnPath(path))) {
                    continue;  // the same, or a Lazy Follower's
                }
                const auto stored = ColourStore::Find(ref);
                if (stored.empty()) {  // deleted, or a save from another PC
                    if (now) {
                        logger::warn("RaceSwitch: {} - this save's version of it is not in the shared folder any more, the newest one stays", path);
                        continue;
                    }
                    const auto jslot = a_files.find([&]() {
                        std::string ext;
                        const auto  look = LookFiles::NameOf(path, ext);
                        return look.empty() ? std::string() : LookFiles::Text(LookFiles::Jslot(look));
                    }());
                    if (ColourStore::WritePlain(PathOf(path), jslot != a_files.end() ? jslot->second : std::string())) {
                        ++plain;
                        logger::warn("RaceSwitch: {} is not in the shared folder any more - only its skin colour for now: load its preset again or press Done "
                                     "on that NPC in RaceMenu",
                            path);
                    }
                    continue;
                }
                if (now) {  // the stored file made smaller since (LookPack)?
                    std::string head(128, '\0'), data;
                    if (std::ifstream in(PathOf(path), std::ios::binary); in && in.read(head.data(), 128)) {
                        if (const auto from = LookPack::MadeFrom(head.data(), head.size());
                            from != 0 && ReadFileBytes(LookFiles::Text(stored), data) && from == LookPack::FileId(data.data(), data.size())) {
                            continue;
                        }
                    }
                }
                std::error_code ec;
                const auto      backup = RealMenu::SideFile(path, "bak");
                const bool      ours = LookFiles::IsOwnPath(path) || PathText(PathOf(path).filename()).starts_with("SRMNPC_");
                if (now && !ours && !std::filesystem::exists(backup, ec)) {
                    std::filesystem::create_directories(backup.parent_path(), ec);
                    std::filesystem::copy_file(PathOf(path), backup, ec);  // as above
                }
                std::filesystem::create_directories(PathOf(path).parent_path(), ec);
                std::filesystem::copy_file(stored, PathOf(path), std::filesystem::copy_options::overwrite_existing, ec);
                if (!ec) {
                    ++put;
                    logger::info("RaceSwitch: {} - put back as it was in this save (from the shared folder)", path);
                } else {
                    logger::warn("RaceSwitch: {} not put back ({})", path, ec.message());
                }
            }
            if (put) {
                LookPack::QueueLooks();  // an older save's big face colour files
            }
            if (put) {
                logger::info("RaceSwitch: {} file(s) that were not on the drive any more put back from this save", put);
            }
            // The save brought a look's
            // .jslot but not its face tint .dds (an Auto Save made right after Done, before MO2 showed skee's .dds) -
            // a set-aside .dds of the same look is taken back (else the look is never put on)
            for (const auto& [path, data] : a_files) {
                std::string ext;
                const auto  look = LookFiles::NameOf(path, ext);
                if (look.empty() || ext != ".jslot") {
                    continue;
                }
                const auto dds = LookFiles::Text(LookFiles::Dds(look));
                std::error_code ec;
                if (inSave(dds) || std::filesystem::exists(PathOf(dds), ec)) {
                    continue;
                }
                const auto aside = RealMenu::SideFile(dds, "later");
                if (std::filesystem::exists(aside, ec)) {
                    std::filesystem::rename(aside, PathOf(dds), ec);
                    logger::info("RaceSwitch: {} - not in this save, its set-aside file taken back ({})", dds, ec ? ec.message() : "ok");
                }
            }
            // Own looks made after this save (not in it) are set aside - a later save puts them back on its load
            // And then deleted (that later save has its own copy of them) - no .later files left behind
            int later = 0;
            if (a_hasOwnList) {
                for (const auto& path : OwnLookFiles()) {
                    if (inSave(path)) {
                        continue;
                    }
                    std::string ext;
                    if (const auto look = LookFiles::NameOf(path, ext); ext == ".dds" && a_files.contains(LookFiles::Text(LookFiles::Jslot(look)))) {
                        continue;  // its .jslot is in this save (the .dds was missing from it) - kept
                    } else if (GlobalLooks::On() && std::ranges::find(a_leftovers, look) == a_leftovers.end()) {
                        continue;  // the looks on the drive are the ones of every save
                    }
                    std::error_code ec;
                    std::filesystem::rename(PathOf(path), RealMenu::SideFile(path, "later"), ec);
                    if (ec) {
                        std::filesystem::remove(RealMenu::SideFile(path, "later"), ec);
                        ec.clear();
                        std::filesystem::rename(PathOf(path), RealMenu::SideFile(path, "later"), ec);
                    }
                    if (!ec) {
                        ++later;
                        logger::info("RaceSwitch: {} - own look made after this save: set aside", path);
                    }
                }
            } else {
                logger::info("RaceSwitch: this save has no own look list (made before 0.4.201) - own looks left as they are");
            }
            if (const int gone = DeleteSetAsideLooks(); gone > 0) {
                logger::info("RaceSwitch: {} set-aside own look file(s) (.later) deleted - every save keeps its own copy", gone);
            }
            RealMenu::RescanOwnLooks(std::format("game load: {} own look file(s) from the save, {} set aside", put, later));
        }

        std::atomic<bool> g_saveWritten{ false };

        // Game save: the preset files only (0.5.14: race / sex looks are no longer kept in the save).
        void OnGameSave(SKSE::SerializationInterface* a_intfc)
        {
            g_saveWritten = true;  // the save is being written (BodiesOutOfSave)
            SaveFollowerVersions(a_intfc);
            if (const auto look = RealMenu::PlayerLookForSave();
                !look.empty() && (!a_intfc->OpenRecord(kPlayerLookRecord, kFileVersion) || !WriteText(a_intfc, look))) {
                logger::warn("RaceSwitch: the preset look of your character was not fully written to this save");
            }
            if (const auto colours = RealMenu::PlayerPartColoursForSave();
                !colours.empty() && (!a_intfc->OpenRecord(kPartColourRecord, kFileVersion) || !WriteText(a_intfc, colours))) {
                logger::warn("RaceSwitch: your beard / eyebrow colour was not written to this save");
            }
            if (const auto face = RealMenu::OwnFaceForSave(); !face.empty()) {
                const auto packed = Pack(face);
                const auto size = packed.empty() ? 0u : static_cast<std::uint32_t>(face.size());  // 0 = not packed
                if (!a_intfc->OpenRecord(kOwnFaceRecord, kFileVersion) || !WriteValue(a_intfc, size) || !WriteText(a_intfc, size ? packed : face)) {
                    logger::warn("RaceSwitch: your character's own look (for Reset Player) was not fully written to this save");
                }
            }
            Teleport::OnSave(a_intfc);
            HairPos::OnSave(a_intfc);  // the player's real Hair Positioner values if saved inside a swap
        }

        // Game load: the save's preset files (+ 0.5.14 an older save's kept looks: their actor + race only).
        void OnGameLoad(SKSE::SerializationInterface* a_intfc)
        {
            std::lock_guard lock(g_lock);
            g_oldKeptRaces.clear();
            std::uint32_t type = 0, version = 0, length = 0;
            int           oldLooks = 0;
            bool                               hasFileList = false;
            bool                               hasOwnList = false;
            std::map<std::string, std::string>      files;
            std::map<std::string, ColourStore::Ref> named;  // paths as the save has them
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                if (type == Teleport::kPlacedRecord) {
                    Teleport::OnLoadRecord(a_intfc);
                    continue;
                }
                if (type == HairPos::kRepairRecord) {
                    HairPos::OnLoadRecord(a_intfc, version);
                    continue;
                }
                if (type == kPlayerLookRecord && version == kFileVersion) {
                    if (std::string look; ReadText(a_intfc, look, length)) {
                        RealMenu::PlayerLookFromSave(look);
                    }
                    continue;
                }
                if (type == kPartColourRecord && version == kFileVersion) {
                    if (std::string colours; ReadText(a_intfc, colours, length)) {
                        RealMenu::PlayerPartColoursFromSave(colours);
                    }
                    continue;
                }
                if (type == kOwnFaceRecord && version == kFileVersion) {
                    std::uint32_t size = 0;
                    std::string   data, face;
                    if (a_intfc->ReadRecordData(&size, sizeof(size)) == sizeof(size) && size <= kMaxLookText && ReadText(a_intfc, data, length) &&
                        (!size || Unpack(data, size, face))) {
                        RealMenu::OwnFaceFromSave(size ? face : data);
                    } else {
                        logger::warn("RaceSwitch: your character's own look (for Reset Player) in this save could not be read");
                    }
                    continue;
                }
                if (type == kFileListRecord && version == kFileVersion) {
                    hasFileList = true;
                    continue;
                }
                if (type == kOwnListRecord && version == kFileVersion) {
                    hasOwnList = true;
                    continue;
                }
                if (type == kFollowerRecord && version == kFileVersion) {
                    std::uint32_t count = 0;
                    a_intfc->ReadRecordData(&count, sizeof(count));
                    for (std::uint32_t i = 0; i < count; ++i) {
                        std::string   name;
                        std::uint64_t id = 0;
                        if (!ReadText(a_intfc, name, length) || a_intfc->ReadRecordData(&id, sizeof(id)) != sizeof(id)) {
                            break;
                        }
                        g_followerFiles[name] = id;
                    }
                    continue;
                }
                if (type == ColourStore::kReferenceRecord && version == kFileVersion) {
                    std::string      path;
                    ColourStore::Ref ref;
                    if (ReadText(a_intfc, path, length) && a_intfc->ReadRecordData(&ref.id, sizeof(ref.id)) == sizeof(ref.id) &&
                        a_intfc->ReadRecordData(&ref.size, sizeof(ref.size)) == sizeof(ref.size) && path.starts_with("Data/") &&
                        path.find("..") == std::string::npos && path.ends_with(".dds")) {
                        named[path] = ref;
                    } else {
                        logger::warn("RaceSwitch: a face colour record of this save is broken - skipped ('{}')", path);
                    }
                    continue;
                }
                if (type == kFileRecord && version == kFileVersion) {
                    std::string   path, data;
                    std::uint8_t  isPacked = 0;
                    std::uint32_t size = 0;
                    // Each read step named
                    const char* failed = nullptr;
                    if (!ReadText(a_intfc, path, length)) {
                        failed = "its file path";
                    } else if (a_intfc->ReadRecordData(&isPacked, sizeof(isPacked)) != sizeof(isPacked)) {
                        failed = "its packed flag";
                    } else if (a_intfc->ReadRecordData(&size, sizeof(size)) != sizeof(size)) {
                        failed = "its size";
                    } else if (size > (path.ends_with(".dds") ? kMaxLookDds : kMaxLookText)) {
                        failed = "its size (too big)";
                    } else if (!ReadText(a_intfc, data, length)) {
                        failed = "its data";
                    } else if (isPacked) {
                        std::string raw;
                        if (!Unpack(data, size, raw)) {
                            failed = "unpacking its data";  // data keeps the packed bytes (their count in the warning)
                        } else {
                            data = std::move(raw);
                        }
                    }
                    if (!failed && (!path.starts_with("Data/") || path.find("..") != std::string::npos)) {
                        failed = "its path (not under Data/)";
                    }
                    if (!failed) {
                        files[path] = std::move(data);
                    } else {
                        logger::warn("RaceSwitch: a preset file record of this save is broken - skipped ({} failed; file '{}', record {} bytes, "
                                     "packed {}, size {}, data {} bytes)",
                            failed, path.empty() ? "?" : path, length, isPacked, size, data.size());
                    }
                    continue;
                }
                if (type != kLookRecord || version < 1 || version > kLookVersion) {
                    continue;
                }
                // An older save's kept look - only its actor + race are read (the rest of the record is skipped)
                ++oldLooks;
                RE::FormID ref = 0, race = 0;
                if (a_intfc->ReadRecordData(&ref, sizeof(ref)) == sizeof(ref) && a_intfc->ReadRecordData(&race, sizeof(race)) == sizeof(race) &&
                    a_intfc->ResolveFormID(ref, ref) && a_intfc->ResolveFormID(race, race) && RE::TESForm::LookupByID<RE::TESRace>(race)) {
                    g_oldKeptRaces.emplace(ref, race);
                }
            }
            if (oldLooks) {
                logger::info("RaceSwitch: {} race / sex look(s) kept by an older version are in this save - not used (gone from the next save)",
                    oldLooks);
            }
            // Full Global: the save's looks of NPCs that have one on the drive are not used (before FromSave: it gives
            // the save's looks their short names)
            std::vector<std::string> leftovers;
            for (const auto& [path, data] : files) {  // a save with the files in it: which follower presets it goes with
                if (path.starts_with(LookFiles::kOldLooks) && path.ends_with(".jslot") && !LookFiles::IsOwnPath(path)) {
                    g_followerFiles[PathText(PathOf(path).stem())] = ColourStore::ContentId(data.data(), data.size());
                }
            }
            if (GlobalLooks::On()) {
                std::vector<std::string> paths, skipped;
                for (const auto& [path, ref] : named) {
                    paths.push_back(path);
                }
                leftovers = GlobalLooks::SaveLoaded(files, paths, skipped);
                for (const auto& path : skipped) {
                    named.erase(path);
                }
            }
            const auto now = LookFiles::FromSave(std::move(files));  // the looks' short file names are known from here on
            std::map<std::string, ColourStore::Ref> refs;
            for (const auto& [path, ref] : named) {
                refs[LookFiles::Current(path)] = ref;
            }
            LoadPresetFiles(hasFileList, now, refs, hasOwnList, leftovers);  // before Lazy Followers applies them
        }

        // New game / before a load: no old kept races.
        void OnGameRevert(SKSE::SerializationInterface*)
        {
            Teleport::OnRevert();
            RealMenu::PlayerLookFromSave("");
            RealMenu::OwnFaceFromSave("");
            RealMenu::PlayerPartColoursFromSave("");
            GlobalLooks::GameStarts();
            g_followerFiles.clear();
            std::lock_guard lock(g_lock);
            g_oldKeptRaces.clear();
        }

        // MinHook on one handler entry, its first bytes checked first.
        bool HookAt(std::uintptr_t a_rva, const char* a_bytes, void* a_thunk, void** a_original, const char* a_name)
        {
            const auto addr = Addr::Game(a_rva);  // any supported 1.6 build
            const auto bytes = Hex(Addr::Expect(a_rva, a_bytes));  // 1.5.97 bytes on SE
            if (std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
                logger::warn("RaceSwitch: {} handler not as expected (another mod hooks it?) - not hooked", a_name);
                return false;
            }
            if (MH_CreateHook(reinterpret_cast<void*>(addr), a_thunk, a_original) != MH_OK ||
                MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
                logger::warn("RaceSwitch: {} handler could not be hooked", a_name);
                return false;
            }
            return true;
        }
    }

    void NewGame()
    {
        const bool global = GlobalLooks::On();
        GlobalLooks::GameStarts();
        if (!global && Hotkey::GetOption(Hotkey::Option::kKeepLooksNewGame)) {
            logger::info("RaceSwitch: new game - edited NPCs keep their looks (option 'Keep Modified NPC into a New Save' on)");
            return;
        }
        int later = 0;
        for (const auto& path : OwnLookFiles()) {
            std::string ext;
            if (global && !GlobalLooks::WasReset(LookFiles::NameOf(path, ext))) {
                continue;  // only the leftover of a reset NPC goes
            }
            std::error_code ec;
            std::filesystem::remove(RealMenu::SideFile(path, "later"), ec);
            ec.clear();
            std::filesystem::rename(PathOf(path), RealMenu::SideFile(path, "later"), ec);
            if (!ec) {
                ++later;
            } else {
                logger::warn("RaceSwitch: new game - {} not set aside ({})", path, ec.message());
            }
        }
        logger::info("RaceSwitch: new game - {} own look file(s) set aside ({})", later,
            global ? "Full Global: edited NPCs keep their looks" : "option 'Keep Modified NPC into a New Save' off");
        if (const int gone = DeleteSetAsideLooks(); gone > 0) {  // your older saves keep their own copies
            logger::info("RaceSwitch: new game - {} set-aside own look file(s) (.later) deleted", gone);
        }
        RealMenu::RescanOwnLooks("new game, own looks set aside");
    }

    void InstallSave()
    {
        auto intfc = SKSE::GetSerializationInterface();
        if (!intfc) {
            logger::warn("RaceSwitch: no SKSE co-save - edited preset files are not kept in saves");
            return;
        }
        intfc->SetUniqueID(kSaveId);
        intfc->SetSaveCallback(OnGameSave);
        intfc->SetLoadCallback(OnGameLoad);
        intfc->SetRevertCallback(OnGameRevert);
    }

    bool LoadedOldSave() { return g_oldSave.load(); }

    bool FollowerBehind(const std::string& a_preset, bool a_edited)
    {
        const auto it = g_followerFiles.find(a_preset);
        return GlobalLooks::FollowerBehind(it != g_followerFiles.end() ? std::optional(it->second) : std::nullopt, PresetNumber(a_preset), a_edited);
    }

    std::vector<RE::FormID> KeptRacesOf(RE::FormID a_ref)
    {
        std::vector<RE::FormID> out;
        std::lock_guard         lock(g_lock);
        for (const auto& [ref, race] : g_oldKeptRaces) {
            if (ref == a_ref) {
                out.push_back(race);
            }
        }
        return out;
    }

    // Main thread: the text of an Erin extra preset (.ini, or only a SkinID line) put on a_actor through ErinRace's interface,
    // which reads files only -> written to a file for the call. Shows after the next rebuild of the actor. False: not loaded.
    bool LoadErinText(RE::Actor* a_actor, const std::string& a_text, std::string_view a_why)
    {
        auto race = a_actor ? a_actor->GetRace() : nullptr;
        if (!g_erin || a_text.empty() || !race || !IsErinRace(race->GetFormID()) || !a_actor->Is3DLoaded()) {
            return false;
        }
        if (REL::Module::get().version() >= REL::Version(1, 7, 0, 0) && !ErinNeedsCleanList()) {
            logger::info("RaceSwitch: {} - Erin preset not loaded on this Skyrim 1.7 version (only tested on 1.7.104)", a_why);
            return false;
        }
        WatchErinParts(a_actor, a_why);
        static int      counter = 0;
        const auto      name = std::format("Erin_{}.ini", ++counter);  // a new name each time: nothing kept by path is used again
        const auto      file = std::filesystem::path(LookFiles::kNewLooks) / name;
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::string back;
        if (!WriteFileBytes(PathText(file), a_text) || !ReadFileBytes(PathText(file), back) || back != a_text) {
            std::filesystem::remove(file, ec);
            logger::warn("RaceSwitch: {} - Erin preset not loaded, {} could not be written", a_why, PathText(file));
            return false;
        }
        const auto path = "CharGen\\ShowRaceMenuNPC\\" + name;  // from Data/SKSE/Plugins
        const bool skinOnly = a_text.find("TriMorphType") == std::string::npos && a_text.find("ExtraTint") == std::string::npos &&
                              a_text.find("HeadPart") == std::string::npos;
        auto       vtbl = *reinterpret_cast<void***>(g_erin);
        reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, a_actor);  // checked again: it is Erin now
        if (skinOnly) {
            reinterpret_cast<void (*)(void*, RE::Actor*, const char*, std::uint32_t)>(vtbl[7])(g_erin, a_actor, path.c_str(), 2);
        } else {
            reinterpret_cast<bool (*)(void*, RE::Actor*, const char*)>(vtbl[3])(g_erin, a_actor, path.c_str());
        }
        std::filesystem::remove(file, ec);
        logger::info("RaceSwitch: {} - its Erin {} put on {} [{:08X}]", a_why, skinOnly ? "skin" : "extra preset", a_actor->GetDisplayFullName(),
            a_actor->GetFormID());
        return true;
    }

    namespace
    {
        // A file name in ErinRace's preset folder, used only for the moment of a call.
        constexpr const char* kErinOwnName = "SRMNPC_Player";
        const std::filesystem::path kErinPresetFolder = "Data/SKSE/Plugins/ErinRace/Preset";

        bool PlayerIsErin()
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            auto race = player ? player->GetRace() : nullptr;
            return race && IsErinRace(race->GetFormID());
        }
    }

    std::string PlayerErinText()
    {
        constexpr std::uintptr_t kSaveExtraPreset = 0x21A0B0;  // MuErinRace.dll 1.4.28: Papyrus ErinRace.SaveExtraPreset (the player's, at once)
        const auto               module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"MuErinRace.dll"));
        const auto               bytes = Hex(kErinLoadExtraPresetBytes);  // starts like LoadExtraPreset
        // the load hook is on = its bytes are 1.4.28's
        if (!module || !ErinLoadExtraPresetHook::Original || !PlayerIsErin() ||
            std::memcmp(reinterpret_cast<const void*>(module + kSaveExtraPreset), bytes.data(), bytes.size()) != 0) {
            return {};
        }
        const std::string name = std::string(kErinOwnName) + ".ini";
        std::error_code   ec;
        std::filesystem::create_directories(kErinPresetFolder, ec);
        reinterpret_cast<bool (*)(void*, RE::BSFixedString)>(module + kSaveExtraPreset)(nullptr, RE::BSFixedString(name));
        std::string text;
        for (const auto& file : { name, name + ".ini" }) {
            const auto path = kErinPresetFolder / file;
            if (std::string read; text.empty() && ReadFileBytes(PathText(path), read)) {
                text = std::move(read);
            }
            std::filesystem::remove(path, ec);
        }
        return text;
    }

    bool PutPlayerErinText(const std::string& a_text)
    {
        if (a_text.empty() || !ErinLoadExtraPresetHook::Original || !PlayerIsErin()) {
            return false;
        }
        const std::string name = std::string(kErinOwnName) + ".ini";
        const auto        path = kErinPresetFolder / name;
        std::error_code   ec;
        std::filesystem::create_directories(kErinPresetFolder, ec);
        const bool ok = WriteFileBytes(PathText(path), a_text) && ErinLoadExtraPresetHook::Original(nullptr, RE::BSFixedString(name));
        std::filesystem::remove(path, ec);
        return ok;
    }

    void LoadErinSkinLater(RE::Actor* a_actor, const std::string& a_preset, std::string_view a_why, bool a_updateBody)
    {
        if (!g_erin || !a_actor || a_preset.empty()) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        if (!a_updateBody && a_why == "Reset Lazy Follower") {  // race back to Erin - one fresh 3D after ErinRace's setup
            const RE::FormID id = a_actor->GetFormID();
            g_freshPending = id;
            std::thread([id]() {
                std::this_thread::sleep_for(std::chrono::seconds(10));
                ReloadAfterErinSetup(id, "10 s after the reset");
            }).detach();
        }
        std::thread([handle, preset = a_preset, why = std::string(a_why), a_updateBody]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            SKSE::GetTaskInterface()->AddTask([handle, preset, why, a_updateBody]() {
                auto actor = handle.get();
                auto race = actor ? actor->GetRace() : nullptr;
                if (!actor || !race || !IsErinRace(race->GetFormID()) || !actor->Is3DLoaded()) {
                    logger::info("RaceSwitch: {} - Erin skin of {} not loaded (no Erin race / no 3D)", why, preset);
                    return;
                }
                const auto path = "ErinRace\\Preset\\" + preset;
                auto       vtbl = *reinterpret_cast<void***>(g_erin);
                WatchErinParts(actor.get(), why);
                reinterpret_cast<void (*)(void*, RE::Actor*, const char*, std::uint32_t)>(vtbl[7])(g_erin, actor.get(), path.c_str(), 2);
                // 0.4.255 (user video 2026-12-02 02-07-42, Skin3D 02:08:59: after Reset Lazy Follower the head was face13
                // again but the body kept CatBody / CatHands): the load came after her rebuild, so only the face followed.
                // ErinRace.UpdateSkin(actor) puts the skin on the body too (as the Skin Texture slider path does, 0.4.10).
                // 0.4.264 (user video 2026-12-02 19-13-44, Skin3D 19:15:03: Reset Lazy Follower from Imperial -> TWO Erin
                // heads, 'ErinMorphs1_FemaleHeadErin*3' face13 + '*24' face1 = stretched face): after a race change back to
                // Erin, ErinRace's own setup puts the skin on head and body; an extra UpdateSkin then built a second head.
                // Only when she stayed Erin (a_updateBody).
                if (a_updateBody) {
                    Papyrus::CallStatic("ErinRace", "UpdateSkin", [](const Papyrus::Variable&) {}, actor.get());
                }
                logger::info("RaceSwitch: {} - only the Erin skin of {} loaded{}", why, preset,
                    a_updateBody ? ", body updated (ErinRace.UpdateSkin)" : " (race changed back to Erin: ErinRace's own setup does the body)");
                if (!a_updateBody && why == "Reset Lazy Follower") {
                    ReloadAfterErinSetup(actor->GetFormID(), "right after the reset's Erin skin load", 300);
                }
            });
        }).detach();
    }

    void InitErin()
    {
        void* iface = nullptr;
        auto  messaging = SKSE::GetMessagingInterface();
        if (!messaging || !messaging->Dispatch(kErinRequest, &iface, sizeof(iface), "MuErinRace") || !iface) {
            logger::info("RaceSwitch: Erin race (MuErinRace.dll) not found - no Erin preset after a switch to Erin");
            return;
        }
        auto       vtbl = *reinterpret_cast<void***>(iface);
        const auto version = reinterpret_cast<std::uint32_t (*)(void*)>(vtbl[1])(iface);
        if (version < kErinMinVersion) {
            logger::warn("RaceSwitch: Erin race interface version {} is older than {} - no Erin preset after a switch", version, kErinMinVersion);
            return;
        }
        g_erin = iface;
        logger::info("RaceSwitch: Erin race interface found (version {})", version);
        HookErinExtraPreset();
        HookErinTriMorph();
    }

    // 0.4.188 (user screenshot 2026-11-26: brows pale after Reset NPC; ErinRace.log 01:22:29: 'Tuthul is not erin' at
    // its re-check, then 'Tuthul is erin' again 0.26 s later - while his record still had the race-change leftover -
    // and from then on Erin skin / extra tint on his head parts at every rebuild): ErinRace keeps that answer per actor.
    void ErinReverify(RE::Actor* a_actor, std::string_view a_why)
    {
        if (!g_erin || !a_actor) {
            return;
        }
        auto vtbl = *reinterpret_cast<void***>(g_erin);
        reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, a_actor);
        logger::info("RaceSwitch: {} - ErinRace asked to check {} [{:08X}] again (it keeps its 'is Erin' answer per actor)", a_why,
            a_actor->GetDisplayFullName(), a_actor->GetFormID());
    }

    void ForgetActor(RE::FormID a_ref, std::string_view a_why)
    {
        std::size_t gone = 0;
        {
            std::lock_guard lock(g_lock);
            gone = std::erase_if(g_oldKeptRaces, [a_ref](const auto& a_item) { return a_item.first == a_ref; });
        }
        if (gone) {
            logger::info("RaceSwitch: {} - {} old kept race(s) of [{:08X}] dropped", a_why, gone, a_ref);
        }
    }

    namespace
    {
        // Leave on the player's own Erin: ErinRace's extra data (skin texture, extra colours, eyes - an extra preset
        // .ini) as it was at the start, if another extra preset changed it. After RaceMenu's reload of the look, before Leave closes the menu.
        void StartErinLater(const Key& a_key, int a_ticket)
        {
            std::thread([a_key, a_ticket]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(1200));
                SKSE::GetTaskInterface()->AddTask([a_key, a_ticket]() {
                    auto        actor = Target();
                    const auto  now = KeyOf(actor.get());
                    std::string erin;
                    {
                        std::lock_guard lock(g_lock);
                        if (const auto it = g_startErin.find(a_key); it != g_startErin.end()) {
                            erin = it->second;
                        }
                    }
                    if (a_ticket != g_ticket.load() || !now || *now != a_key || !actor->IsPlayerRef() || erin.empty() || erin == PlayerErinText()) {
                        return;
                    }
                    logger::info("RaceSwitch: {} - its Erin extras from the start {}", KeyText(a_key), PutPlayerErinText(erin) ? "put back" : "NOT put back");
                });
            }).detach();
        }
    }

    void ResetRaceLook()
    {
        auto       actor = Target();
        const auto key = KeyOf(actor.get());
        auto       ui = RE::UI::GetSingleton();
        if (!actor || !key || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return;
        }
        int       ticket = 0;
        Scales    want;
        Positions pos;
        {
            std::lock_guard lock(g_lock);
            if (!g_startSaved.contains(*key)) {
                logger::info("RaceSwitch: Reset race look - no start look of {} yet (wait 2 s after opening / changing race)", KeyText(*key));
                RE::DebugNotification("ShowRaceMenu NPC: not ready yet, try again in a moment");
                return;
            }
            ticket = ++g_ticket;  // a pending put-back / clean step of this race is dropped
            g_pending.reset();
            want = g_startScales[*key];
            pos = g_startPositions[*key];
        }
        NoteLookChange("Reset race look", 2500);  // undoable (her look before it is kept)
        // what the wrong preset put on her body (sliders, RaceMenu / MuSE transforms) off first: the start look file
        // holds her own, the load puts them back
        if (g_bodyMorph) {
            g_bodyMorph->ClearMorphs(actor.get());
        }
        if (g_transform) {
            g_transform->RemoveAllReferenceTransforms(actor.get());
        } else if (const auto base = actor->GetActorBase()) {
            TakeOffTransforms(actor.get(), base->IsFemale(), RaceMenuTransformKey);  // RaceMenu 0.4.16
        }
        const auto name = StartName(*key);
        if (!actor->IsPlayerRef()) {
            DropWrongHeadTexture(actor.get(), name);
            // Her list still had the picked
            // Makeup textures, so the file's textures (matched by the race's own) went one layer off on every reset
            RealMenu::TintsToRaceDefaults("Reset race look");
        }
        if (!LoadThroughMenu(name)) {
            return;
        }
        RealMenu::GuardPlayerReloads(2500);
        logger::info("RaceSwitch: Reset race look - {} back to its look at the start ({})", KeyText(*key), FileTints(name));
        PendScales(*key, want, pos);
        InOneSecond([key = *key, ticket, want = std::move(want), pos = std::move(pos), tng = TngOfFile(name), hair = HairOfFile(name)]() {
            ApplyScales(key, ticket, want, pos, "1 s after Reset race look");
            ApplyTngIfCurrent(key, ticket, tng, "Reset race look");
            HairBackIfCurrent(key, ticket, hair, "Reset race look");
        });
        ErinPresetLater(*key, ticket, true);  // an Erin Lazy Follower: her Erin skin (only) again
        StartErinLater(*key, ticket);
    }

    namespace
    {
        // Collects the (node, key) pairs of one skeleton whose key a_match accepts.
        class KeyCollector : public INiTransform::NodeVisitor
        {
        public:
            explicit KeyCollector(bool (*a_match)(std::string_view)) :
                match(a_match) {}
            bool VisitPosition(const char* a_node, const char* a_key, INiTransform::Position&) override { return Add(a_node, a_key); }
            bool VisitRotation(const char* a_node, const char* a_key, INiTransform::Rotation&) override { return Add(a_node, a_key); }
            bool VisitScale(const char* a_node, const char* a_key, float) override { return Add(a_node, a_key); }
            bool VisitScaleMode(const char* a_node, const char* a_key, std::uint32_t) override { return Add(a_node, a_key); }
            std::set<std::pair<std::string, std::string>> found;

        private:
            // Keeps the pair if the key matches; false = go on visiting.
            bool Add(const char* a_node, const char* a_key)
            {
                if (a_node && a_key && match(a_key)) {
                    found.emplace(a_node, a_key);
                }
                return false;
            }
            bool (*match)(std::string_view);
        };

        // Counts her RaceMenu transform keys (both skeletons) and body shape morphs now (diagnostic).
        std::pair<std::size_t, std::size_t> RaceMenuDataLeft(RE::Actor* a_actor, bool a_female)
        {
            std::size_t transforms = 0;
            std::size_t morphs = 0;
            if (g_transform && a_actor) {
                for (const bool firstPerson : { false, true }) {
                    KeyCollector collector(RaceMenuTransformKey);
                    g_transform->VisitNodes(a_actor, firstPerson, a_female, collector);
                    transforms += collector.found.size();
                }
            }
            if (g_bodyMorph && a_actor) {
                MorphCollector collector;
                g_bodyMorph->VisitMorphValues(a_actor, collector);
                morphs = static_cast<std::size_t>(std::ranges::count_if(collector.values, [](const MorphValue& v) { return BodyShapeMorphKey(v.key); }));
            }
            return { transforms, morphs };
        }

        // a_actor's transform keys that a_match accepts taken off, each node drawn again from its skeleton + the keys left
        // (a_redraw: only for the sex the actor has now; loaded 3D only). One by one: skee never redraws a node whose keys are already gone (RemoveAllReferenceTransforms
        // leaves the old scale on the shown skeleton until the next game load). Returns {keys, nodes}.
        std::pair<std::size_t, std::size_t> TakeOffTransforms(RE::Actor* a_actor, bool a_female, bool (*a_match)(std::string_view), bool a_redraw)
        {
            std::size_t keys = 0;
            std::size_t nodes = 0;
            if (!a_actor) {
                return { keys, nodes };
            }
            for (const bool firstPerson : { false, true }) {
                KeyCollector collector(a_match);
                if (g_transform) {
                    g_transform->VisitNodes(a_actor, firstPerson, a_female, collector);
                } else {
                    collector.found = OldTransformKeys(a_actor, firstPerson, a_female, a_match);
                }
                std::set<std::string> touched;
                for (const auto& [node, key] : collector.found) {
                    if (g_transform) {
                        g_transform->RemoveNodeTransform(a_actor, firstPerson, a_female, node.c_str(), key.c_str());
                    } else {
                        RemoveOldTransform(a_actor, firstPerson, a_female, node, key);
                    }
                    touched.insert(node);
                    ++keys;
                }
                if (a_redraw && a_actor->Is3DLoaded()) {
                    for (const auto& node : touched) {
                        if (g_transform) {
                            g_transform->UpdateNodeTransforms(a_actor, firstPerson, a_female, node.c_str());
                        } else {
                            UpdateOldNode(a_actor, firstPerson, a_female, node);
                        }
                    }
                }
                nodes += touched.size();
            }
            return { keys, nodes };
        }

        // Why: after a reset the body shape, bone sizes and slider numbers stayed.
        // The clean load alone did not take them off the shown body - her RaceMenu transform keys and body shape morphs
        // are taken off here first, each node drawn again from skee (RemoveNodeTransform + UpdateNodeTransforms, what
        // RaceMenu's own sliders do when set back to 1 - position / rotation / scale, both skeletons), body morphs
        // applied again. Other mods' keys (MUSE, RMWHide, NodeDestination, XPMSE / Hair Positioner flags) stay.
        void TakeOffRaceMenuData(RE::Actor* a_actor, const Key& a_key)
        {
            const auto [transforms, nodes] = TakeOffTransforms(a_actor, a_key.female, RaceMenuTransformKey);
            std::size_t morphs = 0;
            if (g_bodyMorph) {
                MorphCollector collector;
                g_bodyMorph->VisitMorphValues(a_actor, collector);
                for (const auto& v : collector.values) {
                    if (BodyShapeMorphKey(v.key)) {
                        g_bodyMorph->ClearMorph(a_actor, v.name.c_str(), v.key.c_str());
                        ++morphs;
                    }
                }
                if (morphs) {
                    g_bodyMorph->ApplyBodyMorphs(a_actor, true);
                }
            }
            logger::info("RaceSwitch: {} - {} RaceMenu transform key(s) on {} node(s) and {} body shape morph(s) taken off the shown body",
                KeyText(a_key), transforms, nodes, morphs);
        }
    }

    namespace
    {
        // The actor's RaceMenu transform keys off (both skeletons; a_before / a_now: female before and after the change), no bone
        // drawn again here. A sex change keeps the old sex's keys (RaceMenu holds them apart) - only its bones are named.
        std::set<std::string> TakeRaceMenuKeys(RE::Actor* a_actor, bool a_before, bool a_now)
        {
            std::set<std::string> nodes;
            if (!a_actor) {
                return nodes;
            }
            for (const bool female : { a_before, a_now }) {
                for (const bool firstPerson : { false, true }) {
                    KeyCollector collector(RaceMenuTransformKey);
                    if (g_transform) {
                        g_transform->VisitNodes(a_actor, firstPerson, female, collector);
                    } else {
                        collector.found = OldTransformKeys(a_actor, firstPerson, female, RaceMenuTransformKey);
                    }
                    for (const auto& [node, key] : collector.found) {
                        nodes.insert(node);
                    }
                }
            }
            TakeOffTransforms(a_actor, a_now, RaceMenuTransformKey, false);
            return nodes;
        }
    }

    bool ChangedThisMenu()
    {
        std::lock_guard lock(g_lock);
        return !g_saved.empty();
    }

    // The actor's 3D was built again: right after a race / sex change the old race's bone sizes go off the shown body at once.
    void NewRace3D(RE::Actor* a_actor)
    {
        std::optional<OldBones> old;
        Scales                  scales;
        Positions               positions;
        {
            std::lock_guard lock(g_lock);
            if (!g_oldBones || !a_actor || g_oldBones->key.ref != a_actor->GetFormID()) {
                return;
            }
            if (NowMs() > g_oldBones->until || g_oldBones->ticket != g_ticket.load()) {
                g_oldBones.reset();
                return;
            }
            old = g_oldBones;
            if (old->known) {
                const auto& keptScales = old->start ? g_startScales : g_scales;
                const auto& keptPositions = old->start ? g_startPositions : g_positions;
                if (auto it = keptScales.find(old->key); it != keptScales.end()) {
                    scales = it->second;
                }
                if (auto it = keptPositions.find(old->key); it != keptPositions.end()) {
                    positions = it->second;
                }
            }
        }
        RedrawMovedNodes(old->key, old->ticket, old->nodes, "new race's body shown");
        if (!scales.empty()) {
            DrawScales(a_actor, scales, positions);  // its saved look's own sizes, before its look is loaded
        }
    }

    // The race + sex she is on now
    // gets the same clean look a first visit gets (CleanFirstVisit, 0.4.121, tested): race default head parts, face
    // sliders at 0, race colours, no sculpt / paints / RaceMenu body scales / body shape; other mods' data, weight and
    // hair colour stay. Her colours: an NPC's list is built for the race again here; the player's own list is reset
    // to the race's by RaceMenu's slider reload after the load (the 0.4.126 keep-guard is turned off for it).
    void DefaultRaceLook()
    {
        auto       actor = Target();
        const auto key = KeyOf(actor.get());
        auto       ui = RE::UI::GetSingleton();
        if (!actor || !key || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return;
        }
        // 0.4.182 (user video 2026-11-25 22-34-57: on Tuthul back on his own Breton male look it wiped him to Breton race
        // defaults): an NPC on her own plugin race + sex has her plugin look as her default - left alone
        if (!actor->IsPlayerRef()) {
            if (const auto own = RealMenu::OwnRaceSex(actor->GetActorBase()); own && own->first == key->race && own->second == key->female) {
                logger::info("RaceSwitch: RaceMenu Default Race/Sex Reset - {} is its own race + sex: its plugin look is its default, nothing changed",
                    KeyText(*key));
                RE::DebugNotification("ShowRaceMenu NPC: already on its own race and sex");
                return;
            }
        }
        int ticket = 0;
        {
            std::lock_guard lock(g_lock);
            ticket = ++g_ticket;  // a pending put-back / clean step is dropped
            g_pending.reset();
        }
        RealMenu::GuardPlayerReloads(0);
        NoteLookChange("Default Race/Sex Reset", 2500);  // undoable (her look before it is kept)
        if (!actor->IsPlayerRef()) {
            RealMenu::TintsToRaceDefaults("RaceMenu Default Race/Sex Reset");
        }
        logger::info("RaceSwitch: RaceMenu Default Race/Sex Reset - {} back to the race's defaults", KeyText(*key));
        TakeOffRaceMenuData(actor.get(), *key);  // off the shown body first
        CleanFirstVisit(*key, ticket);
        // 0.4.181 diagnostic: anything that put RaceMenu data back after the load (another mod on her rebuild) shows here
        InOneSecond([key = *key, ticket]() {
            auto a = Target();
            if (ticket != g_ticket.load() || !a || KeyOf(a.get()) != key) {
                return;
            }
            const auto [transforms, morphs] = RaceMenuDataLeft(a.get(), key.female);
            logger::info("RaceSwitch: {} 1 s after the Default Race/Sex Reset - RaceMenu transform keys {}, body shape morphs {} on it{}",
                KeyText(key), transforms, morphs, transforms || morphs ? " (put back by something after the load)" : "");
        });
    }

    namespace
    {
        // Calls a game callback of RaceMenu's panel the way its swf does (gfx.io.GameDelegate.call(name, params)),
        // e.g. ChangeRace / ChangeSex / ChangeName. UI thread. False if the menu / delegate is not there.
        bool CallMenu(const char* a_name, std::initializer_list<RE::GFxValue> a_params)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie.get() : nullptr;
            RE::GFxValue delegate;
            if (!movie || !movie->GetVariable(&delegate, "_global.gfx.io.GameDelegate") || !delegate.IsObject()) {
                logger::warn("RaceSwitch: Leave and undo - RaceMenu's GameDelegate not found ({} not sent)", a_name);
                return false;
            }
            RE::GFxValue args[2];
            args[0] = a_name;
            movie->CreateArray(&args[1]);
            for (const auto& p : a_params) {
                args[1].PushBack(p);
            }
            const RealMenu::OwnMenuCall own;
            return delegate.Invoke("call", nullptr, args, 2);
        }

        // The menu's race list index of a_race for its current sex (menu +0x198 sex, +0x140 BSTArray of
        // RaceComponent {TESRace*, ...} 0x28 per sex - re-notes "RaceSexMenu"); -1 if not in it.
        int MenuRaceIndex(RE::FormID a_race)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            if (!menu) {
                return -1;
            }
            const auto base = reinterpret_cast<std::uintptr_t>(menu.get());
            const auto sex = *reinterpret_cast<std::uint32_t*>(base + 0x198);
            if (sex > 1) {
                return -1;
            }
            const auto list = base + 0x140 + sex * 0x18;
            const auto data = *reinterpret_cast<std::uintptr_t*>(list);
            const auto size = *reinterpret_cast<std::uint32_t*>(list + 0x10);
            for (std::uint32_t i = 0; data && i < size && i < 512; ++i) {
                auto race = *reinterpret_cast<RE::TESRace**>(data + i * 0x28);
                if (race && race->GetFormID() == a_race) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        // UI thread: the race list's arrow on the race with this list index. The panel moves it itself on a click, before it
        // asks the game for the change; the game only sends the race's name for the bottom bar.
        void MarkRaceInList(int a_index)
        {
            auto         ui = RE::UI::GetSingleton();
            auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto         movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue panels, list, state, entries;
            if (!movie || !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("itemList", &list) || !list.IsObject() || !list.GetMember("listState", &state) || !state.IsObject() ||
                !list.Invoke("__get__entryList", &entries) || !entries.IsArray()) {
                return;
            }
            const auto size = entries.GetArraySize();
            for (std::uint32_t i = 0; i < size; ++i) {
                RE::GFxValue entry, id;
                if (entries.GetElement(i, &entry) && entry.IsObject() && entry.GetMember("raceID", &id) && id.IsNumber() &&
                    static_cast<int>(id.GetNumber()) == a_index) {
                    state.SetMember("activeEntry", entry);
                    list.Invoke("requestUpdate");
                    return;
                }
            }
        }

        // 0.4.277 (user 2026-12-03, Hilde, video 15-36-50: Leave / Undo / Redo did nothing - log 'ElderRace not in the menu's
        // race list'): the menu lists only playable races, an NPC's own race may not be there. The game's ChangeRace
        // (952130) reads the race from list[sex][index] (+0, at 9521BD / 9521E5) while it runs, so for a race not in the
        // list entry 0's race is that race for the one call, then put back. UI thread. False = no menu / list.
        bool ChangeRaceThroughMenu(RE::FormID a_race, std::string_view a_why)
        {
            if (MenuRaceIndex(a_race) < 0) {
                RaceList::Add(RE::TESForm::LookupByID<RE::TESRace>(a_race));  // a preset's: its NPC mod's own race
            }
            if (const int index = MenuRaceIndex(a_race); index >= 0) {
                logger::info("RaceSwitch: {} - race back to {:08X} (list index {})", a_why, a_race, index);
                MarkRaceInList(index);
                return CallMenu("ChangeRace", { RE::GFxValue(static_cast<double>(index)), RE::GFxValue(-1.0) });
            }
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto race = RE::TESForm::LookupByID<RE::TESRace>(a_race);
            if (!menu || !race) {
                return false;
            }
            const auto base = reinterpret_cast<std::uintptr_t>(menu.get());
            const auto sex = *reinterpret_cast<std::uint32_t*>(base + 0x198);
            if (sex > 1) {
                return false;
            }
            const auto list = base + 0x140 + sex * 0x18;
            const auto data = *reinterpret_cast<std::uintptr_t*>(list);
            const auto size = *reinterpret_cast<std::uint32_t*>(list + 0x10);
            if (!data || size == 0) {
                return false;
            }
            auto       slot = reinterpret_cast<RE::TESRace**>(data);  // entry 0's race
            auto const kept = *slot;
            *slot = race;
            const bool called = CallMenu("ChangeRace", { RE::GFxValue(0.0), RE::GFxValue(-1.0) });
            *slot = kept;
            logger::info("RaceSwitch: {} - race back to {} [{:08X}] (not in the menu's race list: through list entry 0 for one call){}",
                a_why, race->GetFormEditorID(), a_race, called ? "" : " - call FAILED");
            return called;
        }

        // a_ms later, a_step on the UI thread if RaceMenu is still open and nothing else changed the step.
        void UndoStepLater(int a_ms, int a_undo, std::function<void()> a_step);

        std::atomic<int> g_undoRun{ 0 };  // one Leave and undo at a time (a new press starts over)

        // UI thread: RaceMenu closed like Done, with the actor's own name and no name box. a_what: log text.
        bool CloseByName(std::string_view a_what)
        {
            const RealMenu::NameToClose close(Target().get());
            const std::string&          name = close.name;
            if (name.empty()) {
                logger::warn("RaceSwitch: {} - no name to close the menu with", a_what);
                return false;
            }
            if (!CallMenu("ChangeName", { RE::GFxValue(name.c_str()) })) {
                return false;
            }
            logger::info("RaceSwitch: {} - menu closed (name '{}' kept)", a_what, name);
            return true;
        }

        // Leave and undo, one step: sex back -> race back -> the start look -> close (the game's ChangeName with the
        // actor's own name = the end of Done without the name box). Each step waits for the one before.
        void UndoStep(int a_undo)
        {
            constexpr const char* what = "Leave and undo";
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            std::optional<Key> open;
            {
                std::lock_guard lock(g_lock);
                open = g_openKey;
            }
            if (!actor || !now || !open || now->ref != open->ref) {
                logger::warn("RaceSwitch: {} stopped - the menu's actor changed", what);
                return;
            }
            if (now->female != open->female || now->race != open->race) {
                const bool sex = now->female != open->female;
                const bool last = !sex || now->race == open->race;  // this change lands on the start's race + sex
                if (last) {
                    std::lock_guard lock(g_lock);
                    g_resetTo = *open;  // AfterChange puts the start look on right at the change
                }
                bool called = true;
                if (sex) {
                    logger::info("RaceSwitch: {} - sex back to {}", what, open->female ? "female" : "male");
                    CallMenu("ChangeSex", { RE::GFxValue(open->female ? 1.0 : 0.0) });
                } else {
                    called = ChangeRaceThroughMenu(open->race, what);  // also a race not in the list
                }
                bool onItsWay = false;
                {
                    std::lock_guard lock(g_lock);
                    onItsWay = last && !g_resetTo;  // taken by AfterChange
                    g_resetTo.reset();
                }
                if (!called) {
                    logger::warn("RaceSwitch: {} stopped - {}: the menu's race change could not be called", what, KeyText(*open));
                    RE::DebugNotification("ShowRaceMenu NPC: couldn't switch back to the first race");
                    return;
                }
                if (!onItsWay) {
                    // the race change after a sex change (the player: before the sex change's own look load starts), or a try that did nothing
                    UndoStepLater(!last && actor->IsPlayerRef() ? 200 : 1500, a_undo, [a_undo]() { UndoStep(a_undo); });
                } else {
                    UndoStepLater(2300, a_undo, [a_undo]() {  // its look load (0.3 s) and what follows it
                        g_undoing = true;
                        if (!CloseByName("Leave and undo")) {
                            g_undoing = false;
                        }
                    });
                }
                return;
            }
            // same race + sex as at the start: its start look, then close
            ResetRaceLook();
            UndoStepLater(2000, a_undo, [a_undo]() {
                g_undoing = true;
                if (!CloseByName("Leave and undo")) {
                    g_undoing = false;
                }
            });
        }

        void UndoStepLater(int a_ms, int a_undo, std::function<void()> a_step)
        {
            std::thread([a_ms, a_undo, a_step = std::move(a_step)]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddUITask([a_undo, a_step]() {
                    auto ui = RE::UI::GetSingleton();
                    if (a_undo != g_undoRun.load() || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                        return;
                    }
                    a_step();
                });
            }).detach();
        }
    }

    namespace
    {
        // RaceMenu open (any thread).
        bool RaceMenuOpen()
        {
            auto ui = RE::UI::GetSingleton();
            return ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
        }

        // 0.4.194, UI thread: the panel's slider list entry (racesex_menu.swf RaceMenu.itemList, entry {type, callbackName,
        // sliderID, position ...} from SetSliders) for a slider callback + id; a_list: the list (for a redraw).
        bool SliderEntry(const std::string& a_callback, double a_id, RE::GFxValue& a_entry, RE::GFxValue* a_list)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue panels, list, entries;
            if (!movie || !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("itemList", &list) || !list.IsObject() || !list.Invoke("__get__entryList", &entries) || !entries.IsArray()) {
                return false;
            }
            const auto size = entries.GetArraySize();
            for (std::uint32_t i = 0; i < size; ++i) {
                RE::GFxValue entry, name, id;
                if (!entries.GetElement(i, &entry) || !entry.IsObject() || !entry.GetMember("callbackName", &name) || !name.IsString() ||
                    !entry.GetMember("sliderID", &id) || !id.IsNumber()) {
                    continue;
                }
                if (a_callback == name.GetString() && id.GetNumber() == a_id) {
                    a_entry = entry;
                    if (a_list) {
                        *a_list = list;
                    }
                    return true;
                }
            }
            return false;
        }

        // UI thread: her whole look now as an undo look file (null: not saved).
        std::optional<UndoLook> SnapLook()
        {
            auto       actor = Target();
            const auto key = KeyOf(actor.get());
            if (!actor || !key) {
                return std::nullopt;
            }
            int serial = 0;
            {
                std::lock_guard lock(g_lock);
                serial = ++g_undoSerial;
            }
            const auto name = std::format("SRMNPC_Undo_{:08X}_{}", key->ref, serial);
            if (!RealMenu::SaveSwitchPreset(actor.get(), name)) {
                return std::nullopt;
            }
            {
                std::lock_guard lock(g_lock);
                g_files.insert(name);
            }
            return UndoLook{ *key, name, ScalesOf(actor.get()), PositionsOf(actor.get()) };
        }

        // An entry's look files deleted (it left the history).
        void DropFiles(const UndoEntry& a_entry)
        {
            for (const auto* look : { &a_entry.lookBefore, &a_entry.lookAfter }) {
                if (look->file.empty()) {
                    continue;
                }
                {
                    std::lock_guard lock(g_lock);
                    g_files.erase(look->file);
                }
                std::error_code ec;
                std::filesystem::remove(JslotPath(look->file), ec);
            }
        }

        // Log text of an entry.
        std::string EntryText(const UndoEntry& a_entry)
        {
            if (a_entry.slider) {
                return std::format("slider {} #{} {:.2f} -> {:.2f}", a_entry.callback, a_entry.sliderId, a_entry.before, a_entry.after);
            }
            if (a_entry.sculpt) {
                return std::format("sculpt action #{}", a_entry.sculptId);
            }
            return std::format("look change ({})", KeyText(a_entry.lookAfter.file.empty() ? a_entry.lookBefore.key : a_entry.lookAfter.key));
        }

        // A finished entry into the history (redo entries after the current one go; the oldest past kUndoSteps).
        void PushUndo(UndoEntry a_entry)
        {
            std::vector<UndoEntry> drop;
            std::size_t            count = 0;
            const auto             text = EntryText(a_entry);
            {
                std::lock_guard lock(g_lock);
                while (static_cast<int>(g_undo.size()) > g_undoAt) {
                    drop.push_back(std::move(g_undo.back()));
                    g_undo.pop_back();
                }
                g_undo.push_back(std::move(a_entry));
                while (g_undo.size() > kUndoSteps) {
                    drop.push_back(std::move(g_undo.front()));
                    g_undo.erase(g_undo.begin());
                }
                g_undoAt = static_cast<int>(g_undo.size());
                count = g_undo.size();
            }
            for (const auto& e : drop) {
                DropFiles(e);
            }
            logger::info("RaceSwitch: undo step {} kept: {}{}", count, text,
                drop.empty() ? "" : std::format(" ({} older / redo step(s) dropped)", drop.size()));
        }

        // UI thread: the gesture still going on becomes an entry (a look change: her look after it is saved now). A
        // slider that ended where it started is no entry.
        void CloseGesture()
        {
            std::optional<UndoEntry> entry;
            {
                std::lock_guard lock(g_lock);
                entry.swap(g_undoOpen);
            }
            if (!entry) {
                return;
            }
            if (entry->slider) {
                if (std::abs(entry->after - entry->before) > 1e-6) {
                    PushUndo(std::move(*entry));
                }
                return;
            }
            auto after = SnapLook();
            if (!after) {
                DropFiles(*entry);
                return;
            }
            entry->lookAfter = std::move(*after);
            PushUndo(std::move(*entry));
        }

        // a_ms later (UI thread): the gesture closes if nothing changed since, no look load runs, the left mouse button is
        // up if a_waitMouse (a look change being dragged: 0.2 s more) and no race / sex look is still being put back (1 s
        // more). 0.4.195 (user: a step per value paused on): a slider closes on a pause even with the button held.
        void CloseLater(int a_ms, bool a_waitMouse = true)
        {
            const int tick = ++g_editTick;
            std::thread([tick, a_ms, a_waitMouse]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddUITask([tick, a_waitMouse]() {
                    if (tick != g_editTick.load() || g_undoBusy.load() || !RaceMenuOpen()) {
                        return;
                    }
                    if (a_waitMouse && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
                        CloseLater(200, a_waitMouse);
                        return;
                    }
                    bool pending = false;
                    {
                        std::lock_guard lock(g_lock);
                        pending = g_pending.has_value();
                    }
                    if (pending) {
                        CloseLater(1000, a_waitMouse);
                        return;
                    }
                    CloseGesture();
                });
            }).detach();
        }

        // UI thread: a change that is not a slider - her look before it is saved at its first call (once per gesture).
        void NoteLookChange(std::string_view a_what, int a_quietMs)
        {
            if (g_undoApplying.load() || g_undoBusy.load() || !RaceMenuOpen()) {
                return;
            }
            bool open = false;
            bool slider = false;
            {
                std::lock_guard lock(g_lock);
                open = g_undoOpen.has_value();
                slider = open && g_undoOpen->slider;
            }
            if (!open || slider) {
                if (slider) {
                    CloseGesture();
                }
                auto before = SnapLook();
                if (!before) {
                    return;
                }
                UndoEntry entry;
                entry.lookBefore = std::move(*before);
                std::lock_guard lock(g_lock);
                g_undoOpen = std::move(entry);
                logger::info("RaceSwitch: undo - look change starts ({})", a_what);
            }
            CloseLater(a_quietMs);
        }

        // UI thread: a slider moved (the panel's GameDelegate call, before the game handles it): its entry still holds the
        // value from before. One entry per gesture on one slider.
        void NoteSlider(const std::string& a_callback, double a_id, double a_value)
        {
            bool same = false;
            bool other = false;
            {
                std::lock_guard lock(g_lock);
                if (g_undoOpen && g_undoOpen->slider && g_undoOpen->callback == a_callback && g_undoOpen->sliderId == a_id) {
                    g_undoOpen->after = a_value;
                    same = true;
                } else {
                    other = g_undoOpen.has_value();
                }
            }
            if (!same) {
                RE::GFxValue entry, position;
                if (!SliderEntry(a_callback, a_id, entry, nullptr) || !entry.GetMember("position", &position) || !position.IsNumber()) {
                    NoteLookChange(a_callback, 600);  // not in the slider list: kept as a look change
                    return;
                }
                if (other) {
                    CloseGesture();
                }
                UndoEntry e;
                e.slider = true;
                e.callback = a_callback;
                e.sliderId = a_id;
                e.before = position.GetNumber();
                e.after = a_value;
                std::lock_guard lock(g_lock);
                g_undoOpen = std::move(e);
            }
            CloseLater(250, false);  // each value the slider rests on 0.25 s is a step (also mid-drag)
        }

        // UI thread: a slider set to a_value the way the panel's own slider does it (racesex_menu.swf setSlider's
        // changedCallback): GameDelegate.call(callbackName, [value, sliderID]), skse.SendModEvent("RSM_SliderChange",
        // callbackName, value) for RaceMenu's script sliders, the entry's position, then the list redrawn.
        // UI thread - skee's sculpt history goes to action a_index (-1 = before the first), the way the Sculpt tab's
        // History list does it (CharGen.GoToAction, then the list's historyIndex + requestUpdate). False: no Sculpt tab.
        bool ApplySculpt(int a_index)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue charGen, panels, editor, list;
            if (!movie || !movie->GetVariable(&charGen, "_global.skse.plugins.CharGen") || !charGen.IsObject() ||
                !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("vertexEditor", &editor) || !editor.IsObject()) {
                return false;
            }
            RE::GFxValue arg(static_cast<double>(a_index)), result;
            g_undoApplying = true;
            charGen.Invoke("GoToAction", &result, &arg, 1);
            if (editor.GetMember("historyList", &list) && list.IsObject()) {
                list.SetMember("historyIndex", result.IsNumber() ? result : arg);
                list.Invoke("requestUpdate");
            }
            g_undoApplying = false;
            return true;
        }

        bool ApplySlider(const UndoEntry& a_entry, double a_value)
        {
            RE::GFxValue entry, list;
            if (!SliderEntry(a_entry.callback, a_entry.sliderId, entry, &list)) {
                return false;
            }
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie : nullptr;
            g_undoApplying = true;
            const bool called = CallMenu(a_entry.callback.c_str(), { RE::GFxValue(a_value), RE::GFxValue(a_entry.sliderId) });
            RE::GFxValue skse;
            if (movie && movie->GetVariable(&skse, "_global.skse") && skse.IsObject()) {
                RE::GFxValue args[3];
                args[0] = "RSM_SliderChange";
                args[1] = a_entry.callback.c_str();
                args[2] = a_value;
                skse.Invoke("SendModEvent", nullptr, args, 3);
            }
            entry.SetMember("position", a_value);
            list.Invoke("InvalidateData");
            g_undoApplying = false;
            return called;
        }

        void ApplyLook(std::shared_ptr<UndoLook> a_look, int a_go, int a_tries);

        // a_ms later (UI thread): the next part of the same look load, if nothing stopped it.
        void ApplyLookLater(int a_ms, std::shared_ptr<UndoLook> a_look, int a_go, int a_tries)
        {
            std::thread([a_ms, a_look, a_go, a_tries]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddUITask([a_look, a_go, a_tries]() {
                    if (a_go != g_undoGo.load()) {
                        return;
                    }
                    if (!RaceMenuOpen()) {
                        g_undoBusy = false;
                        return;
                    }
                    ApplyLook(a_look, a_go, a_tries);
                });
            }).detach();
        }

        // The look load is over: busy off, a press made meanwhile runs (one step of the queue).
        void LookLoadDone()
        {
            g_undoBusy = false;
            const int queued = g_undoQueue.load();
            if (queued != 0) {
                const int step = queued < 0 ? -1 : 1;
                g_undoQueue -= step;
                SKSE::GetTaskInterface()->AddUITask([step]() { MoveUndo(step); });
            }
        }

        // UI thread: an undo look back on her - sex, then race through the menu's own calls (one per try, 2.5 s apart,
        // like Leave and undo), then the look like Reset race look loads it (body sliders / transforms off, the file
        // through RaceMenu's preset load, drawn scales 1 s later).
        void ApplyLook(std::shared_ptr<UndoLook> a_look, int a_go, int a_tries)
        {
            const auto& look = *a_look;
            auto        actor = Target();
            const auto  now = KeyOf(actor.get());
            if (!actor || !now || now->ref != look.key.ref) {
                logger::warn("RaceSwitch: undo / redo stopped - the menu's actor changed");
                g_undoBusy = false;
                return;
            }
            if (a_tries >= 4) {
                logger::warn("RaceSwitch: undo / redo stopped - could not get back to {}", KeyText(look.key));
                RE::DebugNotification("ShowRaceMenu NPC: couldn't undo that race or sex change");
                g_undoBusy = false;
                return;
            }
            g_undoApplying = true;  // the menu calls below are no new entry
            if (now->female != look.key.female) {
                logger::info("RaceSwitch: undo / redo - sex back to {}", look.key.female ? "female" : "male");
                CallMenu("ChangeSex", { RE::GFxValue(look.key.female ? 1.0 : 0.0) });
                g_undoApplying = false;
                ApplyLookLater(2500, a_look, a_go, a_tries + 1);
                return;
            }
            if (now->race != look.key.race) {
                if (!ChangeRaceThroughMenu(look.key.race, "undo / redo")) {  // also a race not in the list
                    g_undoApplying = false;
                    logger::warn("RaceSwitch: undo / redo stopped - {}: the menu's race change could not be called", KeyText(look.key));
                    RE::DebugNotification("ShowRaceMenu NPC: couldn't undo that race change");
                    g_undoBusy = false;
                    return;
                }
                g_undoApplying = false;
                ApplyLookLater(2500, a_look, a_go, a_tries + 1);
                return;
            }
            int ticket = 0;
            {
                std::lock_guard lock(g_lock);
                ticket = ++g_ticket;  // a pending put-back / clean step of the switch is dropped
                g_pending.reset();
            }
            if (g_bodyMorph) {
                g_bodyMorph->ClearMorphs(actor.get());
            }
            if (g_transform) {
                g_transform->RemoveAllReferenceTransforms(actor.get());
            } else if (const auto base = actor->GetActorBase()) {
                TakeOffTransforms(actor.get(), base->IsFemale(), RaceMenuTransformKey);  // RaceMenu 0.4.16
            }
            if (!actor->IsPlayerRef()) {
                DropWrongHeadTexture(actor.get(), look.file);
                RealMenu::TintsToRaceDefaults("undo / redo");  // NPC session only (0.4.168: Makeup textures matched right)
            }
            const bool loaded = LoadThroughMenu(look.file);
            g_undoApplying = false;
            if (!loaded) {
                g_undoBusy = false;
                return;
            }
            RealMenu::GuardPlayerReloads(2500);
            logger::info("RaceSwitch: undo / redo - look back on ({}, {})", KeyText(look.key), FileTints(look.file));
            PendScales(look.key, look.scales, look.positions);
            InOneSecond([key = look.key, ticket, scales = look.scales, positions = look.positions]() {
                ApplyScales(key, ticket, scales, positions, "1 s after undo / redo");
            });
            ErinPresetLater(look.key, ticket, true);  // an Erin Lazy Follower: her Erin skin (only) again
            // the menu's slider reload after the load (0.5 s) and the scales (1 s) are no new entry; busy goes after them
            std::thread([a_go]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                if (a_go != g_undoGo.load()) {
                    return;
                }
                ++g_editTick;
                {
                    std::lock_guard lock(g_lock);
                    g_undoOpen.reset();  // anything the load itself sent
                }
                LookLoadDone();
            }).detach();
        }

        // UI thread: undo (a_step -1) / redo (+1). The gesture still going on is closed first.
        void MoveUndo(int a_step)
        {
            const char* what = a_step < 0 ? "Undo" : "Redo";
            if (!RaceMenuOpen()) {
                return;
            }
            if (g_undoBusy.load()) {
                // Kept, run one after another
                g_undoQueue += a_step;
                logger::info("RaceSwitch: RaceMenu {} pressed during an undo / redo - queued ({} waiting)", what, std::abs(g_undoQueue.load()));
                return;
            }
            bool pending = false;
            {
                std::lock_guard lock(g_lock);
                pending = g_pending.has_value();
            }
            if (pending) {
                logger::info("RaceSwitch: {} - a race / sex look is still being put back, try again in a moment", what);
                RE::DebugNotification("ShowRaceMenu NPC: wait a moment, the race or sex change is still loading");
                return;
            }
            ++g_editTick;  // a close still waiting is done here
            CloseGesture();
            UndoEntry entry;
            int       index = -1;
            int       count = 0;
            {
                std::lock_guard lock(g_lock);
                count = static_cast<int>(g_undo.size());
                index = a_step < 0 ? g_undoAt - 1 : g_undoAt;
                if (index >= 0 && index < count) {
                    entry = g_undo[index];
                    g_undoAt += a_step;
                } else {
                    index = -1;
                }
            }
            if (index < 0) {
                g_undoQueue = 0;
                logger::info("RaceSwitch: RaceMenu {} - nothing to {}", what, a_step < 0 ? "undo" : "redo");
                RE::DebugNotification(a_step < 0 ? "ShowRaceMenu NPC: nothing to undo" : "ShowRaceMenu NPC: nothing to redo");
                return;
            }
            logger::info("RaceSwitch: RaceMenu {} - step {} of {}: {}", what, index + 1, count, EntryText(entry));
            if (entry.sculpt) {
                if (!ApplySculpt(a_step < 0 ? entry.sculptId - 1 : entry.sculptId)) {
                    logger::warn("RaceSwitch: RaceMenu {} - the Sculpt tab's history not found - skipped", what);
                }
                return;
            }
            if (entry.slider) {
                if (!ApplySlider(entry, a_step < 0 ? entry.before : entry.after)) {
                    logger::warn("RaceSwitch: RaceMenu {} - slider {} #{} not in the menu's list now - skipped", what, entry.callback, entry.sliderId);
                }
                return;
            }
            auto look = std::make_shared<UndoLook>(a_step < 0 ? entry.lookBefore : entry.lookAfter);
            g_undoBusy = true;
            const int go = ++g_undoGo;
            ApplyLook(look, go, 0);
        }
    }

    void NoteMenuCall(const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_argCount)
    {
        if (!a_method || g_undoApplying.load() || g_undoBusy.load() || !RaceMenuOpen()) {
            return;
        }
        const std::string_view method(a_method);
        if (method == "ChangeRace" || method == "ChangeSex") {
            NoteLookChange(method, 3500);  // its own look put-back runs ~2 s after it (ChangeRace sends [index, -1])
            return;
        }
        // a slider: GameDelegate.call(callbackName, [position, sliderID]) -> args [request, position, sliderID]
        if (a_args && a_argCount == 3 && a_args[1].IsNumber() && a_args[2].IsNumber()) {
            NoteSlider(a_method, a_args[2].GetNumber(), a_args[1].GetNumber());
            return;
        }
        if (method.starts_with("Change") && method != "ChangeName") {
            NoteLookChange(method, 600);
        }
    }

    void NoteSculptAction(int a_id)
    {
        if (g_undoApplying.load() || g_undoBusy.load() || !RaceMenuOpen()) {
            return;
        }
        ++g_editTick;  // a gesture still open closes first (its step comes before this one)
        CloseGesture();
        UndoEntry entry;
        entry.sculpt = true;
        entry.sculptId = a_id;
        PushUndo(std::move(entry));
    }

    void NoteUndoEdit(std::string_view a_what)
    {
        if (a_what == "RSM_SliderChange") {
            return;  // the slider's own GameDelegate call is its entry (NoteMenuCall)
        }
        NoteLookChange(a_what, a_what == "preset loaded" ? 2500 : 600);  // a preset load: RaceMenu's reload 0.5 s later
    }

    namespace
    {
        // One node's skee transform keys on the third-person skeleton - RaceMenu's own slider keys (scale /
        // position, the sum of their position offsets) and whether another mod's key is on it too (0.4.200).
        struct NodeKeys
        {
            bool                   scale = false;
            bool                   position = false;
            bool                   other = false;
            INiTransform::Position offset{ 0.0f, 0.0f, 0.0f };
        };

        // Collects every node's keys. 0.4.200 (user video 2026-11-26 15-40-37: player's breasts broken after a preset
        // load - 0.4.198 took 97 MuSE / SOFTBODY position keys off: Soft_*, mouth, anus bones; MuSE's keys are the whole
        // bone position and MuSE puts them back itself): only RaceMenu's own keys count, any other key marks the node.
        class NodeKeysCollector : public INiTransform::NodeVisitor
        {
        public:
            bool VisitPosition(const char* a_node, const char* a_key, INiTransform::Position& a_position) override
            {
                if (a_node && a_key) {
                    auto& n = nodes[a_node];
                    if (!RaceMenuTransformKey(a_key)) {
                        n.other = true;
                        return false;
                    }
                    n.position = true;
                    n.offset.x += a_position.x;
                    n.offset.y += a_position.y;
                    n.offset.z += a_position.z;
                }
                return false;
            }
            bool VisitRotation(const char* a_node, const char* a_key, INiTransform::Rotation&) override
            {
                if (a_node && a_key && !RaceMenuTransformKey(a_key)) {
                    nodes[a_node].other = true;
                }
                return false;
            }
            bool VisitScale(const char* a_node, const char* a_key, float) override
            {
                if (a_node && a_key) {
                    if (RaceMenuTransformKey(a_key)) {
                        nodes[a_node].scale = true;
                    } else {
                        nodes[a_node].other = true;
                    }
                }
                return false;
            }
            bool VisitScaleMode(const char*, const char*, std::uint32_t) override { return false; }
            std::map<std::string, NodeKeys> nodes;
        };

        // The actor's keys per node now (third person, her sex).
        std::map<std::string, NodeKeys> NodeKeysOf(RE::Actor* a_actor, bool a_female)
        {
            NodeKeysCollector collector;
            if (g_transform && a_actor) {
                g_transform->VisitNodes(a_actor, false, a_female, collector);
            }
            return std::move(collector.nodes);
        }

        // BeforePresetLoad with RaceMenu 0.4.16: the bones RaceMenu's sliders hold now; 1 s after the load (after RaceMenu's reload) the
        // ones the preset has nothing for are drawn again, from the skeleton and what other mods hold on them.
        void OldBonesAfterPreset(RE::Actor* a_actor, const Key& a_key)
        {
            const auto held = [](RE::Actor* a_of, bool a_female) {
                std::set<std::string> nodes;
                for (const bool first : { false, true }) {
                    for (const auto& [node, name] : OldTransformKeys(a_of, first, a_female, RaceMenuTransformKey)) {
                        nodes.insert(node);
                    }
                }
                return nodes;
            };
            auto before = held(a_actor, a_key.female);
            if (before.empty()) {
                return;
            }
            InOneSecond([a_key, held, ticket = g_ticket.load(), before = std::move(before)]() {
                auto       actor = Target();
                const auto now = KeyOf(actor.get());
                if (ticket != g_ticket.load() || !now || *now != a_key) {
                    return;  // another race / sex or another look since: that one looks after its bones
                }
                auto nodes = before;
                for (const auto& node : held(actor.get(), a_key.female)) {
                    nodes.erase(node);
                }
                RedrawMovedNodes(a_key, ticket, nodes, "1 s after a preset load");
            });
        }
    }

    void BeforePresetLoad(std::string_view a_path)
    {
        if (RealMenu::IsTempLookFile(a_path)) {  // own looks are SRMNPC_ too now
            return;  // this plugin's own loads put their bones back themselves
        }
        auto       actor = Target();
        const auto key = KeyOf(actor.get());
        auto       root = actor ? actor->Get3D(false) : nullptr;
        if (!actor || !key || !root) {
            return;
        }
        if (!g_transform) {
            OldBonesAfterPreset(actor.get(), *key);
            return;
        }
        // 0.4.198 (user video 2026-11-26 15-05-36: after a preset load genital / body-scale bones kept their old size until
        // that slider was touched): skee's preset load removes every transform key and adds the preset's, but leaves a
        // bone without keys as it is drawn (skee source, Race Change Fix 0.3.6). 1 s after the load (after RaceMenu's
        // reload) a bone that had a scale / position key before and has none now goes back: scale 1, its old offsets
        // taken off - only if it is still drawn as before the load (nothing else moved it).
        auto before = NodeKeysOf(actor.get(), key->female);
        if (before.empty()) {
            return;
        }
        std::map<std::string, std::pair<float, RE::NiPoint3>> drawn;
        for (const auto& [node, keys] : before) {
            if (auto obj = root->GetObjectByName(node)) {
                drawn.emplace(node, std::make_pair(obj->local.scale, obj->local.translate));
            }
        }
        const int ticket = g_ticket.load();
        InOneSecond([key = *key, ticket, before = std::move(before), drawn = std::move(drawn)]() {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            auto       root = actor ? actor->Get3D(false) : nullptr;
            if (ticket != g_ticket.load() || !now || *now != key || !root) {
                return;
            }
            const auto  after = NodeKeysOf(actor.get(), key.female);
            int         scales = 0;
            int         moved = 0;
            std::string log;
            for (const auto& [node, keys] : before) {
                auto       obj = root->GetObjectByName(node);
                auto       old = drawn.find(node);
                const auto it = after.find(node);
                // a bone another mod keys too (MuSE, SOFTBODY) before or after the load is left alone
                if (!obj || old == drawn.end() || keys.other || (it != after.end() && it->second.other)) {
                    continue;
                }
                if (keys.scale && (it == after.end() || !it->second.scale) && std::abs(obj->local.scale - old->second.first) < 1e-4f &&
                    std::abs(obj->local.scale - 1.0f) > 1e-4f) {
                    log += std::format(" '{}' scale {:.3f} -> 1;", node, obj->local.scale);
                    obj->local.scale = 1.0f;
                    ++scales;
                }
                const auto& p = obj->local.translate;
                const auto& q = old->second.second;
                if (keys.position && (it == after.end() || !it->second.position) && std::abs(p.x - q.x) < 1e-4f && std::abs(p.y - q.y) < 1e-4f &&
                    std::abs(p.z - q.z) < 1e-4f && (keys.offset.x != 0.0f || keys.offset.y != 0.0f || keys.offset.z != 0.0f)) {
                    log += std::format(" '{}' position offset ({:.2f}, {:.2f}, {:.2f}) taken off;", node, keys.offset.x, keys.offset.y, keys.offset.z);
                    obj->local.translate.x -= keys.offset.x;
                    obj->local.translate.y -= keys.offset.y;
                    obj->local.translate.z -= keys.offset.z;
                    ++moved;
                }
            }
            if (scales || moved) {
                RE::NiUpdateData data;
                root->Update(data);
            }
            logger::info("RaceSwitch: {} 1 s after a preset load: {} bone scale(s) / {} bone position(s) without keys now set back{}",
                KeyText(key), scales, moved, log);
        });
    }

    void Undo()
    {
        MoveUndo(-1);
    }

    void Redo()
    {
        MoveUndo(1);
    }

    bool UndoRunning()
    {
        return g_undoBusy.load();
    }

    bool LookOnItsWay()
    {
        std::lock_guard lock(g_lock);
        return g_pending.has_value();
    }

    bool TakeLeftByUndo()
    {
        return g_leftByUndo.exchange(false);
    }

    namespace
    {
        // One step of SwitchThen: what is still different is changed, then the next step looks again.
        // a_ref: the actor it started on - the menu opened on another one meanwhile stops it.
        void SwitchStep(int a_run, RE::FormID a_ref, RE::FormID a_race, bool a_female, int a_tries, Pace a_pace, std::function<void(bool)> a_done, int a_waits = 0)
        {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            if (!now || now->ref != a_ref) {
                logger::info("RaceSwitch: switch for a preset stopped - the menu's actor changed");
                return;
            }
            const bool sex = now->female != a_female;
            const bool race = now->race != a_race;
            if (!sex && !race) {
                // The panel sends a loaded look's colours 0.5 s after it, and drops those of a look loaded before that is through: the
                // look of the race change has to be on and through first, or the preset's hair colour never comes
                if ((LookOnItsWay() || RealMenu::PanelReloading()) && a_waits < 50) {  // 5 s
                    UndoStepLater(100, a_run, [a_run, a_ref, a_race, a_female, a_tries, a_pace, a_waits, a_done = std::move(a_done)]() {
                        SwitchStep(a_run, a_ref, a_race, a_female, a_tries, a_pace, a_done, a_waits + 1);
                    });
                    return;
                }
                if (a_waits > 0) {
                    logger::info("RaceSwitch: switch for a preset - waited {} more ms for the look of the race change{}", a_waits * 100,
                        a_waits >= 50 ? ", it is still not through" : "");
                }
                a_done(true);
                return;
            }
            if (a_tries <= 0) {
                logger::warn("RaceSwitch: switch for a preset stopped - still {}", KeyText(*now));
                a_done(false);
                return;
            }
            if (sex) {
                logger::info("RaceSwitch: switch for a preset - sex to {}", a_female ? "female" : "male");
                CallMenu("ChangeSex", { RE::GFxValue(a_female ? 1.0 : 0.0) });
            } else if (!ChangeRaceThroughMenu(a_race, "switch for a preset")) {
                a_done(false);
                return;
            }
            // the last change settles (its clean look 0.3 s, reload 0.8 s, scales 1.3 s; kFull: + its start look 2 s) before the preset
            // goes on. kFast: the race change comes before the sex change's clean look, which then never starts
            const int wait = sex && race ? (a_pace == Pace::kFast ? 200 : 1500) : (a_pace == Pace::kFull ? 2500 : 1500);
            UndoStepLater(wait, a_run, [a_run, a_ref, a_race, a_female, a_tries, a_pace, a_done = std::move(a_done)]() {
                SwitchStep(a_run, a_ref, a_race, a_female, a_tries - 1, a_pace, a_done);
            });
        }
    }

    void SwitchThen(RE::FormID a_race, bool a_female, std::function<void(bool)> a_done, Pace a_pace)
    {
        if (const auto actor = Target()) {
            SwitchStep(++g_undoRun, actor->GetFormID(), a_race, a_female, 4, a_pace, std::move(a_done));
        }
    }

    void CloseMenu(std::string_view a_what)
    {
        CloseByName(a_what);
    }

    void StartFromNow()
    {
        std::vector<UndoEntry> old;
        int                    ticket = 0;
        {
            std::lock_guard lock(g_lock);
            ticket = ++g_ticket;
            old.swap(g_undo);
            g_undoAt = 0;
            g_undoOpen.reset();
            ++g_editTick;
            g_saved.clear();
            g_pending.reset();
            g_startSaved.clear();
            g_startScales.clear();
            g_startPositions.clear();
            g_startHeads.clear();
            g_startErin.clear();
            g_resetTo.reset();
            g_openKey.reset();
        }
        for (const auto& entry : old) {
            DropFiles(entry);
        }
        StartLookLater(std::nullopt, ticket, 300, "after Reset Player");
    }

    bool CloseWithoutSaving()
    {
        ++g_undoRun;  // a switch or undo still on its way stops
        g_undoing = true;
        if (!CloseByName("Reset in RaceMenu")) {
            g_undoing = false;
            return false;
        }
        return true;
    }

    bool LeaveAndUndo()
    {
        auto ui = RE::UI::GetSingleton();
        if (!ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return false;
        }
        bool ready = false;
        {
            std::lock_guard lock(g_lock);
            ready = g_openKey && g_startSaved.contains(*g_openKey);
        }
        if (!ready) {
            logger::info("RaceSwitch: Leave and undo - no start look yet (wait 2 s after opening)");
            RE::DebugNotification("ShowRaceMenu NPC: nothing to undo yet");
            return false;
        }
        const int undo = ++g_undoRun;
        logger::info("RaceSwitch: Leave and undo started");
        UndoStep(undo);
        return true;
    }

    void ResetTng(RE::Actor* a_actor)
    {
        if (a_actor) {
            ApplyTng(a_actor, TngLook{}, "Reset NPC: TNG's defaults");
        }
    }

    bool TakeOffPaints(RE::Actor* a_actor)
    {
        if (!g_paintsV1 || !a_actor || a_actor->IsPlayerRef()) {
            return false;
        }
        TakeOffOldPaints(a_actor);
        return true;
    }

    void TakeOffBodyScales(RE::Actor* a_actor)
    {
        const auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        const auto [keys, nodes] = TakeOffTransforms(a_actor, base->IsFemale(), RaceMenuTransformKey);
        logger::info("RaceSwitch: {} [{:08X}] - {} RaceMenu body scale key(s) on {} node(s) taken off", a_actor->GetDisplayFullName(),
            a_actor->GetFormID(), keys, nodes);
    }

    std::size_t ClearBody(RE::Actor* a_actor, bool a_sameSkeleton)
    {
        if (!a_actor) {
            return 0;
        }
        std::size_t values = 0;
        if (g_bodyMorph) {
            MorphCollector collector;
            g_bodyMorph->VisitMorphValues(a_actor, collector);
            values = collector.values.size();
            g_bodyMorph->ClearMorphs(a_actor);
            g_bodyMorph->ApplyBodyMorphs(a_actor, true);
        }
        // Mu Skeleton Editor's keys are whole bone positions (SOFTBODY's mouth / breast bones are not in the skeleton
        // file). Without them those bones drop to their parent's origin (torn teeth), and the editor puts them back only
        // on a new 3D load - so they stay while the skeleton stays.
        const auto notMuse = [](std::string_view a_key) { return a_key != kMuseKey; };
        const auto base = a_actor->GetActorBase();
        const bool female = base && base->IsFemale();
        const auto [keys, nodes] = TakeOffTransforms(a_actor, female, notMuse);
        const auto transforms = std::format("{} (on {} node(s){}{})", keys, nodes, a_actor->Is3DLoaded() ? ", drawn again" : "",
            a_sameSkeleton ? "; Mu Skeleton Editor's kept" : "");
        if (a_sameSkeleton || !g_transform) {
            TakeOffTransforms(a_actor, !female, notMuse, false);  // stored for the other sex, not drawn now
        } else {
            g_transform->RemoveAllReferenceTransforms(a_actor);  // another skeleton comes: old bone positions must not stay
        }
        logger::info("RaceSwitch: {} [{:08X}] - {} body slider value(s) and {} node transform(s) taken off", a_actor->GetDisplayFullName(),
            a_actor->GetFormID(), g_bodyMorph ? std::to_string(values) : std::string("no (skee interface missing)"), transforms);
        return values;
    }

    namespace
    {
        constexpr const char* kHairPosKey = "HairPositioner";

        // The C++ functions behind RaceMenu's script functions. For rotations in every version (they take the matrix as a look file
        // has it), for the rest with RaceMenu 0.4.16 (Skyrim 1.5.97): its Override / NiTransform interfaces are the old ones. They
        // are the same in every version (NiOverride.psc). A string argument is the game's
        // string pointer (SKSE's BSFixedString has no copy constructor: passed in a register).
        struct OldSkee
        {
            using Ref = RE::TESObjectREFR*;
            using Str = const char*;
            using U = std::uint32_t;
            bool paints = false, scales = false, moves = false;
            bool (*hasNode)(void*, Ref, bool, Str, U, U) = nullptr;
            void (*removeNode)(void*, Ref, bool, Str, U, U) = nullptr;
            void (*addNodeFloat)(void*, Ref, bool, Str, U, U, float, bool) = nullptr;
            void (*addNodeInt)(void*, Ref, bool, Str, U, U, U, bool) = nullptr;
            void (*addNodeBool)(void*, Ref, bool, Str, U, U, bool, bool) = nullptr;
            void (*addNodeString)(void*, Ref, bool, Str, U, U, Str, bool) = nullptr;
            bool (*hasSkin)(void*, Ref, bool, bool, U, U, U) = nullptr;
            void (*removeSkin)(void*, Ref, bool, bool, U, U, U) = nullptr;
            void (*addSkinFloat)(void*, Ref, bool, bool, U, U, U, float, bool) = nullptr;
            void (*addSkinInt)(void*, Ref, bool, bool, U, U, U, U, bool) = nullptr;
            void (*addSkinBool)(void*, Ref, bool, bool, U, U, U, bool, bool) = nullptr;
            void (*addSkinString)(void*, Ref, bool, bool, U, U, U, Str, bool) = nullptr;
            bool (*hasScale)(void*, Ref, bool, bool, Str, Str) = nullptr;
            float (*getScale)(void*, Ref, bool, bool, Str, Str) = nullptr;
            bool (*removeScale)(void*, Ref, bool, bool, Str, Str) = nullptr;
            void (*addScale)(void*, Ref, bool, bool, Str, Str, float) = nullptr;
            void (*updateNode)(void*, Ref, bool, bool, Str) = nullptr;
            // The lists hold the game's string pointers (SKSE's BSFixedString: no destructor, nothing to release)
            std::vector<Str> (*nodeNames)(void*, Ref, bool, bool) = nullptr;
            std::vector<Str> (*nodeKeys)(void*, Ref, bool, bool, Str) = nullptr;
            bool (*removeScaleMode)(void*, Ref, bool, bool, Str, Str) = nullptr;
            bool lists = false;
            using Floats = RE::BSScript::Array*;  // a script array (SKSE's VMArray is only this pointer)
            bool (*hasPosition)(void*, Ref, bool, bool, Str, Str) = nullptr;
            bool (*removePosition)(void*, Ref, bool, bool, Str, Str) = nullptr;
            void (*addPosition)(void*, Ref, bool, bool, Str, Str, Floats) = nullptr;
            bool (*hasRotation)(void*, Ref, bool, bool, Str, Str) = nullptr;
            bool (*removeRotation)(void*, Ref, bool, bool, Str, Str) = nullptr;
            void (*addRotation)(void*, Ref, bool, bool, Str, Str, Floats) = nullptr;

            // Main thread, in game. Looked up once.
            static const OldSkee& Get()
            {
                static const OldSkee calls = [] {
                    OldSkee    o;
                    bool       ok = true;
                    const auto find = [&ok](auto& a_fn, const char* a_name) {
                        a_fn = reinterpret_cast<std::remove_reference_t<decltype(a_fn)>>(Papyrus::NativeFunction("NiOverride", a_name, L"skee64.dll"));
                        ok = ok && a_fn;
                    };
                    find(o.hasNode, "HasNodeOverride");
                    find(o.removeNode, "RemoveNodeOverride");
                    find(o.addNodeFloat, "AddNodeOverrideFloat");
                    find(o.addNodeInt, "AddNodeOverrideInt");
                    find(o.addNodeBool, "AddNodeOverrideBool");
                    find(o.addNodeString, "AddNodeOverrideString");
                    find(o.hasSkin, "HasSkinOverride");
                    find(o.removeSkin, "RemoveSkinOverride");
                    find(o.addSkinFloat, "AddSkinOverrideFloat");
                    find(o.addSkinInt, "AddSkinOverrideInt");
                    find(o.addSkinBool, "AddSkinOverrideBool");
                    find(o.addSkinString, "AddSkinOverrideString");
                    o.paints = std::exchange(ok, true);
                    find(o.hasScale, "HasNodeTransformScale");
                    find(o.getScale, "GetNodeTransformScale");
                    find(o.removeScale, "RemoveNodeTransformScale");
                    find(o.addScale, "AddNodeTransformScale");
                    find(o.updateNode, "UpdateNodeTransform");
                    o.scales = std::exchange(ok, true);
                    find(o.hasPosition, "HasNodeTransformPosition");
                    find(o.removePosition, "RemoveNodeTransformPosition");
                    find(o.addPosition, "AddNodeTransformPosition");
                    find(o.hasRotation, "HasNodeTransformRotation");
                    find(o.removeRotation, "RemoveNodeTransformRotation");
                    find(o.addRotation, "AddNodeTransformRotation");
                    o.moves = std::exchange(ok, true) && o.updateNode;
                    find(o.nodeNames, "GetNodeTransformNames");
                    find(o.nodeKeys, "GetNodeTransformKeys");
                    find(o.removeScaleMode, "RemoveNodeTransformScaleMode");
                    o.lists = ok && o.scales && o.moves;
                    logger::info("RaceSwitch: RaceMenu's script functions - paints {}, body scales {}, moved / turned body parts {}, lists of them {}",
                        o.paints ? "found" : "NOT found", o.scales ? "found" : "NOT found", o.moves ? "found" : "NOT found", o.lists ? "found" : "NOT found");
                    return o;
                }();
                return calls;
            }
        };

        // The (node, key) pairs of one skeleton whose key a_match accepts.
        std::set<std::pair<std::string, std::string>> OldTransformKeys(RE::Actor* a_actor, bool a_firstPerson, bool a_female, bool (*a_match)(std::string_view))
        {
            std::set<std::pair<std::string, std::string>> found;
            const auto&                                   old = OldSkee::Get();
            if (!old.lists) {
                return found;
            }
            for (const auto node : old.nodeNames(nullptr, a_actor, a_firstPerson, a_female)) {
                if (!node) {
                    continue;
                }
                for (const auto key : old.nodeKeys(nullptr, a_actor, a_firstPerson, a_female, node)) {
                    if (key && a_match(key)) {
                        found.emplace(node, key);
                    }
                }
            }
            return found;
        }

        // Everything one key does to a node: off.
        void RemoveOldTransform(RE::Actor* a_actor, bool a_firstPerson, bool a_female, const std::string& a_node, const std::string& a_key)
        {
            const auto&             old = OldSkee::Get();
            const RE::BSFixedString node(a_node), key(a_key);
            for (const auto remove : { old.removePosition, old.removeRotation, old.removeScale, old.removeScaleMode }) {
                remove(nullptr, a_actor, a_firstPerson, a_female, node.c_str(), key.c_str());
            }
        }

        // What one RaceMenu key does to a node. The game's strings: the old functions compare pointers.
        struct NodeScale
        {
            bool                 first = false;
            RE::BSFixedString    node, key;
            std::optional<float> scale;
            std::vector<float>   position;  // 3 values, or none
            std::vector<float>   rotation;  // a 3 x 3 matrix (9), or none
        };

        // A script array of these numbers (null: the game made none).
        RE::BSTSmartPointer<RE::BSScript::Array> ScriptArray(const std::vector<float>& a_values)
        {
            RE::BSTSmartPointer<RE::BSScript::Array> out;
            auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (vm && vm->CreateArray1(RE::BSScript::TypeInfo(RE::BSScript::TypeInfo::RawType::kFloat), static_cast<std::uint32_t>(a_values.size()), out) && out) {
                for (std::uint32_t i = 0; i < a_values.size(); ++i) {
                    (*out)[i].SetFloat(a_values[i]);
                }
            }
            return out;
        }

        // The node drawn again from its skeleton + the keys left. With no key left on the actor RaceMenu draws nothing and the bone stays
        // where it was (a head height carried to the next race): a key that moves nothing is there while it draws.
        void UpdateOldNode(RE::Actor* a_actor, bool a_firstPerson, bool a_female, const std::string& a_node)
        {
            const auto& old = OldSkee::Get();
            if (!old.updateNode) {
                return;
            }
            const RE::BSFixedString node(a_node), nothing("SRMNPCRedraw");
            const auto              zero = old.moves ? ScriptArray({ 0.0f, 0.0f, 0.0f }) : RE::BSTSmartPointer<RE::BSScript::Array>();
            if (zero) {
                old.addPosition(nullptr, a_actor, a_firstPerson, a_female, node.c_str(), nothing.c_str(), zero.get());
            }
            old.updateNode(nullptr, a_actor, a_firstPerson, a_female, node.c_str());
            if (zero) {
                old.removePosition(nullptr, a_actor, a_firstPerson, a_female, node.c_str(), nothing.c_str());
            }
        }

        // Position and / or rotation of a node into skee's data.
        void AddMove(RE::Actor* a_actor, bool a_female, const NodeScale& a_n, bool a_position)
        {
            const auto& calls = OldSkee::Get();
            if (!calls.moves) {
                return;
            }
            if (a_position && a_n.position.size() == 3) {
                if (const auto values = ScriptArray(a_n.position)) {
                    calls.addPosition(nullptr, a_actor, a_n.first, a_female, a_n.node.c_str(), a_n.key.c_str(), values.get());
                }
            }
            if (a_n.rotation.size() == 9) {
                if (const auto values = ScriptArray(a_n.rotation)) {
                    calls.addRotation(nullptr, a_actor, a_n.first, a_female, a_n.node.c_str(), a_n.key.c_str(), values.get());
                }
            }
        }

        // RaceMenu's own body scales, moved and turned parts in a look file.
        std::vector<NodeScale> ScalesOf(const nlohmann::ordered_json& a_look)
        {
            std::vector<NodeScale> out;
            if (!a_look.contains("transforms") || !a_look["transforms"].is_array()) {
                return out;
            }
            for (const auto& entry : a_look["transforms"]) {
                if (!entry.is_object() || !entry.contains("node") || !entry["node"].is_string() || !entry.contains("keys") || !entry["keys"].is_array()) {
                    continue;
                }
                for (const auto& key : entry["keys"]) {
                    const auto name = key.is_object() && key.contains("name") && key["name"].is_string() ? key["name"].get<std::string>() : std::string();
                    if (!RaceMenuTransformKey(name) || !key.contains("values") || !key["values"].is_array()) {
                        continue;
                    }
                    NodeScale n{ !ThirdPerson(entry), RE::BSFixedString(entry["node"].get<std::string>()), RE::BSFixedString(name) };
                    std::array<std::optional<float>, 3> position;
                    std::array<std::optional<float>, 9> rotation;
                    for (const auto& v : key["values"]) {
                        if (!v.is_object() || !v.contains("key") || !v["key"].is_number() || !v.contains("data") || !v["data"].is_number()) {
                            continue;
                        }
                        const auto kind = v["key"].get<int>();
                        const auto index = v.contains("index") && v["index"].is_number() ? v["index"].get<int>() : 0;
                        if (kind == 30) {
                            n.scale = v["data"].get<float>();
                        } else if (kind == 31 && index >= 0 && index < 3) {
                            position[index] = v["data"].get<float>();
                        } else if (kind == 32 && index >= 0 && index < 9) {
                            rotation[index] = v["data"].get<float>();
                        }
                    }
                    if (std::ranges::all_of(position, [](const auto& a_v) { return a_v.has_value(); })) {
                        std::ranges::transform(position, std::back_inserter(n.position), [](const auto& a_v) { return *a_v; });
                    }
                    if (std::ranges::all_of(rotation, [](const auto& a_v) { return a_v.has_value(); })) {
                        std::ranges::transform(rotation, std::back_inserter(n.rotation), [](const auto& a_v) { return *a_v; });
                    }
                    if (n.scale || !n.position.empty() || !n.rotation.empty()) {
                        out.push_back(std::move(n));
                    }
                }
            }
            return out;
        }
    }

    void PutLookBody(RE::Actor* a_actor, const nlohmann::ordered_json& a_look, bool a_newSkeleton)
    {
        const auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base || !a_look.is_object()) {
            return;
        }
        const bool female = base->IsFemale();
        const auto list = [&](const char* a_key) {
            return a_look.contains(a_key) && a_look[a_key].is_array() ? a_look[a_key] : nlohmann::ordered_json::array();
        };
        const auto text = [](const nlohmann::ordered_json& a_entry, const char* a_key) {
            return a_entry.is_object() && a_entry.contains(a_key) && a_entry[a_key].is_string() ? a_entry[a_key].get<std::string>() : std::string();
        };
        if (a_newSkeleton) {
            ClearBody(a_actor, false);  // bone positions of the old race's skeleton must not stay
        } else {
            TakeOffTransforms(a_actor, female, RaceMenuTransformKey);
        }
        std::size_t morphs = 0, scales = 0;
        const auto  body = list("bodyMorphs");
        // Hair Positioner keeps an NPC's values as body morphs of its own key: the ones in the look file, else the ones it has
        const auto hair = list("srmnpcHairPos");
        const auto hairNow = KeyMorphs(a_actor, kHairPosKey);
        if (g_bodyMorph && !body.empty()) {
            g_bodyMorph->ClearMorphs(a_actor);
            for (const auto& entry : body) {
                const auto name = text(entry, "name");
                if (name.empty() || !entry.contains("keys") || !entry["keys"].is_array()) {
                    continue;
                }
                for (const auto& key : entry["keys"]) {
                    if (const auto id = text(key, "key"); !id.empty() && id != kHairPosKey && key.contains("value") && key["value"].is_number()) {
                        g_bodyMorph->SetMorph(a_actor, name.c_str(), id.c_str(), key["value"].get<float>());
                        ++morphs;
                    }
                }
            }
            g_bodyMorph->ApplyBodyMorphs(a_actor, true);
        }
        if (!hair.empty()) {
            std::vector<std::pair<std::string, float>> values;
            for (const auto& v : hair) {
                if (const auto name = text(v, "name"); !name.empty() && v.contains("value") && v["value"].is_number()) {
                    values.emplace_back(name, v["value"].get<float>());
                }
            }
            SetKeyMorphs(a_actor, kHairPosKey, values);
        } else if (!hairNow.empty() && !body.empty()) {
            SetKeyMorphs(a_actor, kHairPosKey, hairNow);
        }
        // Rotations in every version, with RaceMenu 0.4.16 the scales and positions too
        for (const auto& calls = OldSkee::Get(); const auto& n : ScalesOf(a_look)) {
            if (g_transform && n.rotation.empty()) {
                continue;  // the interface below
            }
            if (!g_transform && calls.scales && n.scale) {
                calls.addScale(nullptr, a_actor, n.first, female, n.node.c_str(), n.key.c_str(), *n.scale);
            }
            AddMove(a_actor, female, n, !g_transform);
            ++scales;
            if (calls.updateNode && a_actor->Is3DLoaded()) {
                calls.updateNode(nullptr, a_actor, n.first, female, n.node.c_str());
            }
        }
        // RaceMenu's own scale / position keys only: other mods put theirs on themselves
        const auto nodes = g_transform ? list("transforms") : nlohmann::ordered_json::array();
        for (const auto& entry : nodes) {
            const auto node = text(entry, "node");
            if (node.empty() || !entry.contains("keys") || !entry["keys"].is_array()) {
                continue;
            }
            const bool first = !ThirdPerson(entry);
            bool       any = false;
            for (const auto& key : entry["keys"]) {
                const auto name = text(key, "name");
                if (!RaceMenuTransformKey(name) || !key.contains("values") || !key["values"].is_array()) {
                    continue;
                }
                INiTransform::Position position{};
                bool                   moved = false;
                for (const auto& value : key["values"]) {
                    if (!value.is_object() || !value.contains("key") || !value["key"].is_number() || !value.contains("data") || !value["data"].is_number()) {
                        continue;
                    }
                    const auto kind = value["key"].get<int>();
                    const auto index = value.contains("index") && value["index"].is_number() ? value["index"].get<int>() : 0;
                    if (kind == 30) {
                        g_transform->AddNodeTransformScale(a_actor, first, female, node.c_str(), name.c_str(), value["data"].get<float>());
                        any = true;
                    } else if (kind == 31 && index >= 0 && index < 3) {
                        (index == 0 ? position.x : index == 1 ? position.y : position.z) = value["data"].get<float>();
                        moved = true;
                    } else if (kind == 33) {
                        g_transform->AddNodeTransformScaleMode(a_actor, first, female, node.c_str(), name.c_str(), value["data"].get<std::uint32_t>());
                        any = true;
                    }
                }
                if (moved) {
                    g_transform->AddNodeTransformPosition(a_actor, first, female, node.c_str(), name.c_str(), position);
                    any = true;
                }
            }
            if (any) {
                ++scales;
                if (a_actor->Is3DLoaded()) {
                    g_transform->UpdateNodeTransforms(a_actor, first, female, node.c_str());
                }
            }
        }
        logger::info("RaceSwitch: {} [{:08X}] - body of its look put on (this save has another one): {} body slider value(s), {} node(s) scaled / moved{}",
            a_actor->GetDisplayFullName(), a_actor->GetFormID(), morphs, scales, a_newSkeleton ? ", old body off first (other race / sex)" : "");
    }

    namespace
    {
        // What a look has in skee: which paints, and the OBody sliders the NPC had before its first edit (none known: left alone).
        struct LookBody
        {
            struct Paint
            {
                bool          skin = false, first = false;
                std::string   node;
                std::uint32_t slots = 0;
                std::uint16_t key = 0;
                std::uint8_t  index = 0;
                nlohmann::json data;  // its value in the look file
                int            type = 0;  // skee's OverrideVariant: 2 text, 3 number, 4 float, 5 bool
            };
            std::vector<Paint>                     paints;
            std::vector<NodeScale>                 scales;
            bool                                   hair = false;  // Hair Positioner's values are in the look file
            std::optional<nlohmann::ordered_json> obody;
            std::vector<MorphValue>                originals;  // a Lazy Follower: the body sliders of its original preset, for the save
            bool                                   foreign = false;
        };
        std::map<RE::FormID, LookBody> g_lookBodies;  // main thread

        // One transform key of a node with all its values.
        struct NodeKey
        {
            bool                                  first = false;
            std::string                           node, key;
            std::optional<INiTransform::Position> position;
            std::optional<INiTransform::Rotation> rotation;
            std::optional<float>                  scale;
            std::optional<std::uint32_t>          mode;
        };

        // Collects RaceMenu's own transform keys of one skeleton (a_all: Mu Skeleton Editor's too).
        class NodeKeyCollector : public INiTransform::NodeVisitor
        {
        public:
            NodeKeyCollector(bool a_first, bool a_all) :
                first(a_first), all(a_all) {}
            bool VisitPosition(const char* a_node, const char* a_key, INiTransform::Position& a_v) override { return Set(a_node, a_key, &NodeKey::position, a_v); }
            bool VisitRotation(const char* a_node, const char* a_key, INiTransform::Rotation& a_v) override { return Set(a_node, a_key, &NodeKey::rotation, a_v); }
            bool VisitScale(const char* a_node, const char* a_key, float a_v) override { return Set(a_node, a_key, &NodeKey::scale, a_v); }
            bool VisitScaleMode(const char* a_node, const char* a_key, std::uint32_t a_v) override { return Set(a_node, a_key, &NodeKey::mode, a_v); }

            std::map<std::pair<std::string, std::string>, NodeKey> found;

        private:
            // False: go on with the next one.
            template <class T, class V>
            bool Set(const char* a_node, const char* a_key, T a_field, const V& a_value)
            {
                if (a_node && a_key && (RaceMenuTransformKey(a_key) || (all && std::string_view(a_key) == kMuseKey))) {
                    auto& n = found[{ a_node, a_key }];
                    n.first = first;
                    n.node = a_node;
                    n.key = a_key;
                    n.*a_field = a_value;
                }
                return false;
            }
            bool first, all;
        };

        // What was taken out of skee's data for a save.
        struct HeldBody
        {
            RE::FormID                                              ref = 0;
            bool                                                    female = false;
            std::vector<MorphValue>                                 morphs;     // back in
            std::vector<MorphValue>                                 originals;  // in the save only
            std::vector<NodeKey>                                    nodes;
            std::vector<std::pair<LookBody::Paint, OverrideValue>> paints;
            std::vector<LookBody::Paint>                           oldPaints;  // RaceMenu 0.4.16
            std::vector<NodeScale>                                 oldScales;
        };
        std::vector<HeldBody> g_held;       // main thread
        std::function<void()> g_heldAfter;  // main thread

        // Data only: nothing is drawn again, so what is shown stays.
        void TakeOut(RE::Actor* a_actor, const LookBody& a_look, HeldBody& a_held)
        {
            a_held.ref = a_actor->GetFormID();
            a_held.female = a_actor->GetActorBase()->IsFemale();
            if (g_bodyMorph) {
                MorphCollector collector;
                g_bodyMorph->VisitMorphValues(a_actor, collector);
                bool obody = false;
                for (auto& v : collector.values) {
                    if (a_look.hair && v.key == kHairPosKey) {
                        g_bodyMorph->ClearMorph(a_actor, v.name.c_str(), v.key.c_str());
                        a_held.morphs.push_back(std::move(v));
                        continue;
                    }
                    const bool isObody = _stricmp(v.key.c_str(), "OBody") == 0;
                    if (!BodyShapeMorphKey(v.key) || (isObody && !a_look.obody)) {
                        continue;
                    }
                    obody = obody || isObody;
                    g_bodyMorph->ClearMorph(a_actor, v.name.c_str(), v.key.c_str());
                    a_held.morphs.push_back(std::move(v));
                }
                if (obody) {
                    for (const auto& v : *a_look.obody) {
                        if (v.is_object() && v.contains("name") && v["name"].is_string() && v.contains("value") && v["value"].is_number()) {
                            a_held.originals.push_back({ v["name"].get<std::string>(), "OBody", v["value"].get<float>() });
                            g_bodyMorph->SetMorph(a_actor, a_held.originals.back().name.c_str(), "OBody", a_held.originals.back().value);
                        }
                    }
                }
            }
            if (g_bodyMorph) {
                for (const auto& v : a_look.originals) {
                    a_held.originals.push_back(v);
                    g_bodyMorph->SetMorph(a_actor, v.name.c_str(), v.key.c_str(), v.value);
                }
            }
            if (g_transform) {
                for (const bool first : { false, true }) {
                    NodeKeyCollector collector(first, a_look.foreign);
                    g_transform->VisitNodes(a_actor, first, a_held.female, collector);
                    for (auto& [id, n] : collector.found) {
                        g_transform->RemoveNodeTransform(a_actor, first, a_held.female, n.node.c_str(), n.key.c_str());
                        a_held.nodes.push_back(std::move(n));
                    }
                }
            }
            if (g_override) {
                for (const auto& p : a_look.paints) {
                    OverrideValue value;
                    if (p.skin ? !g_override->GetSkinOverride(a_actor, a_held.female, p.first, p.slots, p.key, p.index, value) :
                                 !g_override->GetNodeOverride(a_actor, a_held.female, p.node.c_str(), p.key, p.index, value)) {
                        continue;
                    }
                    if (value.value.index() == 0) {
                        continue;  // a kind of value that could not be given back
                    }
                    if (p.skin) {
                        g_override->RemoveSkinOverride(a_actor, a_held.female, p.first, p.slots, p.key, p.index);
                    } else {
                        g_override->RemoveNodeOverride(a_actor, a_held.female, p.node.c_str(), p.key, p.index);
                    }
                    a_held.paints.emplace_back(p, std::move(value));
                }
            } else if (const auto& old = OldSkee::Get(); g_paintsV1 && old.paints) {
                for (const auto& p : a_look.paints) {
                    const RE::BSFixedString node(p.node);
                    if (p.type < 2 || p.type > 5 || !(p.skin ? old.hasSkin(nullptr, a_actor, a_held.female, p.first, p.slots, p.key, p.index) :
                                                               old.hasNode(nullptr, a_actor, a_held.female, node.c_str(), p.key, p.index))) {
                        continue;
                    }
                    if (p.skin) {
                        old.removeSkin(nullptr, a_actor, a_held.female, p.first, p.slots, p.key, p.index);
                    } else {
                        old.removeNode(nullptr, a_actor, a_held.female, node.c_str(), p.key, p.index);
                    }
                    a_held.oldPaints.push_back(p);
                }
            }
            if (!g_transform) {
                if (const auto& old = OldSkee::Get(); old.scales) {
                    for (const auto& look : a_look.scales) {
                        auto        n = look;  // only what is on the NPC now: that much goes back after the save
                        const char *node = n.node.c_str(), *key = n.key.c_str();
                        if (n.scale && old.hasScale(nullptr, a_actor, n.first, a_held.female, node, key)) {
                            n.scale = old.getScale(nullptr, a_actor, n.first, a_held.female, node, key);
                            old.removeScale(nullptr, a_actor, n.first, a_held.female, node, key);
                        } else {
                            n.scale.reset();
                        }
                        if (!old.moves || n.position.empty() || !old.hasPosition(nullptr, a_actor, n.first, a_held.female, node, key)) {
                            n.position.clear();
                        } else {
                            old.removePosition(nullptr, a_actor, n.first, a_held.female, node, key);
                        }
                        if (!old.moves || n.rotation.empty() || !old.hasRotation(nullptr, a_actor, n.first, a_held.female, node, key)) {
                            n.rotation.clear();
                        } else {
                            old.removeRotation(nullptr, a_actor, n.first, a_held.female, node, key);
                        }
                        if (n.scale || !n.position.empty() || !n.rotation.empty()) {
                            a_held.oldScales.push_back(std::move(n));
                        }
                    }
                }
            }
        }

        // A paint of the look file back into RaceMenu 0.4.16's data.
        void PutOldPaint(RE::Actor* a_actor, bool a_female, const LookBody::Paint& a_p)
        {
            const auto&             old = OldSkee::Get();
            const RE::BSFixedString node(a_p.node);
            const auto              put = [&](auto a_node, auto a_skin, auto a_value) {
                if (a_p.skin) {
                    a_skin(nullptr, a_actor, a_female, a_p.first, a_p.slots, a_p.key, a_p.index, a_value, true);
                } else {
                    a_node(nullptr, a_actor, a_female, node.c_str(), a_p.key, a_p.index, a_value, true);
                }
            };
            if (a_p.type == 2 && a_p.data.is_string()) {
                const RE::BSFixedString text(a_p.data.get<std::string>());
                put(old.addNodeString, old.addSkinString, text.c_str());
            } else if (a_p.type == 3 && a_p.data.is_number()) {
                put(old.addNodeInt, old.addSkinInt, static_cast<std::uint32_t>(a_p.data.get<std::int64_t>()));
            } else if (a_p.type == 4 && a_p.data.is_number()) {
                put(old.addNodeFloat, old.addSkinFloat, a_p.data.get<float>());
            } else if (a_p.type == 5 && a_p.data.is_boolean()) {
                put(old.addNodeBool, old.addSkinBool, a_p.data.get<bool>());
            }
        }

        // ... and back in.
        void PutBack(RE::Actor* a_actor, HeldBody& a_held)
        {
            if (g_bodyMorph) {
                for (const auto& v : a_held.originals) {
                    g_bodyMorph->ClearMorph(a_actor, v.name.c_str(), v.key.c_str());
                }
                for (const auto& v : a_held.morphs) {
                    g_bodyMorph->SetMorph(a_actor, v.name.c_str(), v.key.c_str(), v.value);
                }
            }
            for (auto& n : a_held.nodes) {
                const char *node = n.node.c_str(), *key = n.key.c_str();
                if (n.position) {
                    g_transform->AddNodeTransformPosition(a_actor, n.first, a_held.female, node, key, *n.position);
                }
                if (n.rotation) {
                    g_transform->AddNodeTransformRotation(a_actor, n.first, a_held.female, node, key, *n.rotation);
                }
                if (n.scale) {
                    g_transform->AddNodeTransformScale(a_actor, n.first, a_held.female, node, key, *n.scale);
                }
                if (n.mode) {
                    g_transform->AddNodeTransformScaleMode(a_actor, n.first, a_held.female, node, key, *n.mode);
                }
            }
            for (auto& [p, value] : a_held.paints) {
                if (p.skin) {
                    g_override->AddSkinOverride(a_actor, a_held.female, p.first, p.slots, p.key, p.index, value);
                } else {
                    g_override->AddNodeOverride(a_actor, a_held.female, p.node.c_str(), p.key, p.index, value);
                }
            }
            for (const auto& p : a_held.oldPaints) {
                PutOldPaint(a_actor, a_held.female, p);
            }
            for (const auto& n : a_held.oldScales) {
                if (n.scale) {
                    OldSkee::Get().addScale(nullptr, a_actor, n.first, a_held.female, n.node.c_str(), n.key.c_str(), *n.scale);
                }
                AddMove(a_actor, a_held.female, n, true);
            }
        }

        // An NPC whose look has no paints does not need RaceMenu's paint shapes: off its list, unless some mod painted on them.
        void DropUnusedOverlays(RE::Actor* a_actor, const LookBody& a_look)
        {
            const auto isPaint = [](const LookBody::Paint& a_p) { return a_p.node.find("Ovl") != std::string::npos; };
            if (!g_overlay || !g_override || std::ranges::any_of(a_look.paints, isPaint) || !g_overlay->HasOverlays(a_actor)) {
                return;
            }
            for (const bool female : { false, true }) {
                for (const char* part : { "Face", "Body", "Hands", "Feet" }) {
                    for (const char* kind : { "Ovl", "SOvl" }) {
                        for (int i = 0; i < 24; ++i) {
                            if (g_override->HasNodeOverride(a_actor, female, std::format("{} [{}{}]", part, kind, i).c_str(), 9, 0)) {  // 9: texture
                                return;
                            }
                        }
                    }
                }
            }
            g_overlay->EraseOverlays(a_actor, true);
        }
    }

    void NoteLookBody(RE::Actor* a_actor, const nlohmann::ordered_json& a_look, bool a_foreign, bool a_onlyInSave)
    {
        if (!a_actor || !a_look.is_object()) {
            return;
        }
        LookBody look;
        look.foreign = a_foreign;
        if (a_look.contains("srmnpcOBody") && a_look["srmnpcOBody"].is_array()) {
            look.obody = a_look["srmnpcOBody"];
        }
        for (const bool skin : { false, true }) {
            const char* list = skin ? "skinOverrides" : "overrides";
            if (!a_look.contains(list) || !a_look[list].is_array()) {
                continue;
            }
            for (const auto& entry : a_look[list]) {
                if (!entry.is_object() || !entry.contains("values") || !entry["values"].is_array()) {
                    continue;
                }
                LookBody::Paint paint;
                paint.skin = skin;
                if (skin) {
                    paint.first = entry.value("firstPerson", false);
                    paint.slots = entry.value("slotMask", 0u);
                } else {
                    paint.node = entry.value("node", std::string());
                }
                for (const auto& value : entry["values"]) {
                    if (value.is_object() && value.contains("key") && value["key"].is_number()) {
                        paint.key = value["key"].get<std::uint16_t>();
                        paint.index = static_cast<std::uint8_t>(value.contains("index") && value["index"].is_number() ? value["index"].get<int>() : -1);
                        paint.type = value.contains("type") && value["type"].is_number() ? value["type"].get<int>() : 0;
                        paint.data = value.contains("data") ? nlohmann::json(value["data"]) : nlohmann::json();
                        look.paints.push_back(paint);
                    }
                }
            }
        }
        look.hair = a_look.contains("srmnpcHairPos");
        if (!g_transform) {
            look.scales = ScalesOf(a_look);
        }
        if (!a_onlyInSave) {
            DropUnusedOverlays(a_actor, look);
        } else {
            look.obody.reset();  // its look is not on in this game yet: OBody's values can be its own
        }
        g_lookBodies[a_actor->GetFormID()] = std::move(look);
    }

    void NoteFollowerBody(RE::Actor* a_actor, const nlohmann::ordered_json& a_look, const nlohmann::ordered_json& a_original, bool a_foreign)
    {
        NoteLookBody(a_actor, a_look, a_foreign, true);
        const auto it = a_actor ? g_lookBodies.find(a_actor->GetFormID()) : g_lookBodies.end();
        if (it == g_lookBodies.end()) {
            return;
        }
        auto& look = it->second;
        look.obody = nlohmann::ordered_json::array();  // OBody's values are the edit's too; the original's come below
        if (a_original.is_object() && a_original.contains("bodyMorphs") && a_original["bodyMorphs"].is_array()) {
            for (const auto& entry : a_original["bodyMorphs"]) {
                if (!entry.is_object() || !entry.contains("name") || !entry["name"].is_string() || !entry.contains("keys") || !entry["keys"].is_array()) {
                    continue;
                }
                for (const auto& key : entry["keys"]) {
                    if (key.is_object() && key.contains("key") && key["key"].is_string() && key.contains("value") && key["value"].is_number() &&
                        BodyShapeMorphKey(key["key"].get<std::string>())) {
                        look.originals.push_back({ entry["name"].get<std::string>(), key["key"].get<std::string>(), key["value"].get<float>() });
                    }
                }
            }
        }
        // the face colours Lazy Followers NG puts on a taken-over NPC as a texture of its face part
        if (a_look.contains("headParts") && a_look["headParts"].is_array()) {
            for (std::int8_t i = 0; a_actor->GetActorBase()->headParts && i < a_actor->GetActorBase()->numHeadParts; ++i) {
                if (auto part = a_actor->GetActorBase()->headParts[i]; part && part->type == RE::BGSHeadPart::HeadPartType::kFace && !part->IsExtraPart()) {
                    LookBody::Paint tint;
                    tint.node = part->formEditorID.c_str();
                    tint.key = 9;
                    tint.index = 6;
                    look.paints.push_back(std::move(tint));
                }
            }
        }
    }

    void TakeOffBoneKeys(RE::Actor* a_actor)
    {
        if (auto base = a_actor ? a_actor->GetActorBase() : nullptr) {
            const auto [keys, nodes] = TakeOffTransforms(a_actor, base->IsFemale(), [](std::string_view a_key) { return a_key == kMuseKey; });
            if (keys > 0) {
                logger::info("RaceSwitch: {} - {} Mu Skeleton Editor key(s) of the old race taken off before its new one", a_actor->GetDisplayFullName(), keys);
            }
        }
    }

    std::vector<RE::FormID> NotedLookBodies()
    {
        std::vector<RE::FormID> out;
        for (const auto& [id, look] : g_lookBodies) {
            out.push_back(id);
        }
        return out;
    }

    void NoteHairPos(RE::FormID a_ref)
    {
        if (const auto it = g_lookBodies.find(a_ref); it != g_lookBodies.end()) {
            it->second.hair = true;
        }
    }

    void ForgetLookBody(RE::FormID a_ref) { g_lookBodies.erase(a_ref); }

    void BodiesBackNow(bool a_forget)
    {
        std::size_t lost = 0;
        for (auto& held : std::exchange(g_held, {})) {
            auto actor = RE::TESForm::LookupByID<RE::Actor>(held.ref);
            if (actor && actor->GetActorBase()) {
                PutBack(actor, held);
            } else {
                ++lost;
            }
        }
        if (lost > 0) {
            logger::info("RaceSwitch: after the save - {} NPC(s) gone meanwhile, their look goes on again at their next load", lost);
        }
        if (auto after = std::exchange(g_heldAfter, nullptr)) {
            after();
        }
        if (a_forget) {
            g_lookBodies.clear();
        }
    }

    void BodiesOutOfSave(std::function<void()> a_after)
    {
        BodiesBackNow(false);  // a save right after another one
        g_saveWritten = false;
        std::size_t morphs = 0, nodes = 0, paints = 0;
        for (const auto& [id, look] : g_lookBodies) {
            auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor || actor->IsDeleted() || !actor->GetActorBase()) {
                continue;
            }
            HeldBody held;
            TakeOut(actor, look, held);
            morphs += held.morphs.size();
            nodes += held.nodes.size();
            nodes += held.oldScales.size();
            paints += held.paints.size() + held.oldPaints.size();
            if (!held.originals.empty() || !held.morphs.empty() || !held.nodes.empty() || !held.paints.empty() || !held.oldPaints.empty() || !held.oldScales.empty()) {
                g_held.push_back(std::move(held));
            }
        }
        g_heldAfter = std::move(a_after);
        logger::info("RaceSwitch: kept out of this save - {} body slider value(s), {} body scale key(s), {} paint value(s) of {} NPC(s)", morphs,
            nodes, paints, g_held.size());
        // The game writes the save inside this very call, so on the main thread the next task comes after it. Written on
        // another thread: wait until RaceMenu's part is through (after ours, plugins go by name).
        static std::atomic<std::uint32_t> run{ 0 };
        const auto                        mine = ++run;
        SKSE::GetTaskInterface()->AddTask([mine, saver = std::this_thread::get_id()]() {
            if (mine != run) {
                return;
            }
            if (g_saveWritten && saver == std::this_thread::get_id()) {
                BodiesBackNow(false);
                logger::info("RaceSwitch: save written - the looks' bodies are back in RaceMenu's data");
                return;
            }
            std::thread([mine]() {
                for (int i = 0; i < 100 && !g_saveWritten; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                SKSE::GetTaskInterface()->AddTask([mine]() {
                    if (mine == run) {
                        BodiesBackNow(false);
                        logger::info("RaceSwitch: the looks' bodies are back in RaceMenu's data ({})",
                            g_saveWritten ? "the save was written on another thread" : "no save seen in 10 s");
                    }
                });
            }).detach();
        });
    }

    nlohmann::ordered_json OBodyMorphs(RE::Actor* a_actor)
    {
        auto out = nlohmann::ordered_json::array();
        if (!g_bodyMorph || !a_actor) {
            return out;
        }
        MorphCollector collector;
        g_bodyMorph->VisitMorphValues(a_actor, collector);
        for (const auto& v : collector.values) {
            if (_stricmp(v.key.c_str(), "OBody") == 0) {
                out.push_back({ { "name", v.name }, { "value", v.value } });
            }
        }
        return out;
    }

    std::size_t PutOBodyMorphs(RE::Actor* a_actor, const nlohmann::ordered_json& a_values)
    {
        if (!g_bodyMorph || !a_actor || !a_values.is_array() || a_values.empty()) {
            return 0;
        }
        std::size_t put = 0;
        for (const auto& v : a_values) {
            if (v.is_object() && v.contains("name") && v["name"].is_string() && v.contains("value") && v["value"].is_number()) {
                g_bodyMorph->SetMorph(a_actor, v["name"].get<std::string>().c_str(), "OBody", v["value"].get<float>());
                ++put;
            }
        }
        g_bodyMorph->ApplyBodyMorphs(a_actor, true);
        return put;
    }

    namespace
    {
        // Base NPC -> its own skin (WNAM), set aside for this game run while it is on another race.
        std::mutex                                        g_skinLock;
        std::unordered_map<RE::FormID, RE::TESObjectARMO*> g_skinKept;

        // The body skin / extra skin pieces a base NPC got from a loaded preset, and what is on its record for them.
        struct CarriedSkin
        {
            BodySkin           from;
            bool               on = false;
            RE::TESObjectARMO* under = nullptr;  // its record skin without them (null: the race's skin)
            RE::TESObjectARMO* worn = nullptr;   // its record skin with them
        };
        std::unordered_map<RE::FormID, CarriedSkin> g_carried;  // under g_skinLock

        // a_npc wears what a preset gave it: that skin itself, or the copy of it The New Gentleman made (all its pieces, a genital
        // piece added, put on the record in its place while the body is built). The caller holds g_skinLock.
        bool WearsCarried(RE::TESNPC* a_npc, const CarriedSkin& a_carried)
        {
            const auto now = a_npc->skin;
            if (!a_carried.on || now == a_carried.worn) {
                return a_carried.on;
            }
            if (!now || now == a_carried.under || !(static_cast<std::uint32_t>(now->GetSlotMask()) & (1u << 22))) {
                return false;
            }
            return !a_carried.worn || std::ranges::all_of(a_carried.worn->armorAddons, [&](const auto* a_piece) {
                return std::ranges::find(now->armorAddons, a_piece) != now->armorAddons.end();
            });
        }

        // Its record skin, never the one of a preset (the caller holds g_skinLock).
        RE::TESObjectARMO* RecordSkin(RE::TESNPC* a_npc)
        {
            const auto it = g_carried.find(a_npc->GetFormID());
            return it != g_carried.end() && WearsCarried(a_npc, it->second) ? it->second.under : a_npc->skin;
        }

        // The slots of a skin's pieces that show on a_race.
        std::uint32_t SlotsOn(RE::TESObjectARMO* a_skin, RE::TESRace* a_race)
        {
            std::uint32_t slots = 0;
            if (a_skin) {
                for (auto addon : a_skin->armorAddons) {
                    if (addon && addon->IsValidRace(a_race)) {
                        slots |= static_cast<std::uint32_t>(addon->GetSlotMask());
                    }
                }
            }
            return slots;
        }

        // a_skin with a_pieces added, for one NPC (the race's skin itself is shared by everyone of that race). A plain copy
        // with the same form ID: the game does not know it as a form of its own, so no save holds it and no game load
        // deletes it. Made once per skin + pieces, never freed (3D of an actor may still point at it).
        RE::TESObjectARMO* SkinCopy(RE::TESObjectARMO* a_skin, const std::vector<RE::TESObjectARMA*>& a_pieces)
        {
            std::vector<RE::TESObjectARMA*> addons(a_skin->armorAddons.begin(), a_skin->armorAddons.end());
            addons.insert(addons.end(), a_pieces.begin(), a_pieces.end());
            static std::map<std::pair<RE::TESObjectARMO*, std::vector<RE::TESObjectARMA*>>, RE::TESObjectARMO*> made;
            auto& copy = made[{ a_skin, addons }];
            if (!copy) {
                auto memory = ::operator new(sizeof(RE::TESObjectARMO));
                std::memcpy(memory, static_cast<const void*>(a_skin), sizeof(RE::TESObjectARMO));
                copy = static_cast<RE::TESObjectARMO*>(memory);
                ::new (static_cast<void*>(&copy->armorAddons)) RE::BSTArray<RE::TESObjectARMA*>();  // its own list
                for (auto addon : addons) {
                    copy->armorAddons.push_back(addon);
                }
                for (auto piece : a_pieces) {
                    copy->AddSlotToMask(piece->GetSlotMask());
                }
            }
            return copy;
        }

        // What it got from a preset off its record (the caller holds g_skinLock).
        void CarriedOff(RE::TESNPC* a_npc)
        {
            if (const auto it = g_carried.find(a_npc->GetFormID()); it != g_carried.end()) {
                if (WearsCarried(a_npc, it->second)) {
                    a_npc->skin = it->second.under;
                }
                it->second.on = false;
                it->second.under = it->second.worn = nullptr;
            }
        }

        // a_skin has a body piece (armor addon) for a_race.
        bool SkinFits(RE::TESObjectARMO* a_skin, RE::TESRace* a_race)
        {
            if (!a_skin || !a_race) {
                return false;
            }
            for (auto addon : a_skin->armorAddons) {
                if (addon && addon->IsValidRace(a_race)) {
                    return true;
                }
            }
            return false;
        }

        // What it got from a preset on (the caller holds g_skinLock): the preset's body skin on the race it was loaded on,
        // else the skin it has now; on top the extra pieces with a model for a_race whose slots that skin leaves free.
        void CarriedOn(RE::TESNPC* a_npc, RE::TESRace* a_race)
        {
            const auto it = g_carried.find(a_npc->GetFormID());
            if (it == g_carried.end() || !a_race) {
                return;
            }
            auto&      carried = it->second;
            const bool here = carried.from.race == a_race->GetFormID();
            auto       skin = a_npc->skin;  // null: the race's
            if (here && carried.from.raceSkin) {
                skin = nullptr;
            } else if (here && SkinFits(carried.from.skin, a_race)) {
                skin = carried.from.skin;
            }
            const auto shown = skin ? skin : a_race->skin;
            if (!shown) {
                return;
            }
            auto                            taken = SlotsOn(shown, a_race);
            std::vector<RE::TESObjectARMA*> fit;
            for (auto piece : carried.from.pieces) {
                const auto slots = static_cast<std::uint32_t>(piece->GetSlotMask());
                if (piece->IsValidRace(a_race) && !(slots & taken)) {
                    fit.push_back(piece);
                    taken |= slots;
                }
            }
            if (!fit.empty()) {
                skin = SkinCopy(shown, fit);
            }
            if (skin != a_npc->skin) {
                carried.under = a_npc->skin;
                carried.worn = skin;
                carried.on = true;
                a_npc->skin = skin;
            }
        }

        // Its plugin race (its own look, else its record race).
        RE::TESRace* PluginRace(RE::TESNPC* a_npc)
        {
            if (const auto own = a_npc ? RealMenu::OwnRaceSex(a_npc) : std::nullopt) {
                if (auto race = RE::TESForm::LookupByID<RE::TESRace>(own->first)) {
                    return race;
                }
            }
            return a_npc ? a_npc->race : nullptr;
        }

        std::string LowName(RE::TESRace* a_race)
        {
            std::string name = a_race && a_race->GetFullName() ? a_race->GetFullName() : "";
            std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return name;
        }

        // The sibling rule with its own skin given (the caller holds g_skinLock or passes the skin it read).
        bool SiblingWithSkin(RE::TESRace* a_plugin, RE::TESRace* a_race, RE::TESObjectARMO* a_skin)
        {
            if (!a_plugin || !a_race || a_race == a_plugin || !SkinFits(a_skin, a_race)) {
                return false;
            }
            const auto plugin = LowName(a_plugin);
            const auto race = LowName(a_race);
            // the same name too: vanilla vampire races share it ("Nord" for NordRace and NordRaceVampire)
            return !plugin.empty() && (race == plugin || (race.size() > plugin.size() + 1 && race.starts_with(plugin + " ")));
        }
    }

    bool IsSiblingRace(RE::TESNPC* a_npc, RE::TESRace* a_race)
    {
        if (!a_npc) {
            return false;
        }
        RE::TESObjectARMO* skin = nullptr;
        {
            std::lock_guard guard(g_skinLock);
            const auto      it = g_skinKept.find(a_npc->GetFormID());
            skin = it != g_skinKept.end() ? it->second : RecordSkin(a_npc);
        }
        return SiblingWithSkin(PluginRace(a_npc), a_race, skin);
    }

    namespace
    {
    // Its own skin off on a race it has no body for. 0.5.50 (user video 2026-12-10 09-54-43: Delphine's
    // Redguarddiaspora skin WNAM FE1A5E7A stayed on Breton DZ / Dark Elf DZ / Erin): its own skin is kept only on its plugin
    // race and a sibling race (IsSiblingRace); on any other race the race's own body.
    // The caller holds g_skinLock, a preset's skin is off (FitSkinToRace).
    bool FitOwnSkin(RE::Actor* a_actor, RE::TESNPC* base, RE::TESRace* race, RE::TESRace* plugin, std::string_view a_why)
    {
        const auto      kept = g_skinKept.find(base->GetFormID());
        auto            own = kept != g_skinKept.end() ? kept->second : base->skin;
        if (!own) {
            return false;
        }
        const bool fits = SkinFits(own, race);
        // A skin of a plugin whose looks are made for one NPC each (Redguarddiaspora): on "Breton DZ" that NPC gets the race's own
        // face, and the skin does not match it. Kept only on its own race and its vampires (the same name).
        const auto file = own->GetFile(0);
        const bool fitted = file && _stricmp(std::string(file->GetFilename()).c_str(), "RedguarddiasporaRefinedSeries.esp") == 0;
        const bool sibling = SiblingWithSkin(plugin, race, own) && (!fitted || LowName(plugin) == LowName(race));
        const bool want = fits && (race == plugin || sibling || !plugin);
        if (want && kept != g_skinKept.end() && !base->skin) {
            base->skin = own;
            logger::info("RaceSwitch: {} [{:08X}] - its own skin {:08X} put back ({} is {}; {})", a_actor->GetDisplayFullName(),
                a_actor->GetFormID(), own->GetFormID(), race->GetFormEditorID(), sibling ? "a sibling of its own race" : "its own race", a_why);
            g_skinKept.erase(kept);
            return true;
        }
        if (!want && base->skin) {
            logger::info("RaceSwitch: {} [{:08X}] - its own skin {:08X} set aside, {}'s own body is used ({}; {})", a_actor->GetDisplayFullName(),
                a_actor->GetFormID(), base->skin->GetFormID(), race->GetFormEditorID(),
                fits ? std::format("not its own race {} or a sibling of it", plugin ? plugin->GetFormEditorID() : "?") : std::string("no body piece for it"),
                a_why);
            g_skinKept[base->GetFormID()] = base->skin;
            base->skin = nullptr;
            return true;
        }
        return false;
    }
    }

    bool FitSkinToRace(RE::Actor* a_actor, std::string_view a_why)
    {
        auto base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
        auto race = a_actor ? a_actor->GetRace() : nullptr;
        if (!base || !race) {
            return false;
        }
        auto            plugin = PluginRace(base);
        std::lock_guard guard(g_skinLock);
        const auto      before = base->skin;
        CarriedOff(base);
        FitOwnSkin(a_actor, base, race, plugin, a_why);
        CarriedOn(base, race);
        return base->skin != before;
    }

    BodySkin ShownSkin(RE::Actor* a_actor)
    {
        BodySkin out;
        auto     base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
        auto     race = a_actor ? a_actor->GetRace() : nullptr;
        if (!base || !race) {
            return out;
        }
        // the body itself (head, hair, body, hands, forearms, feet, calves, genitals) is never an extra piece
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        constexpr auto kBody = static_cast<std::uint32_t>(Slot::kHead) | static_cast<std::uint32_t>(Slot::kHair) | static_cast<std::uint32_t>(Slot::kBody) |
                               static_cast<std::uint32_t>(Slot::kHands) | static_cast<std::uint32_t>(Slot::kForearms) |
                               static_cast<std::uint32_t>(Slot::kFeet) | static_cast<std::uint32_t>(Slot::kCalves) | (1u << 22);
        std::lock_guard guard(g_skinLock);
        const auto      it = g_carried.find(base->GetFormID());
        if (it != g_carried.end() && it->second.from.race == race->GetFormID() && (it->second.from.raceSkin || SkinFits(it->second.from.skin, race))) {
            out.skin = it->second.from.raceSkin ? nullptr : it->second.from.skin;  // from a preset itself
        } else {
            out.skin = RecordSkin(base);
        }
        out.raceSkin = !out.skin;
        if (!base->skin) {
            return out;  // the race's own skin: nothing extra
        }
        const auto taken = SlotsOn(race->skin, race) | kBody;
        const auto      sex = base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale;
        for (auto addon : base->skin->armorAddons) {
            const auto slots = addon ? static_cast<std::uint32_t>(addon->GetSlotMask()) : 0;
            const char* model = addon ? addon->bipedModels[sex].GetModel() : nullptr;
            if (slots && !(slots & taken) && addon->IsValidRace(race) && model && *model) {
                out.pieces.push_back(addon);
            }
        }
        return out;
    }

    BodySkin PresetSkin(RE::TESNPC* a_npc)
    {
        std::lock_guard guard(g_skinLock);
        const auto      it = a_npc ? g_carried.find(a_npc->GetFormID()) : g_carried.end();
        return it != g_carried.end() ? it->second.from : BodySkin{};
    }

    bool SetPresetSkin(RE::TESNPC* a_npc, RE::TESRace* a_race, const BodySkin& a_skin, std::string_view a_why)
    {
        if (!a_npc || !a_race) {
            return false;
        }
        std::lock_guard guard(g_skinLock);
        const auto      before = a_npc->skin;
        CarriedOff(a_npc);
        const bool had = g_carried.erase(a_npc->GetFormID()) > 0;
        if (!a_skin.Empty()) {
            auto& carried = g_carried[a_npc->GetFormID()];
            carried.from = a_skin;
            if (!carried.from.race) {
                carried.from.race = a_race->GetFormID();
            }
            CarriedOn(a_npc, a_race);
        }
        if (had || !a_skin.Empty()) {
            std::string pieces;
            for (auto piece : a_skin.pieces) {
                pieces += std::format(" {:08X}", piece->GetFormID());
            }
            const auto shown = a_npc->skin ? a_npc->skin : a_race->skin;
            logger::info("RaceSwitch: {} [{:08X}] - body skin of a preset: {}, extra pieces:{} -> skin {:08X} with {} addon(s) on {} ({}{})",
                a_npc->GetName() ? a_npc->GetName() : "?", a_npc->GetFormID(),
                a_skin.skin ? std::format("{:08X}", a_skin.skin->GetFormID()) : a_skin.raceSkin ? "the race's" : "none", pieces.empty() ? " none" : pieces,
                shown ? shown->GetFormID() : 0, shown ? shown->armorAddons.size() : 0, a_race->GetFormEditorID(), a_why,
                a_skin.skin && !SkinFits(a_skin.skin, a_race) ? "; the preset's skin has no body for this race: its own is kept" : "");
        }
        return a_npc->skin != before;
    }

    namespace
    {
        // Base NPCs with a height from a preset: the record height they had before, and the one they got.
        struct CarriedHeight
        {
            float own = 1.0f;
            float now = 1.0f;
        };
        std::mutex                                    g_heightLock;
        std::unordered_map<RE::FormID, CarriedHeight> g_heights;

        // Its 3D resized to its record's height: the game's SetScale with the scale the actor has already works out the size
        // from race height x NPC height again (nothing changes in the save). Papyrus busy (loading screen): every 2 s, 15 tries.
        void ResizeNow(RE::ActorHandle a_actor, int a_try = 0)
        {
            auto actor = a_actor.get();
            if (!actor || (Papyrus::GameReady() && Papyrus::CallMethod(actor.get(), "ObjectReference", "SetScale", {},
                                                       static_cast<float>(actor->GetReferenceRuntimeData().refScale) / 100.0f))) {
                return;
            }
            if (a_try >= 15) {
                logger::warn("RaceSwitch: {} - its size could not be updated (its next 3D load has the right one)", actor->GetDisplayFullName());
                return;
            }
            std::thread([a_actor, a_try]() {
                std::this_thread::sleep_for(std::chrono::seconds(2));
                SKSE::GetTaskInterface()->AddTask([a_actor, a_try]() { ResizeNow(a_actor, a_try + 1); });
            }).detach();
        }
    }

    std::optional<float> PresetHeight(RE::TESNPC* a_npc)
    {
        std::lock_guard guard(g_heightLock);
        const auto      it = a_npc ? g_heights.find(a_npc->GetFormID()) : g_heights.end();
        return it != g_heights.end() ? std::optional(it->second.now) : std::nullopt;
    }

    void SetPresetHeight(RE::Actor* a_actor, std::optional<float> a_height, std::string_view a_why)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        const float before = base->height;
        {
            std::lock_guard guard(g_heightLock);
            const auto      it = g_heights.find(base->GetFormID());
            if (a_height) {
                const float height = std::clamp(*a_height, 0.2f, 5.0f);
                g_heights[base->GetFormID()] = { it != g_heights.end() ? it->second.own : base->height, height };
                base->height = height;
            } else if (it != g_heights.end()) {
                base->height = it->second.own;
                g_heights.erase(it);
            }
        }
        if (std::fabs(base->height - before) < 0.0005f) {
            return;
        }
        logger::info("RaceSwitch: {} [{:08X}] - NPC height {:.3f} -> {:.3f}, size with its race {:.3f} ({})", a_actor->GetDisplayFullName(),
            a_actor->GetFormID(), before, base->height, a_actor->GetBaseHeight(), a_why);
        if (a_actor->Is3DLoaded()) {
            ResizeNow(a_actor->GetHandle());
        }
    }

    void ForgetHeights()
    {
        std::lock_guard guard(g_heightLock);
        for (const auto& [id, height] : g_heights) {
            if (auto npc = RE::TESForm::LookupByID<RE::TESNPC>(id)) {
                npc->height = height.own;
            }
        }
        g_heights.clear();
    }

    void ForgetPresetSkins()
    {
        std::lock_guard guard(g_skinLock);
        for (const auto& [id, carried] : g_carried) {
            if (auto npc = RE::TESForm::LookupByID<RE::TESNPC>(id); npc && WearsCarried(npc, carried)) {
                npc->skin = carried.under;
            }
        }
        g_carried.clear();
    }

    std::vector<std::pair<std::string, float>> KeyMorphs(RE::Actor* a_actor, const char* a_key)
    {
        std::vector<std::pair<std::string, float>> out;
        if (!g_bodyMorph || !a_actor || !a_key) {
            return out;
        }
        MorphCollector collector;
        g_bodyMorph->VisitMorphValues(a_actor, collector);
        for (auto& v : collector.values) {
            if (_stricmp(v.key.c_str(), a_key) == 0) {
                out.emplace_back(std::move(v.name), v.value);
            }
        }
        return out;
    }

    bool SetKeyMorphs(RE::Actor* a_actor, const char* a_key, const std::vector<std::pair<std::string, float>>& a_values)
    {
        if (!g_bodyMorph || !a_actor || !a_key) {
            return false;
        }
        for (const auto& [name, value] : KeyMorphs(a_actor, a_key)) {
            g_bodyMorph->ClearMorph(a_actor, name.c_str(), a_key);
        }
        for (const auto& [name, value] : a_values) {
            g_bodyMorph->SetMorph(a_actor, name.c_str(), a_key, value);
        }
        return true;  // no ApplyBodyMorphs: these keys move no mesh (a script's value store)
    }

    void TngRecheck(RE::Actor* a_actor, int a_ms, std::string_view a_why)
    {
        if (a_actor) {
            TngRecheckLater(a_actor->GetHandle(), a_ms, std::string(a_why));
        }
    }

    void DeleteLeftoverFiles()
    {
        const std::filesystem::path dir("Data/SKSE/Plugins/CharGen/Exported");
        std::error_code             ec;
        if (!std::filesystem::is_directory(dir, ec)) {
            return;
        }
        std::vector<std::filesystem::path> leftovers;
        for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
            if (!it->is_regular_file(ec)) {
                continue;
            }
            auto name = PathText(it->path().filename());
            std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (name.ends_with(".jslot") && (name.starts_with("srmnpc_switch_") || name.starts_with("srmnpc_undo_"))) {
                leftovers.push_back(it->path());
            }
        }
        std::size_t removed = 0;
        for (const auto& path : leftovers) {
            std::error_code rec;
            if (std::filesystem::remove(path, rec)) {
                ++removed;
            } else {
                logger::warn("RaceSwitch: leftover temporary look {} not deleted ({})", PathText(path.filename()), rec.message());
            }
        }
        if (!leftovers.empty()) {
            logger::info("RaceSwitch: game start - removed {} leftover temporary look file(s) (SRMNPC_Switch_ / SRMNPC_Undo_)", removed);
        }
    }

    void Install()
    {
        if (!Addr::Supported()) {  // was 1.6.1170 only
            logger::warn("RaceSwitch: this Skyrim version is not supported - race / sex looks are not kept");
            return;
        }
        const auto init = MH_Initialize();  // may be done already (RealMenu / Probe / Anims)
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
            logger::warn("RaceSwitch: MinHook not ready - race / sex looks are not kept");
            return;
        }
        const bool race = HookAt(kChangeRace, kChangeRaceBytes, reinterpret_cast<void*>(&ChangeRaceHook::Thunk),
            reinterpret_cast<void**>(&ChangeRaceHook::Original), "ChangeRace");
        const bool sex = HookAt(kChangeSex, kChangeSexBytes, reinterpret_cast<void*>(&ChangeSexHook::Thunk),
            reinterpret_cast<void**>(&ChangeSexHook::Original), "ChangeSex");
        FindBodyMorph();
        static MenuSink sink;
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        }
        logger::info("RaceSwitch: race / sex change hooks {} / {}", race ? "on" : "OFF", sex ? "on" : "OFF");
    }
}
