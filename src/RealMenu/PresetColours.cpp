// PresetColours - makeup and colours of a preset: read from its file, put on the session's tint list, written back at Done.

#include "Internal.h"

namespace RealMenu
{
    // The tint list entry whose texture matches a preset's tint texture path (nullptr = none).
    TintEntry* FindTint(const std::string& a_key)
    {
        if (auto list = ShadowTints()) {
            for (auto tint : *list) {
                if (tint && tint->texture && TintKey(tint->texture->textureName.c_str()) == a_key) {
                    return tint;
                }
            }
        }
        return nullptr;
    }

    // The entry gets its own texture object with a_path (the list's textures can be shared with her race's tint
    // templates - never edited). Remembers the original path for the save.
    void SetTintTexture(TintEntry* a_tint, const std::string& a_path, const std::string& a_original)
    {
        if (!a_tint || !a_tint->texture) {
            return;
        }
        if (!g_texOrig.contains(a_tint)) {
            g_texOrig[a_tint] = a_original;
        }
        auto tex = static_cast<RE::TESTexture*>(RE::malloc(sizeof(RE::TESTexture)));
        std::memcpy(static_cast<void*>(tex), a_tint->texture, sizeof(void*));  // vtable
        new (&tex->textureName) RE::BSFixedString(a_path.c_str());
        a_tint->texture = tex;
    }

    // The a_index-th entry of tint type a_type in her list (how the Makeup tab / SKSE number them).
    TintEntry* NthTint(std::uint32_t a_type, std::uint32_t a_index)
    {
        std::uint32_t n = 0;
        if (auto list = ShadowTints()) {
            for (auto tint : *list) {
                if (tint && tint->type == a_type && n++ == a_index) {
                    return tint;
                }
            }
        }
        return nullptr;
    }

    // Main thread: a Makeup tab pick on her (RaceMenu.psc's OnTintColorChange / OnTintTextureChange for her tint
    // list), then her face re-rendered. a_code = type * 1000 + index.
    void ApplyMakeup(bool a_color, const std::string& a_value, std::int32_t a_code)
    {
        if (!g_active) {
            return;
        }
        const auto type = static_cast<std::uint32_t>(a_code / 1000);
        const auto index = static_cast<std::uint32_t>(a_code % 1000);
        auto       tint = NthTint(type, index);
        if (!tint) {
            logger::info("RealMenu: Makeup {} type {} #{} - no such entry in its tint list", a_color ? "colour" : "texture", type, index);
            return;
        }
        if (a_color) {
            std::int64_t color = 0;
            try {
                color = std::stoll(a_value);
            } catch (...) {
                return;
            }
            const auto c = static_cast<std::uint32_t>(color);
            tint->red = static_cast<std::uint8_t>(c >> 16);
            tint->green = static_cast<std::uint8_t>(c >> 8);
            tint->blue = static_cast<std::uint8_t>(c);
            tint->alpha = static_cast<float>(c >> 24) / 255.0f;
            // a Makeup colour is a colour edit too - else LiveTint skipped her face after a head part
            // change (Face Part: new head showed no makeup until Done; for the player the game uses the live list)
            if (!g_tintEdited.exchange(true)) {
                logger::info("RealMenu: a Makeup colour was edited - its face gets the live tint from now on");
            }
        } else {
            SetTintTexture(tint, a_value, tint->texture ? tint->texture->textureName.c_str() : "");
            g_makeupChanged = true;
            logger::info("RealMenu: Makeup type {} #{} texture -> {}", type, index, a_value);
            // a face drawn on its colours file: the new texture is read in the background first (4K files froze the
            // menu at every entry while browsing the texture list), its face follows when it is there
            if (BakedTint::LoadSoon(tint->texture, []() { ColoursSoon(true, false, false); })) {
                return;
            }
        }
        // her face in a session; 0.4.57: a Skin Tone colour pick - her body follows her face (0.4.71: once per frame)
        ColoursSoon(true, a_color && tint->type == 6, false);
    }

