// FittedParts - which head parts the menu lists for this NPC, and NPCs whose parts are fitted to one face.

#include "Internal.h"

namespace RealMenu
{
    void OpenEarParts(RE::Actor* a_npc, const std::vector<RE::BGSHeadPart*>& a_parts);

    // 0.4.204 (user 2026-11-27: race A -> B -> A gave Tuthul a hair gap - his head rebuilt at runtime with Expressive
    // Facegen Morphs' head race morphs, the vanilla hairline not; his baked FaceGen head fits): the original head is
    // shown again whenever his head is back to his plugin's.

    // The kept own look of a_npc (a leveled actor's made-up base: its face NPC's). Null if none.
    const OwnLook* OwnLookOf(RE::TESNPC* a_npc)
    {
        auto it = a_npc ? g_ownLooks.find(a_npc->GetFormID()) : g_ownLooks.end();
        if (auto face = it == g_ownLooks.end() ? TemplateOf(a_npc) : nullptr; face) {  // also a detached one
            it = g_ownLooks.find(face->GetFormID());
        }
        return it == g_ownLooks.end() ? nullptr : &it->second;
    }

    // a_race is an NPC mod's own race and one of its NPCs of that sex has a_part in its plugin: made for that race, though such mods
    // leave the race out of the part's list of races (Gore's head, brows and lashes).
    bool WornOnRace(RE::BGSHeadPart* a_part, RE::TESRace* a_race, bool a_female)
    {
        return a_part && RaceList::Custom(a_race) && std::ranges::any_of(g_ownLooks, [&](const auto& a_l) {
            const auto& look = a_l.second;
            return look.race == a_race && look.female == a_female && std::ranges::find(look.parts, a_part) != look.parts.end();
        });
    }

    // The head parts a_npc has in its plugin (null: none kept).
    const std::vector<RE::BGSHeadPart*>* OwnPartsOf(RE::TESNPC* a_npc)
    {
        const auto own = OwnLookOf(a_npc);
        return own ? &own->parts : nullptr;
    }

    std::unordered_set<RE::BGSHeadPart*>                 g_lashEyes;     // COtR's women's eyes: they bring no lashes. Set at kDataLoaded
    std::vector<std::pair<RE::BGSHeadPart*, std::string>> g_sessionMeshes;  // fitted eyes / lashes with this NPC's mesh for the session, the mesh before

    // a_npc is a woman with a fitted face now.
    bool FittedFaceOn(RE::TESNPC* a_npc)
    {
        for (std::int8_t i = 0; a_npc && a_npc->IsFemale() && a_npc->headParts && i < a_npc->numHeadParts; ++i) {
            if (auto part = a_npc->headParts[i]; part && part->type == RE::BGSHeadPart::HeadPartType::kFace && FittedPart(part)) {
                return true;
            }
        }
        return false;
    }

    // The fitted lashes as an extra part of a_eyes (one of g_lashEyes), on or off. Returns whether they were on. Under g_hairBuildLock.
    bool LendLashes(RE::BGSHeadPart* a_eyes, bool a_on)
    {
        auto&      extras = a_eyes->extraParts;
        const auto it = std::find(extras.begin(), extras.end(), g_fittedLashes);
        const bool was = it != extras.end();
        if (a_on && !was) {
            extras.push_back(g_fittedLashes);
        } else if (!a_on && was) {
            extras.erase(it);
        }
        return was;
    }

    // a_base's parts are a_parts now. The old array is left alone: other threads may be reading it.
    void SetRecordParts(RE::TESNPC* a_base, const std::vector<RE::BGSHeadPart*>& a_parts)
    {
        auto parts = RE::calloc<RE::BGSHeadPart*>(a_parts.size());
        std::ranges::copy(a_parts, parts);
        const auto count = static_cast<std::int8_t>(a_parts.size());
        if (count < a_base->numHeadParts) {
            a_base->numHeadParts = count;  // never more than the array has
        }
        a_base->headParts = parts;
        a_base->numHeadParts = count;
    }

    // Right before a_base's head is built (any thread): with COtR's eyes on a fitted face the lashes are on the record - the game builds
    // the parts listed there and no extra parts of theirs. On another race's head they come off, it has its own.
    void LashesForBuild(RE::TESNPC* a_base)
    {
        if (!g_fittedLashes || !a_base || !a_base->headParts || a_base->numHeadParts <= 0) {
            return;
        }
        const auto                    eyes = EyesOf(a_base);
        std::vector<RE::BGSHeadPart*> parts(a_base->headParts, a_base->headParts + a_base->numHeadParts);
        const bool                    has = std::ranges::find(parts, g_fittedLashes) != parts.end();
        const bool                    fitted = FittedFaceOn(a_base);
        if (fitted && (!eyes || !g_lashEyes.contains(eyes))) {
            return;  // its own eyes bring them, other eyes may have lashes of their own
        }
        const bool want = fitted;
        if (has == want || (want && parts.size() >= 127)) {
            return;
        }
        if (want) {
            parts.push_back(g_fittedLashes);
        } else {
            std::erase(parts, g_fittedLashes);
        }
        SetRecordParts(a_base, parts);
    }

