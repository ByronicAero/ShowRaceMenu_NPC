// BodyColour - skin tone on the body: colour changes from the menu put on the NPC's body, hands and feet.

#include "Internal.h"

namespace RealMenu
{
    void ReapplyPaints(RE::Actor* a_npc);

    // Her body colour = the session's Skin Tone (0.4.51): RaceMenu's way (skee ApplyPreset: SetSkinFromTint from
    // the skin tone tint, then the skin recoloured). Her TESNPC's bodyTintColor was the default 128 grey.
    // Her Skin Tone tint entry (0.4.52): from the shadow list, remembered (the list can be gone at the session's end).
    RE::TintMask* SkinTone()
    {
        static_assert(sizeof(TintEntry) <= 0x18);
        if (auto list = ShadowTints()) {
            for (auto tint : *list) {
                if (tint && tint->type == 6) {  // TintMask::Type::kSkinTone
                    std::memcpy(g_skinTone.data(), tint, sizeof(TintEntry));
                    g_hasSkinTone = true;
                    break;
                }
            }
        }
        return g_hasSkinTone ? reinterpret_cast<RE::TintMask*>(g_skinTone.data()) : nullptr;
    }

    // Her paint colours (Body / Hands / Feet / Face [OvlN] node overrides, key 7) put back. The skin colour
    // update (skee's UpdateModelSkin hook) writes the skin colour into EVERY FaceGenRGBTint shape of her 3D - the
    // paint overlays too. For the player RaceMenu.psc repairs that after each colour pick (RSM_TintColorChange ->
    // RSM_ShadersInvalidated -> InvalidateShaders); in a session we take that event over, so we do the same calls.
    // One actor at a time; the others wait in line (several edited NPCs load together), each once.
    void ReapplyPaints(RE::Actor* a_npc)
    {
        using Clock = std::chrono::steady_clock;
        static std::mutex                   lock;  // guards the four below
        static std::vector<RE::ActorHandle> waiting;
        static bool                         busy = false;
        static std::uint32_t                run = 0;
        static Clock::time_point            since;
        if (!a_npc || a_npc->IsPlayerRef()) {
            return;
        }
        const auto    handle = a_npc->GetHandle();
        std::uint32_t mine = 0;
        {
            std::lock_guard guard(lock);
            // the answer of a script call is lost when a save is loaded meanwhile: not busy for ever
            if (busy && Clock::now() - since < std::chrono::seconds(5)) {
                if (std::ranges::find(waiting, handle) == waiting.end()) {
                    waiting.push_back(handle);
                }
                return;
            }
            std::erase(waiting, handle);
            busy = true;
            since = Clock::now();
            mine = ++run;
        }
        auto       chain = Papyrus::Chain::Make();
        for (const char* fn : { "ApplyOverrides", "ApplyNodeOverrides", "ApplySkinOverrides" }) {
            chain->Then([handle, fn](Papyrus::Done d) {
                auto actor = handle.get();
                return actor && Papyrus::CallStatic("NiOverride", fn, d, static_cast<RE::TESObjectREFR*>(actor.get()));
            });
        }
        chain->ThenDo([mine]() {
            std::vector<RE::ActorHandle> next;
            {
                std::lock_guard guard(lock);
                if (mine != run) {
                    return;  // a later one took over
                }
                busy = false;
                next.swap(waiting);
            }
            if (!next.empty()) {
                SKSE::GetTaskInterface()->AddTask([next]() {
                    for (const auto& one : next) {  // the first starts, the rest go back in line
                        if (auto actor = one.get()) {
                            ReapplyPaints(actor.get());
                        }
                    }
                });
            }
        });
        chain->Run();
        static bool logged = false;
        if (!logged) {
            logged = true;
            logger::info("RealMenu: paint colours put back after a skin colour update (NiOverride.ApplyNodeOverrides, logged once)");
        }
    }