    // Main thread: a preset loaded in the menu's Presets tab (0.4.58) - its tints (colour, texture) onto her tint list,
    // matched by texture like LoadPresetTints (a preset's tint index is the saving actor's list order), then her face
    // and body re-coloured. Marked as a colour edit: live tint from now on, colours saved on Done.
    // a preset tint whose texture is in no layer of her list
    // (a RaceMenu makeup texture - FMS blush, SDZ21...: the saving actor had it on a War Paint layer) goes onto a free
    // War Paint layer (type 7, not matched by another preset tint) with its texture swapped, like skee does for the
    // player: the layer at its index first, else the first free one.
    void ApplyPresetTints(const std::vector<PresetTint>& a_tints)
    {
        auto list = g_active ? ShadowTints() : nullptr;
        if (!list) {
            return;
        }
        auto setColor = [](TintEntry* a_entry, std::uint32_t a_color) {
            a_entry->red = static_cast<std::uint8_t>(a_color >> 16);
            a_entry->green = static_cast<std::uint8_t>(a_color >> 8);
            a_entry->blue = static_cast<std::uint8_t>(a_color);
            a_entry->alpha = static_cast<float>(a_color >> 24) / 255.0f;
        };
        int                    matched = 0;
        std::set<TintEntry*>   used;
        std::vector<const PresetTint*> unmatched;
        for (const auto& tint : a_tints) {
            if (auto entry = FindTint(TintKey(tint.texture.c_str()))) {
                setColor(entry, tint.color);
                used.insert(entry);
                ++matched;
            } else {
                unmatched.push_back(&tint);
            }
        }
        int swapped = 0;
        for (const auto* tint : unmatched) {
            auto free = [&](TintEntry* a_e) { return a_e && a_e->texture && a_e->type == 7 && !used.contains(a_e); };
            TintEntry* entry = nullptr;
            if (tint->index >= 0 && static_cast<std::size_t>(tint->index) < list->size() && free((*list)[tint->index])) {
                entry = (*list)[tint->index];
            }
            for (std::size_t i = 0; !entry && i < list->size(); ++i) {
                if (free((*list)[i])) {
                    entry = (*list)[i];
                }
            }
            if (!entry) {
                logger::info("RealMenu: preset tint {} not put on it - no free War Paint layer", tint->texture);
                continue;
            }
            const auto original = g_texOrig.contains(entry) ? g_texOrig[entry] : TintTexture(entry);
            SetTintTexture(entry, tint->texture, original);
            setColor(entry, tint->color);
            used.insert(entry);
            ++swapped;
            logger::info("RealMenu: preset tint {} (preset index {}) put on its War Paint layer {} (was {})", tint->texture, tint->index,
                std::find(list->begin(), list->end(), entry) - list->begin(), original);
        }
        if (swapped) {
            g_makeupChanged = true;  // like a Makeup tab texture pick (saved on Done)
        }
        matched += swapped;
        logger::info("RealMenu: preset loaded in the menu - {} of {} tints put on its tint list ({} layers, {} with a new texture)", matched,
            a_tints.size(), list->size(), swapped);
        if (!matched) {
            return;
        }
        g_tintEdited = true;
        const auto edited = SessionNpc();
        if (ShowsBakedLook() && (!edited || HasFaceFile(edited->GetActorBase()))) {  // back on her own race, colours her original - her FaceGen colours stay
            return;
        }
        REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
        updatePlayerTints();  // her face in a session (new colours, same render target)
        WatchLiveTint();      // and again if skee's head rebuild brings her old tint file back
        if (auto npc = SessionNpc()) {
            ApplyBodyTint(npc.get());  // body = the preset's Skin Tone, like her face
        }
    }