    // Right before a_base's head is built (any thread): a fitted head's own mouth is on the record. The race's default mouth can have the
    // same name (the orc one); skee's look load keeps only the last of the two, and the race's sat in a face it is not made for.
    void MouthForBuild(RE::TESNPC* a_base)
    {
        const auto race = a_base && a_base->headParts && a_base->numHeadParts > 0 && FittedFaceOn(a_base) ? a_base->race : nullptr;
        const auto face = race ? race->faceRelatedData[a_base->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
        if (!face || !face->headParts) {
            return;
        }
        std::vector<RE::BGSHeadPart*> wanted;  // a preset's before its own
        for (const auto& mesh : PresetMeshes(a_base)) {
            wanted.push_back(mesh.first);
        }
        if (const auto own = OwnPartsOf(a_base)) {
            wanted.insert(wanted.end(), own->begin(), own->end());
        }
        std::vector<RE::BGSHeadPart*> parts(a_base->headParts, a_base->headParts + a_base->numHeadParts);
        for (auto part : wanted) {
            if (!part || !FittedPart(part) || part->type != RE::BGSHeadPart::HeadPartType::kMisc || part->IsExtraPart() || part == g_fittedLashes ||
                (part->validRaces && !part->validRaces->HasForm(race))) {
                continue;
            }
            const auto same = [part](auto* a_p) { return a_p && a_p->type == part->type && a_p->formEditorID == part->formEditorID; };
            if (std::none_of(face->headParts->begin(), face->headParts->end(), same) ||
                std::ranges::any_of(parts, [&](auto* a_p) { return same(a_p) && FittedPart(a_p); })) {
                continue;
            }
            if (const auto it = std::ranges::find_if(parts, same); it != parts.end()) {
                *it = part;
            } else if (parts.size() < 127) {
                parts.push_back(part);
            } else {
                continue;
            }
            SetRecordParts(a_base, parts);
            logger::info("RealMenu: {} [{:08X}] - its own {} [{:08X}] was gone, it is on again", a_base->GetName() ? a_base->GetName() : "?", a_base->GetFormID(),
                part->GetFormEditorID(), part->GetFormID());
        }
    }

    // Main thread: a_part (own fitted eyes) as a_npc's baked head has them, moved along with what the user's face sliders changed since.
    // The lashes show that change: they are always in their place. nullopt = no such mesh, or the lashes are not on the face yet.
    std::optional<FodShape> OwnEyeTarget(RE::Actor* a_npc, RE::BGSHeadPart* a_part)
    {
        auto        base = a_npc ? a_npc->GetActorBase() : nullptr;
        bool        wait = false;
        std::string eyeMesh, lashMesh;
        for (const auto& [part, mesh] : HairSwapsFor(base, wait)) {
            if (part == a_part) {
                eyeMesh = mesh;
            } else if (part == g_fittedLashes) {
                lashMesh = mesh;
            }
        }
        auto out = eyeMesh.empty() ? std::nullopt : MeshShape(eyeMesh);
        if (!out || a_npc->IsPlayerRef()) {
            return out;
        }
        const auto own = OwnLookOf(base);
        const auto now = base->faceData;
        bool       same = own && own->hasFace && now;
        for (std::size_t i = 0; same && i < 18; ++i) {  // the 19th is not used
            same = std::abs(own->face.morphs[i] - now->morphs[i]) < 0.001f;
        }
        for (std::size_t i = 0; same && i < std::size(now->parts); ++i) {
            same = own->face.parts[i] == now->parts[i];
        }
        if (same) {
            return out;
        }
        const auto lashes = lashMesh.empty() ? std::nullopt : MeshShape(lashMesh);
        const auto shapes = FodShapes(a_npc);
        const auto shown = lashes && g_fittedLashes->GetFormEditorID() ? shapes.find(g_fittedLashes->GetFormEditorID()) : shapes.end();
        if (shown == shapes.end() || !shown->second.hasBind || shown->second.verts.size() != lashes->verts.size()) {
            return std::nullopt;
        }
        std::vector<EyeMatch::Point> points, moves;
        for (std::size_t v = 0; v < lashes->verts.size(); ++v) {
            const auto at = lashes->bind * lashes->verts[v];
            const auto move = shown->second.bind * shown->second.verts[v] - at;
            if (move.Length() > 3.0f) {
                return std::nullopt;  // not the same mesh
            }
            points.push_back({ at.x, at.y, at.z });
            moves.push_back({ move.x, move.y, move.z });
        }
        const auto  fields = EyeMatch::Fit(points, moves);
        const auto  back = out->bind.rotate.Transpose();
        const float scale = out->bind.scale != 0.0f ? out->bind.scale : 1.0f;
        for (auto& vert : out->verts) {
            const auto p = out->bind * vert;
            const auto m = fields[p.x < 0.0f ? 0 : 1].At({ p.x, p.y, p.z });
            vert += (back * RE::NiPoint3{ m[0], m[1], m[2] }) / scale;
        }
        return out;
    }

    // Main thread: every one of COtR's eyes brings the fitted lashes while the session NPC has a fitted face - the menu's eye change
    // takes the old eyes' extra parts off and puts the new ones' on.
    void LendLashesToAll(bool a_on)
    {
        if (!g_fittedLashes) {
            return;
        }
        std::lock_guard lock(g_hairBuildLock);
        for (auto eyes : g_lashEyes) {
            LendLashes(eyes, a_on);
        }
    }

    // The fitted lashes of the session NPC (in the player's own RaceMenu: the player with such a preset) as they were shown last. Main thread
    struct KeptLashes
    {
        RE::FormID                     base = 0;
        FodShape                       shape;
        RE::NiPointer<RE::NiExtraData> held;             // so that new lashes can't get the old block's address
        bool                           picking = false;  // a slider of the menu changes a head part right now (not a preset load)
        bool                           waiting = false;  // other eyes were picked, the new lashes are not in their place yet
    };
    KeptLashes g_lashes;

    // Main thread, before a head part of a_actor (the session NPC / the player) changes on the face.
    void KeepLashes(RE::Actor* a_actor)
    {
        const auto  base = a_actor && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
        const char* id = g_fittedLashes ? g_fittedLashes->GetFormEditorID() : nullptr;
        g_lashes.picking = true;
        if (!base || !id || !FittedFaceOn(base) || (g_lashes.waiting && g_lashes.base == base->GetFormID())) {
            return;
        }
        auto       shapes = FodShapes(a_actor);
        const auto it = shapes.find(id);
        if (it == shapes.end()) {
            return;
        }
        g_lashes.base = base->GetFormID();
        g_lashes.held.reset(static_cast<RE::NiExtraData*>(const_cast<void*>(it->second.fod)));
        g_lashes.shape = std::move(it->second);
    }

    // Main thread, after other eyes were picked on a runtime head (a_tries frames until they are on the face). The lashes come anew with
    // the eyes: their mesh is the baked shape, the game moves it by the face sliders once more, and RaceMenu puts the look's sculpt, which
    // takes that back, on in head builds only. They go where they were.
    void LashesOnSwap(int a_tries)
    {
        const auto  actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        const auto  base = actor && actor->Is3DLoaded() ? actor->GetActorBase() : nullptr;
        const char* id = g_fittedLashes ? g_fittedLashes->GetFormEditorID() : nullptr;
        if (!base || !id || !g_lashes.held || g_lashes.base != base->GetFormID() || !FittedFaceOn(base)) {
            g_lashes.waiting = false;
            return;
        }
        const auto shapes = FodShapes(actor.get());
        const auto to = shapes.find(id);
        if (to == shapes.end() || to->second.fod == g_lashes.shape.fod) {
            g_lashes.waiting = a_tries > 0;
            if (g_lashes.waiting) {
                ShapeLater(16, [a_tries]() { LashesOnSwap(a_tries - 1); });
            }
            return;
        }
        g_lashes.waiting = false;
        if (to->second.verts.size() != g_lashes.shape.verts.size()) {
            return;
        }
        float      largest = 0.0f;
        bool       bound = false;
        const auto part = ShapeDelta(g_lashes.shape, to->second, {}, static_cast<int>(g_fittedLashes->type.underlying()), largest, bound);
        if (part.deltas.empty() || largest > 5.0f) {  // more = not the same placement
            return;
        }
        const auto verts = *reinterpret_cast<RE::NiPoint3**>(static_cast<std::byte*>(const_cast<void*>(to->second.fod)) + 0x18);
        for (const auto& [index, move] : part.deltas) {
            verts[index] += move;
        }
        if (actor->IsPlayerRef()) {
            PlayerShapeIsOn(static_cast<RE::NiExtraData*>(const_cast<void*>(to->second.fod)));
        }
        FaceNodeUpdate(actor->GetFaceNode());
        static std::set<RE::FormID> logged;
        if (logged.insert(base->GetFormID()).second) {
            logger::info("RealMenu: {} - its lashes stay in their place with the picked eyes (moved up to {:.2f} units, logged once)", actor->GetDisplayFullName(),
                largest);
        }
    }

    // Main thread, the eyes of the session NPC / the player change on the record now. False = not by the menu's slider: a preset brings
    // lashes of its own.
    bool LashesWait()
    {
        g_lashes.waiting = g_lashes.picking && g_lashes.held;
        return g_lashes.waiting;
    }

    // Main thread: the menu's head part change is through.
    void LashesPicked()
    {
        g_lashes.picking = false;
    }

    // Main thread: the mesh a_part has in its plugin, also while the open menu uses an NPC's own one.
    std::string PluginMesh(RE::BGSHeadPart* a_part)
    {
        const auto it = std::ranges::find_if(g_sessionMeshes, [&](const auto& a_m) { return a_m.first == a_part; });
        return it != g_sessionMeshes.end() ? it->second : a_part->GetModel() ? a_part->GetModel() : "";
    }

    // Main thread, session start: the fitted eyes and lashes are loaded with this NPC's own mesh, as its head builds do. Its own hair
    // too: its plugin names a stand-in mesh, so the hair picked again in the menu (or brought back by RaceMenu Undo) was in strips.
    void OwnEyeMeshes(RE::TESNPC* a_base)
    {
        bool            wait = false;
        const auto      swaps = HairSwapsFor(a_base, wait);
        std::lock_guard lock(g_hairBuildLock);
        for (const auto& [part, model] : swaps) {
            using T = RE::BGSHeadPart::HeadPartType;
            const bool hair = part->type == T::kHair || (part->type == T::kMisc && part->IsExtraPart() && !FittedPart(part));
            if (hair || (FittedPart(part) && (part == g_fittedLashes || part->type == T::kEyes))) {
                if (std::ranges::none_of(g_sessionMeshes, [&](const auto& a_m) { return a_m.first == part; })) {  // called again: the first is the plugin's
                    g_sessionMeshes.emplace_back(part, part->GetModel() ? part->GetModel() : "");
                }
                part->SetModel(LoadableMesh(model).c_str());
            }
        }
    }

    // Main thread, kDataLoaded: the fitted lashes and the eyes they can go with.
    void FindFittedLashes()
    {
        using T = RE::BGSHeadPart::HeadPartType;
        using M = RE::BGSHeadPart::MorphIndices;
        const auto& all = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>();
        for (auto part : all) {
            if (part && part->type == T::kEyes && part->flags.all(RE::BGSHeadPart::Flag::kFemale) && FittedPart(part) && !part->extraParts.empty()) {
                g_fittedLashes = part->extraParts[0];
                break;
            }
        }
        for (auto part : all) {
            const char* tri = g_fittedLashes && part ? part->morphs[M::kChargenMorph].GetModel() : nullptr;
            if (tri && part->type == T::kEyes && part->flags.all(RE::BGSHeadPart::Flag::kFemale) && !part->IsExtraPart() && !FittedPart(part) &&
                _stricmp(tri, "!COR\\Eyes\\EyesFemaleChargen.tri") == 0) {
                g_lashEyes.insert(part);
            }
        }
        if (g_fittedLashes) {
            logger::info("RealMenu: fitted heads keep their lashes {} with {} COtR eyes", g_fittedLashes->GetFormEditorID(), g_lashEyes.size());
        }
    }

    // a replacer's own head parts are often not playable (its head,
    // eyes, hair: DATA flag 'playable' off), so RaceMenu's lists don't hold them and a slider moved away can't go
    // back. For the session its parts (now + its plugin look) are made playable (in memory) and pass the menu's race
    // check (PartValidRace); End takes the flag off again. Extra parts (hairlines) come with their main part.
    int g_fittedEyes = 0, g_fittedBrows = 0;  // COtR eyes / eyebrows listed for the session's fitted head (OpenOwnParts)

    // The session NPC (or the player, with an NPC's preset) has a fitted head now and there are eyes / eyebrows made for it: only those (and its own) are listed. Others don't
    // fit it, and sliders made for other heads move them away from the face.
    bool FittedListOnly(RE::BGSHeadPart::HeadPartType a_type)
    {
        using T = RE::BGSHeadPart::HeadPartType;
        const int  listed = a_type == T::kEyes ? g_fittedEyes : a_type == T::kEyebrows ? g_fittedBrows : 0;
        const auto npc = listed <= 0 ? RE::NiPointer<RE::Actor>() : g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        const auto base = npc ? npc->GetActorBase() : nullptr;
        for (std::int8_t i = 0; base && base->headParts && i < base->numHeadParts; ++i) {
            if (auto part = base->headParts[i]; part && part->type == RE::BGSHeadPart::HeadPartType::kFace && FittedPart(part)) {
                return true;
            }
        }
        return false;
    }

    // a_part is one of COtR's women's eyes (kEyes) or eyebrows (kEyebrows).
    bool IsCotrPart(RE::BGSHeadPart* a_part, RE::BGSHeadPart::HeadPartType a_type)
    {
        const char* tri = a_part && a_part->type == a_type && a_part->flags.all(RE::BGSHeadPart::Flag::kFemale) && !a_part->IsExtraPart() ?
                              a_part->morphs[RE::BGSHeadPart::MorphIndices::kChargenMorph].GetModel() :
                              nullptr;
        return tri && _stricmp(tri, a_type == RE::BGSHeadPart::HeadPartType::kEyes ? "!COR\\Eyes\\EyesFemaleChargen.tri" : "!COR\\Brows\\FemaleHeadBrowsCharGen.tri") == 0;
    }

    // COtR's eyes and eyebrows are listed until the menu closes.
    void ListCotrParts()
    {
        using T = RE::BGSHeadPart::HeadPartType;
        g_fittedEyes = g_fittedBrows = 0;
        for (auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
            const bool eyes = IsCotrPart(part, T::kEyes);
            if ((eyes || IsCotrPart(part, T::kEyebrows)) && part->flags.all(RE::BGSHeadPart::Flag::kPlayable)) {
                g_ownSessionParts.insert(part);
                ++(eyes ? g_fittedEyes : g_fittedBrows);
            }
        }
    }

    // The same if a_base wears a fitted head now.
    void ListFittedParts(RE::TESNPC* a_base)
    {
        if (FittedFaceOn(a_base)) {
            ListCotrParts();
            logger::info("RealMenu: {} COtR eye(s) and {} eyebrow(s) that fit the head listed", g_fittedEyes, g_fittedBrows);
        }
    }

    // a_part goes on a_base's fitted head whatever its race list says.
    bool ForFittedHead(RE::TESNPC* a_base, RE::BGSHeadPart* a_part)
    {
        using T = RE::BGSHeadPart::HeadPartType;
        return (IsCotrPart(a_part, T::kEyes) || IsCotrPart(a_part, T::kEyebrows)) && FittedFaceOn(a_base);
    }

    void OpenOwnParts(RE::Actor* a_npc)
    {
        CloseOwnParts();
        g_fittedEyes = g_fittedBrows = 0;
        g_fittedEye = {};
        g_ownEyeSculpt.reset();
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        std::vector<RE::BGSHeadPart*> parts;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            parts.push_back(base->headParts ? base->headParts[i] : nullptr);
        }
        if (auto own = OwnLookOf(base)) {
            parts.insert(parts.end(), own->parts.begin(), own->parts.end());
        }
        std::string names;
        for (auto part : parts) {
            if (!part || part->flags.all(RE::BGSHeadPart::Flag::kIsExtraPart) || !g_ownSessionParts.insert(part).second) {
                continue;
            }
            if (!part->flags.all(RE::BGSHeadPart::Flag::kPlayable)) {
                part->flags.set(RE::BGSHeadPart::Flag::kPlayable);
                g_madePlayable.push_back(part);
                names += std::format("{}{}", names.empty() ? "" : ", ", part->GetFormEditorID());
            }
        }
        if (!g_madePlayable.empty()) {
            logger::info("RealMenu: {} - its own non-playable head part(s) listed in the menu for this session: {}", base->GetName(), names);
        }
        OpenEarParts(a_npc, parts);
        // A fitted head is COtR's: eyes made for other heads sit behind its lids. COtR's own are listed too (they are made for the DZ
        // races only).
        if (base->IsFemale() && std::ranges::any_of(parts, [](auto* a_p) { return a_p && a_p->type == RE::BGSHeadPart::HeadPartType::kFace && FittedPart(a_p); })) {
            ListCotrParts();
            logger::info("RealMenu: {} - {} COtR eye(s) and {} eyebrow(s) that fit its head listed for this session", base->GetName(), g_fittedEyes, g_fittedBrows);
            KeepFittedEye(a_npc);
        }
        OwnEyeMeshes(base);
    }

