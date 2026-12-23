#pragma once

// BakedTint - 0.5.19 (user 2026-12-05: NPC replacers - "keep the baked colours"): an NPC whose face colours file (its
// FaceGen tint, e.g. from Northbourne NPCs, or its own look .dds) does not match its record's colour layers gets its
// colour edits drawn ON TOP of that file on the CPU, instead of the game redrawing every record layer (which showed
// paint the file never had). Main thread only.

namespace BakedTint
{
    // Session open (after its tint list is built): reads the colours file its face shows now and the colour masks,
    // draws the record layers the game's way on the CPU and compares; a clear difference turns the mode on.
    // a_list = the session tint list (BSTArray of tint mask entries), a_w x a_h = the face tint size.
    // a_saved = its look file's 'srmnpcBakedTint' (an earlier session's baseline: colours file + layers on its own
    // race / sex), null if none - then used instead of the compare.
    void Begin(RE::Actor* a_actor, void* a_list, std::uint32_t a_w, std::uint32_t a_h, const nlohmann::ordered_json& a_saved);

    // The mode is on for this session.
    bool Active();

    // Goes up with every Begin / End: another number = what was begun before is gone.
    std::uint32_t Ticket();

    // The size its colour edits are drawn at (its colours file's own size, game size .. 4096) - false when there is
    // no baseline for a_race / a_female (the game's render and size are used).
    bool DrawSizeFor(RE::TESRace* a_race, bool a_female, std::uint32_t& a_w, std::uint32_t& a_h);

    // A colour render of the session: the file + the layers changed since the open, uploaded into a_target's texture.
    // False (the game's own render is used): mode off, the list no longer matches (race / sex change), or the upload
    // failed (then the mode turns off for the session).
    // a_race / a_female = what the list was built for - on another race / sex the mode waits (the game's render),
    // back on the baseline's race / sex it is on again.
    bool Render(void* a_list, RE::NiSourceTexture* a_target, RE::TESRace* a_race, bool a_female);

    // A picked Makeup texture: its mask is read in the background and a_ready runs on the main thread when a render can
    // use it (only for the newest pick). False: nothing to wait for (mode off, or already in memory) - render at once.
    bool LoadSoon(RE::TESTexture* a_texture, std::function<void()> a_ready);

    // The body colour that matches its colours
    // file - the file's neck skin (bottom middle of the face tint, median) times the Skin Tone change since the open (the
    // face's new / old ratio). False (the Skin Tone stays the body colour): another actor, no baseline on a_race / a_female,
    // or the strip is clearly not skin. 0.5.103: a strip far from the Skin Tone still counts when it is the actor's record body
    // colour at the open (the author's QNAM, e.g. Kitana).
    bool BodyColor(RE::Actor* a_actor, void* a_list, RE::TESRace* a_race, bool a_female, std::uint8_t (&a_rgb)[3]);

    // The baseline for its look file ('srmnpcBakedTint'), null if none. Kept after End (Done writes it later).
    nlohmann::ordered_json Saved();

    // No baseline any more: the game's own render from now on (a preset without baked colours was loaded).
    void Drop();

    // Without a session, any thread: a look file's face colours as a whole .dds file. a_file = the colours file its edits belong on
    // ("" or not readable: the look's colour layers drawn the game's way). "" when it can't be made.
    std::string DrawLook(const nlohmann::ordered_json& a_look, const std::string& a_file);

    // Session end.
    void End();

    // a_texture's GPU image written as a DDS file at
    // a_path (the game's renderer locked). RaceMenu 0.5.0's own tint export saves nothing (it casts Get3D2 to BSFaceGenNiNode).
    // False + a_error when it can't.
    bool SaveTexture(RE::NiSourceTexture* a_texture, const std::filesystem::path& a_path, std::string& a_error);
}
