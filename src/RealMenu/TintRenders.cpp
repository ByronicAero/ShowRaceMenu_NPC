// TintRenders - drawing the face colours: the NPC's own face texture, the texture held after Done, the player's face kept as it was.

#include "Internal.h"

namespace RealMenu
{
    void LiveTint();

    // The player's face tint rendered again from her own tint list 1, 3 and 6 s from now (0.4.61), each time only if
    // no session runs. The menu renders into the player's shared "Player face tint" texture; NPC sessions, Restore and
    // the head rebuilds after them left her face showing a stale, pale image (her saved values were intact - Frida).
    void RepaintPlayerFaceLater()
    {
        std::thread([]() {
            for (const int wait : { 1, 2, 3 }) {
                std::this_thread::sleep_for(std::chrono::seconds(wait));
                SKSE::GetTaskInterface()->AddTask([]() {
                    if (!g_active) {
                        REL::Relocation<std::uint32_t (*)()> render{ Addr::Game(kUpdatePlayerTints) };
                        render();
                    }
                });
            }
        }).detach();
    }

    // The colours of the player's body paints as they are now, put back after something wrote the skin colour on every skin-tinted
    // shape. Main thread, within one step: no frame shows them wrong.
    class PlayerPaints
    {
    public:
        PlayerPaints()
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            for (const bool first : { false, true }) {
                if (auto root = player ? player->Get3D(first) : nullptr) {
                    RE::BSVisit::TraverseScenegraphGeometries(root, [this](RE::BSGeometry* a_geo) {
                        const std::string_view name = a_geo->name.c_str() ? a_geo->name.c_str() : "";
                        if (name.find("[Ovl") != std::string_view::npos || name.find("[SOvl") != std::string_view::npos) {
                            if (const auto color = ColorOf(a_geo)) {
                                _paints.push_back({ RE::NiPointer<RE::BSGeometry>(a_geo), *color });
                            }
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
                }
            }
        }

        // How many had another colour.
        int PutBack() const
        {
            int changed = 0;
            for (const auto& paint : _paints) {
                if (auto color = ColorOf(paint.geo.get()); color && !(*color == paint.color)) {
                    *color = paint.color;
                    ++changed;
                }
            }
            return changed;
        }

        std::size_t Count() const { return _paints.size(); }

    private:
        struct Paint
        {
            RE::NiPointer<RE::BSGeometry> geo;
            RE::NiColor                   color;
        };

        // The paint's colour in its material; null when the shape has none.
        static RE::NiColor* ColorOf(RE::BSGeometry* a_geo)
        {
            auto effect = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
            auto shader = effect ? netimmerse_cast<RE::BSLightingShaderProperty*>(effect) : nullptr;
            auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            return mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint ?
                       &static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat)->tintColor :
                       nullptr;
        }

        std::vector<Paint> _paints;
    };

    // The player's skin colour put on the 3D again, the body paints as they are: UpdateSkinColor writes the skin colour on
    // every skin-tinted shape, paints too. Main thread.
    void PlayerSkinKeepPaints()
    {
        const PlayerPaints paints;
        RE::PlayerCharacter::GetSingleton()->UpdateSkinColor();
        const int changed = paints.PutBack();
        logger::info("RealMenu: the player's body colour set again - {} of {} body paint(s) got their own colour back at once", changed, paints.Count());
    }

    // The game's skin recolour of a whole 3D (UpdateModelSkin; RaceMenu's skee64 puts its own in its place, SKSE calls it for
    // Game.UpdateTintMaskColors). It writes the skin colour on the paints too, and RaceMenu.psc puts theirs back only when its
    // script gets to run: grey tattoos for up to a second or two after a save load. Here the player's keep their colour.
    struct SkinRecolour
    {
        static std::uint32_t Thunk(RE::NiAVObject* a_object, RE::NiColorA** a_color)
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            if (!a_object || !player || (a_object != player->Get3D(false) && a_object != player->Get3D(true))) {
                return Original(a_object, a_color);
            }
            const PlayerPaints paints;
            const auto         result = Original(a_object, a_color);
            if (const int changed = paints.PutBack(); changed > 0) {
                static bool logged = false;
                if (!std::exchange(logged, true)) {
                    logger::info("RealMenu: a skin recolour of the player - {} of {} body paint(s) kept their own colour (logged once)", changed, paints.Count());
                }
            }
            return result;
        }
        static inline std::uint32_t (*Original)(RE::NiAVObject*, RE::NiColorA**) = nullptr;
    };