    // Main thread, after ApplyPresetTints (0.4.127): a race / sex look file (SaveSwitchPreset) keeps her picked Makeup
    // textures in "srmnpcTexture"; after a change her list is the race's new one (default textures), so each goes
    // back on its layer (same index in a list built for the same race + sex, else by the original texture).
    // a_path = the preset path the menu read (relative to Data). Other presets have no such field: nothing done.
    void ApplySwitchTextures(const std::string& a_path)
    {
        auto list = g_active ? ShadowTints() : nullptr;
        if (!list) {
            return;
        }
        nlohmann::json root;
        for (const auto& file : { std::filesystem::path("Data") / PathOf(a_path), PathOf(a_path) }) {
            std::ifstream in(file);
            if (in) {
                root = nlohmann::json::parse(in, nullptr, false);
                break;
            }
        }
        if (!root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
            return;
        }
        int set = 0;
        for (const auto& tint : root["tintInfo"]) {
            if (!tint.is_object() || !tint.contains("srmnpcTexture") || !tint["srmnpcTexture"].is_string() || !tint.contains("texture") ||
                !tint["texture"].is_string()) {
                continue;
            }
            const auto original = tint["texture"].get<std::string>();
            const auto picked = tint["srmnpcTexture"].get<std::string>();
            const auto key = TintKey(original.c_str());
            TintEntry* entry = nullptr;
            if (tint.contains("index") && tint["index"].is_number_unsigned()) {
                const auto i = tint["index"].get<std::uint32_t>();
                if (i < list->size() && (*list)[i] && TintKey(TintTexture((*list)[i]).c_str()) == key) {
                    entry = (*list)[i];
                }
            }
            if (!entry) {
                entry = FindTint(key);
            }
            if (!entry) {
                logger::info("RealMenu: Makeup texture {} not put back - no layer with {} in its list", picked, original);
                continue;
            }
            SetTintTexture(entry, picked, original);
            logger::info("RealMenu: Makeup texture put back (race / sex look): {} -> {}", original, picked);
            ++set;
        }
        if (set) {
            g_makeupChanged = true;  // like a Makeup tab texture pick (saved on Done)
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();  // her face with the textures
        }
        NoteExtraFace(root);  // the look on it now
        // a race look kept as original - its colours as they are now on the list are 'original'
        if (root.contains("srmnpcOriginal") && root["srmnpcOriginal"].is_boolean() && root["srmnpcOriginal"].get<bool>()) {
            g_tintsTagged = ShadowColors();
            logger::info("RealMenu: race look tagged ORIGINAL loaded back ({} layers)", g_tintsTagged.size());
            if (auto npc = SessionNpc(); npc) {
                // 0.5.48 (user videos 2026-12-10 09-34-28 / 09-35-31: Delphine, WoS Refined, Breton -> Breton DZ -> Breton:
                // face broken; log: the kept look's skee load gave '+HairFemaleNord05 -0Hair5', face slider 0 = 0.000
                // (plugin -0.300) and both mouths, so its head was built at runtime, not its baked FaceGen head): back
                // on its plugin race + sex, its record gets its plugin head parts, face sliders, hair colour and
                // weight again (as Reset NPC) - its head is its own, so the rebuild shows its baked head again.
                if (auto base = npc->GetActorBase(); base && OnPluginRace(npc.get()) && RestoreOwnLook(base)) {
                    logger::info("RealMenu: {} - back on its own race: its own head parts / face sliders put back on its record",
                        npc->GetDisplayFullName());
                }
                LookIsOriginal(npc->GetActorBase(), nullptr, "race look back");
            }
        }
    }

    // The layer a tintInfo entry was saved from - her list's entry at its "index", if that layer's original
    // texture is a_baseKey (else null: a file saved from another actor's list order, e.g. a Lazy Followers preset).
    // Texture-only matching put a picked texture that is also another layer's own (WarPaint_03) on both layers.
    template <class Json>
    TintEntry* TintAtIndex(const Json& a_tint, const std::string& a_baseKey)
    {
        auto list = ShadowTints();
        if (!list || !a_tint.contains("index") || !a_tint["index"].is_number_unsigned()) {
            return nullptr;
        }
        const auto i = a_tint["index"].template get<std::uint32_t>();
        if (i >= list->size() || !(*list)[i] || !(*list)[i]->texture) {
            return nullptr;
        }
        auto       entry = (*list)[i];
        const auto it = g_texOrig.find(entry);
        const auto original = it != g_texOrig.end() ? it->second : TintTexture(entry);
        return TintKey(original.c_str()) == a_baseKey ? entry : nullptr;
    }

