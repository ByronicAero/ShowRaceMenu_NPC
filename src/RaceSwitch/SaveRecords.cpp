// SaveRecords - what this mod writes into SKSE's save file and reads back: looks per race + sex, preset files, the player's own look,
// face colours by name. Also what a new game or a load forgets.

#include "Internal.h"

namespace RaceSwitch
{
    namespace
    {
        // 0.4.130 co-save: one record per kept race + sex look (0.5.14: no longer written; older saves' records are
        // read for their actor + race only).
        constexpr std::uint32_t kSaveId = 'SRMN';
        constexpr std::uint32_t kLookRecord = 'RSLK';
        constexpr std::uint32_t kLookVersion = 3;  // newest version written (0.4.135); 1-3 are read

        // Windows' own compression (Cabinet.dll, Windows 8+; CommonLib builds for Windows 7 headers, so the
        // calls are looked up at run time). Null entries: not available - looks are written plain.
        struct Cabinet
        {
            using Create = BOOL(WINAPI*)(DWORD, void*, void**);
            using Run = BOOL(WINAPI*)(void*, const void*, SIZE_T, void*, SIZE_T, SIZE_T*);
            using Close = BOOL(WINAPI*)(void*);
            Create createCompressor = nullptr;
            Run    compress = nullptr;
            Close  closeCompressor = nullptr;
            Create createDecompressor = nullptr;
            Run    decompress = nullptr;
            Close  closeDecompressor = nullptr;
        };

        // The Cabinet.dll calls (looked up once).
        const Cabinet& CabinetCalls()
        {
            static const Cabinet calls = [] {
                Cabinet c;
                if (auto dll = LoadLibraryW(L"cabinet.dll")) {
                    c.createCompressor = reinterpret_cast<Cabinet::Create>(GetProcAddress(dll, "CreateCompressor"));
                    c.compress = reinterpret_cast<Cabinet::Run>(GetProcAddress(dll, "Compress"));
                    c.closeCompressor = reinterpret_cast<Cabinet::Close>(GetProcAddress(dll, "CloseCompressor"));
                    c.createDecompressor = reinterpret_cast<Cabinet::Create>(GetProcAddress(dll, "CreateDecompressor"));
                    c.decompress = reinterpret_cast<Cabinet::Run>(GetProcAddress(dll, "Decompress"));
                    c.closeDecompressor = reinterpret_cast<Cabinet::Close>(GetProcAddress(dll, "CloseDecompressor"));
                }
                return c;
            }();
            return calls;
        }
        constexpr DWORD kXpressHuff = 4;  // COMPRESS_ALGORITHM_XPRESS_HUFF

        // Largest unpacked file taken from a save; more = broken co-save record (no huge allocation). A look's text is ~100 KB.
        // A face colour .dds is as large as its texture: 4096 x 4096 uncompressed = 64 MB + header, 8192 with mipmaps ~341 MB.
        constexpr std::uint32_t kMaxLookText = 64u << 20;
        constexpr std::uint32_t kMaxLookDds = 512u << 20;

        // A look's text compressed (XPRESS Huffman) - JSON shrinks ~10x. Empty on failure (the caller writes it plain).
        std::string Pack(const std::string& a_text)
        {
            const auto& cab = CabinetCalls();
            void*       handle = nullptr;
            if (!cab.createCompressor || !cab.compress || !cab.closeCompressor || !cab.createCompressor(kXpressHuff, nullptr, &handle)) {
                return {};
            }
            SIZE_T need = 0;
            cab.compress(handle, a_text.data(), a_text.size(), nullptr, 0, &need);
            std::string out(need, '\0');
            const bool  ok = need && cab.compress(handle, a_text.data(), a_text.size(), out.data(), out.size(), &need);
            cab.closeCompressor(handle);
            if (!ok) {
                return {};
            }
            out.resize(need);
            return out;
        }

