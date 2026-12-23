// PluginLooks - 0.5.102 (user 2026-12-16: an Actors column "NPC Addon" next to Mod that flags only the plugin that really
// changed an NPC's look; before, the Mod column showed the record's LAST plugin in blue - any override, e.g. an AI patch).
// At kDataLoaded the NPCs whose record is in more than one plugin are listed (main thread); a background thread then
// reads those plugin files from Data (only the top NPC_ group; NPC_ records are zlib-compressed in Skyrim.esm and most
// mods), turns each record's look fields into one comparable text (form IDs as "<plugin>:<local id>", floats rounded to
// 0.001 - USSEP rewrites -0.0 as 0.0 -, head parts and tint layers as sorted sets) and walks the record's plugins in load
// order: a plugin whose look differs from the one before it changed the look; the last such plugin is the NPC Addon.
// Checked on the user's plugins with a Python copy (2026-12-16): Bijin NPCs / Northbourne flagged; USSEP only where it
// really changes race / skin tone / tints (its face fixes).

#include "PluginLooks.h"

#include <zlib.h>

namespace PluginLooks
{
    namespace
    {
        std::atomic<bool>                           g_ready{ false };
        std::unordered_map<RE::FormID, std::string> g_addon;  // NPC record -> plugin; written only before g_ready
        std::unordered_set<RE::FormID>              g_noFace;  // race presets without a face in their plugin; the same

        using util::Lower;  // shared: include/Util.h

        // Little-endian 32 / 16 bit value at a_at.
        std::uint32_t U32(const std::uint8_t* a_at)
        {
            std::uint32_t v;
            std::memcpy(&v, a_at, 4);
            return v;
        }
        std::uint16_t U16(const std::uint8_t* a_at)
        {
            std::uint16_t v;
            std::memcpy(&v, a_at, 2);
            return v;
        }

        // A form ID as a plugin file stores it (high byte = index into its masters, or itself) -> "<plugin>:<local id>".
        std::string GlobalKey(const std::vector<std::string>& a_masters, const std::string& a_self, std::uint32_t a_id)
        {
            const auto index = a_id >> 24;
            return std::format("{}:{:06X}", index < a_masters.size() ? a_masters[index] : a_self, a_id & 0xFFFFFF);
        }

        // Floats rounded to 0.001 (so -0.0 / 0.0 and tiny re-saves are the same look).
        std::string Floats(const std::uint8_t* a_data, std::uint32_t a_size)
        {
            std::string out;
            for (std::uint32_t i = 0; i + 4 <= a_size; i += 4) {
                float f;
                std::memcpy(&f, a_data + i, 4);
                out += std::isfinite(f) ? std::to_string(std::llround(static_cast<double>(f) * 1000.0)) : std::string("x");
                out += ',';
            }
            return out;
        }

        // Hex text of raw bytes.
        std::string Hex(const std::uint8_t* a_data, std::uint32_t a_size)
        {
            std::string out;
            for (std::uint32_t i = 0; i < a_size; ++i) {
                out += std::format("{:02X}", a_data[i]);
            }
            return out;
        }

        // The look of one NPC_ record (a_data = its subrecords, uncompressed) as one comparable text.
        std::string LookOf(const std::vector<std::string>& a_masters, const std::string& a_self, const std::uint8_t* a_data, std::size_t a_size)
        {
            std::vector<std::string> fields;
            std::vector<std::string> parts;
            std::vector<std::string> tints;
            std::size_t              at = 0;
            std::uint32_t            big = 0;  // XXXX: the next subrecord's real size
            while (at + 6 <= a_size) {
                const std::string_view type(reinterpret_cast<const char*>(a_data + at), 4);
                std::uint32_t          size = U16(a_data + at + 4);
                at += 6;
                if (big) {
                    size = std::exchange(big, 0u);
                }
                if (at + size > a_size) {
                    break;
                }
                const std::uint8_t* v = a_data + at;
                at += size;
                if (type == "XXXX" && size >= 4) {
                    big = U32(v);
                } else if (type == "ACBS" && size >= 20) {
                    fields.push_back(std::format("ACBS={}/{}", U32(v) & 1, U16(v + 18) & 1));  // female, template uses traits
                } else if (type == "PNAM" && size >= 4) {
                    parts.push_back(GlobalKey(a_masters, a_self, U32(v)));
                } else if ((type == "RNAM" || type == "HCLF" || type == "FTST" || type == "WNAM" || type == "TPLT") && size >= 4) {
                    fields.push_back(std::format("{}={}", type, GlobalKey(a_masters, a_self, U32(v))));
                } else if (type == "NAM6" || type == "NAM7" || type == "QNAM" || type == "NAM9") {
                    fields.push_back(std::format("{}={}", type, Floats(v, size)));
                } else if (type == "NAMA") {
                    fields.push_back("NAMA=" + Hex(v, size));
                } else if (type == "TINI") {
                    tints.push_back("I" + Hex(v, size));
                } else if ((type == "TINC" || type == "TINV" || type == "TIAS") && !tints.empty()) {
                    tints.back() += std::format("{}{}", type[3], Hex(v, size));
                }
            }
            std::ranges::sort(fields);
            std::ranges::sort(parts);
            std::ranges::sort(tints);
            std::string out;
            for (const auto& f : fields) {
                out += f + ';';
            }
            out += "PNAM=";
            for (const auto& p : parts) {
                out += p + ',';
            }
            out += ";TINT=";
            for (const auto& t : tints) {
                out += t + ',';
            }
            return out;
        }

