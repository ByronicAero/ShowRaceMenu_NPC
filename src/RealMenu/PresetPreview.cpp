// PresetPreview - RaceMenu's preset window reads the whole file of every preset the mouse passes, only to list its mods, head parts, colours and
// sliders. A sculpted preset is 2 - 3 MB, and the game stood still for it each time. Here RaceMenu reads a small copy with just that. Loading a
// preset is not changed: it reads the real file.

#include "PresetPreview.h"
#include "Internal.h"

namespace RealMenu
{
    namespace
    {
        constexpr const char*    kOriginalReadPreset = "SRMNPC_RealReadPreset";                                 // CharGen.ReadPreset kept under this name
        constexpr const char*    kSmallCopy = "SKSE\\Plugins\\CharGen\\Exported\\SRMNPC_Switch_Preview.jslot";  // deleted at once, a leftover at the game's start
        constexpr std::uintmax_t kSmall = 64 * 1024;                                                          // files up to this are read as they are

        // The small copy's text of a preset file. Empty: read the file itself.
        const std::string& SmallTextOf(const std::filesystem::path& a_file)
        {
            struct Kept
            {
                std::uintmax_t                  size = 0;
                std::filesystem::file_time_type time;
                std::string                     text;
            };
            static std::map<std::filesystem::path, Kept> kept;  // UI thread
            static const std::string                     none;
            std::error_code                              ec, ec2;
            const auto                                   size = std::filesystem::file_size(a_file, ec);
            const auto                                   time = std::filesystem::last_write_time(a_file, ec2);
            if (ec || ec2 || size <= kSmall) {
                return none;
            }
            if (const auto it = kept.find(a_file); it != kept.end() && it->second.size == size && it->second.time == time) {
                return it->second.text;
            }
            std::ifstream in(a_file, std::ios::binary);
            std::string   text(static_cast<std::size_t>(size), '\0');
            if (!in.read(text.data(), static_cast<std::streamsize>(text.size()))) {
                return none;
            }
            if (kept.size() >= 500) {
                kept.clear();
            }
            auto& entry = kept[a_file];
            entry = { size, time, PresetPreview::Of(text).value_or(std::string()) };
            return entry.text;
        }

        // Stands in for skse.plugins.CharGen.ReadPreset(path, object, isJson) -> true on error. UI thread.
        class ReadPresetFilter : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                RE::GFxValue chargen;
                if (!a_params.movie || !a_params.movie->GetVariable(&chargen, "_global.skse.plugins.CharGen") || !chargen.IsObject()) {
                    return;
                }
                if (a_params.argCount >= 3 && a_params.args[0].IsString() && a_params.args[2].IsBool() && a_params.args[2].GetBool() &&
                    ReadSmall(chargen, a_params)) {
                    return;
                }
                chargen.Invoke(kOriginalReadPreset, a_params.retVal, a_params.args, a_params.argCount);
            }

        private:
            // False: nothing was read, the real file has to be.
            static bool ReadSmall(RE::GFxValue& a_chargen, Params& a_params)
            {
                const auto  start = std::chrono::steady_clock::now();
                const auto  file = SavedPresetPath(a_params.args[0].GetString());
                const auto& text = SmallTextOf(file);
                if (text.empty()) {
                    return false;
                }
                const auto      copy = std::filesystem::path("Data") / kSmallCopy;
                std::error_code ec;
                std::filesystem::create_directories(copy.parent_path(), ec);
                {
                    std::ofstream out(copy, std::ios::binary | std::ios::trunc);
                    if (!out.write(text.data(), static_cast<std::streamsize>(text.size())).flush()) {
                        return false;
                    }
                }
                std::vector<RE::GFxValue> args(a_params.args, a_params.args + a_params.argCount);
                a_params.movie->CreateString(&args[0], kSmallCopy);
                RE::GFxValue failed;
                const bool   called = a_chargen.Invoke(kOriginalReadPreset, &failed, args.data(), args.size());
                std::filesystem::remove(copy, ec);
                if (!called || !failed.IsBool() || failed.GetBool()) {
                    return false;
                }
                if (a_params.retVal) {
                    *a_params.retVal = failed;
                }
                static int logged = 0;
                if (logged < 40) {
                    ++logged;
                    logger::info("PresetPreview: {} listed in {:.1f} ms (a copy of {} KB)", PathText(file.filename()),
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), text.size() / 1024);
                }
                return true;
            }
        };
    }

    void WrapPresetPreview(RE::GFxMovieView* a_movie, RE::GFxValue& a_chargen)
    {
        RE::GFxValue original, fn;
        if (a_chargen.HasMember(kOriginalReadPreset) || !a_chargen.GetMember("ReadPreset", &original) || original.IsUndefined()) {
            return;
        }
        const auto handler = RE::make_gptr<ReadPresetFilter>();
        a_movie->CreateFunction(&fn, handler.get());
        a_chargen.SetMember(kOriginalReadPreset, original);
        a_chargen.SetMember("ReadPreset", fn);
    }
}
