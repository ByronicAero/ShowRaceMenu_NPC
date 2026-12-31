// RaceSwitch - 0.4.119: each race + sex keeps its own look while RaceMenu is open (user plan 2026-11-16, "only while
// the menu is open" 2026-11-18). Traced 2026-11-18 (re-notes "Race change"): the menu's Scaleform callbacks ChangeRace
// (952130) and ChangeSex (952380) change "the player" (in a RaceMenu NPC session: her, through RealMenu's redirects);
// the game then reloads the sliders, but RaceMenu's own data (head parts on a sex change, body morphs, scales,
// overlays, colours) carries over to the new race / sex (video 21-25-36: the male's beard on a female Imperial UBE).
// Before each change the actor's look is saved with skee's own save (one file per actor + race + sex); when the change
// lands on a race + sex saved earlier in this menu session, that file is loaded back through RaceMenu's own preset load
// (the Load button's steps - the way that kept makeup right in RaceMenu Race Change Fix 0.3.x). 0.4.121: a first
// visit gets the race's defaults (CleanFirstVisit: the look now minus the old race + sex's RaceMenu data).

#include "RaceSwitch/Internal.h"

namespace RaceSwitch
{
    namespace
    {
        constexpr std::uintptr_t kChangeRace = 0x952130;  // RaceSexMenu "ChangeRace" callback (FxDelegateArgs&)
        constexpr const char*    kChangeRaceBytes = "488bc455488d68a1";
        constexpr std::uintptr_t kChangeSex = 0x952380;  // RaceSexMenu "ChangeSex" callback (FxDelegateArgs&)
        constexpr const char*    kChangeSexBytes = "40574883ec5048c7";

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
    }

    IBodyMorph* g_bodyMorph = nullptr;  // null: skee not found / other version - body sliders not taken off
    INiTransform* g_transform = nullptr;  // null: skee not found / other version - MUSE keys not taken off
    IOverride* g_override = nullptr;  // null = skee not found / other version - paints not cleared on a race change
    IOverlay*  g_overlay = nullptr;
    bool       g_paintsV1 = false;  // Overlay / Override version 1 (RaceMenu 0.4.16, UBE SE): Skee.cpp's functions

    namespace
    {
        void       ClearPaintsForSwitch(const Key& a_key);  // 0.4.232, below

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
    }

    std::mutex            g_lock;
    std::set<Key>         g_saved;    // race + sex looks saved in this menu session
    std::optional<Key>    g_pending;  // a restore queued for this race + sex
    std::set<std::string> g_files;    // files written in this menu session
    std::atomic<int>      g_ticket{ 0 };

    namespace
    {
        std::map<Key, Scales> g_scales;                // per saved race + sex, read with its look
        std::map<Key, Positions> g_positions;                    // per saved race + sex, read with its look
    }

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

    namespace
    {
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
    }

    // The actor's drawn node scales now (third person).
    Scales ScalesOf(RE::Actor* a_actor)
    {
        Scales out;
        ReadScales(a_actor ? a_actor->Get3D(false) : nullptr, out);
        return out;
    }

    namespace
    {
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
    }

    // The actor's drawn CME node positions now (third person).
    Positions PositionsOf(RE::Actor* a_actor)
    {
        Positions out;
        ReadPositions(a_actor ? a_actor->Get3D(false) : nullptr, out);
        return out;
    }

    namespace
    {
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

        // Per race + sex, the
        // drawn scales / CME positions its 1 s put-back (ApplyScales) still has to set. A switch inside that second skipped
        // it and saved the leftovers as that race's look; SaveCurrent now saves these values instead. Under g_lock.
        std::map<Key, std::pair<Scales, Positions>> g_scalesPending;
        // A preset was loaded while they were still to come (SettleScales): the late steps of that look leave the preset alone. Under g_lock.
        std::set<Key> g_settled;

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
    }

    // The put-back of a_key's drawn scales / positions is planned (InOneSecond -> ApplyScales).
    void PendScales(const Key& a_key, const Scales& a_want, const Positions& a_pos)
    {
        std::lock_guard lock(g_lock);
        g_scalesPending[a_key] = { a_want, a_pos };
        g_settled.erase(a_key);
    }

    // The actor the menu edits: the RaceMenu NPC session's NPC, else the player.
    RE::NiPointer<RE::Actor> Target()
    {
        if (RealMenu::Active()) {
            return RealMenu::SessionActor();
        }
        return RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
    }

    namespace
    {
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

    namespace
    {
        // File name (no folder / extension) for one race + sex look.
        std::string FileName(const Key& a_key)
        {
            return std::format("SRMNPC_Switch_{:08X}_{:08X}_{}", a_key.ref, a_key.race, a_key.female ? "F" : "M");
        }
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

    namespace
    {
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
            if (g_settled.contains(a_key)) {
                logger::info("RaceSwitch: {} {}: left out, a preset was loaded since", KeyText(a_key), a_what);
                return;
            }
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

    namespace
    {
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
    }

    // Main / UI thread, right before a preset the user picked goes on: the sizes of the look below it that are still to come go on now.
    // A second later they would undo the preset's own (a preset with a big head, the head back at its old size).
    void SettleScales(RE::Actor* a_actor, const Key& a_key)
    {
        std::pair<Scales, Positions> want;
        {
            std::lock_guard lock(g_lock);
            const auto      it = g_scalesPending.find(a_key);
            if (it == g_scalesPending.end()) {
                return;
            }
            want = std::move(it->second);
            g_scalesPending.erase(it);
            g_settled.insert(a_key);
        }
        DrawScales(a_actor, want.first, want.second);
        logger::info("RaceSwitch: {} - a preset comes: the {} size(s) of the look below it put on now, not after it", KeyText(a_key), want.first.size());
    }

