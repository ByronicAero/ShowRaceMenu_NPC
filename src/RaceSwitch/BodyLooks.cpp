// BodyLooks - body sliders, bone sizes, body paints and OBody's values that belong to a look: put on, taken off, and kept out of the
// save. Also bone values a mesh brings itself.

#include "Internal.h"

namespace RaceSwitch
{
    namespace
    {
        void RemoveOldTransform(RE::Actor* a_actor, bool a_firstPerson, bool a_female, const std::string& a_node, const std::string& a_key);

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
    }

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

    // skee's key for what a mesh brings itself.
    constexpr const char* kMeshKey = "internal";

    std::set<std::string> MeshBoneValues(RE::Actor* a_actor, bool a_first, bool a_female)
    {
        KeyCollector collector([](std::string_view a_key) { return a_key == kMeshKey; });
        if (g_transform) {
            g_transform->VisitNodes(a_actor, a_first, a_female, collector);
        } else {
            collector.found = OldTransformKeys(a_actor, a_first, a_female, [](std::string_view a_key) { return a_key == kMeshKey; });
        }
        std::set<std::string> out;
        for (const auto& [node, key] : collector.found) {
            out.insert(node);
        }
        return out;
    }

    void TakeOffMeshBones(RE::Actor* a_actor, bool a_first, bool a_female, const std::set<std::string>& a_bones, bool a_draw)
    {
        const auto root = a_draw ? a_actor->Get3D(a_first) : nullptr;
        for (const auto& bone : a_bones) {
            if (g_transform) {
                g_transform->RemoveNodeTransform(a_actor, a_first, a_female, bone.c_str(), kMeshKey);
            } else {
                RemoveOldTransform(a_actor, a_first, a_female, bone, kMeshKey);
            }
            const auto node = root ? root->GetObjectByName(bone) : nullptr;
            if (!node) {
                continue;
            }
            const auto before = node->local;
            if (g_transform) {  // a key that moves nothing: without any key skee does not draw the bone
                constexpr const char*  kNothing = "SRMNPCRedraw";
                INiTransform::Position none{ 0.0f, 0.0f, 0.0f };
                g_transform->AddNodeTransformPosition(a_actor, a_first, a_female, bone.c_str(), kNothing, none);
                g_transform->UpdateNodeTransforms(a_actor, a_first, a_female, bone.c_str());
                g_transform->RemoveNodeTransform(a_actor, a_first, a_female, bone.c_str(), kNothing);
            } else {
                UpdateOldNode(a_actor, a_first, a_female, bone);
            }
            if (util::IsPosedBone(bone)) {
                node->local.translate = before.translate;
                node->local.rotate = before.rotate;
            }
        }
        if (root) {
            RE::NiUpdateData data;
            root->Update(data);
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
    }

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

    namespace
    {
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

    namespace
    {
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
                        for (int i = 0; i < 127; ++i) {  // RaceMenu's most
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

    std::vector<std::string> LookPaints(RE::FormID a_ref)
    {
        std::vector<std::string> out;
        if (const auto it = g_lookBodies.find(a_ref); it != g_lookBodies.end()) {
            for (const auto& p : it->second.paints) {
                if (!p.skin && p.key == 9 && p.index == 0 && p.node.find("[Ovl") != std::string::npos && !p.node.starts_with("Face") &&  // 9: texture
                    std::ranges::find(out, p.node) == out.end()) {
                    out.push_back(p.node);
                }
            }
        }
        return out;
    }

    bool LooksHeldForSave() { return !g_held.empty(); }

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
}
