// SharePack - Export / Import of edited NPCs (see SharePack.h). Forms are looked up on the main thread, files are read, drawn and
// written on a thread of its own; a look goes on its NPC on the main thread (RealMenu::InstallLook).
//
// Face colours: a look's .dds can be another author's picture - the NPC's FaceGen file copied as it is, or with the edits drawn on
// it (BakedTint). Such a .dds never goes into a pack; the import makes it again from the FaceGen file of whoever imports it.
// Only colours the game made from its own tint masks are in the pack.

#include "SharePack.h"

#include "BakedTint.h"
#include "Logging.h"
#include "PluginLooks.h"
#include "RealMenu.h"
#include "SharePackCore.h"
#include "Tint.h"

#include <DirectXTex.h>
#include <winioctl.h>

#include "LookPackCore.h"

namespace SharePack
{
    namespace
    {
        std::mutex            g_lock;  // guards all below
        State                 g_state;
        std::vector<PackInfo> g_packs;
        bool                  g_scanning = false;

        void Say(bool a_busy, bool a_ok, std::string a_text)
        {
            if (!a_busy) {
                logger::info("SharePack: {}", a_text);
            }
            std::lock_guard lock(g_lock);
            g_state = { a_busy, a_ok, std::move(a_text), std::chrono::steady_clock::now() };
        }

        // False when something runs already.
        bool Start(const char* a_text)
        {
            std::lock_guard lock(g_lock);
            if (g_state.busy) {
                return false;
            }
            g_state = { true, true, a_text, std::chrono::steady_clock::now() };
            return true;
        }

        // a_work on a thread of its own; an exception ends it with a message.
        void InBackground(std::function<void()> a_work)
        {
            std::thread([work = std::move(a_work)]() {
                try {
                    work();
                } catch (const std::exception& e) {
                    logger::warn("SharePack: {}", e.what());
                    Say(false, false, "Something went wrong. See ShowRaceMenuNPC.log for details.");
                }
            }).detach();
        }

        std::string ReadFile(const fs::path& a_file)
        {
            std::ifstream in(a_file, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), {});
        }

        // A file the game sees, loose or in a BSA ("" = none).
        std::string ReadGameFile(const std::string& a_path)
        {
            GameFile inFile(a_path);
            auto&    in = *inFile;
            if (a_path.empty() || !in.good() || !in.stream || in.stream->totalSize == 0) {
                return {};
            }
            std::string data(in.stream->totalSize, '\0');
            return in.read(data.data(), static_cast<std::uint32_t>(data.size())) ? data : std::string();
        }

        // What the export needs of one NPC, taken on the main thread.
        struct Job
        {
            Npc         npc;
            fs::path    jslot, dds;
            std::string face;      // its FaceGen colours file
            std::string raceName;  // editor ID of the race the look was made on
        };

        // Where the colours of a look come from. a_raceName = the race it was made on.
        Colours ColoursOf(const nlohmann::ordered_json& a_look, const std::string& a_dds, const std::string& a_face, const std::string& a_raceName)
        {
            const auto face = ReadGameFile(a_face);
            if (!face.empty() && (a_dds == face || LookPack::MadeFrom(a_dds.data(), a_dds.size()) == LookPack::FileId(face.data(), face.size()))) {
                return Colours::kFace;
            }
            if (a_look.contains("srmnpcBakedTint") && a_look["srmnpcBakedTint"].is_object()) {
                const auto& baked = a_look["srmnpcBakedTint"];
                const auto  made = a_look.value("srmnpcSexRace", nlohmann::ordered_json::object());
                // on another race / sex the game's own render was used, nothing of the file is in it
                if (a_raceName.empty() || !made.is_object() || !made.contains("female") ||
                    (baked.value("race", std::string()) == a_raceName && baked.value("female", false) == made.value("female", false))) {
                    return Colours::kDraw;
                }
            }
            return Colours::kFile;
        }