        // Packed text back (a_size = the original length).
        bool Unpack(const std::string& a_packed, std::uint32_t a_size, std::string& a_text)
        {
            const auto& cab = CabinetCalls();
            void*       handle = nullptr;
            if (!cab.createDecompressor || !cab.decompress || !cab.closeDecompressor || !cab.createDecompressor(kXpressHuff, nullptr, &handle)) {
                return false;
            }
            a_text.assign(a_size, '\0');
            SIZE_T     got = 0;
            const bool ok = cab.decompress(handle, a_packed.data(), a_packed.size(), a_text.data(), a_text.size(), &got) && got == a_size;
            cab.closeDecompressor(handle);
            return ok;
        }

        // Writes a value's bytes into the open record.
        template <class T>
        bool WriteValue(SKSE::SerializationInterface* a_intfc, const T& a_value)
        {
            return a_intfc->WriteRecordData(&a_value, sizeof(T));
        }

        // Writes a string (length, then bytes) into the open record.
        bool WriteText(SKSE::SerializationInterface* a_intfc, const std::string& a_text)
        {
            const auto size = static_cast<std::uint32_t>(a_text.size());
            return WriteValue(a_intfc, size) && (!size || a_intfc->WriteRecordData(a_text.data(), size));
        }

        // Reads a string written by WriteText. 0.4.146: a length past a_max (the record's size) = broken record (no
        // huge allocation from a damaged save).
        bool ReadText(SKSE::SerializationInterface* a_intfc, std::string& a_text, std::uint32_t a_max)
        {
            std::uint32_t size = 0;
            if (a_intfc->ReadRecordData(&size, sizeof(size)) != sizeof(size) || size > a_max) {
                return false;
            }
            a_text.resize(size);
            return !size || a_intfc->ReadRecordData(a_text.data(), size) == size;
        }

        // 0.4.171 (user: an older save showed Vicky with a look from later - her Lazy Followers preset files live outside
        // the save, one copy for every save): each preset file this plugin wrote over (the ones with a "<file>.srmnpc.bak"
        // original next to them: her .jslot, face colour .dds, Erin preset .ini) goes into the save, and on load comes back
        // before Lazy Followers applies it. A save that has the file list but not a file = made before that file was
        // edited: its original goes back (and the backup goes, like Reset Lazy Follower). Saves from before 0.4.171 (no
        // list) are left alone.
        constexpr std::uint32_t kFileListRecord = 'PFHD';  // the list is in this save (count of files)
        constexpr std::uint32_t kFileRecord = 'PFIL';      // one file: path, packed flag, size, bytes
        constexpr std::uint32_t kFileVersion = 1;

        // Backups are "SRMNPC_<file>.bak" (RealMenu::SideFile)
        std::atomic<bool>       g_oldSave{ false };  // the last load had no preset file list

        // Every edited preset file (path as "Data/..." with '/'): the files with a .srmnpc.bak, except the race note.
        std::vector<std::string> EditedPresetFiles()
        {
            return LookFiles::BackedUp();
        }
    }

    // A whole file as bytes (false: not readable).
    bool ReadFileBytes(const std::string& a_path, std::string& a_out)
    {
        std::ifstream in(a_path, std::ios::binary);
        if (!in) {
            return false;
        }
        a_out.assign(std::istreambuf_iterator<char>(in), {});
        return true;
    }

    // Writes a whole file (false: not written).
    bool WriteFileBytes(const std::string& a_path, const std::string& a_bytes)
    {
        std::ofstream out(a_path, std::ios::binary | std::ios::trunc);
        out.write(a_bytes.data(), static_cast<std::streamsize>(a_bytes.size()));
        return static_cast<bool>(out);
    }

    namespace
    {
        // 0.4.201 (user 2026-11-26: Tuthul's face broken after loading a save made before a Reset NPC - the reset had
        // deleted her own look files, which every save shares): default NPCs' own looks (RealMenu, "SRMNPC_*" / older "ShowRaceMenu_*" .jslot in
        // CharGen\Exported + .dds in Textures\CharGen\Exported) go into each save too. kOwnListRecord marks a save that has
        // them: on its load own looks made after it are set aside (".srmnpc.later"), so the save shows its own looks only.
        constexpr std::uint32_t kOwnListRecord = 'POWN';