        // The looks of the NPC_ records in plugin a_file (from Data) whose key is in a_wanted -> a_out. False: not read.
        bool ReadNpcLooks(const std::string& a_file, const std::unordered_set<std::string>& a_wanted,
            std::unordered_map<std::string, std::string>& a_out)
        {
            std::ifstream in(PathOf("Data/" + a_file), std::ios::binary);
            std::uint8_t  head[24];
            if (!in || !in.read(reinterpret_cast<char*>(head), 24) || std::memcmp(head, "TES4", 4) != 0) {
                return false;
            }
            std::vector<std::uint8_t> tes4(U32(head + 4));
            if (!in.read(reinterpret_cast<char*>(tes4.data()), static_cast<std::streamsize>(tes4.size()))) {
                return false;
            }
            std::vector<std::string> masters;
            for (std::size_t at = 0; at + 6 <= tes4.size();) {
                const std::uint16_t size = U16(tes4.data() + at + 4);
                if (std::memcmp(tes4.data() + at, "MAST", 4) == 0 && at + 6 + size <= tes4.size()) {
                    masters.push_back(Lower(std::string(reinterpret_cast<const char*>(tes4.data() + at + 6), strnlen(reinterpret_cast<const char*>(tes4.data() + at + 6), size))));
                }
                at += 6 + static_cast<std::size_t>(size);
            }
            const auto self = Lower(a_file);
            while (in.read(reinterpret_cast<char*>(head), 24)) {
                const std::uint32_t size = U32(head + 4);
                if (std::memcmp(head, "GRUP", 4) != 0) {
                    in.seekg(size, std::ios::cur);  // a record outside any group (not expected)
                    continue;
                }
                if (size < 24) {
                    return false;
                }
                if (std::memcmp(head + 8, "NPC_", 4) != 0) {
                    in.seekg(size - 24, std::ios::cur);
                    continue;
                }
                std::vector<std::uint8_t> group(size - 24);
                if (!in.read(reinterpret_cast<char*>(group.data()), static_cast<std::streamsize>(group.size()))) {
                    return false;
                }
                std::vector<std::uint8_t> unpacked;
                for (std::size_t at = 0; at + 24 <= group.size();) {
                    const auto* rec = group.data() + at;
                    if (std::memcmp(rec, "GRUP", 4) == 0) {
                        at += std::max<std::uint32_t>(U32(rec + 4), 24);
                        continue;
                    }
                    const std::uint32_t dataSize = U32(rec + 4);
                    const std::uint32_t flags = U32(rec + 8);
                    const std::uint32_t id = U32(rec + 12);
                    const std::size_t   next = at + 24 + dataSize;
                    if (next > group.size()) {
                        break;
                    }
                    const auto key = GlobalKey(masters, self, id);
                    if (!(flags & 0x20) && a_wanted.contains(key)) {  // 0x20 = deleted
                        const std::uint8_t* data = rec + 24;
                        std::size_t         length = dataSize;
                        bool                ok = true;
                        if (flags & 0x40000) {  // compressed: real size + zlib stream
                            ok = dataSize >= 4;
                            if (ok) {
                                uLongf real = U32(data);
                                unpacked.resize(real);
                                ok = uncompress(unpacked.data(), &real, data + 4, dataSize - 4) == Z_OK;
                                data = unpacked.data();
                                length = real;
                            }
                        }
                        if (ok) {
                            a_out[key] = LookOf(masters, self, data, length);
                        }
                    }
                    at = next;
                }
                return true;  // one NPC_ group per plugin
            }
            return true;  // no NPC_ group
        }

        // One NPC record whose look is compared: its key in its own plugin and its plugins in load order.
        struct Job
        {
            RE::FormID               id = 0;
            std::string              key;
            std::vector<std::string> files;
            bool                     preset = false;  // a race's first preset
        };