    // Session open: the tint list gets her preset's colours (tintInfo) - her real makeup / skin colour, which her
    // own tint layers don't have (Lazy Followers puts them on her face as the baked .dds only).
    void LoadPresetTints(const std::string& a_name)
    {
        try {
            std::ifstream in(PresetJslot(a_name));
            const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
            if (!root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
                logger::info("RealMenu: preset {} has no tintInfo - tint list = its own tint layers", a_name);
                return;
            }
            int matched = 0;
            for (const auto& tint : root["tintInfo"]) {
                if (!tint.is_object() || !tint.contains("texture") || !tint.contains("color") || !tint["texture"].is_string()) {
                    continue;
                }
                // Its own layer by index first (a picked texture: the layer whose original is srmnpcBase)
                const bool hasBase = tint.contains("srmnpcBase") && tint["srmnpcBase"].is_string();
                const auto texture = tint["texture"].get<std::string>();
                auto       entry = TintAtIndex(tint, TintKey(hasBase ? tint["srmnpcBase"].get<std::string>().c_str() : texture.c_str()));
                if (entry && hasBase && TintKey(TintTexture(entry).c_str()) != TintKey(texture.c_str())) {
                    SetTintTexture(entry, texture, tint["srmnpcBase"].get<std::string>());
                }
                if (!entry) {
                    entry = FindTint(TintKey(texture.c_str()));
                }
                if (!entry && hasBase) {
                    // A Makeup texture picked in an earlier session (0.4.30): the entry with the original texture.
                    const auto base = tint["srmnpcBase"].get<std::string>();
                    if ((entry = FindTint(TintKey(base.c_str()))) != nullptr) {
                        SetTintTexture(entry, tint["texture"].get<std::string>(), base);
                    }
                }
                // A picked texture with no note of the layer's own one, in a list as long as this one: its place in the list
                if (auto list = ShadowTints(); !entry && !hasBase && list && list->size() == root["tintInfo"].size() && tint.contains("index") &&
                                               tint["index"].is_number_unsigned() && tint["index"].get<std::uint32_t>() < list->size()) {
                    entry = (*list)[tint["index"].get<std::uint32_t>()];
                    if (entry && entry->texture && entry->type == 7) {  // War Paint only
                        SetTintTexture(entry, texture, TintTexture(entry));
                    } else {
                        entry = nullptr;
                    }
                }
                if (entry) {
                    const auto color = tint["color"].get<std::uint32_t>();
                    entry->red = static_cast<std::uint8_t>(color >> 16);
                    entry->green = static_cast<std::uint8_t>(color >> 8);
                    entry->blue = static_cast<std::uint8_t>(color);
                    entry->alpha = static_cast<float>(color >> 24) / 255.0f;
                    ++matched;
                }
            }
            logger::info("RealMenu: {} of {} tints set from preset {} ({} in its tint list)", matched, root["tintInfo"].size(), a_name,
                ShadowTints() ? ShadowTints()->size() : 0);
        } catch (const std::exception& e) {
            logger::warn("RealMenu: preset tints not read - {}", e.what());
        }
    }