        // set-aside own looks are "SRMNPC_<file>.later" (RealMenu::SideFile)

        constexpr std::uint32_t kPlayerLookRecord = 'PLLK';  // what a replacer's preset gave the player (RealMenu::PlayerLookForSave)
        constexpr std::uint32_t kPartColourRecord = 'PLBC';  // the player's own beard / eyebrow colour (RealMenu::PlayerPartColoursForSave)
        constexpr std::uint32_t kSlidersRecord = 'PLSS';  // there: face sliders worked on every head when this save was made (BorrowedSliders). Text: PlainHair's
        constexpr std::uint32_t kOwnFaceRecord = 'PLOF';  // the player's own look from before an NPC's preset (RealMenu::OwnFaceForSave): size, packed text

        // Every own look file now (path as "Data/..." with '/').
        std::vector<std::string> OwnLookFiles()
        {
            std::vector<std::string> out;
            for (const auto& name : LookFiles::Names()) {
                out.push_back(LookFiles::Text(LookFiles::Jslot(name)));
            }
            for (const auto& name : LookFiles::Names(true)) {
                out.push_back(LookFiles::Text(LookFiles::Dds(name)));
            }
            return out;
        }

        // Every save keeps a full copy of its own look
        // files and puts them back on its load, so a look set aside on loading an older save is never needed again.
        // Deletes every set-aside own look file ("SRMNPC_<own look file>.later") in both look folders; returns the count.
        int DeleteSetAsideLooks()
        {
            int gone = 0;
            for (const auto& path : LookFiles::SetAside()) {
                if (LookFiles::KeepRemoved(path, PathText(path.filename()))) {
                    logger::info("RaceSwitch: {} - a copy kept in {}", PathText(path.filename()), LookFiles::kRemoved);
                }
                std::error_code ec;
                if (std::filesystem::remove(path, ec)) {
                    ++gone;
                } else if (ec) {
                    logger::warn("RaceSwitch: {} not deleted ({})", PathText(path), ec.message());
                }
            }
            return gone;
        }
        constexpr std::uint32_t kFollowerRecord = 'LFVR';  // edited Lazy Followers presets: count, then name + number of the contents each
        std::map<std::string, std::uint64_t> g_followerFiles;  // ... of the loaded save (main thread / load callback)

        // The number of a Lazy Followers preset's contents (0: no file).
        std::uint64_t PresetNumber(const std::string& a_preset)
        {
            std::string data;
            return ReadFileBytes(std::string(LookFiles::kOldLooks) + "/" + a_preset + ".jslot", data) && !data.empty() ?
                       ColourStore::ContentId(data.data(), data.size()) :
                       0;
        }

        // Game save: no look files at all - the ones on the drive count in every save. Only which version of a follower's edited
        // preset the save goes with (its race is in Lazy Followers' own save data). No kFileListRecord / kOwnListRecord: the
        // version with looks per save would take an empty list for 'none' and undo the edits.
        void SaveFollowerVersions(SKSE::SerializationInterface* a_intfc)
        {
            std::vector<std::pair<std::string, std::uint64_t>> list;
            for (const auto& path : EditedPresetFiles()) {
                if (path.starts_with(LookFiles::kOldLooks) && path.ends_with(".jslot")) {
                    const auto name = PathText(PathOf(path).stem());
                    list.emplace_back(name, PresetNumber(name));
                }
            }
            bool ok = a_intfc->OpenRecord(kFollowerRecord, kFileVersion) && WriteValue(a_intfc, static_cast<std::uint32_t>(list.size()));
            for (const auto& [name, id] : list) {
                ok = ok && WriteText(a_intfc, name) && WriteValue(a_intfc, id);
            }
            if (!ok) {
                logger::warn("RaceSwitch: the versions of {} edited Lazy Followers preset(s) not written to this save", list.size());
            }
            logger::info("RaceSwitch: no look files in this save; it goes with {} edited Lazy Followers preset(s)", list.size());
        }

