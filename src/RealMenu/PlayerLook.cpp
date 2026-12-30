// PlayerLook - the player's own look: an NPC's preset used on the player, and Reset Player.

#include "Internal.h"

namespace RealMenu
{
    // The last preset the player loaded in her own RaceMenu (path + when), for PlayerPresetParts.
    std::mutex                            g_playerPresetLock;
    std::string                           g_playerPresetPath;
    std::chrono::steady_clock::time_point g_playerPresetAt;

    // After a slider reload in the player's own RaceMenu: a preset loaded up to 3 s before gets its head parts the
    // reload's ChangeHeadPart dropped (Erin: BDOr hair, lashes) put back (once).
    void PlayerPresetParts()
    {
        std::string path;
        {
            std::lock_guard lock(g_playerPresetLock);
            if (g_playerPresetPath.empty()) {
                return;
            }
            if (std::chrono::steady_clock::now() - g_playerPresetAt < std::chrono::seconds(3)) {
                path = g_playerPresetPath;
            }
            g_playerPresetPath.clear();
        }
        if (path.empty()) {
            return;
        }
        // The reload runs on the UI thread while her 3D can be built on the main
        // thread - her head part list is only changed there, then her 3D is rebuilt to show it
        SKSE::GetTaskInterface()->AddTask([path]() {
            auto player = RE::PlayerCharacter::GetSingleton();
            if (!g_active && player && RestorePresetParts(path)) {
                player->DoReset3D(true);  // like skee's reload
                logger::info("RealMenu: the player's 3D rebuilt for the preset parts put back");
            }
        });
    }

    std::shared_ptr<PlayerLook>                                  g_playerLook;
    std::unordered_map<std::string, std::shared_ptr<PlayerLook>> g_playerLookOf;  // race / sex / undo look file name -> what was on
    std::shared_ptr<PlayerLook>                                  g_playerSkinFor;  // whose body skin is on now
    RE::NiPointer<RE::NiSourceTexture>                           g_playerTint;     // its face colours, drawn with the player's edits
    std::uint32_t                                                g_playerTintW = 0, g_playerTintH = 0;
    std::string                                                  g_playerTintSig;  // the colours it was drawn for
    std::uint32_t                                                g_playerTintTicket = 0;  // BakedTint::Ticket of its Begin
    std::optional<std::array<std::uint8_t, 3>>                   g_playerBody;     // body colour that matches it

    std::string                                                  g_playerLookAside;     // the save's look, held back (LookGuard)
    std::uint32_t                                                g_playerLookLoad = 0;  // goes up with every game load

    // The player's own look from before a preset or another race / sex went on (Reset Player; Clean Everything: an NPC's preset only): race + sex and the
    // whole look as a RaceMenu preset's text. Kept in the save (RaceSwitch 'PLOF'). Several presets in one RaceMenu visit, or one
    // over an NPC's: the look before the first. A preset in a later visit: the look before that one.
    struct OwnFace
    {
        std::string race;  // race editor ID
        bool        female = false;
        std::string preset;
    };

    constexpr const char*                                     kErinText = "srmnpcErinPreset";  // as in an NPC's look file

    struct KeptFace
    {
        std::shared_ptr<const OwnFace> face;         // null: nothing kept
        bool                           npc = false;  // the preset on the player now is an NPC's
    };

    std::mutex                                g_ownFaceLock;              // the five below
    KeptFace                                  g_ownFace;                  // a preset is on, this was on before it
    std::shared_ptr<const OwnFace>            g_ownFaceNext;              // the look now, for a preset about to be loaded ...
    std::string                               g_ownFaceFor;               // ... this one
    bool                                      g_ownFaceThisMenu = false;  // a preset was loaded in this RaceMenu visit
    std::unordered_map<std::string, KeptFace> g_ownFaceOf;                // race / sex / undo look file name -> what was kept
    std::atomic<bool>                                         g_playerResetting{ false };
    std::vector<KeptTint>                                     g_ownFaceTints;  // UI / main thread: Reset Player's colours as its load put them on

