// SessionColours - the session's tint list and hair colour, the player's own ones kept safe, and what a race change does to them.

#include "Internal.h"

namespace RealMenu
{
    // An NPC's own hair colour form (one per NPC, made once, reused) - never RaceMenu's 0x801 form, which is the
    // player's custom hair colour. Null if none could be made. 0.4.280: shared with PutLookHairColor.
    RE::BGSColorForm* NpcHairForm(RE::TESNPC* a_npc)
    {
        static std::map<RE::TESNPC*, RE::BGSColorForm*> forms;
        auto& form = forms[a_npc];
        if (!form) {
            auto factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::BGSColorForm>();
            form = factory ? factory->Create() : nullptr;
            if (form) {
                logger::info("RealMenu: own hair colour form {:08X} made for {:08X}", form->GetFormID(), a_npc ? a_npc->GetFormID() : 0);
            }
        }
        return form;
    }

    // The session NPC's record got the colour its hair shows (FillMakeupList), not one the user picked: the form it had before.
    struct ShownHairOn
    {
        RE::TESNPC*       base = nullptr;
        RE::BGSColorForm* before = nullptr;
        std::uint32_t     rgb = 0;
    };

    std::optional<ShownHairOn> g_shownHairOn;  // main thread

    // Session end with no look saved: that form back on the record. Ours is not kept in a save - the NPC came back with no hair
    // colour at all, and a preset saved from it was black. Main thread.
    void ShownHairOff(bool a_saved)
    {
        const auto on = std::exchange(g_shownHairOn, std::nullopt);
        auto       head = on && !a_saved ? on->base->headRelatedData : nullptr;
        if (!head || !head->hairColor || head->hairColor != NpcHairForm(on->base)) {
            return;
        }
        const auto& c = head->hairColor->color;
        if ((std::uint32_t(c.red) << 16 | std::uint32_t(c.green) << 8 | c.blue) != on->rgb) {
            return;  // another colour was picked
        }
        head->hairColor = on->before;
        logger::info("RealMenu: {} [{:08X}] - its own hair colour {:08X} is on its record again (nothing was saved)",
            on->base->GetName() ? on->base->GetName() : "?", on->base->GetFormID(), on->before ? on->before->GetFormID() : 0);
    }