        // Game load, after the records were read: the save's preset files back on disk (0.4.171).
        // a_refs: face colour files the save only names (path -> stored file).
        // a_leftovers: own looks that go (GlobalLooks), which keeps all others that are not in the save.
        void LoadPresetFiles(bool a_hasList, const std::map<std::string, std::string>& a_files, const std::map<std::string, ColourStore::Ref>& a_refs,
            bool a_hasOwnList, const std::vector<std::string>& a_leftovers)
        {
            g_oldSave = !a_hasList;  // RealMenu::RescueOldSaveRaces after the load
            if (!a_hasList) {
                logger::info("RaceSwitch: no look files in this save - the ones on the drive are used");
                return;
            }
            int put = 0;
            for (const auto& [path, data] : a_files) {
                std::string now;
                const bool  have = ReadFileBytes(path, now);
                if (have && !LookFiles::IsOwnPath(path)) {
                    continue;  // a Lazy Follower's preset: the file on the drive counts in every save
                }
                if (have && (now == data || (LookPack::MadeFrom(now.data(), now.size()) != 0 &&
                                             LookPack::MadeFrom(now.data(), now.size()) == LookPack::FileId(data.data(), data.size())))) {
                    continue;  // the same, or this save's file made smaller since (LookPack)
                }
                std::error_code ec;
                const auto      backup = RealMenu::SideFile(path, "bak");
                // No backup of our own files (own looks, SRMNPC_*): they are no original, and their backup name
                // was read back without the prefix ("Sven_..." files)
                const bool ours = LookFiles::IsOwnPath(path) || PathText(PathOf(path).filename()).starts_with("SRMNPC_");
                if (have && !ours && !std::filesystem::exists(backup, ec)) {
                    std::filesystem::create_directories(backup.parent_path(), ec);
                    std::filesystem::copy_file(PathOf(path), backup, ec);  // reset since that save: what is there now is the original
                }
                if (have && ours && LookFiles::KeepRemoved(PathOf(path), PathText(PathOf(path).filename()))) {
                    logger::info("RaceSwitch: {} - the look it had now: a copy kept in {}", path, LookFiles::kRemoved);
                }
                std::filesystem::create_directories(PathOf(path).parent_path(), ec);
                if (WriteFileBytes(path, data)) {
                    ++put;
                    logger::info("RaceSwitch: {} - put back as it was in this save", path);
                }
            }
            const auto inSave = [&](const std::string& a_path) { return a_files.contains(a_path) || a_refs.contains(a_path); };
            int        plain = 0;
            for (const auto& [path, ref] : a_refs) {
                const auto now = ColourStore::Of(PathOf(path));
                if (now && (now->id == ref.id || !LookFiles::IsOwnPath(path))) {
                    continue;  // the same, or a Lazy Follower's
                }
                const auto stored = ColourStore::Find(ref);
                if (stored.empty()) {  // deleted, or a save from another PC
                    if (now) {
                        logger::warn("RaceSwitch: {} - this save's version of it is not in the shared folder any more, the newest one stays", path);
                        continue;
                    }
                    const auto jslot = a_files.find([&]() {
                        std::string ext;
                        const auto  look = LookFiles::NameOf(path, ext);
                        return look.empty() ? std::string() : LookFiles::Text(LookFiles::Jslot(look));
                    }());
                    if (ColourStore::WritePlain(PathOf(path), jslot != a_files.end() ? jslot->second : std::string())) {
                        ++plain;
                        logger::warn("RaceSwitch: {} is not in the shared folder any more - only its skin colour for now: load its preset again or press Done "
                                     "on that NPC in RaceMenu",
                            path);
                    }
                    continue;
                }
                if (now) {  // the stored file made smaller since (LookPack)?
                    std::string head(128, '\0'), data;
                    if (std::ifstream in(PathOf(path), std::ios::binary); in && in.read(head.data(), 128)) {
                        if (const auto from = LookPack::MadeFrom(head.data(), head.size());
                            from != 0 && ReadFileBytes(LookFiles::Text(stored), data) && from == LookPack::FileId(data.data(), data.size())) {
                            continue;
                        }
                    }
                }
                std::error_code ec;
                const auto      backup = RealMenu::SideFile(path, "bak");
                const bool      ours = LookFiles::IsOwnPath(path) || PathText(PathOf(path).filename()).starts_with("SRMNPC_");
                if (now && !ours && !std::filesystem::exists(backup, ec)) {
                    std::filesystem::create_directories(backup.parent_path(), ec);
                    std::filesystem::copy_file(PathOf(path), backup, ec);  // as above
                }
                std::filesystem::create_directories(PathOf(path).parent_path(), ec);
                std::filesystem::copy_file(stored, PathOf(path), std::filesystem::copy_options::overwrite_existing, ec);
                if (!ec) {
                    ++put;
                    logger::info("RaceSwitch: {} - put back as it was in this save (from the shared folder)", path);
                } else {
                    logger::warn("RaceSwitch: {} not put back ({})", path, ec.message());
                }
            }
            if (put) {
                LookPack::QueueLooks();  // an older save's big face colour files
            }
            if (put) {
                logger::info("RaceSwitch: {} file(s) that were not on the drive any more put back from this save", put);
            }
            // The save brought a look's
            // .jslot but not its face tint .dds (an Auto Save made right after Done, before MO2 showed skee's .dds) -
            // a set-aside .dds of the same look is taken back (else the look is never put on)
            for (const auto& [path, data] : a_files) {
                std::string ext;
                const auto  look = LookFiles::NameOf(path, ext);
                if (look.empty() || ext != ".jslot") {
                    continue;
                }
                const auto dds = LookFiles::Text(LookFiles::Dds(look));
                std::error_code ec;
                if (inSave(dds) || std::filesystem::exists(PathOf(dds), ec)) {
                    continue;
                }
                const auto aside = RealMenu::SideFile(dds, "later");
                if (std::filesystem::exists(aside, ec)) {
                    std::filesystem::rename(aside, PathOf(dds), ec);
                    logger::info("RaceSwitch: {} - not in this save, its set-aside file taken back ({})", dds, ec ? ec.message() : "ok");
                }
            }
            // Own looks made after this save (not in it) are set aside - a later save puts them back on its load
            // And then deleted (that later save has its own copy of them) - no .later files left behind
            int later = 0;
            if (a_hasOwnList) {
                for (const auto& path : OwnLookFiles()) {
                    if (inSave(path)) {
                        continue;
                    }
                    std::string ext;
                    if (const auto look = LookFiles::NameOf(path, ext); ext == ".dds" && a_files.contains(LookFiles::Text(LookFiles::Jslot(look)))) {
                        continue;  // its .jslot is in this save (the .dds was missing from it) - kept
                    } else if (GlobalLooks::On() && std::ranges::find(a_leftovers, look) == a_leftovers.end()) {
                        continue;  // the looks on the drive are the ones of every save
                    }
                    std::error_code ec;
                    std::filesystem::rename(PathOf(path), RealMenu::SideFile(path, "later"), ec);
                    if (ec) {
                        std::filesystem::remove(RealMenu::SideFile(path, "later"), ec);
                        ec.clear();
                        std::filesystem::rename(PathOf(path), RealMenu::SideFile(path, "later"), ec);
                    }
                    if (!ec) {
                        ++later;
                        logger::info("RaceSwitch: {} - own look made after this save: set aside", path);
                    }
                }
            } else {
                logger::info("RaceSwitch: this save has no own look list (made before 0.4.201) - own looks left as they are");
            }
            if (const int gone = DeleteSetAsideLooks(); gone > 0) {
                logger::info("RaceSwitch: {} set-aside own look file(s) (.later) deleted - every save keeps its own copy", gone);
            }
            RealMenu::RescanOwnLooks(std::format("game load: {} own look file(s) from the save, {} set aside", put, later));
        }
    }