    // UI / main thread, Reset Player: RaceMenu's script, started when the menu opened, may still be writing its older colours
    // (the race's defaults) onto the player, layer by layer, after the own look went on. Put back. True if they were right.
    bool OwnFaceTintsRight()
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        auto base = player ? player->GetActorBase() : nullptr;
        if (g_active || !base || g_ownFaceTints.empty() || PlayerTints()->size() != g_ownFaceTints.size()) {
            return true;
        }
        TintEntry* skin = nullptr;
        const int  changed = PutBackPlayerTints(g_ownFaceTints, skin, false);
        if (!changed) {
            return true;
        }
        REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
        updatePlayerTints();
        if (skin) {
            RE::NiColorA result{};
            base->SetSkinFromTint(&result, reinterpret_cast<RE::TintMask*>(skin), true);
            player->UpdateSkinColor();
            SKSE::ModCallbackEvent paints{ "RSM_ShadersInvalidated", "", 0.0f, nullptr };  // the update coloured the paints too
            SKSE::GetModCallbackEventSource()->SendEvent(&paints);
        }
        SKSE::ModCallbackEvent save{ "RSM_RequestTintSave", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&save);
        logger::info("RealMenu: Reset Player - {} value(s) of your own skin tone / makeup were overwritten by RaceMenu's script: put back", changed);
        return false;
    }

    void ForgetPlayerLooks()
    {
        g_playerLookOf.clear();
        std::lock_guard lock(g_ownFaceLock);
        g_ownFaceOf.clear();
        g_ownFaceNext.reset();  // kept for a load that never came
        g_ownFaceFor.clear();
    }

    void KeepPlayerLook(const std::string& a_name)
    {
        g_playerLookOf[a_name] = g_playerLook;
        std::lock_guard lock(g_ownFaceLock);
        g_ownFaceOf[a_name] = g_ownFace;
    }

    // The kept look (null: no preset loaded since, or none was kept).
    std::shared_ptr<const OwnFace> OwnFaceNow()
    {
        std::lock_guard lock(g_ownFaceLock);
        return g_ownFace.face;
    }

    // The preset was saved from an NPC.
    bool IsNpcPreset(const std::string& a_path)
    {
        for (const auto& file : { std::filesystem::path("Data") / PathOf(a_path), PathOf(a_path) }) {
            if (std::ifstream in(file, std::ios::binary); in) {
                const auto root = nlohmann::json::parse(in, nullptr, false);
                return root.is_object() && root.contains("srmnpcLook") && root["srmnpcLook"].is_object();
            }
        }
        return false;
    }

    // The player's look now, to be kept. Null: it could not be saved.
    std::shared_ptr<const OwnFace> OwnFaceAsNow(RE::PlayerCharacter* a_player)
    {
        try {
            if (!SaveSwitchPreset(a_player, kOwnFaceFile)) {
                return nullptr;
            }
            const auto  file = PresetJslot(kOwnFaceFile);
            auto        face = std::make_shared<OwnFace>();
            std::string erin;
            {
                std::ifstream in(file, std::ios::binary);
                face->preset.assign(std::istreambuf_iterator<char>(in), {});
            }
            std::error_code ec;
            std::filesystem::remove(file, ec);
            if (face->preset.empty()) {
                return nullptr;
            }
            if (IsErinRace(a_player->GetRace())) {
                if (auto root = nlohmann::ordered_json::parse(face->preset, nullptr, false); RealErinParts(root) > 0) {
                    face->preset = root.dump();
                }
            }
            if (erin = RaceSwitch::PlayerErinText(); !erin.empty()) {  // RaceMenu's presets have no place for ErinRace's own data
                try {
                    auto root = nlohmann::ordered_json::parse(face->preset);
                    root[kErinText] = erin;
                    face->preset = root.dump();
                } catch (const std::exception&) {
                    erin.clear();
                }
            }
            face->race = a_player->GetRace()->GetFormEditorID();
            face->female = a_player->GetActorBase()->IsFemale();
            logger::info("RealMenu: your character's own look kept for Reset Player ({} {}, {} KB{})", face->race, face->female ? "female" : "male",
                face->preset.size() / 1024, erin.empty() ? "" : ", with its Erin extras");
            LogFeet(a_player, "before the preset / race change", face->preset);
            return face;
        } catch (const std::exception& e) {
            logger::warn("RealMenu: your character's own look not kept for Reset Player - {}", e.what());
            return nullptr;
        }
    }

    // A look can be kept now: the player's own RaceMenu, no NPC's look on, none kept in this visit.
    bool OwnFaceWanted(RE::PlayerCharacter* a_player)
    {
        auto base = a_player ? a_player->GetActorBase() : nullptr;
        auto race = a_player ? a_player->GetRace() : nullptr;
        if (g_active || g_playerResetting || !base || !race || !race->GetFormEditorID() || g_playerLook || !g_playerLookAside.empty()) {
            return false;
        }
        std::lock_guard lock(g_ownFaceLock);
        return !g_ownFace.face || (!g_ownFace.npc && !g_ownFaceThisMenu);
    }

    // UI thread, preset a_path is about to go on the player: the look now is kept, for once it is loaded (once for a load that
    // switches race / sex first).
    void KeepOwnFace(const std::string& a_path)
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        if (IsTempLookFile(a_path) || a_path.find(kOwnFaceFile) != std::string::npos || !OwnFaceWanted(player)) {
            return;
        }
        {
            std::lock_guard lock(g_ownFaceLock);
            if (g_ownFaceNext && g_ownFaceFor == a_path) {
                return;
            }
        }
        if (auto face = OwnFaceAsNow(player)) {
            std::lock_guard lock(g_ownFaceLock);
            g_ownFaceNext = std::move(face);
            g_ownFaceFor = a_path;
        }
    }

    // UI thread, after that load. One of this plugin's look files (undo, race change): what was kept with that look.
    void OwnFaceAfterLoad(const std::string& a_path, bool a_ok)
    {
        const bool npc = a_ok && !IsTempLookFile(a_path) && IsNpcPreset(a_path);
        std::lock_guard lock(g_ownFaceLock);
        if (IsTempLookFile(a_path)) {
            auto name = PresetFileName(a_path);
            for (const std::string_view end : { std::string_view(".jslot"), std::string_view("_Load") }) {
                if (name.ends_with(end)) {
                    name.resize(name.size() - end.size());
                }
            }
            // a load that waits for its race / sex switch: the look files of the switch don't touch what was kept for it
            if (const auto it = g_ownFaceOf.find(name); a_ok && !g_ownFaceNext && it != g_ownFaceOf.end()) {
                g_ownFace = it->second;
            }
            return;
        }
        if (a_ok && a_path.find(kOwnFaceFile) != std::string::npos) {  // Reset Player: it is on again
            // RaceMenu's slider reload 0.5 s after the load sets the makeup and the skin tone to the race's defaults: kept over it
            GuardPlayerReloads(4000);
            g_ownFaceTints = KeepPlayerTints();
            g_ownFace = {};
            g_ownFaceThisMenu = false;
        } else if (a_ok) {
            if (g_ownFaceNext) {
                g_ownFace.face = g_ownFaceNext;
            }
            g_ownFace.npc = npc;
            g_ownFaceThisMenu = true;
        }
        g_ownFaceNext.reset();
        g_ownFaceFor.clear();
    }

    constexpr const char* kFitEyes = "srmnpcFitEyePlacement";  // PlayerLook::fitEyes in its data
    constexpr const char* kPlayerShape = "srmnpcShape";  // PlayerLook::shape in its data: part -> type, vertices, moves (index, x, y, z ...)

    // From the save's / a preset's data. Null: no use (no race).
    std::shared_ptr<PlayerLook> MakePlayerLook(nlohmann::ordered_json a_data)
    {
        if (!a_data.is_object() || !a_data.contains("race") || !a_data["race"].is_string()) {
            return nullptr;
        }
        auto look = std::make_shared<PlayerLook>();
        look->race = a_data["race"].get<std::string>();
        look->female = a_data.value("female", false);
        look->textures = BakedTexturesOfLook(a_data, nullptr);
        if (look->textures) {
            look->textures->race = look->race;
            look->textures->female = look->female;
        }
        if (a_data.contains("srmnpcBakedTint") && a_data["srmnpcBakedTint"].is_object()) {
            look->tint = a_data["srmnpcBakedTint"];
            look->tint["race"] = look->race;
        }
        look->skin = SkinFrom(a_data);
        look->skin.race = 0;
        if (auto race = RE::TESForm::LookupByEditorID<RE::TESRace>(look->race)) {
            look->skin.race = race->GetFormID();
        }
        look->meshes = MeshesFrom(a_data);
        look->eyes = EyePlacementFrom(a_data);
        if (a_data.contains(kFitEyes)) {
            look->fitEyes = EyePlacementFrom({ { "srmnpcEyePlacement", a_data[kFitEyes] } });
        }
        if (a_data.contains(kPlayerShape) && a_data[kPlayerShape].is_object()) {
            for (const auto& [name, part] : a_data[kPlayerShape].items()) {
                if (!part.is_object() || !part.contains("moves") || !part["moves"].is_string()) {
                    continue;
                }
                const auto      numbers = util::UnpackNumbers(part["moves"].get_ref<const std::string&>());
                ShapeKeep::Part shape{ {}, part.value("vertices", std::size_t(0)), {}, part.value("type", 0) };
                for (std::size_t i = 0; i + 3 < numbers.size(); i += 4) {
                    if (numbers[i] >= 0.0f && numbers[i] < static_cast<float>(shape.vertices)) {
                        shape.deltas.emplace_back(static_cast<std::uint32_t>(numbers[i]), RE::NiPoint3{ numbers[i + 1], numbers[i + 2], numbers[i + 3] });
                    }
                }
                look->shape.emplace(name, std::move(shape));
            }
        }
        look->data = std::move(a_data);
        return look;
    }

    // The player is on the race + sex of a_look.
    bool PlayerLookFits(const std::shared_ptr<PlayerLook>& a_look)
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        auto race = player ? player->GetRace() : nullptr;
        auto base = player ? player->GetActorBase() : nullptr;
        return a_look && race && base && race->GetFormEditorID() && a_look->race == race->GetFormEditorID() && a_look->female == base->IsFemale();
    }

    const BakedTextures* PlayerTextures()
    {
        return PlayerLookFits(g_playerLook) && g_playerLook->textures ? &*g_playerLook->textures : nullptr;
    }

    // The player's body skin as the look (or its absence, another race / sex) wants it. True if the body must be rebuilt.
    bool PlayerSkinOn(std::string_view a_why)
    {
        auto       player = RE::PlayerCharacter::GetSingleton();
        const auto want = PlayerLookFits(g_playerLook) ? g_playerLook : nullptr;
        if (!player || want == g_playerSkinFor) {
            return false;
        }
        g_playerSkinFor = want;
        return RaceSwitch::SetPresetSkin(player->GetActorBase(), player->GetRace(), want ? want->skin : RaceSwitch::BodySkin{}, a_why);
    }

    // The player as tall as the NPC the preset was saved on (its own height again without the look / on another race or sex).
    void PlayerHeight(std::string_view a_why)
    {
        if (auto player = RE::PlayerCharacter::GetSingleton()) {
            RaceSwitch::SetPresetHeight(player, PlayerLookFits(g_playerLook) ? HeightFrom(player, g_playerLook->data) : std::nullopt, a_why);
            SkinHorns::Hide(player->GetActorBase(), PlayerLookFits(g_playerLook) && g_playerLook->data.contains(kHornsOff));
            SkinHorns::Follow(player);
        }
    }

    // Main thread: the horns of the preset on the player hidden or shown. Kept with that look: in saves, over a load, in a new preset.
    void PlayerHorns(bool a_hide)
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        auto base = player ? player->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        if (PlayerLookFits(g_playerLook)) {
            if (a_hide) {
                g_playerLook->data[kHornsOff] = true;
            } else {
                g_playerLook->data.erase(kHornsOff);
            }
        }
        SkinHorns::Hide(base, a_hide);
        SkinHorns::Follow(player);
    }

    // The body colour that matches the look's face colours: the game sets the Skin Tone's again at each colour load.
    void PlayerBodyColor(RE::PlayerCharacter* a_player)
    {
        auto base = a_player->GetActorBase();
        if (!base || !g_playerBody) {
            return;
        }
        auto&       now = base->bodyTintColor;
        const auto& want = *g_playerBody;
        if (now.red == want[0] && now.green == want[1] && now.blue == want[2]) {
            return;
        }
        now.red = want[0];
        now.green = want[1];
        now.blue = want[2];
        a_player->UpdateSkinColor();
        // the update coloured the paints too: RaceMenu.psc puts its paint colours back on this event
        SKSE::ModCallbackEvent paints{ "RSM_ShadersInvalidated", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&paints);
    }

    // The colours file's memory is given back once the player's RaceMenu is closed.
    void PlayerTintEndLater()
    {
        static bool waiting = false;
        if (std::exchange(waiting, true)) {
            return;
        }
        ShapeLater(1000, []() {
            waiting = false;
            if (g_playerTintTicket != BakedTint::Ticket() || g_active) {
                return;  // an NPC session uses it now
            }
            auto ui = RE::UI::GetSingleton();
            if (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                PlayerTintEndLater();
            } else {
                BakedTint::End();
            }
        });
    }

    // The look's face colours file with the player's colour edits on top, on the player's face instead of the game's own
    // render of the colour layers. Drawn again only when a colour changed. Nothing to do: the game's render stays.
    void PlayerOwnTint()
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        if (!player || !PlayerLookFits(g_playerLook) || !g_playerLook->tint.is_object()) {
            return;
        }
        auto f = FaceOf(player);
        if (!f.mat || f.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
            return;
        }
        std::string sig = std::format("{}", static_cast<const void*>(g_playerLook.get()));
        for (auto tint : *PlayerTints()) {
            sig += tint ? std::format("|{}:{:02X}{:02X}{:02X}{:.3f}", TintTexture(tint), tint->red, tint->green, tint->blue, tint->alpha) : "|-";
        }
        if (!g_playerTint || sig != g_playerTintSig) {
            if (g_active) {
                return;  // the drawing is the NPC's now
            }
            const auto                        gameW = *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth));
            const auto                        gameH = *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight));
            REL::Relocation<void* (*)(void*)> listOf{ Addr::Game(kTintListOf) };
            auto                              list = listOf(reinterpret_cast<std::byte*>(player) + TintListOffset());
            const auto                        race = player->GetRace();
            const bool                        female = g_playerLook->female;
            if (g_playerTintTicket != BakedTint::Ticket() || !g_playerTintSig.starts_with(sig.substr(0, sig.find('|')))) {
                BakedTint::Begin(player, list, gameW, gameH, g_playerLook->tint);
                g_playerTintTicket = BakedTint::Ticket();
            }
            g_playerTintSig = sig;
            std::uint32_t w = gameW, h = gameH;
            if (!BakedTint::Active() || !BakedTint::DrawSizeFor(race, female, w, h)) {
                g_playerLook->tint = nullptr;  // its file can't be read: not tried again
                g_playerTint.reset();
                return;
            }
            if (!g_playerTint || g_playerTintW != w || g_playerTintH != h) {
                static const RE::BSFixedString                                       name("ShowRaceMenuNPC player face tint");
                REL::Relocation<RE::NiSourceTexture* (*)(const RE::BSFixedString*)> make{ Addr::Game(kNewSourceTexture) };
                REL::Relocation<void* (*)(void*, std::uint32_t, std::uint32_t)>     target{ Addr::Game(kNewTintTarget) };
                RE::NiPointer<RE::NiSourceTexture>                                  tex(make(&name));
                auto data = tex ? target(reinterpret_cast<void*>(Addr::Game(kTintRenderer)), w, h) : nullptr;
                if (!data) {
                    g_playerTint.reset();
                    return;
                }
                *reinterpret_cast<void**>(reinterpret_cast<std::byte*>(tex.get()) + kTexRenderData) = data;
                g_playerTint = tex;
                g_playerTintW = w;
                g_playerTintH = h;
                logger::info("RealMenu: the player's face shows the preset's own face colours ({} x {}), colour edits on top", w, h);
            }
            if (!BakedTint::Render(list, g_playerTint.get(), race, female)) {
                g_playerTint.reset();
                return;
            }
            std::uint8_t rgb[3]{};
            g_playerBody.reset();
            if (BakedTint::BodyColor(player, list, race, female, rgb)) {
                g_playerBody = std::array<std::uint8_t, 3>{ rgb[0], rgb[1], rgb[2] };
            }
            PlayerTintEndLater();
        }
        auto facegen = static_cast<RE::BSLightingShaderMaterialFacegen*>(f.mat);
        if (facegen->tintTexture.get() != g_playerTint.get()) {
            facegen->tintTexture = g_playerTint;
        }
        PlayerBodyColor(player);
    }

    // Main thread, before the player's eyes change: the preset's own fitted eyes are kept as they are shown.
    void KeepPlayerOwnEye(RE::PlayerCharacter* a_player)
    {
        if (!a_player || !a_player->Is3DLoaded() || !PlayerLookFits(g_playerLook) || !FittedFaceOn(a_player->GetActorBase())) {
            return;
        }
        auto& look = *g_playerLook;
        for (const auto& [part, mesh] : look.meshes) {
            if (!part || !FittedPart(part) || part->type != RE::BGSHeadPart::HeadPartType::kEyes || !part->GetFormEditorID()) {
                continue;
            }
            const auto shapes = FodShapes(a_player);
            const auto it = shapes.find(part->GetFormEditorID());
            if (it != shapes.end() && (look.eyes.points.empty() || g_eyesPlaced.contains(it->second.fod))) {
                look.ownEye = FittedEye{ 0x7, part, it->second, std::nullopt };
            } else if (!look.ownEye) {
                if (auto target = OwnEyeTarget(a_player, part)) {
                    look.ownEye = FittedEye{ 0x7, part, std::move(*target), std::nullopt };
                }
            }
            return;
        }
    }

    // The placement for the eyes the player has on now. The preset's own is for its own eyes (or COtR's, if it was saved with them); a
    // fitted eye's says nothing about COtR's, they are measured against it once. nullptr = the eyes are not on the face yet.
    const EyePlacement* PlayerPlacement(RE::PlayerCharacter* a_player)
    {
        auto&      look = *g_playerLook;
        const auto eyes = EyesOf(a_player->GetActorBase());
        if (!eyes || FittedPart(eyes) || !eyes->GetFormEditorID()) {
            return &look.eyes;
        }
        if (look.fitEyes.points.empty() && look.ownEye) {
            const auto shapes = FodShapes(a_player);
            const auto to = shapes.find(eyes->GetFormEditorID());
            if (to == shapes.end()) {
                return nullptr;
            }
            if (auto place = FitToOwnEyes(*look.ownEye, to->second, eyes, a_player)) {
                look.fitEyes = std::move(*place);
                look.data[kFitEyes] = EyePlacementJson(look.fitEyes);
            }
        }
        return look.fitEyes.points.empty() ? &look.eyes : &look.fitEyes;
    }

    // The preset's eyes where they sit on its baked head (measured once on the player's rebuilt head, then kept).
    void PlayerEyes(RE::PlayerCharacter* a_player)
    {
        auto& look = *g_playerLook;
        if (look.eyes.points.empty() && !look.bakedEyes.empty() && std::chrono::steady_clock::now() >= look.notBefore) {
            const auto shapes = FodShapes(a_player);
            for (const auto& [name, baked] : look.bakedEyes) {
                const auto it = shapes.find(name);
                if (it == shapes.end() || it->second.verts.size() != baked.verts.size() || g_eyesPlaced.contains(it->second.fod)) {
                    continue;
                }
                look.eyes = EyePlacementOf(baked, it->second, a_player);
                look.data["srmnpcEyePlacement"] = EyePlacementJson(look.eyes);
                look.bakedEyes.clear();
                break;
            }
        }
        if (const auto place = PlayerPlacement(a_player)) {
            PlaceEyes(a_player, *place, nullptr);
        }
    }

    std::vector<RE::NiPointer<RE::NiExtraData>> g_playerShapeOn;  // FOD blocks the preset's face shape is on; held, so no new block gets an old one's address. Main thread

    // a_fod has the preset's face shape already, PlayerShape leaves it alone.
    void PlayerShapeIsOn(RE::NiExtraData* a_fod)
    {
        if (std::ranges::none_of(g_playerShapeOn, [a_fod](const auto& a_d) { return a_d.get() == a_fod; })) {
            g_playerShapeOn.emplace_back(a_fod);
        }
    }

    // The preset's face shape: what differs between its baked head and the head the game builds for the player, measured once
    // on the player's rebuilt head, then added to every head built after it (each FOD block once) - as InjectShape on an NPC.
    void PlayerShape(RE::PlayerCharacter* a_player)
    {
        using HT = RE::BGSHeadPart::HeadPartType;
        auto& done = g_playerShapeOn;
        std::erase_if(done, [](const auto& a_fod) { return a_fod->GetRefCount() <= 1; });
        const auto isDone = [&done](const void* a_fod) { return std::ranges::any_of(done, [a_fod](const auto& a_d) { return a_d.get() == a_fod; }); };
        auto&      look = *g_playerLook;
        auto       base = a_player->GetActorBase();
        auto       node = a_player->GetFaceNode();
        if (!base || !node) {
            return;
        }
        std::map<std::string, RE::BSGeometry*> shown;  // the face's shapes that can change
        std::set<std::string>                  names;
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            if (!a_geo->name.empty()) {
                names.insert(a_geo->name.c_str());
                if (a_geo->AsDynamicTriShape() && a_geo->GetExtraData("FOD")) {
                    shown.emplace(a_geo->name.c_str(), a_geo);
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        // Measured once the preset's own head is on
        if (!look.bakedParts.empty() && std::chrono::steady_clock::now() >= look.notBefore &&
            std::ranges::any_of(look.bakedTypes, [&](const auto& a_t) { return a_t.second == static_cast<int>(HT::kFace) && names.contains(a_t.first); })) {
            const auto  now = FodShapes(a_player);
            const auto  eyeNames = EyeShapeNames(base);
            std::string list;
            for (const auto& [name, baked] : look.bakedParts) {
                const auto it = now.find(name);
                if (it == now.end() || !shown.contains(name) || eyeNames.contains(name) || it->second.verts.size() != baked.verts.size() ||
                    isDone(it->second.fod)) {
                    continue;
                }
                float largest = 0.0f;
                bool  bound = false;
                auto  part = ShapeDelta(baked, it->second, {}, look.bakedTypes[name], largest, bound);
                list += std::format(" {} ({} vertices, up to {:.2f})", name, part.deltas.size(), largest);
                if (part.deltas.size() < 20 || largest > 5.0f) {  // the same shape / not the same mesh or placement
                    continue;
                }
                std::vector<float> moves;
                moves.reserve(part.deltas.size() * 4);
                for (const auto& [index, move] : part.deltas) {
                    moves.insert(moves.end(), { static_cast<float>(index), move.x, move.y, move.z });
                }
                look.data[kPlayerShape][name] = { { "type", part.type }, { "vertices", part.vertices }, { "moves", util::PackNumbers(moves) } };
                look.shape[name] = std::move(part);
            }
            look.bakedParts.clear();
            logger::info("RealMenu: the preset's face shape vs the player's own build of that head:{}", list.empty() ? " nothing to compare" : list);
        }
        if (look.shape.empty()) {
            return;
        }
        int shapes = 0;
        for (const auto& [name, geo] : shown) {
            auto fod = geo->GetExtraData("FOD");
            if (isDone(fod)) {
                continue;
            }
            const auto bytes = reinterpret_cast<std::byte*>(fod);
            const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
            const auto verts = *reinterpret_cast<RE::NiPoint3**>(bytes + 0x18);
            auto       it = look.shape.find(name);
            if (it == look.shape.end()) {  // other brows of the same mesh
                const auto brows = base->GetCurrentHeadPartByType(HT::kEyebrows);
                if (brows && brows->GetFormEditorID() && name == brows->GetFormEditorID()) {
                    it = std::ranges::find_if(look.shape, [count](const auto& a_s) {
                        return a_s.second.type == static_cast<int>(HT::kEyebrows) && a_s.second.vertices == count;
                    });
                }
            }
            if (it == look.shape.end() || !verts || count != it->second.vertices) {
                continue;
            }
            for (const auto& [index, move] : it->second.deltas) {
                verts[index] += move;
            }
            done.emplace_back(fod);
            ++shapes;
        }
        if (shapes > 0) {
            FaceNodeUpdate(node);
            logger::info("RealMenu: the preset's face shape put on the player's head ({} shapes)", shapes);
        }
    }

    // Save Preset in the player's own RaceMenu while an NPC's preset is on: what that one brought (baked textures and colours, body
    // skin, extracted meshes, size) and the face as it is shown now go into the new preset too, as in one saved on an NPC.
    void PlayerLookIntoPreset(const std::string& a_path)
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        auto race = player ? player->GetRace() : nullptr;
        if (IsTempLookFile(a_path) || !PlayerLookFits(g_playerLook) || IsErinRace(race) || !player->Is3DLoaded()) {
            return;
        }
        const auto path = SavedPresetPath(a_path);
        try {
            std::ifstream in(path);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object()) {
                logger::warn("RealMenu: saved preset {} not readable - the NPC's look data not added", PathText(path));
                return;
            }
            const auto& look = *g_playerLook;
            const auto  vertices = ShownShapeInto(root, player, look.race);
            for (const char* key : { "srmnpcBakedTextures", kSkin, kSkinPieces, kHornsOff }) {
                if (look.data.contains(key)) {
                    root[key] = look.data[key];
                }
            }
            if (look.tint.is_object()) {
                root["srmnpcBakedTint"] = look.tint;
            }
            MeshesInto(root, HeadMeshes(player->GetActorBase()));  // of the head parts it has now
            root[kSize] = player->GetBaseHeight();
            std::ofstream out(path, std::ios::trunc);
            out << root.dump(3);
            logger::info("RealMenu: preset {} saved on your character - the NPC's look data on it goes in too: face shape of {} head part(s) ({} vertices), "
                         "baked textures {}, baked face colours {}, body skin {}, {} head part mesh(es), size {:.3f}",
                PathText(path), root["srmnpcLook"]["parts"].size(), vertices, root.contains("srmnpcBakedTextures") ? "yes" : "none",
                root.contains("srmnpcBakedTint") ? "yes" : "none", root.value(kSkin, std::string("-")),
                root.contains(kPartMeshes) ? root[kPartMeshes].size() : 0, player->GetBaseHeight());
        } catch (const std::exception& e) {
            logger::warn("RealMenu: the NPC's look data not added to the saved preset - {}", e.what());
        }
    }

    // Other eyes picked in the player's RaceMenu: only the eye mesh is swapped, no head build - it gets the placement as soon
    // as it is on the face (a_tries frames).
    void PlayerEyesOnSwap(int a_tries)
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        if (!player || g_active || !PlayerLookFits(g_playerLook) || a_tries <= 0) {
            return;
        }
        const auto place = PlayerPlacement(player);
        if (place && (place->points.empty() || PlaceEyes(player, *place, nullptr) > 0)) {
            return;
        }
        ShapeLater(16, [a_tries]() { PlayerEyesOnSwap(a_tries - 1); });
    }

    // After each head build of the player (PartTexturesAfterHeadBuild) and after a preset: the look on what is shown now.
    void PlayerLookFollow()
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) {
            return;
        }
        PlayerHeight("the player's race / sex");
        if (PlayerSkinOn("the player's race / sex")) {
            ShapeLater(300, []() {
                if (auto pc = RE::PlayerCharacter::GetSingleton(); pc && !g_active) {
                    pc->DoReset3D(true);
                }
            });
        }
        if (!PlayerLookFits(g_playerLook)) {
            return;
        }
        BakedTexturesFollow(player);
        PlayerEyes(player);
        PlayerShape(player);
        FitBeards(player);
        FitBrows(player);
        PlayerOwnTint();
    }

    // Complexion picked in the player's RaceMenu: the user's from now on (a_detailOnly: the preset's skin stays under it).
    void PlayerComplexionPicked(bool a_detailOnly)
    {
        if (!PlayerLookFits(g_playerLook) || !g_playerLook->textures) {
            return;
        }
        auto look = std::make_shared<PlayerLook>(*g_playerLook);  // Undo keeps the one before
        look->textures->detailDropped = true;
        look->textures->faceDropped = look->textures->faceDropped || !a_detailOnly;
        look->data["srmnpcBakedTextures"]["detailDropped"] = true;
        look->data["srmnpcBakedTextures"]["faceDropped"] = look->textures->faceDropped;
        if (g_playerSkinFor == g_playerLook) {
            g_playerSkinFor = look;  // the same skin
        }
        g_playerLook = std::move(look);
        PlayerLookFollow();  // at once: the race's own skin showed for a moment at each step (its nose / mouth in the wrong place)
        ShapeLater(50, PlayerLookFollow);
    }

    std::atomic<std::uint32_t> g_playerErinTicket{ 0 };  // goes up with every look loaded on the player

    // The Erin extras (skin, extra colours) saved in a preset, onto the player once RaceMenu's reload after the load is through,
    // then one rebuild that shows them. Not when another look was loaded by then. Without the head parts they name: the preset
    // has its own (an NPC given other eyes in RaceMenu kept the first ones in there).
    void PresetErinLater(const std::string& a_text)
    {
        const auto mine = g_playerErinTicket.load();
        ShapeLater(1200, [text = util::WithoutIniLine(a_text, "HeadPartUniqueID"), mine]() {
            if (g_active || mine != g_playerErinTicket || text.empty()) {
                return;
            }
            const bool put = RaceSwitch::PutPlayerErinText(text);
            logger::info("RealMenu: the preset's Erin extras (skin texture, extra colours) {} your character", put ? "put on" : "NOT put on");
            if (!put) {
                return;
            }
            ShapeLater(300, [mine]() {
                auto pc = RE::PlayerCharacter::GetSingleton();
                if (!g_active && mine == g_playerErinTicket && pc && pc->Is3DLoaded()) {
                    pc->DoReset3D(true);
                }
            });
        });
    }

    // A preset / one of this plugin's look files was loaded in the player's own RaceMenu (a_path as RaceMenu gave it).
    void PlayerLookFrom(const std::string& a_path)
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        auto base = player ? player->GetActorBase() : nullptr;
        auto race = player ? player->GetRace() : nullptr;
        if (g_active || !base || !race || !race->GetFormEditorID()) {
            return;
        }
        ++g_playerErinTicket;
        const auto before = g_playerLook;
        if (IsTempLookFile(a_path)) {
            auto name = PresetFileName(a_path);
            for (const std::string_view end : { std::string_view(".jslot"), std::string_view("_Load") }) {
                if (name.ends_with(end)) {
                    name.resize(name.size() - end.size());
                }
            }
            if (const auto it = g_playerLookOf.find(name); it != g_playerLookOf.end()) {
                g_playerLook = it->second;
            }
        } else {
            g_playerLook.reset();
            g_playerLookAside.clear();  // another preset now
            try {
                nlohmann::ordered_json root;
                for (const auto& file : { std::filesystem::path("Data") / PathOf(a_path), PathOf(a_path) }) {
                    if (std::ifstream in(file); in) {
                        root = nlohmann::ordered_json::parse(in, nullptr, false);
                        break;
                    }
                }
                if (root.is_object() && IsErinRace(race) && a_path.find(kOwnFaceFile) == std::string::npos) {  // Reset Player does its own
                    if (const auto erin = root.value(kErinText, std::string()); !erin.empty()) {
                        PresetErinLater(erin);
                    }
                }
                if (root.is_object() && root.contains("srmnpcLook") && root["srmnpcLook"].is_object() &&
                    root["srmnpcLook"].value("female", false) == base->IsFemale() && !IsErinRace(race)) {
                    nlohmann::ordered_json data = { { "race", race->GetFormEditorID() }, { "female", base->IsFemale() } };
                    for (const char* key : { "srmnpcBakedTextures", "srmnpcBakedTint", kSkin, kSkinPieces, kHornsOff, kPartMeshes, kSize }) {
                        if (root.contains(key)) {
                            data[key] = root[key];
                        }
                    }
                    g_playerLook = MakePlayerLook(std::move(data));
                    const auto& parts = root["srmnpcLook"].contains("parts") ? root["srmnpcLook"]["parts"] : nlohmann::ordered_json();
                    for (auto it = parts.begin(); g_playerLook && parts.is_object() && it != parts.end(); ++it) {
                        const auto& part = it.value();
                        if (!part.is_object() || !part.contains("shape") || !part["shape"].is_string()) {
                            continue;
                        }
                        const auto numbers = util::UnpackNumbers(part["shape"].get_ref<const std::string&>());
                        FodShape   shape;
                        shape.hasBind = part.value("bound", false);
                        for (std::size_t i = 0; i + 2 < numbers.size(); i += 3) {
                            shape.verts.emplace_back(numbers[i], numbers[i + 1], numbers[i + 2]);
                        }
                        if (const int type = part.value("type", 0); type == static_cast<int>(RE::BGSHeadPart::HeadPartType::kEyes)) {
                            g_playerLook->bakedEyes.emplace(it.key(), std::move(shape));
                        } else {
                            g_playerLook->bakedTypes[it.key()] = type;
                            g_playerLook->bakedParts.emplace(it.key(), std::move(shape));
                        }
                    }
                }
            } catch (const std::exception& e) {
                g_playerLook.reset();
                logger::warn("RealMenu: the look data of preset {} not used on your character - {}", a_path, e.what());
            }
            if (g_playerLook) {
                g_playerLook->notBefore = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
                logger::info("RealMenu: preset look for the player - face textures {}, face colours {}, body skin {}, {} eye shape(s), {} other face shape(s)",
                    g_playerLook->textures ? "yes" : "none", g_playerLook->tint.is_object() ? "yes" : "none",
                    g_playerLook->skin.Empty() ? "none" : "yes", g_playerLook->bakedEyes.size(), g_playerLook->bakedParts.size());
            }
        }
        if (g_playerLook == before) {
            return;
        }
        if (!PlayerLookFits(g_playerLook) && g_playerTint) {  // the game's own render of the colour layers again
            g_playerTint.reset();
            g_playerTintSig.clear();
            g_playerBody.reset();
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();
        }
        PlayerHeight("preset loaded");
        if (PlayerSkinOn("preset loaded")) {
            ShapeLater(900, []() {  // after RaceMenu's own rebuild
                if (auto pc = RE::PlayerCharacter::GetSingleton(); pc && !g_active) {
                    pc->DoReset3D(true);
                }
            });
        }
        for (const int ms : { 50, 1300, 2000 }) {
            ShapeLater(ms, PlayerLookFollow);
        }
    }

    std::unordered_set<RE::FormID> g_hiddenBefore;   // NPCs already not drawn when the player's own RaceMenu opened
    std::unordered_set<RE::FormID> g_rebuiltHidden;  // NPCs rebuilt after this close already

    // What a 3D looks like to the renderer, and why it can't be drawn (empty: nothing found).
    struct DrawState
    {
        std::string why;
        bool        rebuild = false;  // only a new 3D helps
        std::string text;             // for the log
    };

    DrawState DrawStateOf(RE::Actor* a_npc, RE::NiAVObject* a_root)
    {
        const auto finite = [](const RE::NiAVObject* a_object) {
            const auto& w = a_object->world;
            const auto& b = a_object->worldBound;
            return std::isfinite(w.translate.x + w.translate.y + w.translate.z + w.scale + w.rotate.entry[0][0] + w.rotate.entry[1][1] + w.rotate.entry[2][2]) &&
                   std::isfinite(b.center.x + b.center.y + b.center.z + b.radius);
        };
        const RE::NiAVObject* top = a_root;
        std::string           hiddenParent;
        for (auto parent = a_root->parent; parent; parent = parent->parent) {
            top = parent;
            if (parent->GetAppCulled()) {
                hiddenParent = parent->name.empty() ? "?" : parent->name.c_str();
            }
        }
        const auto            playerRoot = RE::PlayerCharacter::GetSingleton()->Get3D(false);
        const RE::NiAVObject* playerTop = playerRoot;
        for (auto parent = playerRoot ? playerRoot->parent : nullptr; parent; parent = parent->parent) {
            playerTop = parent;
        }
        std::string broken;
        RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
            if (finite(a_object)) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            broken = a_object->name.empty() ? "?" : a_object->name.c_str();
            return RE::BSVisit::BSVisitControl::kStop;
        });
        int   meshes = 0, shown = 0, clear = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geo) {
            ++meshes;
            bool hidden = false;
            for (const RE::NiAVObject* o = a_geo; o && o != a_root; o = o->parent) {
                hidden = hidden || o->GetAppCulled();
            }
            if (!hidden) {
                ++shown;
                const auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                const auto shader = prop ? netimmerse_cast<RE::BSShaderProperty*>(prop) : nullptr;
                clear += shader && shader->alpha < 0.05f ? 1 : 0;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        const auto  fadeNode = a_root->AsFadeNode();
        const float fade = fadeNode ? fadeNode->GetRuntimeData().currentFade : -1.0f;
        const auto& bound = a_root->worldBound;
        const float away = bound.center.GetDistance(a_npc->GetPosition());

        DrawState out;
        if (!broken.empty()) {
            out = { std::format("'{}' has no valid place", broken), true, {} };
        } else if (!hiddenParent.empty()) {
            out = { std::format("the node '{}' above it is hidden", hiddenParent), true, {} };
        } else if (playerTop && top != playerTop) {
            out = { "its 3D is not in the world's scene", true, {} };
        } else if (a_root->GetAppCulled()) {
            out = { "it is hidden", false, {} };
        } else if (fade >= 0.0f && fade < 0.05f) {
            out = { "it is faded out", false, {} };
        } else if (bound.radius < 1.0f || away > 500.0f + bound.radius) {
            out = { "its bounds are wrong", true, {} };
        } else if (meshes > 0 && shown == 0) {
            out = { "all its meshes are hidden", true, {} };
        } else if (shown > 0 && clear == shown) {
            out = { "all its meshes are see-through", true, {} };
        }
        out.text = std::format("hidden {}, fade {:.2f}, meshes {} ({} shown, {} see-through), bounds {:.0f} wide / {:.0f} off, scale {:.2f}, 3D {:.0f} units off", a_root->GetAppCulled(),
            fade, meshes, shown, clear, bound.radius, away, a_root->world.scale, a_root->world.translate.GetDistance(a_npc->GetPosition()));
        return out;
    }

    // Main thread: a_fn(actor, root) for each NPC near the player with a 3D.
    void NearNpcs(const std::function<void(RE::Actor*, RE::NiAVObject*)>& a_fn)
    {
        const auto player = RE::PlayerCharacter::GetSingleton();
        const auto lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists) {
            return;
        }
        std::vector<RE::NiPointer<RE::Actor>> npcs;  // a_fn may rebuild one
        for (auto& handle : lists->highActorHandles) {
            if (auto npc = handle.get(); npc && npc.get() != player) {
                npcs.push_back(std::move(npc));
            }
        }
        for (const auto& npc : npcs) {
            const auto root = npc->Get3D();
            if (root && !npc->IsDisabled() && npc->GetPosition().GetDistance(player->GetPosition()) <= 1000.0f) {
                a_fn(npc.get(), root);
            }
        }
    }

    // Main thread, after the player's own RaceMenu closed: an NPC next to the player that can't be drawn since is written to the
    // log and shown again - its flag / fade set back, or its 3D built anew (once per close), as opening RaceMenu on it does.
    void ShowLeftHidden(int a_ms)
    {
        const auto ui = RE::UI::GetSingleton();
        if (g_active || !ui || ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return;
        }
        NearNpcs([a_ms](RE::Actor* a_npc, RE::NiAVObject* a_root) {
            const auto id = a_npc->GetFormID();
            const auto state = DrawStateOf(a_npc, a_root);
            logger::info("RealMenu: {} ms after the player's RaceMenu - {} [{:08X}] {:.0f} units away: {}", a_ms, a_npc->GetDisplayFullName(), id,
                a_npc->GetPosition().GetDistance(RE::PlayerCharacter::GetSingleton()->GetPosition()), state.text);
            if (state.why.empty() || g_hiddenBefore.contains(id)) {
                return;
            }
            if (state.rebuild) {
                if (!g_rebuiltHidden.insert(id).second) {
                    return;
                }
                a_npc->DoReset3D(true);
            } else {
                a_root->SetAppCulled(false);
                if (const auto fade = a_root->AsFadeNode()) {
                    fade->GetRuntimeData().currentFade = 1.0f;
                }
            }
            logger::info("RealMenu: {} was not drawn after the player's RaceMenu ({}) - {}", a_npc->GetDisplayFullName(), state.why,
                state.rebuild ? "its 3D is built anew" : "shown again");
        });
    }

    void PlayerMenuOpened()
    {
        if (!g_active) {  // an NPC session has noted its own
            g_hornsAtOpen = SkinHorns::Hidden(RE::PlayerCharacter::GetSingleton()->GetActorBase());
            PartColoursOpened(RE::PlayerCharacter::GetSingleton()->GetActorBase());
        }
        SKSE::GetTaskInterface()->AddTask([]() {
            g_hiddenBefore.clear();
            g_rebuiltHidden.clear();
            NearNpcs([](RE::Actor* a_npc, RE::NiAVObject* a_root) {
                // hidden / see-through on purpose (invisible, a ghost); a broken 3D is still to be mended after the menu
                if (const auto state = DrawStateOf(a_npc, a_root); !state.why.empty()) {
                    logger::info("RealMenu: {} [{:08X}] is not drawn as the player's RaceMenu opens ({}): {}", a_npc->GetDisplayFullName(), a_npc->GetFormID(), state.why, state.text);
                    if (state.why.starts_with("it is") || state.why.starts_with("all its")) {
                        g_hiddenBefore.insert(a_npc->GetFormID());
                    }
                }
            });
        });
    }

    // The 3D-loaded
    // event alone missed her. 3 s after each game load every loaded NPC with an own preset whose LoadCharacterEx has
    // not answered yet gets it (again). A second call while the first is still on its way only rebuilds her once more.
    void PlayerMenuClosed()
    {
        if (!g_active) {
            MenuCameraHeight::g_opening = true;
            MenuCameraHeight::g_byEyes = false;
            CloseOwnParts();  // the parts OpenPlayerParts listed are not playable again
            for (const int ms : { 100, 700, 2500, 6000 }) {
                ShapeLater(ms, [ms]() { ShowLeftHidden(ms); });
            }
            std::lock_guard lock(g_ownFaceLock);
            g_ownFaceThisMenu = false;
        }
    }

    std::string PlayerLookForSave()
    {
        return g_playerLook ? g_playerLook->data.dump() : g_playerLookAside;  // one that is held back stays in the save
    }

    void PlayerLookFromSave(const std::string& a_text)
    {
        ForgetPlayerLooks();
        g_playerLook.reset();
        g_playerTint.reset();
        g_playerTintSig.clear();
        g_playerSkinFor.reset();
        g_playerLookAside.clear();
        ++g_playerLookLoad;
        LookGuard::Finished(LookGuard::kPlayer, false);  // another load while the last one's was going on
        if (a_text.empty()) {
            return;
        }
        if (!LookGuard::PlayerMayPutOn(a_text)) {
            g_playerLookAside = a_text;
            return;
        }
        try {
            g_playerLook = MakePlayerLook(nlohmann::ordered_json::parse(a_text, nullptr, false));
        } catch (const std::exception& e) {
            logger::warn("RealMenu: the preset look of your character in this save could not be read - {}", e.what());
        }
        if (g_playerLook) {
            LookGuard::PlayerBegin(a_text);  // until it is on (PlayerLookAfterLoad)
            if (auto player = RE::PlayerCharacter::GetSingleton(); player && !g_playerLook->meshes.empty()) {
                SetPresetMeshes(player->GetActorBase(), g_playerLook->meshes, "the player's preset look in the save");
            }
            logger::info("RealMenu: the player's preset look read from the save ({} {})", g_playerLook->race, g_playerLook->female ? "female" : "male");
        }
    }

    // Main thread, after a game load and after the menu put the player's head parts on again: the game keeps one part of each type, so a hair whose extra pieces are typed Hair as well (Women of
    // Skyrim Refined's) comes back with one piece, on NPCs too (their look's load sees to it). All pieces go on the player's record again.
    void PlayerWholeHair()
    {
        using HT = RE::BGSHeadPart::HeadPartType;
        const auto player = RE::PlayerCharacter::GetSingleton();
        const auto base = player ? player->GetActorBase() : nullptr;
        if (!base || !base->headParts || base->numHeadParts <= 0) {
            return;
        }
        const std::vector<RE::BGSHeadPart*> now(base->headParts, base->headParts + base->numHeadParts);
        const auto                          hairWithPieces = [](RE::BGSHeadPart* a_p) {
            return a_p && a_p->type.get() == HT::kHair && !a_p->IsExtraPart() &&
                   std::ranges::any_of(a_p->extraParts, [](auto* a_e) { return a_e && a_e->type.get() == HT::kHair; });
        };
        const auto on = std::ranges::find_if(now, hairWithPieces);
        auto       hair = on != now.end() ? *on : nullptr;
        if (!hair && g_playerLook) {  // only a piece of the preset's hair is left, and no other hair
            for (const auto& [part, mesh] : g_playerLook->meshes) {
                const auto isPiece = [&](auto* a_p) { return a_p && std::ranges::find(part->extraParts, a_p) != part->extraParts.end(); };
                if (hairWithPieces(part) && std::ranges::any_of(now, isPiece) &&
                    std::ranges::none_of(now, [&](auto* a_p) { return a_p && a_p->type.get() == HT::kHair && !a_p->IsExtraPart() && !isPiece(a_p); })) {
                    hair = part;
                    break;
                }
            }
        }
        WholeHair(base, hair);
    }

    void PlayerLookAfterLoad()
    {
        if (!g_playerLook) {
            return;
        }
        ShapeLater(1500, []() {
            auto player = RE::PlayerCharacter::GetSingleton();
            if (g_playerLook && !g_active && player && player->Is3DLoaded()) {
                PlayerSkinOn("game load");
                PlayerWholeHair();
                player->DoReset3D(true);  // body skin + head with its look; PlayerLookFollow after the head build
            }
            ShapeLater(4000, [load = g_playerLookLoad]() {  // the rebuild and the last PlayerLookFollow are through
                if (load == g_playerLookLoad) {
                    LookGuard::Finished(LookGuard::kPlayer);
                }
            });
        });
    }

    std::optional<bool> RemovePlayerLook(std::string_view a_why)
    {
        auto ui = RE::UI::GetSingleton();
        auto player = RE::PlayerCharacter::GetSingleton();
        auto base = player ? player->GetActorBase() : nullptr;
        auto race = player ? player->GetRace() : nullptr;
        if (g_active || !base || !race || (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME))) {
            return std::nullopt;
        }
        auto look = g_playerLook;
        if (!look && !g_playerLookAside.empty()) {  // held back by LookGuard: its head is on all the same
            try {
                look = MakePlayerLook(nlohmann::ordered_json::parse(g_playerLookAside, nullptr, false));
            } catch (const std::exception&) {
                logger::warn("RealMenu: your character's held back preset look could not be read - only its known head parts are taken off");
            }
        }
        // The preset's head parts: not playable ones, and ones that can't change shape (RaceMenu can crash on those without this mod)
        const auto brought = [&](RE::BGSHeadPart* a_part) {
            const char* id = a_part->GetFormEditorID();
            const auto  in = [a_part](const PartMeshes& a_list) {
                return std::ranges::any_of(a_list, [a_part](const auto& a_m) { return a_m.first == a_part; });
            };
            return in(g_playerMeshes) || in(PresetMeshes(base)) || (look && in(look->meshes)) ||
                   (id && look && look->textures && !a_part->flags.any(RE::BGSHeadPart::Flag::kPlayable) && look->textures->shapes.contains(id));
        };
        std::vector<RE::BGSHeadPart*> keep, gone;
        std::set<RE::BGSHeadPart*>    keptExtras, goneExtras;
        for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
            auto part = base->headParts[i];
            if (!part) {
                continue;
            }
            const bool off = !part->IsExtraPart() && brought(part);
            (off ? gone : keep).push_back(part);
            (off ? goneExtras : keptExtras).insert(part->extraParts.begin(), part->extraParts.end());
        }
        if (!look && gone.empty()) {
            return false;
        }
        std::erase_if(keep, [&](RE::BGSHeadPart* a_part) { return goneExtras.contains(a_part) && !keptExtras.contains(a_part); });
        // The race's own part of the same type instead (none: the head build picks one itself)
        const auto  face = race->faceRelatedData[base->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale];
        std::string names;
        for (auto old : gone) {
            RE::BGSHeadPart* own = nullptr;
            if (face && face->headParts) {
                for (auto part : *face->headParts) {
                    if (part && part->type.get() == old->type.get() && !part->IsExtraPart() && !brought(part)) {
                        own = part;
                        break;
                    }
                }
            }
            names += std::format(" {} -> {}", old->GetFormEditorID(), own ? own->GetFormEditorID() : "none");
            if (!own || std::ranges::find(keep, own) != keep.end()) {
                continue;
            }
            keep.push_back(own);
            for (auto extra : own->extraParts) {
                if (extra && std::ranges::find(keep, extra) == keep.end()) {
                    keep.push_back(extra);
                }
            }
        }
        if (!gone.empty() && keep.size() <= 127) {
            auto parts = RE::calloc<RE::BGSHeadPart*>(std::max<std::size_t>(keep.size(), 1));  // the old array is left alone (a few bytes)
            std::ranges::copy(keep, parts);
            base->headParts = parts;
            base->numHeadParts = static_cast<std::int8_t>(keep.size());
        }
        ForgetPlayerLooks();
        g_playerLook.reset();
        g_playerLookAside.clear();
        g_playerTint.reset();
        g_playerTintSig.clear();
        g_playerBody.reset();
        PlayerSkinOn(a_why);
        PlayerHeight(a_why);
        SetPresetMeshes(base, {}, a_why);
        PartColours::Put(base, {});
        // The body colour of the player's own Skin Tone again, not the one that matched the preset's face
        for (auto tint : *PlayerTints()) {
            if (tint && tint->type == static_cast<std::uint32_t>(kSkinToneType)) {
                RE::NiColorA result{};
                base->SetSkinFromTint(&result, reinterpret_cast<RE::TintMask*>(tint), true);
                break;
            }
        }
        base->AddChange(RE::TESNPC::ChangeFlags::kFace);
        const auto recolour = []() {
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();  // the game's own render of the colour layers
        };
        recolour();
        if (player->Is3DLoaded()) {
            player->DoReset3D(true);
            ShapeLater(600, [recolour]() {
                auto pc = RE::PlayerCharacter::GetSingleton();
                if (g_active || !pc || !pc->Is3DLoaded()) {
                    return;
                }
                recolour();
                pc->UpdateSkinColor();
                SKSE::ModCallbackEvent paints{ "RSM_ShadersInvalidated", "", 0.0f, nullptr };  // the paints' own colours back
                SKSE::GetModCallbackEventSource()->SendEvent(&paints);
            });
        }
        logger::info("RealMenu: your character's preset look taken off ({}) - head parts:{}", a_why, names.empty() ? " none" : names);
        return true;
    }

    std::size_t CleanOverlayParts(RE::TESNPC* a_npc) { return DropEmptyOverlayParts(a_npc); }

    bool PlayerResetting() { return g_playerResetting.load(); }

    std::atomic<bool> g_playerHeld{ false };

    // Your character stands still (no movement, fighting, sneaking, menus, activating) while Reset Player works on it: rebuilt
    // while it walks, its animations break. Controls something else (a quest) has off already are left alone. Any thread.
    void HoldPlayer(bool a_on)
    {
        if (!a_on) {
            if (g_playerHeld.exchange(false)) {
                Papyrus::CallStatic("Game", "EnablePlayerControls", [](const Papyrus::Variable&) {}, true, true, false, false, true, true, true, false,
                    std::int32_t(0));
                logger::info("RealMenu: Reset Player - your character can move again");
            }
            return;
        }
        if (g_playerHeld) {
            return;
        }
        Papyrus::CallStatic("Game", "IsMovementControlsEnabled", [](const Papyrus::Variable& a_v) {
            if (!a_v.IsBool() || !a_v.GetBool() || g_playerHeld.exchange(true)) {
                return;
            }
            Papyrus::CallStatic("Game", "DisablePlayerControls", [](const Papyrus::Variable&) {}, true, true, false, false, true, true, true, false,
                std::int32_t(0));
            logger::info("RealMenu: Reset Player - your character stands still until it is done");
        });
    }

    PlayerReset PlayerResetState()
    {
        if (OwnFaceNow()) {
            return PlayerReset::kOwnFace;
        }
        return g_playerLook || !g_playerLookAside.empty() ? PlayerReset::kRaceHead : PlayerReset::kNothing;
    }

    RE::FormID LocalIdIn(std::string_view a_plugin, RE::FormID a_id)
    {
        auto data = RE::TESDataHandler::GetSingleton();
        auto file = data ? data->LookupModByName(a_plugin) : nullptr;
        return file && file->IsLight() ? a_id & 0xFFF : a_id;
    }

    bool NpcLookOnPlayer()
    {
        std::lock_guard lock(g_ownFaceLock);
        return g_playerLook || !g_playerLookAside.empty() || (g_ownFace.face && g_ownFace.npc);
    }

    void KeepOwnFaceForChange()
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        {
            std::lock_guard lock(g_ownFaceLock);
            if (g_ownFaceNext) {
                return;  // the change is for a preset: kept already
            }
        }
        if (!OwnFaceWanted(player)) {
            return;
        }
        if (auto face = OwnFaceAsNow(player)) {
            std::lock_guard lock(g_ownFaceLock);
            g_ownFace = KeptFace{ std::move(face), false };
            g_ownFaceThisMenu = true;
        }
    }

    void ForgetOwnFace()
    {
        std::lock_guard lock(g_ownFaceLock);
        g_ownFace = {};
    }

    bool PutOwnFaceBack(bool a_stay)
    {
        const auto face = OwnFaceNow();
        const auto race = face ? RE::TESForm::LookupByEditorID<RE::TESRace>(face->race) : nullptr;
        if (!face || !race) {
            if (face) {
                logger::warn("RealMenu: your character's own look not put back - its race {} is not in the game now", face->race);
            }
            return false;
        }
        if (g_playerResetting.exchange(true)) {
            return true;
        }
        std::thread([face, id = race->GetFormID(), a_stay]() {
            const auto wait = [](int a_ms) { std::this_thread::sleep_for(std::chrono::milliseconds(a_ms)); };
            const auto menuOpen = []() {
                auto ui = RE::UI::GetSingleton();
                return ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
            };
            const auto file = PresetJslot(kOwnFaceFile);
            auto       problem = "";
            // Through the player's own RaceMenu, opened and closed by itself: its script keeps colours and sliders of its own
            for (int i = 0; i < 6000 && SKSEMenuFramework::IsAnyBlockingWindowOpened(); ++i) {  // 10 minutes
                wait(100);
            }
            HoldPlayer(true);
            wait(500);  // the rebuild of RemovePlayerLook
            {
                std::error_code ec;
                std::filesystem::create_directories(file.parent_path(), ec);
                std::ofstream out(file, std::ios::binary | std::ios::trunc);
                out << face->preset;
                if (!out) {
                    problem = "its file could not be written";
                }
            }
            if (!*problem && (g_active || menuOpen() || SKSEMenuFramework::IsAnyBlockingWindowOpened())) {
                problem = "another menu is open";
            }
            if (OwnFaceNow() != face) {
                problem = "another save was loaded";
            }
            // Closing RaceMenu can give the character a new ID, and the Load menu lists saves by it: the ID it has now stays
            auto       saves = RE::BGSSaveLoadManager::GetSingleton();
            const auto playerId = saves ? saves->currentPlayerID : 0;
            const auto load = g_playerLookLoad;
            bool       stays = false;  // RaceMenu is left open for the user
            if (!*problem) {
                SKSE::GetTaskInterface()->AddTask([]() { Papyrus::CallStatic("Game", "ShowRaceMenu", [](const Papyrus::Variable&) {}); });
                for (int i = 0; i < 300 && !menuOpen(); ++i) {  // 30 s
                    wait(100);
                }
                wait(1000);  // its lists and RaceMenu's script are up
                if (!menuOpen() || g_active) {
                    problem = "RaceMenu did not open";
                } else {
                    SKSE::GetTaskInterface()->AddUITask([id, female = face->female]() {
                        RaceSwitch::SwitchThen(id, female, [](bool a_ok) {
                            if (!a_ok) {
                                logger::warn("RealMenu: Reset Player - the switch to its own race / sex failed");
                                return;
                            }
                            RunConfirmedPreset(std::format("SKSE\\Plugins\\CharGen\\Exported\\{}.jslot", kOwnFaceFile), true, false, true);
                        }, RaceSwitch::Pace::kFast);
                    });
                    for (int i = 0; i < 400 && menuOpen() && OwnFaceNow() == face; ++i) {  // 40 s; gone once it is loaded
                        wait(100);
                    }
                    if (OwnFaceNow() == face) {
                        problem = "RaceMenu did not load it";
                    } else {
                        wait(900);  // RaceMenu's reload of its sliders and colours (0.5 s), then the head parts
                        // RaceMenu's script puts the look's hair colour on, up to seconds later; until then the race's is on.
                        // Held once it is there: the script may still put the colour on that it had at the open.
                        const auto hair = HairColorIn(face->preset);
                        auto       there = std::make_shared<std::atomic<bool>>(false);
                        for (int i = 0; i < 40 && menuOpen() && !there->load(); ++i) {
                            SKSE::GetTaskInterface()->AddUITask([hair, there, last = i == 39]() {
                                auto ui = RE::UI::GetSingleton();
                                if (there->load() || g_active || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                                    return;
                                }
                                const auto now = PlayerHairColor();
                                if (!hair || (now && *now == *hair)) {
                                    HoldHairAsNow();
                                    there->store(true);
                                } else if (last) {
                                    logger::warn("RealMenu: Reset Player - RaceMenu did not put your own hair colour {:06X} on ({})", *hair,
                                        now ? std::format("{:06X} is on", *now) : std::string("none is on"));
                                }
                            });
                            wait(100);
                        }
                        SKSE::GetTaskInterface()->AddTask([face]() {
                            try {
                                const auto erin = nlohmann::json::parse(face->preset).value(kErinText, std::string());
                                if (!erin.empty() && erin != RaceSwitch::PlayerErinText()) {
                                    const bool put = RaceSwitch::PutPlayerErinText(erin);
                                    logger::info("RealMenu: Reset Player - your own Erin extras (skin texture, extra colours, eyes) {}",
                                        put ? "put back" : "NOT put back");
                                }
                            } catch (const std::exception& e) {
                                logger::warn("RealMenu: Reset Player - Erin extras not put back: {}", e.what());
                            }
                        });
                        // Until the colours stayed right for 0.6 s: RaceMenu's script may still be writing its own
                        auto right = std::make_shared<std::atomic<int>>(0);
                        for (int i = 0; i < 80 && menuOpen() && right->load() < 6; ++i) {
                            SKSE::GetTaskInterface()->AddUITask([right]() { right->store(OwnFaceTintsRight() ? right->load() + 1 : 0); });
                            wait(100);
                        }
                    }
                    stays = a_stay && !*problem && menuOpen();
                    if (stays) {
                        SKSE::GetTaskInterface()->AddUITask([]() { RaceSwitch::StartFromNow(); });
                    } else if (menuOpen()) {
                        SKSE::GetTaskInterface()->AddUITask([]() { RaceSwitch::CloseMenu("Reset Player"); });
                    }
                    for (int i = 0; i < 100 && !stays && menuOpen(); ++i) {
                        wait(100);
                    }
                    if (!stays) {
                        HoldPlayer(false);  // done for the eye; the rest needs no standing still
                    }
                    for (const int ms : { 0, 100, 400, 1000, 1500 }) {  // the game may make the new one late
                        if (stays) {
                            break;  // still open: what comes now is the user's own editing
                        }
                        wait(ms);
                        SKSE::GetTaskInterface()->AddTask([saves, playerId, load]() {
                            auto ui = RE::UI::GetSingleton();
                            if (load == g_playerLookLoad && ui && !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                                OwnFaceTintsRight();
                            }
                            if (saves && playerId && load == g_playerLookLoad && saves->currentPlayerID != playerId) {
                                saves->currentPlayerID = playerId;
                                logger::info("RealMenu: Reset Player - your character's ID put back (its saves stay together in the Load menu)");
                            }
                        });
                    }
                    wait(200);
                }
            }
            std::error_code ec;
            std::filesystem::remove(file, ec);
            const bool ok = !*problem;
            if (ok) {
                logger::info("RealMenu: Reset Player - your character's own look put back ({} {})", face->race, face->female ? "female" : "male");
            } else {
                logger::warn("RealMenu: Reset Player - your character's own look not put back: {}", problem);
            }
            const bool held = g_playerHeld;
            HoldPlayer(false);
            wait(300);  // before Clean Everything's save
            g_playerResetting = false;
            SKSE::GetTaskInterface()->AddTask([ok]() {
                g_ownFaceTints.clear();
                LogFeet(RE::PlayerCharacter::GetSingleton(), "after Reset Player");
                RE::DebugNotification(ok ? "ShowRaceMenu NPC: your character has their own look back" :
                                           "ShowRaceMenu NPC: your own look didn't come back. Try Reset Player again");
            });
            if (stays) {
                logger::info("RealMenu: Reset Player - RaceMenu stays open");
                while (menuOpen()) {
                    wait(200);
                }
                if (held) {  // once more: the menu was opened while the controls were off
                    g_playerHeld = true;
                    HoldPlayer(false);
                }
            }
        }).detach();
        return true;
    }

    void ResetPlayer(bool a_stay)
    {
        const auto state = PlayerResetState();
        if (state == PlayerReset::kNothing) {
            logger::info("RealMenu: Reset Player - no preset loaded on your character, nothing to reset");
            RE::DebugNotification("ShowRaceMenu NPC: you haven't changed your look with a preset or another race, so there's nothing to reset");
            return;
        }
        static std::atomic<bool> starting{ false };
        if (g_playerResetting || starting.exchange(true)) {
            return;
        }
        HoldPlayer(true);  // the character may be walking: it stops first
        ShapeLater(400, [a_stay]() {
            starting = false;
            const auto off = RemovePlayerLook("Reset Player");
            if (!off) {
                HoldPlayer(false);
                RE::DebugNotification("ShowRaceMenu NPC: close RaceMenu first, then try Reset Player again");
                return;
            }
            if (!PutOwnFaceBack(a_stay)) {
                ShapeLater(1500, []() { HoldPlayer(false); });  // after the rebuild
                RE::DebugNotification("ShowRaceMenu NPC: your character has a normal head again");
            }
        });
    }

    constexpr std::string_view kNotNpc = "|own";  // after the race in the save: the preset on the player was not an NPC's

    std::string OwnFaceForSave()
    {
        std::lock_guard lock(g_ownFaceLock);
        const auto&     face = g_ownFace.face;
        return face ? std::format("{}{}\n{}\n{}", face->race, g_ownFace.npc ? "" : kNotNpc, face->female ? "F" : "M", face->preset) : std::string();
    }

    void OwnFaceFromSave(const std::string& a_text)
    {
        std::shared_ptr<OwnFace> face;
        bool                     npc = true;
        const auto               first = a_text.find('\n');
        if (first != std::string::npos && a_text.size() > first + 3 && a_text[first + 2] == '\n') {
            face = std::make_shared<OwnFace>();
            face->race = a_text.substr(0, first);
            if (face->race.ends_with(kNotNpc)) {
                face->race.resize(face->race.size() - kNotNpc.size());
                npc = false;
            }
            face->female = a_text[first + 1] == 'F';
            face->preset = a_text.substr(first + 3);
            logger::info("RealMenu: your character's own look (for Reset Player) read from the save ({} {})", face->race, face->female ? "female" : "male");
        }
        std::lock_guard lock(g_ownFaceLock);
        g_ownFace = KeptFace{ std::move(face), npc };
        g_ownFaceNext.reset();
        g_ownFaceFor.clear();
        g_ownFaceThisMenu = false;
    }

    // Main thread: the colours put on by PlayerColoursAtLoad onto a head built before them, once the new game's 3D is there. Not while
    // the loading screen is up: the player can still have the last game's head then, whose textures are gone. a_tries: frames left.
    void ShowPlayerColours(int a_tries)
    {
        auto ui = RE::UI::GetSingleton();
        auto player = RE::PlayerCharacter::GetSingleton();
        if (g_active || a_tries <= 0 || !player) {
            return;
        }
        if (!ui || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || !player->Is3DLoaded() || !player->GetFaceNode()) {
            ShapeLater(16, [a_tries]() { ShowPlayerColours(a_tries - 1); });
            return;
        }
        player->UpdateHairColor();
        REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
        updatePlayerTints();
        logger::info("RealMenu: the player's hair colour and makeup shown right after the loading screen");
    }

    bool g_playerSlidersSeen = false;  // main thread

    void PlayerSlidersSeen(bool a_seen) { g_playerSlidersSeen = a_seen; }

    void PlayerColoursAtLoad()
    {
        if (!std::exchange(g_playerSlidersSeen, true)) {
            ClearBorrowedFace(RE::PlayerCharacter::GetSingleton(), "a save from before they worked");
        }
        PlayerWholeHair();
        auto       object = RaceMenuScript();
        auto       base = RE::PlayerCharacter::GetSingleton()->GetActorBase();
        auto       data = RE::TESDataHandler::GetSingleton();
        const auto custom = object ? object->GetVariable("_customHair") : nullptr;
        const auto colour = object ? object->GetVariable("_color") : nullptr;
        const auto colours = object ? object->GetVariable("_tintColors") : nullptr;
        const auto textures = object ? object->GetVariable("_tintTextures") : nullptr;
        if (!base || !data || !custom || !colour || !colours || !textures) {
            logger::info("RealMenu: RaceMenu's copy of the player's colours not found - its script puts them on later");
            return;
        }
        // As its LoadHair: a colour of the user's own sits in RaceMenu's colour form, which no save keeps
        std::string hair = "not a custom one";
        auto        form = data->LookupForm<RE::BGSColorForm>(0x801, "RaceMenu.esp");
        if (form && base->headRelatedData && custom->IsBool() && custom->GetBool() && colour->IsInt()) {
            const auto rgb = static_cast<std::uint32_t>(colour->GetSInt());
            form->color.red = static_cast<std::uint8_t>(rgb >> 16);
            form->color.green = static_cast<std::uint8_t>(rgb >> 8);
            form->color.blue = static_cast<std::uint8_t>(rgb);
            base->headRelatedData->hairColor = form;
            hair = std::format("{:06X}", rgb & 0xFFFFFF);
        }
        // As its LoadTints: colour 0 and an empty texture = never saved, that layer stays
        const auto c = colours->IsArray() ? colours->GetArray() : nullptr;
        const auto t = textures->IsArray() ? textures->GetArray() : nullptr;
        auto       list = PlayerTints();
        int        changed = 0;
        for (std::uint32_t i = 0; c && t && list && i < list->size() && i < c->size() && i < t->size(); ++i) {
            auto tint = (*list)[i];
            if (!tint) {
                continue;
            }
            const auto& texture = (*t)[i];
            const auto  path = texture.IsString() ? std::string(texture.GetString()) : std::string();
            if (!path.empty() && tint->texture && TintKey(TintTexture(tint).c_str()) != TintKey(path.c_str())) {
                tint->texture->textureName = path;  // as SKSE's Game.SetNthTintMaskTexturePath does
                ++changed;
            }
            const auto argb = (*c)[i].IsInt() ? static_cast<std::uint32_t>((*c)[i].GetSInt()) : 0u;
            if (argb != 0 && argb != TintColor(tint)) {
                tint->alpha = static_cast<float>(argb >> 24) / 255.0f;
                tint->red = static_cast<std::uint8_t>(argb >> 16);
                tint->green = static_cast<std::uint8_t>(argb >> 8);
                tint->blue = static_cast<std::uint8_t>(argb);
                ++changed;
            }
        }
        logger::info("RealMenu: the player's colours put on at the load, from RaceMenu's copy - hair {}, {} makeup value(s) changed", hair, changed);
        ShowPlayerColours(3000);
    }
}