    // Hooks UpdateModelSkin, found through the game's own call in 436000 (bytes checked). skee64's jump at its start is kept: it
    // runs as the original.
    void HookSkinRecolour()
    {
        constexpr std::size_t     kCall = 0x1A;  // the call in 436000
        const auto                paint = Addr::Game(kPaintSkin);
        std::vector<std::uint8_t> bytes;
        for (std::string_view hex = Addr::Expect(kPaintSkin, "4883ec28488b014889542430ff9080030000488bc8488d542430e8"); hex.size() >= 2 && bytes.size() <= kCall;
             hex.remove_prefix(2)) {
            bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
        }
        const auto init = MH_Initialize();
        if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) || bytes.size() <= kCall || bytes[kCall] != 0xE8 ||
            std::memcmp(reinterpret_cast<const void*>(paint), bytes.data(), bytes.size()) != 0) {
            logger::info("RealMenu: the skin recolour was not found as expected - body paints can flash after a save load");
            return;
        }
        const auto target = reinterpret_cast<void*>(paint + kCall + 5 + *reinterpret_cast<const std::int32_t*>(paint + kCall + 1));
        if (MH_CreateHook(target, reinterpret_cast<void*>(&SkinRecolour::Thunk), reinterpret_cast<void**>(&SkinRecolour::Original)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            logger::info("RealMenu: the skin recolour could not be hooked - body paints can flash after a save load");
            return;
        }
        logger::info("RealMenu: skin recolours hooked (SkyrimSE+{:X}) - the player's body paints keep their colours", reinterpret_cast<std::uintptr_t>(target) - REL::Module::get().base());
    }

    // Material values of a lit shader (0.4.22 diagnostic): specular, subsurface, rim, emissive, alpha.
    std::string MatValues(RE::BSLightingShaderProperty* a_shader, RE::BSLightingShaderMaterialBase* a_mat)
    {
        const auto em = a_shader->emissiveColor;
        return std::format(" spec {:.2f} {:.2f} {:.2f} x{:.2f} pow {:.1f} subsurf {:.2f} rim {:.2f} alpha {:.2f} emissive {} x{:.2f}",
            a_mat->specularColor.red, a_mat->specularColor.green, a_mat->specularColor.blue, a_mat->specularColorScale,
            a_mat->specularPower, a_mat->subSurfaceLightRolloff, a_mat->rimLightPower, a_mat->materialAlpha,
            em ? std::format("{:.2f} {:.2f} {:.2f}", em->red, em->green, em->blue) : std::string("-"), a_shader->emissiveMult);
    }

    // 0.4.22 diagnostic: every skin-tinted part of the actor's 3D (body, hands, feet...): name, tint colour, diffuse.
    std::string SkinParts(RE::Actor* a_actor)
    {
        std::string out;
        auto        root = a_actor->Get3D(false);
        if (!root) {
            return " | no 3D";
        }
        RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
            auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
            auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                auto tint = static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat);
                out += std::format(" | SKIN '{}' tintColor {:.3f} {:.3f} {:.3f} diffuse {}{}", a_geo->name.c_str(), tint->tintColor.red,
                    tint->tintColor.green, tint->tintColor.blue, TexName(mat->diffuseTexture.get()), MatValues(shader, mat));
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return out.empty() ? " | no skin-tinted parts" : out;
    }

    // 0.4.5 diagnostic: what the actor's loaded face shows - shader flags, material feature, its textures and its
    // texture set's paths, the base's face details set (Skin Texture). One block in the log.
    void LogFace(RE::Actor* a_actor, std::string_view a_when)
    {
        if (!a_actor) {
            return;
        }
        std::string out = std::format("RealMenu: FACE {} [{:08X}] {}:", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_when);
        auto        base = a_actor->GetActorBase();
        auto        details = base && base->headRelatedData ? base->headRelatedData->faceDetails : nullptr;
        out += std::format(" faceDetails {:08X}", details ? details->GetFormID() : 0);
        if (details) {
            for (std::uint32_t i = 0; i < RE::BSTextureSet::Textures::kUsedTotal; ++i) {
                const char* p = details->textures[i].textureName.c_str();
                out += std::format(" [{}]{}", i, p && *p ? p : "-");
            }
        }
        auto obj = a_actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace);
        auto geo = obj ? obj->AsGeometry() : nullptr;
        auto prop = geo ? geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
        auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
        if (!mat) {
            logger::info("{} | no face material", out);
            return;
        }
        out += std::format(" | face '{}' flags {:X} feature {} diffuse {} normal {}", obj->name.c_str(), shader->flags.underlying(),
            static_cast<int>(mat->GetFeature()), TexName(mat->diffuseTexture.get()), TexName(mat->normalTexture.get()));
        if (mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen) {
            auto fg = static_cast<RE::BSLightingShaderMaterialFacegen*>(mat);
            out += std::format(" tint {} detail {} subsurface {}", TexName(fg->tintTexture.get()), TexName(fg->detailTexture.get()),
                TexName(fg->subsurfaceTexture.get()));
            out += MatValues(shader, mat);
        } else if (mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
            auto tint = static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat);
            out += std::format(" tintColor {:.3f} {:.3f} {:.3f}", tint->tintColor.red, tint->tintColor.green, tint->tintColor.blue);
        }
        if (auto set = mat->textureSet.get()) {
            out += " | set";
            for (std::uint32_t i = 0; i < RE::BSTextureSet::Textures::kUsedTotal; ++i) {
                const char* p = set->GetTexturePath(static_cast<RE::BSTextureSet::Texture>(i));
                out += std::format(" [{}]{}", i, p && *p ? p : "-");
            }
        }
        out += SkinParts(a_actor);
        logger::info("{}", out);
    }

    using util::Face;

    // 0.4.256 (user video 2026-12-02 02-23-12, log 02:24:35-37: Delphine High Elf face PALE for ~3 s after Done - her
    // rebuild got the game's own render of her record tints (no file name) while FinishOwnPreset waited for skee's .dds).
    // Main thread, session end: if Done made an own preset and her face shows the session's render, that render is kept
    // for her until the preset's tint file is on her face (or 15 s pass).
    void HoldDoneTint(RE::Actor* a_npc)
    {
        auto f = FaceOf(a_npc);
        if (!a_npc || !g_ownTint || !f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen ||
            static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture.get() != g_ownTint.get()) {
            return;
        }
        auto          base = a_npc->GetActorBase();
        std::uint32_t ticket = 0;
        {
            std::lock_guard lock(g_doneTintLock);
            g_doneTint = g_ownTint;
            g_doneTintActor = a_npc->GetFormID();
            g_doneTintBase = base ? base->GetFormID() : 0;
            g_doneTintWant = LookFiles::Stem(g_ownPreset);
            for (auto& c : g_doneTintWant) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            ticket = ++g_doneTintTicket;
        }
        logger::info("RealMenu: Done - the menu's face colours stay on {} until its own preset's tint file is on", a_npc->GetDisplayFullName());
        std::thread([ticket]() {
            std::this_thread::sleep_for(std::chrono::seconds(15));
            SKSE::GetTaskInterface()->AddTask([ticket]() {
                bool same = false;
                {
                    std::lock_guard lock(g_doneTintLock);
                    same = g_doneTintTicket == ticket;
                }
                if (same) {
                    ReleaseDoneTint("15 s passed");
                }
            });
        }).detach();
    }

    // The held render dropped (the face keeps its own reference until its next build).
    void ReleaseDoneTint(std::string_view a_why)
    {
        std::lock_guard lock(g_doneTintLock);
        if (!g_doneTint) {
            return;
        }
        g_doneTint.reset();
        g_doneTintActor = 0;
        g_doneTintBase = 0;
        ++g_doneTintTicket;
        logger::info("RealMenu: the menu's face colours released ({})", a_why);
    }

    // After a 3D update / head build of the held actor: its face shows the game's own render (no file name)
    // -> the held render back on. A named tint (preset .dds, its fresh copy, a FaceGen file) -> released.
    void KeepDoneTint(RE::Actor* a_actor, std::string_view a_why)
    {
        if (g_active || !a_actor) {
            return;
        }
        RE::NiPointer<RE::NiSourceTexture> held;
        {
            std::lock_guard lock(g_doneTintLock);
            if (!g_doneTint || a_actor->GetFormID() != g_doneTintActor) {
                return;
            }
            held = g_doneTint;
        }
        auto f = FaceOf(a_actor);
        if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
            return;
        }
        auto       facegen = static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat);
        const auto now = facegen->tintTexture.get();
        if (now == held.get()) {
            return;
        }
        const char* name = now && now->name.c_str() ? now->name.c_str() : "";
        // The preset's own
        // <name>.dds path is the SAME file every Done, and the game keeps the first-loaded copy of a path in memory -
        // only the fresh copy (Textures\CharGen\Exported\SRMNPC\..., PutFreshTint) or her baked FaceGen file are her
        // real colours. Anything else (no name, the in-memory <preset>.dds) gets the menu's colours again.
        std::string low = name;
        for (auto& c : low) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        std::string want;
        {
            std::lock_guard lock(g_doneTintLock);
            want = g_doneTintWant;
        }
        // This Done's own preset has a new file name - its .dds is her real colours too
        if (LookFiles::IsCopy(low) ||
            low.find("facegendata") != std::string::npos ||
            (!want.empty() && low.find(want + ".dds") != std::string::npos)) {
            ReleaseDoneTint(std::format("{} on its face", name));
            return;
        }
        // The held texture's
        // render target is shared with the game's own NPC tint renders - Done's rebuild had drawn her RECORD (Breton)
        // colours into it. The session's colour list (g_shadow, kept after the session) is drawn into it again first.
        REL::Relocation<void* (*)(void*)>                      listOf{ Addr::Game(kTintListOf) };
        REL::Relocation<bool (*)(void*, RE::NiSourceTexture*)> apply{ Addr::Game(kApplyMasks) };
        // a colours file drawn by BakedTint (its own size) the same way again; the game's render only into a
        // texture of the game's size
        const bool gameSize = g_ownTintW == *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth)) &&
                              g_ownTintH == *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight));
        if (!g_shadow || !(BakedTint::Render(listOf(g_shadow + TintListOffset()), held.get(), g_shadowRace, g_shadowFemale) ||
                             (gameSize && apply(listOf(g_shadow + TintListOffset()), held.get())))) {
            ReleaseDoneTint("the menu's colours could not be drawn again");
            return;
        }
        facegen->tintTexture = held;
        logger::info("RealMenu: {} - the game's own face render replaced by the menu's colours ({})", a_actor->GetDisplayFullName(), a_why);
    }

    // Any thread, from the head build hook - KeepDoneTint on the held actor next frame if a_npc is its base.
    void KeepDoneTintAfterHeadBuild(RE::TESNPC* a_npc)
    {
        RE::FormID actor = 0;
        {
            std::lock_guard lock(g_doneTintLock);
            if (!g_doneTint || !a_npc || a_npc->GetFormID() != g_doneTintBase) {
                return;
            }
            actor = g_doneTintActor;
        }
        SKSE::GetTaskInterface()->AddTask([actor]() {
            KeepDoneTint(RE::TESForm::LookupByID<RE::Actor>(actor), "head built");
        });
    }

    // Diagnostic (0.4.14): the actor's face 1 s after the last Skin Texture change (after Erin / skee changed it).
    void LogFaceLater(RE::ActorHandle a_actor, float a_value)
    {
        static std::atomic<std::uint32_t> ticket{ 0 };
        const auto                        mine = ++ticket;
        std::thread([a_actor, a_value, mine]() {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            if (ticket != mine) {
                return;  // a newer change logs instead
            }
            SKSE::GetTaskInterface()->AddTask([a_actor, a_value]() {
                auto actor = a_actor.get();
                if (!actor) {
                    return;
                }
                LogFace(actor.get(), std::format("1 s after Skin Texture {}", a_value));
                SkinTrace::Dump3D(actor.get(), std::format("1 s after Skin Texture {}", a_value));
            });
        }).detach();
    }

    // Her face's current tint texture (null if none / not a FaceGen face).
    RE::NiSourceTexture* FaceTint(RE::Actor* a_actor)
    {
        auto f = FaceOf(a_actor);
        if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
            return nullptr;
        }
        return static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture.get();
    }

    // Main thread: a_tint put on the actor's face as its colours. False without a FaceGen face.
    bool SetFaceTint(RE::Actor* a_actor, RE::NiSourceTexture* a_tint)
    {
        auto f = FaceOf(a_actor);
        if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
            return false;
        }
        static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat)->tintTexture = RE::NiPointer<RE::NiSourceTexture>(a_tint);
        REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup1{ Addr::Game(kFaceShaderSetup1) };
        REL::Relocation<void (*)(RE::BSLightingShaderProperty*, RE::BSGeometry*)> setup2{ Addr::Game(kFaceShaderSetup2) };
        setup1(f.shader, f.geo);
        setup2(f.shader, f.geo);
        return true;
    }

    // Main thread (0.4.60): her preset's tint file put on her face through a one-off copy. The game keeps a loaded
    // texture by its path, so after Restore the head rebuild found the session's Vicky.dds still in memory and kept it
    // (user screenshot). The file is copied to Textures\CharGen\Exported\ShowRaceMenuNPC\<name>_<n>.dds (0.5.34; was SRMNPC) (a path never loaded
    // before), loaded, and put on her face; older copies are deleted. False if face / file / load is missing.
    bool PutFreshTint(RE::Actor* a_npc, const std::string& a_preset)
    {
        static std::uint32_t counter = 0;
        auto                 f = FaceOf(a_npc);
        if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
            return false;
        }
        const auto      file = PresetDds(a_preset);
        const auto      dir = std::filesystem::path(LookFiles::Copies());
        const auto      name = std::format("{}_{}.dds", PathText(PathOf(LookFiles::Stem(a_preset)).filename()), ++counter);
        std::error_code ec;
        if (!std::filesystem::exists(file, ec)) {
            return false;
        }
        std::filesystem::create_directories(dir, ec);
        for (const auto& old : std::filesystem::directory_iterator(dir, ec)) {  // copies of earlier calls
            std::error_code ignore;
            std::filesystem::remove(old.path(), ignore);
        }
        std::filesystem::copy_file(file, dir / name, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            logger::warn("RealMenu: tint file copy failed - {}", ec.message());
            return false;
        }
        RE::NiPointer<RE::NiTexture> tex;
        auto                         path = PathText(dir / name).substr(5);  // without "Data/"
        std::ranges::replace(path, '/', '\\');
        RE::BSShaderManager::GetTexture(path.c_str(), true, tex, false);
        auto source = tex ? netimmerse_cast<RE::NiSourceTexture*>(tex.get()) : nullptr;
        if (!source) {
            logger::warn("RealMenu: {} not loaded - its face keeps its tint", path);
            return false;
        }
        SetFaceTint(a_npc, source);
        logger::info("RealMenu: its face tint read fresh from {} ({})", PathText(file), path);
        LookPack::QueueCopies();
        return true;
    }

    // After Restore / a Done that wrote her tint file (0.4.60): for 8 s her face is checked every 0.5 s; whenever a head
    // rebuild (ours, Lazy Followers' preset apply on 3D load) put the in-memory <preset>.dds back, the fresh copy goes on.
    // 0.4.268 (user video 2026-12-03 01-21-35: Ciel Erin -> Imperial, Done, open again = Erin's cheek blush on the
    // Imperial face; log: 'menu opened ... tint Textures\CharGen\Exported\Ciel.dds'): the game keeps the FIRST
    // Ciel.dds it loaded (Erin's, from the first session) by its path, so every later head build showed it.
    // a_session: while a RaceMenu session on her is open (the whole session; the menu's own rebuilds read the old
    // one again). a_onlyPresetPath: only the in-memory <preset>.dds is replaced (a Done that wrote no colours).
    // Right after each head build of the actor it is checked too (FreshTintAfterBuild): the old colours are not seen until the next 0.5 s.
    struct FreshWatch
    {
        RE::ActorHandle actor;
        std::string     preset;
        bool            session = false, onlyPresetPath = false;
        RE::NiPointer<RE::NiSourceTexture> tint;  // the file's colours, loaded already: put on again without reading it (64 MB for a 4096 one)
    };

    FreshWatch                 g_freshWatch;        // main thread
    std::atomic<std::uint32_t> g_freshTicket{ 0 };  // a new watch ends the one before
    std::atomic<RE::FormID>    g_freshActor{ 0 };   // the watched actor / its base, 0 = no watch now
    std::atomic<RE::FormID>    g_freshBase{ 0 };

    // Main thread: one check of the watched face. a_built: right after a head build - only the old file or the game's own render
    // (no name) is replaced then, the session's render still on the face is right.
    void CheckFreshTint(std::uint32_t a_ticket, bool a_built)
    {
        auto& w = g_freshWatch;
        auto  npc = w.actor.get();
        if (g_freshTicket != a_ticket || !g_freshActor || g_active != w.session || !npc || (w.session && npc.get() != SessionNpc().get())) {
            return;
        }
        const auto tint = FaceTint(npc.get());
        if (!tint || tint == w.tint.get()) {
            return;
        }
        const auto now = Lower(TexName(tint));
        if (LookFiles::IsCopy(now) || now == "player face tint") {
            return;  // already the fresh copy (or a session's live render)
        }
        const bool old = LookFiles::IsColoursOf(now, w.preset);
        const bool render = now == "-";                       // the game's own render has no name
        const bool known = render && !w.session && w.tint;  // Done without a colour change: the colours from before it
        if ((w.session || w.onlyPresetPath || (a_built && !render)) && !old && !known) {
            return;  // not the in-memory preset file (her session render, a FaceGen file)
        }
        if (w.session && (g_tintEdited || g_makeupChanged)) {
            LiveTint();  // colours edited or race changed since the opening: the session's, not the saved file's
            return;
        }
        // The in-memory <preset>.dds, or the game's own render of her default tints (no file name).
        if (w.tint) {
            SetFaceTint(npc.get(), w.tint.get());
            logger::info("RealMenu: {} - its face colours put back ({})", npc->GetDisplayFullName(), old ? "an old file was on" : "the game's own render was on");
        } else if (PutFreshTint(npc.get(), w.preset)) {
            w.tint = RE::NiPointer<RE::NiSourceTexture>(FaceTint(npc.get()));
        }
    }

    // Any thread: a head build / 3D update of this actor or base is done - the watched face is checked next frame.
    void FreshTintAfterBuild(RE::FormID a_actorOrBase)
    {
        if (a_actorOrBase && (a_actorOrBase == g_freshActor || a_actorOrBase == g_freshBase)) {
            SKSE::GetTaskInterface()->AddTask([ticket = g_freshTicket.load()]() { CheckFreshTint(ticket, true); });
        }
    }

    // A reset of a_npc begins: the colours of its last edit are not put on any more. The watch after Done saw the reset's rebuilds without
    // a colours file for a moment and put the edit's makeup back on.
    void ForgetEditedTint(RE::Actor* a_npc)
    {
        if (!a_npc) {
            return;
        }
        if (g_freshActor == a_npc->GetFormID()) {
            ++g_freshTicket;  // ends the watch, also a check that waits for the next frame
            g_freshActor = 0;
            g_freshBase = 0;
            logger::info("RealMenu: {} - the colours of its last edit are no longer kept on its face (reset)", a_npc->GetDisplayFullName());
        }
        bool held = false;
        {
            std::lock_guard lock(g_doneTintLock);
            held = g_doneTint && g_doneTintActor == a_npc->GetFormID();
        }
        if (held) {
            ReleaseDoneTint("reset");
        }
    }

    // Main thread: starts the watch above. a_same: a loaded texture with the same colours as the preset's file, if there is one.
    void WatchFreshTint(RE::Actor* a_npc, const std::string& a_preset, bool a_session, bool a_onlyPresetPath, RE::NiPointer<RE::NiSourceTexture> a_same)
    {
        const auto mine = ++g_freshTicket;
        auto       base = a_npc->GetActorBase();
        g_freshWatch = { a_npc->GetHandle(), a_preset, a_session, a_onlyPresetPath, std::move(a_same) };
        g_freshActor = a_npc->GetFormID();
        g_freshBase = base ? base->GetFormID() : 0;
        CheckFreshTint(mine, true);  // its rebuild can be done already: right in this frame
        FreshTintAfterBuild(g_freshActor);
        std::thread([mine, a_session]() {
            for (int i = 0; g_freshTicket == mine && (a_session ? i < 14400 : i < 16); ++i) {  // session: up to 2 h
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                if (a_session && !g_active) {
                    break;
                }
                SKSE::GetTaskInterface()->AddTask([mine]() { CheckFreshTint(mine, false); });
            }
            SKSE::GetTaskInterface()->AddTask([mine]() {
                if (g_freshTicket == mine) {
                    g_freshActor = 0;
                    g_freshBase = 0;
                    g_freshWatch = {};  // the texture is only the face's again
                }
            });
        }).detach();
    }

    // In a session the player's face showed HER colours (Orc
    // green, Dark Elf grey): UpdatePlayerTints (954AE0) rendered her tint list into the ONE shared render target
    // "Player face tint" that the player's face uses too. Now, while the session's redirects are on (g_slots[1]),
    // every UpdatePlayerTints call renders her list into a texture of her own, made the way the game's NPC head build
    // makes one (new NiSourceTexture + render texture of the face tint size, ApplyMasksToRenderTarget), and puts it
    // on her face. The player's render target is never touched in a session. Dropped at the session's end (g_ownTint).

    // Main thread: her session tint list rendered into her own texture, put on her face. False if she has no face.
    bool RenderOwnTint()
    {
        auto npc = SessionNpc();
        auto f = FaceOf(npc.get());
        if (!npc || !g_shadow || !f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
            return false;
        }
        // The texture is made at the size BakedTint draws
        // its colours file at; the game's own render always gets the game's size (made again when the size changes).
        const auto gameW = *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth));
        const auto gameH = *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight));
        auto       makeTint = [](std::uint32_t a_w, std::uint32_t a_h) {
            static const RE::BSFixedString                                       name("ShowRaceMenuNPC face tint");
            REL::Relocation<RE::NiSourceTexture* (*)(const RE::BSFixedString*)> make{ Addr::Game(kNewSourceTexture) };
            REL::Relocation<void* (*)(void*, std::uint32_t, std::uint32_t)>     target{ Addr::Game(kNewTintTarget) };
            g_ownTint.reset();
            RE::NiPointer<RE::NiSourceTexture> tex(make(&name));
            if (!tex) {
                return false;
            }
            auto data = target(reinterpret_cast<void*>(Addr::Game(kTintRenderer)), a_w, a_h);
            if (!data) {
                logger::warn("RealMenu: its own tint texture ({} x {}) not made", a_w, a_h);
                return false;
            }
            *reinterpret_cast<void**>(reinterpret_cast<std::byte*>(tex.get()) + kTexRenderData) = data;
            g_ownTint = tex;
            g_ownTintW = a_w;
            g_ownTintH = a_h;
            logger::info("RealMenu: its own tint texture made ({} x {}) - the player's face tint stays the player's", a_w, a_h);
            return true;
        };
        std::uint32_t w = gameW, h = gameH;
        BakedTint::DrawSizeFor(g_shadowRace, g_shadowFemale, w, h);
        if ((!g_ownTint || g_ownTintW != w || g_ownTintH != h) && !makeTint(w, h)) {
            return false;
        }
        REL::Relocation<void* (*)(void*)>                      listOf{ Addr::Game(kTintListOf) };
        REL::Relocation<bool (*)(void*, RE::NiSourceTexture*)> apply{ Addr::Game(kApplyMasks) };
        // a colours file its layers don't match - the edits on top of the file
        Probe::HeapCheck("before a colour render");
        if (!BakedTint::Render(listOf(g_shadow + TintListOffset()), g_ownTint.get(), g_shadowRace, g_shadowFemale)) {
            if ((g_ownTintW != gameW || g_ownTintH != gameH) && !makeTint(gameW, gameH)) {
                return false;
            }
            if (!apply(listOf(g_shadow + TintListOffset()), g_ownTint.get())) {
                return false;
            }
        }
        Probe::HeapCheck("after a colour render");
        auto facegen = static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat);
        if (facegen->tintTexture.get() != g_ownTint.get()) {
            facegen->tintTexture = g_ownTint;
        }
        return true;
    }

    // UpdatePlayerTints (954AE0, MinHook): in a session her own texture instead of the player's render target.
    struct PlayerTintRender
    {
        static std::uint32_t Thunk()
        {
            if (g_slots && g_slots[1]) {
                // 0.4.236 (user video 2026-11-28 18-20-40: still red back on Breton; log: 0.4.235's check fired, then
                // RaceMenu's own colour refresh came through here and put the render back; Done then exported it):
                // head + colours her original -> her FaceGen face is left as it is (Done copies her FaceGen file then)
                const auto npc = SessionNpc();
                if (!ShowsBakedLook() || (npc && !HasFaceFile(npc->GetActorBase()))) {
                    RenderOwnTint();
                }
                return 0;  // never the shared target in a session (it is the player's face)
            }
            const auto result = Original();
            PlayerOwnTint();  // a preset's own face colours on the player
            return result;
        }
        static inline std::uint32_t (*Original)() = nullptr;
    };

    // Hooks UpdatePlayerTints at its start (bytes checked).
    void HookPlayerTintRender()
    {
        const auto                addr = Addr::Game(kUpdatePlayerTints);
        std::vector<std::uint8_t> bytes;
        for (std::string_view hex = Addr::Expect(kUpdatePlayerTints, kUpdatePlayerTintsBytes); hex.size() >= 2; hex.remove_prefix(2)) {
            bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
        }
        const auto init = MH_Initialize();
        if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
            logger::warn("RealMenu: UpdatePlayerTints not as expected (another mod hooks it?) - in a session the player's face shows its colours");
            return;
        }
        if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&PlayerTintRender::Thunk),
                reinterpret_cast<void**>(&PlayerTintRender::Original)) != MH_OK ||
            MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
            logger::warn("RealMenu: UpdatePlayerTints could not be hooked - in a session the player's face shows its colours");
        }
    }

    // The game's head build (42BD90) makes the face tint texture with no owner (reference count 0), queues its render
    // (435110: the render job holds the only reference) and gives it to the face material after that call. If the job
    // ends in between (the head is built on a loader thread), the texture is deleted and the face keeps a dead pointer:
    // a crash when that head is removed. The hook below runs in that gap, so each target is held here for a few seconds.
    void HoldTintTarget(RE::NiSourceTexture* a_target)
    {
        using Clock = std::chrono::steady_clock;
        static std::mutex                                                                    lock;
        static std::deque<std::pair<Clock::time_point, RE::NiPointer<RE::NiSourceTexture>>> held;
        static bool                                                                          waiting = false;
        constexpr auto                                                                       kHold = std::chrono::seconds(5);
        {
            std::lock_guard guard(lock);
            held.emplace_back(Clock::now(), RE::NiPointer<RE::NiSourceTexture>(a_target));
            if (std::exchange(waiting, true)) {
                return;  // the thread below is running
            }
        }
        std::thread([kHold]() {
            for (bool more = true; more;) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                auto            old = std::make_shared<std::vector<RE::NiPointer<RE::NiSourceTexture>>>();
                std::lock_guard guard(lock);
                while (!held.empty() && Clock::now() - held.front().first > kHold) {
                    old->push_back(std::move(held.front().second));
                    held.pop_front();
                }
                if (!old->empty()) {
                    SKSE::GetTaskInterface()->AddTask([old]() { old->clear(); });  // let go on the main thread
                }
                more = !held.empty();
                waiting = more;
            }
        }).detach();
    }

    // Every tint render, also one into her own texture or the
    // texture of a new NPC head (42BD90), passes the GPU's shared "Player face tint" target - the player's face
    // showed each of her renders (Orc green, Dark Elf grey) until the player's list was rendered there again. In a
    // session, right after any render into a texture of its own the player's own list is queued into the shared
    // target, in the same frame, so the player's face never shows her colours.
    // 0.4.224 (user video 2026-11-28 13-40-04: player's face bronze after Teleport to Me of an own-preset NPC, 8 s
    // after Done): outside a session / RepaintPlayerFor window too - any NPC head render (3D load, cell change,
    // teleport) hit the shared target. Each render is followed by its own repaint (skipping one in a frame would
    // leave the last NPC's colours there); outside a session only while the player has 3D.
    struct TintRenderRepaint
    {
        static bool Thunk(void* a_list, RE::NiSourceTexture* a_target)
        {
            if (a_target) {
                HoldTintTarget(a_target);  // before the render: its job may end before this returns
            }
            const auto result = Original(a_list, a_target);
            if (a_target && !g_holdRepaint) {
                if (g_slots && g_slots[1]) {  // in a session: right after her render, same frame (0.4.153, tested)
                    RepaintPlayerTint();
                } else if (auto player = RE::PlayerCharacter::GetSingleton(); player && player->Get3D()) {
                    // 0.4.228 (crash 2026-11-28 15:07:55, Ciel's head on a loader thread, skee+7631F released a dead
                    // tint texture): outside a session NPC heads are built on loader threads - the player's render
                    // there ran beside the main thread. Now queued to the main thread, one per burst (also inside
                    // the RepaintPlayerFor windows after resets / Done, which ran it inline before).
                    static std::atomic<bool> queued{ false };
                    if (!queued.exchange(true)) {
                        SKSE::GetTaskInterface()->AddTask([]() {
                            queued = false;
                            RepaintPlayerTint();
                            static bool logged = false;
                            if (!std::exchange(logged, true)) {
                                logger::info("RealMenu: player's face tint repainted (main thread) after an NPC tint render outside a session (logged once)");
                            }
                        });
                    }
                }
            }
            return result;
        }
        static inline bool (*Original)(void*, RE::NiSourceTexture*) = nullptr;
    };

    // For a_seconds
    // the player's repaint also follows NPC renders made outside a session (her reset rebuilds + clean load).
    void RepaintPlayerFor(int a_seconds, std::string_view a_why)
    {
        const auto until = (std::chrono::steady_clock::now() + std::chrono::seconds(a_seconds)).time_since_epoch().count();
        if (until > g_repaintUntil.load()) {
            g_repaintUntil = until;
        }
        logger::info("RealMenu: {} - the player's face tint is repainted after its renders for {} s", a_why, a_seconds);
    }

    // The real player's own tint list queued into the shared "Player face tint" target (not redirected).
    void RepaintPlayerTint()
    {
        auto player = *reinterpret_cast<std::byte**>(Addr::Game(kPlayerGlobal));
        if (!player || !TintRenderRepaint::Original) {
            return;
        }
        REL::Relocation<void* (*)(void*)> listOf{ Addr::Game(kTintListOf) };
        if (auto own = listOf(player + TintListOffset())) {
            TintRenderRepaint::Original(own, nullptr);  // null target = the shared "Player face tint"
        }
    }

    // Hooks ApplyMasksToRenderTarget at its start (bytes checked).
    void HookTintRenderRepaint()
    {
        const auto                addr = Addr::Game(kApplyMasks);
        std::vector<std::uint8_t> bytes;
        for (std::string_view hex = Addr::Expect(kApplyMasks, kApplyMasksBytes); hex.size() >= 2; hex.remove_prefix(2)) {
            bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
        }
        const auto init = MH_Initialize();
        if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
            logger::warn("RealMenu: ApplyMasksToRenderTarget not as expected (another mod hooks it?) - in a session the player's face shows its colours");
            return;
        }
        if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&TintRenderRepaint::Thunk),
                reinterpret_cast<void**>(&TintRenderRepaint::Original)) != MH_OK ||
            MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
            logger::warn("RealMenu: ApplyMasksToRenderTarget could not be hooked - in a session the player's face shows its colours");
            return;
        }
        logger::info("RealMenu: tint renders hooked - in a session the player's own colours go back on its face target after each NPC render");
    }

    // Main thread, session: her face gets the live tint (0.4.151: her own texture, PlayerTintRender) unless it
    // already shows it (0.4.23).
    // 0.4.235 (user video 2026-11-28 18-09-13 + Skin log 18:09:52: back on Breton her face showed the plugin's render of
    // her 35 record layers - redder than her baked FaceGen colours): main thread, session - her head and colours are her
    // original (BakedHeadWanted, 0.4.204), so her baked FaceGen face is her look and no render goes over it.
    bool ShowsBakedLook()
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = npc ? npc->GetActorBase() : nullptr;
        if (!base || !BakedHeadWanted(base)) {
            return false;
        }
        static bool logged = false;
        if (!std::exchange(logged, true)) {
            logger::info("RealMenu: its head and colours are its original again - its FaceGen colours shown, no render over them (logged once)");
        }
        return true;
    }

    // Main thread, cached: a_npc has a FaceGen colours file. Some mods' NPCs have none (Frieren): their face is drawn from its layers.
    bool HasFaceFile(RE::TESNPC* a_npc)
    {
        static std::unordered_map<std::string, bool> known;
        const auto                                   path = Tint::FaceFileOf(a_npc);
        if (path.empty()) {
            return false;
        }
        const auto [it, fresh] = known.try_emplace(Lower(path));
        if (fresh) {
            GameFile file(path);
            it->second = (*file).good();
        }
        return it->second;
    }

    void LiveTint()
    {
        static RE::NiSourceTexture* live = nullptr;  // the tint texture the last render put on her face (compare only)
        auto                        npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        if (!npc) {
            return;
        }
        if (!g_makeupChanged && !g_tintEdited) {
            return;  // no colour edited - her own tint file stays (the render can differ from it)
        }
        const auto now = FaceTint(npc.get());
        const bool dirty = g_tintListDirty.exchange(false);  // same texture, new list - render anyway
        if (ShowsBakedLook() && !HasFaceFile(npc->GetActorBase())) {
            // Its own look, but no file with its colours: drawn from its layers again, else Done saved the skin of the race before
            if ((dirty || !now || now != g_ownTint.get()) && RenderOwnTint()) {
                logger::info("RealMenu: its own look has no FaceGen colours file - its face drawn from its own colour layers");
            }
            live = FaceTint(npc.get());
            return;
        }
        if (ShowsBakedLook()) {
            // Her own FaceGen colours, no render over them; a render still on her face (the race before) ->
            // her head is built once more, the head build hook gives her the baked FaceGen head and its colours
            static RE::NiSourceTexture* rebuiltFor = nullptr;
            const std::string name = now && now->name.c_str() ? now->name.c_str() : "";
            std::string       low = name;
            for (auto& c : low) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            static auto lastRebuild = std::chrono::steady_clock::time_point{};
            const auto  nowTime = std::chrono::steady_clock::now();
            if (now && low.find("facegendata") == std::string::npos && rebuiltFor != now &&
                nowTime - lastRebuild > std::chrono::seconds(2)) {  // at most one rebuild per 2 s (no loop)
                rebuiltFor = now;
                lastRebuild = nowTime;
                // Skee copies
                // its in-memory preset's face sliders onto her at every head build - still the last race's (Erin: all 0)
                // until the preset load's own sync a few ms later. Her face sliders go into skee's preset first.
                SyncMappedFace(npc->GetActorBase());
                if (RebuildHead(npc.get())) {
                    logger::info("RealMenu: its face still had a render ({}) - head built again for its FaceGen colours", name);
                }
            }
            return;
        }
        if (now && now == live && !dirty) {
            return;
        }
        REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
        updatePlayerTints();
        live = FaceTint(npc.get());
        if (dirty) {
            static bool logged = false;
            if (!std::exchange(logged, true)) {
                logger::info("RealMenu: its tint list changed (race / sex) - its face colours rendered again (logged once)");
            }
        }
    }

    // After a Skin Texture change (0.4.24): live tint now, then checked every frame for 3 s (Erin / skee swap her
    // face a few frames later and bring the old tint back). A newer change restarts the watch.
    void WatchLiveTint()
    {
        static std::atomic<std::uint32_t> ticket{ 0 };
        const auto                        mine = ++ticket;
        LiveTint();
        std::thread([mine]() {
            for (int i = 0; i < 180 && ticket == mine && g_active; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                SKSE::GetTaskInterface()->AddTask(LiveTint);
            }
        }).detach();
    }
}