    // An NPC's preset on the player often names no scar (a man's no beard): the menu then puts the list's first one on. The
    // empty part of that slot ('no scar', 'no beard') for the player's race + sex goes on the record before the lists are built.
    void AddEmptyParts(RE::TESNPC* a_base, RE::TESRace* a_race)
    {
        using HT = RE::BGSHeadPart::HeadPartType;
        using Flag = RE::BGSHeadPart::Flag;
        auto data = RE::TESDataHandler::GetSingleton();
        if (!a_base || !a_race || !data) {
            return;
        }
        const auto sex = a_base->IsFemale() ? Flag::kFemale : Flag::kMale;
        for (const auto type : { HT::kScar, HT::kFacialHair }) {
            std::vector<RE::BGSHeadPart*> now(a_base->headParts, a_base->headParts + std::max<std::int8_t>(0, a_base->numHeadParts));
            if (now.size() >= 127 || std::ranges::any_of(now, [type](auto* a_p) { return a_p && a_p->type.get() == type && !a_p->IsExtraPart(); })) {
                continue;
            }
            RE::BGSHeadPart* empty = nullptr;
            for (auto part : data->GetFormArray<RE::BGSHeadPart>()) {
                const char* mesh = part ? part->GetModel() : nullptr;
                if (part && part->type.get() == type && !part->IsExtraPart() && (!mesh || !*mesh) && part->flags.all(sex) && part->flags.all(Flag::kPlayable) &&
                    part->validRaces && part->validRaces->HasForm(a_race) && (!empty || part->GetFormID() < empty->GetFormID())) {
                    empty = part;
                }
            }
            if (!empty) {
                continue;
            }
            now.push_back(empty);
            auto parts = RE::calloc<RE::BGSHeadPart*>(now.size());  // the old array is left alone (a few bytes)
            std::ranges::copy(now, parts);
            a_base->headParts = parts;
            a_base->numHeadParts = static_cast<std::int8_t>(now.size());
            logger::info("RealMenu: the NPC's preset on the player has no {} - {} put on, so RaceMenu does not pick its list's first one",
                type == HT::kScar ? "scar" : "facial hair", empty->GetFormEditorID() ? empty->GetFormEditorID() : "?");
        }
    }