    // A preset was loaded before the late steps of a_key's look ran.
    bool Settled(const Key& a_key)
    {
        std::lock_guard lock(g_lock);
        return g_settled.contains(a_key);
    }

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

    namespace
    {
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

    namespace
    {
        std::size_t MuseFromNow(nlohmann::ordered_json& a_root, const nlohmann::ordered_json& a_now);
    }

    // A switch look file's path.
    std::filesystem::path JslotPath(const std::string& a_name)
    {
        return std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot");
    }

    namespace
    {
        // A switch look file read as JSON (null: missing / not readable).
        nlohmann::ordered_json ReadJslot(const std::string& a_name)
        {
            std::ifstream in(JslotPath(a_name));
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            return root.is_object() ? root : nlohmann::ordered_json();
        }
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

    namespace
    {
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
                    if (!Settled(a_key)) {
                        HairBackIfCurrent(a_key, a_ticket, hair, "its look came back");
                    }
                });
            }
        }
    }

    // A transform key of RaceMenu's own sliders, XPMSE's plugins for it included (RMF* females, SoS* genitals, RMB beasts + ErinRace's
    // ears, RMW weapons, RMC camera). Other mods' keys (MUSE = Mu Skeleton Editor, RMWHide, NodeDestination) are kept.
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

    namespace
    {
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
                if (!Settled(a_key)) {
                    HairBackIfCurrent(a_key, a_ticket, hair,
                        ownLook ? "first visit back on its plugin race + sex: its plugin hair colour" :
                                  "first visit keeps the hair colour from before the change");
                }
                ApplyTngIfCurrent(a_key, a_ticket, TngLook{}, "first visit: TNG's defaults");
                LogOddScales(a_key, a_ticket, "1 s after the first visit");
                LogFaceParts(Target().get(), std::format("{} 1 s after the first visit", KeyText(a_key)));
            });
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

        // SaveStartLook's work: only RaceMenu's own save (and an NPC's session colours) is made here. What goes into the file after it is done on
        // another thread: reading and writing half a megabyte several times stopped the game for up to 0.2 s, and the body jumped after it.
        void WriteStartLook(RE::Actor* a_actor, const Key& a_key, const std::string& a_name, std::string_view a_when)
        {
            const bool player = a_actor->IsPlayerRef();
            const auto before = std::chrono::steady_clock::now();
            if (!RealMenu::SaveSwitchPreset(a_actor, a_name, false)) {
                return;
            }
            const auto took = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - before).count();
            logger::info("RaceSwitch: RaceMenu's own save of the start look took {:.1f} ms, the rest is done in the background", took);
            {
                std::lock_guard lock(g_lock);
                g_files.insert(a_name);
            }
            std::thread([key = a_key, name = a_name, when = std::string(a_when), opened = RealMenu::OwnMenuOpenedAt(), base = a_actor->GetActorBase(),
                            tng = TngIntoLook(a_actor), hair = HairOf(a_actor), scales = ScalesOf(a_actor), positions = PositionsOf(a_actor),
                            head = player ? RealMenu::HeadNow{} : RealMenu::HeadOf(a_actor), erin = player ? PlayerErinText() : std::string()]() mutable {
                const auto path = std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(name + ".jslot");
                bool       ok = false;
                try {
                    std::ifstream in(path);
                    auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
                    in.close();
                    if (root.is_object()) {
                        tng(root);
                        if (hair) {
                            root[kHairField] = hair->rgb;
                            root[kHairNoneField] = hair->none;
                        }
                        RealMenu::ColoursIntoLook(root, base);
                        std::ofstream out(path, std::ios::trunc);
                        out << root.dump();
                        ok = out.good();
                    }
                } catch (const std::exception& e) {
                    logger::warn("RaceSwitch: start look {} not finished - {}", name, e.what());
                }
                const auto tints = FileTints(name);
                SKSE::GetTaskInterface()->AddUITask([=, scales = std::move(scales), positions = std::move(positions), head = std::move(head), erin = std::move(erin)]() mutable {
                    const auto ui = RE::UI::GetSingleton();
                    if (!ok || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME) || opened != RealMenu::OwnMenuOpenedAt()) {
                        std::error_code ec;  // RaceMenu closed meanwhile, its other files are gone too
                        std::filesystem::remove(path, ec);
                        return;
                    }
                    std::lock_guard lock(g_lock);
                    g_startErin[key] = std::move(erin);
                    g_startHeads[key] = std::move(head);
                    g_startSaved.insert(key);
                    g_startScales[key] = std::move(scales);
                    g_startPositions[key] = std::move(positions);
                    logger::info("RaceSwitch: {} - its look kept for Reset race look ({}, {})", KeyText(key), when, tints);
                });
                LogFaceShape(key, name);
            }).detach();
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
            WriteStartLook(a_actor, a_key, name, a_when);
        }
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

    namespace
    {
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
            if (a_actor->IsPlayerRef() && !known) {
                RealMenu::ClearBorrowedFace(a_actor, a_what);
            }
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

    namespace
    {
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
                MeshBones::Watch(actor.get());  // the old body's feet can leave their bent legs behind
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
                RealMenu::TakeBackPickerSliders();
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
                RealMenu::TakeBackPickerSliders();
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
                g_settled.clear();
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
            if (!Settled(key)) {
                HairBackIfCurrent(key, ticket, hair, "Reset race look");
            }
        });
        ErinPresetLater(*key, ticket, true);  // an Erin Lazy Follower: her Erin skin (only) again
        StartErinLater(*key, ticket);
    }

    namespace
    {
        // The clean load alone does not take these off the shown body: its RaceMenu transform keys and body shape morphs are taken off first, each node drawn again from skee (RemoveNodeTransform + UpdateNodeTransforms, what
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