    std::atomic<bool> g_saveWritten{ false };

    namespace
    {
        // Game save: the preset files only (0.5.14: race / sex looks are no longer kept in the save).
        void OnGameSave(SKSE::SerializationInterface* a_intfc)
        {
            g_saveWritten = true;  // the save is being written (BodiesOutOfSave)
            SaveFollowerVersions(a_intfc);
            if (const auto look = RealMenu::PlayerLookForSave();
                !look.empty() && (!a_intfc->OpenRecord(kPlayerLookRecord, kFileVersion) || !WriteText(a_intfc, look))) {
                logger::warn("RaceSwitch: the preset look of your character was not fully written to this save");
            }
            if (const auto colours = RealMenu::PlayerPartColoursForSave();
                !colours.empty() && (!a_intfc->OpenRecord(kPartColourRecord, kFileVersion) || !WriteText(a_intfc, colours))) {
                logger::warn("RaceSwitch: your beard / eyebrow colour was not written to this save");
            }
            if (!a_intfc->OpenRecord(kSlidersRecord, kFileVersion) || !WriteText(a_intfc, PlainHair::ForSave())) {
                logger::warn("RaceSwitch: your hair colour's start was not written to this save");
            }
            if (const auto face = RealMenu::OwnFaceForSave(); !face.empty()) {
                const auto packed = Pack(face);
                const auto size = packed.empty() ? 0u : static_cast<std::uint32_t>(face.size());  // 0 = not packed
                if (!a_intfc->OpenRecord(kOwnFaceRecord, kFileVersion) || !WriteValue(a_intfc, size) || !WriteText(a_intfc, size ? packed : face)) {
                    logger::warn("RaceSwitch: your character's own look (for Reset Player) was not fully written to this save");
                }
            }
            Teleport::OnSave(a_intfc);
            HairPos::OnSave(a_intfc);  // the player's real Hair Positioner values if saved inside a swap
        }

