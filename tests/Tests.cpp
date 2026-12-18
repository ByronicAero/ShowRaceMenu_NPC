// Tests - checks the plugin's plain helpers (include\TextUtil.h, include\SkseLog.h) without the game. build.bat runs it after each build;
// any failed check stops the build (exit code = number of failed checks).

#include <windows.h>

#include <cstdio>

#include "TextUtil.h"
#include "SkseLog.h"

#include <sstream>

namespace
{
    int g_failed = 0;
    int g_checked = 0;

    // One check: prints the failed ones with their line.
    void Check(bool a_ok, const char* a_what, int a_line)
    {
        ++g_checked;
        if (!a_ok) {
            ++g_failed;
            std::printf("FAILED (line %d): %s\n", a_line, a_what);
        }
    }

    // Runs a_fn; true if it threw (std::system_error 1113 is what crashed Russian / Japanese games).
    template <class F>
    bool Throws(F&& a_fn)
    {
        try {
            a_fn();
        } catch (...) {
            return true;
        }
        return false;
    }

    // True on a Windows set to a Japanese / Chinese / Korean / UTF-8 code page (those hold the test names below).
    bool WideCodePage()
    {
        const UINT cp = ::GetACP();
        return cp == 932 || cp == 936 || cp == 949 || cp == 950 || cp == CP_UTF8;
    }
}

#define CHECK(x) Check((x), #x, __LINE__)

// Japanese "Whiterun guard" (the name that crashed 0.5.99) as UTF-8 bytes and as wide text.
static const char    kJapaneseUtf8[] = "\xE3\x83\x9B\xE3\x83\xAF\xE3\x82\xA4\xE3\x83\x88\xE3\x83\xA9\xE3\x83\xB3\xE8\xA1\x9B\xE5\x85\xB5";
static const wchar_t kJapaneseWide[] = L"\u30DB\u30EF\u30A4\u30C8\u30E9\u30F3\u885B\u5175";
// Russian "Lydia" as wide text (a Cyrillic preset file name crashed 0.5.10 at start).
static const wchar_t kRussianWide[] = L"\u041B\u0438\u0434\u0438\u044F";