    // Some hairs (Women of Skyrim Refined's) bring extra pieces that are typed Hair as well. The game keeps one part of that type, so
    // after a change to such a hair, and after RaceMenu's load of a look, the record held one piece and not the hair: bald after the
    // next head build. The hair a_hair with all its pieces goes on a_npc's record; in front, a hair behind Erin's ears is dropped by
    // the game's next change. True: something was missing. Main thread.
    bool WholeHair(RE::TESNPC* a_npc, RE::BGSHeadPart* a_hair)
    {
        using HT = RE::BGSHeadPart::HeadPartType;
        if (!a_npc || !a_npc->headParts || a_npc->numHeadParts <= 0 || !a_hair || a_hair->type.get() != HT::kHair || a_hair->IsExtraPart() ||
            std::ranges::none_of(a_hair->extraParts, [](auto* a_e) { return a_e && a_e->type.get() == HT::kHair; })) {
            return false;
        }
        std::vector<RE::BGSHeadPart*> hair{ a_hair };
        for (auto extra : a_hair->extraParts) {
            if (extra && std::ranges::find(hair, extra) == hair.end()) {
                hair.push_back(extra);
            }
        }
        std::vector<RE::BGSHeadPart*> now(a_npc->headParts, a_npc->headParts + a_npc->numHeadParts);
        if (std::ranges::all_of(hair, [&](auto* a_p) { return std::ranges::find(now, a_p) != now.end(); })) {
            return false;
        }
        std::erase_if(now, [&](auto* a_p) {
            return a_p && (std::ranges::find(hair, a_p) != hair.end() || (a_p->type.get() == HT::kHair && !a_p->IsExtraPart()));
        });
        now.insert(now.begin(), hair.begin(), hair.end());
        if (now.size() > 127) {
            return false;
        }
        auto parts = RE::calloc<RE::BGSHeadPart*>(now.size());  // the old array is left alone: other threads may be reading it
        std::ranges::copy(now, parts);
        a_npc->headParts = parts;
        a_npc->numHeadParts = static_cast<std::int8_t>(now.size());
        logger::info("RealMenu: {} [{:08X}] - hair {} is on its record with all its {} piece(s) again", a_npc->GetName() ? a_npc->GetName() : "?",
            a_npc->GetFormID(), a_hair->GetFormEditorID(), hair.size() - 1);
        return true;
    }