    // The edited head colours saved as a_dds: the FaceGen tint file copied when the look is the original, else saved by
    // this plugin (RaceMenu 0.5.0) or by skee's own tint export (0.4.20 / 0.4.16) under the game's renderer lock.
    void ExportHeadColour(RE::Actor* a_npc, const std::filesystem::path& a_dds)
    {
        const auto& dds = a_dds;
        const auto skee = Skee::Base();
        // The look is the actor's original - its pre-made FaceGen
        // tint file is its face colour file, never a runtime render (a render of the record colours is darker:
        // Delphine 2026-11-28 23:27, 'face tint read fresh from' the exported render after Done)
        std::string originalWhy;
        std::string copyError;
        const bool  lookOriginal = LookIsOriginal(a_npc->GetActorBase(), &originalWhy, "Done tint export");
        const bool  copied = lookOriginal && Tint::ExportFaceTint(a_npc, dds, copyError, true);
        if (copied) {
            logger::info("RealMenu: look original ({}) - its FaceGen tint file copied to {} (no render)", originalWhy, PathText(dds));
            g_tintFileWritten = true;
        } else if (lookOriginal) {
            logger::warn("RealMenu: look original but its FaceGen tint file could not be copied ({}) - skee exports the render", copyError);
        }
        if (copied) {
            // its FaceGen tint is the file - no skee export
        } else if (std::string_view(Skee::Get().name ? Skee::Get().name : "") == "0.5.0") {
            // RaceMenu 0.5.0's
            // SKSETaskExportTintMask::Run calls actor vfunc +0x380 (Get3D2) and casts it to BSFaceGenNiNode - always
            // null, so it saved nothing; the old .dds came back on its face after Done. This plugin saves the face's
            // tint texture itself (the same read-back as skee 0.4.20, which takes GetFaceNodeSkinned +0x308).
            std::string saveError;
            auto        f = FaceOf(a_npc);
            auto        tint = f.mat && f.mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen ?
                                   static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture.get() :
                                   nullptr;
            if (BakedTint::SaveTexture(tint, dds, saveError)) {
                logger::info("RealMenu: head colour saved by this plugin to {} (RaceMenu 0.5.0's own export saves nothing)", PathText(dds));
                g_tintFileWritten = true;
            } else {
                logger::warn("RealMenu: head colour not saved to {} - {}", PathText(dds), saveError);
            }
        } else if (!skee || !Skee::CodeIs(Skee::Get().exportTintRun, Skee::Get().exportTintBytes)) {
            logger::warn("RealMenu: skee64 tint export not found (not RaceMenu 0.4.20 / 0.4.16?) - head colour not saved");
        } else {
            // SKSETaskExportTintMask: +8 folder, +0x10 file name (no .dds); Run saves *g_thePlayer's face tint.
            struct ExportTask
            {
                void*       vtbl;
                const char* folder;
                const char* name;
            };
            const auto stem = LookFiles::Stem(g_lfPreset);
            ExportTask task{ nullptr, LookFiles::InOwnFolder(g_lfPreset) ? "Data\\Textures\\CharGen\\ShowRaceMenuNPC\\" : "Data\\Textures\\CharGen\\Exported\\",
                stem.c_str() };
            REL::Relocation<void (*)(ExportTask*)> run{ skee + Skee::Get().exportTintRun };
            // 0.4.184 (user 2026-11-25 23:12: game froze here once, at Done after an Erin preset load - skee's export
            // reads her face tint back from the GPU with DirectX::CaptureTexture on the game's immediate D3D11
            // context, not thread-safe): a line before it, so a freeze shows where it stopped. 0.4.185: 0.4.184's
            // own offset (CommonLib RendererData +0x2780) was wrong on 1.6.1170 and crashed - removed.
            // The game's OWN lock / unlock functions are used -
            // exe 0xE44550 / 0xE44570 = 'add rcx, 0x27F0; jmp Enter / LeaveCriticalSection' on the renderer
            // (exe 0x32887C0 = CommonLib Renderer::GetSingleton, ID 411393); skee 0.4.20 takes the same lock
            // (g_renderManager = exe + 0x32887C0, + 0x27F0) around its own D3D work. Bytes checked first.
            auto       renderer = RE::BSGraphics::Renderer::GetSingleton();
            const auto lockAt = Addr::Game(kRendererLock);
            const auto unlockAt = Addr::Game(kRendererUnlock);
            const auto lockBytes = Hex(Addr::Expect(kRendererLock, kRendererLockBytes));
            const bool canLock = renderer && Addr::Supported() &&
                                 std::memcmp(reinterpret_cast<const void*>(lockAt), lockBytes.data(), lockBytes.size()) == 0 &&
                                 std::memcmp(reinterpret_cast<const void*>(unlockAt), lockBytes.data(), lockBytes.size()) == 0;
            logger::info("RealMenu: its head colour export by skee starting ({})",
                canLock ? "game renderer locked" : "renderer lock not as expected - without it");
            if (canLock) {
                REL::Relocation<void (*)(void*)> lock{ lockAt };
                REL::Relocation<void (*)(void*)> unlock{ unlockAt };
                lock(renderer);
                run(&task);
                unlock(renderer);
            } else {
                run(&task);
            }
            logger::info("RealMenu: head colour saved by skee to {}", PathText(dds));
            g_tintFileWritten = true;
        }
    }