    // Paints again 1 and 3 s after Done / her own look - her rebuild and the preset (skee, Lazy Followers)
    // recolour her skin after End.
    void ReapplyPaintsLater(RE::Actor* a_npc)
    {
        if (!a_npc) {
            return;
        }
        std::thread([handle = a_npc->GetHandle()]() {
            for (int s : { 1, 2 }) {
                std::this_thread::sleep_for(std::chrono::seconds(s));
                SKSE::GetTaskInterface()->AddTask([handle]() {
                    if (auto actor = handle.get(); actor && !g_active) {
                        ReapplyPaints(actor.get());
                    }
                });
            }
        }).detach();
    }

    OldBody           g_oldBody;                 // main / UI thread
    std::atomic<bool> g_newBodyWatched{ false };
    bool              g_hairOnNewBody = false;   // main thread: a hair colour waits for the new head too

    // a_npc still shows the body from before its race / sex change.
    bool OldBodyShown(RE::Actor* a_npc)
    {
        if (!g_oldBody.root || !a_npc) {
            return false;
        }
        const auto root = a_npc->Get3D(false);
        if ((root && root != g_oldBody.root) || std::chrono::steady_clock::now() > g_oldBody.until) {
            g_oldBody.root = nullptr;
            return false;
        }
        return true;
    }

