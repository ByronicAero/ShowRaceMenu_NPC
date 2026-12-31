// BakedTextures - the textures of a baked FaceGen head, put back on the head the game builds for RaceMenu.

#include "Internal.h"

namespace RealMenu
{
    void BakedTexturesFaceDropped();

    // a texture path in one form (lower case, '/' -> '\\', no author's folders, no leading "textures\\") for comparing.
    std::string TexKeyOf(const char* a_path)
    {
        std::string out = util::WithoutAuthorFolders(a_path ? a_path : "");
        for (auto& c : out) {
            c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (out.starts_with("data\\")) {
            out.erase(0, 5);
        }
        if (out.starts_with("textures\\")) {
            out.erase(0, 9);
        }
        return out;
    }

    constexpr std::array<RE::BSTextureSet::Texture, 4> kBakedSlots{ RE::BSTextureSet::Textures::kDiffuse,
        RE::BSTextureSet::Textures::kNormal, RE::BSTextureSet::Textures::kSubsurfaceTint, RE::BSTextureSet::Textures::kSpecular };
    std::optional<BakedTextures>                                 g_bakedTex;           // the session NPC's (main thread)
    RE::FormID                                                   g_bakedTexBase = 0;   // its base
    std::unordered_map<std::string, std::optional<BakedTextures>> g_bakedTexLooks;     // look name -> its file's (main thread)

    // A texture path of a set ("" if none).
    std::string SetPath(RE::BSTextureSet* a_set, RE::BSTextureSet::Texture a_slot)
    {
        const char* path = a_set ? a_set->GetTexturePath(a_slot) : nullptr;
        return path ? path : "";
    }

    // The mesh wears a skin of OSkin NG now (picked by hand or given by its rules).
    bool ShowsOSkin(RE::BSLightingShaderMaterialBase* a_mat)
    {
        auto set = a_mat->textureSet.get();
        return util::IsOSkinPath(TexName(a_mat->diffuseTexture.get())) || util::IsOSkinPath(TexName(a_mat->normalTexture.get())) ||
               (set && (util::IsOSkinPath(SetPath(set, RE::BSTextureSet::Textures::kDiffuse)) || util::IsOSkinPath(SetPath(set, RE::BSTextureSet::Textures::kNormal))));
    }

    // a nif's path as the texture loader
    // wants it - Bijin's FaceGen nif has 'data\TEXTURES\Actors\...' (the nif reader takes it), the loader puts
    // 'textures\' in front -> 'textures\data\...' = missing texture. Leading 'data\' and slashes go, the folders of the
    // author's computer too (Bjorn, Kamala Khan: 'e:\...\data\textures\...').
    std::string LoaderPath(std::string a_path)
    {
        a_path = util::WithoutAuthorFolders(std::move(a_path));
        for (;;) {
            if (!a_path.empty() && (a_path.front() == '\\' || a_path.front() == '/')) {
                a_path.erase(0, 1);
            } else if (a_path.size() > 5 && (a_path[4] == '\\' || a_path[4] == '/') && Lower(a_path.substr(0, 4)) == "data") {
                a_path.erase(0, 5);
            } else {
                return a_path;
            }
        }
    }

    // The lighting material of a_name's shape on a face node (null if none).
    RE::BSLightingShaderMaterialBase* ShapeMaterial(RE::NiAVObject* a_faceNode, const char* a_name, RE::BSGeometry** a_geo,
        RE::BSLightingShaderProperty** a_shader)
    {
        auto obj = a_faceNode && a_name && *a_name ? a_faceNode->GetObjectByName(a_name) : nullptr;
        auto geo = obj ? obj->AsGeometry() : nullptr;
        auto prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
        auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        *a_geo = geo;
        *a_shader = shader;
        return shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
    }

    // BakedTextures from / to JSON ('srmnpcBakedTextures').
    std::optional<BakedTextures> BakedTexturesFrom(const nlohmann::ordered_json& a_j)
    {
        if (!a_j.is_object() || !a_j.contains("shapes") || !a_j["shapes"].is_object()) {
            return std::nullopt;
        }
        BakedTextures b;
        b.race = a_j.value("race", std::string());
        b.female = a_j.value("female", false);
        b.face = a_j.value("face", std::string());
        b.faceDropped = a_j.value("faceDropped", false);
        b.detail = a_j.value("detail", std::string());
        b.detailDropped = a_j.value("detailDropped", false);
        for (const auto& [name, paths] : a_j["shapes"].items()) {
            if (!paths.is_array() || paths.size() != 4) {
                continue;
            }
            auto& out = b.shapes[name];
            for (std::size_t i = 0; i < 4; ++i) {
                out[i] = paths[i].is_string() ? paths[i].get<std::string>() : "";
            }
        }
        if (a_j.contains("glows") && a_j["glows"].is_object()) {
            for (const auto& [name, glow] : a_j["glows"].items()) {
                if (glow.is_array() && glow.size() == 5) {
                    auto& out = b.glows[name];
                    for (std::size_t i = 0; i < 5; ++i) {
                        out[i] = glow[i].is_string() ? glow[i].get<std::string>() : "";
                    }
                }
            }
        }
        if (a_j.contains("hairTints") && a_j["hairTints"].is_object()) {
            for (const auto& [name, tint] : a_j["hairTints"].items()) {
                if (tint.is_number_unsigned()) {
                    b.hairTints[name] = tint.get<std::uint32_t>() & 0xFFFFFF;
                }
            }
        }
        if (b.race.empty() || b.shapes.empty()) {
            return std::nullopt;
        }
        return b;
    }

    // The baked textures of a look / preset file for a_base. Hair tints the file doesn't have come from a_base's own
    // baked FaceGen nif, never from what its hair shows (the game may have painted that already).
    std::optional<BakedTextures> BakedTexturesOfLook(const nlohmann::ordered_json& a_root, RE::TESNPC* a_base)
    {
        auto b = a_root.is_object() && a_root.contains("srmnpcBakedTextures") ? BakedTexturesFrom(a_root["srmnpcBakedTextures"]) : std::nullopt;
        if (b) {
            for (const auto& [name, tint] : BakedNifHairTints(a_base)) {
                if (b->shapes.contains(name)) {
                    b->hairTints.try_emplace(name, tint);
                }
            }
        }
        return b;
    }

    nlohmann::ordered_json BakedTexturesJson()
    {
        if (!g_bakedTex) {
            return nullptr;
        }
        auto shapes = nlohmann::ordered_json::object();
        for (const auto& [name, paths] : g_bakedTex->shapes) {
            shapes[name] = { paths[0], paths[1], paths[2], paths[3] };
        }
        nlohmann::ordered_json out = { { "race", g_bakedTex->race }, { "female", g_bakedTex->female }, { "face", g_bakedTex->face },
            { "faceDropped", g_bakedTex->faceDropped }, { "shapes", std::move(shapes) } };
        if (!g_bakedTex->detail.empty()) {
            out["detail"] = g_bakedTex->detail;
            out["detailDropped"] = g_bakedTex->detailDropped;
        }
        if (!g_bakedTex->glows.empty()) {
            auto glows = nlohmann::ordered_json::object();
            for (const auto& [name, glow] : g_bakedTex->glows) {
                glows[name] = { glow[0], glow[1], glow[2], glow[3], glow[4] };
            }
            out["glows"] = std::move(glows);
        }
        if (!g_bakedTex->hairTints.empty()) {
            out["hairTints"] = g_bakedTex->hairTints;
        }
        return out;
    }

    // Main thread, session open: the session's baked textures from its own look file (if it has them).
    void BakedTexturesLoad(const nlohmann::ordered_json& a_look, RE::TESNPC* a_base)
    {
        g_bakedTex.reset();
        g_bakedTexBase = 0;
        if (a_base && a_look.is_object() && a_look.contains("srmnpcBakedTextures")) {
            g_bakedTex = BakedTexturesOfLook(a_look, a_base);
            g_bakedTexBase = g_bakedTex ? a_base->GetFormID() : 0;
        }
    }

    // Main thread: the look files' cache is read again (after a Done wrote one).
    void BakedTexturesForget()
    {
        g_bakedTexLooks.clear();
    }

    // Main thread, Skin Texture picked in the session: its face shape is the user's from now on.
    void BakedTexturesFaceDropped()
    {
        if (g_bakedTex && !std::exchange(g_bakedTex->faceDropped, true)) {
            logger::info("RealMenu: Skin Texture picked - its baked face textures are no longer put back");
        }
    }

    // A hair tint (0 - 1 a channel) as RGB bytes.
    std::uint32_t TintBytes(const RE::NiColor& a_tint)
    {
        const auto byte = [](float v) { return static_cast<std::uint32_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f)); };
        return byte(a_tint.red) << 16 | byte(a_tint.green) << 8 | byte(a_tint.blue);
    }

    // Main thread: an NPC with no hair colour of its own (it is only in its baked head) - the game gives the hair part of
    // a head it builds the race's first hair colour (High Elf 393728: Cubbi's black hair olive after Done), RaceMenu
    // colours the other hair pieces. Each piece gets its baked tint back. A colour picked by the user is a colour form.
    void BakedHairTintsFollow(RE::Actor* a_npc, const BakedTextures& a_data)
    {
        auto base = a_npc->GetActorBase();
        auto node = a_npc->GetFaceNode();
        if (!base || !node || a_data.hairTints.empty() || (base->headRelatedData && base->headRelatedData->hairColor)) {
            return;
        }
        std::string log;
        for (const auto& [name, want] : a_data.hairTints) {
            RE::BSGeometry*               geo = nullptr;
            RE::BSLightingShaderProperty* shader = nullptr;
            auto                          mat = ShapeMaterial(node, name.c_str(), &geo, &shader);
            if (!mat || mat->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
                continue;
            }
            auto&      tint = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
            const auto now = TintBytes(tint);
            const auto off = [now, wanted = want](int a_shift) {
                return std::abs(static_cast<int>((now >> a_shift) & 0xFF) - static_cast<int>((wanted >> a_shift) & 0xFF)) > 1;
            };
            if (off(16) || off(8) || off(0)) {
                tint = RE::NiColor(((want >> 16) & 0xFF) / 255.0f, ((want >> 8) & 0xFF) / 255.0f, (want & 0xFF) / 255.0f);
                log += std::format(" {} ({:06X} -> {:06X})", name, now, want);
            }
        }
        static int logged = 0;  // a repaint in every menu frame must not fill the log
        if (!log.empty() && ++logged <= 200) {
            logger::info("RealMenu: {} - its baked hair colour put back:{}", a_npc->GetDisplayFullName(), log);
        }
    }

    // a_npc's hair colour was picked: its record's is not its plugin's.
    bool HairColourPicked(RE::TESNPC* a_npc)
    {
        const auto own = OwnLookOf(a_npc);
        const auto form = a_npc->headRelatedData ? a_npc->headRelatedData->hairColor : nullptr;
        if (!own || !form) {
            return false;
        }
        const auto was = own->hasHead ? own->hairColor : nullptr;
        return !was || was->color.red != form->color.red || was->color.green != form->color.green || was->color.blue != form->color.blue;
    }

    std::uint32_t g_hairPickedIn = 0;  // main thread: the session in which the NPC's hair colour was a picked one at some time

    // Main thread, each frame of a session's menu.
    void NoteHairPicked()
    {
        const auto npc = SessionNpc();
        const auto base = npc ? npc->GetActorBase() : nullptr;
        if (base && HairColourPicked(base)) {
            g_hairPickedIn = g_session.load();
        }
    }

    // The first mesh of a_npc's hair (its hairline and other extra pieces too) that shows another colour than a_want: name + colour. None: all right.
    std::optional<std::pair<std::string, std::uint32_t>> HairMeshOffColour(RE::Actor* a_npc, const RE::Color& a_want)
    {
        const auto base = a_npc->GetActorBase();
        const auto node = a_npc->GetFaceNode();
        const auto hair = base ? WornPart(base, RE::BGSHeadPart::HeadPartType::kHair) : nullptr;
        if (!node || !hair) {
            return std::nullopt;
        }
        std::set<std::string> names{ hair->GetFormEditorID() };
        for (const auto extra : hair->extraParts) {
            if (extra) {
                names.insert(extra->GetFormEditorID());
            }
        }
        std::optional<std::pair<std::string, std::uint32_t>> out;
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            const auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
            const auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            const auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            const char* name = a_geo->name.c_str();
            if (!mat || !name || mat->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint || !names.contains(name) || PartColours::Paints(a_geo)) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
            const auto  half = [](float a_v) { return static_cast<int>(std::clamp(a_v * 255.0f / 2.0f + 0.5f, 0.0f, 255.0f)); };  // drawn at twice its value
            const int   r = half(c.red), g = half(c.green), b = half(c.blue);
            if (std::abs(r - a_want.red) <= 3 && std::abs(g - a_want.green) <= 3 && std::abs(b - a_want.blue) <= 3) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            out = { name, static_cast<std::uint32_t>(r << 16 | g << 8 | b) };
            return RE::BSVisit::BSVisitControl::kStop;
        });
        return out;
    }

    // Main thread, in a session: a part of the head was changed. The new mesh is on some frames later, and the game can give it a hair colour
    // from before (Undo, a colour picked since RaceMenu opened): looked at for a second, the colour of now goes on it.
    // Three times at most (a hair that never takes it).
    void HairColourOnNewPart(RE::Actor* a_npc)
    {
        struct Watch
        {
            RE::ActorHandle of;
            std::int64_t    until = 0;
            int             tries = 0;
            bool            running = false;
        };
        static Watch watch;
        if (!a_npc) {
            return;
        }
        watch.of = a_npc->GetHandle();
        watch.until = NowMs() + 1000;
        watch.tries = 3;
        if (std::exchange(watch.running, true)) {
            return;
        }
        static std::function<void()> look;
        look = []() {
            const auto npc = watch.of.get();
            const auto base = npc && npc->Is3DLoaded() ? npc->GetActorBase() : nullptr;
            const auto form = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
            if (!g_active || !npc || NowMs() > watch.until || watch.tries <= 0) {
                watch.running = false;
                return;
            }
            if (form && g_hairPickedIn == g_session.load()) {
                const auto& want = form->color;
                if (const auto off = HairMeshOffColour(npc.get(), want)) {
                    --watch.tries;
                    logger::info("RealMenu: {} - its new hair shows {:06X} on {}, its hair colour {:02X}{:02X}{:02X} goes on", npc->GetDisplayFullName(), off->second,
                        off->first, want.red, want.green, want.blue);
                    npc->UpdateHairColor();
                    PartTexturesFollow(npc.get());  // eyebrows with textures of their own are pale after it
                }
            }
            ShapeLater(8, []() { look(); });
        };
        SKSE::GetTaskInterface()->AddTask([]() { look(); });
    }

    // Main thread, for half a second after a baked FaceGen head went on: that head shows the hair colour of its file, so a picked one
    // was gone after Done and after a load. The picked colour goes on it; without one the file's own, because the game reuses the
    // material of the head before, painted already. a_reset: after Reset NPC, the game itself put its own head on.
    void HairOnBakedHead(RE::ActorHandle a_handle, int a_tries, bool a_reset)
    {
        const auto actor = a_handle.get();
        const auto base = actor ? actor->GetActorBase() : nullptr;
        const auto node = base && actor->Is3DLoaded() && (a_reset || BakedShownNow(base)) ? actor->GetFaceNode() : nullptr;
        if (node && HairColourPicked(base)) {
            const auto& want = base->headRelatedData->hairColor->color;
            const auto  shown = ShownHairColor(actor.get());
            const auto  off = [&](int a_shift, std::uint8_t a_want) { return std::abs(static_cast<int>((*shown >> a_shift) & 0xFF) - a_want) > 3; };
            if (shown && (off(16, want.red) || off(8, want.green) || off(0, want.blue))) {
                logger::info("RealMenu: {} - its own head shows the hair colour {:06X} of its file, the picked {:02X}{:02X}{:02X} goes on", actor->GetDisplayFullName(),
                    *shown, want.red, want.green, want.blue);
                actor->UpdateHairColor();
                PartTexturesFollow(actor.get());  // eyebrows with textures of their own are pale after it
            }
        } else if (node) {
            for (const auto& [name, want] : BakedNifHairTints(base)) {
                RE::BSGeometry*               geo = nullptr;
                RE::BSLightingShaderProperty* shader = nullptr;
                auto                          mat = ShapeMaterial(node, name.c_str(), &geo, &shader);
                if (!mat || mat->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint || PartColours::Paints(geo)) {
                    continue;
                }
                auto& tint = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                if (const auto now = TintBytes(tint); now != want) {
                    logger::info("RealMenu: {} - {} of its own head has its file's hair colour again ({:06X} -> {:06X})", actor->GetDisplayFullName(), name, now, want);
                    tint = RE::NiColor(((want >> 16) & 0xFF) / 255.0f, ((want >> 8) & 0xFF) / 255.0f, (want & 0xFF) / 255.0f);
                }
            }
        }
        if (actor && a_tries > 0) {
            ShapeLater(32, [a_handle, a_tries, a_reset]() { HairOnBakedHead(a_handle, a_tries - 1, a_reset); });
        }
    }

    // Each frame of an NPC session's menu: the game paints hair pieces again after colour edits, not only at a head build.
    void WatchBakedHair()
    {
        auto npc = SessionNpc();
        auto base = npc ? npc->GetActorBase() : nullptr;
        auto race = npc ? npc->GetRace() : nullptr;
        if (base && race && race->GetFormEditorID() && g_bakedTex && g_bakedTexBase == base->GetFormID() &&
            g_bakedTex->race == race->GetFormEditorID() && g_bakedTex->female == base->IsFemale()) {
            BakedHairTintsFollow(npc.get(), *g_bakedTex);
        }
    }

    // Main thread, 1 s after its baked FaceGen head shows in a session (once): every head part shape's texture paths
    // kept; a hair tint not made from its hair colour form (x 2) becomes its hair colour (Bijin: 362424 vs 2F2924).
    void BakedTexturesSnapshot(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto faceNode = a_npc ? a_npc->GetFaceNode() : nullptr;
        auto race = a_npc ? a_npc->GetRace() : nullptr;
        if (!base || !faceNode || !race || !race->GetFormEditorID() || !base->headParts || !BakedShownNow(base) ||
            (g_bakedTex && g_bakedTexBase == base->GetFormID())) {
            return;
        }
        BakedTextures                   b;
        b.race = race->GetFormEditorID();
        b.female = base->IsFemale();
        std::optional<RE::NiColor>      hairTint;
        std::vector<RE::BGSHeadPart*>   parts;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            if (auto part = base->headParts[i]) {
                parts.push_back(part);
                for (auto extra : part->extraParts) {
                    if (extra) {
                        parts.push_back(extra);
                    }
                }
            }
        }
        for (auto part : parts) {
            RE::BSGeometry*              geo = nullptr;
            RE::BSLightingShaderProperty* shader = nullptr;
            auto                          mat = ShapeMaterial(faceNode, part->formEditorID.c_str(), &geo, &shader);
            auto                          set = mat ? mat->textureSet.get() : nullptr;
            if (!set || SetPath(set, RE::BSTextureSet::Textures::kDiffuse).empty()) {
                continue;
            }
            auto& paths = b.shapes[part->formEditorID.c_str()];
            for (std::size_t i = 0; i < kBakedSlots.size(); ++i) {
                paths[i] = LoaderPath(SetPath(set, kBakedSlots[i]));
            }
            if (ShowsOSkin(mat) || std::ranges::any_of(paths, [](const std::string& a_p) { return util::IsOSkinPath(a_p); })) {
                b.shapes.erase(part->formEditorID.c_str());  // not the head's own skin: not kept in the look (or an exported one)
            }
            if (mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                b.hairTints[part->formEditorID.c_str()] = TintBytes(static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor);
            }
            if (part->type == RE::BGSHeadPart::HeadPartType::kFace) {
                b.face = part->formEditorID.c_str();
                if (mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen) {
                    b.detail = LoaderPath(SetPath(set, RE::BSTextureSet::Textures::kDetailMap));
                    if (util::IsOSkinPath(b.detail)) {
                        b.detail.clear();
                    }
                }
            }
            // a glow-map shape of the baked
            // head (Cubbi's NYRFemaleEyes: glow shader, emissive 1 1 1 x3) - its part's own mesh has no glow
            // The shape's texture set is its
            // head part's own (TNAM, slot 2 empty) - the glow map is taken from the glow material itself
            const bool glowMat = shader && mat->GetFeature() == RE::BSShaderMaterial::Feature::kGlowMap;
            if (glowMat || part->type == RE::BGSHeadPart::HeadPartType::kEyes) {
                std::string glowPath;
                if (glowMat) {
                    auto glowTex = static_cast<RE::BSLightingShaderMaterialGlowmap*>(mat)->glowTexture.get();
                    glowPath = glowTex && glowTex->name.c_str() ? LoaderPath(glowTex->name.c_str()) : std::string();
                    if (glowPath.empty()) {
                        glowPath = LoaderPath(SetPath(set, RE::BSTextureSet::Textures::kGlowMap));
                    }
                }
                if (!glowMat || glowPath.empty()) {
                    logger::info("RealMenu: {} - eye / glow shape {}: no glow kept (material feature {}, glow flag {}, glow map '{}')",
                        a_npc->GetDisplayFullName(), part->formEditorID.c_str(), static_cast<int>(mat->GetFeature()),
                        shader && shader->flags.all(RE::BSShaderProperty::EShaderPropertyFlag::kGlowMap), glowPath);
                } else {
                    const RE::NiColor c = shader->emissiveColor ? *shader->emissiveColor : RE::NiColor(1.0f, 1.0f, 1.0f);
                    b.glows[part->formEditorID.c_str()] = { glowPath, std::format("{:.4f}", c.red), std::format("{:.4f}", c.green),
                        std::format("{:.4f}", c.blue), std::format("{:.4f}", shader->emissiveMult) };
                }
            }
            if (part->type == RE::BGSHeadPart::HeadPartType::kHair && !hairTint && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                hairTint = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
            }
        }
        if (b.shapes.empty()) {
            return;
        }
        std::string face;
        if (auto it = b.shapes.find(b.face); it != b.shapes.end()) {
            face = it->second[0];
        }
        logger::info("RealMenu: {} - its baked FaceGen head's textures kept ({} shapes, face '{}': {}{}) - put back after its head is rebuilt",
            a_npc->GetDisplayFullName(), b.shapes.size(), b.face, face.empty() ? "-" : face,
            b.glows.empty() ? std::string() : std::format("; {} glow shape(s)", b.glows.size()));
        for (const auto& [name, tint] : BakedNifHairTints(base)) {
            if (b.hairTints.contains(name)) {
                b.hairTints[name] = tint;
            }
        }
        g_bakedTex = std::move(b);
        g_bakedTexBase = base->GetFormID();
        auto form = base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
        if (!hairTint || !form || HairColourPicked(base)) {
            return;  // a picked colour stays / no colour form: KeepShownHairColor writes the shown colour at Done (0.4.266)
        }
        auto byte = [](float v) { return static_cast<int>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f)); };
        const int  shown[3] = { byte(hairTint->red), byte(hairTint->green), byte(hairTint->blue) };
        const int  record[3] = { form->color.red, form->color.green, form->color.blue };
        bool       differs = false;
        for (int k = 0; k < 3; ++k) {
            differs |= std::abs(shown[k] - std::min(255, record[k] * 2)) > 3;
        }
        if (!differs) {
            return;
        }
        const auto rgb = static_cast<std::uint32_t>((shown[0] + 1) / 2) << 16 | static_cast<std::uint32_t>((shown[1] + 1) / 2) << 8 |
                         static_cast<std::uint32_t>((shown[2] + 1) / 2);
        logger::info("RealMenu: {} - its baked hair shows {:02X}{:02X}{:02X}, its hair colour {:02X}{:02X}{:02X} gives {:02X}{:02X}{:02X} - hair colour set to {:06X}",
            a_npc->GetDisplayFullName(), shown[0], shown[1], shown[2], record[0], record[1], record[2], std::min(255, record[0] * 2),
            std::min(255, record[1] * 2), std::min(255, record[2] * 2), rgb);
        SetSessionHairColor(a_npc, rgb);
    }

    // Main thread - a_shader's material becomes a glow-map material with the baked glow
    // (a_glow = glow map path, emissive r g b, mult) when it has none: a new material copies the base members (textures,
    // colours), gets the glow map and replaces the old one (the shader keeps its own copy), then the glow flags,
    // emissive colour / strength and the geometry setup. False: already glowing or the glow map can't be loaded.
    bool PutGlowBack(RE::BSGeometry* a_geo, RE::BSLightingShaderProperty* a_shader, RE::BSLightingShaderMaterialBase* a_mat,
        const std::array<std::string, 5>& a_glow)
    {
        using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
        using Flag8 = RE::BSShaderProperty::EShaderPropertyFlag8;
        auto number = [](const std::string& a_text, float a_default) {
            float v = a_default;
            std::from_chars(a_text.data(), a_text.data() + a_text.size(), v);
            return v;
        };
        const RE::NiColor color(number(a_glow[1], 1.0f), number(a_glow[2], 1.0f), number(a_glow[3], 1.0f));
        const float       mult = number(a_glow[4], 1.0f);
        if (a_mat->GetFeature() == RE::BSShaderMaterial::Feature::kGlowMap && a_shader->flags.all(Flag::kGlowMap)) {
            return false;
        }
        RE::NiPointer<RE::NiTexture> tex;
        RE::BSShaderManager::GetTexture(LoaderPath(a_glow[0]).c_str(), true, tex, false);
        RE::NiPointer<RE::NiSourceTexture> glowTex(netimmerse_cast<RE::NiSourceTexture*>(tex.get()));
        if (!glowTex) {
            return false;
        }
        auto temp = RE::BSLightingShaderMaterialBase::CreateMaterial<RE::BSLightingShaderMaterialGlowmap>();
        if (!temp) {
            return false;
        }
        temp->CopyBaseMembers(a_mat);
        temp->glowTexture = glowTex;
        // 0.5.106 (user crash 2026-12-16 01:48:27, render of NYRFemaleEyes' Glowmap material: 'mov rax, [rcx+0x48]',
        // rcx garbage; 0.5.105's first put-back showed the whole eye glowing in the wrong colour): the rebuilt eye's
        // own mesh is an env-map eye (EyeballsFemale.nif flags1 bit 7) - with the EnvMap flag still on, the renderer
        // read env texture fields past the end of the smaller Glowmap material. Every flag of another material type
        // goes off first, then the glow flags (skee's order: flags, SetMaterial, setup).
        for (const auto flag : { Flag8::kEnvMap, Flag8::kEyeReflect, Flag8::kEnvmapLightFade, Flag8::kParallax,
                 Flag8::kParallaxOcclusion, Flag8::kMultiLayerParallax, Flag8::kFace, Flag8::kFaceGenRGBTint, Flag8::kHairTint,
                 Flag8::kMultiTextureLandscape, Flag8::kSnow, Flag8::kTreeAnim, Flag8::kMultipleTextures }) {
            a_shader->SetFlags(flag, false);
        }
        a_shader->SetFlags(Flag8::kGlowMap, true);
        a_shader->SetFlags(Flag8::kOwnEmit, true);
        a_shader->SetMaterial(temp, true);  // the shader keeps its own copy (skee does the same)
        temp->~BSLightingShaderMaterialGlowmap();
        RE::free(temp);
        if (a_shader->emissiveColor) {
            *a_shader->emissiveColor = color;
        }
        a_shader->emissiveMult = mult;
        a_shader->SetupGeometry(a_geo);
        a_shader->FinishSetupGeometry(a_geo);
        return true;
    }

    // a_mat shows the normal map Mu Dynamic NormalMap made from a_path: that file is on, only better shaded.
    bool DynamicNormalOf(RE::BSLightingShaderMaterialBase* a_mat, const std::string& a_path)
    {
        const auto  shown = a_mat->normalTexture.get();
        const char* name = shown ? shown->name.c_str() : nullptr;
        const auto  source = util::DynamicNormalSource(name ? name : "");
        return !source.empty() && TexKeyOf(source.c_str()) == TexKeyOf(a_path.c_str());
    }

    // The texture a material shows in kBakedSlots[a_slot] is not a_path's. The game's head build puts the race's normal and
    // subsurface maps on a face without touching its texture set, so the set's paths alone don't tell. None = false.
    bool ShownTextureDiffers(RE::BSLightingShaderMaterialBase* a_mat, std::size_t a_slot, bool a_facegen, const std::string& a_path)
    {
        const RE::NiSourceTexture* shown = nullptr;
        switch (a_slot) {
        case 0:
            shown = a_mat->diffuseTexture.get();
            break;
        case 1:
            if (DynamicNormalOf(a_mat, a_path)) {
                return false;
            }
            shown = a_mat->normalTexture.get();
            break;
        case 2:
            shown = a_facegen ? static_cast<RE::BSLightingShaderMaterialFacegen*>(a_mat)->subsurfaceTexture.get() : nullptr;
            break;
        case 3:
            shown = a_mat->specularBackLightingTexture.get();
            break;
        }
        const char* name = shown ? shown->name.c_str() : nullptr;
        return name && *name && TexKeyOf(name) != TexKeyOf(a_path.c_str());
    }

    // Main thread: a_npc's baked textures (session, else its own look file's) put back on its shapes that show other
    // paths. Returns the shape names they cover (PartTexturesFollow leaves those alone).
    std::set<std::string> BakedTexturesFollow(RE::Actor* a_npc)
    {
        std::set<std::string> covered;
        auto                  base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto                  faceNode = a_npc ? a_npc->GetFaceNode() : nullptr;
        auto                  race = a_npc ? a_npc->GetRace() : nullptr;
        if (!base || !faceNode || !race || !race->GetFormEditorID()) {
            return covered;
        }
        const BakedTextures* data = nullptr;
        auto                 session = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        if (a_npc->IsPlayerRef()) {
            data = PlayerTextures();
        } else if (session.get() == a_npc) {
            data = g_bakedTex && g_bakedTexBase == base->GetFormID() ? &*g_bakedTex : nullptr;
        } else if (const auto name = ExtraLookName(a_npc); !name.empty()) {
            auto it = g_bakedTexLooks.find(name);
            if (it == g_bakedTexLooks.end()) {
                std::optional<BakedTextures> read;
                try {
                    const auto look = LookCache::Read(PresetJslot(name));
                    if (look->root.is_object() && look->root.contains("srmnpcBakedTextures")) {
                        read = BakedTexturesOfLook(look->root, base);
                    }
                } catch (const std::exception&) {
                }
                it = g_bakedTexLooks.emplace(name, std::move(read)).first;
            }
            data = it->second ? &*it->second : nullptr;
        }
        if (!data || data->race != race->GetFormEditorID() || data->female != base->IsFemale()) {
            return covered;
        }
        BakedHairTintsFollow(a_npc, *data);
        int         fixed = 0;
        std::string names;
        for (const auto& [name, paths] : data->shapes) {
            if (data->faceDropped && name == data->face) {
                continue;
            }
            RE::BSGeometry*               geo = nullptr;
            RE::BSLightingShaderProperty* shader = nullptr;
            auto                          mat = ShapeMaterial(faceNode, name.c_str(), &geo, &shader);
            if (!mat || !geo) {
                continue;
            }
            covered.insert(name);
            // OSkin NG gives face and body one skin and puts it on again itself after each rebuild. Its files are never put back from a
            // look (it may give another skin now, or the pack is gone), and a mesh that wears its skin is left alone.
            if (std::ranges::any_of(paths, [](const std::string& a_p) { return util::IsOSkinPath(a_p); }) || ShowsOSkin(mat)) {
                static bool logged = false;
                if (!std::exchange(logged, true)) {
                    logger::info("RealMenu: {} - shape {}: its skin is left to OSkin NG (logged once)", a_npc->GetDisplayFullName(), name);
                }
                continue;
            }
            auto cur = mat->textureSet.get();
            bool differs = false;
            const bool facegen = mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen;
            std::string shown;  // slots whose set path was right but not the texture on the material
            for (std::size_t i = 0; i < kBakedSlots.size(); ++i) {
                if (paths[i].empty() || (i == 2 && !facegen)) {
                    continue;  // slot 2 is only put on a FaceGen material (below)
                }
                if (TexKeyOf(SetPath(cur, kBakedSlots[i]).c_str()) != TexKeyOf(paths[i].c_str())) {
                    differs = true;
                } else if (ShownTextureDiffers(mat, i, facegen, paths[i])) {
                    differs = true;
                    shown += std::format(" + {}", paths[i]);
                }
            }
            if (!differs) {
                continue;
            }
            // The set's own loader
            // (OnLoadTextureSet) also reloaded the face colours from the set's tint path - after Done that is skee's
            // root SRMNPC_<look>.dds, which is not there (the face shows the SRMNPC\ copy) = missing texture, and
            // putting the old tint back afterwards did not hold. Now only these slots' textures are loaded (blocking)
            // and put on the material; the set gets the same paths (no load) so later checks see them.
            RE::NiPointer<RE::NiSourceTexture> loaded[4];
            bool                               missing = false;
            for (std::size_t i = 0; i < kBakedSlots.size(); ++i) {
                if (paths[i].empty() || (i == 2 && !facegen)) {
                    continue;  // slot 2 is the face's subsurface map only on a FaceGen material
                }
                RE::NiPointer<RE::NiTexture> tex;
                RE::BSShaderManager::GetTexture(LoaderPath(paths[i]).c_str(), true, tex, false);
                loaded[i] = RE::NiPointer<RE::NiSourceTexture>(netimmerse_cast<RE::NiSourceTexture*>(tex.get()));
                missing |= !loaded[i];
            }
            if (!loaded[0] || missing) {
                logger::info("RealMenu: {} - shape {}: a baked texture could not be loaded ({}) - left as it is", a_npc->GetDisplayFullName(), name,
                    paths[0]);
                continue;
            }
            RE::NiPointer<RE::BSShaderTextureSet> set(RE::BSShaderTextureSet::Create());
            if (set) {
                for (std::uint32_t t = 0; t < RE::BSTextureSet::Textures::kUsedTotal; ++t) {
                    const auto  slot = static_cast<RE::BSTextureSet::Texture>(t);
                    const char* path = cur ? cur->GetTexturePath(slot) : nullptr;
                    if (path) {
                        set->SetTexturePath(slot, path);
                    }
                }
                for (std::size_t i = 0; i < kBakedSlots.size(); ++i) {
                    if (loaded[i]) {
                        set->SetTexturePath(kBakedSlots[i], LoaderPath(paths[i]).c_str());
                    }
                }
            }
            const auto was = SetPath(cur, RE::BSTextureSet::Textures::kDiffuse);
            mat->diffuseTexture = loaded[0];
            if (loaded[1] && !DynamicNormalOf(mat, paths[1])) {
                mat->normalTexture = loaded[1];
            }
            if (loaded[2]) {
                static_cast<RE::BSLightingShaderMaterialFacegen*>(mat)->subsurfaceTexture = loaded[2];
                mat->rimSoftLightingTexture = loaded[2];  // the set's loader puts slot 2 on both
            }
            if (loaded[3]) {
                mat->specularBackLightingTexture = loaded[3];
            }
            if (set) {
                mat->textureSet = RE::NiPointer<RE::BSTextureSet>(set.get());
            }
            ++fixed;
            names += std::format(" {} ({} -> {}{})", name, was.empty() ? "-" : was, paths[0], shown);
        }
        if (fixed > 0) {
            logger::info("RealMenu: {} - its baked FaceGen textures put back on {} rebuilt shape(s):{}", a_npc->GetDisplayFullName(), fixed, names);
            PartColours::Now(a_npc);  // eyebrows with a dark texture
        }
        // The face's detail map (no Complexion / Skin Texture picked): the record's complexion map otherwise tints it
        if (!data->detail.empty() && !data->detailDropped && !data->faceDropped && !util::IsOSkinPath(data->detail)) {
            RE::BSGeometry*               geo = nullptr;
            RE::BSLightingShaderProperty* shader = nullptr;
            auto                          mat = ShapeMaterial(faceNode, data->face.c_str(), &geo, &shader);
            auto                          cur = mat ? mat->textureSet.get() : nullptr;
            const auto                    was = SetPath(cur, RE::BSTextureSet::Textures::kDetailMap);
            if (mat && geo && mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen && TexKeyOf(was.c_str()) != TexKeyOf(data->detail.c_str()) &&
                !ShowsOSkin(mat)) {
                RE::NiPointer<RE::NiTexture> tex;
                RE::BSShaderManager::GetTexture(data->detail.c_str(), true, tex, false);
                RE::NiPointer<RE::NiSourceTexture> loaded(netimmerse_cast<RE::NiSourceTexture*>(tex.get()));
                RE::NiPointer<RE::BSShaderTextureSet> set(RE::BSShaderTextureSet::Create());
                if (!loaded || !set) {
                    logger::info("RealMenu: {} - its baked face detail map could not be loaded ({}) - left as it is", a_npc->GetDisplayFullName(),
                        data->detail);
                } else {
                    for (std::uint32_t t = 0; t < RE::BSTextureSet::Textures::kUsedTotal; ++t) {
                        const auto  slot = static_cast<RE::BSTextureSet::Texture>(t);
                        const char* path = cur ? cur->GetTexturePath(slot) : nullptr;
                        if (path) {
                            set->SetTexturePath(slot, path);
                        }
                    }
                    set->SetTexturePath(RE::BSTextureSet::Textures::kDetailMap, data->detail.c_str());
                    static_cast<RE::BSLightingShaderMaterialFacegen*>(mat)->detailTexture = loaded;
                    mat->textureSet = RE::NiPointer<RE::BSTextureSet>(set.get());
                    logger::info("RealMenu: {} - its baked face detail map put back ({} -> {})", a_npc->GetDisplayFullName(), was.empty() ? "-" : was,
                        data->detail);
                }
            }
        }
        for (const auto& [name, glow] : data->glows) {  // after the textures (the material may be replaced)
            RE::BSGeometry*               geo = nullptr;
            RE::BSLightingShaderProperty* shader = nullptr;
            auto                          mat = ShapeMaterial(faceNode, name.c_str(), &geo, &shader);
            if (mat && geo && shader && PutGlowBack(geo, shader, mat, glow)) {
                logger::info("RealMenu: {} - shape {}: its baked glow put back ({} x{})", a_npc->GetDisplayFullName(), name, glow[0], glow[4]);
            }
        }
        return covered;
    }

    // 0.4.238 (user video 2026-11-28 18-38-36 + Skin log 18:39:25: after Xina on Nord UBE her brows light while hair
    // black - 00UBE_EMBrow_32_CF shares UBE's brow mesh (!UBE\Brows\FemaleBrows.nif) but has its own texture set
    // (EMB_32.dds); her brow mesh kept the mesh's own FemaleBrow_01.dds, also after Done). Main thread: every head part
    // of hers with a texture set (not the face: its set is her face texture) whose mesh on her face node shows another
    // diffuse texture gets the part's set loaded (the material's own loader, as Skin Texture does).
    void PartTexturesFollow(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto faceNode = a_npc ? a_npc->GetFaceNode() : nullptr;
        if (!base || !faceNode || !base->headParts) {
            return;
        }
        // 0.4.255 (user video 2026-12-02 02-07-42, log 02:08:06: after an Erin Extra Preset load her eyes, emotion eyes
        // and brows got their record sets back - ErinRace's own eye colour / brow type textures thrown away until Done
        // made them again, 'ErinTinted_...'): ErinRace owns its actors' head part textures - leave them.
        if (IsErinRace(a_npc->GetRace())) {
            return;
        }
        // Its baked head is on and not looked at yet (BakedTexturesSnapshot, 1 s after the open): it is right as it is. A check left
        // over from the session before put the part's plain eye textures over Cubbi's own here, glow map gone = the whole eye glows.
        if (auto session = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(); session.get() == a_npc && BakedShownNow(base) &&
                                                                                  !(g_bakedTex && g_bakedTexBase == base->GetFormID())) {
            return;
        }
        const auto baked = BakedTexturesFollow(a_npc);  // its baked FaceGen textures first
        std::vector<RE::BGSHeadPart*> parts;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            if (auto part = base->headParts[i]) {
                parts.push_back(part);
                for (auto extra : part->extraParts) {
                    if (extra) {
                        parts.push_back(extra);
                    }
                }
            }
        }
        int fixed = 0;
        for (auto part : parts) {
            auto set = part->textureSet;
            if (!set || part->type == RE::BGSHeadPart::HeadPartType::kFace || baked.contains(part->formEditorID.c_str())) {
                continue;
            }
            const auto want = TexKeyOf(set->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse));
            auto       obj = want.empty() ? nullptr : faceNode->GetObjectByName(part->formEditorID);
            auto       geo = obj ? obj->AsGeometry() : nullptr;
            auto       prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
            auto       shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            auto       mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!mat) {
                continue;
            }
            const char* nowPath = mat->textureSet ? mat->textureSet->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr;
            if (TexKeyOf(nowPath) == want || ShowsOSkin(mat)) {  // OSkin NG has packs for teeth and ears too
                continue;
            }
            using Load = void (*)(RE::BSShaderMaterial*, std::uint64_t, RE::BSTextureSet*, bool);
            auto load = reinterpret_cast<Load>((*reinterpret_cast<std::uintptr_t**>(mat))[8]);  // OnLoadTextureSet
            mat->diffuseTexture.reset();
            load(mat, 0, set, true);
            REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup1{ Addr::Game(kFaceShaderSetup1) };
            REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup2{ Addr::Game(kFaceShaderSetup2) };
            setup1(shader, geo);
            setup2(shader, geo);
            ++fixed;
            logger::info("RealMenu: {} - head part {} showed {} - its own texture set put on ({})",
                a_npc->GetDisplayFullName(), part->formEditorID.c_str(), nowPath ? nowPath : "-",
                set->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse));
        }
        if (fixed > 0) {
            PartColours::Now(a_npc);
        }
    }

    // Any thread: PartTexturesFollow on a_npc a_ms from now (after a head build / preset load landed).
    void PartTexturesLater(RE::ActorHandle a_npc, int a_ms)
    {
        std::thread([a_npc, a_ms]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
            SKSE::GetTaskInterface()->AddTask([a_npc]() {
                if (auto npc = a_npc.get()) {
                    PartTexturesFollow(npc.get());
                }
            });
        }).detach();
    }

    // Any thread, from the head build hook: a rebuilt head shows its parts' mesh textures until they are put back
    // (part texture sets, baked FaceGen textures). Each loaded actor of a_npc's base that is the session NPC or has
    // an own look gets PartTexturesFollow right after the build, 0.1 s later and once more 0.7 s after a burst.
    void PartTexturesAfterHeadBuild(RE::TESNPC* a_npc)
    {
        static std::mutex                     lock;
        static std::unordered_set<RE::FormID> pending;
        if (!a_npc) {
            return;
        }
        // Main thread: PartTexturesFollow on each loaded actor of that base that is the session NPC or has an own look.
        auto follow = [](RE::FormID a_id) {
            if (a_id == 0x7) {
                PlayerLookFollow();
                return;
            }
            auto lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return;
            }
            auto session = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            for (auto& handle : lists->highActorHandles) {
                auto actor = handle.get();
                auto base = actor ? actor->GetActorBase() : nullptr;
                if (!base || (base->GetFormID() != a_id && !(base->faceNPC && base->faceNPC->GetFormID() == a_id))) {
                    continue;
                }
                bool own = actor.get() == session.get();
                if (!own) {
                    const auto      name = OwnPresetName(actor.get());
                    std::lock_guard guard(g_ownLookLock);
                    own = !name.empty() && g_ownLookFiles.contains(OwnStem(name));
                }
                if (own || LfLookFollow(actor.get())) {
                    PartTexturesFollow(actor.get());
                }
            }
        };
        // Early passes: a rebuilt part whose own texture path is missing shows purple until its textures are put
        // back, so check as soon as the new head can be on the actor (next task, then 0.1 s), not only after 0.7 s.
        const auto id = a_npc->GetFormID();
        SKSE::GetTaskInterface()->AddTask([follow, id]() { follow(id); });
        std::thread([follow, id]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            SKSE::GetTaskInterface()->AddTask([follow, id]() { follow(id); });
        }).detach();
        // Last pass after a burst of builds (skee's own rebuild included).
        {
            std::lock_guard guard(lock);
            if (!pending.insert(id).second) {
                return;  // one late check per burst of builds
            }
        }
        std::thread([follow, id]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(700));
            {
                std::lock_guard guard(lock);
                pending.erase(id);
            }
            SKSE::GetTaskInterface()->AddTask([follow, id]() { follow(id); });
            // once more when everything around a load / Done has settled: the game can paint the hair again after a build
            std::this_thread::sleep_for(std::chrono::milliseconds(2000));
            SKSE::GetTaskInterface()->AddTask([follow, id]() { follow(id); });
        }).detach();
    }

    // 0.5.33 (user video 2026-12-05 18-31-44: Complexion broke Bijin Adrianne's skin - face lighter than its neck, its
    // eye makeup gone): the race's complexions (Imperial female: FemaleHead.dds + one detail map each - freckles, age)
    // share one skin texture and differ only in the detail map. Such a pick keeps the replacer's baked skin (diffuse /
    // normal / subsurface / specular put back) under the complexion's detail map. A complexion with a skin texture of
    // its own (no other complexion of the race shares it) is the user's: the baked face is not put back any more.
    // The complexion on a_npc's face has no skin texture of its own: other complexions of the race share it.
    bool ComplexionIsDetailOnly(RE::Actor* a_npc)
    {
        auto        f = FaceOf(a_npc);
        auto        set = f.mat ? f.mat->textureSet.get() : nullptr;
        const auto  diffuse = TexKeyOf(set ? set->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr);
        auto        race = a_npc ? a_npc->GetRace() : nullptr;
        auto        base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto        face = race && base ? race->faceRelatedData[base->IsFemale() ? 1 : 0] : nullptr;
        auto        sets = face ? face->faceDetailsTextureSets : nullptr;
        std::size_t sharing = 0;
        for (std::uint32_t i = 0; sets && !diffuse.empty() && i < sets->size(); ++i) {
            auto other = (*sets)[i];
            if (other && TexKeyOf(other->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse)) == diffuse) {
                ++sharing;
            }
        }
        return sharing >= 2;
    }

    void BakedTexturesComplexion(RE::Actor* a_npc)
    {
        if (!g_bakedTex) {
            return;
        }
        if (!g_bakedTex->detail.empty() && !std::exchange(g_bakedTex->detailDropped, true)) {
            logger::info("RealMenu: Complexion picked - its baked face detail map is no longer put back");
        }
        if (ComplexionIsDetailOnly(a_npc)) {
            logger::info("RealMenu: Complexion only changes the detail map (the race's complexions share one skin texture) - its baked skin stays under it");
            PartTexturesFollow(a_npc);  // at once, no frame with the race's own skin
            PartTexturesLater(a_npc->GetHandle(), 50);
            return;
        }
        BakedTexturesFaceDropped();
    }

    struct SetFaceDetails
    {
        static void Thunk(RE::RaceSexMenu* a_menu, float a_value, std::uint32_t a_id)
        {
            auto                            npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            RE::NiPointer<RE::BSTextureSet> before;
            // The face's textures now, held over the change: let go, the ones that stay are read from the drive again at each step
            std::array<RE::NiPointer<RE::NiSourceTexture>, 4> held;
            if (auto f = FaceOf(npc ? npc.get() : static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton())); f.mat) {
                held = { f.mat->diffuseTexture, f.mat->normalTexture, f.mat->rimSoftLightingTexture, f.mat->specularBackLightingTexture };
            }
            if (npc) {
                if (auto f = FaceOf(npc.get()); f.mat) {
                    before = f.mat->textureSet;
                }
            }
            Original(a_menu, a_value, a_id);
            if (npc) {
                BakedTexturesComplexion(npc.get());  // 0.5.29; 0.5.33: a detail-only complexion keeps the baked skin
                LogFaceLater(npc->GetHandle(), a_value);
            } else if (auto player = RE::PlayerCharacter::GetSingleton()) {
                PlayerComplexionPicked(ComplexionIsDetailOnly(player));
                LogFaceLater(player->GetHandle(), a_value);
            }
            if (!npc || !before) {
                return;
            }
            auto f = FaceOf(npc.get());
            if (!f.geo || !f.shader || !f.mat) {
                return;
            }
            auto        now = f.mat->textureSet.get();
            const char* diffuse = now ? now->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr;
            if (diffuse && *diffuse) {
                return;
            }
            using Load = void (*)(RE::BSShaderMaterial*, std::uint64_t, RE::BSTextureSet*, bool);
            auto load = reinterpret_cast<Load>((*reinterpret_cast<std::uintptr_t**>(f.mat))[8]);  // OnLoadTextureSet
            f.mat->diffuseTexture.reset();
            load(f.mat, 0, before.get(), true);
            REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup1{ Addr::Game(kFaceShaderSetup1) };
            REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup2{ Addr::Game(kFaceShaderSetup2) };
            setup1(f.shader, f.geo);
            setup2(f.shader, f.geo);
            LogFace(npc.get(), std::format("Skin Texture {}: the race's set has no files - her own face kept", a_value));
            SetErinSkin(npc, static_cast<std::int32_t>(a_value));
            WatchLiveTint();
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // Hooks the ChangeFaceDetails handler's call (bytes checked: a plain call to 955B80).
    void HookSetFaceDetails()
    {
        const auto   site = Addr::Game(kFaceDetailsCall);
        std::int32_t rel = 0;
        std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
        if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
            site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kSetFaceDetails)) {
            logger::warn("RealMenu: Skin Texture call not as expected (another mod hooks it?) - not hooked");
            return;
        }
        SetFaceDetails::Original = SKSE::GetTrampoline().write_call<5>(site, SetFaceDetails::Thunk);
    }
}
