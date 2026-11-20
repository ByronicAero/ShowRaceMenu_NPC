#pragma once

// Probe - hooks on RaceMenu's movie and the game's menu calls: the few the real-menu session needs (Makeup list,
// name box skip, ChangeHeadPart / DoReset3D for RealMenu, Weight timing, slow-call log) plus an optional Scaleform
// trace (kTraceSwf, off) and menu / player dumps at RaceMenu open (kDumps, on) in Probe.cpp.

namespace Probe
{
    // Menu open/close sink, FxDelegate::Callback hook and movie vtable hooks. Call once at kDataLoaded.
    void Install();

    // Main thread. Logs an actor's head: head parts (type, model, extra parts), what is in its 3D face node and
    // the face tint texture name (0.2.9 probe: real RaceMenu on the player vs. our apply on the NPC).
    void DumpHead(RE::Actor* a_actor, std::string_view a_why);
}
