// RaceSwitch - 0.4.119: each race + sex keeps its own look while RaceMenu is open (user plan 2026-11-16, "only while
// the menu is open" 2026-11-18). Traced 2026-11-18 (re-notes "Race change"): the menu's Scaleform callbacks ChangeRace
// (952130) and ChangeSex (952380) change "the player" (in a RaceMenu NPC session: her, through RealMenu's redirects);
// the game then reloads the sliders, but RaceMenu's own data (head parts on a sex change, body morphs, scales,
// overlays, colours) carries over to the new race / sex (video 21-25-36: the male's beard on a female Imperial UBE).
// Before each change the actor's look is saved with skee's own save (one file per actor + race + sex); when the change
// lands on a race + sex saved earlier in this menu session, that file is loaded back through RaceMenu's own preset load
// (the Load button's steps - the way that kept makeup right in RaceMenu Race Change Fix 0.3.x). 0.4.121: a first
// visit gets the race's defaults (CleanFirstVisit: the look now minus the old race + sex's RaceMenu data).
// 0.4.123: the body sliders are taken off just before the change (skee's BodyMorph interface), so the new race's body
// is built with none, like at a new game start (SOFTBODY's Erin body got the UBE sliders: big chest).
// 0.4.124: Mu Skeleton Editor's MUSE node transforms are taken off before the change too (SOFTBODY's Softbody
// breast bones from the old skeleton doubled the bones Erin's skeleton has itself: huge chest), and a race + sex
// visited before in this menu session gets its saved look with the MUSE keys the actor has after the change.
// 0.4.125: diagnostic only - the player's tint line (`Skin: PLAYER RaceSwitch ...`) at each step of a switch (sex
// round trip changed Erin's makeup, a UBE return lost her colours; that log was lost).
// 0.4.126: after a look is put back, the menu's slider reload (0.5 s later) keeps the player's tints (RealMenu
// GuardPlayerReloads) - it reset them to race defaults (UBE return: makeup and skin colour gone).
// 0.4.130 (user 2026-11-19: keep looks after Done, in the save): on close each race + sex look of the session (not the
// one the actor has now) is kept in memory and in the SKSE co-save (KeepSessionLooks, OnGameSave / OnGameLoad); a later
// change to that race + sex in any menu session loads it like one saved in the same session.
// 0.4.131: kept looks as compact JSON, compressed in the co-save (record v2); Reset NPC / Reset Lazy Follower drop
// the actor's kept looks (ForgetActor).
// 0.4.132: a return keeps the saved look's own Mu Skeleton Editor keys (only the ones MuSE re-added replace theirs;
// 76 of 194 UBE keys were lost = wider hips / legs); an Erin Lazy Follower gets her LF Erin preset .ini 1.5 s after a
// switch to Erin in a session (MuErinRace interface, like Lazy Followers NG - its snap-back used to do it).
// 0.4.134: on close the session's NPCs get their race + sex marked as changed (MarkRaceForSave): a switch to the
// plugin's own race had dropped the save's race (Ciel loaded as Nord -> huge chest via Mu Skeleton Editor).
// 0.4.135: the put-back after a return also sets XPMSE's CME node positions from before the change (an Erin preset's
// CME L / R Hip +-1.5 stayed on UBE after skee dropped the keys: wider hips until a reload); co-save record v3.
// 0.4.149: ClearBody (Reset NPC): all body slider values + node transforms off an actor.
// 0.4.166 (user: no way to undo a wrong preset inside the menu): in an NPC session each race + sex's look when the
// session opened on it / first got to it is kept (_Start file); the "Reset race look" hotkey loads it back (ResetRaceLook).
// 0.4.167: Reset race look in the player's own RaceMenu too; "Leave and undo" hotkey (LeaveAndUndo): sex / race back to the
// menu's start (the panel's own ChangeSex / ChangeRace calls), its start look, then the game's ChangeName with the own
// name closes the menu; that close keeps no race / sex looks of the session.
// 0.4.168: Reset race look in an NPC session builds her tint list anew first (Makeup textures went one layer off).
// 0.4.171: every preset file this plugin wrote over (.srmnpc.bak next to it) is kept in the save and put back on load
// (SavePresetFiles / LoadPresetFiles) - an older save showed a follower with a look from later.
// Files: CharGen\Exported\SRMNPC_Switch_<ref>_<race>_<M|F>[_Clean|_Now|_Load].jslot, deleted when the menu closes.

#include "RaceSwitch.h"

#include "Addr.h"

#include "RealMenu.h"
#include "SkinTrace.h"