        // Background thread: reads every plugin of the jobs once and fills g_addon.
        void Run(std::vector<Job> a_jobs)
        {
            const auto start = std::chrono::steady_clock::now();
            std::unordered_map<std::string, std::unordered_set<std::string>> wanted;  // plugin -> NPC keys
            for (const auto& job : a_jobs) {
                for (const auto& file : job.files) {
                    wanted[file].insert(job.key);
                }
            }
            std::unordered_map<std::string, std::unordered_map<std::string, std::string>> looks;  // plugin -> key -> look
            std::vector<std::string>                                                      failed;
            for (const auto& [file, keys] : wanted) {
                try {
                    if (!ReadNpcLooks(file, keys, looks[file])) {
                        failed.push_back(file);
                    }
                } catch (const std::exception&) {
                    failed.push_back(file);
                }
            }
            std::size_t changed = 0;
            for (const auto& job : a_jobs) {
                const std::string* before = nullptr;
                std::string        addon;
                for (const auto& file : job.files) {
                    const auto& map = looks[file];
                    const auto  it = map.find(job.key);
                    if (it == map.end()) {
                        continue;  // not read (unreadable plugin / compressed data broken): no say
                    }
                    if (before && *before != it->second) {
                        addon = file;
                    }
                    before = &it->second;
                }
                if (job.preset && before && before->find("NAM9=") == std::string::npos && before->find("NAMA=") == std::string::npos) {
                    g_noFace.insert(job.id);
                }
                if (!addon.empty()) {
                    g_addon.emplace(job.id, std::move(addon));
                    ++changed;
                }
            }
            g_ready.store(true, std::memory_order_release);
            logger::info("PluginLooks: {} NPC record(s) compared (in more than one plugin, race presets), {} plugin(s) read - {} with a look changed by a later "
                         "plugin (NPC Addon column), {} race preset(s) without a face of their own ({:.0f} ms)",
                a_jobs.size(), wanted.size(), changed, g_noFace.size(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            if (!failed.empty()) {
                std::string names;
                for (std::size_t i = 0; i < failed.size() && i < 10; ++i) {
                    names += (i ? ", " : "") + failed[i];
                }
                logger::warn("PluginLooks: {} plugin(s) could not be read - their NPC looks are not compared: {}{}", failed.size(), names,
                    failed.size() > 10 ? ", ..." : "");
            }
        }
    }

    void Start()
    {
        auto dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            return;
        }
        std::unordered_set<const RE::TESNPC*> presets;
        for (auto race : dh->GetFormArray<RE::TESRace>()) {
            for (std::size_t sex = 0; race && sex < RE::SEXES::kTotal; ++sex) {
                const auto related = race->faceRelatedData[sex];
                if (related && related->presetNPCs && !related->presetNPCs->empty()) {
                    presets.insert(related->presetNPCs->front());
                }
            }
        }
        std::vector<Job> jobs;
        for (auto npc : dh->GetFormArray<RE::TESNPC>()) {
            if (!npc || npc->GetFormID() >= 0xFF000000) {
                continue;
            }
            const auto files = npc->sourceFiles.array;
            const bool preset = presets.contains(npc);
            if (!files || files->empty() || (files->size() < 2 && !preset) || !(*files)[0]) {
                continue;
            }
            const auto origin = (*files)[0];
            const auto local = origin->IsLight() ? npc->GetFormID() & 0xFFF : npc->GetFormID() & 0xFFFFFF;
            Job        job{ npc->GetFormID(), std::format("{}:{:06X}", Lower(std::string(origin->GetFilename())), local), {}, preset };
            for (auto file : *files) {
                if (file) {
                    job.files.emplace_back(file->GetFilename());
                }
            }
            jobs.push_back(std::move(job));
        }
        std::thread([jobs = std::move(jobs)]() mutable {
            try {
                Run(std::move(jobs));
            } catch (const std::exception& e) {
                logger::error("PluginLooks: NPC looks not compared - {}", e.what());
            } catch (...) {
                logger::error("PluginLooks: NPC looks not compared - unknown error");
            }
        }).detach();
    }

    bool PresetWithoutFace(const RE::TESNPC* a_npc)
    {
        return a_npc && g_ready.load(std::memory_order_acquire) && g_noFace.contains(a_npc->GetFormID());
    }

    std::string LookAddonOf(const RE::TESNPC* a_npc)
    {
        if (!a_npc || !g_ready.load(std::memory_order_acquire)) {
            return {};
        }
        const auto it = g_addon.find(a_npc->GetFormID());
        return it != g_addon.end() ? it->second : std::string();
    }
}