    // Many hairs are a main part without a mesh that brings the real pieces as extra parts (Tullius Hair). An Erin follower was
    // seen with all the pieces but not the main part after a game load: RaceMenu then knows no hair on it, and a new hair goes on
    // without the old pieces going off = two hairs. Here the main part goes back on the record; pieces left from such a hair
    // next to another one go off. Pieces the NPC's plugin lists itself stay. Main thread.
    void RepairHairParts(RE::TESNPC* a_npc, std::string_view a_why)
    {
        using HT = RE::BGSHeadPart::HeadPartType;
        auto data = RE::TESDataHandler::GetSingleton();
        if (!a_npc || !a_npc->headParts || a_npc->numHeadParts <= 0 || !data) {
            return;
        }
        std::vector<RE::BGSHeadPart*> now(a_npc->headParts, a_npc->headParts + a_npc->numHeadParts);
        std::set<RE::BGSHeadPart*>    on(now.begin(), now.end()), brought;
        bool                          hasHair = false;
        for (auto part : now) {
            if (part) {
                brought.insert(part->extraParts.begin(), part->extraParts.end());
                hasHair = hasHair || (part->type.get() == HT::kHair && !part->IsExtraPart());
            }
        }
        const auto* own = OwnLookOf(a_npc);
        std::set<RE::BGSHeadPart*> loose;  // extra parts nothing on the record brings
        for (auto part : now) {
            if (part && part->IsExtraPart() && !brought.contains(part) && !(own && std::ranges::find(own->parts, part) != own->parts.end())) {
                loose.insert(part);
            }
        }
        if (loose.empty()) {
            return;
        }
        // the hair all of whose pieces are there, one of them loose; the one with the most pieces
        RE::BGSHeadPart* hair = nullptr;
        for (auto part : data->GetFormArray<RE::BGSHeadPart>()) {
            const char* mesh = part ? part->GetModel() : nullptr;
            if (!part || part->type.get() != HT::kHair || part->IsExtraPart() || (mesh && *mesh) || part->extraParts.empty() || on.contains(part) ||
                (hair && part->extraParts.size() <= hair->extraParts.size())) {
                continue;
            }
            if (std::ranges::all_of(part->extraParts, [&](auto* a_piece) { return on.contains(a_piece); }) &&
                std::ranges::any_of(part->extraParts, [&](auto* a_piece) { return loose.contains(a_piece); })) {
                hair = part;
            }
        }
        if (!hair) {
            return;
        }
        if (!hasHair) {
            if (now.size() >= 127) {
                return;
            }
            now.push_back(hair);
        } else {
            std::erase_if(now, [&](auto* a_part) {
                return loose.contains(a_part) && std::find(hair->extraParts.begin(), hair->extraParts.end(), a_part) != hair->extraParts.end();
            });
        }
        auto parts = RE::calloc<RE::BGSHeadPart*>(now.size());  // the old array is left alone: other threads may be reading it
        std::ranges::copy(now, parts);
        a_npc->headParts = parts;
        a_npc->numHeadParts = static_cast<std::int8_t>(now.size());
        logger::info("RealMenu: {} [{:08X}] ({}) - {}", a_npc->GetName() ? a_npc->GetName() : "?", a_npc->GetFormID(), a_why,
            hasHair ? std::format("the pieces of its earlier hair {} were still on it: taken off", hair->GetFormEditorID()) :
                      std::format("its hair {} was there in pieces only: the main part is back", hair->GetFormEditorID()));
    }

