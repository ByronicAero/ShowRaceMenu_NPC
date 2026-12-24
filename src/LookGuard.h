#pragma once

// LookGuard - keeps a saved NPC look that crashes the game from crashing it at every load. While a saved look goes on by
// itself (3D load / game load), it is listed in a small file; the game closing without warning leaves the file behind.
// A look found there at two game starts in a row is held back (the NPC keeps its plugin look) until the user allows it
// again on the Logging page. One crash alone only notes it: crashes at load often have other causes.
// A look is its file name + the content of its .jslot: saves keep their own copies of look files, and a later Done can
// reuse a file name, so a held-back look never blocks a different look that has the same name in another save.

namespace LookGuard
{
    // kDataLoaded, before any saved look goes on: reads what the last game run left.
    void Startup();

    // Main thread, a save starts to load (before any look or race goes on) / a new game starts: a_safe = the Safe Mode key was held,
    // Safe Mode is on until the next one. SafeLoad: it is on that way now (any thread).
    void GameLoading(bool a_safe);
    bool SafeLoad();
    // Safe Mode is on, by the option or by its key (any thread).
    bool SafeMode();

    // May this saved look (a_look = its name, a_jslot = its file) go on by itself? False when it is held back or the
    // Logging option is off.
    bool MayPutOn(const std::string& a_look, const std::filesystem::path& a_jslot);

    // A saved look starts going on (main thread) / is on (a_ok) or gave up (any thread; a look never started is ignored).
    void Begin(const std::string& a_look, const std::filesystem::path& a_jslot);
    void Finished(const std::string& a_look, bool a_ok = true);

    // The same for what a replacer's preset gave the player (text in the save, RealMenu::PlayerLookFromSave); it is called
    // kPlayer in the lists and for Finished.
    inline constexpr const char* kPlayer = "Your character";
    bool                         PlayerMayPutOn(const std::string& a_data);
    void                         PlayerBegin(const std::string& a_data);

    // Logging page: the held-back looks, and allowing them all again.
    std::vector<std::string> HeldBack();
    // The look in this file is held back (known by its content, whatever its name). Quick when none is.
    bool                     IsHeldBack(const std::filesystem::path& a_jslot);
    void                     AllowAll();
}
