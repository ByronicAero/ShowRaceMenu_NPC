#pragma once

// SkinTrace - skin data log (0.4.85, user: "a log system to track the skin data of the NPC"). Read-only: one
// `Skin:` line per moment with her face tint, tint lists, body colour and face paint (skee overlay) state.

namespace SkinTrace
{
    // One layer of the session's tint list (what the menu edits): game tint type, colour as ARGB, texture path.
    struct Tint
    {
        std::uint32_t type = 0;
        std::uint32_t argb = 0;
        std::string   texture;
    };

    // Log on / off (kOn in SkinTrace.cpp).
    bool On();

    // Main thread: one `Skin:` line for a_actor. a_tints = the session's tint list (nullptr = no session).
    // a_parts: also list her face node's meshes (name, dynamic / static).
    void Log(RE::Actor* a_actor, std::string_view a_moment, const std::vector<Tint>* a_tints, bool a_parts = false);

    // Main thread (0.4.254, Docs/oskin-structure.md 7.1): `Skin3D:` lines - every skin-shaded mesh of a_actor's 3D (head /
    // body, FaceGen / SkinTint): texture set paths, loaded textures, face tint / detail / subsurface or body colour, and
    // one compare line (head vs body folder, head tint, body colour). For the head-vs-body skin bugs.
    void Dump3D(RE::Actor* a_actor, std::string_view a_moment);

    // Any thread (0.4.254): Dump3D a_ms later on the main thread, if the actor still exists.
    void Dump3DLater(RE::ActorHandle a_actor, std::string a_moment, int a_ms);

    // Any thread: a_fire runs on the main thread a_delayMs after the LAST Soon call (a slider drag = one line).
    void Soon(std::function<void()> a_fire, int a_delayMs = 1000);

    // Main thread (0.4.86): one `Skin: PLAYER` line - the player's own tint list (layers, visible ones, layer 0 = Skin
    // Tone), body colour and face tint. For the "pale face after loading a save" bug (handoff 0c).
    // 0.5.61: a_with3D false = no face-tint part (right at a game load the player's old face material can point at a freed
    // texture - crash 2026-12-10 14:03:48 reading its name).
    void LogPlayer(std::string_view a_moment, bool a_with3D = true);

    // kPostLoadGame (0.4.86): the player's line 2, 10 and 20 s after a load (RaceMenu puts its colour copy back ~5 s in).
    void PlayerAfterLoad();

    // Main thread: a_actor was edited in a session - her line is logged again whenever her 3D loads (this game run).
    void Remember(RE::Actor* a_actor);

    // kDataLoaded: 3D load watch for the remembered NPCs; RaceMenu open / close watch for the player's line (0.4.86).
    void Install();
}