        // Writes the pack. Background thread.
        void WriteExport(std::vector<Job> a_jobs, const std::string& a_name)
        {
            std::error_code ec;
            const auto      name = NameFor(a_name);  // never over another pack
            const auto folder = fs::path(kShared) / PathOf(name);
            fs::create_directories(folder, ec);
            std::vector<fs::path> made;
            bool                  good = true;
            auto                  add = [&](const std::string& a_file, const std::string& a_data) {
                made.push_back(folder / PathOf(a_file));
                std::ofstream out(made.back(), std::ios::binary | std::ios::trunc);
                out.write(a_data.data(), static_cast<std::streamsize>(a_data.size()));
                out.close();
                good = good && !out.fail();
            };
            Pack                                         pack{ name, {} };
            std::map<std::string, std::set<std::string>> needed;  // mod -> NPCs that need it
            std::size_t                                  failed = 0;
            for (auto& job : a_jobs) {
                auto       root = nlohmann::ordered_json::parse(ReadFile(job.jslot), nullptr, false);
                const auto dds = ReadFile(job.dds);
                if (!root.is_object() || !root.contains("headParts") || dds.empty()) {
                    logger::warn("SharePack: the look file of {} could not be read - not exported", job.npc.name);
                    ++failed;
                    continue;
                }
                auto&      npc = job.npc;
                const auto stem = std::format("{:02}_{}", pack.npcs.size() + 1, npc.owner.substr(npc.owner.size() - 6));
                npc.look = stem + ".jslot";
                npc.colours = ColoursOf(root, dds, job.face, job.raceName);
                if (npc.colours == Colours::kFile) {
                    npc.dds = stem + ".dds";
                    add(npc.dds, dds);
                }
                const auto face = EditedFace(root, job.face);  // an older look can name its own .dds there
                if (root.contains("srmnpcBakedTint") && root["srmnpcBakedTint"].is_object() && !face.empty()) {
                    root["srmnpcBakedTint"]["file"] = face;
                }
                if (const auto from = npc.colours == Colours::kDraw && util::Lower(face) != util::Lower(job.face) ? FaceTintOf(face) : std::nullopt) {
                    const auto data = RE::TESDataHandler::GetSingleton();
                    const auto other = data ? data->LookupForm<RE::TESNPC>(from->second & 0xFFFFFF, from->first) : nullptr;
                    const auto mod = other ? PluginLooks::LookAddonOf(other) : std::string();
                    needed[mod.empty() ? from->first : mod].insert(npc.name);  // the mod with that face file
                    logger::info("SharePack: the face colours of {} are drawn on {} ({})", npc.name, face, mod.empty() ? from->first : mod);
                }
                root.erase(kFromPack);
                root.erase("srmnpcOBody");  // the body it had here before the edit
                add(npc.look, root.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace));
                for (const auto& mod : NeededMods(root, npc.owner, npc.madeWith)) {
                    needed[mod].insert(npc.name);
                }
                logger::info("SharePack: {} exported - face colours: {}", npc.name,
                    npc.colours == Colours::kFile ? "in the pack" : npc.colours == Colours::kDraw ? "edits only (drawn again at the import)" : "its own face file");
                pack.npcs.push_back(npc);
            }
            std::string text = "This pack was made with ShowRaceMenu NPC.\r\n\r\n"
                               "How to use it:\r\n"
                               "1. Install it like any other mod. The files belong in Data\\SKSE\\Plugins\\ShowRaceMenuNPC\\Shared.\r\n"
                               "2. In game, open ShowRaceMenu NPC, go to Logging and then the Import tab.\r\n"
                               "3. Pick the NPCs you want and click Import.\r\n\r\n"
                               "To get the original looks back, turn this mod off and restart the game.\r\n\r\n"
                               "Mods you need for these looks:\r\n";
            for (const auto& [mod, who] : needed) {
                text += "- " + Utf8(mod) + " (";
                std::size_t shown = 0;
                for (const auto& n : who) {
                    if (shown == 5) {
                        text += std::format(" and {} more", who.size() - shown);
                        break;
                    }
                    text += (shown++ ? ", " : "") + Utf8(n);
                }
                text += ")\r\n";
            }
            if (needed.empty()) {
                text += "- none\r\n";
            }
            text += "\r\nHair, makeup and body mods that don't have a plugin can't be listed here.\r\n"
                    "This pack doesn't include any files from other mods.\r\n";
            add("Needed mods.txt", text);
            add(kList, ListText(pack));  // last: without it the folder is no pack
            if (pack.npcs.empty() || !good) {
                for (const auto& file : made) {
                    fs::remove(file, ec);
                }
                fs::remove(folder, ec);  // only when empty
                Say(false, false, pack.npcs.empty() ? "Nothing was exported because the look files couldn't be read." : "The pack couldn't be saved. Is your drive full?");
                return;
            }
            Say(false, failed == 0,
                std::format("{} NPC{} exported to {}{}", pack.npcs.size(), pack.npcs.size() == 1 ? "" : "s", LookFiles::Text(folder),
                    failed ? std::format(", but {} couldn't be read", failed) : ""));
        }

        // The face colours of an imported look as a .dds. Background thread.
        std::string MakeColours(const fs::path& a_folder, const Npc& a_npc, const nlohmann::ordered_json& a_look, const std::string& a_face)
        {
            if (a_npc.colours == Colours::kFile) {
                const auto            data = Read(a_folder, a_npc.dds);
                DirectX::TexMetadata  meta{};
                if (SUCCEEDED(DirectX::GetMetadataFromDDSMemory(reinterpret_cast<const std::uint8_t*>(data.data()), data.size(), DirectX::DDS_FLAGS_NONE, meta)) &&
                    meta.width <= 8192 && meta.height <= 8192) {
                    return data;
                }
                logger::warn("SharePack: the face colours of {} in the pack are not readable - made from its colour layers", a_npc.name);
                return BakedTint::DrawLook(a_look, {});
            }
            if (a_npc.colours == Colours::kFace) {
                if (auto data = ReadGameFile(a_face); !data.empty()) {
                    return data;
                }
            }
            return BakedTint::DrawLook(a_look, a_npc.colours == Colours::kDraw ? EditedFace(a_look, a_face) : std::string());
        }

        // The pack folders there are.
        std::vector<fs::path> PackPaths()
        {
            std::vector<fs::path> out;
            std::error_code       ec;
            for (fs::directory_iterator it(kShared, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code dc;
                if (it->is_directory(dc)) {
                    out.push_back(it->path());
                }
            }
            return out;
        }
    }

    std::string NameFor(const std::string& a_name)
    {
        auto name = SafeName(a_name);
        if (name.empty()) {
            name = "My NPCs";
        }
        const auto      first = name;
        std::error_code ec;
        for (int i = 2; fs::exists(fs::path(kShared) / PathOf(name), ec); ++i) {
            name = std::format("{} ({})", first, i);
        }
        return name;
    }

    void Export(const std::vector<RE::FormID>& a_npcs, const std::string& a_name)
    {
        auto name = SafeName(a_name);
        if (a_npcs.empty() || !Start("Exporting...")) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([a_npcs, name = name.empty() ? std::string("My NPCs") : name]() {
            std::vector<Job> jobs;
            for (const auto id : a_npcs) {
                auto npc = RE::TESForm::LookupByID<RE::TESNPC>(id);
                Job  job;
                if (!npc || !RealMenu::LookFilesOf(npc, job.npc.owner, job.jslot, job.dds, job.raceName)) {
                    continue;
                }
                job.npc.name = npc->GetName() && *npc->GetName() ? npc->GetName() : "NPC";
                if (auto winner = npc->GetFile(-1)) {
                    job.npc.madeWith = winner->GetFilename();
                }
                job.face = Tint::FaceFileOf(npc);
                jobs.push_back(std::move(job));
            }
            if (jobs.empty()) {
                Say(false, false, "None of these NPCs has a saved look, so nothing was exported.");
                return;
            }
            InBackground([jobs = std::move(jobs), name]() { WriteExport(jobs, name); });
        });
    }

    void Delete(const std::string& a_pack)
    {
        if (!Start("Deleting...")) {
            return;
        }
        InBackground([a_pack]() {
            const auto folder = PathOf(a_pack);
            const auto paths = PackPaths();
            const auto pack = std::ranges::find(paths, folder) != paths.end() ? ReadList(Read(folder, kList)) : std::nullopt;
            if (!pack) {
                Say(false, false, "That pack isn't there anymore.");
                return;
            }
            // Only the files an export makes; anything else in the folder is not ours and stays. The list last: without it no pack.
            std::vector<std::string> files{ "Needed mods.txt" };
            for (const auto& n : pack->npcs) {
                files.push_back(n.look);
                files.push_back(n.dds);
            }
            files.push_back(kList);
            std::size_t failed = 0;
            for (const auto& file : files) {
                if (file.empty() || (file != kList && file != "Needed mods.txt" && !FileOk(file, ".jslot") && !FileOk(file, ".dds"))) {
                    continue;
                }
                std::error_code ec;
                fs::remove(folder / PathOf(file), ec);
                failed += ec ? 1 : 0;
            }
            std::error_code ec;
            fs::remove(folder, ec);  // only when empty
            const auto name = PathText(folder.filename());
            Say(false, failed == 0, failed == 0 ? std::format("Pack \"{}\" deleted", name) : std::format("Pack \"{}\": {} file(s) couldn\'t be deleted", name, failed));
        });
    }

    void ScanPacks()
    {
        {
            std::lock_guard lock(g_lock);
            if (g_scanning) {
                return;
            }
            g_scanning = true;
            g_packs.clear();
        }
        std::thread([]() {
            auto found = std::make_shared<std::vector<std::pair<std::string, Pack>>>();
            try {
                for (const auto& path : PackPaths()) {
                    if (auto pack = ReadList(Read(path, kList))) {
                        if (pack->name.empty()) {
                            pack->name = PathText(path.stem());
                        }
                        found->emplace_back(PathText(path), std::move(*pack));
                    } else {
                        logger::info("SharePack: {} is not a pack of this mod", PathText(path.filename()));
                    }
                }
            } catch (const std::exception& e) {
                logger::warn("SharePack: packs not listed - {}", e.what());
            }
            SKSE::GetTaskInterface()->AddTask([found]() {
                std::vector<PackInfo> packs;
                for (const auto& [path, pack] : *found) {
                    PackInfo info{ path, pack.name, {}, {} };
                    for (std::size_t i = 0; i < pack.npcs.size(); ++i) {
                        const auto& n = pack.npcs[i];
                        Entry       e;
                        e.name = n.name;
                        auto        npc = RealMenu::LookNpc(n.owner);
                        e.record = npc ? npc->GetFormID() : 0;
                        e.mod = n.owner.substr(1, n.owner.size() - 8);
                        if (!npc) {
                            e.missing = true;
                            e.note = std::format("Needs {}", e.mod);
                        } else if (RealMenu::IsFollowersNpc(npc)) {
                            e.note = "Lazy Follower";
                        } else {
                            e.can = true;
                            std::string owner, race;
                            fs::path    jslot, dds;
                            e.edited = RealMenu::LookFilesOf(npc, owner, jslot, dds, race);
                            auto       now = npc->GetFile(-1);
                            const auto winner = now ? std::string(now->GetFilename()) : std::string();
                            if (!n.madeWith.empty() && util::Lower(n.madeWith) != util::Lower(winner)) {
                                e.note = std::format("Made With {}", n.madeWith);
                            }
                        }
                        info.npcs.push_back(std::move(e));
                        info.index.push_back(static_cast<int>(i));
                    }
                    packs.push_back(std::move(info));
                }
                std::vector<RE::TESNPC*> records;
                for (const auto& p : packs) {
                    for (const auto& e : p.npcs) {
                        records.push_back(e.record ? RE::TESForm::LookupByID<RE::TESNPC>(e.record) : nullptr);
                    }
                }
                const auto  rows = Logging::RowsOf(records);
                std::size_t at = 0;
                for (auto& p : packs) {
                    for (auto& e : p.npcs) {
                        const auto& r = rows[at++];
                        e.sex = r.sex;
                        e.race = r.race;
                        e.relation = r.relation;
                        e.baseId = r.baseId;
                        e.refId = r.refId;
                    }
                }
                std::lock_guard lock(g_lock);
                g_packs = std::move(packs);
                g_scanning = false;
            });
        }).detach();
    }

    std::vector<PackInfo> Packs()
    {
        std::lock_guard lock(g_lock);
        return g_packs;
    }

    bool Scanning()
    {
        std::lock_guard lock(g_lock);
        return g_scanning;
    }

    void Import(const Picked& a_picked)
    {
        std::vector<std::pair<std::string, std::vector<int>>> picked;  // pack path, places in its own list
        std::set<RE::FormID>                                  taken;
        for (const auto& [pack, places] : a_picked) {
            std::vector<int> list;
            for (const auto i : places) {
                if (i >= 0 && static_cast<std::size_t>(i) < pack.npcs.size() && pack.npcs[static_cast<std::size_t>(i)].can &&
                    taken.insert(pack.npcs[static_cast<std::size_t>(i)].record).second) {
                    list.push_back(pack.index[static_cast<std::size_t>(i)]);
                }
            }
            if (!list.empty()) {
                picked.emplace_back(pack.path, std::move(list));
            }
        }
        if (picked.empty() || !Start("Importing...")) {
            return;
        }
        InBackground([picked]() {
            std::vector<std::pair<fs::path, Npc>> npcs;  // each with its pack's folder
            for (const auto& [path, places] : picked) {
                const auto folder = PathOf(path);
                const auto pack = ReadList(Read(folder, kList));
                if (!pack) {
                    logger::warn("SharePack: the pack {} could not be read any more", PathText(folder.filename()));
                    continue;
                }
                for (const auto i : places) {
                    if (static_cast<std::size_t>(i) < pack->npcs.size()) {
                        npcs.emplace_back(folder, pack->npcs[static_cast<std::size_t>(i)]);
                    }
                }
            }
            if (npcs.empty()) {
                Say(false, false, "The pack couldn't be read.");
                return;
            }
            // the NPCs' own face files (main thread), then the files, then each look on its NPC (main thread)
            SKSE::GetTaskInterface()->AddTask([npcs]() {
                std::vector<std::string> faces;
                for (const auto& [folder, n] : npcs) {
                    faces.push_back(Tint::FaceFileOf(RealMenu::LookNpc(n.owner)));
                }
                InBackground([npcs, faces]() {
                    auto done = std::make_shared<std::pair<std::size_t, std::size_t>>();  // imported, failed (main thread only)
                    for (std::size_t i = 0; i < npcs.size(); ++i) {
                        Say(true, true, std::format("Importing {} of {}...", i + 1, npcs.size()));
                        const auto& folder = npcs[i].first;
                        const auto& n = npcs[i].second;
                        auto        look = std::make_shared<nlohmann::ordered_json>(nlohmann::ordered_json::parse(Read(folder, n.look), nullptr, false));
                        auto        dds = std::make_shared<std::string>();
                        if (look->is_object() && look->contains("headParts")) {
                            *dds = MakeColours(folder, n, *look, faces[i]);
                        }
                        SKSE::GetTaskInterface()->AddTask([n, look, dds, done, pack = PathText(folder.filename())]() {
                            std::string why = dds->empty() ? "its files in the pack are not readable" : "";
                            if (why.empty() && RealMenu::InstallLook(RealMenu::LookNpc(n.owner), *look, *dds, pack, why)) {
                                ++done->first;
                            } else {
                                logger::warn("SharePack: {} not imported - {}", n.name, why);
                                ++done->second;
                            }
                        });
                        std::this_thread::sleep_for(std::chrono::milliseconds(300));  // heads are built one after the other
                    }
                    SKSE::GetTaskInterface()->AddTask([done]() {
                        Say(false, done->second == 0,
                            std::format("{} NPC{} imported{}", done->first, done->first == 1 ? "" : "s",
                                done->second ? std::format(", but {} couldn't be. See ShowRaceMenuNPC.log for details.", done->second) : ""));
                        Logging::RescanSoon(1500);
                    });
                });
            });
        });
    }

    State Now()
    {
        std::lock_guard lock(g_lock);
        return g_state;
    }
}
