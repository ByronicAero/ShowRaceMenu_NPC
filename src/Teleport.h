#pragma once

// Teleport - the Logging page's right-click Teleport to Me / Teleport to Actor (0.4.212; 0.4.213 Lazy Followers NG's
// summon: disable / move / enable, free spot, re-dress, retry).

namespace Teleport
{
    // Any thread: the actors a_refs are brought in front of the player, each on a free spot. A loaded one is disabled for
    // the move and enabled there (fresh body physics) and gets back the armor / weapons it wore.
    void ToPlayer(std::vector<RE::FormID> a_refs);

    // Any thread (0.4.214): the actors a_refs go back where they stood before their first Teleport to Me (same move as
    // above); one with no kept spot goes to her own editor location.
    void SendBack(std::vector<RE::FormID> a_refs);

    // 0.5.36 (user: 'combine Place at Me into Teleport to Me'): any thread - for each NPC record in a_bases a new actor is
    // placed next to the player (like the console's placeatme; a copy each time). The Find list is made again.
    void PlaceAtPlayer(std::vector<RE::FormID> a_bases);

    // Any thread: a spot is kept for a_ref (she was brought here with Teleport to Me this game run).
    bool HasSpot(RE::FormID a_ref);

    // Any thread: the player is moved next to the actor a_ref (a free spot in front of her).
    void PlayerTo(RE::FormID a_ref);

    // 0.4.263 / 0.4.272 (user: modify an NPC who is not near you): any thread - a_ref is brought in front of the player
    // (ToPlayer); once its 3D is loaded (checked 4x a second, 15 s at most) a_then runs on the main thread. Then it is sent
    // back: a_sendBackSeconds after a_then (> 0), or once RaceMenu opened on it has closed again (< 0), or not at all (0).
    void BringThen(RE::FormID a_ref, std::function<void(RE::Actor*)> a_then, int a_sendBackSeconds, std::string a_what);
}
