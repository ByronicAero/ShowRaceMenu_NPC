// ApplyLook - putting a saved look on an NPC: when it loads, after a race change, several NPCs in turn.

#include "Internal.h"

#include "Upkeep.h"

namespace RealMenu
{
    void PutLookHairColor(RE::Actor* a_npc, const std::string& a_name);

    // the
    // menu's race change leaves her NPC record with a race overlay (TESNPC +0x1E8, HasOverlays): the head build and
    // skee's save then use the race's overlay parts, not her own list. skee's full apply (LoadCharacterEx / Lazy
    // Followers) clears it (skee source: npc->overlayRace = NULL) - so do we, after a session preset load and at Done.
    void ClearRaceOverlay(RE::TESNPC* a_npc, std::string_view a_when)
    {
        if (!a_npc || !a_npc->originalRace) {
            return;
        }
        const bool had = a_npc->HasOverlays();
        logger::info("RealMenu: {} - its race overlay ({}, overlay parts {}) cleared: its own head parts are used", a_when,
            a_npc->originalRace->GetFormEditorID(), had ? "in use" : "not in use");
        a_npc->originalRace = nullptr;
    }

    // 0.4.215 (user video 2026-11-27 20-02-43: Selveni Nethri - Dark Elf head on a Nord / Erin body, RaceMenu and Reset
    // changed nothing on the head). Frida: her base FF001027 is made while playing from template 1E777 (use Traits);
    // faceNPC (+0x1F0) = 3A745, and the head build (3BCAB0: npc = faceNPC or npc) uses THAT record's parts / baked
    // FaceGen head, while RaceMenu edits her own record. Now her head is detached from the template for her alone:
    // her record gets its own copies of the head data it lacks or shares with the template (head parts, face
    // morphs, hair colour / face texture set, tint layers), then faceNPC = null -> her head is built from her
    // record. The template is remembered (Reset NPC links it again). Done saves her look keyed by her placed
    // reference (OwnPresetName); after a load faceNPC is the template again - ApplyOwnLook detaches her first.
    std::mutex                                  g_templateLock;
    std::unordered_map<RE::FormID, RE::TESNPC*> g_templateFace;  // base -> the face NPC she was detached from

    // The template face NPC of a_npc: her faceNPC now, else the one she was detached from (null if none).
    RE::TESNPC* TemplateOf(RE::TESNPC* a_npc)
    {
        if (!a_npc) {
            return nullptr;
        }
        if (a_npc->faceNPC && a_npc->faceNPC != a_npc) {
            return a_npc->faceNPC;
        }
        std::lock_guard lock(g_templateLock);
        const auto      it = g_templateFace.find(a_npc->GetFormID());
        return it != g_templateFace.end() ? it->second : nullptr;
    }

    // Main thread (0.4.215): a_actor's head built from her own record from now on (see above). False if she has no
    // template face. Data she already has (her own edits) is kept; missing or shared data is copied from the template.
    bool DetachTemplateFace(RE::Actor* a_actor, std::string_view a_why)
    {
        auto base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
        auto face = base ? base->faceNPC : nullptr;
        if (!face || face == base) {
            return false;
        }
        auto root = base->GetRootFaceNPC();
        if (!root || root == base) {
            root = face;
        }
        int copied = 0;
        if (root->headParts && root->numHeadParts > 0 && (!base->headParts || base->numHeadParts <= 0 || base->headParts == root->headParts)) {
            auto parts = RE::calloc<RE::BGSHeadPart*>(static_cast<std::size_t>(root->numHeadParts));
            for (std::int8_t i = 0; i < root->numHeadParts; ++i) {
                parts[i] = root->headParts[i];
            }
            base->headParts = parts;
            base->numHeadParts = root->numHeadParts;
            ++copied;
        }
        if (root->faceData && (!base->faceData || base->faceData == root->faceData)) {
            auto data = static_cast<RE::TESNPC::FaceData*>(RE::malloc(sizeof(RE::TESNPC::FaceData)));
            *data = *root->faceData;
            base->faceData = data;
            ++copied;
        }
        if (root->headRelatedData && (!base->headRelatedData || base->headRelatedData == root->headRelatedData)) {
            auto head = new RE::TESNPC::HeadRelatedData();
            head->hairColor = root->headRelatedData->hairColor;
            head->faceDetails = root->headRelatedData->faceDetails;
            base->headRelatedData = head;
            ++copied;
        } else if (root->headRelatedData && base->headRelatedData) {
            if (!base->headRelatedData->hairColor) {
                base->headRelatedData->hairColor = root->headRelatedData->hairColor;
            }
            if (!base->headRelatedData->faceDetails) {
                base->headRelatedData->faceDetails = root->headRelatedData->faceDetails;
            }
        }
        if (root->tintLayers && !root->tintLayers->empty() &&
            (!base->tintLayers || base->tintLayers->empty() || base->tintLayers == root->tintLayers)) {
            auto layers = new (RE::malloc(sizeof(RE::BSTArray<RE::TESNPC::Layer*>))) RE::BSTArray<RE::TESNPC::Layer*>();
            for (auto layer : *root->tintLayers) {
                if (layer) {
                    auto copy = static_cast<RE::TESNPC::Layer*>(RE::malloc(sizeof(RE::TESNPC::Layer)));
                    *copy = *layer;
                    layers->push_back(copy);
                }
            }
            base->tintLayers = layers;
            ++copied;
        }
        {
            std::lock_guard lock(g_templateLock);
            g_templateFace[base->GetFormID()] = face;
        }
        base->faceNPC = nullptr;
        logger::info("RealMenu: {} [{:08X}] - its head was its template's ({:08X}, base {:08X}); detached for it alone ({}): "
                     "{} part(s) of head data copied from it, its own kept",
            a_actor->GetDisplayFullName(), a_actor->GetFormID(), root->GetFormID(), base->GetFormID(), a_why, copied);
        return true;
    }

    // Main thread (0.4.215, Reset NPC; 0.5.18 also a session closed without a change): her template face linked again
    // (her head is the template's again). a_why: log text.
    void ReattachTemplateFace(RE::TESNPC* a_base, std::string_view a_why)
    {
        RE::TESNPC* face = nullptr;
        {
            std::lock_guard lock(g_templateLock);
            if (auto it = a_base ? g_templateFace.find(a_base->GetFormID()) : g_templateFace.end(); it != g_templateFace.end()) {
                face = it->second;
                g_templateFace.erase(it);
            }
        }
        if (face && !a_base->faceNPC) {
            a_base->faceNPC = face;
            // Its body colour is the template's again too (as SkyPatcher's copyVisualStyle sets it on load)
            a_base->bodyTintColor = face->bodyTintColor;
            logger::info("RealMenu: {} - its head is its template's ({:08X}) again, body colour {:02X}{:02X}{:02X}", a_why, face->GetFormID(),
                face->bodyTintColor.red, face->bodyTintColor.green, face->bodyTintColor.blue);
        }
    }