    // A preset was just loaded on the player: its eyes and brows go on the record before the menu builds its lists. skee leaves them out when
    // they are made for another race (COtR's), so the race's default eyes were listed and picked, and they fit no fitted head.
    void PresetEyesFirst(RE::TESNPC* a_base)
    {
        std::string path;
        {
            std::lock_guard lock(g_playerPresetLock);
            if (g_playerPresetPath.empty() || std::chrono::steady_clock::now() - g_playerPresetAt > std::chrono::seconds(3)) {
                return;
            }
            path = g_playerPresetPath;
        }
        nlohmann::ordered_json root;
        for (const auto& file : { std::filesystem::path("Data") / PathOf(path), PathOf(path) }) {
            if (std::ifstream in(file); in) {
                root = nlohmann::ordered_json::parse(in, nullptr, false);
                break;
            }
        }
        if (!root.is_object() || !root.contains("headParts") || !root["headParts"].is_array()) {
            return;
        }
        for (const auto& entry : root["headParts"]) {
            auto part = PresetPart(entry);
            if (!part || part->IsExtraPart() || !(ForFittedHead(a_base, part) || (FittedPart(part) && EyesOrBrows(static_cast<int>(part->type.underlying()))))) {
                continue;
            }
            std::vector<RE::BGSHeadPart*> parts(a_base->headParts, a_base->headParts + std::max<std::int8_t>(a_base->numHeadParts, 0));
            if (std::ranges::find(parts, part) != parts.end()) {
                continue;
            }
            std::vector<RE::BGSHeadPart*> gone;  // the old one and what came with it
            for (auto old : parts) {
                if (old && old->type == part->type && !old->IsExtraPart()) {
                    gone.push_back(old);
                    gone.insert(gone.end(), old->extraParts.begin(), old->extraParts.end());
                }
            }
            std::erase_if(parts, [&](auto* a_p) { return std::ranges::find(gone, a_p) != gone.end(); });
            parts.push_back(part);
            for (auto extra : part->extraParts) {
                if (extra && std::ranges::find(parts, extra) == parts.end()) {
                    parts.push_back(extra);
                }
            }
            if (parts.size() <= 127) {
                SetRecordParts(a_base, parts);
                logger::info("RealMenu: the preset's {} is on your character before RaceMenu lists its parts", part->GetFormEditorID());
            }
        }
    }