    // The session's colours into a preset's tintInfo entries; returns how many were written.
    int ColoursIntoTintInfo(nlohmann::ordered_json& a_root)
    {
        auto& root = a_root;
        int written = 0;
        for (auto& tint : root["tintInfo"]) {
            if (tint.is_object() && tint.contains("texture") && tint["texture"].is_string()) {
                // The entry: one whose original texture is this one's (Makeup texture picked), else by texture.
                const auto key = TintKey(tint["texture"].get<std::string>().c_str());
                const auto baseKey = tint.contains("srmnpcBase") && tint["srmnpcBase"].is_string() ?
                                         TintKey(tint["srmnpcBase"].get<std::string>().c_str()) :
                                         key;
                // Its own layer by index first (Sapphire: WarPaint_03 picked on layer 11 also coloured
                // the race's own WarPaint_03 layer 13 - matched by texture)
                TintEntry*  entry = TintAtIndex(tint, baseKey);
                std::string original;
                if (entry) {
                    if (const auto it = g_texOrig.find(entry); it != g_texOrig.end()) {
                        original = it->second;
                    }
                }
                for (const auto& [e, orig] : g_texOrig) {
                    if (entry) {
                        break;  // found by index
                    }
                    if (TintKey(orig.c_str()) == baseKey) {
                        entry = static_cast<TintEntry*>(e);
                        original = orig;
                        break;
                    }
                }
                if (!entry) {
                    entry = FindTint(key);
                }
                if (entry) {
                    tint["color"] = TintColor(entry);
                    if (!original.empty() && entry->texture) {
                        tint["texture"] = entry->texture->textureName.c_str();
                        if (!tint.contains("srmnpcBase")) {
                            tint["srmnpcBase"] = original;
                        }
                    }
                    ++written;
                }
            }
        }
        // 0.4.141 (Ciel Erin -> Nord + Done: '0 colours written', the reload put her old Erin colours on the Nord
        // head - white marks, darker skin): her race / sex changed in the session -> the file's entries belong to
        // the old list; tintInfo is written new from her list now (skee's layout: color, index, texture; a
        // swapped Makeup texture keeps its original in srmnpcBase).
        if (auto list = ShadowTints(); list && (g_shadowRace != g_openRace || g_shadowFemale != g_openFemale)) {
            auto fresh = nlohmann::ordered_json::array();
            for (std::uint32_t i = 0; i < list->size(); ++i) {
                const auto entry = (*list)[i];
                if (!entry || !entry->texture) {
                    continue;
                }
                nlohmann::ordered_json tint;
                tint["color"] = TintColor(entry);
                tint["index"] = i;
                tint["texture"] = TintTexture(entry);
                if (const auto it = g_texOrig.find(entry); it != g_texOrig.end()) {
                    tint["srmnpcBase"] = it->second;
                }
                fresh.push_back(std::move(tint));
            }
            logger::info("RealMenu: its race / sex changed in the session ({} -> {}) - tintInfo written new from its {} layers",
                g_openRace ? g_openRace->GetFormEditorID() : "?", g_shadowRace ? g_shadowRace->GetFormEditorID() : "?", fresh.size());
            root["tintInfo"] = std::move(fresh);
            written = static_cast<int>(root["tintInfo"].size());
        }
        return written;
    }