    // The skin colour goes on as soon as the new body is there.
    void ColourNewBody()
    {
        if (g_newBodyWatched.exchange(true)) {
            return;
        }
        std::thread([]() {
            auto waiting = std::make_shared<std::atomic<bool>>(true);
            for (int i = 0; i < 100 && waiting->load(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
                SKSE::GetTaskInterface()->AddTask([waiting]() {
                    if (!waiting->load()) {
                        return;
                    }
                    auto actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                    if (actor && OldBodyShown(actor.get())) {
                        return;
                    }
                    waiting->store(false);
                    g_newBodyWatched = false;
                    const bool hair = std::exchange(g_hairOnNewBody, false);
                    if (actor) {
                        ApplyBodyTint(actor.get());
                        // the new head is built with the record's hair colour: again only if it shows another one (the update
                        // makes brows with a texture set of their own pale until that set is put back)
                        auto       base = actor->GetActorBase();
                        auto       form = hair && base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
                        const auto shown = form ? ShownHairColor(actor.get()) : std::nullopt;
                        const auto off = [&](int a_shift, std::uint8_t a_want) { return std::abs(static_cast<int>((*shown >> a_shift) & 0xFF) - a_want) > 3; };
                        if (shown && (off(16, form->color.red) || off(8, form->color.green) || off(0, form->color.blue))) {
                            logger::info("RealMenu: the new head's hair shows {:06X}, not its colour {:02X}{:02X}{:02X} - recoloured", *shown,
                                form->color.red, form->color.green, form->color.blue);
                            actor->UpdateHairColor();
                            PartTexturesFollow(actor.get());
                        }
                    }
                });
            }
            g_newBodyWatched = false;
        }).detach();
    }

    // The NPC's body gets the skin colour of the session's Skin Tone (or its colours file's neck skin).
    void ApplyBodyTint(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        auto tone = base ? SkinTone() : nullptr;
        if (!tone) {
            logger::info("RealMenu: no Skin Tone in its tint list - body colour left as it is");
            return;
        }
        RE::NiColorA result{};
        base->SetSkinFromTint(&result, tone, true);
        // a face shown from its colours file (BakedTint) - the
        // body takes the file's neck skin colour (times the Skin Tone change), so face and body match
        std::uint8_t fromFace[3]{};
        if (g_shadow && BakedTint::BodyColor(a_npc, reinterpret_cast<void* (*)(void*)>(Addr::Game(kTintListOf))(g_shadow + TintListOffset()),
                            g_shadowRace, g_shadowFemale, fromFace)) {
            base->bodyTintColor.red = fromFace[0];
            base->bodyTintColor.green = fromFace[1];
            base->bodyTintColor.blue = fromFace[2];
            g_bodyFromFace = static_cast<std::uint32_t>(fromFace[0]) << 16 | static_cast<std::uint32_t>(fromFace[1]) << 8 | fromFace[2];
            g_bodyFromFaceActor = a_npc->GetFormID();
            g_bodyFromFaceRace = a_npc->GetRace();
            g_bodyFromFaceFemale = base->IsFemale();
        } else if (g_bodyFromFaceActor == a_npc->GetFormID()) {
            g_bodyFromFaceActor = 0;  // no match now (another race / sex) - the Skin Tone's colour is its body colour
        }
        if (OldBodyShown(a_npc)) {
            ColourNewBody();  // the record has the colour already, so the new body is built with it
            return;
        }
        a_npc->UpdateSkinColor();
        ReapplyPaints(a_npc);  // the update above recoloured her paints too
        if (!g_bodyTintLogged) {  // once per session (0.4.57: colour picker drags call this many times a second)
            g_bodyTintLogged = true;
            const auto now = TintColor(reinterpret_cast<const TintEntry*>(tone));
            logger::info("RealMenu: its body colour = Skin Tone {:08X} (body tint {},{},{}{})", now, base->bodyTintColor.red,
                base->bodyTintColor.green, base->bodyTintColor.blue,
                g_bodyFromFaceActor == a_npc->GetFormID() ? " - from its colours file's neck skin, to match its face" : "");
        }
    }

    bool g_bodyDirty = false;          // main thread: a colour edit's body colour is made in the next task (ColoursSoon)
    bool g_bodyMatchedInMenu = false;  // LoadSkin gave the menu the face-matched colour: paints to put back after it

    // a_npc's body colour in this session is the face-matched one (ApplyBodyTint), on the race + sex it was made for.
    bool BodyIsFromFace(RE::Actor* a_npc)
    {
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        return base && g_bodyFromFaceActor == a_npc->GetFormID() && a_npc->GetRace() == g_bodyFromFaceRace && base->IsFemale() == g_bodyFromFaceFemale;
    }

    // 0.5.104 (user video 2026-12-16 01-17-54, Kitana: 0.5.103 body right after leaving, still dark INSIDE RaceMenu; log:
    // 'body tint 168,134,109' at the session start, QNAM 473327 again at 'menu opened'): RaceSexMenu's own open code
    // (its player reads point at the NPC) sets the body colour from the Skin Tone again. Main thread, after each 3D
    // rebuild in the menu: the face-matched body colour of this session (ApplyBodyTint) goes back on when it was replaced.
    // LoadSkin gives the menu the face-matched colour already; this is for any other place that sets it.
    void KeepBodyFromFace(RE::Actor* a_npc)
    {
        const bool paints = std::exchange(g_bodyMatchedInMenu, false);
        if (!BodyIsFromFace(a_npc)) {
            return;
        }
        auto       base = a_npc->GetActorBase();
        const auto r = static_cast<std::uint8_t>(g_bodyFromFace >> 16), g = static_cast<std::uint8_t>(g_bodyFromFace >> 8),
                   b = static_cast<std::uint8_t>(g_bodyFromFace);
        auto& now = base->bodyTintColor;
        if (now.red == r && now.green == g && now.blue == b) {
            if (paints) {
                ReapplyPaints(a_npc);  // the menu's skin paint coloured them too
            }
            return;
        }
        logger::info("RealMenu: {} - its body colour {:02X}{:02X}{:02X} was set again by the menu - its face-matched {:06X} put back",
            a_npc->GetDisplayFullName(), now.red, now.green, now.blue, g_bodyFromFace);
        now.red = r;
        now.green = g;
        now.blue = b;
        a_npc->UpdateSkinColor();
        ReapplyPaints(a_npc);
    }

    // Each frame of an NPC session's menu (UI thread): the face-matched body colour was replaced -> put back on the main
    // thread at once, not only after the next 3D rebuild.
    void WatchBodyFromFace()
    {
        static std::atomic<bool> queued{ false };
        auto                     npc = SessionNpc();
        if (!npc || !BodyIsFromFace(npc.get()) || g_bodyDirty) {
            return;  // g_bodyDirty: a Skin Tone edit, its new colour is made this frame
        }
        const auto& now = npc->GetActorBase()->bodyTintColor;
        const auto  rgb = static_cast<std::uint32_t>(now.red) << 16 | static_cast<std::uint32_t>(now.green) << 8 | now.blue;
        if (rgb == g_bodyFromFace || queued.exchange(true)) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([]() {
            queued = false;
            auto actor = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            if (actor && !g_bodyDirty) {
                KeepBodyFromFace(actor.get());
            }
        });
    }

    // Colour lag on an NPC (0.4.71, user video 11-46-47; the player has none): every colour slider / picker event
    // rendered her face tint (954AE0), repainted her body or re-coloured her hair at once - several times a frame
    // while dragging. Now the events only mark what changed; one task per frame does each job once. A session's
    // counts and render times are logged when it ends (LogColourStats).
    std::atomic<bool> g_coloursQueued{ false };
    bool              g_tintDirty = false;   // main thread
    bool              g_hairDirty = false;
    std::uint32_t     g_colourEvents = 0;    // this session: colour events / renders done / their time
    std::uint32_t     g_colourRenders = 0;
    double            g_colourMs = 0.0;
    double            g_colourMaxMs = 0.0;

    void ColoursSoon(bool a_tint, bool a_body, bool a_hair)
    {
        g_tintDirty = g_tintDirty || a_tint;
        g_bodyDirty = g_bodyDirty || a_body;
        g_hairDirty = g_hairDirty || a_hair;
        ++g_colourEvents;
        SkinLogSoon("1 s after a colour edit");
        if (g_coloursQueued.exchange(true)) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([]() {
            g_coloursQueued = false;
            const bool tint = std::exchange(g_tintDirty, false);
            const bool body = std::exchange(g_bodyDirty, false);
            const bool hair = std::exchange(g_hairDirty, false);
            auto       npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
            if (!npc) {
                return;
            }
            const auto start = std::chrono::steady_clock::now();
            if (tint) {
                REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
                updatePlayerTints();
            }
            if (body) {
                ApplyBodyTint(npc.get());  // puts her paint colours back too (0.4.117)
            } else if (tint) {
                ReapplyPaints(npc.get());  // like RaceMenu.psc after a player's colour pick
            }
            if (hair && OldBodyShown(npc.get())) {
                g_hairOnNewBody = true;  // a race / sex change: not on the old hair and brows, the new head is built with it
                ColourNewBody();
            } else if (hair) {
                npc->UpdateHairColor();
            }
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            ++g_colourRenders;
            g_colourMs += ms;
            g_colourMaxMs = std::max(g_colourMaxMs, ms);
        });
    }

    // Session end: how many colour events came in and what their renders cost (then reset).
    void LogColourStats()
    {
        if (g_colourEvents) {
            logger::info("RealMenu: colours - {} event(s), {} render(s), {:.1f} ms each on average, longest {:.1f} ms", g_colourEvents,
                g_colourRenders, g_colourRenders ? g_colourMs / g_colourRenders : 0.0, g_colourMaxMs);
        }
        g_colourEvents = g_colourRenders = 0;
        g_colourMs = g_colourMaxMs = 0.0;
        if (g_neckSteps) {
            logger::info("RealMenu: Weight - {} step(s), its neck morph + face refresh took {:.1f} ms each on average (refresh alone {:.1f}), longest {:.1f} ms",
                g_neckSteps, g_neckMs / g_neckSteps, g_neckRefreshMs / g_neckSteps, g_neckMaxMs);
        }
        g_neckSteps = 0;
        g_neckMs = g_neckMaxMs = g_neckRefreshMs = 0.0;
    }

    // The menu's LoadSliders / Skin Tone slider set the body colour with the player's skin tone mask (null in a
    // session -> default grey for an NPC): her Skin Tone is passed instead (0.4.52 / 0.4.54). The menu paints a_result on
    // the body right after: with a face-matched body colour it gets that one, else the body shows the plain Skin Tone (a
    // High Elf's yellow-green) until KeepBodyFromFace. A Skin Tone edit makes its new colour in ApplyBodyTint.
    struct LoadSkin
    {
        static void Thunk(RE::TESNPC* a_npc, RE::NiColorA* a_result, RE::TintMask* a_mask, bool a_fromTint, std::uint64_t a_arg5)
        {
            bool matched = false;
            if (g_active) {
                auto npc = SessionNpc();
                if (npc && npc->GetActorBase() == a_npc) {
                    matched = BodyIsFromFace(npc.get());  // also with a mask: the menu can find the session's Skin Tone itself
                    if (auto tone = a_mask ? nullptr : SkinTone()) {
                        a_mask = tone;
                        static bool logged = false;
                        if (!logged) {
                            logged = true;
                            logger::info("RealMenu: the menu's body colour load gets its Skin Tone (logged once)");
                        }
                    }
                }
            }
            Original(a_npc, a_result, a_mask, a_fromTint, a_arg5);
            if (matched) {
                auto& body = a_npc->bodyTintColor;
                body.red = static_cast<std::uint8_t>(g_bodyFromFace >> 16);
                body.green = static_cast<std::uint8_t>(g_bodyFromFace >> 8);
                body.blue = static_cast<std::uint8_t>(g_bodyFromFace);
                if (a_result) {
                    a_result->red = body.red / 255.0f;
                    a_result->green = body.green / 255.0f;
                    a_result->blue = body.blue / 255.0f;
                }
                g_bodyMatchedInMenu = true;
                static bool logged = false;
                if (!std::exchange(logged, true)) {
                    logger::info("RealMenu: the menu's body colour load gets the face-matched {:06X} (logged once)", g_bodyFromFace);
                }
            }
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // LoadSliders / the Skin Tone slider paint the body colour onto the player's 3D (not redirected): in a session
    // onto her (0.4.53 / 0.4.54).
    struct PaintSkin
    {
        static void Thunk(RE::Actor* a_actor, RE::NiColorA* a_color)
        {
            if (g_active && a_actor == RE::PlayerCharacter::GetSingleton()) {
                if (auto npc = SessionNpc()) {
                    if (OldBodyShown(npc.get())) {
                        ColourNewBody();
                        return;
                    }
                    Original(npc.get(), a_color);
                    return;
                }
            }
            Original(a_actor, a_color);
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // The menu's tint render after a colour slider / picker (0.4.51): marks the session's colours as edited.
    struct EditTint
    {
        static std::uint32_t Thunk()
        {
            if (g_active) {
                if (!g_tintEdited.exchange(true)) {
                    logger::info("RealMenu: a colour was edited - its face gets the live tint from now on");
                }
                ColoursSoon(true, true, false);  // one render per frame; Skin Tone may have changed (body)
                return 0;                        // the handlers ignore the result
            }
            return Original();
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // Hooks the tint render calls (bytes checked: plain calls to 954AE0).
    void HookTintRenders()
    {
        const auto check = [](std::uintptr_t a_off) {
            const auto   site = Addr::Game(a_off);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            const bool ok = Addr::Supported() && *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 &&
                            site + 5 + static_cast<std::intptr_t>(rel) == Addr::Game(kUpdatePlayerTints);
            if (!ok) {
                logger::warn("RealMenu: tint render call {:X} not as expected (another mod hooks it?) - not hooked", a_off);
            }
            return ok;
        };
        for (const auto off : kEditTintCalls) {
            if (check(off)) {
                EditTint::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(off), EditTint::Thunk);
            }
        }
        // Body colour / body paint calls of LoadSliders and the Skin Tone slider (0.4.52 - 0.4.54): plain calls to
        // SetSkinFromTint / 436000 (both sites of a kind call the same function: one Original each).
        const auto callsTo = [](std::uintptr_t a_off, std::uintptr_t a_target) {
            const auto   site = Addr::Game(a_off);
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
            const bool ok = Addr::Supported() && *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 &&
                            site + 5 + static_cast<std::intptr_t>(rel) == Addr::Game(a_target);
            if (!ok) {
                logger::warn("RealMenu: body colour call {:X} not as expected (another mod hooks it?) - not hooked", a_off);
            }
            return ok;
        };
        for (const auto off : kLoadSkinCalls) {
            if (callsTo(off, kSetSkinFromTint)) {
                LoadSkin::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(off), LoadSkin::Thunk);
            }
        }
        for (const auto off : kPaintSkinCalls) {
            if (callsTo(off, kPaintSkin)) {
                PaintSkin::Original = SKSE::GetTrampoline().write_call<5>(Addr::Game(off), PaintSkin::Thunk);
            }
        }
    }
}
