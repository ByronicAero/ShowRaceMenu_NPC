#pragma once

// LookPack - the files this mod makes for NPCs take less room: face colours (.dds) become BC7 (a quarter of the size, in video
// memory too; 2048 wide when that loses nothing visible), and they, the looks (.jslot) and the extracted meshes get Windows' own
// file compression (the stronger LZX for what is only read). In the background.

namespace LookPack
{
    // kDataLoaded: every file of this mod that is there now.
    void Start();

    // Any thread: an own look (file name without .jslot / .dds) was made or put back from a save.
    void Queue(const std::string& a_look);

    // Any thread: every own look again (a game load put files back).
    void QueueLooks();

    // Any thread: a one-off copy of a face colour file was made (LookFiles::Copies).
    void QueueCopies();

    // Any thread: files were put into the shared folder (ColourStore).
    void QueueStored();

    // Clean Everything: the shared folder's files that no save names are deleted, however new.
    void CleanNow();
}