    // Menu closing (redirects still on): if a colour changed, her face gets the live tint (the menu's tint render,
    // UpdatePlayerTints - her face in a session), skee's own tint export saves it as her preset's .dds (what Lazy
    // Followers puts on her face), and the colours go into the preset's tintInfo (skin tone = her body colour on load).
    void SaveTints(RE::Actor* a_npc)
    {
        const auto colors = ShadowColors();
        const bool coloursChanged = !colors.empty() && (colors != g_tintsAtOpen || g_makeupChanged);
        g_doneColoursChanged = coloursChanged;  // FinishOwnPreset's baked-head mark
        bool       exportAnyway = false;
        // Also when her own preset of an earlier Done is loaded (g_lfPreset == g_ownPreset): a new version
        if ((g_lfPreset.empty() || g_lfPreset == g_ownPreset) && !g_ownPreset.empty() && (coloursChanged || g_sessionEdited)) {
            StartOwnPreset();  // a default NPC's first edit (0.4.102: any edit) - her own preset from now on
            if (g_ownPresetNew && !coloursChanged) {
                // Colours as they were - her current face tint file is the preset's .dds (no re-render).
                std::string error;
                if (Tint::ExportFaceTint(a_npc, PresetDds(g_ownPreset), error)) {
                    logger::info("RealMenu: its own preset's face tint = its current tint file (colours not edited)");
                } else {
                    // In a session
                    // her face shows this plugin's own tint texture (not a file) - the copy failed and the whole own
                    // preset was removed at Done as incomplete. Now skee exports her live face tint, as for a colour edit.
                    logger::info("RealMenu: its face tint is not a file ({}) - skee exports its live face tint instead", error);
                    exportAnyway = !colors.empty();
                }
            }
        }
        if (g_lfPreset.empty() || colors.empty() || (colors == g_tintsAtOpen && !g_makeupChanged && !exportAnyway)) {
            logger::info("RealMenu: colours {} - nothing saved",
                !g_lfPreset.empty() || !g_ownPreset.empty() ? "unchanged" : "not kept (no preset possible: NPC made while playing)");
            return;
        }
        try {
            LookFiles::BeginFollower(g_lfPreset);
            const auto jslot = PresetJslot(g_lfPreset);
            const auto dds = PresetDds(g_lfPreset);
            BackupOnce(jslot);
            BackupOnce(dds);

            // 0.4.159 (user video 2026-11-20 01-12-19: Redguard UBE face white with the PLAYER's blush after Done +
            // reopen): the 0.4.153 player repaint came right after her render, so skee's export below read the
            // player's colours into her .dds. The repaint waits until the export is done.
            // 0.4.161 (user video 2026-11-20 09-31-43: player's blush in her .dds again after a Done - 0.4.159 worked
            // in the 09:19 run, so timing): the GPU runs the export's work later in the frame; an at-once player
            // repaint could still come before it. The hold is let go 0.5 s later on the main thread, then the repaint.
            struct HoldRepaint  // released on every way out of this block
            {
                HoldRepaint() { g_holdRepaint = true; }
                ~HoldRepaint()
                {
                    std::thread([]() {
                        std::this_thread::sleep_for(std::chrono::milliseconds(500));
                        SKSE::GetTaskInterface()->AddTask([]() {
                            g_holdRepaint = false;
                            RepaintPlayerTint();  // the player's own colours back on the shared target
                        });
                    }).detach();
                }
            };
            std::optional<HoldRepaint> hold;
            hold.emplace();
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();
            LogFace(a_npc, "colours changed, live tint on her face");

            ExportHeadColour(a_npc, dds);
            hold.reset();  // export done - the player's repaint again (0.4.161: 0.5 s later)

            std::ifstream in(jslot);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
                logger::info("RealMenu: {} has no tintInfo - colours not written there", PathText(jslot));
                return;
            }
            const int written = ColoursIntoTintInfo(root);
            std::ofstream out(jslot, std::ios::trunc);
            out << LookText(root, jslot);
            logger::info("RealMenu: {} colours written to {}", written, PathText(jslot));
        } catch (const std::exception& e) {
            logger::warn("RealMenu: colours not saved - {}", e.what());
        }
    }

    // Head parts that can't change shape and have an extracted mesh (FindPlayerMeshes): the player's head with such a part
    // from a preset looks the same after a save load - its preset is not known then.
    PartMeshes            g_playerMeshes;
    std::set<RE::FormID>  g_skinRebuild;                   // actors whose look changed them, 3D not rebuilt yet (g_ownLookLock)
}