        // Game load: the save's preset files (+ 0.5.14 an older save's kept looks: their actor + race only).
        void OnGameLoad(SKSE::SerializationInterface* a_intfc)
        {
            std::lock_guard lock(g_lock);
            g_oldKeptRaces.clear();
            std::uint32_t type = 0, version = 0, length = 0;
            int           oldLooks = 0;
            bool                               hasFileList = false;
            bool                               hasOwnList = false;
            std::map<std::string, std::string>      files;
            std::map<std::string, ColourStore::Ref> named;  // paths as the save has them
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                if (type == Teleport::kPlacedRecord) {
                    Teleport::OnLoadRecord(a_intfc);
                    continue;
                }
                if (type == HairPos::kRepairRecord) {
                    HairPos::OnLoadRecord(a_intfc, version);
                    continue;
                }
                if (type == kPlayerLookRecord && version == kFileVersion) {
                    if (std::string look; ReadText(a_intfc, look, length)) {
                        RealMenu::PlayerLookFromSave(look);
                    }
                    continue;
                }
                if (type == kPartColourRecord && version == kFileVersion) {
                    if (std::string colours; ReadText(a_intfc, colours, length)) {
                        RealMenu::PlayerPartColoursFromSave(colours);
                    }
                    continue;
                }
                if (type == kSlidersRecord) {
                    RealMenu::PlayerSlidersSeen(true);
                    if (std::string given; ReadText(a_intfc, given, length)) {
                        PlainHair::FromSave(given);
                    }
                    continue;
                }
                if (type == kOwnFaceRecord && version == kFileVersion) {
                    std::uint32_t size = 0;
                    std::string   data, face;
                    if (a_intfc->ReadRecordData(&size, sizeof(size)) == sizeof(size) && size <= kMaxLookText && ReadText(a_intfc, data, length) &&
                        (!size || Unpack(data, size, face))) {
                        RealMenu::OwnFaceFromSave(size ? face : data);
                    } else {
                        logger::warn("RaceSwitch: your character's own look (for Reset Player) in this save could not be read");
                    }
                    continue;
                }
                if (type == kFileListRecord && version == kFileVersion) {
                    hasFileList = true;
                    continue;
                }
                if (type == kOwnListRecord && version == kFileVersion) {
                    hasOwnList = true;
                    continue;
                }
                if (type == kFollowerRecord && version == kFileVersion) {
                    std::uint32_t count = 0;
                    a_intfc->ReadRecordData(&count, sizeof(count));
                    for (std::uint32_t i = 0; i < count; ++i) {
                        std::string   name;
                        std::uint64_t id = 0;
                        if (!ReadText(a_intfc, name, length) || a_intfc->ReadRecordData(&id, sizeof(id)) != sizeof(id)) {
                            break;
                        }
                        g_followerFiles[name] = id;
                    }
                    continue;
                }
                if (type == ColourStore::kReferenceRecord && version == kFileVersion) {
                    std::string      path;
                    ColourStore::Ref ref;
                    if (ReadText(a_intfc, path, length) && a_intfc->ReadRecordData(&ref.id, sizeof(ref.id)) == sizeof(ref.id) &&
                        a_intfc->ReadRecordData(&ref.size, sizeof(ref.size)) == sizeof(ref.size) && path.starts_with("Data/") &&
                        path.find("..") == std::string::npos && path.ends_with(".dds")) {
                        named[path] = ref;
                    } else {
                        logger::warn("RaceSwitch: a face colour record of this save is broken - skipped ('{}')", path);
                    }
                    continue;
                }
                if (type == kFileRecord && version == kFileVersion) {
                    std::string   path, data;
                    std::uint8_t  isPacked = 0;
                    std::uint32_t size = 0;
                    // Each read step named
                    const char* failed = nullptr;
                    if (!ReadText(a_intfc, path, length)) {
                        failed = "its file path";
                    } else if (a_intfc->ReadRecordData(&isPacked, sizeof(isPacked)) != sizeof(isPacked)) {
                        failed = "its packed flag";
                    } else if (a_intfc->ReadRecordData(&size, sizeof(size)) != sizeof(size)) {
                        failed = "its size";
                    } else if (size > (path.ends_with(".dds") ? kMaxLookDds : kMaxLookText)) {
                        failed = "its size (too big)";
                    } else if (!ReadText(a_intfc, data, length)) {
                        failed = "its data";
                    } else if (isPacked) {
                        std::string raw;
                        if (!Unpack(data, size, raw)) {
                            failed = "unpacking its data";  // data keeps the packed bytes (their count in the warning)
                        } else {
                            data = std::move(raw);
                        }
                    }
                    if (!failed && (!path.starts_with("Data/") || path.find("..") != std::string::npos)) {
                        failed = "its path (not under Data/)";
                    }
                    if (!failed) {
                        files[path] = std::move(data);
                    } else {
                        logger::warn("RaceSwitch: a preset file record of this save is broken - skipped ({} failed; file '{}', record {} bytes, "
                                     "packed {}, size {}, data {} bytes)",
                            failed, path.empty() ? "?" : path, length, isPacked, size, data.size());
                    }
                    continue;
                }
                if (type != kLookRecord || version < 1 || version > kLookVersion) {
                    continue;
                }
                // An older save's kept look - only its actor + race are read (the rest of the record is skipped)
                ++oldLooks;
                RE::FormID ref = 0, race = 0;
                if (a_intfc->ReadRecordData(&ref, sizeof(ref)) == sizeof(ref) && a_intfc->ReadRecordData(&race, sizeof(race)) == sizeof(race) &&
                    a_intfc->ResolveFormID(ref, ref) && a_intfc->ResolveFormID(race, race) && RE::TESForm::LookupByID<RE::TESRace>(race)) {
                    g_oldKeptRaces.emplace(ref, race);
                }
            }
            if (oldLooks) {
                logger::info("RaceSwitch: {} race / sex look(s) kept by an older version are in this save - not used (gone from the next save)",
                    oldLooks);
            }
            // Full Global: the save's looks of NPCs that have one on the drive are not used (before FromSave: it gives
            // the save's looks their short names)
            std::vector<std::string> leftovers;
            for (const auto& [path, data] : files) {  // a save with the files in it: which follower presets it goes with
                if (path.starts_with(LookFiles::kOldLooks) && path.ends_with(".jslot") && !LookFiles::IsOwnPath(path)) {
                    g_followerFiles[PathText(PathOf(path).stem())] = ColourStore::ContentId(data.data(), data.size());
                }
            }
            if (GlobalLooks::On()) {
                std::vector<std::string> paths, skipped;
                for (const auto& [path, ref] : named) {
                    paths.push_back(path);
                }
                leftovers = GlobalLooks::SaveLoaded(files, paths, skipped);
                for (const auto& path : skipped) {
                    named.erase(path);
                }
            }
            const auto now = LookFiles::FromSave(std::move(files));  // the looks' short file names are known from here on
            std::map<std::string, ColourStore::Ref> refs;
            for (const auto& [path, ref] : named) {
                refs[LookFiles::Current(path)] = ref;
            }
            LoadPresetFiles(hasFileList, now, refs, hasOwnList, leftovers);  // before Lazy Followers applies them
        }

