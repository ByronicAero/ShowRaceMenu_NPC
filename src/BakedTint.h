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
    // 0.5.26: a_saved = its look file's 'srmnpcBakedTint' (an earlier session's baseline: colours file + layers on its own
    // race / sex), null if none - then used instead of the compare.
    void Begin(RE::Actor* a_actor, void* a_list, std::uint32_t a_w, std::uint32_t a_h, const nlohmann::ordered_json& a_saved);

    // The mode is on for this session.
    bool Active();

    // A colour render of the session: the file + the layers changed since the open, uploaded into a_target's texture.
    // False (the game's own render is used): mode off, the list no longer matches (race / sex change), or the upload
    // failed (then the mode turns off for the session).
    // 0.5.26: a_race / a_female = what the list was built for - on another race / sex the mode waits (the game's render),
    // back on the baseline's race / sex it is on again.
    bool Render(void* a_list, RE::NiSourceTexture* a_target, RE::TESRace* a_race, bool a_female);

    // 0.5.26: the baseline for its look file ('srmnpcBakedTint'), null if none. Kept after End (Done writes it later).
    nlohmann::ordered_json Saved();

    // Session end.
    void End();
}