    // The same for the player's own RaceMenu: head parts a replacer's preset brought (Serana's head and brows are not
    // playable). A part the menu does not list has slider value 0 there, and the game puts the list's first part on when
    // the menu opens = the preset's face gone. Listed until the menu closes, also after another part was picked.
    void OpenPlayerParts()
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        auto base = player ? player->GetActorBase() : nullptr;
        if (!base || !base->headParts) {
            return;
        }
        if (NpcLookOnPlayer()) {
            AddEmptyParts(base, player->GetRace());
        }
        if (FittedFaceOn(base)) {  // an NPC's fitted head: its eyes stay listed, picked ones keep the lashes
            PresetEyesFirst(base);
            ListFittedParts(base);
            for (std::int8_t i = 0; i < base->numHeadParts; ++i) {  // what is on now stays listed: the menu puts the first one on for a part it can't find
                if (auto part = base->headParts[i]; part && !part->IsExtraPart() && EyesOrBrows(static_cast<int>(part->type.underlying()))) {
                    g_ownSessionParts.insert(part);
                }
            }
        }
        OwnEyeMeshes(base);
        // Nord eyes, eyebrows, beards and scars are listed for such a race: what is on now has to be in the list too, else its first one goes on
        // (the parts of that race's own NPC, brought by its preset, as well)
        if (RaceList::Custom(player->GetRace())) {
            const bool human = RaceList::HumanHead(player->GetRace(), base->IsFemale());
            for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                auto part = base->headParts[i];
                if (part && !part->IsExtraPart() &&
                    ((human && (EyesOrBrows(static_cast<int>(part->type.underlying())) || BeardOrScar(part))) ||
                        WornOnRace(part, player->GetRace(), base->IsFemale())) &&
                    g_ownSessionParts.insert(part).second &&
                    !part->flags.all(RE::BGSHeadPart::Flag::kPlayable)) {
                    part->flags.set(RE::BGSHeadPart::Flag::kPlayable);
                    g_madePlayable.push_back(part);
                }
            }
        }
        const auto* textures = PlayerTextures();
        std::string names;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            auto        part = base->headParts[i];
            const char* id = part ? part->GetFormEditorID() : nullptr;
            // A preset's hair made for other races: not in the race's list either
            if (auto race = player->GetRace(); id && race && part->type.get() == RE::BGSHeadPart::HeadPartType::kHair && !part->IsExtraPart() &&
                                               part->validRaces && !part->validRaces->HasForm(race) && g_ownSessionParts.insert(part).second) {
                logger::info("RealMenu: the player's hair {} is not made for {} - listed in RaceMenu all the same", id,
                    race->GetFormEditorID() ? race->GetFormEditorID() : "?");
            }
            if (!id || part->flags.any(RE::BGSHeadPart::Flag::kIsExtraPart, RE::BGSHeadPart::Flag::kPlayable) ||
                !((textures && textures->shapes.contains(id)) || std::ranges::any_of(g_playerMeshes, [part](const auto& a_m) { return a_m.first == part; }))) {
                continue;
            }
            g_ownSessionParts.insert(part);
            part->flags.set(RE::BGSHeadPart::Flag::kPlayable);
            g_madePlayable.push_back(part);
            names += std::format(" {}", id);
        }
        if (!names.empty()) {
            logger::info("RealMenu: the player's head parts from a preset listed in RaceMenu (not playable in their mod):{}", names);
        }
    }

    // a_part is an empty Facial Hair part (no mesh): Skyrim's HumanBeard00NoBeard / KhajiitNoBeard = nothing in that slot.
    bool IsEmptyFacialPart(RE::BGSHeadPart* a_part)
    {
        const char* mesh = a_part ? a_part->GetModel() : nullptr;
        return a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kFacialHair && !a_part->IsExtraPart() && (!mesh || !*mesh);
    }

    // Before a look file goes on a_base (a_before = its parts now): 'no ears' picked in RaceMenu = an empty Facial Hair part
    // in the file. It is made for men only: if skee's load drops it on a woman, the NPC's own ears would go back on as
    // a lost part (PutBackLostParts). It takes the ears' place in a_before, so it goes back on instead.
    void KeepEmptyFacialPart(RE::TESNPC* a_base, const std::string& a_name, std::vector<RE::BGSHeadPart*>& a_before)
    {
        RE::BGSHeadPart* empty = nullptr;
        try {
            const auto  look = LookCache::Read(PresetJslot(a_name));
            const auto& root = look->root;
            if (!a_base || !root.is_object() || !root.contains("headParts") || !root["headParts"].is_array()) {
                return;
            }
            for (const auto& entry : root["headParts"]) {
                if (auto part = PresetPart(entry); IsEmptyFacialPart(part)) {
                    empty = part;
                    break;
                }
            }
        } catch (const std::exception&) {
            return;
        }
        if (!empty) {
            return;
        }
        if (a_before.empty()) {
            return;
        }
        std::set<RE::BGSHeadPart*> gone;
        for (auto part : a_before) {
            if (part && part != empty && part->type.get() == RE::BGSHeadPart::HeadPartType::kFacialHair) {
                gone.insert(part);
                gone.insert(part->extraParts.begin(), part->extraParts.end());
            }
        }
        std::erase_if(a_before, [&](RE::BGSHeadPart* a_part) { return gone.contains(a_part); });
        if (std::ranges::find(a_before, empty) == a_before.end()) {
            a_before.push_back(empty);
        }
    }

    // The Facial Hair slider (named 'NPC Extra Ears' then, ReloadLoadSliders) for an NPC whose own ears are in that slot (Skyrim has no ear part type - e.g. Nyr's Cubbi).
    // The menu makes that slider only with more than one part in the list (LoadSliders 9575EC, no sex check), and such ear
    // parts are not playable, so the NPC's own was alone there. For the session every other not playable part of that slot
    // made for its race + sex is made playable too. Not where the race has playable ones (beards, UBE / Erin lashes): the
    // slider is there already. An empty part (HumanBeard00NoBeard, else the race's own) is listed too = no ears, marked
    // for the NPC's sex for the session (MarkEmptyPart). a_parts: the NPC's parts (now + its plugin look).
    // After OpenOwnParts' own loop.
    void OpenEarParts(RE::Actor* a_npc, const std::vector<RE::BGSHeadPart*>& a_parts)
    {
        using Flag = RE::BGSHeadPart::Flag;
        auto       base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto       race = a_npc ? a_npc->GetRace() : nullptr;
        auto       data = RE::TESDataHandler::GetSingleton();
        const auto facial = [](RE::BGSHeadPart* a_part) {
            return a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kFacialHair && !a_part->IsExtraPart();
        };
        if (!base || !race || !data || std::ranges::none_of(a_parts, facial)) {
            return;
        }
        const auto                    sex = base->IsFemale() ? Flag::kFemale : Flag::kMale;
        std::vector<RE::BGSHeadPart*> others;
        RE::BGSHeadPart*              empty = nullptr;
        for (auto part : data->GetFormArray<RE::BGSHeadPart>()) {
            if (!facial(part) || (part->validRaces && !part->validRaces->HasForm(race))) {
                continue;
            }
            if (IsEmptyFacialPart(part)) {
                if (part->GetFile(0) && (!empty || part->GetFormID() < empty->GetFormID())) {
                    empty = part;
                }
                continue;
            }
            if (!part->flags.all(sex) || g_ownSessionParts.contains(part)) {
                continue;
            }
            if (part->flags.all(Flag::kPlayable)) {
                return;  // the race has its own list for this slot
            }
            others.push_back(part);
        }
        if (empty) {
            g_emptyPart = empty;
            g_emptyPartFlags = empty->flags;
            others.push_back(empty);
        }
        std::string names;
        for (auto part : others) {
            if (!part->flags.all(Flag::kPlayable)) {
                part->flags.set(Flag::kPlayable);
                g_madePlayable.push_back(part);
            }
            names += std::format("{}{}", names.empty() ? "" : ", ", part->GetFormEditorID());
        }
        logger::info("RealMenu: {} - Facial Hair slot (its ears): {} other part(s) for its race{}{}", base->GetName(), others.size(),
            others.empty() ? " - no slider (the menu needs two)" : " listed for this session: ", names);
    }

    // The menu's Facial Hair list for a_npc (its race + sex now) holds ears and no beard or lashes: the slider is named after them.
    bool OnlyEarsInFacialSlot(RE::Actor* a_npc)
    {
        using Flag = RE::BGSHeadPart::Flag;
        const auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        const auto race = a_npc ? a_npc->GetRace() : nullptr;
        const auto data = RE::TESDataHandler::GetSingleton();
        if (!base || !race || !data) {
            return false;
        }
        const auto otherSex = base->IsFemale() ? Flag::kMale : Flag::kFemale;
        bool       ears = false;
        for (auto part : data->GetFormArray<RE::BGSHeadPart>()) {
            if (!part || part->type.get() != RE::BGSHeadPart::HeadPartType::kFacialHair || part->IsExtraPart() || IsEmptyFacialPart(part) ||
                !part->flags.all(Flag::kPlayable) || part->flags.all(otherSex) ||
                (!g_ownSessionParts.contains(part) && part->validRaces && !part->validRaces->HasForm(race))) {
                continue;
            }
            const char* id = part->GetFormEditorID();
            const char* mesh = part->GetModel();
            const auto  named = [](const char* a_text) { return a_text && (util::NamesWord(a_text, "ears") || util::NamesWord(a_text, "ear")); };
            if (!named(id) && !named(mesh)) {
                return false;
            }
            ears = true;
        }
        return ears;
    }

    // The parts OpenOwnParts made playable back to not playable (session end).
    void CloseOwnParts()
    {
        for (auto part : g_madePlayable) {
            part->flags.reset(RE::BGSHeadPart::Flag::kPlayable);
        }
        if (g_emptyPart) {
            g_emptyPart->flags = g_emptyPartFlags;  // as Skyrim has it: men's lists need it without the women's mark
            g_emptyPart = nullptr;
        }
        g_madePlayable.clear();
        g_ownSessionParts.clear();
        g_lashes = {};
        LendLashesToAll(false);
        std::lock_guard lock(g_hairBuildLock);
        for (const auto& [part, model] : g_sessionMeshes) {
            part->SetModel(model.c_str());
        }
        g_sessionMeshes.clear();
    }
}