#include <MinHook.h>
#include <Windows.h>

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

        // 0.4.123: skee's plugin interfaces (SKSE64Plugins skee64\IPluginInterface.h, RaceMenu 0.4.20; same order, only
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

        // 0.4.124: skee's INiTransformInterface (IPluginInterface first), up to UpdateNodeTransforms (all of it).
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
        std::map<Key, Scales> g_scales;                // 0.4.122: per saved race + sex, read with its look

        using Positions = std::map<std::string, RE::NiPoint3>;  // 0.4.135: CME node name -> drawn local position
        std::map<Key, Positions> g_positions;                    // per saved race + sex, read with its look

        // 0.4.130: a race + sex look kept after the menu closed (user: in the save) - its look file's text + its scales
        // (+ 0.4.135 its CME node positions).
        struct Kept
        {
            std::string look;
            Scales      scales;
            Positions   positions;
        };
        std::map<Key, Kept> g_kept;  // under g_lock; written into / read from the SKSE co-save

        // 0.4.166 (user: no way to undo a wrong preset inside the menu): per race + sex, her look when this NPC session
        // opened on it / first got to it ("_Start" files) - the "Reset race look" hotkey loads it back. Under g_lock.
        std::set<Key>            g_startSaved;
        std::map<Key, Scales>    g_startScales;
        std::map<Key, Positions> g_startPositions;

        // 0.4.167 (user: a hotkey to leave the menu and undo everything): the race + sex the menu opened on (set with its
        // start look) and "this close is an undo" (the session's race / sex looks are not kept then).
        std::optional<Key> g_openKey;  // under g_lock
        std::atomic<bool>  g_undoing{ false };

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

        // 0.4.135: XPMSE's CME nodes ("CME ..." - offset nodes, not moved by animations) with their local position (first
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

        // Hex string -> bytes.
        std::vector<std::uint8_t> Hex(std::string_view a_hex)
        {
            std::vector<std::uint8_t> out;
            for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
                out.push_back(static_cast<std::uint8_t>(std::stoi(std::string(a_hex.substr(i, 2)), nullptr, 16)));
            }
            return out;
        }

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
                std::ifstream in(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / (a_name + ".jslot"));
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
            auto            scales = ScalesOf(a_actor);        // 0.4.122: its drawn skeleton too
            auto            positions = PositionsOf(a_actor);  // 0.4.135
            std::lock_guard lock(g_lock);
            g_saved.insert(a_key);
            g_files.insert(name);
            logger::info("RaceSwitch: {} look saved before the change ({}, {} node scales, {} CME positions, {})", KeyText(a_key), name,
                scales.size(), positions.size(), FileTints(name));
            g_scales[a_key] = std::move(scales);
            g_positions[a_key] = std::move(positions);
            return true;
        }

        // 0.4.123 (trace 2026-11-19, re-notes "Erin big chest"): before the change, her body sliders are taken off, so the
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

        // 0.4.124: before the change, the actor's MUSE transform keys (Mu Skeleton Editor, this sex, both skeletons) are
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
                return;
            }
            auto transform = static_cast<INiTransform*>(static_cast<ISkeeMap*>(msg.map)->QueryInterface("NiTransform"));
            const auto transformVersion = transform ? transform->GetVersion() : 0;
            if (transformVersion >= 3) {  // RaceMenu 0.4.20: 3 (VisitNodes / UpdateNodeTransforms)
                g_transform = transform;
                logger::info("RaceSwitch: skee NiTransform interface version {}", transformVersion);
            } else {
                logger::warn("RaceSwitch: skee's NiTransform interface {} (version {}) - Mu Skeleton Editor keys are not taken off before a race change",
                    transform ? "too old" : "missing", transformVersion);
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
            std::set<std::string> done;
            std::string           log;
            const int             changed = SetScales(root, a_want, done, log);
            // 0.4.135 (player hips wider after UBE -> Erin + Erin preset -> UBE): a preset's position keys (Erin: RMX_Leg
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
            logger::info("RaceSwitch: CharGen.LoadPreset({}) {}", path, ok ? "ok" : "FAILED");
            return ok;
        }

        std::size_t MuseFromNow(nlohmann::ordered_json& a_root, const nlohmann::ordered_json& a_now);

        // A switch look file's path.
        std::filesystem::path JslotPath(const std::string& a_name)
        {
            return std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / (a_name + ".jslot");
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
            if (!face || !face->faceDetailsTextureSets) {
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
                        set = data->LookupForm<RE::BGSTextureSet>(id, text.substr(0, bar));
                    }
                }
                const auto& sets = *face->faceDetailsTextureSets;
                if (set && std::find(sets.begin(), sets.end(), set) != sets.end()) {
                    return;  // one of her race's
                }
                root["actor"].erase("headTexture");
                std::ofstream out(JslotPath(a_name), std::ios::trunc);
                out << root.dump(3);
                logger::info("RaceSwitch: {} - its saved head texture {} is not one of {}'s face sets: taken out of the look (the race's stays)",
                    a_name, text, race->GetFormEditorID());
            } catch (const std::exception& e) {
                logger::warn("RaceSwitch: {} - head texture not checked ({})", a_name, e.what());
            }
        }

        // 0.4.124: the file to load for a race + sex saved earlier: its saved look with the MUSE keys of the actor NOW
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
                out << root.dump(3);
                out.close();
                {
                    std::lock_guard lock(g_lock);
                    g_files.insert(loadName);
                }
                std::size_t total = 0;  // 0.4.132: the saved ones are kept too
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
                DropWrongHeadTexture(actor.get(), file);  // 0.4.156
            }
            if (LoadThroughMenu(file)) {
                // 0.4.126: the menu's slider reload 0.5 s after this load reset the player's tints to race defaults
                // (UBE return 2026-11-19 11:32: 12 -> 2 visible, DDDDDD) - that reload keeps them now
                RealMenu::GuardPlayerReloads(2500);
                logger::info("RaceSwitch: {} look put back ({})", KeyText(a_key), FileTints(file));
                TraceTints("right after its look was loaded");
                TraceTintsLater("1.5 s after its look was loaded", 1500);
                TraceTintsLater("4 s after its look was loaded", 4000);
                // 0.4.122 (user: UBE "bones scale wise" different after a return): skee only rewrites nodes that still
                // have an override, a node whose override went (the other race's) keeps its old scale (skee source,
                // Race Change Fix 0.3.6 - Erin's spine 0.9 on UBE). Its drawn scales from before the change go back on
                // 1 s later, after RaceMenu's slider reload (Race Change Fix 0.3.7, tested: body right).
                Scales    want;
                Positions pos;  // 0.4.135
                {
                    std::lock_guard lock(g_lock);
                    if (auto it = g_scales.find(a_key); it != g_scales.end()) {
                        want = it->second;
                    }
                    if (auto it = g_positions.find(a_key); it != g_positions.end()) {
                        pos = it->second;
                    }
                }
                InOneSecond([a_key, a_ticket, want = std::move(want), pos = std::move(pos)]() {
                    ApplyScales(a_key, a_ticket, want, pos, "1 s after its look came back");
                });
            }
        }

        // A transform key RaceMenu's own sliders write (XPMSE RaceMenu plugin: RMX_Head / RMX_Spine / RMX_Leg ...,
        // RSMPlugin, RMXPlugin). Other mods' keys (MUSE = Mu Skeleton Editor, RMWHide, NodeDestination) are kept.
        bool RaceMenuTransformKey(std::string_view a_key)
        {
            return a_key.starts_with("RMX_") || a_key == "RSMPlugin" || a_key == "RMXPlugin";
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

        // Removes the keys a_drop matches from a jslot "transforms" / "bodyMorphs" list (each entry: {..., "keys": [...]})
        // and the entries left without keys. Returns the number of keys removed. a_scaleNodes (transforms): third person
        // nodes that lost a scale and keep no override at all.
        std::size_t DropKeys(nlohmann::ordered_json& a_list, const char* a_keyField, bool (*a_drop)(std::string_view),
            std::set<std::string>* a_scaleNodes = nullptr)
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

        // 0.4.124: a_root's MUSE transform keys replaced with a_now's (same node + skeleton: the key joins that entry).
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

        // UI thread, 0.3 s after a FIRST visit to a race + sex (0.4.121, user: the old look must not carry over): the
        // actor's look now is saved, everything that belongs to the old race + sex is taken out, and it is loaded back
        // through RaceMenu's own preset load. skee's load (ApplyPresetData) puts the race's default head parts on first,
        // then replaces face, colours, sculpt, paints, transforms and body morphs with the file's (skee source) - so a file
        // without them = the race's defaults; other mods' transforms / morph flags (taken from the look NOW, after the
        // change) stay. Kept: weight, hair colour.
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
            const auto            path = std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / (name + ".jslot");
            std::set<std::string> scaleNodes;  // 0.4.122: nodes whose RaceMenu scale is taken out
            try {
                std::ifstream in(path);
                auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                in.close();
                if (!root.is_object()) {
                    logger::warn("RaceSwitch: {} not readable - {} not cleaned", path.string(), KeyText(a_key));
                    return;
                }
                root["headParts"] = nlohmann::ordered_json::array();     // race defaults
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
                    morphs.erase("sculpt");
                    if (morphs.contains("default") && morphs["default"].is_object()) {
                        // the game's face sliders to 0 (a value past 1e30 is a "not set" marker - kept); presets (nose,
                        // eyes, mouth, brows) to the first, "none" (-1 as 4294967295) kept
                        for (auto& value : morphs["default"]["morphs"]) {
                            if (value.is_number() && std::abs(value.get<double>()) < 1e30) {
                                value = 0.0;
                            }
                        }
                        for (auto& value : morphs["default"]["presets"]) {
                            if (value.is_number() && value.get<double>() != 4294967295.0) {
                                value = 0;
                            }
                        }
                    }
                }
                const auto transforms = root.contains("transforms") ? DropKeys(root["transforms"], "name", RaceMenuTransformKey, &scaleNodes) : 0;
                const auto body = root.contains("bodyMorphs") ? DropKeys(root["bodyMorphs"], "key", BodyShapeMorphKey) : 0;
                std::ofstream out(path, std::ios::trunc);
                out << root.dump(3);
                out.close();
                logger::info("RaceSwitch: {} first visit - old look taken out ({} RaceMenu transform keys, {} body shape morphs)",
                    KeyText(a_key), transforms, body);
            } catch (const std::exception& e) {
                logger::warn("RaceSwitch: {} not cleaned - {}", KeyText(a_key), e.what());
                return;
            }
            if (!LoadThroughMenu(name)) {
                return;
            }
            TraceTints("right after the first visit's clean load");
            TraceTintsLater("1.5 s after the first visit's clean load", 1500);
            TraceTintsLater("4 s after the first visit's clean load", 4000);
            // 0.4.122: a node whose RaceMenu scale was taken out (and has no other override) keeps the old scale on the
            // drawn skeleton (skee rewrites only nodes with overrides) -> 1, the XPMSE bone default (Race Change Fix 0.3.8
            // assumption). Plus the diagnostic for Erin's big chest (SOFTBODY): nodes not at scale 1 after it.
            Scales want;
            for (const auto& node : scaleNodes) {
                want.emplace(node, 1.0f);
            }
            InOneSecond([a_key, a_ticket, want = std::move(want)]() {
                ApplyScales(a_key, a_ticket, want, {}, "1 s after the first visit (RaceMenu scales taken out -> 1)");
                LogOddScales(a_key, a_ticket, "1 s after the first visit");
            });
        }

        // 0.4.132: MuErinRace's interface (ERIN::ErinRaceInterface, asked like Lazy Followers NG does: SKSE message 'MUER'
        // to "MuErinRace", it writes the pointer). vtable [1] version, [3] LoadErinExtraPresetForActor(actor, path) ->
        // bool (path relative to Data/SKSE/Plugins), [5] re-verify the actor (Erin keeps its "is Erin" answer per actor).
        void*                   g_erin = nullptr;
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
                    if (a_savedLook) {
                        // 0.4.162: vtbl[7] LoadErinExtraPresetForActor(actor, path, mask), mask 2 = skin (SkinID) only
                        // (Lazy Followers NG lf-internals); no re-verify [5] - her eyes / extra tints stay the saved look's.
                        reinterpret_cast<void (*)(void*, RE::Actor*, const char*, std::uint32_t)>(vtbl[7])(g_erin, actor.get(), path.c_str(), 2);
                        logger::info("RaceSwitch: {} - her saved Erin look came back: only the Erin skin of {} loaded (eyes / tints kept)",
                            KeyText(a_key), preset);
                        return;
                    }
                    reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, actor.get());
                    const bool ok = reinterpret_cast<bool (*)(void*, RE::Actor*, const char*)>(vtbl[3])(g_erin, actor.get(), path.c_str());
                    logger::info("RaceSwitch: {} - her Lazy Followers Erin preset {} loaded: {} (false can still be loaded - see ErinRace.log)",
                        KeyText(a_key), preset, ok);
                });
            }).detach();
        }

        // 0.4.166: the start look's file name of a race + sex.
        std::string StartName(const Key& a_key)
        {
            return FileName(a_key) + "_Start";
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
            auto            scales = ScalesOf(a_actor);
            auto            positions = PositionsOf(a_actor);
            std::lock_guard lock(g_lock);
            g_startSaved.insert(a_key);
            g_files.insert(name);
            g_startScales[a_key] = std::move(scales);
            g_startPositions[a_key] = std::move(positions);
            logger::info("RaceSwitch: {} - her look kept for Reset race look ({}, {})", KeyText(a_key), a_when, FileTints(name));
        }

        // 0.4.166: a_ms later (UI thread) the look is kept as the start look of the race + sex the actor has then - if this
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
                        g_openKey = *now;  // 0.4.167: the menu's start race + sex (Leave and undo goes back to it)
                    }
                });
            }).detach();
        }

        // After a change (UI thread, the handler has run): her tint list follows (RaceMenu NPC session), and 0.3 s later
        // (after the game's slider reload; Race Change Fix restored at TESSwitchRaceCompleteEvent, ~0.3 s after the change
        // - a 1 s delay lost the makeup there) a race + sex saved earlier in this menu session gets its look back, a first
        // visit gets the race's defaults (0.4.121).
        void AfterChange(RE::Actor* a_actor, const Key& a_before, std::string_view a_what)
        {
            const auto now = KeyOf(a_actor);
            if (!now || *now == a_before) {
                return;
            }
            RealMenu::TintsFollowRace(a_what);
            int  ticket = 0;
            bool known = false;
            bool fromSave = false;
            {
                std::lock_guard lock(g_lock);
                known = g_saved.contains(*now);
                if (auto it = g_kept.find(*now); !known && it != g_kept.end()) {
                    // 0.4.130: a look kept from an earlier menu session (in the save) - written out as this session's file
                    const auto      name = FileName(*now);
                    std::ofstream   out(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / (name + ".jslot"),
                          std::ios::binary | std::ios::trunc);
                    out << it->second.look;
                    if (out) {
                        g_saved.insert(*now);
                        g_files.insert(name);
                        g_scales[*now] = it->second.scales;
                        g_positions[*now] = it->second.positions;
                        known = fromSave = true;
                    } else {
                        logger::warn("RaceSwitch: {} - kept look could not be written out, first visit instead", KeyText(*now));
                    }
                }
                g_pending = *now;
                ticket = ++g_ticket;
            }
            logger::info("RaceSwitch: {} -> {} ({}): {} in 0.3 s", KeyText(a_before), KeyText(*now), a_what,
                fromSave ? "its look kept from an earlier menu session (in the save) goes back on" :
                known    ? "its saved look goes back on" :
                           "first visit - the old look is taken out");
            std::thread([key = *now, ticket, known]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                SKSE::GetTaskInterface()->AddUITask([key, ticket, known]() {
                    // 0.4.125: marks where a hang is (2026-11-19 11:24 freeze on a sex change came before this step)
                    logger::info("RaceSwitch: {} - the 0.3 s step starts", KeyText(key));
                    if (known) {
                        Restore(key, ticket);
                    } else {
                        CleanFirstVisit(key, ticket);
                    }
                });
            }).detach();
            ErinPresetLater(*now, ticket, known);  // 0.4.132: an Erin LF follower's Erin preset (0.4.160: first visit only)
            // 0.4.166: once its look is on (0.3 s load, 1 s scales, Erin skin 1.5 s) it becomes this race's start look
            StartLookLater(*now, ticket, 2000, "first time on this race + sex in this session");
        }

        // Shared body of both hooks: save, body sliders (0.4.123) + MUSE keys (0.4.124) off - only with a saved look to
        // bring them back - run the game's handler, then restore if known.
        void AroundChange(void (*a_original)(void*), void* a_args, std::string_view a_what)
        {
            auto                    actor = Target();
            const auto              before = KeyOf(actor.get());
            std::vector<MorphValue> takenOff;
            std::vector<MuseNode>   museOff;
            RealMenu::GuardPlayerReloads(0);  // 0.4.126: a new change's reload must not keep the old race + sex's tints
            if (before) {
                TraceTints(std::format("before the {} ({})", a_what, KeyText(*before)));
            }
            if (actor && before && SaveCurrent(actor.get(), *before)) {
                takenOff = TakeOffBodySliders(actor.get(), *before);
                museOff = TakeOffMuse(actor.get(), *before);
            }
            a_original(a_args);
            TraceTints(std::format("right after the {} (game handler done)", a_what));
            if (actor && before) {
                const auto now = KeyOf(actor.get());
                if (!now || *now == *before) {
                    PutBackBodySliders(actor.get(), takenOff);
                    PutBackMuse(actor.get(), *before, museOff);
                }
                AfterChange(actor.get(), *before, a_what);
            }
        }

        // The menu's ChangeRace callback.
        struct ChangeRaceHook
        {
            static void Thunk(void* a_args) { AroundChange(Original, a_args, "race change"); }
            static inline void (*Original)(void*) = nullptr;
        };

        // The menu's ChangeSex callback.
        struct ChangeSexHook
        {
            static void Thunk(void* a_args) { AroundChange(Original, a_args, "sex change"); }
            static inline void (*Original)(void*) = nullptr;
        };

        // 0.4.133: a look kept past this game run gets no Erin runtime head part copies (ErinRace.esm|BFFxxx, new IDs
        // every run - Ciel's face was wrong after a load): each becomes the part it was made from (RealMenu::ErinRealPartOf);
        // one that can't be traced back is left out (skee's load then keeps the race's part for that slot).
        void RealPartsOnly(nlohmann::ordered_json& a_look, const Key& a_key)
        {
            auto handler = RE::TESDataHandler::GetSingleton();
            if (!handler || !a_look.contains("headParts") || !a_look["headParts"].is_array()) {
                return;
            }
            auto out = nlohmann::ordered_json::array();
            int  changed = 0, dropped = 0;
            for (auto entry : a_look["headParts"]) {
                if (!entry.is_object() || !entry.contains("formIdentifier") || !entry["formIdentifier"].is_string()) {
                    out.push_back(entry);
                    continue;
                }
                const auto ident = entry["formIdentifier"].get<std::string>();
                const auto bar = ident.rfind('|');
                auto       part = bar == std::string::npos ? nullptr :
                                                             handler->LookupForm<RE::BGSHeadPart>(
                                                                 static_cast<RE::FormID>(std::strtoul(ident.c_str() + bar + 1, nullptr, 16)), ident.substr(0, bar));
                auto       real = part ? RealMenu::ErinRealPartOf(part) : part;
                if (part && !real) {
                    ++dropped;
                    continue;
                }
                if (part && real != part) {
                    auto file = real->GetFile(0);
                    entry["formId"] = real->GetFormID();
                    entry["formIdentifier"] = std::format("{}|{:06X}", file ? file->GetFilename() : std::string_view(), real->GetLocalFormID());
                    ++changed;
                }
                out.push_back(entry);
            }
            a_look["headParts"] = out;
            if (changed || dropped) {
                logger::info("RaceSwitch: {} kept look - {} Erin runtime head part(s) saved as their original, {} left out", KeyText(a_key), changed,
                    dropped);
            }
        }

        // 0.4.130 (user: keep looks after Done, in the save): on close each race + sex look of this session is kept
        // (g_kept, the co-save) - except the race + sex the actor has now (that is her real look; a later change saves it
        // anew). Under g_lock.
        void KeepSessionLooks()
        {
            int kept = 0;
            for (const auto& key : g_saved) {
                auto actor = RE::TESForm::LookupByID<RE::Actor>(key.ref);
                if (const auto now = KeyOf(actor); now && *now == key) {
                    g_kept.erase(key);
                    continue;
                }
                std::ifstream in(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / (FileName(key) + ".jslot"), std::ios::binary);
                if (!in) {
                    continue;
                }
                Kept k{ std::string(std::istreambuf_iterator<char>(in), {}), {}, {} };
                // 0.4.131: kept as compact JSON (skee writes it indented: ~3x bigger)
                if (auto json = nlohmann::ordered_json::parse(k.look, nullptr, false); !json.is_discarded()) {
                    RealPartsOnly(json, key);  // 0.4.133
                    k.look = json.dump();
                }
                if (auto it = g_scales.find(key); it != g_scales.end()) {
                    k.scales = it->second;
                }
                if (auto it = g_positions.find(key); it != g_positions.end()) {
                    k.positions = it->second;  // 0.4.135
                }
                g_kept[key] = std::move(k);
                ++kept;
            }
            if (kept) {
                logger::info("RaceSwitch: menu closed - {} race / sex look(s) kept (in the save from the next save on; {} kept in all)", kept,
                    g_kept.size());
            }
        }

        // 0.4.134 (Ciel huge chest after a load, 2026-11-19): her NPC record's race + sex marked as changed, so the save
        // stores what she has now. A switch to her plugin's own race (Ciel: Nord) dropped the record's race change flag
        // and the switch back did not set it again: the save kept no race, every load built her 3D as Nord (Mu Skeleton
        // Editor's IsSkeleton = the human skeleton -> SOFTBODY's doubled breast bones) until Lazy Followers set Erin.
        void MarkRaceForSave(const std::set<RE::FormID>& a_refs)
        {
            for (const auto id : a_refs) {
                auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                auto npc = actor && !actor->IsPlayerRef() ? actor->GetActorBase() : nullptr;
                if (!npc) {
                    continue;
                }
                npc->AddChange(RE::TESNPC::ChangeFlags::kRace | RE::TESNPC::ChangeFlags::kGender);
                logger::info("RaceSwitch: menu closed - {} [{:08X}]: race {} + sex kept in the save", npc->GetName(), id,
                    npc->race ? npc->race->GetFormEditorID() : "none");
            }
        }

        // Forgets the menu session; on close its looks are kept (0.4.130) and its files deleted.
        void ResetSession(bool a_deleteFiles)
        {
            std::set<std::string> files;
            std::set<RE::FormID>   touched;  // 0.4.134: NPCs of this session (MarkRaceForSave)
            {
                std::lock_guard lock(g_lock);
                ++g_ticket;
                RealMenu::GuardPlayerReloads(0);
                if (!a_deleteFiles) {
                    g_undoing = false;  // a new menu: an undo that never closed the old one is over
                }
                if (a_deleteFiles && g_undoing.exchange(false)) {
                    // 0.4.167 Leave and undo: the session's race / sex looks are not kept (the kept ones from before stay)
                    logger::info("RaceSwitch: menu closed by Leave and undo - this session's race / sex looks not kept");
                } else if (a_deleteFiles) {
                    KeepSessionLooks();
                    for (const auto& key : g_saved) {
                        touched.insert(key.ref);
                    }
                }
                g_saved.clear();
                g_pending.reset();
                g_startSaved.clear();  // 0.4.166
                g_startScales.clear();
                g_startPositions.clear();
                g_openKey.reset();  // 0.4.167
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
                std::filesystem::remove(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / (name + ".jslot"), ec);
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
                        // 0.4.166: the look at the menu's start (after the open-time steps) for Reset race look (0.4.167: player too)
                        StartLookLater(std::nullopt, g_ticket.load(), 1500, "session start");
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // 0.4.130 co-save: one record per kept race + sex look.
        constexpr std::uint32_t kSaveId = 'SRMN';
        constexpr std::uint32_t kLookRecord = 'RSLK';
        constexpr std::uint32_t kLookVersion = 3;  // 0.4.135: + CME node positions (2 = 0.4.131 look text compressed,
                                                   // 1 = plain text; both still read)

        // 0.4.131: Windows' own compression (Cabinet.dll, Windows 8+; CommonLib builds for Windows 7 headers, so the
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
        constexpr std::uint32_t kMaxLookText = 64u << 20;  // 0.4.146: a look's text is ~100 KB; more = broken co-save record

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
        constexpr const char*   kBackupExt = ".srmnpc.bak";
        std::atomic<bool>       g_oldSave{ false };  // 0.4.172: the last load had no preset file list

        // The folders this plugin writes preset files into (relative to the game folder).
        constexpr const char* kPresetFolders[] = { "Data/SKSE/Plugins/CharGen/Exported", "Data/Textures/CharGen/Exported",
            "Data/SKSE/Plugins/ErinRace/Preset" };

        // Every edited preset file (path as "Data/..." with '/'): the files with a .srmnpc.bak, except the race note.
        std::vector<std::string> EditedPresetFiles()
        {
            std::vector<std::string> out;
            for (const auto folder : kPresetFolders) {
                std::error_code ec;
                for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
                    const auto name = entry.path().filename().string();
                    if (!entry.is_regular_file(ec) || !name.ends_with(kBackupExt) || name.ends_with(std::string(".race") + kBackupExt)) {
                        continue;
                    }
                    out.push_back(std::string(folder) + "/" + name.substr(0, name.size() - std::strlen(kBackupExt)));
                }
            }
            return out;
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

        // Game save: the edited preset files (0.4.171).
        void SavePresetFiles(SKSE::SerializationInterface* a_intfc)
        {
            const auto files = EditedPresetFiles();
            if (!a_intfc->OpenRecord(kFileListRecord, kFileVersion) || !WriteValue(a_intfc, static_cast<std::uint32_t>(files.size()))) {
                logger::warn("RaceSwitch: co-save record not opened - preset files not kept in this save");
                return;
            }
            std::size_t bytes = 0;
            for (const auto& path : files) {
                std::string data;
                if (!ReadFileBytes(path, data)) {
                    continue;
                }
                const auto         packed = Pack(data);
                const std::uint8_t isPacked = packed.empty() ? 0 : 1;
                const auto         size = static_cast<std::uint32_t>(data.size());
                bytes += isPacked ? packed.size() : data.size();
                if (!a_intfc->OpenRecord(kFileRecord, kFileVersion) || !WriteText(a_intfc, path) || !WriteValue(a_intfc, isPacked) ||
                    !WriteValue(a_intfc, size) || !WriteText(a_intfc, isPacked ? packed : data)) {
                    logger::warn("RaceSwitch: {} not fully written to the save", path);
                }
            }
            logger::info("RaceSwitch: {} edited preset file(s) kept in the save ({} KB)", files.size(), (bytes + 1023) / 1024);
        }

        // Game load, after the records were read: the save's preset files back on disk (0.4.171).
        void LoadPresetFiles(bool a_hasList, const std::map<std::string, std::string>& a_files)
        {
            g_oldSave = !a_hasList;  // 0.4.172: RealMenu::RescueOldSaveRaces after the load
            if (!a_hasList) {
                logger::info("RaceSwitch: this save has no preset file list (made before 0.4.171) - preset files left as they are");
                return;
            }
            int put = 0, originals = 0;
            for (const auto& [path, data] : a_files) {
                std::string now;
                const bool  have = ReadFileBytes(path, now);
                if (have && now == data) {
                    continue;
                }
                std::error_code ec;
                const auto      backup = path + kBackupExt;
                if (have && !std::filesystem::exists(backup, ec)) {
                    std::filesystem::copy_file(path, backup, ec);  // reset since that save: what is there now is the original
                }
                std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
                if (WriteFileBytes(path, data)) {
                    ++put;
                    logger::info("RaceSwitch: {} - put back as it was in this save", path);
                }
            }
            for (const auto& path : EditedPresetFiles()) {
                if (a_files.contains(path)) {
                    continue;
                }
                // edited after this save was made: the original back, the backup gone (like Reset Lazy Follower)
                std::error_code ec;
                const auto      backup = path + kBackupExt;
                std::filesystem::copy_file(backup, path, std::filesystem::copy_options::overwrite_existing, ec);
                if (!ec) {
                    std::filesystem::remove(backup, ec);
                    ++originals;
                    logger::info("RaceSwitch: {} - edited after this save was made: its original put back", path);
                }
            }
            if (put || originals) {
                logger::info("RaceSwitch: preset files as in this save - {} put back, {} back to their original", put, originals);
            }
        }

        // Game save: every kept look -> ref, race, sex, look file text, scales.
        void OnGameSave(SKSE::SerializationInterface* a_intfc)
        {
            SavePresetFiles(a_intfc);  // 0.4.171
            std::lock_guard lock(g_lock);
            std::size_t     written = 0;
            for (const auto& [key, kept] : g_kept) {
                if (!a_intfc->OpenRecord(kLookRecord, kLookVersion)) {
                    logger::warn("RaceSwitch: co-save record not opened - kept looks not saved");
                    return;
                }
                const std::uint8_t female = key.female ? 1 : 0;
                const auto         count = static_cast<std::uint32_t>(kept.scales.size());
                const auto         packed = Pack(kept.look);  // 0.4.131: v2 = packed flag + original length + text
                const std::uint8_t isPacked = packed.empty() ? 0 : 1;
                const auto         size = static_cast<std::uint32_t>(kept.look.size());
                written += packed.empty() ? kept.look.size() : packed.size();
                bool ok = WriteValue(a_intfc, key.ref) && WriteValue(a_intfc, key.race) && WriteValue(a_intfc, female) &&
                          WriteValue(a_intfc, isPacked) && WriteValue(a_intfc, size) && WriteText(a_intfc, isPacked ? packed : kept.look) &&
                          WriteValue(a_intfc, count);
                for (auto it = kept.scales.begin(); ok && it != kept.scales.end(); ++it) {
                    ok = WriteText(a_intfc, it->first) && WriteValue(a_intfc, it->second);
                }
                ok = ok && WriteValue(a_intfc, static_cast<std::uint32_t>(kept.positions.size()));  // v3
                for (auto it = kept.positions.begin(); ok && it != kept.positions.end(); ++it) {
                    ok = WriteText(a_intfc, it->first) && WriteValue(a_intfc, it->second.x) && WriteValue(a_intfc, it->second.y) &&
                         WriteValue(a_intfc, it->second.z);
                }
                if (!ok) {
                    logger::warn("RaceSwitch: {} - kept look not fully written to the co-save", KeyText(key));
                }
            }
            if (!g_kept.empty()) {
                logger::info("RaceSwitch: {} kept race / sex look(s) written to the save ({} KB)", g_kept.size(), (written + 1023) / 1024);
            }
        }

        // Game load: the save's kept looks (form IDs resolved for the load order now; a missing actor / race skipped).
        void OnGameLoad(SKSE::SerializationInterface* a_intfc)
        {
            std::lock_guard lock(g_lock);
            g_kept.clear();
            std::uint32_t type = 0, version = 0, length = 0;
            int           skipped = 0;
            bool                               hasFileList = false;  // 0.4.171
            std::map<std::string, std::string> files;
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                if (type == kFileListRecord && version == kFileVersion) {
                    hasFileList = true;
                    continue;
                }
                if (type == kFileRecord && version == kFileVersion) {
                    std::string   path, data;
                    std::uint8_t  isPacked = 0;
                    std::uint32_t size = 0;
                    bool ok = ReadText(a_intfc, path, length) && a_intfc->ReadRecordData(&isPacked, sizeof(isPacked)) == sizeof(isPacked) &&
                              a_intfc->ReadRecordData(&size, sizeof(size)) == sizeof(size) && size <= kMaxLookText && ReadText(a_intfc, data, length);
                    if (ok && isPacked) {
                        std::string raw;
                        ok = Unpack(data, size, raw);
                        data = std::move(raw);
                    }
                    if (ok && path.starts_with("Data/") && path.find("..") == std::string::npos) {
                        files[path] = std::move(data);
                    } else {
                        logger::warn("RaceSwitch: a preset file record of this save is broken - skipped");
                    }
                    continue;
                }
                if (type != kLookRecord || version < 1 || version > kLookVersion) {
                    continue;
                }
                Key           key;
                std::uint8_t  female = 0;
                std::uint8_t  isPacked = 0;
                std::uint32_t size = 0;
                Kept          kept;
                std::uint32_t count = 0;
                bool          ok = a_intfc->ReadRecordData(&key.ref, sizeof(key.ref)) == sizeof(key.ref) &&
                          a_intfc->ReadRecordData(&key.race, sizeof(key.race)) == sizeof(key.race) &&
                          a_intfc->ReadRecordData(&female, sizeof(female)) == sizeof(female);
                if (ok && version >= 2) {  // 0.4.131
                    ok = a_intfc->ReadRecordData(&isPacked, sizeof(isPacked)) == sizeof(isPacked) &&
                         a_intfc->ReadRecordData(&size, sizeof(size)) == sizeof(size);
                }
                ok = ok && ReadText(a_intfc, kept.look, length) && a_intfc->ReadRecordData(&count, sizeof(count)) == sizeof(count);
                if (ok && isPacked && size > kMaxLookText) {
                    ok = false;  // 0.4.146: broken record (unpacked size not believable)
                }
                if (ok && isPacked) {
                    std::string text;
                    ok = Unpack(kept.look, size, text);
                    kept.look = std::move(text);
                }
                for (std::uint32_t i = 0; ok && i < count; ++i) {
                    std::string name;
                    float       scale = 1.0f;
                    ok = ReadText(a_intfc, name, length) && a_intfc->ReadRecordData(&scale, sizeof(scale)) == sizeof(scale);
                    kept.scales.emplace(std::move(name), scale);
                }
                std::uint32_t posCount = 0;
                if (ok && version >= 3) {  // 0.4.135
                    ok = a_intfc->ReadRecordData(&posCount, sizeof(posCount)) == sizeof(posCount);
                }
                for (std::uint32_t i = 0; ok && i < posCount; ++i) {
                    std::string  name;
                    RE::NiPoint3 pos;
                    ok = ReadText(a_intfc, name, length) && a_intfc->ReadRecordData(&pos.x, sizeof(float)) == sizeof(float) &&
                         a_intfc->ReadRecordData(&pos.y, sizeof(float)) == sizeof(float) &&
                         a_intfc->ReadRecordData(&pos.z, sizeof(float)) == sizeof(float);
                    kept.positions.emplace(std::move(name), pos);
                }
                key.female = female != 0;
                if (!ok || !a_intfc->ResolveFormID(key.ref, key.ref) || !a_intfc->ResolveFormID(key.race, key.race) ||
                    !RE::TESForm::LookupByID<RE::TESRace>(key.race)) {
                    ++skipped;
                    continue;
                }
                g_kept[key] = std::move(kept);
            }
            logger::info("RaceSwitch: {} kept race / sex look(s) read from the save{}", g_kept.size(),
                skipped ? std::format(" ({} skipped: actor / race gone or record broken)", skipped) : "");
            LoadPresetFiles(hasFileList, files);  // 0.4.171: before Lazy Followers applies them
        }

        // New game / before a load: no kept looks.
        void OnGameRevert(SKSE::SerializationInterface*)
        {
            std::lock_guard lock(g_lock);
            g_kept.clear();
        }

        // MinHook on one handler entry, its first bytes checked first.
        bool HookAt(std::uintptr_t a_rva, const char* a_bytes, void* a_thunk, void** a_original, const char* a_name)
        {
            const auto addr = Addr::Game(a_rva);  // 0.4.169: any supported 1.6 build
            const auto bytes = Hex(a_bytes);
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

    void InstallSave()
    {
        auto intfc = SKSE::GetSerializationInterface();
        if (!intfc) {
            logger::warn("RaceSwitch: no SKSE co-save - race / sex looks are not kept after the menu closes");
            return;
        }
        intfc->SetUniqueID(kSaveId);
        intfc->SetSaveCallback(OnGameSave);
        intfc->SetLoadCallback(OnGameLoad);
        intfc->SetRevertCallback(OnGameRevert);
    }

    bool LoadedOldSave() { return g_oldSave.load(); }

    std::vector<RE::FormID> KeptRacesOf(RE::FormID a_ref)
    {
        std::vector<RE::FormID> out;
        std::lock_guard         lock(g_lock);
        for (const auto& [key, kept] : g_kept) {
            if (key.ref == a_ref) {
                out.push_back(key.race);
            }
        }
        return out;
    }

    void LoadErinSkinLater(RE::Actor* a_actor, const std::string& a_preset, std::string_view a_why)
    {
        if (!g_erin || !a_actor || a_preset.empty()) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        std::thread([handle, preset = a_preset, why = std::string(a_why)]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            SKSE::GetTaskInterface()->AddTask([handle, preset, why]() {
                auto actor = handle.get();
                auto race = actor ? actor->GetRace() : nullptr;
                if (!actor || !race || !IsErinRace(race->GetFormID()) || !actor->Is3DLoaded()) {
                    logger::info("RaceSwitch: {} - Erin skin of {} not loaded (no Erin race / no 3D)", why, preset);
                    return;
                }
                const auto path = "ErinRace\\Preset\\" + preset;
                auto       vtbl = *reinterpret_cast<void***>(g_erin);
                reinterpret_cast<void (*)(void*, RE::Actor*, const char*, std::uint32_t)>(vtbl[7])(g_erin, actor.get(), path.c_str(), 2);
                logger::info("RaceSwitch: {} - only the Erin skin of {} loaded", why, preset);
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
    }

    void ForgetActor(RE::FormID a_ref, std::string_view a_why)
    {
        std::size_t gone = 0;
        {
            std::lock_guard lock(g_lock);
            gone = std::erase_if(g_kept, [a_ref](const auto& a_item) { return a_item.first.ref == a_ref; });
        }
        if (gone) {
            logger::info("RaceSwitch: {} - {} kept race / sex look(s) of [{:08X}] dropped", a_why, gone, a_ref);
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
                RE::DebugNotification("ShowRaceMenu NPC: no start look for this race yet");
                return;
            }
            ticket = ++g_ticket;  // a pending put-back / clean step of this race is dropped
            g_pending.reset();
            want = g_startScales[*key];
            pos = g_startPositions[*key];
        }
        // what the wrong preset put on her body (sliders, RaceMenu / MuSE transforms) off first: the start look file
        // holds her own, the load puts them back
        if (g_bodyMorph) {
            g_bodyMorph->ClearMorphs(actor.get());
        }
        if (g_transform) {
            g_transform->RemoveAllReferenceTransforms(actor.get());
        }
        const auto name = StartName(*key);
        if (!actor->IsPlayerRef()) {
            DropWrongHeadTexture(actor.get(), name);
            // 0.4.168 (user video 12-52-32: red band over her eyes after Leave and undo): her list still had the picked
            // Makeup textures, so the file's textures (matched by the race's own) went one layer off on every reset
            RealMenu::TintsToRaceDefaults("Reset race look");
        }
        if (!LoadThroughMenu(name)) {
            return;
        }
        RealMenu::GuardPlayerReloads(2500);
        logger::info("RaceSwitch: Reset race look - {} back to her look at the start ({})", KeyText(*key), FileTints(name));
        InOneSecond([key = *key, ticket, want = std::move(want), pos = std::move(pos)]() {
            ApplyScales(key, ticket, want, pos, "1 s after Reset race look");
        });
        ErinPresetLater(*key, ticket, true);  // an Erin Lazy Follower: her Erin skin (only) again
    }

    namespace
    {
        // 0.4.167: calls a game callback of RaceMenu's panel the way its swf does (gfx.io.GameDelegate.call(name, params)),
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
            return delegate.Invoke("call", nullptr, args, 2);
        }

        // 0.4.167: the menu's race list index of a_race for its current sex (menu +0x198 sex, +0x140 BSTArray of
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

        // 0.4.167: a_ms later, a_step on the UI thread if RaceMenu is still open and nothing else changed the step.
        void UndoStepLater(int a_ms, int a_undo, std::function<void()> a_step);

        std::atomic<int> g_undoRun{ 0 };  // one Leave and undo at a time (a new press starts over)

        // Leave and undo, one step: sex back -> race back -> the start look -> close (the game's ChangeName with the
        // actor's own name = the end of Done without the name box). Each step waits for the one before.
        void UndoStep(int a_undo)
        {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            std::optional<Key> open;
            {
                std::lock_guard lock(g_lock);
                open = g_openKey;
            }
            if (!actor || !now || !open || now->ref != open->ref) {
                logger::warn("RaceSwitch: Leave and undo stopped - the menu's actor changed");
                return;
            }
            if (now->female != open->female) {
                logger::info("RaceSwitch: Leave and undo - sex back to {}", open->female ? "female" : "male");
                CallMenu("ChangeSex", { RE::GFxValue(open->female ? 1.0 : 0.0) });
                UndoStepLater(2500, a_undo, [a_undo]() { UndoStep(a_undo); });
                return;
            }
            if (now->race != open->race) {
                const int index = MenuRaceIndex(open->race);
                if (index < 0) {
                    logger::warn("RaceSwitch: Leave and undo stopped - {} not in the menu's race list", KeyText(*open));
                    RE::DebugNotification("ShowRaceMenu NPC: could not switch back to the first race");
                    return;
                }
                logger::info("RaceSwitch: Leave and undo - race back to {} (list index {})", KeyText(*open), index);
                CallMenu("ChangeRace", { RE::GFxValue(static_cast<double>(index)), RE::GFxValue(-1.0) });
                UndoStepLater(2500, a_undo, [a_undo]() { UndoStep(a_undo); });
                return;
            }
            // same race + sex as at the start: its start look, then close
            ResetRaceLook();
            UndoStepLater(2000, a_undo, [a_undo]() {
                auto        actor = Target();
                auto        base = actor ? actor->GetActorBase() : nullptr;
                const char* own = base ? base->GetFullName() : nullptr;
                const std::string name = own && own[0] ? own : (actor ? actor->GetDisplayFullName() : "");
                if (name.empty()) {
                    logger::warn("RaceSwitch: Leave and undo - no name to close the menu with");
                    return;
                }
                g_undoing = true;
                if (!CallMenu("ChangeName", { RE::GFxValue(name.c_str()) })) {
                    g_undoing = false;
                    return;
                }
                logger::info("RaceSwitch: Leave and undo - look back to the start, menu closed (name '{}' kept)", name);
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

    void LeaveAndUndo()
    {
        auto ui = RE::UI::GetSingleton();
        if (!ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return;
        }
        bool ready = false;
        {
            std::lock_guard lock(g_lock);
            ready = g_openKey && g_startSaved.contains(*g_openKey);
        }
        if (!ready) {
            logger::info("RaceSwitch: Leave and undo - no start look yet (wait 2 s after opening)");
            RE::DebugNotification("ShowRaceMenu NPC: nothing to undo yet");
            return;
        }
        const int undo = ++g_undoRun;
        logger::info("RaceSwitch: Leave and undo started");
        UndoStep(undo);
    }

    std::size_t ClearBody(RE::Actor* a_actor)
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
        if (g_transform) {
            g_transform->RemoveAllReferenceTransforms(a_actor);
            g_transform->UpdateNodeAllTransforms(a_actor);
        }
        logger::info("RaceSwitch: {} [{:08X}] - {} body slider value(s) and {} node transforms taken off", a_actor->GetDisplayFullName(),
            a_actor->GetFormID(), g_bodyMorph ? std::to_string(values) : std::string("no (skee interface missing)"),
            g_transform ? "all" : "no (skee interface missing)");
        return values;
    }

    void Install()
    {
        if (!Addr::Supported()) {  // 0.4.169: was 1.6.1170 only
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