    // An NPC whose face is a
    // template's (SkyPatcher copyVisualStyle -> faceNPC; detached at open) shows the template's body colour in the world
    // (Chooey 800 QNAM BBA489), but the session's colour list is built from its OWN record layers (the follower's
    // Skin Tone AC9F97) and the body then takes that Skin Tone. With no own look yet and on the template's race + sex,
    // the list's Skin Tone gets the template's body colour. Main thread, a session's list just built.
    // a_pluginLook = the list is its
    // plugin look on purpose (first visit back on its plugin race + sex) - the template colour even when an own look of an
    // earlier Done exists (that skip kept the follower's own Skin Tone after any Done).
    void SkinToneFromTemplate(RE::Actor* a_npc, std::string_view a_why, bool a_pluginLook)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto face = base ? TemplateOf(base) : nullptr;
        auto list = ShadowTints();
        if (!face || !list || a_npc->GetRace() != face->race || base->IsFemale() != face->IsFemale() ||
            (!a_pluginLook && std::filesystem::exists(PresetJslot(OwnPresetName(a_npc))))) {
            return;
        }
        const auto& c = face->bodyTintColor;
        for (auto tint : *list) {
            if (tint && tint->type == 6) {  // Skin Tone
                if (tint->red == c.red && tint->green == c.green && tint->blue == c.blue) {
                    return;
                }
                logger::info("RealMenu: {} - Skin Tone {:02X}{:02X}{:02X} (its own record) -> {:02X}{:02X}{:02X} (its template {:08X}'s body colour) ({})",
                    a_npc->GetDisplayFullName(), tint->red, tint->green, tint->blue, c.red, c.green, c.blue, face->GetFormID(), a_why);
                tint->red = c.red;
                tint->green = c.green;
                tint->blue = c.blue;
                base->bodyTintColor = c;
                return;
            }
        }
    }

    // The same mod's head part for a_race - same plugin, type and sex, playable, not an extra part, made for
    // a_race (validRaces holds it, as skee's ValidRaceFinder asks); of those the one whose editor ID is closest to
    // a_part's (longest same start + end, then nearest length): 00KLH_FemaleHeadNord -> 00KLH_FemaleHeadBreton, not
    // ...BretonVampire. Null if none or no name close enough (at least half of a_part's name the same).
    RE::BGSHeadPart* SameModPartForRace(RE::BGSHeadPart* a_part, RE::TESRace* a_race, RE::BGSHeadPart::Flag a_sex)
    {
        auto       data = RE::TESDataHandler::GetSingleton();
        auto       file = a_part ? a_part->GetFile(0) : nullptr;
        const auto name = std::string(a_part && a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "");
        if (!data || !file || !a_race || name.empty()) {
            return nullptr;
        }
        RE::BGSHeadPart* best = nullptr;
        std::size_t      bestScore = 0;
        std::size_t      bestLenDiff = 0;
        for (auto other : data->GetFormArray<RE::BGSHeadPart>()) {
            if (!other || other == a_part || other->GetFile(0) != file || other->type.get() != a_part->type.get() || other->IsExtraPart() ||
                !other->flags.all(a_sex) || !other->flags.all(RE::BGSHeadPart::Flag::kPlayable) || !other->validRaces ||
                !other->validRaces->HasForm(a_race)) {
                continue;
            }
            const std::string otherName = other->GetFormEditorID() ? other->GetFormEditorID() : "";
            std::size_t       pre = 0;
            while (pre < name.size() && pre < otherName.size() && std::tolower(static_cast<unsigned char>(name[pre])) ==
                                                                        std::tolower(static_cast<unsigned char>(otherName[pre]))) {
                ++pre;
            }
            std::size_t suf = 0;
            while (suf < name.size() - pre && suf < otherName.size() - pre &&
                   std::tolower(static_cast<unsigned char>(name[name.size() - 1 - suf])) ==
                       std::tolower(static_cast<unsigned char>(otherName[otherName.size() - 1 - suf]))) {
                ++suf;
            }
            const auto score = pre + suf;
            const auto lenDiff = name.size() > otherName.size() ? name.size() - otherName.size() : otherName.size() - name.size();
            if (score * 2 < name.size()) {
                continue;
            }
            if (!best || score > bestScore || (score == bestScore && lenDiff < bestLenDiff)) {
                best = other;
                bestScore = score;
                bestLenDiff = lenDiff;
            }
        }
        return best;
    }

    // The sex a preset / look was made on: true = female. As it says itself, else by its face, eyes and eyebrows (hair, beards and scars can
    // be the other sex's). A face without a mark (UBE's is for both) says nothing. Empty: not known.
    std::optional<bool> SexOfLook(const nlohmann::ordered_json& a_root, const std::vector<RE::BGSHeadPart*>& a_parts)
    {
        for (const char* key : { "srmnpcLook", "srmnpcRace" }) {
            if (a_root.contains(key) && a_root[key].is_object() && a_root[key].contains("female") && a_root[key]["female"].is_boolean()) {
                return a_root[key]["female"].get<bool>();
            }
        }
        using Flag = RE::BGSHeadPart::Flag;
        int votes = 0;  // > 0 female
        for (const auto* part : a_parts) {
            const bool face = part && part->type.get() == RE::BGSHeadPart::HeadPartType::kFace;
            if (!part || (!face && !EyesOrBrows(static_cast<int>(part->type.underlying())))) {
                continue;
            }
            if (const bool women = part->flags.all(Flag::kFemale); women != part->flags.all(Flag::kMale)) {
                votes += (women ? 1 : -1) * (face ? 5 : 1);
            }
        }
        return votes ? std::optional(votes > 0) : std::nullopt;
    }

    // Main thread, after a preset load in the menu (0.4.68): skee's ApplyPresetData resets her head parts to the race's
    // defaults and puts back only the preset parts valid for her race (ValidRaceFinder) - a hair from another mod
    // (Ciel: BDOr hair on ErinRace) was dropped and she went bald (0.4.67 no longer lets the menu's re-apply put her old
    // hair back). a_path = the preset path skee read (relative to Data).
    // The game's TESNPC::ChangeHeadPart (3BEB10) cannot add it either: its list rebuild (3C2F70) keeps one part
    // per single type (face, eyes, hair, facial hair, brows) by a bit mask `1 << type` - Erin's ears (type 35) set bit
    // 35 & 31 = 3 = hair, and the new part is appended after them, so the hair is dropped (Frida). The preset's
    // missing parts (+ their extra parts) are now put at the FRONT of her list directly (like Lazy Followers'
    // RestoreHeadData); later game rebuilds keep that order, so the hair stays. skee's reload rebuild shows it.
    // Out of a session it works on the player (her own RaceMenu, Presets tab). Main thread. True if parts
    // were put back.
    bool RestorePresetParts(const std::string& a_path)
    {
        const bool session = g_active;
        auto       npc = session ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        auto       base = npc ? npc->GetActorBase() : nullptr;
        if (!base) {
            return false;
        }
        nlohmann::ordered_json root;
        for (const auto& file : { std::filesystem::path("Data") / PathOf(a_path), PathOf(a_path) }) {
            std::ifstream in(file);
            if (in) {
                root = nlohmann::ordered_json::parse(in, nullptr, false);
                break;
            }
        }
        if (!root.is_object() || !root.contains("headParts") || !root["headParts"].is_array()) {
            logger::info("RealMenu: preset {} - head parts not read (skee's parts stay)", a_path);
            return false;
        }
        std::vector<RE::BGSHeadPart*> current;
        for (std::int8_t i = 0; i < base->numHeadParts && base->headParts; ++i) {
            if (base->headParts[i]) {
                current.push_back(base->headParts[i]);
            }
        }
        auto has = [](const std::vector<RE::BGSHeadPart*>& a_list, RE::BGSHeadPart* a_part) {
            return std::find(a_list.begin(), a_list.end(), a_part) != a_list.end();
        };
        const auto                    sexFlag = base->IsFemale() ? RE::BGSHeadPart::Flag::kFemale : RE::BGSHeadPart::Flag::kMale;
        std::vector<RE::BGSHeadPart*> front;
        std::vector<RE::BGSHeadPart*> named;  // the preset's own parts
        for (const auto& entry : root["headParts"]) {
            named.push_back(PresetPart(entry));
        }
        // a beard or scar of the other sex (Facial Hair Unisex / Scars Unisex) belongs to the look when its face is of this one
        const bool madeForSex = SexOfLook(root, named).value_or(!base->IsFemale()) == base->IsFemale();
        for (const auto& entry : root["headParts"]) {
            auto part = PresetPart(entry);
            if (!part || part->IsExtraPart() || (!part->flags.all(sexFlag) && part->type.get() != RE::BGSHeadPart::HeadPartType::kHair && !(madeForSex && BeardOrScar(part)) &&
                                                      !(EyesOrBrows(static_cast<int>(part->type.underlying())) && RaceList::OneHead(npc->GetRace()))) ||
                has(current, part) || has(front, part)) {
                continue;
            }
            // a part of the same single type she has now (race default) goes, like ChangeHeadPart would
            const auto type = part->type.get();
            // 0.4.169 (crash: Ciel's Erin preset on the Nord UBE player - her Erin head + ears / tails / horns were put
            // back and the player's 3D rebuild died): a head (face) or a non-vanilla part type (Erin 35-37) that is not
            // valid for her race stayed out. 0.4.170 (still crashed, 14:14: the Erin lashes + Erin 3D mouth went on the
            // UBE head): ANY part not valid for her race stays out except hair - this put-back exists for other mods'
            // hair skee drops (BDOr hair on ErinRace, 0.4.68); a race's own parts (Erin lashes on Erin) are valid.
            // COtR's eyes and brows fit a fitted head on any race, though they are made for the DZ races only
            const bool raceOnly = type != RE::BGSHeadPart::HeadPartType::kHair && !ForFittedHead(base, part) && !RaceList::NordPartFor(part, npc->GetRace()) &&
                                  !WornOnRace(part, npc->GetRace(), base->IsFemale()) && !RaceList::ForgottenPartOf(part, npc->GetRace());
            if (auto race = npc->GetRace(); raceOnly && race && part->validRaces && !part->validRaces->HasForm(race)) {
                // 0.4.197 (user 2026-11-26: Face Part not the preset's on a default NPC - HPH Nord head on a Breton;
                // user chose "same mod, her race"): a face part gets the same mod's face part made for her race
                auto same = type == RE::BGSHeadPart::HeadPartType::kFace ? SameModPartForRace(part, race, sexFlag) : nullptr;
                if (!same || has(current, same) || has(front, same)) {
                    logger::info("RealMenu: preset part {} ({:08X}, type {}) not put back - not made for {} (only hair crosses races{})",
                        part->GetFormEditorID(), part->GetFormID(), static_cast<int>(type), race->GetFormEditorID(),
                        type == RE::BGSHeadPart::HeadPartType::kFace ? (same ? "; its same-mod part for its race is on already" :
                                                                               "; its mod has no face part for its race") :
                                                                       "");
                    continue;
                }
                logger::info("RealMenu: preset face part {} ({:08X}) is not made for {} - its mod's {} ({:08X}) for its race instead",
                    part->GetFormEditorID(), part->GetFormID(), race->GetFormEditorID(), same->GetFormEditorID(), same->GetFormID());
                part = same;
            }
            if (type == RE::BGSHeadPart::HeadPartType::kFace || type == RE::BGSHeadPart::HeadPartType::kEyes ||
                type == RE::BGSHeadPart::HeadPartType::kHair || type == RE::BGSHeadPart::HeadPartType::kFacialHair ||
                type == RE::BGSHeadPart::HeadPartType::kEyebrows || type == RE::BGSHeadPart::HeadPartType::kScar) {
                // The old part's extra
                // parts were erased from 'current' INSIDE erase_if over 'current' (out of bounds) - now collected first, one erase
                std::vector<RE::BGSHeadPart*> gone;
                for (auto old : current) {
                    // a preset can name two scars: only the one it does not name goes (the menu put its list's first one on)
                    if (old->type.get() == type && !old->IsExtraPart() && !(type == RE::BGSHeadPart::HeadPartType::kScar && has(named, old))) {
                        gone.push_back(old);
                        for (auto extra : old->extraParts) {
                            if (extra) {
                                gone.push_back(extra);
                            }
                        }
                    }
                }
                std::erase_if(current, [&](RE::BGSHeadPart* a_old) { return has(gone, a_old); });
            }
            front.push_back(part);
            for (auto extra : part->extraParts) {
                if (extra && !has(current, extra) && !has(front, extra)) {
                    front.push_back(extra);
                }
            }
            logger::info("RealMenu: preset part {} ({:08X}, type {}, {} extra) put back on {} (skee skipped it)",
                part->GetFormEditorID(), part->GetFormID(), static_cast<int>(type), part->extraParts.size(),
                session ? "the NPC" : "the player");
        }
        if (session) {
            ListFittedParts(base);  // the preset may have brought a fitted head: the menu lists its eyes and brows from now on
        }
        // The player: head parts whose own mesh can't change shape use the preset's extracted ones, like on an NPC
        // (a look file of a race switch names none: what is on stays)
        const bool meshes = !session && a_path.find("SRMNPC_Switch_") == std::string::npos && SetPresetMeshes(base, MeshesFrom(root), "preset on the player");
        if (FittedFaceOn(base)) {
            OwnEyeMeshes(base);  // the menu loads the lashes anew with every other eye: from the preset's mesh, known only now
        }
        if (front.empty()) {
            return meshes;
        }
        front.insert(front.end(), current.begin(), current.end());
        if (front.size() > 127) {
            logger::warn("RealMenu: preset parts not put back - {} head parts are too many", front.size());
            return false;
        }
        auto parts = RE::calloc<RE::BGSHeadPart*>(front.size());  // the old array is left alone (a few bytes)
        std::copy(front.begin(), front.end(), parts);
        base->headParts = parts;
        base->numHeadParts = static_cast<std::int8_t>(front.size());
        if (!session) {
            return true;  // the player: her save keeps it
        }
        for (auto part : front) {
            HeadPartChanged(base, part);  // Done saves it into her preset (g_partsChanged)
        }
        SyncFaceLater();  // her parts into skee's preset in memory too
        return true;
    }

    // What an NPC replacer has only in its baked FaceGen files - texture paths, eye glow, face shape, face colours with
    // their makeup - as this session uses it. RaceMenu's preset format has no place for it, so a preset saved from a
    // replacer looked different on any other NPC. Set 0 = the NPC's own; each loaded preset starts a new one. The
    // session's look files (race switch, undo) name their set ('srmnpcLookSet'), so going back brings the right one.
    struct LookSet
    {
        std::optional<ShapeKeep>     shape;
        std::optional<BakedTextures> textures;
        RE::FormID                   texturesBase = 0;
        nlohmann::ordered_json       tint;  // BakedTint::Saved
        RaceSwitch::BodySkin         skin;    // body skin + extra pieces (horns) that came with a preset
        std::optional<float>         height;  // NPC height that came with a preset
        bool                         extras = false;  // g_setExtras
        PartMeshes                   meshes;          // head part meshes that came with a preset
    };

    std::vector<LookSet> g_lookSets;  // main thread; the current one's data is in the globals, its entry is filled on leaving

    // A new session: only the NPC's own set.
    void ResetLookSets()
    {
        g_lookSets.assign(1, LookSet{});
        g_lookSet = 0;
        g_setExtras = false;
    }

    // The current set's data kept in its entry.
    void KeepLookSet()
    {
        if (const auto i = static_cast<std::size_t>(g_lookSet.load()); i < g_lookSets.size()) {
            auto npc = SessionNpc();
            auto base = npc ? npc->GetActorBase() : nullptr;
            g_lookSets[i] = LookSet{ g_shape, g_bakedTex, g_bakedTexBase, BakedTint::Saved(), RaceSwitch::PresetSkin(base), RaceSwitch::PresetHeight(base),
                g_setExtras.load(), PresetMeshes(base) };
        }
    }

    // A body skin + its extra pieces into a preset / look file (nothing: the fields taken out).
    void SkinInto(nlohmann::ordered_json& a_root, const RaceSwitch::BodySkin& a_skin)
    {
        const auto key = a_skin.raceSkin ? std::string("race") : FormKey(a_skin.skin);
        if (key.empty()) {
            a_root.erase(kSkin);
        } else {
            a_root[kSkin] = key;
        }
        if (const auto race = a_skin.race ? FormKey(RE::TESForm::LookupByID<RE::TESRace>(a_skin.race)) : std::string(); !race.empty()) {
            a_root[kSkinRace] = race;
        } else {
            a_root.erase(kSkinRace);
        }
        auto pieces = nlohmann::ordered_json::array();
        for (auto piece : a_skin.pieces) {
            if (auto id = FormKey(piece); !id.empty()) {
                pieces.push_back(std::move(id));
            }
        }
        if (pieces.empty()) {
            a_root.erase(kSkinPieces);
        } else {
            a_root[kSkinPieces] = std::move(pieces);
        }
    }

    // ... and back; what comes from a plugin that is not installed is left out.
    RaceSwitch::BodySkin SkinFrom(const nlohmann::ordered_json& a_look)
    {
        RaceSwitch::BodySkin out;
        if (!a_look.is_object()) {
            return out;
        }
        if (a_look.contains(kSkin) && a_look[kSkin].is_string()) {
            const auto key = a_look[kSkin].get<std::string>();
            out.raceSkin = key == "race";
            out.skin = out.raceSkin ? nullptr : FormOfKey<RE::TESObjectARMO>(key);
            if (!out.raceSkin && !out.skin) {
                logger::info("RealMenu: body skin {} not found (its plugin is not installed) - the NPC keeps its own", key);
            }
        }
        if (a_look.contains(kSkinRace) && a_look[kSkinRace].is_string()) {
            if (auto race = FormOfKey<RE::TESRace>(a_look[kSkinRace].get<std::string>())) {
                out.race = race->GetFormID();
            }
        }
        if (a_look.contains(kSkinPieces) && a_look[kSkinPieces].is_array()) {
            for (const auto& key : a_look[kSkinPieces]) {
                if (!key.is_string()) {
                    continue;
                }
                if (auto piece = FormOfKey<RE::TESObjectARMA>(key.get<std::string>())) {
                    out.pieces.push_back(piece);
                } else {
                    logger::info("RealMenu: extra skin piece {} not found (its plugin is not installed) - left out", key.get<std::string>());
                }
            }
        }
        return out;
    }

    // The session NPC's body skin changed to a preset's, its body rebuilt if that changes anything.
    void UseSkin(RE::Actor* a_npc, const RaceSwitch::BodySkin& a_skin, std::string_view a_why)
    {
        if (RaceSwitch::SetPresetSkin(a_npc->GetActorBase(), a_npc->GetRace(), a_skin, a_why)) {
            RebuildLater("body skin", false);
        }
    }

    // The NPC height that makes a_npc as tall as the NPC a preset was saved on (none: the preset has no size).
    std::optional<float> HeightFrom(RE::Actor* a_npc, const nlohmann::ordered_json& a_preset)
    {
        auto        base = a_npc->GetActorBase();
        const float now = a_npc->GetBaseHeight();
        if (!base || !a_preset.contains(kSize) || !a_preset[kSize].is_number() || now <= 0.0f || base->height <= 0.0f) {
            return std::nullopt;
        }
        const float want = a_preset[kSize].get<float>();
        return want > 0.0f ? std::optional(base->height * want / now) : std::nullopt;
    }

    // BakedTint on a_saved's colours file for the session's colour list (none: the game's own render), face drawn again.
    void UseBakedTint(RE::Actor* a_npc, const nlohmann::ordered_json& a_saved)
    {
        if (a_saved.is_object()) {
            REL::Relocation<void* (*)(void*)> listOf{ Addr::Game(kTintListOf) };
            BakedTint::Begin(a_npc, listOf(g_shadow + TintListOffset()), *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth)),
                *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight)), a_saved);
        } else {
            BakedTint::Drop();
        }
        g_tintListDirty = true;
        WatchLiveTint();
        ApplyBodyTint(a_npc);
    }

    // The face a_actor shows now into a preset (a_root): every head part's finished shape in head bone space. Returns the vertices.
    std::size_t ShownShapeInto(nlohmann::ordered_json& a_root, RE::Actor* a_actor, const std::string& a_race)
    {
        auto                                 base = a_actor->GetActorBase();
        std::unordered_map<std::string, int> types;
        for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
            if (auto part = base->headParts[i]; part && part->GetFormEditorID() && *part->GetFormEditorID()) {
                types[part->GetFormEditorID()] = static_cast<int>(part->type.underlying());
            }
        }
        auto        parts = nlohmann::ordered_json::object();
        std::size_t vertices = 0;
        for (const auto& [name, shape] : FodShapes(a_actor)) {
            auto t = types.find(name);
            if (t == types.end() && g_fittedLashes && g_fittedLashes->GetFormEditorID() && name == g_fittedLashes->GetFormEditorID()) {
                t = types.emplace(name, static_cast<int>(g_fittedLashes->type.underlying())).first;  // on the face with the picked eyes, not on the record
            }
            if (t == types.end() || t->second == static_cast<int>(RE::BGSHeadPart::HeadPartType::kHair)) {
                continue;
            }
            const auto&        place = shape.hasBind ? shape.bind : shape.local;
            std::vector<float> numbers;
            numbers.reserve(shape.verts.size() * 3);
            for (const auto& v : shape.verts) {
                const auto p = place * v;
                numbers.insert(numbers.end(), { p.x, p.y, p.z });
            }
            vertices += shape.verts.size();
            parts[name] = { { "type", t->second }, { "bound", shape.hasBind }, { "shape", util::PackNumbers(numbers) } };
        }
        a_root["srmnpcLook"] = { { "race", a_race }, { "female", base->IsFemale() }, { "parts", std::move(parts) } };
        return vertices;
    }

    // Save Preset in a session: the replacer data of the look shown now into the preset (a_root). The face shape is every
    // head part's finished shape in head bone space - the loading NPC works out the difference to its own build of it.
    void ReplacerLookInto(nlohmann::ordered_json& a_root)
    {
        auto npc = SessionNpc();
        auto base = npc ? npc->GetActorBase() : nullptr;
        auto race = npc ? npc->GetRace() : nullptr;
        if (!base || !race || !race->GetFormEditorID() || IsErinRace(race)) {
            return;  // ErinRace makes its actors' head parts itself
        }
        const std::string eid = race->GetFormEditorID();
        const bool        female = base->IsFemale();
        const auto        vertices = ShownShapeInto(a_root, npc.get(), eid);
        const bool textures = g_bakedTex && g_bakedTexBase == base->GetFormID() && g_bakedTex->race == eid && g_bakedTex->female == female;
        if (textures) {
            a_root["srmnpcBakedTextures"] = BakedTexturesJson();
        }
        const auto tint = BakedTint::Saved();
        const bool colours = tint.is_object() && tint.value("race", std::string()) == eid && tint.value("female", false) == female;
        if (colours) {
            a_root["srmnpcBakedTint"] = tint;
        }
        // its body skin (a replacer's body matches its face) and pieces of it (Cubbi's horns) - skee's save has no place for them
        const auto skin = RaceSwitch::ShownSkin(npc.get());
        const auto extra = skin.pieces.size();
        SkinInto(a_root, skin);
        MeshesInto(a_root, HeadMeshes(base));  // parts whose real shape is only in its baked FaceGen head
        if (SkinHorns::Hidden(base)) {
            a_root[kHornsOff] = true;
        }
        a_root[kSize] = npc->GetBaseHeight();
        logger::info("RealMenu: replacer data written into the preset: face shape of {} head part(s) ({} vertices), baked textures {}, baked face colours {}, "
                     "body skin {}, {} extra skin piece(s), size {:.3f}",
            a_root["srmnpcLook"]["parts"].size(), vertices, textures ? "yes" : "none", colours ? "yes" : "none", a_root.value(kSkin, std::string("-")), extra, npc->GetBaseHeight());
    }

    // Main thread, after a preset / session look file was loaded on the session NPC (a_path as RaceMenu gave it): its
    // replacer data goes on. A look file of this session: the set it was saved with. A preset: its own data as a new set
    // (none in it: the NPC's own stays, another preset's goes). Kept at Done like the NPC's own (SaveLook, ShapeAtDone).
    void ReplacerLookFrom(const std::string& a_path)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = npc ? npc->GetActorBase() : nullptr;
        auto race = npc ? npc->GetRace() : nullptr;
        if (!base || !race || !race->GetFormEditorID() || g_lookSets.empty() || !g_shadow) {
            return;
        }
        nlohmann::ordered_json root;
        for (const auto& file : { std::filesystem::path("Data") / PathOf(a_path), PathOf(a_path) }) {
            if (std::ifstream in(file); in) {
                root = nlohmann::ordered_json::parse(in, nullptr, false);
                break;
            }
        }
        if (!root.is_object()) {
            return;
        }
        try {
            if (IsTempLookFile(a_path)) {
                const int want = root.value("srmnpcLookSet", 0);
                if (want == g_lookSet.load() || want < 0 || static_cast<std::size_t>(want) >= g_lookSets.size()) {
                    return;
                }
                KeepLookSet();
                g_lookSet = want;
                const auto set = g_lookSets[static_cast<std::size_t>(want)];
                g_shape = set.shape;
                g_bakedTex = set.textures;
                g_bakedTexBase = set.texturesBase;
                g_setExtras = set.extras;
                UseBakedTint(npc.get(), set.tint);
                SetPresetMeshes(base, set.meshes, "look put back");  // before the rebuilds of the look's load
                UseSkin(npc.get(), set.skin, "look put back");
                RaceSwitch::SetPresetHeight(npc.get(), set.height, "look put back");
                PartTexturesLater(npc->GetHandle(), 50);
                logger::info("RealMenu: look put back - {} baked textures / face shape again", want == 0 ? "its own" : "the loaded preset's");
                return;
            }
            const bool has = root.contains("srmnpcLook") && root["srmnpcLook"].is_object();
            if (!has && g_lookSet.load() == 0) {
                return;  // a normal preset on its own data, as before
            }
            if (has && g_ownPreset.empty() && g_lfPreset.empty()) {
                logger::info("RealMenu: the preset has replacer data - not used: no look file is possible for {}", npc->GetDisplayFullName());
                return;
            }
            const std::string eid = race->GetFormEditorID();
            const bool        female = base->IsFemale();
            const bool        fits = has && root["srmnpcLook"].value("female", false) == female && !IsErinRace(race);
            KeepLookSet();
            g_lookSets.emplace_back();
            g_lookSet = static_cast<int>(g_lookSets.size()) - 1;
            g_shape.reset();
            g_bakedTex.reset();
            g_bakedTexBase = 0;
            g_setExtras = fits;
            if (SetPresetMeshes(base, fits ? MeshesFrom(root) : PartMeshes{}, "preset loaded")) {
                RebuildLater("head part meshes", false);
            }
            UseSkin(npc.get(), fits ? SkinFrom(root) : RaceSwitch::BodySkin{}, "preset loaded");
            RaceSwitch::SetPresetHeight(npc.get(), fits ? HeightFrom(npc.get(), root) : std::nullopt, "preset loaded");
            if (fits) {
                SkinHorns::Hide(base, root.contains(kHornsOff));
            }
            if (!fits) {
                UseBakedTint(npc.get(), nullptr);
                logger::info("RealMenu: preset loaded - {}", has ? "its replacer data is for the other sex (or it is an Erin race): not used" :
                                                                   "no replacer data in it: the last preset's is off");
                return;
            }
            const auto& look = root["srmnpcLook"];
            if (root.contains("srmnpcBakedTextures")) {
                g_bakedTex = BakedTexturesOfLook(root, base);
                if (g_bakedTex) {
                    g_bakedTex->race = eid;  // used on the race it is loaded on
                    g_bakedTexBase = base->GetFormID();
                }
            }
            ShapeKeep keep;
            keep.base = base;
            keep.actor = npc->GetHandle();
            keep.race = race->GetFormID();
            keep.female = female;
            keep.notBefore = std::chrono::steady_clock::now() + std::chrono::milliseconds(700);  // RaceMenu rebuilds it at ~0.5 s
            if (look.contains("parts") && look["parts"].is_object()) {
                for (const auto& [name, part] : look["parts"].items()) {
                    if (!part.is_object() || !part.contains("shape") || !part["shape"].is_string()) {
                        continue;
                    }
                    const auto numbers = util::UnpackNumbers(part["shape"].get_ref<const std::string&>());
                    if (numbers.empty() || numbers.size() % 3 != 0) {
                        continue;
                    }
                    FodShape shape;  // already in head bone space (else the face node's): no transform of its own
                    shape.hasBind = part.value("bound", false);
                    shape.verts.reserve(numbers.size() / 3);
                    for (std::size_t i = 0; i < numbers.size(); i += 3) {
                        shape.verts.emplace_back(numbers[i], numbers[i + 1], numbers[i + 2]);
                    }
                    keep.bakedTypes[name] = part.value("type", 0);
                    keep.baked.emplace(name, std::move(shape));
                }
            }
            const auto shapes = keep.baked.size();
            if (shapes) {
                g_shape = std::move(keep);
                ShapeLater(720, []() { ShapeAfterRuntimeBuild(30); });
            }
            nlohmann::ordered_json tint;
            if (root.contains("srmnpcBakedTint") && root["srmnpcBakedTint"].is_object()) {
                tint = root["srmnpcBakedTint"];
                tint["race"] = eid;
            }
            UseBakedTint(npc.get(), tint);
            PartTexturesLater(npc->GetHandle(), 50);
            logger::info("RealMenu: replacer data of the preset (saved on {}) goes on {} ({}): baked textures {}, glow {}, face shape of {} head part(s), "
                         "baked face colours {}",
                look.value("race", std::string("?")), npc->GetDisplayFullName(), eid, g_bakedTex ? g_bakedTex->shapes.size() : 0,
                g_bakedTex ? g_bakedTex->glows.size() : 0, shapes, tint.is_object() ? "yes" : "none");
        } catch (const std::exception& e) {
            logger::warn("RealMenu: replacer data of {} not used - {}", a_path, e.what());
        }
    }

    // After its own look went on - the body colour Done matched to its colours file ('srmnpcBodyColor') back on
    // (skee's load gave it the Skin Tone's). Main thread.
    void BodyColorFromLook(RE::Actor* a_npc, const std::string& a_name)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        try {
            const auto  look = LookCache::Read(PresetJslot(a_name));
            const auto& root = look->root;
            if (!root.is_object() || !root.contains("srmnpcBodyColor") || !root["srmnpcBodyColor"].is_string()) {
                return;
            }
            const auto rgb = static_cast<std::uint32_t>(std::stoul(root["srmnpcBodyColor"].get<std::string>(), nullptr, 16));
            base->bodyTintColor.red = static_cast<std::uint8_t>(rgb >> 16);
            base->bodyTintColor.green = static_cast<std::uint8_t>(rgb >> 8);
            base->bodyTintColor.blue = static_cast<std::uint8_t>(rgb);
            a_npc->UpdateSkinColor();
            logger::info("RealMenu: {} - body colour {:06X} from its look (matched to its colours file)", a_npc->GetDisplayFullName(), rgb);
        } catch (const std::exception&) {
        }
    }

    // Her own preset put on her like Lazy Followers does (CharGen.LoadCharacterEx, flags 0 = face): skee maps
    // it to her base (its .dds on every head build), sets her body colour from its Skin Tone and rebuilds her head.
    // Papyrus not ready yet (loading screen): tried again every 2 s, up to 15 times.
    // a_rebuild = the actor is rebuilt once the look is on (its sex / race was just put back: skee's load sets
    // the new race + sex's head parts on the record, they only show after a rebuild).
    // Main thread: the FOD block of a_actor's face shape (null if none) - another block = its head was built again.
    const void* FaceFod(RE::Actor* a_actor)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        auto node = a_actor ? a_actor->GetFaceNode() : nullptr;
        auto face = base ? base->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kFace) : nullptr;
        auto obj = node && face && !face->formEditorID.empty() ? node->GetObjectByName(face->formEditorID) : nullptr;
        auto geo = obj ? obj->AsGeometry() : nullptr;
        return geo ? geo->GetExtraData("FOD") : nullptr;
    }

    // Main thread, 1.5 s after its look's load: a look made for a runtime head (not marked for its baked head) whose
    // head was not built again (same face FOD block as before the load - e.g. its baked head from the save load) gets
    // its head rebuilt once. Else the look's sculpt (baked - runtime shape) went onto the baked head = shape twice.
    void RebuildIfHeadKept(RE::ActorHandle a_actor, const void* a_fodBefore, const std::string& a_name)
    {
        std::thread([a_actor, a_fodBefore, a_name]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            SKSE::GetTaskInterface()->AddTask([a_actor, a_fodBefore, a_name]() {
                auto actor = a_actor.get();
                auto base = actor ? actor->GetActorBase() : nullptr;
                if (!actor || !base || g_active || !actor->Is3DLoaded() || !a_fodBefore || FaceFod(actor.get()) != a_fodBefore ||
                    BakedHeadWanted(base)) {
                    return;
                }
                logger::info("RealMenu: {} - its head was not built again for its look {} (its old head kept, e.g. the baked one from a "
                             "save load) - rebuilt once so the look's face shape goes on the head it was made for",
                    actor->GetDisplayFullName(), a_name);
                actor->DoReset3D(true);
            });
        }).detach();
    }

    // Any thread, skee's load of its look is through: its Erin extra preset (a_text) handed to ErinRace, then one rebuild,
    // which shows it. 0.3 s apart: skee's own head build of the load first, ErinRace's setup of the preset next.
    void ErinPresetAfterLoad(RE::ActorHandle a_actor, const std::string& a_text, const std::string& a_why)
    {
        ShapeLater(300, [a_actor, a_text, a_why]() {
            auto actor = a_actor.get();
            // ErinRace's re-check waits for its blink threads, which stand still while time does (this mod's window, a menu):
            // both would wait for each other for good
            auto ui = RE::UI::GetSingleton();
            auto main = RE::Main::GetSingleton();
            if (actor && !g_active && ((ui && ui->GameIsPaused()) || (main && main->freezeTime))) {
                ErinPresetAfterLoad(a_actor, a_text, a_why);
                return;
            }
            if (!actor || g_active || !RaceSwitch::LoadErinText(actor.get(), a_text, a_why)) {
                if (actor) {
                    logger::info("RealMenu: {} - its Erin extra preset not put on ({})", actor->GetDisplayFullName(),
                        g_active ? "RaceMenu is open" : "not on an Erin race, no 3D or ErinRace not there");
                }
                return;
            }
            ShapeLater(300, [a_actor]() {
                if (auto npc = a_actor.get(); npc && !g_active && npc->Is3DLoaded()) {
                    npc->DoReset3D(true);
                    PartTexturesLater(a_actor, 1000);
                    logger::info("RealMenu: {} rebuilt with its Erin extra preset", npc->GetDisplayFullName());
                }
            });
        });
    }

    // After Reset Lazy Follower: the follower's whole Erin preset (eyes, hair size, tints), as Lazy Followers puts it on at each
    // load. The reset itself loads only the skin of it, before the actor's 3D is built once more; this comes after that:
    // a_ticks half seconds with the 3D there and time running.
    void ErinPresetAfterReset(RE::ActorHandle a_actor, const std::string& a_preset, int a_ticks)
    {
        ShapeLater(500, [a_actor, a_preset, a_ticks]() {
            auto actor = a_actor.get();
            if (!actor || g_active || LfErinPreset(actor.get()) != a_preset) {
                logger::info("RealMenu: Reset Lazy Follower - Erin preset {} not put on ({})", a_preset,
                    !actor ? "the follower is gone" : g_active ? "RaceMenu is open" : "it has another one now");
                return;
            }
            auto       ui = RE::UI::GetSingleton();
            auto       main = RE::Main::GetSingleton();
            const bool still = (ui && ui->GameIsPaused()) || (main && main->freezeTime) || !actor->Is3DLoaded();
            if (still || a_ticks > 1) {
                ErinPresetAfterReset(a_actor, a_preset, still ? a_ticks : a_ticks - 1);
                return;
            }
            std::string text;
            if (!ReadFile(PresetPath(a_preset), text) || text.empty()) {
                logger::warn("RealMenu: Reset Lazy Follower - Erin preset {} could not be read, only its skin is back", a_preset);
                return;
            }
            ErinPresetAfterLoad(a_actor, text, "Reset Lazy Follower");
        });
    }

    // The look has face / body paint (skee needs its paint shapes on the NPC).
    bool HasPaints(const std::string& a_name)
    {
        return LookCache::Read(PresetJslot(a_name))->text.find("Ovl") != std::string::npos;
    }

    // The head parts a look file lists.
    std::vector<RE::BGSHeadPart*> LookParts(const std::string& a_name)
    {
        std::vector<RE::BGSHeadPart*> out;
        try {
            const auto  look = LookCache::Read(PresetJslot(a_name));
            const auto& root = look->root;
            if (root.is_object() && root.contains("headParts") && root["headParts"].is_array()) {
                for (const auto& entry : root["headParts"]) {
                    if (auto part = PresetPart(entry)) {
                        out.push_back(part);
                    }
                }
            }
        } catch (const std::exception& e) {
            logger::warn("RealMenu: head parts of {} not read - {}", a_name, e.what());
        }
        return out;
    }

    void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why, int a_try, bool a_rebuild)
    {
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownLookApplied.insert(a_name);
        }
        DetachTemplateFace(a_npc, "its own look goes on");
        PrepareBakedHair(a_npc);  // before the load's runtime head build  // 0.4.215: a template face is the template's again after a load
        // Why: Delphine in a new game had no face paint though its look file has Face [Ovl0].
        // Skee's overlay set lives in the save's co-save - a new game / older save has no paint shapes for her. Added
        // before the preset load, whose rebuild then installs them with her paint overrides.
        if (HasPaints(a_name)) {
            AddSkeeOverlays(a_npc);
        }
        const std::string why(a_why);
        DropShiftedSculpt(PresetJslot(a_name), a_name);
        // Its parts before the load (parts the load drops go back on after it; not after a sex / race put-back)
        std::vector<RE::BGSHeadPart*> before;
        if (GlobalLooks::NeedsBody(a_name)) {  // the save has another look on it: that one's beard / scar must not come back
            before = LookParts(a_name);
        } else if (auto base = a_npc->GetActorBase(); base && base->headParts && !a_rebuild) {
            before.assign(base->headParts, base->headParts + std::max<std::int8_t>(0, base->numHeadParts));
        }
        KeepEmptyFacialPart(a_npc->GetActorBase(), a_name, before);  // no ears picked: they stay off
        OwnFaceData(a_npc->GetActorBase());
        const void*       fodBefore = FaceFod(a_npc);
        // Its Erin extra preset goes on after skee's load: that sets the actor's race again, and ErinRace takes the actor for
        // no Erin before it (and drops the preset's skin). Right after Done ErinRace still has it.
        const std::string erin = why.starts_with("made at Done") ? std::string() : ErinTextOf(a_name);
        const bool        ok = Papyrus::GameReady() &&
                        Papyrus::CallStatic("CharGen", "LoadCharacterEx", [a_name, why, a_rebuild, erin, before, fodBefore, handle = a_npc->GetHandle()](const Papyrus::Variable& a_v) {
                            logger::info("RealMenu: own look {} put on it ({}) - CharGen.LoadCharacterEx returned {}", a_name, why,
                                a_v.IsBool() ? (a_v.GetBool() ? "true" : "false") : "?");
                            {
                                std::lock_guard lock(g_ownLookLock);
                                g_ownLookDone.insert(a_name);
                            }
                            if (auto actor = handle.get()) {
                                bool skin = false;  // its body skin changed with this look
                                {
                                    std::lock_guard lock(g_ownLookLock);
                                    skin = g_skinRebuild.erase(actor->GetFormID()) > 0;
                                }
                                if (a_rebuild) {  // before is empty here unless it is the look's own list (LookParts)
                                    PutBackLostParts(actor->GetActorBase(), before);
                                }
                                if (a_rebuild && actor->Is3DLoaded()) {
                                    logger::info("RealMenu: {} rebuilt with its look's sex / race head parts", actor->GetDisplayFullName());
                                    actor->DoReset3D(true);
                                } else if ((PutBackLostParts(actor->GetActorBase(), before) > 0 || skin) && actor->Is3DLoaded()) {
                                    actor->DoReset3D(true);  // its hair, horns (etc.) shown again
                                }
                                // this
                                // callback runs on the Papyrus VM thread - the skin colour update is 3D work, so it goes to
                                // the main thread
                                SKSE::GetTaskInterface()->AddTask([handle = actor->GetHandle(), a_name]() {
                                    if (auto a = handle.get()) {
                                        PutLookHairColor(a.get(), a_name);  // again: skee's load may have made its head data
                                        HairOnBakedHead(handle, 15);        // the look is only another colour: its own head stays on
                                        if (FaceSetOff(a->GetActorBase(), a->GetRace(), "after its look's load") && a->Is3DLoaded()) {
                                            a->DoReset3D(true);  // the look file put the old race's set back on
                                        }
                                        BodyColorFromLook(a.get(), a_name);
                                        HairPos::LookIsOn(a.get());
                                    }
                                });
                                if (!erin.empty()) {
                                    ErinPresetAfterLoad(actor->GetHandle(), erin, why);
                                }
                                ReapplyPaintsLater(actor.get());  // the preset recoloured her skin + paints
                                if (SkinTrace::On()) {
                                    SkinTrace::Dump3DLater(actor->GetHandle(), "8 s after its look went on", 8000);
                                }
                                PartTexturesLater(actor->GetHandle(), 1000);  // after skee's head rebuild
                                if (!a_rebuild) {
                                    RebuildIfHeadKept(actor->GetHandle(), fodBefore, a_name);
                                }
                            }
                            // LookGuard: the look counts as on once its head rebuild and part textures had time to run
                            std::thread([a_name]() {
                                std::this_thread::sleep_for(std::chrono::seconds(3));
                                LookGuard::Finished(a_name);
                            }).detach();
                        // Flags 0 = face only - her jslot's paint /
                        // skin overrides were never put on (a normal save had them in skee's co-save). 1 = overrides,
                        // 8 = skin overrides (skee ApplyTypes); body morphs / transforms stay as they are.
                        }, a_npc, a_npc->GetRace(), RE::BSFixedString(LookFiles::SkeeName(a_name)), std::int32_t(1 | 8));
        if (ok) {
            return;
        }
        if (a_try >= 15) {
            std::lock_guard lock(g_ownLookLock);
            g_ownLookApplied.erase(a_name);  // her next 3D load tries again
            logger::warn("RealMenu: own look {} - CharGen.LoadCharacterEx could not be called in 30 s", a_name);
            LookGuard::Finished(a_name, false);
            return;
        }
        std::thread([handle = a_npc->GetHandle(), a_name, why, a_try, a_rebuild]() {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            SKSE::GetTaskInterface()->AddTask([handle, a_name, why, a_try, a_rebuild]() {
                auto npc = handle.get();
                if (!npc || g_active) {
                    std::lock_guard lock(g_ownLookLock);
                    g_ownLookApplied.erase(a_name);
                    LookGuard::Finished(a_name, false);
                    return;
                }
                ApplyOwnLook(npc.get(), a_name, why, a_try + 1, a_rebuild);
            });
        }).detach();
    }

    // An NPC's race-overlay head part list (left by TESNPC::SetRace on a race change) erased through the game's
    // setter - while it has parts, the head build uses them, not the record's own head parts. 0.4.280: shared with
    // the own look's sex / race put-back.
    void EraseOverlayParts(RE::TESNPC* a_npc, std::string_view a_who)
    {
        if (const auto overlays = a_npc ? a_npc->GetNumBaseOverlays() : 0; overlays > 0) {
            const auto at = Addr::Game(kSetBaseOverlays);
            const auto bytes = Hex(Addr::Expect(kSetBaseOverlays, kSetBaseOverlaysBytes));
            if (Addr::Supported() && std::memcmp(reinterpret_cast<const void*>(at), bytes.data(), bytes.size()) == 0) {
                REL::Relocation<void (*)(RE::TESNPC*, RE::BGSHeadPart**, std::uint32_t)> setOverlays{ at };
                setOverlays(a_npc, nullptr, 0);
                logger::info("RealMenu: {} [{:08X}] - its race-overlay head part list ({} parts, left by a race change) erased: {} now",
                    a_who, a_npc->GetFormID(), overlays, a_npc->GetNumBaseOverlays());
            } else {
                logger::warn("RealMenu: {} - its race-overlay head part list ({} parts) not erased: the game's setter is not as expected",
                    a_who, overlays);
            }
        }
    }

    // Empty entries taken out of that list. ErinRace reads it on its own threads without a check: an empty one crashed the game
    // on Skyrim 1.7.104 (as Lazy Followers NG does for its followers). Main thread. Returns how many there were.
    std::size_t DropEmptyOverlayParts(RE::TESNPC* a_npc)
    {
        const auto count = a_npc && a_npc->HasOverlays() ? a_npc->GetNumBaseOverlays() : 0;
        auto       parts = count > 0 && count <= 256 ? a_npc->GetBaseOverlays() : nullptr;
        if (!parts) {
            return 0;
        }
        std::vector<RE::BGSHeadPart*> kept;
        std::copy_if(parts, parts + count, std::back_inserter(kept), [](auto* a_part) { return a_part != nullptr; });
        if (kept.size() == count || kept.empty()) {
            return 0;
        }
        const auto at = Addr::Game(kSetBaseOverlays);
        const auto bytes = Hex(Addr::Expect(kSetBaseOverlays, kSetBaseOverlaysBytes));
        if (!Addr::Supported() || std::memcmp(reinterpret_cast<const void*>(at), bytes.data(), bytes.size()) != 0) {
            return 0;
        }
        REL::Relocation<void (*)(RE::TESNPC*, RE::BGSHeadPart**, std::uint32_t)> setOverlays{ at };
        setOverlays(a_npc, kept.data(), static_cast<std::uint32_t>(kept.size()));  // the game copies the array
        return count - kept.size();
    }

    // 0.5.44 (user screenshot 2026-12-05: Delphine reset from male -> female body + head, but big hands / feet and the
    // male idle): a sex change outside the menu kept the old sex's skeleton - our rebuild (DoReset3D) remakes head /
    // body / parts on the loaded skeleton. The menu's ChangeSex (952380) asks the game for a new skeleton with
    // 711AC0(process, 0x20) = AIProcess::Set3DUpdateFlag(kSkeleton) (verified: middleHigh +0x311 |= flag), done at
    // the actor's next update. Same call here. Main thread.
    // 0.5.6 (user video 2026-12-06 02-11-54, crash-2026-12-06-02-13-19: Reset NPC on Balgruuf ON HIS THRONE -> crash in
    // his physics character controller, Character update 37348+0x1279, the moment the new skeleton was built): the menu
    // always stands an actor up first (StandUp, 0.4.246); outside it a seated / sleeping / furniture actor got its
    // skeleton rebuilt in place. Now it is taken out of the furniture first and the skeleton is asked for 1 s later,
    // only if it is standing then (else skipped: its next 3D load builds the right one).
    void NewSkeletonForSex(RE::Actor* a_actor, std::string_view a_why)
    {
        auto process = a_actor ? a_actor->GetActorRuntimeData().currentProcess : nullptr;
        if (!process || !process->middleHigh) {
            return;  // not loaded: its next 3D load builds the right skeleton anyway
        }
        auto ask = [why = std::string(a_why)](RE::Actor* a_npc) {
            auto proc = a_npc->GetActorRuntimeData().currentProcess;
            if (!proc || !proc->middleHigh) {
                return;
            }
            if (a_npc->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
                logger::info("RealMenu: {} - still seated / in furniture, no new skeleton now ({}; its next 3D load builds it)",
                    a_npc->GetDisplayFullName(), why);
                return;
            }
            proc->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kSkeleton);
            logger::info("RealMenu: {} - a new skeleton asked for ({}: the sex changed outside the menu)", a_npc->GetDisplayFullName(), why);
        };
        const auto state = a_actor->AsActorState()->GetSitSleepState();
        if (state == RE::SIT_SLEEP_STATE::kNormal) {
            ask(a_actor);
            return;
        }
        a_actor->StopInteractingQuick(true);
        logger::info("RealMenu: {} was seated / sleeping / in furniture (state {}) - stood up, new skeleton in 1 s", a_actor->GetDisplayFullName(),
            static_cast<int>(state));
        std::thread([handle = a_actor->GetHandle(), ask]() {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            SKSE::GetTaskInterface()->AddTask([handle, ask]() {
                if (auto npc = handle.get()) {
                    ask(npc.get());
                }
            });
        }).detach();
    }

    // 0.4.280 (user 2026-12-03, Sven M -> F, new game with 'Keep Modified NPC into a New Save': female look on the male
    // plugin Sven): a look file has no sex / race (skee's format) - the change was only in the old save. Done writes
    // 'srmnpcSexRace' {female, race}; here the actor gets that sex + race back (kept in the save) when it has another.
    // Main thread. True if anything changed. Files from before 0.4.280 have no field: nothing changes.
    bool PutLookSexRace(RE::Actor* a_npc, const std::string& a_name)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base) {
            return false;
        }
        bool               female = false;
        RE::TESRace*       race = nullptr;
        RE::BGSTextureSet* faceSet = nullptr;
        try {
            const auto  look = LookCache::Read(PresetJslot(a_name));
            const auto& root = look->root;
            if (!root.is_object() || !root.contains("srmnpcSexRace") || !root["srmnpcSexRace"].is_object()) {
                return false;
            }
            const auto& m = root["srmnpcSexRace"];
            female = m.value("female", false);
            race = FormOfKey<RE::TESRace>(m.value("race", std::string()));
            if (root.contains("actor") && root["actor"].is_object()) {
                faceSet = FormOfKey<RE::BGSTextureSet>(root["actor"].value("headTexture", std::string()));
            }
        } catch (const std::exception&) {
            return false;
        }
        bool changed = false;
        if (base->IsFemale() != female) {
            logger::info("RealMenu: {} [{:08X}] - own look {} was made {}: sex {} -> {}", a_npc->GetDisplayFullName(), a_npc->GetFormID(),
                a_name, female ? "female" : "male", base->IsFemale() ? "female" : "male", female ? "female" : "male");
            if (female) {
                base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
            } else {
                base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
            }
            base->AddChange(RE::TESNPC::ChangeFlags::kGender);
            NewSkeletonForSex(a_npc, "own look");
            changed = true;
        }
        if (race && a_npc->GetRace() != race) {
            logger::info("RealMenu: {} [{:08X}] - own look {} was made on {}: race {} -> {}", a_npc->GetDisplayFullName(), a_npc->GetFormID(),
                a_name, race->GetFormEditorID(), a_npc->GetRace() ? a_npc->GetRace()->GetFormEditorID() : "none", race->GetFormEditorID());
            a_npc->SwitchRace(race, false);
            changed = true;
        }
        if (race && base->race != race) {  // as SetRecordRace (0.4.152): the record's race too
            base->race = race;
            changed = true;
        }
        if (changed && LookStaysInSave(a_npc)) {
            base->AddChange(RE::TESNPC::ChangeFlags::kRace);
        }
        if (changed || GlobalLooks::NeedsBody(a_name)) {  // its record can have the race already (PutLookRacesOnRecords)
            // 4th test (user 2026-12-03 21:28): head male-looking until RaceMenu opened - its face texture set stayed
            // the plugin's male one (skee's LoadCharacterEx does not set it; the menu sets the race default at open)
            if (faceSet && base->headRelatedData && base->headRelatedData->faceDetails != faceSet) {
                logger::info("RealMenu: {} - face texture set {:08X} -> {:08X} (its look file's)", a_npc->GetDisplayFullName(),
                    base->headRelatedData->faceDetails ? base->headRelatedData->faceDetails->GetFormID() : 0, faceSet->GetFormID());
                base->headRelatedData->faceDetails = faceSet;
                base->AddChange(RE::TESNPC::ChangeFlags::kFace);
            }
        }
        FaceSetOff(base, race, "its own look");  // a look file from before this check still names the old race's set
        return changed;
    }

    // The colour (skee scale = tint / 2) its hair part's own shape shows now, if any.
    std::optional<std::uint32_t> ShownHairPartColor(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto node = a_npc ? a_npc->GetFaceNode() : nullptr;
        auto hair = base ? base->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kHair) : nullptr;
        auto obj = node && hair && !hair->formEditorID.empty() ? node->GetObjectByName(hair->formEditorID) : nullptr;
        auto geo = obj ? obj->AsGeometry() : nullptr;
        auto prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
        auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
        if (!mat || mat->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
            return std::nullopt;
        }
        const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
        auto half = [](float v) { return static_cast<std::uint32_t>(std::clamp(v * 255.0f / 2.0f + 0.5f, 0.0f, 255.0f)); };
        return half(c.red) << 16 | half(c.green) << 8 | half(c.blue);
    }

    // The look file's hair
    // colour is only painted on by skee - the record kept its plugin colour form, which RaceMenu shows and Done wrote
    // into the file. The record gets the file's colour (our own colour form) when its colour form differs.
    // No colour form of its own (its colour is in its baked head): skee paints the look's colour on hair line / brows,
    // but the game colours the hair part itself from the colour form, so a colour picked in RaceMenu was lost after a
    // save load (our form is not saved). Then it gets our form too - unless Done only copied its shown colour
    // (srmnpcHairShown) or the file's colour is what its hair shows anyway. A record with no head data at all (Aela)
    // gets it made here. Called before the look's load and again right after it (main thread).
    void PutLookHairColor(RE::Actor* a_npc, const std::string& a_name)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        auto          head = base->headRelatedData;
        const bool    hadForm = head && head->hairColor;
        std::uint32_t value = 0;
        try {
            const auto  look = LookCache::Read(PresetJslot(a_name));
            const auto& root = look->root;
            if (!root.is_object() || !root.contains("actor") || !root["actor"].is_object() || !root["actor"].contains("hairColor") ||
                !root["actor"]["hairColor"].is_number_unsigned()) {
                return;
            }
            if (!hadForm && root.value("srmnpcHairShown", false)) {
                return;  // its own baked colour, nothing picked
            }
            value = root["actor"]["hairColor"].get<std::uint32_t>() & 0xFFFFFF;
        } catch (const std::exception&) {
            return;
        }
        std::uint32_t now = 0;
        if (hadForm) {
            const auto& c = head->hairColor->color;
            now = static_cast<std::uint32_t>(c.red) << 16 | static_cast<std::uint32_t>(c.green) << 8 | static_cast<std::uint32_t>(c.blue);
        } else if (const auto shown = ShownHairPartColor(a_npc); !shown || *shown == value) {
            logger::info("RealMenu: {} - no hair colour of its own; look file's {:06X} not put on ({})", a_npc->GetDisplayFullName(), value,
                shown ? "its hair shows it already" : "no hair shape to compare");
            return;
        } else {
            now = *shown;
        }
        if (hadForm && now == value) {
            return;
        }
        auto form = NpcHairForm(base);
        if (!form) {
            return;
        }
        form->color.red = static_cast<std::uint8_t>(value >> 16);
        form->color.green = static_cast<std::uint8_t>(value >> 8);
        form->color.blue = static_cast<std::uint8_t>(value);
        form->color.alpha = 0;
        if (!head) {
            head = base->headRelatedData = new RE::TESNPC::HeadRelatedData();
        }
        head->hairColor = form;
        base->AddChange(RE::TESNPC::ChangeFlags::kFace);
        logger::info("RealMenu: {} - hair colour {:06X} -> {:06X} (its look file's{})", a_npc->GetDisplayFullName(), now, value,
            hadForm ? "" : "; it has no colour of its own - its hair shape showed its baked colour");
        if (!hadForm) {
            // its hair shape is repainted from the new form once the look's load (and any rebuild) is done
            std::thread([handle = a_npc->GetHandle(), form]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                SKSE::GetTaskInterface()->AddTask([handle, form]() {
                    auto actor = handle.get();
                    auto npc = actor ? actor->GetActorBase() : nullptr;
                    if (actor && npc && npc->headRelatedData && npc->headRelatedData->hairColor == form && actor->Is3DLoaded()) {
                        actor->UpdateHairColor();
                    }
                });
            }).detach();
        }
    }

    // The body skin, its extra pieces (horns) and the height its own look got from a preset on it. Main thread, once it is on the
    // look's race; the rebuild that shows the skin comes after skee's load of the look (g_skinRebuild).
    void PutLookSkinAndHeight(RE::Actor* a_npc, const std::string& a_name)
    {
        const auto  look = LookCache::Read(PresetJslot(a_name));
        const auto& root = look->root;
        if (root.is_object()) {
            SetPresetMeshes(a_npc->GetActorBase(), MeshesFrom(root), "its own look");  // skee's load of the look builds the head
        }
        if (root.is_object() && RaceSwitch::SetPresetSkin(a_npc->GetActorBase(), a_npc->GetRace(), SkinFrom(root), "its own look")) {
            std::lock_guard lock(g_ownLookLock);
            g_skinRebuild.insert(a_npc->GetFormID());
        }
        // Its plugin's own skin can have no body for the look's race. Checked 1.5 s after its 3D loaded too, but an NPC brought by Teleport
        // to Me gets its look later than that: no body
        if (RaceSwitch::FitSkinToRace(a_npc, "its own look")) {
            std::lock_guard lock(g_ownLookLock);
            g_skinRebuild.insert(a_npc->GetFormID());
        }
        if (root.is_object()) {
            SkinHorns::Hide(a_npc->GetActorBase(), root.contains(kHornsOff));
            PartColoursFromLook(a_npc->GetActorBase(), root);
            RaceSwitch::SetPresetHeight(a_npc, root.contains(kNpcHeight) && root[kNpcHeight].is_number() ? std::optional(root[kNpcHeight].get<float>()) : std::nullopt,
                "its own look");
        }
    }

    // A save is loading: NPCs near the player are built before SKSE gives RaceMenu its part of the save.
    bool                                                 g_gameLoading = false;  // main thread
    std::vector<std::pair<RE::ActorHandle, std::string>> g_bodiesEarly;          // main thread: looks whose body went on in that time

    // The look going on a_npc now, remembered for the next saves (LooksOutOfSave).
    void NoteLookForSave(RE::Actor* a_npc, const std::string& a_name, bool a_foreign)
    {
        if (LookStaysInSave(a_npc)) {
            return;
        }
        RaceSwitch::NoteLookBody(a_npc, LookCache::Read(PresetJslot(a_name))->root, a_foreign);
    }

    // An imported look goes on for the first time: the OBody sliders the NPC has here go into its look file, as an edit would
    // have noted them at its start (Reset NPC and saves give them back). Not before the save's RaceMenu data is in.
    void NoteBodyBeforeImport(RE::Actor* a_npc, const std::string& a_name)
    {
        if (g_gameLoading) {
            return;
        }
        const auto path = PresetJslot(a_name);
        const auto look = LookCache::Read(path);
        if (look->text.find(kImported) == std::string::npos) {
            return;
        }
        auto root = look->root;
        if (!root.is_object() || root.erase(kImported) == 0) {
            return;
        }
        root["srmnpcOBody"] = RaceSwitch::OBodyMorphs(a_npc);
        std::ofstream out(path, std::ios::trunc);
        out << LookText(root, path);
    }

    void ApplyOwnLook(RE::Actor* a_npc, const std::string& a_name, std::string_view a_why)
    {
        NoteBodyBeforeImport(a_npc, a_name);
        PutLookHairColor(a_npc, a_name);
        const auto race = a_npc->GetRace();
        const bool female = a_npc->GetActorBase() && a_npc->GetActorBase()->IsFemale();
        const bool switched = PutLookSexRace(a_npc, a_name);
        if (g_gameLoading && GlobalLooks::NeedsBody(a_name)) {
            g_bodiesEarly.emplace_back(a_npc->GetHandle(), a_name);  // RaceMenu's part of the save comes later and wipes it
        }
        if (GlobalLooks::NeedsBody(a_name)) {  // Full Global: body sliders / scales are only in the save it was made in
            RaceSwitch::PutLookBody(a_npc, LookCache::Read(PresetJslot(a_name))->root,
                a_npc->GetRace() != race || (a_npc->GetActorBase() && a_npc->GetActorBase()->IsFemale() != female));
        }
        PutLookSkinAndHeight(a_npc, a_name);
        const auto own = OwnRaceSex(a_npc->GetActorBase());
        const bool foreign = own && a_npc->GetRace() && (own->first != a_npc->GetRace()->GetFormID() || own->second != a_npc->GetActorBase()->IsFemale());
        NoteLookForSave(a_npc, a_name, foreign);
        if (!switched && foreign && GlobalLooks::NeedsBody(a_name)) {
            // the race was on its record before the load: no switch to wait for, but its head is still the plugin's
            ClearRaceOverlay(a_npc->GetActorBase(), "own look on another race");
            EraseOverlayParts(a_npc->GetActorBase(), a_npc->GetDisplayFullName());
            ApplyOwnLook(a_npc, a_name, a_why, 0, true);
            return;
        }
        if (!switched) {
            ApplyOwnLook(a_npc, a_name, a_why, 0);
            return;
        }
        // As Reset NPC (0.4.150) - the game gets 1 s to finish the switch, then the race overlay goes and the
        // look goes on; the actor is rebuilt after it (1st try rebuilt BEFORE the look: user 2026-12-03, Sven's head stayed
        // male - the record still had the male Nord head parts; skee's load swaps them). Its 3D load in between skips the look.
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownLookApplied.insert(a_name);
        }
        std::thread([handle = a_npc->GetHandle(), a_name, why = std::string(a_why)]() {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            SKSE::GetTaskInterface()->AddTask([handle, a_name, why]() {
                auto npc = handle.get();
                if (!npc || g_active) {
                    std::lock_guard lock(g_ownLookLock);
                    g_ownLookApplied.erase(a_name);  // her next 3D load tries again
                    LookGuard::Finished(a_name, false);
                    return;
                }
                ClearRaceOverlay(npc->GetActorBase(), "own look's sex / race put back");
                // 3rd test (user 2026-12-03 21:17: head still male): SwitchRace's race-overlay part list (male Nord
                // parts) still built the head - erased, so the head comes from the record's parts skee's load sets
                EraseOverlayParts(npc->GetActorBase(), npc->GetDisplayFullName());
                RaceSwitch::ErinReverify(npc.get(), "own look's sex / race put back");
                ApplyOwnLook(npc.get(), a_name, why + ", after its sex / race", 0, true);
            });
        }).detach();
    }

    // Full Global: an NPC that was reset in another save still has its edited look in this one - reset here too.
    // True: a_name is not to be put on.
    bool ResetRemembered(RE::Actor* a_npc, const std::string& a_name, int a_wait)
    {
        if (!GlobalLooks::WasReset(a_name)) {
            return false;
        }
        {
            std::lock_guard lock(g_ownLookLock);
            if (!g_ownLookApplied.insert(a_name).second) {
                return true;  // on its way
            }
        }
        logger::info("RealMenu: {} [{:08X}] was reset in another save - Reset NPC here too", a_npc->GetDisplayFullName(), a_npc->GetFormID());
        ResetRememberedLater(a_npc->GetHandle(), a_name, 1, a_wait);
        return true;
    }

    // Looks waiting for their turn: several edited NPCs loading together would each cost some frames' worth of time at once.
    struct WaitingLook
    {
        RE::ActorHandle actor;
        std::string     name;
        std::string     why;
    };

    std::mutex               g_turnLock;  // guards both
    std::vector<WaitingLook> g_turns;
    bool                     g_turnsRun = false;

    // The look a_name goes on a_actor now, if it may. a_why: log text. Main thread.
    bool PutLookOn(RE::Actor* a_actor, const std::string& a_name, const std::string& a_why)
    {
        bool        on = false;
        std::string missing;
        if (!OwnPresetComplete(a_name, &missing)) {
            logger::warn("RealMenu: {} [{:08X}] {} - own look {} is incomplete on disk ({}), not put on", a_actor->GetDisplayFullName(), a_actor->GetFormID(),
                a_why, a_name, missing);
        } else if (LookGuard::MayPutOn(a_name, PresetJslot(a_name))) {  // else held back / option off: its plugin look stays
            const auto start = std::chrono::steady_clock::now();
            logger::info("RealMenu: {} [{:08X}] {} - own look {} goes on", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_why, a_name);
            LookGuard::Begin(a_name, PresetJslot(a_name));
            ApplyOwnLook(a_actor, a_name, a_why);
            logger::info("RealMenu: {} - its look took {:.1f} ms here (RaceMenu's part follows)", a_actor->GetDisplayFullName(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            on = true;
        }
        if (!on) {
            std::lock_guard lock(g_ownLookLock);
            g_ownLookApplied.erase(a_name);
        }
        return on;
    }

    // The nearest waiting NPC's look goes on. Returns its name, "" = none did. Main thread.
    std::string NextTurn()
    {
        std::vector<WaitingLook> waiting;
        {
            std::lock_guard lock(g_turnLock);
            waiting.swap(g_turns);
        }
        const auto let = [](const std::string& a_name) {  // its next 3D load / the check for missed looks tries again
            std::lock_guard lock(g_ownLookLock);
            g_ownLookApplied.erase(a_name);
        };
        auto                      player = RE::PlayerCharacter::GetSingleton();
        RE::NiPointer<RE::Actor>  best;
        WaitingLook               next;
        float                     nearest = 0.0f;
        std::vector<WaitingLook>  left;
        for (auto& w : waiting) {
            auto actor = w.actor.get();
            bool wanted = false;
            {
                std::lock_guard lock(g_ownLookLock);
                wanted = g_ownLookFiles.contains(OwnStem(w.name)) && !g_ownLookDone.contains(w.name);
            }
            if (g_active || !actor || !actor->Is3DLoaded() || !wanted || GlobalLooks::WasReset(w.name)) {
                let(w.name);
                continue;
            }
            const float away = player ? player->GetPosition().GetSquaredDistance(actor->GetPosition()) : 0.0f;
            if (!best || away < nearest) {
                if (best) {
                    left.push_back(std::move(next));
                }
                best = actor;
                next = std::move(w);
                nearest = away;
            } else {
                left.push_back(std::move(w));
            }
        }
        if (!left.empty()) {
            std::lock_guard lock(g_turnLock);
            g_turns.insert(g_turns.end(), std::make_move_iterator(left.begin()), std::make_move_iterator(left.end()));
        }
        return best && PutLookOn(best.get(), next.name, next.why) ? next.name : std::string();
    }

    // The thread behind the turns: reads the files ahead, then one look at a time - the next once RaceMenu answered for the
    // last one (at least 0.1 s, at most 0.4 s). Ends when nobody waits.
    void RunTurns()
    {
        using namespace std::chrono_literals;
        for (;;) {
            std::vector<std::string> ahead;
            {
                std::lock_guard lock(g_turnLock);
                if (g_turns.empty()) {
                    g_turnsRun = false;
                    return;
                }
                for (const auto& w : g_turns) {
                    if (ahead.size() < LookCache::kKeep / 2) {
                        ahead.push_back(w.name);
                    }
                }
            }
            for (const auto& name : ahead) {
                LookCache::Read(PresetJslot(name));
            }
            struct Turn
            {
                std::atomic<bool> over{ false };
                std::string       name;
            };
            auto turn = std::make_shared<Turn>();
            SKSE::GetTaskInterface()->AddTask([turn]() {
                try {
                    turn->name = NextTurn();
                } catch (const std::exception& e) {
                    logger::error("RealMenu: a waiting look could not be put on - {}", e.what());
                }
                turn->over = true;
            });
            while (!turn->over) {
                std::this_thread::sleep_for(10ms);
            }
            if (turn->name.empty()) {
                continue;
            }
            const auto start = std::chrono::steady_clock::now();
            for (;;) {
                std::this_thread::sleep_for(20ms);
                const auto      gone = std::chrono::steady_clock::now() - start;
                std::lock_guard lock(g_ownLookLock);
                if (gone >= 400ms || (gone >= 100ms && g_ownLookDone.contains(turn->name))) {
                    break;
                }
            }
        }
    }

    // A look has to go on: at once behind a loading screen (nobody sees it, and it is on when the screen goes), else in turn.
    // Main thread.
    void StartOwnLook(RE::Actor* a_actor, const std::string& a_name, const std::string& a_why)
    {
        auto ui = RE::UI::GetSingleton();
        if (g_gameLoading || (ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME))) {
            PutLookOn(a_actor, a_name, a_why);
            return;
        }
        {
            std::lock_guard lock(g_ownLookLock);
            g_ownLookApplied.insert(a_name);  // on its way
        }
        std::lock_guard lock(g_turnLock);
        g_turns.push_back({ a_actor->GetHandle(), a_name, a_why });
        if (!std::exchange(g_turnsRun, true)) {
            std::thread(RunTurns).detach();
        }
    }

    // The look a_name waits for its turn.
    bool Waits(const std::string& a_name)
    {
        std::lock_guard lock(g_turnLock);
        return std::ranges::any_of(g_turns, [&](const WaitingLook& a_look) { return a_look.name == a_name; });
    }

    // a_name does not wait any longer (true: it did). "" = all of them.
    bool LeaveTurns(const std::string& a_name)
    {
        std::lock_guard lock(g_turnLock);
        return std::erase_if(g_turns, [&](const WaitingLook& a_look) { return a_name.empty() || a_look.name == a_name; }) > 0;
    }

    std::set<RE::FormID>  g_lookMissing;   // main thread: loaded without their look at the last check
    std::set<std::string> g_lookRefused;   // main thread: looks that may not go on in this loaded game
    std::set<std::string> g_lookOpenWait;  // main thread: looks RaceMenu's opening waited for (once each per loaded game)

    // The own look of a_npc that is not on it yet and may go on, "" when there is none. a_going: one that is on its way counts.
    std::string LookNotOn(RE::Actor* a_npc, bool a_going)
    {
        const auto name = OwnPresetName(a_npc);
        {
            std::lock_guard lock(g_ownLookLock);
            if (name.empty() || !g_ownLookFiles.contains(OwnStem(name)) || g_ownLookDone.contains(name) ||
                (!a_going && g_ownLookApplied.contains(name))) {
                return {};
            }
        }
        if (g_lookRefused.contains(name) || GlobalLooks::WasReset(name)) {
            return {};
        }
        if (!OwnPresetComplete(name) || !LookGuard::MayPutOn(name, PresetJslot(name))) {
            g_lookRefused.insert(name);  // half a look, held back or Safe Mode: said once
            return {};
        }
        return name;
    }

    bool OwnLookComes(RE::Actor* a_actor)
    {
        const auto      name = a_actor && !a_actor->IsPlayerRef() ? OwnPresetName(a_actor) : std::string();
        std::lock_guard lock(g_ownLookLock);
        return !name.empty() && g_ownLookFiles.contains(OwnStem(name)) && !g_ownLookDone.contains(name);
    }

    // Main thread, once a second: the game does not send 'loaded' for every actor (one brought here by Teleport to Me). Nothing
    // of a look is in the save, so such an NPC would keep its plugin's face. Two checks in a row: the event had its chance.
    void PutMissedLooks()
    {
        auto lists = RE::ProcessLists::GetSingleton();
        {
            std::lock_guard lock(g_ownLookLock);
            if (g_ownLookFiles.empty() || g_ownLookFiles.size() == g_ownLookDone.size()) {
                g_lookMissing.clear();
                return;
            }
        }
        if (g_active || !lists || !Papyrus::GameReady()) {
            return;
        }
        std::set<RE::FormID> missing;
        for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
            for (auto& handle : *handles) {
                auto actor = handle.get();
                if (!actor || actor->IsDeleted() || actor->IsPlayerRef() || !actor->Is3DLoaded()) {
                    continue;
                }
                const auto name = LookNotOn(actor.get(), false);
                if (name.empty()) {
                    continue;
                }
                if (!g_lookMissing.contains(actor->GetFormID())) {
                    missing.insert(actor->GetFormID());
                    continue;
                }
                StartOwnLook(actor.get(), name, "is here without its look (no 'loaded' event came)");
            }
        }
        g_lookMissing = std::move(missing);
    }

    // Starts that check for the game run.
    void WatchForMissedLooks()
    {
        std::thread([]() {
            auto waiting = std::make_shared<std::atomic<bool>>(false);
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                if (!waiting->exchange(true)) {  // never more than one in the queue
                    SKSE::GetTaskInterface()->AddTask([waiting]() {
                        *waiting = false;
                        try {
                            const Upkeep::Run run;
                            KeepFaceEmpty("check each second");
                            PutMissedLooks();
                        } catch (const std::exception& e) {
                            logger::error("RealMenu: check for missed looks - {}", e.what());
                        }
                    });
                }
            }
        }).detach();
    }

    // kDataLoaded, before any look is used: the looks get their own folders (LookFiles.h) if the game can read a file there
    // the way RaceMenu asks for it ("Exported\..\ShowRaceMenuNPC\"), and the ones in Exported are moved. Looks that are in
    // the own folders already: no test, they are used in any case.
    void SetUpLookFolders()
    {
        namespace fs = std::filesystem;
        bool            ok = false;
        std::error_code ec;
        for (fs::directory_iterator it(LookFiles::kBackups, ec), end; !ec && it != end; it.increment(ec)) {
            ok = ok || PathText(it->path().filename()).ends_with(".bak");
        }
        ec.clear();
        for (const char* folder : { LookFiles::kNewLooks, LookFiles::kNewColours }) {
            for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
                std::string ext;
                ok = ok || !LookFiles::NameOf(LookFiles::Text(it->path()), ext).empty() ||
                     (ext == ".jslot" && !PathText(it->path().filename()).starts_with("SRMNPC_"));  // a short name
            }
            ec.clear();
        }
        if (!ok) {
            ok = true;
            for (const auto& [folder, game, ext] : { std::tuple{ LookFiles::kNewLooks, "SKSE\\Plugins\\CharGen\\Exported", ".jslot" },
                     std::tuple{ LookFiles::kNewColours, "Textures\\CharGen\\Exported", ".dds" } }) {
                const auto file = fs::path(folder) / std::format("SRMNPC_test{}", ext);
                fs::create_directories(folder, ec);
                {
                    std::ofstream out(file, std::ios::binary | std::ios::trunc);
                    out << "ShowRaceMenu NPC";
                }
                bool read = false;
                {
                    GameFile in(std::format("{}\\..\\ShowRaceMenuNPC\\SRMNPC_test{}", game, ext));
                    read = (*in).good() && (*in).stream && (*in).stream->totalSize == 16;
                }
                logger::info("RealMenu: own look folder test - {} {}", PathText(file), read ? "can be read by the game" : "can NOT be read by the game");
                ok = ok && read;
                ec.clear();
                fs::remove(file, ec);
            }
        }
        if (!ok) {
            logger::warn("NPC looks stay in the CharGen\\Exported folders: the game can't read them from ShowRaceMenuNPC folders in this setup");
            return;
        }
        SharePack::FollowPacks([](const std::string& a_owner) { return GlobalLooks::WasReset(a_owner); },
            [](const std::string& a_file, bool a_on) {
                logger::info("SharePack: {} - {}", a_file, a_on ? "its pack is back: the imported look is used again" :
                                                                  "its pack is not installed / turned off: the imported look is set aside");
            });
        LookFiles::UseOwnFolders([](const std::string& a_name, bool a_moved) {
            if (a_moved) {
                logger::info("RealMenu: {} - its files have their new place / name", a_name);
            } else {
                logger::warn("{}: this look file could not be moved, renamed or matched to its NPC - it stays as it is", a_name);
            }
        });
    }

    // kDataLoaded: with a Lazy Followers NG that asks for edited looks, each edit has its own file and the follower's preset
    // stays the original. Older ones: the edit is written over the preset (with a backup).
    void SetUpFollowerFolder()
    {
        LfFollowers();  // its answer says if it asks
        if (!g_lfAsksForLooks) {
            logger::info("RealMenu: Lazy Followers NG does not ask for edited looks (not installed or older than 1.5.9) - a follower's edit is "
                         "written over its preset");
            return;
        }
        LookFiles::UseFollowerFolder([](const std::string& a_file, bool a_moved) {
            if (a_moved) {
                logger::info("RealMenu: {} - its edit has its own file now, the original is back in place", a_file);
            } else {
                logger::warn("{}: this edited preset could not be moved to its own file - it stays as it is", a_file);
            }
        });
        logger::info("RealMenu: edits of {} Lazy Followers preset(s) have their own files", LookFiles::g_followers.size());
    }

    // 0.4.98, kDataLoaded: own presets on disk.
    void FindOwnLooks()
    {
        std::size_t count = 0;
        try {
            std::lock_guard lock(g_ownLookLock);
            for (const auto& name : LookFiles::Names()) {
                g_ownLookFiles.insert(name);
                ReadBakedHeadMark(PresetJslot(name));
                ++count;
            }
        } catch (const std::exception& e) {
            logger::warn("RealMenu: own NPC looks not listed - {}", e.what());
        }
        std::size_t baked = 0;
        {
            std::lock_guard lock(g_ownLookLock);
            baked = g_bakedHeads.size();
        }
        logger::info("RealMenu: {} own NPC look(s) (default NPCs' colours) found, {} with its original head (baked FaceGen head kept)", count, baked);
    }

    HeadNow HeadOf(RE::Actor* a_npc)
    {
        HeadNow out;
        auto    base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (base && base->headParts && base->numHeadParts > 0) {
            out.parts.assign(base->headParts, base->headParts + base->numHeadParts);
            if (base->faceData) {
                out.face = *base->faceData;
            }
            out.weight = base->weight;
        }
        return out;
    }

    HeadNow HeadFromLook(RE::Actor* a_npc, const nlohmann::ordered_json& a_look)
    {
        HeadNow out;
        auto    base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base || !a_look.is_object() || !a_look.contains("headParts") || !a_look["headParts"].is_array()) {
            return out;
        }
        try {
            std::set<RE::BGSHeadPart::HeadPartType>  types;
            std::function<void(RE::BGSHeadPart*)> add = [&](RE::BGSHeadPart* a_part) {
                if (!a_part || std::ranges::find(out.parts, a_part) != out.parts.end()) {
                    return;
                }
                out.parts.push_back(a_part);
                for (auto extra : a_part->extraParts) {  // a look names the main parts only
                    add(extra);
                }
            };
            for (const auto& entry : a_look["headParts"]) {
                if (auto part = PresetPart(entry)) {
                    types.insert(part->type.get());
                    add(part);
                }
            }
            if (!types.contains(RE::BGSHeadPart::HeadPartType::kFace)) {
                return {};
            }
            // a kind of part the look does not name: the race's own, as RaceMenu's load does it (not "misc": mouth, ears...)
            const auto count = base->HasOverlays() ? base->GetNumBaseOverlays() : 0;
            auto       defaults = count > 0 && count <= 256 ? base->GetBaseOverlays() : nullptr;
            for (std::uint32_t i = 0; defaults && i < static_cast<std::uint32_t>(count); ++i) {
                auto part = defaults[i];
                if (part && !part->IsExtraPart() && part->type != RE::BGSHeadPart::HeadPartType::kMisc && !types.contains(part->type.get())) {
                    add(part);
                }
            }
            if (base->faceData) {
                auto        face = *base->faceData;
                const auto* sliders = a_look.contains("morphs") && a_look["morphs"].is_object() && a_look["morphs"].contains("default") &&
                                              a_look["morphs"]["default"].is_object() ?
                                          &a_look["morphs"]["default"] :
                                          nullptr;
                if (sliders && sliders->contains("morphs") && (*sliders)["morphs"].is_array()) {
                    const auto& values = (*sliders)["morphs"];
                    for (std::size_t i = 0; i < values.size() && i < std::size(face.morphs); ++i) {
                        if (values[i].is_number()) {
                            face.morphs[i] = values[i].get<float>();
                        }
                    }
                }
                if (sliders && sliders->contains("presets") && (*sliders)["presets"].is_array()) {
                    const auto& values = (*sliders)["presets"];
                    for (std::size_t i = 0; i < values.size() && i < std::size(face.parts); ++i) {
                        if (values[i].is_number_integer()) {  // unsigned in the file: -1 = 4294967295
                            face.parts[i] = static_cast<std::int32_t>(values[i].get<std::int64_t>());
                        }
                    }
                }
                out.face = face;
            }
            out.weight = base->weight;
            if (a_look.contains("actor") && a_look["actor"].is_object() && a_look["actor"].contains("weight") && a_look["actor"]["weight"].is_number()) {
                out.weight = a_look["actor"]["weight"].get<float>();
            }
        } catch (const std::exception& e) {
            logger::warn("RealMenu: head of a look not read ({}) - it comes with the look's load", e.what());
            return {};
        }
        return out;
    }

    bool PutHead(RE::Actor* a_npc, const HeadNow& a_head, std::string_view a_why)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = npc && npc.get() == a_npc ? npc->GetActorBase() : nullptr;
        if (!base || a_head.parts.empty() || a_head.parts.size() > 127) {
            return false;
        }
        // Without RaceMenu data of its own the game can show its baked FaceGen head instead (its look's load handles that). On its plugin's
        // race that is its own face - better than the race's default head until the look is loaded.
        if (!WithMappedPreset(base, [](std::byte*) {}) && !OnPluginRace(a_npc)) {
            return false;
        }
        std::string missing;
        for (auto part : a_head.parts) {
            const bool there = base->headParts && std::find(base->headParts, base->headParts + std::max<std::int8_t>(base->numHeadParts, 0), part) !=
                                                      base->headParts + std::max<std::int8_t>(base->numHeadParts, 0);
            if (part && !there && !part->IsExtraPart()) {
                missing += std::format(" {}", part->GetFormEditorID() ? part->GetFormEditorID() : "?");
            }
        }
        auto parts = RE::calloc<RE::BGSHeadPart*>(a_head.parts.size());  // the old array is left alone: other threads may be reading it
        std::ranges::copy(a_head.parts, parts);
        base->headParts = parts;
        base->numHeadParts = static_cast<std::int8_t>(a_head.parts.size());
        if (a_head.face && base->faceData) {
            OwnFaceData(base);
            *base->faceData = *a_head.face;
        }
        base->weight = a_head.weight;
        ClearRaceOverlay(base, a_why);
        SyncMappedFace(base);
        logger::info("RealMenu: its own head put back ({}) - {} part(s), were missing:{}", a_why, a_head.parts.size(), missing.empty() ? " none" : missing);
        return true;
    }

    void PutBackLeftOutParts(RE::Actor* a_npc, const std::vector<RE::BGSHeadPart*>& a_before)
    {
        using Flag = RE::BGSHeadPart::Flag;
        using T = RE::BGSHeadPart::HeadPartType;
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = npc && npc.get() == a_npc ? npc->GetActorBase() : nullptr;
        if (!base || !base->headParts || base->numHeadParts <= 0 || !OnPluginRace(a_npc)) {
            return;
        }
        std::vector<RE::BGSHeadPart*> now(base->headParts, base->headParts + base->numHeadParts);
        std::string                   names;
        const bool                    fitted = FittedFaceOn(base);  // it can wear COtR's eyes and brows: made for the DZ races only
        for (auto part : a_before) {
            const auto type = part ? part->type.get() : T::kMisc;
            if (!part || part->IsExtraPart() || type == T::kMisc || type == T::kFace || type > T::kEyebrows ||
                (!fitted && part->flags.all(base->IsFemale() ? Flag::kFemale : Flag::kMale)) || std::ranges::find(now, part) != now.end()) {
                continue;
            }
            std::set<RE::BGSHeadPart*> off;  // what stands in for it, with its extra parts
            for (auto other : now) {
                if (other && other->type.get() == type) {
                    off.insert(other);
                    off.insert(other->extraParts.begin(), other->extraParts.end());
                }
            }
            std::erase_if(now, [&](auto* a_p) { return off.contains(a_p); });
            now.push_back(part);
            for (auto extra : part->extraParts) {
                if (extra && std::ranges::find(now, extra) == now.end()) {
                    now.push_back(extra);
                }
            }
            names += std::format(" {}", part->GetFormEditorID());
        }
        if (!names.empty() && now.size() <= 127) {
            SetRecordParts(base, now);
            logger::info("RealMenu: {} - left out by RaceMenu's load (made for the other sex or other races), put back:{}", a_npc->GetDisplayFullName(), names);
        }
    }

    void OwnLooksAfterLoad()
    {
        // Runs with no own look on disk too (the guard below looks for NPCs whose look file is missing)
        std::thread([]() {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            SKSE::GetTaskInterface()->AddTask([]() {
                if (g_active) {
                    return;
                }
                auto lists = RE::ProcessLists::GetSingleton();
                if (!lists) {
                    return;
                }
                int        checked = 0, put = 0, missing = 0, adopted = 0;
                const auto lf = LfFollowers();
                for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
                    for (auto& handle : *handles) {
                        auto actor = handle.get();
                        if (!actor || actor->IsDeleted() || !actor->Is3DLoaded()) {
                            continue;
                        }
                        // Each NPC on its own - an
                        // exception is logged and the next NPC is checked
                        try {
                            adopted += AdoptPatchedLook(actor.get(), "3 s after the game load") ? 1 : 0;
                            const auto name = OwnPresetName(actor.get());
                            bool       wanted = false;
                            bool       hasFile = false;
                            {
                                std::lock_guard lock(g_ownLookLock);
                                hasFile = !name.empty() && g_ownLookFiles.contains(OwnStem(name));
                                wanted = hasFile && !g_ownLookDone.contains(name);
                            }
                            // 0.4.201 guard (user 2026-11-26: "make sure this doesn't happen again"): a default NPC on another race /
                            // sex than her plugin's in this save (a session changed it) with no look file of hers = her face can
                            // show wrong - a warning (log + Logging page Plugin status) instead of finding it by eye
                            auto base = actor->GetActorBase();
                            auto race = actor->GetRace();
                            if (!name.empty() && !hasFile && base && race && !lf.contains(actor->GetFormID()) && !lf.contains(base->GetFormID())) {
                                const auto own = OwnRaceSex(base);
                                if (own && (own->first != race->GetFormID() || own->second != (base->GetSex() == RE::SEX::kFemale))) {
                                    ++missing;
                                    logger::warn("RealMenu: after the game load - {} [{:08X}] is on another race / sex than its plugin's ({} {}) but has no look file - its face may look wrong: open RaceMenu on it and press Done, or Reset NPC",
                                        actor->GetDisplayFullName(), actor->GetFormID(), race->GetFormEditorID(),
                                        base->GetSex() == RE::SEX::kFemale ? "female" : "male");
                                }
                            }
                            if (hasFile) {  // its head as the load left it, then once its own look is on
                                HeadMeshCheck(actor.get(), "3 s after the game load");
                                HeadMeshCheckLater(actor->GetHandle(), 4000, "7 s after the game load");
                            }
                            if (!wanted || ResetRemembered(actor.get(), name)) {
                                continue;
                            }
                            ++checked;
                            if (Waits(name)) {
                                continue;  // its turn comes; one that was started already goes on again: a load can swallow the call
                            }
                            StartOwnLook(actor.get(), name, "after the game load");
                            ++put;
                        } catch (const std::exception& e) {
                            logger::error("RealMenu: after the game load - [{:08X}] skipped: {}", actor->GetFormID(), e.what());
                        } catch (...) {
                            logger::error("RealMenu: after the game load - [{:08X}] skipped: unknown error", actor->GetFormID());
                        }
                    }
                }
                logger::info("RealMenu: after the game load - {} loaded NPC(s) still without their own look, {} put on, {} with a missing look file, "
                             "{} patched look(s) adopted", checked, put, missing, adopted);
            });
        }).detach();
    }
}