        // New game / before a load: no old kept races.
        void OnGameRevert(SKSE::SerializationInterface*)
        {
            Teleport::OnRevert();
            RealMenu::PlayerLookFromSave("");
            RealMenu::OwnFaceFromSave("");
            RealMenu::PlayerPartColoursFromSave("");
            RealMenu::PlayerSlidersSeen(false);
            PlainHair::FromSave("");
            GlobalLooks::GameStarts();
            g_followerFiles.clear();
            std::lock_guard lock(g_lock);
            g_oldKeptRaces.clear();
        }
    }

    void NewGame()
    {
        const bool global = GlobalLooks::On();
        GlobalLooks::GameStarts();
        if (!global && Hotkey::GetOption(Hotkey::Option::kKeepLooksNewGame)) {
            logger::info("RaceSwitch: new game - edited NPCs keep their looks (option 'Keep Modified NPC into a New Save' on)");
            return;
        }
        int later = 0;
        for (const auto& path : OwnLookFiles()) {
            std::string ext;
            if (global && !GlobalLooks::WasReset(LookFiles::NameOf(path, ext))) {
                continue;  // only the leftover of a reset NPC goes
            }
            std::error_code ec;
            std::filesystem::remove(RealMenu::SideFile(path, "later"), ec);
            ec.clear();
            std::filesystem::rename(PathOf(path), RealMenu::SideFile(path, "later"), ec);
            if (!ec) {
                ++later;
            } else {
                logger::warn("RaceSwitch: new game - {} not set aside ({})", path, ec.message());
            }
        }
        logger::info("RaceSwitch: new game - {} own look file(s) set aside ({})", later,
            global ? "Full Global: edited NPCs keep their looks" : "option 'Keep Modified NPC into a New Save' off");
        if (const int gone = DeleteSetAsideLooks(); gone > 0) {  // your older saves keep their own copies
            logger::info("RaceSwitch: new game - {} set-aside own look file(s) (.later) deleted", gone);
        }
        RealMenu::RescanOwnLooks("new game, own looks set aside");
    }

    void InstallSave()
    {
        auto intfc = SKSE::GetSerializationInterface();
        if (!intfc) {
            logger::warn("RaceSwitch: no SKSE co-save - edited preset files are not kept in saves");
            return;
        }
        intfc->SetUniqueID(kSaveId);
        intfc->SetSaveCallback(OnGameSave);
        intfc->SetLoadCallback(OnGameLoad);
        intfc->SetRevertCallback(OnGameRevert);
    }
    bool LoadedOldSave() { return g_oldSave.load(); }

    bool FollowerBehind(const std::string& a_preset, bool a_edited)
    {
        const auto it = g_followerFiles.find(a_preset);
        return GlobalLooks::FollowerBehind(it != g_followerFiles.end() ? std::optional(it->second) : std::nullopt, PresetNumber(a_preset), a_edited);
    }

    std::vector<RE::FormID> KeptRacesOf(RE::FormID a_ref)
    {
        std::vector<RE::FormID> out;
        std::lock_guard         lock(g_lock);
        for (const auto& [ref, race] : g_oldKeptRaces) {
            if (ref == a_ref) {
                out.push_back(race);
            }
        }
        return out;
    }
}