int main()
{
    // util::Lower / Hex
    CHECK(util::Lower("AbC_Nord") == "abc_nord");
    CHECK(util::Lower("") == "");
    CHECK((util::Hex("0f87a1") == std::vector<std::uint8_t>{ 0x0F, 0x87, 0xA1 }));
    CHECK((util::Hex("E9210") == std::vector<std::uint8_t>{ 0xE9, 0x21 }));  // a last odd digit is ignored
    CHECK(util::Hex("").empty());

    // util::Fnv1a64: same text same hash, one byte changed -> another hash (LookGuard tells look versions apart)
    CHECK(util::Fnv1a64("") == 14695981039346656037ull);
    CHECK(util::Fnv1a64("a") == 0xAF63DC4C8601EC8Cull);
    CHECK(util::Fnv1a64("{\"tintInfo\":[1]}") == util::Fnv1a64("{\"tintInfo\":[1]}"));
    CHECK(util::Fnv1a64("{\"tintInfo\":[1]}") != util::Fnv1a64("{\"tintInfo\":[2]}"));

    // PathOf: never throws, keeps the letters
    CHECK(PathOf("").empty());
    CHECK(PathOf("Data/SKSE/Plugins").wstring() == L"Data/SKSE/Plugins");
    CHECK(!Throws([] { (void)PathOf(kJapaneseUtf8); }));
    CHECK(!PathOf(kJapaneseUtf8).empty());  // on code page 1252 the bytes read as Western letters (by design: same names as before)
    CHECK(!Throws([] { (void)(std::filesystem::path("Data") / PathOf(std::string(kJapaneseUtf8) + ".jslot")); }));

    // PathText: never throws, plain names unchanged
    CHECK(PathText(std::filesystem::path(L"SRMNPC_Lydia.jslot")) == "SRMNPC_Lydia.jslot");
    CHECK(PathText(std::filesystem::path()) == "");
    CHECK(!Throws([] { (void)PathText(std::filesystem::path(kRussianWide)); }));
    CHECK(!Throws([] { (void)PathText(std::filesystem::path(kJapaneseWide)); }));
    CHECK(!PathText(std::filesystem::path(kJapaneseWide)).empty());
    CHECK(WideCodePage() || Throws([] { (void)std::filesystem::path(kJapaneseWide).string(); }));  // the old way: throws here
    CHECK(PathOf(PathText(std::filesystem::path(L"Lydia_Nord.dds"))).wstring() == L"Lydia_Nord.dds");

    // PathSafe: plain text is safe, never throws
    CHECK(PathSafe("Lydia"));
    CHECK(PathSafe(""));
    CHECK(!Throws([] { (void)PathSafe(kJapaneseUtf8); }));

    // SkseLog: lines as SKSE writes them (from a real skse64.log)
    {
        const std::string head =
            "plugin LazyFollowersNG.dll (00000001 Lazy Followers NG 01050060) loaded correctly (handle 9)\n"
            "plugin msdia140.dll (00000000  00000000) no version data 0 (handle 0)\n"
            "plugin ShowRaceMenuNPC.dll (00000001 ShowRaceMenu NPC 00050880) loaded correctly (handle 17)\n"
            "plugin skee64.dll (00000001 skee 00050000) loaded correctly (handle 18)\n"
            "plugin 7 allocated 14 bytes from branch pool\n"
            "dispatch message (0) to plugin listeners\n"
            "sending message type 0 to plugin 9\n"
            "registering plugin listener for ShowRaceMenu NPC at 9 of 23\n"
            "sending message type 0 to plugin 17\n";
        // normal start: skee gets type 0, the dispatch ends (a nested dispatch inside a later message is ignored)
        std::istringstream ok(head + "sending message type 0 to plugin 18\r\nregistering plugin listener for (null) at 18 of 23\r\n"
                                     "dispatched message.\r\ndispatch message (1) to plugin listeners\r\nsending message type 1 to plugin 7\r\n"
                                     "dispatch message (0) to plugin listeners\r\nsending message type 0 to plugin 3\r\ndispatched message.\r\n");
        const auto r1 = ReadSkseStart(ok);
        CHECK(r1.readable && r1.skeeListed && r1.skeeLoaded && r1.skeeGotStart && r1.startFinished && r1.stoppedAt.empty());
        // the start-up message never came back from ShowRaceMenu NPC (handle 17), so skee never got it
        std::istringstream stuck(head);
        const auto r2 = ReadSkseStart(stuck);
        CHECK(!r2.skeeGotStart && !r2.startFinished && r2.stoppedAt == "ShowRaceMenuNPC.dll");
        // skee not loaded by SKSE
        std::istringstream old("plugin skee64.dll (00000001 skee 00040010) reported as incompatible during load\n");
        const auto r3 = ReadSkseStart(old);
        CHECK(r3.skeeListed && !r3.skeeLoaded && r3.skeeLine.find("incompatible") != std::string::npos);
        // no skee at all / not a log
        std::istringstream none("plugin cbp.dll (00000001 CBPC 00010802) loaded correctly (handle 3)\n");
        CHECK(!ReadSkseStart(none).skeeListed);
        std::istringstream empty("");
        CHECK(!ReadSkseStart(empty).readable);
    }

    // AnsiExact: the log file check
    CHECK(AnsiExact(L"C:\\Users\\Me\\Documents"));
    CHECK(AnsiExact(L""));
    CHECK(!AnsiExact(kJapaneseWide) || WideCodePage());

    std::printf("ShowRaceMenu NPC tests: %d of %d checks passed (code page %u)\n", g_checked - g_failed, g_checked, ::GetACP());
    return g_failed;
}