    // Main thread: Hair Color picker on her (0.4.37). Her hair colour becomes a colour form of ours (NpcHairForm).
    // Kept on close by SaveHairColor.
    void ApplyHairColor(const std::string& a_value)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = npc ? npc->GetActorBase() : nullptr;
        if (!base || !base->headRelatedData) {
            logger::info("RealMenu: Hair Color picker - it has no head data, ignored");
            return;
        }
        std::int64_t value = 0;
        try {
            value = std::stoll(a_value);
        } catch (...) {
            return;
        }
        auto form = NpcHairForm(base);
        if (!form) {
            logger::warn("RealMenu: Hair Color picker - no colour form made");
            return;
        }
        const auto c = static_cast<std::uint32_t>(value);
        form->color.red = static_cast<std::uint8_t>(c >> 16);
        form->color.green = static_cast<std::uint8_t>(c >> 8);
        form->color.blue = static_cast<std::uint8_t>(c);
        form->color.alpha = 0;
        base->headRelatedData->hairColor = form;
        ColoursSoon(false, false, true);  // once per frame (was npc->UpdateHairColor() per event)
    }

    // The shadow block's tint list (the NPC's, edited by the menu).
    RE::BSTArray<TintEntry*>* ShadowTints()
    {
        return g_shadow ? reinterpret_cast<RE::BSTArray<TintEntry*>*>(g_shadow + TintListOffset()) : nullptr;
    }

    // Her tint list built again for her race + sex now, if it is empty or was built for another race / sex
    // (a race / sex change in the menu; the game does this for the player, never for our shadow list - trace
    // 2026-11-18: empty after a race change, then a sex change crashed in the slider reload, 95A25F). The builder
    // reads the TESNPC's race; the menu's ChangeRace sets only her actor race, so the base race is lent for the call.
    // a_force (0.4.168): built again even for the same race + sex (Reset race look: her picked Makeup textures off).
    // The builder
    // (3C17B0) takes each race tint's colour + alpha from her record's tint layers (TESNPC +0x260, matched by tint
    // index) and only falls back to the race preset's default when she has none. a_raceDefaults: her record layers
    // are lent away for the call -> every layer gets the race's default colour.
    void RebuildShadowTints(std::string_view a_why, bool a_force, bool a_raceDefaults, bool a_pluginLook)
    {
        auto npc = SessionNpc();
        auto base = npc ? npc->GetActorBase() : nullptr;
        auto list = ShadowTints();
        auto race = npc ? npc->GetRace() : nullptr;
        if (!base || !list || !race) {
            return;
        }
        const bool female = base->GetSex() == RE::SEX::kFemale;
        if (!a_force && !list->empty() && race == g_shadowRace && female == g_shadowFemale) {
            return;
        }
        const auto old = list->size();
        g_tintsTagged.clear();  // a new list - a loaded look's snapshot no longer applies
        auto       baseRace = base->race;
        auto       recordLayers = base->tintLayers;
        base->race = race;
        if (a_raceDefaults) {
            base->tintLayers = nullptr;
        }
        REL::Relocation<void (*)(RE::TESNPC*, RE::BSTArray<void*>*)> build{ Addr::Game(kBuildNpcTints) };
        build(base, reinterpret_cast<RE::BSTArray<void*>*>(list));
        base->race = baseRace;
        base->tintLayers = recordLayers;
        if (!a_raceDefaults) {
            SkinToneFromTemplate(npc.get(), a_why, a_pluginLook);
            NoteOriginalColours(npc.get(), a_why);  // built from her record layers - her original colours if on her own race
        }
        g_texOrig.clear();  // its entries are new
        g_shadowRace = race;
        g_shadowFemale = female;
        g_tintEdited = true;  // her saved tint file is the old race's - the live render goes on her face
        g_tintListDirty = true;  // her own texture still shows the old list - render it again
        logger::info("RealMenu: its tint list built again for {} {} ({}): {} -> {} layers (base race {:08X}){}", race->GetFormEditorID(),
            female ? "female" : "male", a_why, old, list->size(), baseRace ? baseRace->GetFormID() : 0,
            a_raceDefaults ? " - the race's default colours" : "");
        SKSE::GetTaskInterface()->AddTask(WatchLiveTint);  // render now and after the race's head rebuild
        // a first visit
        // loads a look with 0 colours, so ApplyPresetTints never reached ApplyBodyTint - her body follows the new list
        SKSE::GetTaskInterface()->AddTask([]() {
            if (auto actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                ApplyBodyTint(actor.get());
            }
        });
    }

    // Base NPC -> the face texture set taken off it by FaceSetOff. Main thread.
    std::unordered_map<RE::FormID, RE::BGSTextureSet*> g_faceSetOff;

    // Some custom races (Frieren) name no face texture set: their look is on the head part itself. An NPC changed to such a
    // race kept its old race's set, so the new head was drawn with the old race's normal and subsurface maps. There the NPC
    // gets no set; on any other race the one taken off is back. True if the set was taken off now.
    bool FaceSetOff(RE::TESNPC* a_base, RE::TESRace* a_race, std::string_view a_when)
    {
        if (!a_base || !a_race || !a_base->headRelatedData) {
            return false;
        }
        auto&      set = a_base->headRelatedData->faceDetails;
        const auto kept = g_faceSetOff.find(a_base->GetFormID());
        if (NoFaceSetOn(a_base, a_race)) {
            if (!set) {
                return false;
            }
            logger::info("RealMenu: {} - its face texture set {:08X} taken off: {} has none, its head part's own textures are used ({})",
                a_base->GetName() ? a_base->GetName() : "?", set->GetFormID(), a_race->GetFormEditorID(), a_when);
            g_faceSetOff[a_base->GetFormID()] = set;
            set = nullptr;
            return true;
        }
        if (kept != g_faceSetOff.end()) {
            if (!set) {
                set = kept->second;
            }
            g_faceSetOff.erase(kept);
        }
        return false;
    }

    // White shiny face on every UBE race in a session - her NPC kept her
    // record's face texture set (Ciel: 0003B522, vanilla Nord: femalehead_msn model-space normals) on the UBE head,
    // whose shader has model-space normals off (UBE's own set E011D49 has Femalehead_n). The menu's ChangeRace sets
    // only her race; the player gets the new race's set from the game. Now, at the session's start (she may already
    // be on another race from an earlier session) and after each race change, a face texture set that is not one of
    // her race's (her sex) is replaced by that race's default, before her head is built. Erin: its default set is
    // Erin's own (face1); MuErinRace puts her Erin skin on top as before. 0.4.155: no "own record race" exception -
    // after a Done on another race her record race is that race too (0.4.154 test: nothing changed).
    // 0.4.163 (user screenshot 2026-11-20: Vicky white shiny face after Nord + Reset Lazy Follower - the reset put her
    // race back to Nord UBE but kept Nord's face set 0003B522): the check for any actor, also used by Reset Lazy
    // Follower. No face set (00000000: the head part's own textures - Vicky before any edit) is left alone; 0.4.155
    // had given her UBE's set at session start.
    void FaceSetFitsRace(RE::Actor* a_actor, std::string_view a_when)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        auto race = a_actor ? a_actor->GetRace() : nullptr;
        FaceSetOff(base, race, a_when);
        if (!base || !race || !base->headRelatedData || !base->headRelatedData->faceDetails) {
            return;
        }
        const auto sex = base->GetSex() == RE::SEX::kFemale ? RE::SEX::kFemale : RE::SEX::kMale;
        auto       face = race->faceRelatedData[sex];
        if (!face) {
            return;
        }
        auto       now = base->headRelatedData->faceDetails;
        const auto sets = face->faceDetailsTextureSets;
        if (now && sets && std::find(sets->begin(), sets->end(), now) != sets->end()) {
            return;  // already one of this race's
        }
        auto pick = face->defaultFaceDetailsTextureSet;
        if (!pick && sets && !sets->empty()) {
            pick = sets->front();
        }
        const auto diffuse = pick ? pick->textures[0].textureName.c_str() : nullptr;
        if (!pick || pick == now || !diffuse || !*diffuse) {
            return;  // no usable set of this race: hers stays
        }
        base->headRelatedData->faceDetails = pick;
        logger::info("RealMenu: its face texture set {:08X} -> {:08X} ({}'s default, {})", now ? now->GetFormID() : 0, pick->GetFormID(),
            race->GetFormEditorID(), a_when);
    }

    // In a session: FaceSetFitsRace for the session's NPC.
    void FaceSetFollowsRace(std::string_view a_when)
    {
        auto npc = SessionNpc();
        FaceSetFitsRace(npc.get(), a_when);
    }

    std::vector<KeptTint> g_keptPlayerTints;

    // The player's hair colour before her RaceMenu opened (0.4.56): its form and that form's colour.
    struct KeptHair
    {
        RE::BGSColorForm* form = nullptr;
        RE::Color         color{};
    };

    std::optional<KeptHair> g_keptPlayerHair;
    // The player's hair colour in each race / sex look of this menu session (look file name -> colour); UI thread
    std::unordered_map<std::string, KeptHair> g_lookHair;

    // The player's hair colour as it is now, kept under a look file's name (SaveSwitchPreset).
    void KeepLookHair(const std::string& a_look)
    {
        auto base = RE::PlayerCharacter::GetSingleton()->GetActorBase();
        if (base && base->headRelatedData && base->headRelatedData->hairColor) {
            auto form = base->headRelatedData->hairColor;
            g_lookHair[a_look] = KeptHair{ form, form->color };
        }
    }

    // The hair colour the player has after a race / sex change or a look put back. RaceMenu's script keeps a colour of its
    // own and puts it on at the end of its start (LoadHair) - with a slow script engine seconds later, on another race.
    // Until the user changes the colour, another one is put back (HoldPlayerHair).
    std::optional<KeptHair> g_heldHair;       // UI thread; none = nothing held
    int                     g_hairRecolours = 0;  // times the shown hair was recoloured for the held colour (a hair that never takes it)

    bool HairHeld() { return g_heldHair.has_value(); }

    void ForgetLookHair()
    {
        g_lookHair.clear();
        ForgetPlayerLooks();
        g_heldHair.reset();
    }

    // The player's hair colour as it is now is the right one.
    void HoldHairAsNow()
    {
        auto base = RE::PlayerCharacter::GetSingleton()->GetActorBase();
        auto form = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
        g_heldHair = form ? std::optional(KeptHair{ form, form->color }) : std::nullopt;
        g_hairRecolours = 0;
        if (form) {
            logger::info("RealMenu: player's hair colour {:08X} ({:02X}{:02X}{:02X}) held for this race / sex", form->GetFormID(), form->color.red,
                form->color.green, form->color.blue);
        }
    }

    // The player's hair colour on the record now, 0xRRGGBB.
    std::optional<std::uint32_t> PlayerHairColor()
    {
        auto base = RE::PlayerCharacter::GetSingleton()->GetActorBase();
        auto form = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
        if (!form) {
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(form->color.red) << 16 | static_cast<std::uint32_t>(form->color.green) << 8 | form->color.blue;
    }

    // The hair colour a look's text names, 0xRRGGBB.
    std::optional<std::uint32_t> HairColorIn(const std::string& a_look)
    {
        const auto root = nlohmann::json::parse(a_look, nullptr, false);
        if (!root.is_object() || !root.contains("actor") || !root["actor"].is_object() || !root["actor"].contains("hairColor") ||
            !root["actor"]["hairColor"].is_number_integer()) {
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(root["actor"]["hairColor"].get<std::int64_t>()) & 0xFFFFFF;
    }

    // A preset is loaded in the player's RaceMenu: one of this plugin's look files has its hair colour kept (a first visit's
    // clean file: as it is), a preset of the user brings its own.
    void HoldHairOfLook(const std::string& a_path)
    {
        if (!IsTempLookFile(a_path)) {
            g_heldHair.reset();
            return;
        }
        auto name = PresetFileName(a_path);
        for (const std::string_view end : { std::string_view(".jslot"), std::string_view("_Load") }) {
            if (name.ends_with(end)) {
                name.resize(name.size() - end.size());
            }
        }
        if (const auto it = g_lookHair.find(name); it != g_lookHair.end()) {
            g_heldHair = it->second;
            g_hairRecolours = 0;
        }
    }

    // 0.5 s after any preset load RaceMenu's panel sends RSM_HairColorChange with the preset's colour, as if the user
    // had picked it. Its script puts that colour on seconds later - by then the player can be on another race. The colour
    // of one of this plugin's look loads is on already, so that one event is dropped.
    struct OwnLookHair
    {
        std::uint32_t                         rgb = 0;
        std::chrono::steady_clock::time_point at{};
        RE::FormID                            race = 0;  // session: the NPC's race / sex at the load (OtherRaceHairEvent)
        bool                                  female = false;
    };

    std::vector<OwnLookHair> g_ownLookHair;  // UI thread; loads whose event has not come yet

    // The session NPC's race + sex now (0 without one).
    std::pair<RE::FormID, bool> SessionRaceSex()
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = npc ? npc->GetActorBase() : nullptr;
        auto race = npc ? npc->GetRace() : nullptr;
        return { race ? race->GetFormID() : 0, base && base->IsFemale() };
    }

    // One of this plugin's looks was loaded on the player / the session's NPC: a_data = the object skee filled (hairColor).
    void NoteOwnLookHair(const RE::GFxValue& a_data)
    {
        RE::GFxValue color;
        if (a_data.IsObject() && a_data.GetMember("hairColor", &color) && color.IsNumber()) {
            const auto [race, female] = SessionRaceSex();
            g_ownLookHair.push_back({ static_cast<std::uint32_t>(static_cast<std::int64_t>(color.GetNumber())) & 0xFFFFFF,
                std::chrono::steady_clock::now(), race, female });
        }
    }

    // True: a_color (the event's colour as text) is the one of such a load, and the held colour already.
    bool OwnLookHairEvent(const char* a_color)
    {
        const auto now = std::chrono::steady_clock::now();
        std::erase_if(g_ownLookHair, [now](const OwnLookHair& a_h) { return now - a_h.at > std::chrono::seconds(2); });
        const auto rgb = static_cast<std::uint32_t>(static_cast<std::int64_t>(std::strtod(a_color ? a_color : "", nullptr))) & 0xFFFFFF;
        const auto it = std::ranges::find(g_ownLookHair, rgb, &OwnLookHair::rgb);
        if (it == g_ownLookHair.end()) {
            return false;
        }
        g_ownLookHair.erase(it);
        const auto held = g_heldHair ? (static_cast<std::uint32_t>(g_heldHair->color.red) << 16 | static_cast<std::uint32_t>(g_heldHair->color.green) << 8 | g_heldHair->color.blue) :
                                       ~0u;
        logger::info("RealMenu: player's hair colour {:06X} sent by RaceMenu's panel after a look load - {}", rgb,
            held == rgb ? "dropped (it is on already)" : "let through (another one is on)");
        return held == rgb;
    }

    // The same event in a session. True: a_color is the one of a look loaded on the NPC for a race / sex it has left since
    // (two quick changes) - it would colour the hair of the race it is on now.
    bool OtherRaceHairEvent(const char* a_color)
    {
        const auto now = std::chrono::steady_clock::now();
        std::erase_if(g_ownLookHair, [now](const OwnLookHair& a_h) { return now - a_h.at > std::chrono::seconds(2); });
        const auto rgb = static_cast<std::uint32_t>(static_cast<std::int64_t>(std::strtod(a_color ? a_color : "", nullptr))) & 0xFFFFFF;
        const auto [race, female] = SessionRaceSex();
        bool sent = false, current = false;
        for (const auto& look : g_ownLookHair) {
            if (look.rgb == rgb) {
                sent = true;
                current = current || (look.race == race && look.female == female);
            }
        }
        if (!sent || current) {
            return false;  // picked by the user, or the colour of the look it has now
        }
        std::erase_if(g_ownLookHair, [rgb](const OwnLookHair& a_h) { return a_h.rgb == rgb; });
        logger::info("RealMenu: its hair colour {:06X} sent by RaceMenu's panel for the race / sex before - dropped", rgb);
        return true;
    }

    // Each frame of the player's RaceMenu: a hair colour nobody picked is replaced by the held one.
    void HoldPlayerHair()
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        auto base = player ? player->GetActorBase() : nullptr;
        if (!g_heldHair || !base || !base->headRelatedData) {
            return;
        }
        auto&      hair = base->headRelatedData->hairColor;
        const auto same = [](const RE::Color& a_l, const RE::Color& a_r) { return a_l.red == a_r.red && a_l.green == a_r.green && a_l.blue == a_r.blue; };
        if (hair && same(hair->color, g_heldHair->color)) {
            // the record is right: a head built while another colour was on it still shows that one
            constexpr int kMaxRecolours = 40;
            const auto    shown = g_hairRecolours < kMaxRecolours ? ShownHairColor(player) : std::nullopt;
            const auto    off = [&](int a_shift, std::uint8_t a_want) { return std::abs(static_cast<int>((*shown >> a_shift) & 0xFF) - a_want) > 3; };
            if (shown && (off(16, hair->color.red) || off(8, hair->color.green) || off(0, hair->color.blue))) {
                if (++g_hairRecolours == 1) {
                    logger::info("RealMenu: player's hair shows {:06X}, not its colour {:02X}{:02X}{:02X} - recoloured", *shown, hair->color.red,
                        hair->color.green, hair->color.blue);
                }
                player->UpdateHairColor();
            }
            return;
        }
        logger::info("RealMenu: player's hair colour {} was set late by RaceMenu's script - {:02X}{:02X}{:02X} put back",
            hair ? std::format("{:02X}{:02X}{:02X}", hair->color.red, hair->color.green, hair->color.blue) : std::string("(none)"),
            g_heldHair->color.red, g_heldHair->color.green, g_heldHair->color.blue);
        hair = g_heldHair->form;
        hair->color = g_heldHair->color;
        player->UpdateHairColor();
    }

    // That look's hair colour back on the player's record; the head built next has it on hair, brows and beard.
    void PutLookHair(const std::string& a_look)
    {
        auto       base = RE::PlayerCharacter::GetSingleton()->GetActorBase();
        const auto it = g_lookHair.find(a_look);
        if (it == g_lookHair.end() || !base || !base->headRelatedData) {
            return;
        }
        g_heldHair = it->second;
        g_hairRecolours = 0;
        base->headRelatedData->hairColor = it->second.form;
        if (it->second.form->color != it->second.color) {
            it->second.form->color = it->second.color;
        }
        logger::info("RealMenu: player's hair colour of {} put on at the race / sex change ({:02X}{:02X}{:02X})", a_look, it->second.color.red,
            it->second.color.green, it->second.color.blue);
    }

    // The real player's tint list (+0xB18).
    RE::BSTArray<TintEntry*>* PlayerTints()
    {
        return reinterpret_cast<RE::BSTArray<TintEntry*>*>(reinterpret_cast<std::byte*>(RE::PlayerCharacter::GetSingleton()) + TintListOffset());
    }

    // Texture path of a tint layer ("" for none).
    std::string TintTexture(const TintEntry* a_tint)
    {
        return a_tint && a_tint->texture && a_tint->texture->textureName.c_str() ? a_tint->texture->textureName.c_str() : "";
    }

    // Every layer of the player's tint list as it is now.
    std::vector<KeptTint> KeepPlayerTints()
    {
        std::vector<KeptTint> out;
        for (auto tint : *PlayerTints()) {
            KeptTint kept;
            if (tint) {
                kept = { true, tint->red, tint->green, tint->blue, tint->pad0B, tint->alpha, TintTexture(tint) };
            }
            out.push_back(std::move(kept));
        }
        return out;
    }

    // Kept layers written back into the player's tint list (caller checks the length); a_skin = her Skin Tone layer.
    // Returns the number of values put back; a_log logs each changed layer.
    int PutBackPlayerTints(const std::vector<KeptTint>& a_kept, TintEntry*& a_skin, bool a_log)
    {
        auto list = PlayerTints();
        int  changed = 0;
        for (std::uint32_t i = 0; i < list->size() && i < a_kept.size(); ++i) {
            auto        tint = (*list)[i];
            const auto& k = a_kept[i];
            if (!tint || !k.valid) {
                continue;
            }
            if (tint->red != k.red || tint->green != k.green || tint->blue != k.blue || tint->pad0B != k.pad || tint->alpha != k.alpha) {
                if (a_log) {
                    logger::info("RealMenu:   player layer {} (type {}): {:02X}{:02X}{:02X} a {:.2f} -> back to {:02X}{:02X}{:02X} a {:.2f}", i,
                        tint->type, tint->red, tint->green, tint->blue, tint->alpha, k.red, k.green, k.blue, k.alpha);
                }
                tint->red = k.red;
                tint->green = k.green;
                tint->blue = k.blue;
                tint->pad0B = k.pad;
                tint->alpha = k.alpha;
                ++changed;
            }
            if (!k.texture.empty() && tint->texture && TintTexture(tint) != k.texture) {
                if (a_log) {
                    logger::info("RealMenu:   player layer {} texture {} -> back to {}", i, TintTexture(tint), k.texture);
                }
                tint->texture->textureName = k.texture;  // as SKSE's Game.SetNthTintMaskTexturePath does
                ++changed;
            }
            if (!a_skin && tint->type == 6) {
                a_skin = tint;
            }
        }
        return changed;
    }

    std::vector<KeptTint> g_sessionPlayerTints;  // NPC session: the player's tint layers at open (0.4.58)
    RE::Color             g_sessionPlayerBody{};  // NPC session: the player's body colour (bodyTintColor) at open
    std::optional<KeptHair> g_sessionPlayerHair;  // NPC session: the player's hair colour at open

    // The player's hair colour as at open: its form and that form's colour. A colour from RaceMenu's picker is always the same form, so
    // the session's Hair Color or RaceMenu Enhancer 4's preset panel can change it and leave the form. True: it was changed.
    bool SessionPlayerHairBack()
    {
        const auto kept = std::exchange(g_sessionPlayerHair, std::nullopt);
        const auto player = RE::PlayerCharacter::GetSingleton();
        const auto base = player->GetActorBase();
        if (!kept || !base || !base->headRelatedData) {
            return false;
        }
        auto&      hair = base->headRelatedData->hairColor;
        const bool sameColour = !kept->form || (kept->form->color.red == kept->color.red && kept->form->color.green == kept->color.green &&
                                                   kept->form->color.blue == kept->color.blue);
        if (hair == kept->form && sameColour) {
            return false;
        }
        logger::info("RealMenu: the player's hair colour was changed in the session ({:08X} -> {:08X}{}) - put back", kept->form ? kept->form->GetFormID() : 0,
            hair ? hair->GetFormID() : 0, sameColour ? "" : ", another colour");
        hair = kept->form;
        if (hair) {
            hair->color = kept->color;
        }
        player->UpdateHairColor();
        return true;
    }

    // NPC session open (0.4.58): the player's tint layers and body colour kept - nothing in an NPC session may change
    // them (user: after a preset load on the NPC the player's colours stayed wrong after Done).
    void SessionPlayerTintsKeep()
    {
        g_sessionPlayerTints = KeepPlayerTints();
        if (auto pb = RE::PlayerCharacter::GetSingleton()->GetActorBase()) {
            g_sessionPlayerBody = pb->bodyTintColor;
            g_sessionPlayerHair.reset();
            if (pb->headRelatedData) {
                const auto form = pb->headRelatedData->hairColor;
                g_sessionPlayerHair = KeptHair{ form, form ? form->color : RE::Color{} };
            }
        }
    }

    // NPC session end, redirects undone (0.4.58): what changed in the player's layers / body colour is put back and
    // logged, then RaceMenu.psc saves its copy again (its LoadTints on her next 3D load would bring the bad one back).
    void SessionPlayerTintsBack()
    {
        const bool hairChanged = SessionPlayerHairBack();
        const auto kept = std::exchange(g_sessionPlayerTints, {});
        auto       player = RE::PlayerCharacter::GetSingleton();
        auto       pb = player->GetActorBase();
        if (kept.empty() || !pb) {
            return;
        }
        if (PlayerTints()->size() != kept.size()) {
            logger::warn("RealMenu: the player's tint list changed length in the session ({} -> {}) - not put back", kept.size(),
                PlayerTints()->size());
            return;
        }
        TintEntry* skin = nullptr;
        const int  changed = PutBackPlayerTints(kept, skin, true);
        const auto body = pb->bodyTintColor;
        const bool bodyChanged = body.red != g_sessionPlayerBody.red || body.green != g_sessionPlayerBody.green ||
                                 body.blue != g_sessionPlayerBody.blue;
        if (bodyChanged) {
            logger::info("RealMenu:   player body colour {},{},{} -> back to {},{},{}", body.red, body.green, body.blue,
                g_sessionPlayerBody.red, g_sessionPlayerBody.green, g_sessionPlayerBody.blue);
            pb->bodyTintColor = g_sessionPlayerBody;
        }
        g_sessionEndedAt = changed || bodyChanged || hairChanged ? 0 : util::NowMs();
        if (!changed && !bodyChanged && !hairChanged) {
            logger::info("RealMenu: the player's tints / body / hair colour were not changed in the session");
            return;
        }
        if (changed || bodyChanged) {
            logger::info("RealMenu: the player's tints changed in the session - {} value(s) put back{}", changed, bodyChanged ? ", body colour too" : "");
        }
        SKSE::ModCallbackEvent save{ "RSM_RequestTintSave", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&save);
    }

    // Player's own RaceMenu, before LoadSliders resets her tints to race defaults: every layer kept.
    void PlayerTintsBeforeOpen()
    {
        g_keptPlayerTints = KeepPlayerTints();
        g_keptPlayerHair.reset();
        if (auto base = RE::PlayerCharacter::GetSingleton()->GetActorBase(); base && base->headRelatedData) {
            auto form = base->headRelatedData->hairColor;
            g_keptPlayerHair = KeptHair{ form, form ? form->color : RE::Color{} };
        }
    }

    // After LoadSliders: the kept hair colour back (0.4.56) - before RSM_RequestTintSave (RaceMenu.psc SaveHair).
    void PlayerHairAfterOpen()
    {
        const auto kept = std::exchange(g_keptPlayerHair, std::nullopt);
        auto       player = RE::PlayerCharacter::GetSingleton();
        auto       base = player->GetActorBase();
        if (!kept || !base || !base->headRelatedData) {
            return;
        }
        auto& hair = base->headRelatedData->hairColor;
        if (hair == kept->form && (!hair || hair->color == kept->color)) {
            return;
        }
        logger::info("RealMenu: player's RaceMenu - hair colour reset by the game ({:08X} -> {:08X}) put back",
            kept->form ? kept->form->GetFormID() : 0, hair ? hair->GetFormID() : 0);
        hair = kept->form;
        if (hair) {
            hair->color = kept->color;
        }
        player->UpdateHairColor();
    }

    // After LoadSliders: the kept layers put back (same list length only - a race change keeps the reset), her
    // face tint rendered, her body colour from the Skin Tone layer, RaceMenu.psc told to save its copy.
    void PlayerTintsAfterOpen()
    {
        PlayerHairAfterOpen();
        auto       list = PlayerTints();
        const auto kept = std::exchange(g_keptPlayerTints, {});
        if (kept.empty()) {
            return;
        }
        if (list->size() != kept.size()) {
            logger::info("RealMenu: player's RaceMenu - tint list {} -> {} layers (race changed?) - not put back", kept.size(), list->size());
            return;  // no RSM_RequestTintSave either: RaceMenu's own copy stays
        }
        TintEntry* skin = nullptr;
        const int  changed = PutBackPlayerTints(kept, skin, false);
        if (changed) {
            REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
            updatePlayerTints();
            auto player = RE::PlayerCharacter::GetSingleton();
            if (auto base = player->GetActorBase(); base && skin) {
                RE::NiColorA result{};
                base->SetSkinFromTint(&result, reinterpret_cast<RE::TintMask*>(skin), true);
                player->UpdateSkinColor();
            }
        }
        // RaceMenu.psc is told to save its copy only when we put values back. With nothing put back the list
        // was already the race's defaults - also the case in the first seconds after a load, before RaceMenu.psc has
        // restored her colours: a save request then overwrote its good copy with the defaults for good (the player's
        // face pale after every later load of that save - user, log 2026-11-15 17:10: 2 of 108 layers visible).
        if (!changed) {
            logger::info("RealMenu: player's RaceMenu - no tint value was reset ({} layers); RaceMenu's copy left alone", kept.size());
            return;
        }
        SKSE::ModCallbackEvent save{ "RSM_RequestTintSave", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&save);
        logger::info("RealMenu: player's RaceMenu - {} tint value(s) reset by the game put back ({} layers), RaceMenu's copy saved",
            changed, kept.size());
    }

    // Tint texture path as a compare key: lower case, backslashes, no leading "textures\".
    std::string TintKey(const char* a_path)
    {
        std::string key = Lower(a_path ? a_path : "");
        std::ranges::replace(key, '/', '\\');
        if (key.starts_with("textures\\")) {
            key.erase(0, 9);
        }
        return key;
    }

    // Entry colour as skee's preset stores it: alpha (0..255) << 24 | r << 16 | g << 8 | b.
    std::uint32_t TintColor(const TintEntry* a_tint)
    {
        const auto a = static_cast<std::uint32_t>(std::clamp(a_tint->alpha, 0.0f, 1.0f) * 255.0f);
        return a << 24 | std::uint32_t(a_tint->red) << 16 | std::uint32_t(a_tint->green) << 8 | a_tint->blue;
    }

    // All colours of the shadow tint list, in order.
    std::vector<std::uint32_t> ShadowColors()
    {
        std::vector<std::uint32_t> out;
        if (auto list = ShadowTints()) {
            for (auto tint : *list) {
                out.push_back(tint ? TintColor(tint) : 0);
            }
        }
        return out;
    }

    // The session's tint list for the skin log (0.4.85): type, ARGB, texture per layer.
    std::vector<SkinTrace::Tint> SessionTintInfo()
    {
        std::vector<SkinTrace::Tint> out;
        if (auto list = ShadowTints()) {
            for (auto tint : *list) {
                if (tint) {
                    out.push_back({ tint->type, TintColor(tint), tint->texture ? tint->texture->textureName.c_str() : "" });
                }
            }
        }
        return out;
    }

    // Any thread: her skin line 1 s after the last edit of a burst (0.4.85), while the session runs.
    void SkinLogSoon(std::string a_moment)
    {
        SkinTrace::Soon([a_moment]() {
            if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                const auto tints = SessionTintInfo();
                SkinTrace::Log(npc.get(), a_moment, &tints);
            }
        });
    }

    // 0.4.225 (user video 2026-11-28 14-15-47 + Skin log 14:17:33: after a Face Part change to a High Poly head the
    // lip paint stayed on the OLD head's vertex block - skee re-installs face paint only on a head-state update, the
    // menu's head part swap gives her face a new block without one). Main thread: any `Face [OvlN]` whose vertex block
    // is not her face's -> skee's own face paint install (uninstall + install from her current face) runs on her.
    void FacePaintFollow()
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto root = npc ? npc->Get3D(false) : nullptr;
        auto faceObj = npc ? npc->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace) : nullptr;
        auto faceGeo = faceObj ? faceObj->AsGeometry() : nullptr;
        auto faceDyn = faceGeo ? faceGeo->AsDynamicTriShape() : nullptr;
        const void* faceData = faceDyn ? faceDyn->GetDynamicTrishapeRuntimeData().dynamicData : nullptr;
        if (!root || !faceData) {
            return;
        }
        int stale = 0;
        for (int i = 0; i < 8; ++i) {
            auto obj = root->GetObjectByName(RE::BSFixedString(std::format("Face [Ovl{}]", i)));
            auto geo = obj ? obj->AsGeometry() : nullptr;
            auto dyn = geo ? geo->AsDynamicTriShape() : nullptr;
            const void* data = dyn ? dyn->GetDynamicTrishapeRuntimeData().dynamicData : nullptr;
            if (data && data != faceData) {
                ++stale;
            }
        }
        if (stale == 0) {
            return;
        }
        const auto skee = Skee::Base();
        if (!Skee::CodeIs(Skee::Get().installFaceOverlay, Skee::Get().installFaceOverlayBytes)) {
            static bool warned = false;
            if (!std::exchange(warned, true)) {
                logger::warn("RealMenu: skee64 face paint install not found (not RaceMenu 0.4.20 / 0.4.16?) - face paint stays on its old head until Done");
            }
            return;
        }
        REL::Relocation<void (*)(RE::TESObjectREFR*, bool)> install{ skee + Skee::Get().installFaceOverlay };
        install(npc.get(), true);
        logger::info("RealMenu: {} face paint shape(s) were on its old head mesh - skee put its face paint on its current face",
            stale);
    }

    // Any thread: FacePaintFollow 0.5 s after the LAST call (a head part change burst = one check).
    void FacePaintFollowSoon()
    {
        static std::atomic<std::uint32_t> ticket{ 0 };
        const auto                        mine = ++ticket;
        std::thread([mine]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            if (ticket.load() == mine) {
                SKSE::GetTaskInterface()->AddTask(FacePaintFollow);
                SKSE::GetTaskInterface()->AddTask([]() {  // head part texture sets too
                    if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                        PartTexturesFollow(npc.get());
                    }
                });
            }
        }).detach();
    }

    void NoteHairCall(std::string_view a_method)
    {
        if (a_method == "ChangeHairColorPreset" || a_method == "ChangeRace" || a_method == "ChangeSex") {
            g_heldHair.reset();
        }
        if (a_method.starts_with("Change")) {
            MenuTouched();
        }
        if (a_method == "ChangeHairColorPreset") {
            HairPicked();
        } else if (a_method == "ChangeRace" || a_method == "ChangeSex") {
            HairNotPicked();
        }
    }

    void FaceFollowsRace(RE::Actor* a_npc, std::string_view a_why)
    {
        auto base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        auto race = a_npc ? a_npc->GetRace() : nullptr;
        if (!base || !race || !base->faceData) {
            return;
        }
        OwnFaceData(base);
        auto       related = race->faceRelatedData[base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale];
        auto       presets = related ? related->presetNPCs : nullptr;
        auto       first = presets && !presets->empty() ? presets->front() : nullptr;
        const bool faceless = PluginLooks::PresetWithoutFace(first);  // UBE: the race before's values were taken from it
        const bool borrowed = BorrowsFace(FaceOfRace(race, base->IsFemale()));  // made for another head: the race's own one is right as it is
        const auto from = first && first != base && !faceless && !borrowed ? first->faceData : nullptr;
        if (from) {
            *base->faceData = *from;
        } else {  // a race without presets (ErinRace) or with a preset that has no face (UBE): what the player gets there - sliders 0, first shapes, no brow shape
            std::fill(std::begin(base->faceData->morphs), std::end(base->faceData->morphs), 0.0f);
            std::fill(std::begin(base->faceData->parts), std::end(base->faceData->parts), 0);
            base->faceData->parts[RE::TESNPC::FaceData::Parts::kUnknown] = static_cast<std::uint32_t>(-1);
        }
        for (auto& value : base->faceData->morphs) {
            if (!(std::fabs(value) <= 10.0f)) {
                value = 0.0f;  // FLT_MAX = not set
            }
        }
        SyncMappedFace(base);  // skee puts its copy back at every head build
        logger::info("RealMenu: its face sliders set to {}'s start face ({}, {})", race->GetFormEditorID(),
            from ? "the race's first preset" : faceless ? "its preset has no face: all 0" : borrowed ? "its own head: all 0" : "no race preset: all 0", a_why);
    }

    std::optional<std::uint32_t> RaceHairColor(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto race = a_npc ? a_npc->GetRace() : nullptr;
        auto related = base && race ? race->faceRelatedData[base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale] : nullptr;
        if (!related) {
            return std::nullopt;
        }
        auto        color = related->defaultHairColor;
        auto        first = related->presetNPCs && !related->presetNPCs->empty() ? related->presetNPCs->front() : nullptr;
        const auto* look = !color && first && first != base ? first->headRelatedData : nullptr;
        if (look) {
            color = look->hairColor;
        }
        if (!color && related->availableHairColors && !related->availableHairColors->empty()) {
            color = related->availableHairColors->front();
        }
        if (!color) {
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(color->color.red) << 16 | static_cast<std::uint32_t>(color->color.green) << 8 | color->color.blue;
    }

    // The colours of a look file's tintInfo put on a_list's layers (matched by index + texture).
    // False if the file has none or is an NPC's original look. a_skin = the Skin Tone layer.
    bool ColoursFromLook(const std::string& a_look, RE::BSTArray<TintEntry*>* a_list, TintEntry*& a_skin, int& a_put)
    {
        a_put = 0;
        a_skin = nullptr;
        try {
            std::ifstream in(PresetJslot(a_look));
            const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
            if (!a_list || !root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array() ||
                root.value("srmnpcOriginal", false)) {
                return false;
            }
            for (const auto& tint : root["tintInfo"]) {
                if (!tint.is_object() || !tint.contains("color") || !tint["color"].is_number_unsigned() || !tint.contains("index") ||
                    !tint["index"].is_number_unsigned() || !tint.contains("texture") || !tint["texture"].is_string()) {
                    continue;
                }
                const auto i = tint["index"].get<std::uint32_t>();
                auto       entry = i < a_list->size() ? (*a_list)[i] : nullptr;
                if (!entry || TintKey(TintTexture(entry).c_str()) != TintKey(tint["texture"].get<std::string>().c_str())) {
                    continue;  // a picked makeup texture: comes with the look's own load
                }
                const auto c = tint["color"].get<std::uint32_t>();
                entry->red = static_cast<std::uint8_t>(c >> 16);
                entry->green = static_cast<std::uint8_t>(c >> 8);
                entry->blue = static_cast<std::uint8_t>(c);
                entry->alpha = static_cast<float>(c >> 24) / 255.0f;
                ++a_put;
            }
        } catch (const std::exception& e) {
            logger::warn("RealMenu: colours of {} not read ({})", a_look, e.what());
            return false;
        }
        for (auto tint : *a_list) {
            if (tint && tint->type == 6) {
                a_skin = tint;
                break;
            }
        }
        return a_put > 0;
    }

    // The Makeup textures picked for that look go on with its colours: a colour alone showed the layer's original texture (a dark war
    // paint around the eyes) until the look was loaded. Only War Paint layers - the load finds those again by their index.
    void PickedTexturesFromLook(const std::string& a_look)
    {
        const auto list = ShadowTints();
        try {
            std::ifstream in(PresetJslot(a_look));
            const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
            if (!list || !root.is_object() || !root.contains("tintInfo") || !root["tintInfo"].is_array()) {
                return;
            }
            int put = 0;
            for (const auto& tint : root["tintInfo"]) {
                if (!tint.is_object() || !tint.contains("srmnpcTexture") || !tint["srmnpcTexture"].is_string() || !tint.contains("texture") ||
                    !tint["texture"].is_string() || !tint.contains("index") || !tint["index"].is_number_unsigned()) {
                    continue;
                }
                const auto i = tint["index"].get<std::uint32_t>();
                const auto original = tint["texture"].get<std::string>();
                auto       entry = i < list->size() ? (*list)[i] : nullptr;
                if (entry && entry->type == 7 && TintKey(TintTexture(entry).c_str()) == TintKey(original.c_str())) {
                    SetTintTexture(entry, tint["srmnpcTexture"].get<std::string>(), original);
                    ++put;
                }
            }
            if (put) {
                logger::info("RealMenu: {} picked Makeup texture(s) of {} put on with its colours", put, a_look);
            }
        } catch (const std::exception& e) {
            logger::warn("RealMenu: Makeup textures of {} not read ({})", a_look, e.what());
        }
    }

    // The player's slider reload right after a race / sex change: the game reset the colours to the new race's in it.
    // The right ones go on before the menu builds the new head and body (ColoursForNewRace).
    void PlayerColoursAfterRaceReload()
    {
        if (!g_reloadColours) {
            return;
        }
        const auto passed = std::chrono::steady_clock::now() - g_reloadColours->changed;
        if (passed > (g_reloadColours->used ? std::chrono::milliseconds(900) : std::chrono::milliseconds(2500))) {
            g_reloadColours.reset();
            return;
        }
        g_reloadColours->used = true;
        const auto want = g_reloadColours;
        if (want->look.empty()) {
            TintsToRaceDefaults("at the race / sex change", true);
            return;
        }
        PutLookHair(want->look);
        TintEntry* skin = nullptr;
        int        put = 0;
        if (!ColoursFromLook(want->look, PlayerTints(), skin, put)) {
            return;  // its look's load puts them on
        }
        REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
        updatePlayerTints();
        auto base = RE::PlayerCharacter::GetSingleton()->GetActorBase();
        if (base && skin) {
            RE::NiColorA result{};
            base->SetSkinFromTint(&result, reinterpret_cast<RE::TintMask*>(skin), true);  // the new body is built with it
        }
        SKSE::ModCallbackEvent save{ "RSM_RequestTintSave", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&save);
        logger::info("RealMenu: player's colours of {} put on at the race / sex change ({} of {} layers)", want->look, put, PlayerTints()->size());
    }

    void ColoursForNewRace(const std::string& a_look)
    {
        if (!g_active.load()) {
            g_reloadColours = ReloadColours{ a_look, std::chrono::steady_clock::now() };
            g_heldHair.reset();  // the race before's
            return;
        }
        auto npc = g_opened.load() ? SessionNpc() : RE::NiPointer<RE::Actor>();
        if (!npc) {
            return;
        }
        if (a_look.empty()) {
            // back on its plugin race + sex its record's colours are right already (TintsFollowRace)
            if (!OwnLookHere(npc.get())) {
                TintsToRaceDefaults("at the race / sex change");
            }
            return;
        }
        TintEntry* skin = nullptr;
        int        put = 0;
        if (!ColoursFromLook(a_look, ShadowTints(), skin, put)) {
            return;  // its original look: the record's colours are on the list already
        }
        PickedTexturesFromLook(a_look);
        g_tintListDirty = true;  // rendered again on the next check (WatchLiveTint runs since the list was built)
        SKSE::GetTaskInterface()->AddTask([]() {
            if (auto actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                ApplyBodyTint(actor.get());
            }
        });
        logger::info("RealMenu: its colours of {} put on at the race / sex change ({} of {} layers)", a_look, put, ShadowTints()->size());
    }

    void TintsToRaceDefaults(std::string_view a_why, bool a_bodyBuiltNext)
    {
        if (g_active.load() && g_opened.load()) {
            RebuildShadowTints(a_why, true, true);  // her record's colours left out (race defaults)
            return;
        }
        if (g_active.load()) {
            return;
        }
        // 0.4.190 (user 2026-11-26, live 11:54: player UBE male first visit / Default Race/Sex Reset kept 12 visible
        // layers - the female's makeup, lips, skin colour): the clean load has no tintInfo and skee writes only the
        // preset's tints, so nothing reset the player's list. Now the game's own reset (749E90, as LoadSliders does
        // it: masks freed, race defaults built from the actor's race) runs, her face is re-rendered, her skin colour
        // follows the new Skin Tone and RaceMenu.psc saves its copy (its LoadTints would bring the old one back).
        auto player = RE::PlayerCharacter::GetSingleton();
        auto base = player ? player->GetActorBase() : nullptr;
        if (!base || !player->GetRace()) {
            return;
        }
        const auto before = PlayerTints()->size();
        int        visibleBefore = 0;
        for (auto tint : *PlayerTints()) {
            visibleBefore += tint && tint->alpha > 0.0f ? 1 : 0;
        }
        REL::Relocation<void (*)(RE::PlayerCharacter*)> reset{ Addr::Game(0x749E90) };
        reset(player);
        TintEntry* skin = nullptr;
        int        visible = 0;
        for (auto tint : *PlayerTints()) {
            if (tint && !skin && tint->type == 6) {
                skin = tint;
            }
            visible += tint && tint->alpha > 0.0f ? 1 : 0;
        }
        REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
        updatePlayerTints();
        if (skin) {
            RE::NiColorA result{};
            base->SetSkinFromTint(&result, reinterpret_cast<RE::TintMask*>(skin), true);
            if (!a_bodyBuiltNext) {
                player->UpdateSkinColor();
            }
        }
        SKSE::ModCallbackEvent save{ "RSM_RequestTintSave", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&save);
        logger::info("RealMenu: player's colours / makeup back to {}'s defaults ({}): {} layers, {} visible -> {} layers, {} visible; RaceMenu's copy saved",
            player->GetRace()->GetFormEditorID(), a_why, before, visibleBefore, PlayerTints()->size(), visible);
    }

    void TintsFromRecord(std::string_view a_why)
    {
        if (g_active.load() && g_opened.load()) {
            RebuildShadowTints(a_why, true, false, true);  // forced: picked Makeup textures off, record colours on (0.5.87: + template body colour)
        }
    }

    void TintsFollowRace(std::string_view a_why)
    {
        if (g_active.load() && g_opened.load()) {
            if (auto npc = SessionNpc()) {
                g_oldBody = { npc->Get3D(false), std::chrono::steady_clock::now() + std::chrono::milliseconds(1200) };
            }
            RebuildShadowTints(a_why);
            FaceSetFollowsRace("race change");
        }
    }

    void GuardPlayerReloads(int a_ms)
    {
        g_playerReloadGuardUntil = a_ms > 0 ? (std::chrono::steady_clock::now() + std::chrono::milliseconds(a_ms)).time_since_epoch().count() : 0;
    }

    bool FillMakeupList(RE::GFxMovie* a_movie, const RE::GFxValue* a_args, std::uint32_t a_count)
    {
        auto list = g_active && g_opened ? ShadowTints() : nullptr;
        if (!list || !a_movie || !a_args || a_count < 1 || !a_args[0].IsString()) {
            return false;
        }
        auto       npc = SessionNpc();
        auto       base = npc ? npc->GetActorBase() : nullptr;
        auto       hair = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
        // No hair colour form ->
        // the colour her hair shows (the box was 0 = black); no hair mesh with a hair tint either -> black as before.
        // a colour form whose colour is not what the
        // hair shows (SkyPatcher copyVisualStyle puts the template's form back on each load; the hair shows its look's
        // colour from skee) -> the shown colour, and once per session the session hair colour is set to it (else Done
        // would save the form's colour)
        // 0.5.28 (user video 2026-12-09 20-16-35: 0.5.27 never fired - the list is built right after the menu's head rebuild,
        // when the hair still shows the FORM's colour; skee recolours it from the look a moment later, and Done then saved the
        // form's 101212 = black hair): with its own look on, that look file's actor.hairColor is the colour its hair shows
        // (skee puts it on every head build); the meshes are read only without one
        std::optional<std::uint32_t> shown;
        if (!g_ownPreset.empty() && g_lfPreset == g_ownPreset) {
            try {
                std::ifstream in(PresetJslot(g_ownPreset));
                const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
                if (root.is_object() && root.contains("actor") && root["actor"].is_object() && root["actor"].contains("hairColor") &&
                    root["actor"]["hairColor"].is_number_unsigned()) {
                    shown = root["actor"]["hairColor"].get<std::uint32_t>() & 0xFFFFFF;
                }
            } catch (const std::exception&) {
            }
        }
        if (!shown) {
            shown = ShownHairColor(npc.get());
        }
        const std::uint32_t formRgb = hair ? std::uint32_t(hair->color.red) << 16 | std::uint32_t(hair->color.green) << 8 | hair->color.blue : 0u;
        auto       channelsDiffer = [](std::uint32_t a, std::uint32_t b) {
            for (int sh : { 16, 8, 0 }) {
                if (std::abs(static_cast<int>((a >> sh) & 0xFF) - static_cast<int>((b >> sh) & 0xFF)) > 3) {
                    return true;
                }
            }
            return false;
        };
        // Only before the session's first
        // edit - after a preset load / Hair Color pick the form IS the wanted colour; the look file is still the old look's
        const bool formWrong = hair && shown && !g_sessionEdited.load() && channelsDiffer(formRgb, *shown);
        const auto hairColor = 0xFF000000u | (hair && !formWrong ? formRgb : shown.value_or(formRgb));
        if (formWrong) {
            static std::uint32_t fixedSession = 0;
            if (std::exchange(fixedSession, g_session.load()) != g_session.load()) {
                logger::info("RealMenu: {} - hair colour form {:08X} is {:06X} but its hair shows {:06X} - the Hair Color box and its session "
                             "hair colour use the shown colour",
                    npc->GetDisplayFullName(), hair->GetFormID(), formRgb, *shown);
                SKSE::GetTaskInterface()->AddTask([rgb = *shown]() {
                    if (auto session = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                        if (auto record = session->GetActorBase(); record && record->headRelatedData) {
                            g_shownHairOn = ShownHairOn{ record, record->headRelatedData->hairColor, rgb };
                        }
                        SetSessionHairColor(session.get(), rgb);
                    }
                });
            }
        }
        std::vector<std::string> entries;
        entries.push_back(std::format("128;;{};;", static_cast<std::int32_t>(hairColor)));  // RaceMenu.psc: TINT_TYPE_HAIR first
        for (auto tint : *list) {
            if (tint) {
                entries.push_back(std::format("{};;{};;{}", tint->type, static_cast<std::int32_t>(TintColor(tint)),
                    tint->texture ? tint->texture->textureName.c_str() : ""));
            }
        }
        // UI.InvokeStringA: one string argument per array element (string[128]) - replaced in place.
        auto args = const_cast<RE::GFxValue*>(a_args);
        for (std::uint32_t i = 0; i < a_count; ++i) {
            RE::GFxValue value;
            // Unused slots as RaceMenu.psc sends them (0.4.76). An empty string here made the panel see a tint of type
            // NaN, and its SetSliderColors searched the whole slider list once for every such slot (~100 x) - the
            // 0.13 s freeze per colour slider step on an NPC.
            a_movie->CreateString(&value, i < entries.size() ? entries[i].c_str() : "0;;0;;");
            args[i] = value;
        }
        static bool logged = false;
        if (!logged) {
            logged = true;
            logger::info("RealMenu: Makeup list = its {} tints (was the player's; {} slots)", entries.size() - 1, a_count);
        }
        return true;
    }

    void SetSessionHairColor(RE::Actor* a_actor, std::uint32_t a_rgb)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        if (!a_actor || npc.get() != a_actor) {
            return;
        }
        ApplyHairColor(std::to_string(a_rgb));
        if (auto base = a_actor->GetActorBase()) {
            SetMappedHairColor(base, a_rgb);
        }
    }

    void SetSessionHairNone(RE::Actor* a_actor, std::uint32_t a_rgb)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!a_actor || npc.get() != a_actor || !base || !base->headRelatedData) {
            return;
        }
        base->headRelatedData->hairColor = nullptr;
        if (auto node = a_actor->GetFaceNode()) {
            const RE::NiColor color{ ((a_rgb >> 16) & 0xFF) / 255.0f, ((a_rgb >> 8) & 0xFF) / 255.0f, (a_rgb & 0xFF) / 255.0f };
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                    static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor = color;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }
    }
}
