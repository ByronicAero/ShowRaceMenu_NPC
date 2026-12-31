// Tests - checks the plugin's plain helpers (include\TextUtil.h, include\SkseLog.h) without the game. build.bat runs it after each build;
// any failed check stops the build (exit code = number of failed checks).

#include <windows.h>

#include <cstdio>

#include "TextUtil.h"
#include "SkseLog.h"
#include "EyeMatch.h"
#include "FaceSliders.h"
#include "FitsHead.h"
#include "NifHairTints.h"
#include "TabSearch.h"
#include "PartColoursCore.h"
#include "TintableImage.h"
#include "CameraEase.h"
#include "HeightFixCore.h"
#include "PlayerBonesCore.h"
#include "MoveCheckCore.h"
#include "HeadTilt.h"
#include "LookFiles.h"
#include "MaskImage.h"

#include <winioctl.h>

#include "LookPackCore.h"
#include "ColourStoreCore.h"
#include "GlobalLooksCore.h"
#include "SharePackCore.h"
#include "LookCache.h"
#include "TriMove.h"
#include "BorrowFace.h"
#include "HairShell.h"
#include "PresetPreview.h"
#include "RaceMenuOverlayOptionsCore.h"

#include <cmath>
#include <fstream>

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
    // util::NamesWord
    CHECK(util::NamesWord("Xina_Nord_UBE 2.0.jslot", "nord"));
    CHECK(util::NamesWord("XinaNordUBE", "nord"));
    CHECK(util::NamesWord("My Dark Elf 3", "darkelf"));
    CHECK(util::NamesWord("DarkElf", "darkelf"));
    CHECK(!util::NamesWord("Sorceress", "orc"));
    CHECK(!util::NamesWord("Nordica", "nord"));
    CHECK(!util::NamesWord("Alia", ""));

    // util::IsPosedBone
    CHECK(util::IsPosedBone("NPC COM [COM ]"));
    CHECK(util::IsPosedBone("NPC L Calf [LClf]"));
    CHECK(util::IsPosedBone("NPC Spine2 [Spn2]"));
    CHECK(!util::IsPosedBone("CME Neck [Neck]"));
    CHECK(!util::IsPosedBone("NPC L Breast"));
    CHECK(!util::IsPosedBone("WeaponAxe"));

    // util::DynamicNormalSource
    CHECK(util::DynamicNormalSource("[MDNM]ee0657f::0::textures\\gore\\body\\malehead_msn.dds") == "textures\\gore\\body\\malehead_msn.dds");
    CHECK(util::DynamicNormalSource("textures\\gore\\body\\malehead_msn.dds").empty());
    CHECK(util::DynamicNormalSource("[MDNM]").empty() && util::DynamicNormalSource("").empty());

    // util::WithoutAuthorFolders
    CHECK(util::WithoutAuthorFolders("c:\\program files (x86)\\steam\\skyrim special edition\\data\\textures\\bjorn\\head\\malehead.dds") ==
          "textures\\bjorn\\head\\malehead.dds");
    CHECK(util::WithoutAuthorFolders("E:/Games/Skyrim/Data/Textures/!UBE/MSN/Eye_D.dds") == "Textures/!UBE/MSN/Eye_D.dds");
    CHECK(util::WithoutAuthorFolders("D:\\My Mod\\textures\\a\\b.dds") == "textures\\a\\b.dds");
    CHECK(util::WithoutAuthorFolders("D:\\textures\\work\\data\\textures\\a\\textures\\b.dds") == "textures\\a\\textures\\b.dds");
    CHECK(util::WithoutAuthorFolders("\\\\pc\\share\\data\\textures\\a.dds") == "textures\\a.dds");
    CHECK(util::WithoutAuthorFolders("D:\\work\\a.dds") == "D:\\work\\a.dds");  // no textures folder: left alone
    CHECK(util::WithoutAuthorFolders("data\\TEXTURES\\Actors\\a.dds") == "data\\TEXTURES\\Actors\\a.dds");
    CHECK(util::WithoutAuthorFolders("\\textures\\a.dds") == "\\textures\\a.dds");
    CHECK(util::WithoutAuthorFolders("!UBE\\MSN\\textures\\a.dds") == "!UBE\\MSN\\textures\\a.dds");
    CHECK(util::WithoutAuthorFolders("").empty());

    // util::IsOSkinPath
    CHECK(util::IsOSkinPath("textures\\OSkin\\Pack A\\female\\femalehead.dds"));
    CHECK(util::IsOSkinPath("Data/Textures/oskin/x/femalehead_msn.dds"));
    CHECK(util::IsOSkinPath("OSkin\\x\\y.dds"));
    CHECK(!util::IsOSkinPath("textures\\actors\\character\\female\\femalehead.dds"));
    CHECK(!util::IsOSkinPath("textures\\actors\\character\\oskin\\femalehead.dds"));
    CHECK(!util::IsOSkinPath("-"));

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

    // PackNumbers / UnpackNumbers: a face shape in a preset file
    {
        const std::vector<float> shape{ 1.2345f, -120.33f, 0.0f, -0.00004f, 8.27f };
        const auto               text = util::PackNumbers(shape);
        CHECK(text == "12345 -1203300 0 0 82700");
        const auto back = util::UnpackNumbers(text);
        bool       same = back.size() == shape.size();
        for (std::size_t i = 0; same && i < back.size(); ++i) {
            same = std::fabs(back[i] - shape[i]) < 0.0001f;
        }
        CHECK(same);
        CHECK(util::UnpackNumbers("").empty());
        CHECK(util::UnpackNumbers("12 x 3").empty());
        CHECK(util::UnpackNumbers("12  3").empty());
        CHECK(util::UnpackNumbers("12 ").empty());
    }

    // EyeMatch: the same eye mesh moved / resized by face sliders is still found; another vertex order or count is not
    {
        std::vector<EyeMatch::Point> eyes, lower, bigger, mixed;
        for (int i = 0; i < 176; ++i) {
            const float side = i < 88 ? -2.6f : 2.6f, a = static_cast<float>(i % 88) * 0.7f, r = 0.4f + 0.01f * static_cast<float>(i % 88);
            const EyeMatch::Point p{ side + r * std::cos(a), 8.0f + 0.3f * std::sin(a * 0.5f), 3.3f + r * std::sin(a) };
            eyes.push_back(p);
            lower.push_back({ p[0], p[1] + 0.1f, p[2] - 0.43f });
            bigger.push_back({ side + (p[0] - side) * 1.3f, p[1], 3.3f + (p[2] - 3.3f) * 1.3f + 0.4f });
        }
        for (int i = 0; i < 176; ++i) {
            mixed.push_back(eyes[static_cast<std::size_t>(i / 88 * 88 + (i % 88 * 37) % 88)]);
        }
        CHECK(EyeMatch::SameMesh(eyes, eyes) && EyeMatch::SameMesh(eyes, lower) && EyeMatch::SameMesh(eyes, bigger));
        CHECK(!EyeMatch::SameMesh(eyes, mixed));
        // another mesh: the smooth move is right where it was measured, and a shifted eye keeps its form
        std::vector<EyeMatch::Point> moves;
        for (const auto& p : eyes) {
            const float in = p[0] < 0.0f ? 1.0f : -1.0f;
            moves.push_back({ in * 0.2f, 0.1f + 0.05f * (p[2] - 3.3f), -0.4f + 0.1f * (p[2] - 3.3f) });
        }
        const auto  fields = EyeMatch::Fit(eyes, moves);
        float       off = 0.0f, bend = 0.0f;
        const auto  at0 = fields[0].At(eyes[0]), shifted0 = fields[0].At(lower[0]);
        for (std::size_t i = 0; i < 176; ++i) {
            const auto a = fields[i / 88].At(eyes[i]), b = fields[i / 88].At(lower[i]);
            for (std::size_t k = 0; k < 3; ++k) {
                off = std::max(off, std::abs(a[k] - moves[i][k]));
                bend = i < 88 ? std::max(bend, std::abs((b[k] - a[k]) - (shifted0[k] - at0[k]))) : bend;
            }
        }
        CHECK(off < 0.03f && bend < 0.001f);
        const auto far0 = fields[0].At({ -2.6f, 8.0f, 40.0f });
        CHECK(far0[0] == 0.0f && far0[2] == 0.0f && !EyeMatch::Fit({}, {})[0].set);
        lower.pop_back();
        CHECK(!EyeMatch::SameMesh(eyes, lower) && !EyeMatch::SameMesh({}, {}));
    }

    // LookFiles: names, paths, and the move of older look files into the own folders (in a temporary folder)
    {
        namespace fs = std::filesystem;
        using namespace LookFiles;
        const std::string cubbi = "SRMNPC_Cubbi~2_Cubbi Follower.esp_00080A", old = "SRMNPC_Sven_Skyrim.esm_013BB1", stuck = "SRMNPC_Aela_Skyrim.esm_01A696";
        CHECK(IsOwn(cubbi) && !IsOwn("Ciel") && !IsOwn("SRMNPC_Switch_00000014_00013746_M") && !IsOwn("SRMNPC_Undo_FE18F80C_3") && !IsOwn("SRMNPC_Cubbi FE18F80A Clean"));
        CHECK(Jslot(cubbi) == fs::path("Data/SKSE/Plugins/CharGen/Exported/SRMNPC_Cubbi~2_Cubbi Follower.esp_00080A.jslot"));
        CHECK(SkeeName(cubbi) == cubbi);
        CHECK(HasOwnSuffix(cubbi) && HasOwnSuffix(old) && !HasOwnSuffix("Ciel_Erin _CBBE 3BA") && !HasOwnSuffix("Vicky_Nord_UBE 2.0"));
        std::error_code ec;
        const auto      before = fs::current_path();
        const auto      root = fs::temp_directory_path() / ("srmnpc_test_" + std::to_string(::GetCurrentProcessId()));
        auto            put = [](const fs::path& a_file, const char* a_text) {
            fs::create_directories(a_file.parent_path());
            std::ofstream(a_file, std::ios::binary) << a_text;
        };
        auto get = [](const fs::path& a_file) {
            std::ifstream in(a_file, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), {});
        };
        fs::create_directories(root);
        fs::current_path(root);
        for (const auto& n : { cubbi, old, stuck, std::string("Ciel"), std::string("SRMNPC_Switch_00000014_00013746_M") }) {
            put(fs::path(kOldLooks) / (n + ".jslot"), ("look " + n).c_str());
            put(fs::path(kOldColours) / (n + ".dds"), ("colours " + n).c_str());
        }
        put(fs::path(kOldLooks) / "SRMNPC_Ciel.race.bak", "bak");
        put(fs::path(kOldCopies) / "SRMNPC_Cubbi_5.dds", "copy");
        put(fs::path(kNewLooks) / "Aela_Skyrim.esm_01A696.jslot", "another file");  // in the way: that look stays
        put(fs::path(kOldLooks) / "SRMNPC_Ciel.jslot.bak", "original look");
        put(fs::path(kOldColours) / "SRMNPC_Ciel.dds.bak", "original colours");
        put(fs::path(kErinPresets) / "Ciel_Erin.ini", "erin");
        put(fs::path(kErinPresets) / "SRMNPC_Ciel_Erin.ini.bak", "original erin");
        put(fs::path(kOldLooks) / (old + ".jslot.bak"), "own leftover");  // of an own look: no original of a preset
        CHECK(BackedUp().size() == 3 && Backup(fs::path(kOldLooks) / "Ciel.race") == fs::path(kOldLooks) / "SRMNPC_Ciel.race.bak");
        CHECK(Names().size() == 3);
        int moved = 0, stayed = 0;
        UseOwnFolders([&](const std::string&, bool a_ok) { ++(a_ok ? moved : stayed); });
        CHECK(moved == 2 + 4 && stayed == 1);
        CHECK(get(Backup(fs::path(kOldLooks) / "Ciel.race")) == "bak" && Backup(fs::path(kOldLooks) / "Ciel.race") == fs::path(kBackups) / "Ciel.race.bak");
        CHECK(get(Backup(fs::path(kOldLooks) / "Ciel.jslot")) == "original look" && get(Backup(fs::path(kOldColours) / "Ciel.dds")) == "original colours");
        CHECK(get(Backup(fs::path(kErinPresets) / "Ciel_Erin.ini")) == "original erin" && !fs::exists(fs::path(kErinPresets) / "SRMNPC_Ciel_Erin.ini.bak"));
        CHECK((BackedUp() == std::vector<std::string>{ std::string(kOldLooks) + "/Ciel.jslot", std::string(kErinPresets) + "/Ciel_Erin.ini",
                                 std::string(kOldColours) + "/Ciel.dds" }));
        CHECK(get(fs::path(kNewLooks) / "Cubbi~2_Cubbi Follower.esp_00080A.jslot") == "look " + cubbi);
        CHECK(get(Dds(cubbi)) == "colours " + cubbi && Dds(cubbi) == fs::path(kNewColours) / "Cubbi~2_Cubbi Follower.esp_00080A.dds");
        CHECK(!fs::exists(fs::path(kOldLooks) / (cubbi + ".jslot")) && !fs::exists(fs::path(kOldColours) / (old + ".dds")));
        CHECK(get(Jslot(stuck)) == "look " + stuck && get(Dds(stuck)) == "colours " + stuck && SkeeName(stuck) == stuck);  // both files still together
        CHECK(get(fs::path(kNewLooks) / "Aela_Skyrim.esm_01A696.jslot") == "another file");
        CHECK(get(Jslot("Ciel")) == "look Ciel" && !fs::exists(fs::path(kOldLooks) / "SRMNPC_Ciel.race.bak"));  // a follower's preset is not touched
        CHECK(fs::exists(fs::path(kOldLooks) / "SRMNPC_Switch_00000014_00013746_M.jslot") && !fs::exists(kOldCopies));
        const auto names = Names();
        CHECK(names.size() == 3 && std::ranges::find(names, cubbi) != names.end() && std::ranges::find(names, stuck) != names.end());
        CHECK(Names(true).size() == 3);
        CHECK(SkeeName(cubbi) == "..\\ShowRaceMenuNPC\\Cubbi~2_Cubbi Follower.esp_00080A");
        CHECK(GameDds(cubbi) == "Textures\\CharGen\\Exported\\..\\ShowRaceMenuNPC\\Cubbi~2_Cubbi Follower.esp_00080A.dds");
        CHECK(!IsCopy(util::Lower(GameDds(cubbi))) && IsCopy("textures\\chargen\\showracemenunpc\\temp\\cubbi_1.dds"));
        // a save from before the move, one from after it, and files that are no looks of this mod
        CHECK(Current("Data/Textures/CharGen/Exported/" + cubbi + ".dds") == "Data/Textures/CharGen/ShowRaceMenuNPC/Cubbi~2_Cubbi Follower.esp_00080A.dds");
        CHECK(Current(Text(Jslot(cubbi))) == Text(Jslot(cubbi)));
        CHECK(Current("Data/SKSE/Plugins/CharGen/Exported/ShowRaceMenu_Sven_Skyrim.esm_013BB1.jslot") == Text(Jslot(old)));
        CHECK(Current("Data/SKSE/Plugins/CharGen/Exported/Ciel.jslot") == "Data/SKSE/Plugins/CharGen/Exported/Ciel.jslot");
        put(fs::path(kNewLooks) / "SRMNPC_Cubbi~1_Cubbi Follower.esp_00080A.jslot.later", "x");
        CHECK(SetAside().size() == 1 && Names().size() == 3);
        moved = 0;
        fs::remove(fs::path(kNewLooks) / "Aela_Skyrim.esm_01A696.jslot", ec);
        UseOwnFolders([&](const std::string&, bool a_ok) { moved += a_ok; });  // the next game start: only the one left
        CHECK(moved == 1 && Names().size() == 3 && InOwnFolder(stuck));
        // looks an older save takes away: a copy each, the same one only once, the newest kKeepRemoved stay
        auto count = [] { return std::distance(fs::directory_iterator(kRemoved), fs::directory_iterator()); };
        put("tmp/new.jslot", "look A");
        CHECK(KeepRemoved("tmp/new.jslot", "SRMNPC_Cubbi~3_Cubbi Follower.esp_00080A.jslot.later") && count() == 1);
        CHECK(!KeepRemoved("tmp/new.jslot", "Cubbi~3_Cubbi Follower.esp_00080A.jslot") && count() == 1);
        CHECK(get(fs::directory_iterator(kRemoved)->path()) == "look A");
        CHECK(PathText(fs::directory_iterator(kRemoved)->path().filename()).starts_with("Cubbi~3_Cubbi Follower.esp_00080A 2"));
        CHECK(!KeepRemoved("tmp/new.jslot", "SRMNPC_Cubbi~3_Cubbi Follower.esp_00080A.dds.later") && !KeepRemoved("not there", "x.jslot"));
        for (int i = 0; i < 30; ++i) {
            put("tmp/new.jslot", ("look " + std::to_string(i)).c_str());
            CHECK(KeepRemoved("tmp/new.jslot", "Cubbi~3_Cubbi Follower.esp_00080A.jslot"));
        }
        CHECK(count() == static_cast<std::ptrdiff_t>(kKeepRemoved) && !KeepRemoved("tmp/new.jslot", "Cubbi~3_Cubbi Follower.esp_00080A.jslot"));
        CHECK(Names().size() == 3 && BackedUp().size() == 3);  // the copies are no looks in use and no originals
        // short names: the .jslot tells the plugin
        const std::string made = "{\"a\":1,\"srmnpcMadeFor\":{\"file\":\"Cubbi Follower.esp\",\"id\":2058,\"winner\":\"abcd_cubbi.esp\"}}";
        const std::string owned = "{ \"srmnpcOwner\" : \"Skyrim.esm|013BB1\" }";
        CHECK(OwnerSuffix(made) == "_Cubbi Follower.esp_00080A" && OwnerSuffix(owned) == "_Skyrim.esm_013BB1" && OwnerSuffix("{}").empty() && OwnerSuffix("").empty());
        const fs::path looks = kNewLooks, tints = kNewColours;
        put(looks / "Cubbi~2_Cubbi Follower.esp_00080A.jslot", made.c_str());
        put(looks / "Sven_Skyrim.esm_013BB1.jslot", owned.c_str());
        put(looks / "Cubbi~2_Other_Mod.esp_00080A.jslot", "{\"srmnpcOwner\":\"Other_Mod.esp|00080A\"}");  // same name + ID, another plugin
        UseOwnFolders([](const std::string&, bool) {});
        const std::string twin = "SRMNPC_Cubbi~2_Other_Mod.esp_00080A";
        CHECK(Jslot(old) == looks / "Sven_013BB1.jslot" && Dds(old) == tints / "Sven_013BB1.dds" && get(Jslot(old)) == owned && get(Dds(old)) == "colours " + old);
        CHECK((Stem(cubbi) == "Cubbi~2_00080A") != (Stem(twin) == "Cubbi~2_00080A"));  // one of them keeps the plugin
        CHECK(get(Jslot(cubbi)) == made && get(Dds(cubbi)) == "colours " + cubbi && fs::exists(Jslot(twin)) && !fs::exists(looks / "Sven_Skyrim.esm_013BB1.jslot"));
        CHECK(Stem(stuck) == "Aela_Skyrim.esm_01A696" && get(Jslot(stuck)) == "look " + stuck);  // no owner in it: long name
        fs::remove(Jslot(twin), ec);
        UseOwnFolders([](const std::string&, bool) {});  // the next game starts
        UseOwnFolders([](const std::string&, bool) {});
        CHECK(Stem(cubbi) == "Cubbi~2_00080A" && get(Jslot(cubbi)) == made && get(Dds(cubbi)) == "colours " + cubbi && Names().size() == 3 && Names(true).size() == 3);
        CHECK(SkeeName(cubbi) == "..\\ShowRaceMenuNPC\\Cubbi~2_00080A");
        // saves: always the long name; a look put back from one gets its short name, also when its file is gone
        const auto inSave = "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Cubbi~2_Cubbi Follower.esp_00080A.jslot";
        CHECK(InSave(Text(Jslot(cubbi))) == inSave && InSave("Data/SKSE/Plugins/CharGen/Exported/Ciel.jslot") == "Data/SKSE/Plugins/CharGen/Exported/Ciel.jslot");
        fs::remove(Jslot(cubbi), ec);
        fs::remove(Dds(cubbi), ec);
        UseOwnFolders([](const std::string&, bool) {});
        const auto back = FromSave({ { "Data/Textures/CharGen/Exported/" + cubbi + ".dds", "c" }, { inSave, made }, { "Data/SKSE/Plugins/CharGen/Exported/Ciel.jslot", "x" },
            { "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Lydia_Skyrim.esm_0A2C8E.jslot", "{}" }, { "Data/SKSE/Plugins/CharGen/Exported/ShowRaceMenu_Sven_Skyrim.esm_013BB1.jslot", owned } });
        CHECK(back.size() == 5 && back.contains("Data/Textures/CharGen/ShowRaceMenuNPC/Cubbi~2_00080A.dds") && back.contains("Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Cubbi~2_00080A.jslot"));
        CHECK(back.contains("Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Lydia_Skyrim.esm_0A2C8E.jslot") && back.contains("Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Sven_013BB1.jslot") &&
              back.contains("Data/SKSE/Plugins/CharGen/Exported/Ciel.jslot"));
        put(looks / "Nobody_00080A.jslot", "{}");  // not known whose: never used
        std::string any;
        CHECK(NameOf(Text(looks / "Nobody_00080A.jslot"), any).empty());
        g_own = false;
        CHECK(Current("Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Cubbi~2_Cubbi Follower.esp_00080A.jslot") == "Data/SKSE/Plugins/CharGen/Exported/" + cubbi + ".jslot");
        fs::current_path(before);
        fs::remove_all(root, ec);
    }

    // MaskImage: a mask from a .dds, and a part drawn again gives the same image as everything drawn again
    {
        using namespace MaskImage;
        constexpr std::size_t kSize = 200;  // not a multiple of the 64-row strips
        std::uint32_t         seed = 12345;
        const auto            random = [&seed](std::uint32_t a_below) { return (seed = seed * 1664525u + 1013904223u) / 65536u % a_below; };
        DirectX::ScratchImage image;
        CHECK(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, kSize, kSize, 1, 1)));
        const auto* im = image.GetImage(0, 0, 0);
        std::memset(im->pixels, 0, im->slicePitch);
        for (std::size_t y = 70; y < 150; ++y) {
            for (std::size_t x = 30; x < 90; ++x) {
                im->pixels[y * im->rowPitch + x * 4] = static_cast<std::uint8_t>(1 + random(255));
            }
        }
        DirectX::Blob file;
        CHECK(SUCCEEDED(DirectX::SaveToDDSMemory(*im, DirectX::DDS_FLAGS_NONE, file)));
        const auto* bytes = static_cast<const std::uint8_t*>(file.GetBufferPointer());
        const auto  mask = FromDds(bytes, file.GetBufferSize(), kSize, kSize);
        bool        same = mask && mask->red.size() == kSize * kSize;
        for (std::size_t i = 0; same && i < kSize * kSize; ++i) {
            same = mask->red[i] == im->pixels[i / kSize * im->rowPitch + i % kSize * 4];
        }
        CHECK(same);
        CHECK(mask && mask->used.x0 == 30 && mask->used.x1 == 90 && mask->used.y0 == 70 && mask->used.y1 == 150);
        const auto larger = FromDds(bytes, file.GetBufferSize(), kSize * 2, kSize * 2);
        CHECK(larger && larger->red.size() == kSize * kSize * 4 && larger->used.x0 >= 58 && larger->used.x1 <= 182 && larger->used.y0 >= 138 && larger->used.y1 <= 302);
        CHECK(!FromDds(bytes, 60, kSize, kSize));  // a broken file

        std::vector<float> base(kSize * kSize * 3);
        for (auto& v : base) {
            v = static_cast<float>(random(256)) / 255.0f;
        }
        std::vector<std::shared_ptr<const Mask>> masks;
        for (int n = 0; n < 6; ++n) {
            auto       m = std::make_shared<Mask>();
            const auto x0 = random(150), y0 = random(150);
            m->red.assign(kSize * kSize, 0);
            for (std::size_t y = y0; n && y < y0 + 40; ++y) {  // the first one is empty
                for (std::size_t x = x0; x < x0 + 40; ++x) {
                    m->red[y * kSize + x] = static_cast<std::uint8_t>(random(256));
                }
            }
            m->used = UsedRect(m->red, kSize, kSize);
            masks.push_back(m);
        }
        CHECK(masks[0]->used.Empty());
        std::vector<Op>           ops, before;
        std::vector<std::uint8_t> part(kSize * kSize * 4), full(kSize * kSize * 4);
        Draw(base, ops, kSize, { 0, 0, kSize, kSize }, false, part);
        bool equal = true;
        for (int step = 0; step < 300; ++step) {  // layers added, taken off, changed in random order
            before = ops;
            const auto what = random(3);
            const Op   op{ masks[random(6)], random(4) == 0, { random(256) / 255.0f, random(256) / 255.0f, random(256) / 255.0f },
                { random(256) / 255.0f, 0.0f, 0.5f }, random(256) / 255.0f };
            if (what == 0 || ops.empty()) {
                ops.insert(ops.begin() + random(static_cast<std::uint32_t>(ops.size()) + 1), op);
            } else if (what == 1) {
                ops.erase(ops.begin() + random(static_cast<std::uint32_t>(ops.size())));
            } else {
                ops[random(static_cast<std::uint32_t>(ops.size()))] = op;
            }
            Draw(base, ops, kSize, ChangedRect(before, ops), false, part);
            Draw(base, ops, kSize, { 0, 0, kSize, kSize }, false, full);
            equal = equal && part == full;
        }
        CHECK(equal);
        CHECK(ChangedRect(ops, ops).Empty());
    }

    // LookPackCore: face colours smaller, Windows' file compression
    {
        using namespace DirectX;
        const auto dds = [](std::size_t a_size, auto&& a_color) {
            ScratchImage image;
            image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, a_size, a_size, 1, 1);
            for (std::size_t y = 0; y < a_size; ++y) {
                auto row = image.GetPixels() + y * image.GetImage(0, 0, 0)->rowPitch;
                for (std::size_t x = 0; x < a_size * 4; ++x) {
                    row[x] = a_color(x / 4, y);
                }
            }
            return image;
        };
        const auto file = [](const ScratchImage& a_image) {
            Blob blob;
            SaveToDDSMemory(*a_image.GetImage(0, 0, 0), DDS_FLAGS_NONE, blob);
            const auto bytes = static_cast<const char*>(blob.GetBufferPointer());
            return std::vector<char>(bytes, bytes + blob.GetBufferSize());
        };
        // soft colours: half as wide, noted, not done twice
        const auto        soft = file(dds(4096, [](std::size_t a_x, std::size_t a_y) { return static_cast<std::uint8_t>((a_x + a_y) / 33); }));
        std::vector<char> packed, again;
        std::string       why;
        CHECK(LookPack::ToBC7(soft, 8, packed, why));
        TexMetadata meta{};
        CHECK(SUCCEEDED(GetMetadataFromDDSMemory(reinterpret_cast<const std::uint8_t*>(packed.data()), packed.size(), DDS_FLAGS_NONE, meta)));
        CHECK(meta.width == 2048 && meta.height == 2048 && meta.format == DXGI_FORMAT_BC7_UNORM);
        CHECK(LookPack::MadeFrom(packed.data(), packed.size()) == LookPack::FileId(soft.data(), soft.size()));
        CHECK(LookPack::MadeFrom(soft.data(), soft.size()) == 0);
        CHECK(!LookPack::ToBC7(packed, 8, again, why));
        // thin lines (lashes) in one spot: a visible loss
        const auto   lashes = dds(4096, [](std::size_t a_x, std::size_t a_y) {
            return static_cast<std::uint8_t>(a_x > 1300 && a_x < 1400 && a_y > 1500 && a_y < 1540 && a_x % 2 ? 0 : 200);
        });
        ScratchImage half;
        CHECK(LookPack::Halve(*lashes.GetImage(0, 0, 0), half));
        CHECK(!LookPack::LossOf(*lashes.GetImage(0, 0, 0), *half.GetImage(0, 0, 0)).Small());
        // compressed on the drive: the same bytes, and it can be written again
        const auto path = std::filesystem::temp_directory_path() / "ShowRaceMenuNPC_test.dds";
        const auto write = [&](const std::vector<char>& a_data) {
            std::ofstream s(path, std::ios::binary | std::ios::trunc);
            s.write(a_data.data(), static_cast<std::streamsize>(a_data.size()));
        };
        const auto read = [&]() {
            std::ifstream s(path, std::ios::binary);
            return std::vector<char>(std::istreambuf_iterator<char>(s), {});
        };
        write(packed);
        bool done = false;
        LookPack::CompressStrong(path.c_str(), done);  // may be off on this drive: the contents count
        CHECK(read() == packed);
        LookPack::CompressStrong(path.c_str(), done);
        CHECK(!done || read() == packed);
        packed.resize(packed.size() / 2);
        write(packed);
        CHECK(read() == packed);
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }

    // ColourStoreCore: numbers of contents, a save's names, what may be deleted
    {
        namespace fs = std::filesystem;
        std::string a(100003, 'x'), b = a;
        b[99999] = 'y';
        const auto id = ColourStore::ContentId(a.data(), a.size());
        CHECK(id == ColourStore::ContentId(std::string(a).data(), a.size()));
        CHECK(id != ColourStore::ContentId(b.data(), b.size()));
        CHECK(id != ColourStore::ContentId(a.data(), a.size() - 1));
        std::set<std::uint64_t> ids;
        for (std::size_t i = 0; i < 4000; ++i) {  // one byte different each time
            auto one = a;
            one[i * 25] = 'z';
            ids.insert(ColourStore::ContentId(one.data(), one.size()));
        }
        CHECK(ids.size() == 4000);
        CHECK(ColourStore::IdOfName(ColourStore::FileName(id)) == id);
        CHECK(ColourStore::IdOfName("Cubbi_00080A.dds") == 0);
        CHECK(ColourStore::IdOfName("saves.json") == 0);
        const auto key = ColourStore::FolderKey("c:\\users\\somebody\\documents\\my games\\skyrim special edition\\saves");
        CHECK(key.size() == 16 && key.find_first_not_of("0123456789abcdef") == std::string::npos);
        CHECK(ColourStore::FolderKey(key) == key);
        CHECK(key != ColourStore::FolderKey("c:\\users\\somebody\\documents\\my games\\skyrim special edition\\__mo_saves"));

        const auto folder = fs::temp_directory_path() / "ShowRaceMenuNPC_test_saves";
        fs::remove_all(folder);
        fs::create_directories(folder / "store");
        // a .skse as SKSE writes it: another plugin's part, then ours with a normal record and a face colour record
        const auto skse = [&](const char* a_name, std::uint64_t a_id, std::size_t a_cut) {
            std::string out;
            const auto  u32 = [&out](std::uint32_t a_v) { out.append(reinterpret_cast<const char*>(&a_v), 4); };
            const std::string path = "Data/Textures/x.dds";
            const auto        record = static_cast<std::uint32_t>(4 + path.size() + 16);
            out += "SKSE";
            for (const std::uint32_t v : { 1u, 2u, 3u, 2u, 0x41414141u, 1u, 17u, 7u, 1u, 5u }) {
                u32(v);
            }
            out += "PREFx";
            for (const std::uint32_t v : { std::uint32_t('SRMN'), 2u, 12u + 3u + 12u + record, std::uint32_t('PFIL'), 1u, 3u }) {
                u32(v);
            }
            out += "abc";
            for (const std::uint32_t v : { ColourStore::kReferenceRecord, 1u, record, static_cast<std::uint32_t>(path.size()) }) {
                u32(v);
            }
            out += path;
            const std::uint64_t size = 16;
            out.append(reinterpret_cast<const char*>(&a_id), 8).append(reinterpret_cast<const char*>(&size), 8);
            out.resize(out.size() - a_cut);
            std::ofstream(folder / a_name, std::ios::binary) << out;
        };
        const auto stored = [&](std::uint64_t a_id, int a_daysOld) {
            const auto file = folder / "store" / ColourStore::FileName(a_id);
            std::ofstream(file) << "x";
            fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(24 * a_daysOld));
        };
        skse("a.skse", 11, 0);
        skse("b.skse", 22, 0);
        std::set<std::uint64_t> used;
        std::size_t             saves = 0;
        CHECK(ColourStore::IdsInFolder(folder, 'SRMN', used, saves) && saves == 2);
        CHECK(used == (std::set<std::uint64_t>{ 11, 22 }));
        stored(11, 100);
        stored(33, 100);
        stored(44, 5);
        std::ofstream(folder / "store" / "saves.json") << "{}";
        CHECK(ColourStore::DeleteUnused(folder / "store", used, std::chrono::hours(24 * 30)) == 1);
        CHECK(fs::exists(folder / "store" / ColourStore::FileName(11)) && !fs::exists(folder / "store" / ColourStore::FileName(33)));
        CHECK(fs::exists(folder / "store" / ColourStore::FileName(44)) && fs::exists(folder / "store" / "saves.json"));
        CHECK(ColourStore::DeleteUnused(folder / "store", used, std::chrono::hours(0)) == 1);
        skse("c.skse", 55, 9);  // cut off: nothing may be deleted
        CHECK(!ColourStore::IdsInFolder(folder, 'SRMN', used, saves));
        fs::remove_all(folder);
    }

    // GlobalLooksCore: which looks of a save are used
    {
        using namespace GlobalLooks;
        const bool own = LookFiles::g_own;
        LookFiles::g_own = true;
        const auto look = [](const char* a_owner, int a_n) {
            return std::format("{{\"headParts\":[{}],\"bodyMorphs\":[],\"srmnpcOwner\":\"{}\"}}", a_n, a_owner);
        };
        const auto jslot = [](const std::string& a_name) { return std::string(LookFiles::kNewLooks) + "/" + a_name.substr(7) + ".jslot"; };
        const auto dds = [](const std::string& a_name) { return std::string(LookFiles::kNewColours) + "/" + a_name.substr(7) + ".dds"; };
        const std::string angi3 = "SRMNPC_Angi~3_Skyrim.esm_0CAB2F", angi5 = "SRMNPC_Angi~5_Skyrim.esm_0CAB2F";
        const std::string cubbi = "SRMNPC_Cubbi_My_Cubbi.esp_00080A", cubbi2 = "SRMNPC_Cubbi~2_My_Cubbi.esp_00080A";
        const auto        angi = look("Skyrim.esm|0CAB2F", 3), cub = look("My_Cubbi.esp|00080A", 1);
        CHECK(OwnerOf(angi3, "") == "_skyrim.esm_0cab2f");
        CHECK(OwnerOf(cubbi, "").empty() && OwnerOf(cubbi, cub) == "_my_cubbi.esp_00080a");
        CHECK(SameNpc(cubbi, "", cubbi2, OwnerOf(cubbi2, "")) && !SameNpc(cubbi2, OwnerOf(cubbi2, ""), angi3, OwnerOf(angi3, "")));

        const std::map<std::string, std::string> save{ { jslot(angi3), angi }, { "Data/SKSE/Plugins/CharGen/Exported/Vicky.jslot", "{}" } };
        const std::vector<std::string>           named{ dds(angi3) };
        // a newer look on the drive: the save's is not used, its body has to come from the file
        auto plan = MakePlan(save, named, { { angi5, look("Skyrim.esm|0CAB2F", 5), true } }, {});
        CHECK(plan.skip == (std::set<std::string>{ jslot(angi3), dds(angi3) }) && plan.aside.empty() && plan.other == std::set<std::string>{ angi5 });
        // the same one: nothing to do for its body, also when a note was added to the file since
        plan = MakePlan(save, named, { { angi3, angi, true } }, {});
        CHECK(plan.skip.size() == 2 && plan.other.empty());
        plan = MakePlan(save, named, { { angi3, angi.substr(0, angi.size() - 1) + ",\"srmnpcMadeFor\":1}", true } }, {});
        CHECK(plan.other.empty());
        // same name, another look (the NPC was reset and edited again)
        plan = MakePlan(save, named, { { angi3, look("Skyrim.esm|0CAB2F", 9), true } }, {});
        CHECK(plan.skip.size() == 2 && plan.other == std::set<std::string>{ angi3 });
        // none on the drive, or only another NPC's: the save's comes back, the other NPC's stays
        plan = MakePlan(save, named, {}, {});
        CHECK(plan.skip.empty() && plan.aside.empty() && plan.other.empty());
        plan = MakePlan(save, named, { { cubbi, cub, true } }, {});
        CHECK(plan.skip.empty() && plan.aside.empty() && plan.other == std::set<std::string>{ cubbi });
        // half a look on the drive: the save's whole one instead
        plan = MakePlan(save, named, { { angi5, angi, false } }, {});
        CHECK(plan.skip.empty() && plan.aside == std::set<std::string>{ angi5 } && plan.other.empty());
        // reset since: the save's file comes back (Reset NPC needs it), a leftover the save does not have goes
        const std::set<std::string> resets{ "_skyrim.esm_0cab2f" };
        CHECK(WasReset(angi5, resets) && !WasReset(cubbi, resets) && !WasReset("", resets));
        plan = MakePlan(save, named, {}, resets);
        CHECK(plan.skip.empty() && plan.aside.empty());
        plan = MakePlan(save, named, { { angi5, angi, true } }, resets);
        CHECK(plan.skip.empty() && plan.aside == std::set<std::string>{ angi5 } && plan.other.empty());
        plan = MakePlan({}, {}, { { angi3, angi, true }, { cubbi, cub, true } }, resets);
        CHECK(plan.aside == std::set<std::string>{ angi3 } && plan.other == std::set<std::string>{ cubbi });
        // the oldest saves' names
        std::string ext;
        CHECK(NameInSave("Data/SKSE/Plugins/CharGen/Exported/ShowRaceMenu_Angi_Skyrim.esm_0CAB2F.jslot", ext) == "SRMNPC_Angi_Skyrim.esm_0CAB2F");
        CHECK(NameInSave("Data/SKSE/Plugins/CharGen/Exported/Vicky.jslot", ext).empty());
        LookFiles::g_own = own;

        // what of an edited NPC's record stays out of a save
        using P = std::pair<std::uint32_t, bool>;
        const P nord{ 0x13746, true }, argonian{ 0x13740, true }, argonianMale{ 0x13740, false }, wolf{ 0xCDD84, true };
        CHECK(CleanFor(argonian, argonian, nord).dropRace && !CleanFor(argonian, argonian, nord).flipSex);
        CHECK(CleanFor(argonianMale, argonianMale, nord).dropRace && CleanFor(argonianMale, argonianMale, nord).flipSex);
        CHECK(CleanFor(nord, argonian, nord).dropRace);   // its look is not on yet
        CHECK(!CleanFor(wolf, argonian, nord).dropRace);  // the game's own change
        // Erin 1, High Elf 2, Nord 3
        CHECK(RaceFor(1, 2, 1).race == 2 && RaceFor(1, 2, 1).original == 0);
        CHECK(RaceFor(2, 2, 1).race == 2 && RaceFor(2, 2, 1).original == 1);  // the slot had the edited race
        CHECK(RaceFor(3, 2, 1).race == 0 && RaceFor(3, 2, 1).original == 0);  // another race picked in Lazy Followers NG
        CHECK(RaceFor(1, 1, 1).race == 1 && RaceFor(1, 1, 1).original == 0 && RaceFor(1, 0, 1).race == 0 && RaceFor(1, 2, 0).race == 2);
        CHECK(!FollowerBehind(5, 5, true) && FollowerBehind(5, 6, true) && FollowerBehind(5, 6, false));  // same, edited since, reset since
        CHECK(FollowerBehind(std::nullopt, 6, true) && !FollowerBehind(std::nullopt, 6, false));
        CHECK(FormOfOwner("_my_cubbi.esp_00080a") == (std::pair<std::string, std::uint32_t>{ "my_cubbi.esp", 0x80A }));
        CHECK(FormOfOwner("_skyrim.esm_0cab2f").second == 0xCAB2F && FormOfOwner("nothing").first.empty() && FormOfOwner("").first.empty());
    }

    // LookFiles: edits of Lazy Followers presets in their own files, originals untouched
    {
        namespace fs = std::filesystem;
        const auto before = fs::current_path();
        const auto root = fs::temp_directory_path() / "ShowRaceMenuNPC_test_followers";
        fs::remove_all(root);
        fs::create_directories(root);
        fs::current_path(root);
        const auto write = [](const fs::path& a_path, const std::string& a_text) {
            fs::create_directories(a_path.parent_path());
            std::ofstream(a_path, std::ios::binary) << a_text;
        };
        const auto read = [](const fs::path& a_path) {
            std::ifstream in(a_path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), {});
        };
        const bool own = LookFiles::g_own;
        LookFiles::g_own = true;
        const fs::path looks = LookFiles::kOldLooks, colours = LookFiles::kOldColours, erins = LookFiles::kErinPresets, backups = LookFiles::kBackups;
        // an earlier version wrote over Ciel's preset, face colours and Erin preset; Vicky was never edited
        write(looks / "Ciel.jslot", "edited");
        write(colours / "Ciel.dds", "edited colours");
        write(erins / "Ciel.ini", "edited erin");
        write(backups / "Ciel.jslot.bak", "original");
        write(backups / "Ciel.dds.bak", "original colours");
        write(backups / "Ciel.ini.bak", "original erin");
        write(backups / "Ciel.race.bak", "ErinRace.esm|1000");
        write(looks / "Vicky.jslot", "vicky");
        int moved = 0, failed = 0;
        const auto log = [&](const std::string&, bool a_ok) { ++(a_ok ? moved : failed); };
        LookFiles::UseFollowerFolder(log);
        CHECK(moved == 3 && failed == 0);
        CHECK(read(looks / "Ciel.jslot") == "original" && read(colours / "Ciel.dds") == "original colours" && read(erins / "Ciel.ini") == "original erin");
        CHECK(read(LookFiles::Jslot("Ciel")) == "edited" && read(LookFiles::Dds("Ciel")) == "edited colours" && read(LookFiles::ErinPreset("Ciel.ini")) == "edited erin");
        CHECK(!fs::exists(backups / "Ciel.jslot.bak") && fs::exists(backups / "Ciel.race.bak"));
        CHECK(LookFiles::IsFollower("ciel") && !LookFiles::IsFollower("Vicky"));
        CHECK(LookFiles::SkeeName("Ciel") == "..\\ShowRaceMenuNPC\\Followers\\Ciel" && LookFiles::SkeeName("Vicky") == "Vicky");
        // An edited follower: its new colours file and the old one RaceMenu still puts on, not another preset's or a one-off copy
        CHECK(LookFiles::IsColoursOf("textures\\chargen\\showracemenunpc\\followers\\ciel.dds", "Ciel"));
        CHECK(LookFiles::IsColoursOf("textures\\chargen\\exported\\ciel.dds", "Ciel") && LookFiles::IsColoursOf("textures\\chargen\\exported\\vicky.dds", "Vicky"));
        CHECK(!LookFiles::IsColoursOf("textures\\chargen\\exported\\vicky.dds", "Ciel") && !LookFiles::IsColoursOf("textures\\chargen\\showracemenunpc\\temp\\ciel_1.dds", "Ciel"));
        CHECK(read(LookFiles::Backup(LookFiles::Jslot("Ciel"))) == "original" && !fs::exists(LookFiles::Backup(LookFiles::Jslot("Vicky"))));
        CHECK(LookFiles::Names().empty());  // not an NPC's look
        // the next start: nothing to do; a first edit; a reset
        moved = 0;
        LookFiles::UseFollowerFolder(log);
        CHECK(moved == 0 && LookFiles::IsFollower("Ciel") && read(LookFiles::Jslot("Ciel")) == "edited");
        CHECK(LookFiles::BeginFollower("Vicky") && read(LookFiles::Jslot("Vicky")) == "vicky" && LookFiles::Jslot("Vicky") != looks / "Vicky.jslot");
        write(LookFiles::Jslot("Vicky"), "vicky edited");
        CHECK(read(looks / "Vicky.jslot") == "vicky");
        CHECK(LookFiles::EndFollower("Ciel", "Ciel.ini") && !LookFiles::EndFollower("Ciel", "Ciel.ini"));
        CHECK(read(LookFiles::Jslot("Ciel")) == "original" && read(LookFiles::ErinPreset("Ciel.ini")) == "original erin");
        // stopped half way last time: the original is back already, the edit must not be written over with it
        write(LookFiles::FollowerFile("Mia.jslot"), "mia edited");
        write(looks / "Mia.jslot", "mia");
        write(backups / "Mia.jslot.bak", "mia");
        LookFiles::UseFollowerFolder(log);
        CHECK(read(LookFiles::Jslot("Mia")) == "mia edited" && read(looks / "Mia.jslot") == "mia" && !fs::exists(backups / "Mia.jslot.bak"));
        LookFiles::g_apart = false;
        CHECK(LookFiles::Jslot("Mia") == looks / "Mia.jslot" && !LookFiles::BeginFollower("Ciel"));
        LookFiles::g_own = own;
        fs::current_path(before);
        fs::remove_all(root);
    }

    // Export / Import: the pack's list
    {
        namespace fs = std::filesystem;
        using namespace SharePack;
        CHECK(SafeName("My NPCs: v1.0 / test..") == "My NPCs v1.0  test" && SafeName("..") == "" && SafeName("NUL.txt") == "" && SafeName("com1") == "");
        CHECK(FileOk("01_002B6C.jslot", ".jslot") && !FileOk("..\\x.jslot", ".jslot") && !FileOk("a/b.jslot", ".jslot") && !FileOk("a.dll", ".jslot") &&
              !FileOk("C:x.jslot", ".jslot") && !FileOk("a..jslot", ".jslot"));
        Pack pack{ "Test", { { "Serana", "_Dawnguard.esm_002B6C", "01_002B6C.jslot", "", "Replacer.esp", Colours::kDraw },
                               { "Angi \xE9", "_Skyrim.esm_0CAB2F", "02_0CAB2F.jslot", "02_0CAB2F.dds", "", Colours::kFile } } };
        const auto back = ReadList(ListText(pack));
        CHECK(back && back->name == "Test" && back->npcs.size() == 2 && back->npcs[0].colours == Colours::kDraw && back->npcs[0].dds.empty() &&
              back->npcs[0].owner == "_Dawnguard.esm_002B6C" && back->npcs[1].dds == "02_0CAB2F.dds" && back->npcs[0].madeWith == "Replacer.esp");
        CHECK(!ReadList("") && !ReadList("[]") && !ReadList("{\"format\":2,\"npcs\":[]}") && !ReadList("{\"format\":1}"));
        pack.npcs[0].look = "..\\..\\evil.jslot";
        pack.npcs[1].owner = "nobody";
        CHECK(ReadList(ListText(pack))->npcs.empty());
        const auto look = nlohmann::ordered_json::parse(R"({"headParts":[{"formIdentifier":"Skyrim.esm|05150F"},{"formIdentifier":"Hair.esp|0001"},
            {"formIdentifier":"HAIR.esp|0002"}],"actor":{"headTexture":"Skin.esl|01"},"srmnpcSexRace":{"race":"Race.esm|7"}})");
        CHECK((NeededMods(look, "_Follower.esp_000800", "Replacer.esp") ==
               std::set<std::string>{ "Hair.esp", "Skin.esl", "Race.esm", "Follower.esp", "Replacer.esp" }));
        CHECK(NeededMods(nlohmann::ordered_json(), "_Skyrim.esm_013478", "").empty());
        // The face file of a look: another NPC's when its preset was put on
        const std::string bagrak = "Textures\\Actors\\Character\\FaceGenData\\FaceTint\\Skyrim.esm\\00019955.dds";
        const auto        from = FaceTintOf(bagrak);
        CHECK(from && from->first == "Skyrim.esm" && from->second == 0x19955);
        CHECK(!FaceTintOf("Textures\\CharGen\\ShowRaceMenuNPC\\NPC_D32546.dds") && !FaceTintOf("") &&
              !FaceTintOf("Textures\\Actors\\Character\\FaceGenData\\FaceTint\\..\\00019955.dds") &&
              !FaceTintOf("Textures\\Actors\\Character\\FaceGenData\\FaceTint\\Skyrim.esm\\0001995z.dds"));
        const nlohmann::ordered_json worn{ { "srmnpcBakedTint", { { "file", bagrak } } } }, old{ { "srmnpcBakedTint", { { "file", "Textures\\CharGen\\a.dds" } } } };
        CHECK(EditedFace(worn, "own.dds") == bagrak && EditedFace(old, "own.dds") == "own.dds" && EditedFace(nlohmann::ordered_json(), "own.dds") == "own.dds");

        const auto root = fs::temp_directory_path() / "srmnpc_share_test";
        fs::remove_all(root);
        fs::create_directories(root);
        std::ofstream(root / kList, std::ios::binary) << "{list}";
        CHECK(Read(root, kList) == "{list}" && Read(root, "none.jslot").empty() && Read(root / "none", kList).empty());

        // imported looks follow their pack
        const auto before = fs::current_path();
        fs::current_path(root);
        const fs::path looks = LookFiles::kNewLooks, colours = LookFiles::kNewColours, off = kOff, shared = kShared;
        const auto     put = [](const fs::path& a_file, const std::string& a_text) {
            fs::create_directories(a_file.parent_path());
            std::ofstream(a_file, std::ios::binary) << a_text;
        };
        const auto look2 = [&](const std::string& a_stem, const std::string& a_owner, const std::string& a_pack) {
            put(looks / (a_stem + ".jslot"), "{\"srmnpcOwner\":\"" + a_owner + "\"" + (a_pack.empty() ? "" : ",\"srmnpcFromPack\":\"" + a_pack + "\"") + "}");
            put(colours / (a_stem + ".dds"), a_stem);
        };
        const auto in = [&](const std::string& a_stem) { return fs::exists(looks / (a_stem + ".jslot")) && fs::exists(colours / (a_stem + ".dds")); };
        const auto aside = [&](const std::string& a_stem) { return fs::exists(off / (a_stem + ".jslot")) && fs::exists(off / (a_stem + ".dds")); };
        int        on = 0, gone = 0;
        bool       reset = false;
        const auto follow = [&] {
            on = gone = 0;
            FollowPacks([&](const std::string& a_owner) { return reset && a_owner == "_dawnguard.esm_002b6c"; }, [&](const std::string&, bool a_on) { ++(a_on ? on : gone); });
        };
        look2("Serana_002B6C", "Dawnguard.esm|002B6C", "Mine");
        look2("Angi_0CAB2F", "Skyrim.esm|0CAB2F", "");  // edited here
        put(shared / "Mine" / kList, "{}");
        follow();
        CHECK(on == 0 && gone == 0 && in("Serana_002B6C") && in("Angi_0CAB2F"));
        fs::remove_all(shared / "Mine");  // the pack's mod turned off
        follow();
        CHECK(gone == 1 && !in("Serana_002B6C") && aside("Serana_002B6C") && in("Angi_0CAB2F"));
        follow();
        CHECK(on == 0 && gone == 0 && aside("Serana_002B6C"));
        put(shared / "Mine" / kList, "{}");  // and on again
        follow();
        CHECK(on == 1 && in("Serana_002B6C") && !aside("Serana_002B6C") && !fs::exists(off / "Serana_002B6C.jslot"));
        fs::remove_all(shared / "Mine");
        follow();
        look2("Serana~1_002B6C", "Dawnguard.esm|002B6C", "");  // edited here meanwhile: that one stays
        put(shared / "Mine" / kList, "{}");
        follow();
        CHECK(on == 0 && in("Serana~1_002B6C") && aside("Serana_002B6C") && !in("Serana_002B6C"));
        fs::remove(looks / "Serana~1_002B6C.jslot");
        reset = true;  // reset while the pack was off: it does not come back
        follow();
        CHECK(on == 0 && !in("Serana_002B6C") && !fs::exists(off / "Serana_002B6C.jslot") && !fs::exists(off / "Serana_002B6C.dds"));
        look2("Eve_000001", "A.esp|000001", "..\\\\x");  // not a name of a pack
        follow();
        CHECK(gone == 1 && aside("Eve_000001"));
        fs::current_path(before);
        fs::remove_all(root);
    }

    // LookCache: a look file is read once, and again after it was written
    {
        namespace fs = std::filesystem;
        const auto file = fs::temp_directory_path() / "srmnpc_look_cache.jslot";
        const auto put = [&](const std::string& a_text) { std::ofstream(file, std::ios::binary) << a_text; };
        fs::remove(file);
        CHECK(LookCache::Read(file)->text.empty() && LookCache::Read(file)->root.is_null());
        put("{\"a\":1}");
        const auto first = LookCache::Read(file);
        CHECK(first->root.value("a", 0) == 1 && LookCache::Read(file) == first);
        put("{\"a\":2, \"b\":3}");
        CHECK(LookCache::Read(file)->root.value("b", 0) == 3 && first->root.value("a", 0) == 1);
        const auto time = fs::last_write_time(file);
        put("{\"a\":4, \"b\":5}");  // the same size
        fs::last_write_time(file, time + std::chrono::milliseconds(5));
        CHECK(LookCache::Read(file)->root.value("b", 0) == 5);
        put("not json");
        CHECK(!LookCache::Read(file)->root.is_object() && LookCache::Read(file)->text == "not json");
        for (int i = 0; i < 12; ++i) {  // only the last few are kept
            const auto other = fs::temp_directory_path() / std::format("srmnpc_look_cache{}.jslot", i);
            std::ofstream(other, std::ios::binary) << "{}";
            CHECK(LookCache::Read(other)->root.is_object());
            fs::remove(other);
        }
        CHECK(LookCache::g_kept.size() == LookCache::kKeep);
        fs::remove(file);
        CHECK(LookCache::Read(file)->text.empty());
    }

    // The orange 'held back' line: NPC names, shortened
    CHECK(LookFiles::NpcName("SRMNPC_Cubbi_Cubbi Follower.esp_00080A") == "Cubbi");
    CHECK(LookFiles::NpcName("Angi~12_My_Big_Mod.esm_0CAB2F") == "Angi");
    CHECK(LookFiles::NpcName("Ciel_Erin 2") == "Ciel_Erin 2" && LookFiles::NpcName("Your character") == "Your character");
    {
        const auto cubbi = LookFiles::NpcId("SRMNPC_Cubbi~2_Cubbi Follower.esp_00080A"), angi = LookFiles::NpcId("Angi_My_Big_Mod.esm_0CAB2F");
        CHECK(cubbi.first == "Cubbi Follower.esp" && cubbi.second == "00080A");
        CHECK(angi.first == "My_Big_Mod.esm" && angi.second == "0CAB2F" && LookFiles::NpcId("Ciel_Erin 2").second.empty());
    }
    CHECK(util::FirstNames({ "Angi", "Serana", "Ciel" }, 3) == "Angi, Serana, Ciel");
    CHECK(util::FirstNames({ "Angi", "Serana", "Ciel", "Cubbi", "Penny" }, 3) == "Angi, Serana, Ciel and 2 more" && util::FirstNames({}, 3).empty());

    // WithoutIniLine: an Erin extra preset without its head parts
    CHECK(util::WithoutIniLine("HeadPartUniqueID = 2|Eyes_cat_white\r\nExtraTintColor = 4:eyelash|ff2f1717\r\nSkinID = A.ec\r\n", "HeadPartUniqueID") ==
          "ExtraTintColor = 4:eyelash|ff2f1717\r\nSkinID = A.ec\r\n");
    CHECK(util::WithoutIniLine("SkinID=A.ec\n  headpartuniqueid=2|x", "HeadPartUniqueID") == "SkinID=A.ec\n");
    CHECK(util::WithoutIniLine("HeadPartUniqueIDs = 1\n\n; HeadPartUniqueID = 2", "HeadPartUniqueID") == "HeadPartUniqueIDs = 1\n\n; HeadPartUniqueID = 2");
    CHECK(util::WithoutIniLine("", "HeadPartUniqueID").empty() && util::WithoutIniLine("HeadPartUniqueID", "HeadPartUniqueID") == "HeadPartUniqueID");

    // HeadTilt: a head that follows its aim slowly (0.3 s behind) in an idle that tilts it
    {
        const auto run = [](float a_pose, float a_takes, float& a_tilt) {
            float correction = 0.0f, head = 0.0f, most = 0.0f;
            for (int i = 0; i < 80; ++i) {  // 4 seconds
                head += (correction * a_takes - head) * (0.05f / 0.3f);
                a_tilt = a_pose + head;
                most = (std::max)(most, a_pose > 0.0f ? -a_tilt : a_tilt);
                correction = HeadTilt::Next(correction, a_tilt);
            }
            CHECK(most < 0.08f);  // no swing to the other side
            return correction;
        };
        float tilt = 0.0f;
        for (const float pose : { 0.3f, -0.3f, 0.1f }) {
            const float correction = run(pose, 1.0f, tilt);
            CHECK(std::fabs(tilt) < 0.05f && HeadTilt::ForMouse(correction, tilt) == correction);
        }
        CHECK(run(0.0f, 1.0f, tilt) == 0.0f);
        const float useless = run(0.3f, 0.0f, tilt);  // an idle that takes no aim
        CHECK(std::fabs(useless) <= HeadTilt::kReach && HeadTilt::ForMouse(useless, tilt) == 0.0f);
        CHECK(std::fabs(run(1.4f, 1.0f, tilt)) < 0.01f);  // lying: left alone
    }

    // CameraEase: there after about 0.3 s at any frame rate, never past the goal, no jump after a loading stop
    for (const float goal : { 14.8f, -6.3f }) {
        for (const float frame : { 1.0f / 200.0f, 1.0f / 60.0f, 1.0f / 20.0f }) {
            CameraEase::Axis axis;
            float            time = 0.0f, most = 0.0f;
            bool             past = false;
            while (axis.at != goal && time < 2.0f) {
                const float before = axis.at;
                axis.Step(goal, frame);
                time += frame;
                most = (std::max)(most, std::fabs(axis.at - before) / frame);
                past = past || std::fabs(axis.at) > std::fabs(goal) + 0.001f;
                if (time >= 0.35f) {
                    CHECK(std::fabs(axis.at - goal) < std::fabs(goal) * 0.05f);
                }
            }
            CHECK(axis.at == goal && axis.speed == 0.0f && time < 0.9f);
            CHECK(!past);
            CHECK(most < std::fabs(goal) * 7.0f);  // at 60 frames a second: under an eighth of the way in one
        }
        CameraEase::Axis axis;
        axis.Step(goal, 0.35f);
        CHECK(std::fabs(axis.at) < std::fabs(goal) * 0.25f);
    }
    {
        CameraEase::Axis axis;  // the goal moves on while it glides: no jump, there in the end
        for (int i = 0; i < 90; ++i) {
            const float before = axis.at;
            axis.Step(i < 6 ? 5.0f : i < 12 ? 14.8f : 13.0f, 1.0f / 60.0f);
            CHECK(std::fabs(axis.at - before) < 2.0f);
        }
        CHECK(axis.at == 13.0f);
    }

    // FaceSliders: below / above zero, nothing for unset values, types by number
    {
        std::array<float, 19> sliders{};
        sliders[7] = -0.5f;
        sliders[8] = 0.3f;
        sliders[17] = 3.402823466e38f;
        sliders[18] = 1.0f;
        const auto morphs = FaceSliders::Morphs(sliders, { 0xFFFFFFFF, 0xFFFFFFFF, 14, 0xFFFFFFFF });
        CHECK(morphs.size() == 3);
        CHECK(morphs.size() == 3 && morphs[0].first == "EyesMoveDown" && morphs[0].second == 0.5f && morphs[1].first == "EyesMoveOut");
        CHECK(morphs.size() == 3 && morphs[2].first == "EyesType14" && morphs[2].second == 1.0f);
        CHECK(FaceSliders::Morphs({}, { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF }).empty());
    }

    // FitsHead: a part under the head's skin comes closer by the head's move, one in place already (or a head without the sculpt) does not
    {
        struct P
        {
            float x, y, z;
        };
        std::vector<P> plain, sculpted, moves;
        for (int i = 0; i < 100; ++i) {
            plain.push_back({ static_cast<float>(i % 10), static_cast<float>(i / 10), 0.0f });
            moves.push_back({ 0.0f, 0.0f, 0.4f });
            sculpted.push_back({ plain.back().x, plain.back().y, 0.4f });
        }
        CHECK(FitsHead::Closer(plain, moves, sculpted));
        CHECK(!FitsHead::Closer(sculpted, moves, sculpted));
        CHECK(!FitsHead::Closer(plain, moves, plain));
        CHECK(!FitsHead::Closer(plain, moves, std::vector<P>{}));
        // Near: the same as going through all points, also for places far outside
        std::vector<P> head;
        unsigned       seed = 7;
        const auto     next = [&seed](float a_range) {
            seed = seed * 1103515245u + 12345u;
            return static_cast<float>((seed >> 16) & 0x7FFF) / 32767.0f * a_range;
        };
        for (int i = 0; i < 1500; ++i) {
            head.push_back({ next(16.0f) - 8.0f, next(20.0f), next(24.0f) - 100.0f });
        }
        const FitsHead::Near near1(head);
        bool                 same = true;
        for (int i = 0; i < 300; ++i) {
            const P                                        at{ next(40.0f) - 20.0f, next(40.0f) - 10.0f, next(60.0f) - 120.0f };
            std::vector<std::pair<float, std::size_t>> all;
            for (std::size_t k = 0; k < head.size(); ++k) {
                const float x = head[k].x - at.x, y = head[k].y - at.y, z = head[k].z - at.z;
                all.push_back({ x * x + y * y + z * z, k });
            }
            std::ranges::sort(all);
            const auto four = near1.Nearest<4>(at.x, at.y, at.z);
            for (std::size_t k = 0; k < 4; ++k) {
                same = same && std::fabs(four[k].first - all[k].first) < 1e-3f;
            }
        }
        CHECK(same);
        CHECK(FitsHead::Near(std::vector<P>{}).Nearest<1>(0.0f, 0.0f, 0.0f)[0].first == FLT_MAX);
        CHECK(near1.Nearest<1>(NAN, 0.0f, 0.0f)[0].first == FLT_MAX);
    }

    // TabSearch: a typed text that names a tab
    {
        CHECK(TabSearch::InName("Eyebrow", "Brow Type") && TabSearch::InName("eyebrows", "Brow Color") && TabSearch::InName("eyeb", "Brow Type"));
        CHECK(!TabSearch::InName("eye", "Brow Type") && TabSearch::InName("eye", "Eye Color") && !TabSearch::InName("eyebrow", "Eye Color"));
        CHECK(TabSearch::InName("eyebrow color", "Brow Color") && TabSearch::Names("eyebrows", "BROW") == TabSearch::Match::kWhole);
        CHECK(TabSearch::LongEnough("bre") && !TabSearch::LongEnough("br ") && !TabSearch::LongEnough(""));
        using TabSearch::Match;
        using TabSearch::Names;
        CHECK(Names("hair", "HAIR") == Match::kWhole && Names("Hair ", "HAIR") == Match::kWhole && Names("colors", "$COLORS") == Match::kWhole);
        CHECK(Names("Hai", "HAIR") == Match::kStart && Names("color", "$COLORS") == Match::kStart && Names("bod", "BODY PAINT") == Match::kStart);
        CHECK(Names("paint", "BODY PAINT") == Match::kWord && Names("body 2", "UBE_BODY_2") == Match::kWord && Names("himbo", "HIMBO Morphs") == Match::kWord);
        CHECK(TabSearch::InName("pos", "Hair Position X") && TabSearch::InName("hair pos", "Hair Position X") && !TabSearch::InName("", "Hair") && !TabSearch::InName("brow", "Hair"));
        CHECK(Names("ha", "HAIR") == Match::kNone && Names("", "HAIR") == Match::kNone && Names("air", "HAIR") == Match::kNone && Names("hairs", "HAIR") == Match::kNone);
        CHECK(Names("bodypaint", "BODY PAINT") == Match::kWhole && Names("extra tint", "ExtraTint") == Match::kWhole && Names("bodypa", "BODY PAINT") == Match::kStart);
        CHECK(TabSearch::InName("haircolor", "Facial Hair Color") && TabSearch::InName("hairc", "Hair Color") && !TabSearch::InName("sea", "Nose Area"));
        using TabSearch::MeantFits;
        CHECK(MeantFits("bodypaint", "BODY PAINT") == 4 && MeantFits("handp", "HAND PAINT") == 3 && MeantFits("body2", "UBE_BODY_2") == 2 && !MeantFits("bodyx", "BODY PAINT"));
        using TabSearch::SymbolIn;
        using TabSearch::TabMeant;
        CHECK(TabMeant("!mak", "!") == "mak" && TabMeant(" mak! ", "!") == "mak" && TabMeant("! body p", "!") == "body p" && TabMeant("!", "!") == "");
        CHECK(!TabMeant("mak", "!") && !TabMeant("", "!") && !TabMeant("body - hugh", "-") && !TabMeant("!mak", "*") && !TabMeant("mak", ""));
        CHECK(MeantFits("makeup", "MAKEUP") == 4 && MeantFits("m", "MAKEUP") == 3 && MeantFits("body p", "BODY PAINT") == 3);
        CHECK(MeantFits("paint", "BODY PAINT") == 2 && MeantFits("2", "UBE_BODY_2") == 2 && MeantFits("ake", "MAKEUP") == 1 && !MeantFits("", "MAKEUP") && !MeantFits("x", "MAKEUP"));
        CHECK(SymbolIn("!") == "!" && SymbolIn("!*") == "*" && SymbolIn("a#") == "#" && SymbolIn("\xC2\xA7") == "\xC2\xA7");  // the section sign
        CHECK(SymbolIn("").empty() && SymbolIn("a").empty() && SymbolIn("!7").empty() && SymbolIn(" ").empty() && SymbolIn("_").empty() && SymbolIn("$").empty() && SymbolIn("\xC3\xA4").empty());
        CHECK(Names("\xD0\xB2\xD0\xBE\xD0\xBB", "\xD0\x92\xD0\x9E\xD0\x9B\xD0\x9E\xD0\xA1\xD0\xAB") == Match::kStart);  // Russian, capital letters
    }

    // PartColours: beard / eyebrow colours as text
    {
        using namespace PartColours;
        const Colours both{ 0x0A0B0Cu, 0xFFEEDDu }, beard{ 0x123456u, std::nullopt };
        CHECK(Line(both) == "0A0B0C|FFEEDD" && FromLine(Line(both)) == both && Line(beard) == "123456|-" && FromLine(Line(beard)) == beard);
        const Colours skin{ std::nullopt, std::nullopt, true }, all{ 0x0A0B0Cu, 0xFFEEDDu, true };
        CHECK(Line(skin) == "-|-|hair" && FromLine(Line(skin)) == skin && FromLine(Line(all)) == all && skin.any() && !FromLine("hair").any());
        CHECK(!FromLine("").any() && !FromLine("-|-").any() && !FromText("12345") && !FromText("12345G") && FromText("ffeedd") == 0xFFEEDDu);
    }

    // TintableImage: a black lash gets the middle grey, what is see-through stays and does not count
    {
        std::vector<std::uint8_t> black{ 0, 0, 0, 255, 255, 255, 255, 0 }, brown{ 80, 60, 50, 255 };
        CHECK(TintableImage::TooDark(TintableImage::Brightness(black)) && !TintableImage::TooDark(TintableImage::Brightness(brown)));
        TintableImage::Brighten(black);
        CHECK(black[0] == 128 && black[2] == 128 && black[3] == 255 && black[4] == 255 && black[7] == 0);
    }

    // Missing parts: "Body Paint", and a blank texture by its name
    CHECK(util::Capitals("Body paint") == "Body Paint" && util::Capitals("Makeup") == "Makeup" && util::Capitals("") == "");
    CHECK(util::NamesWord("!BLANK.dds", "blank") && !util::NamesWord("Blanket_01.dds", "blank"));

    // InMeshes: a path with "meshes" in front (Ashe's head) is not looked for in Meshes twice
    CHECK(util::InMeshes("KL\\Head.tri") == "Meshes\\KL\\Head.tri" && util::InMeshes("meshes\\actors\\Head.tri") == "meshes\\actors\\Head.tri");
    CHECK(util::InMeshes("Meshes/a.tri") == "Meshes/a.tri" && util::InMeshes("meshesB\\a.tri") == "Meshes\\meshesB\\a.tri" && util::InMeshes("a") == "Meshes\\a");

    // NamesNoHair: what sits in the slot of a hair or beard and is none
    CHECK(util::NamesErin("aaErin2SGBrows09_Highpoly") && util::NamesErin("Actors\\ErinRace\\brows.nif"));
    CHECK(!util::NamesErin("EG_FrierenBrows") && !util::NamesErin("") && !util::NamesErin("Eri"));
    CHECK(util::NamesNoHair("KL\\High Poly Head\\Hair\\ArgonianMaleHorns01.nif") && util::NamesNoHair("!UBE\\Argonian\\Head\\Horns\\horns_14.nif") &&
          util::NamesNoHair("Actors\\Character\\bdhp\\Horn01.nif") && util::NamesNoHair("!UBE\\MSN\\Mask.nif"));
    CHECK(!util::NamesNoHair("!UBE\\Rhoshari\\Hair\\Loona\\Hair.nif") && !util::NamesNoHair("Mal0HairLong") && !util::NamesNoHair("Thornhair.nif") &&
          !util::NamesNoHair("actors\\Erin\\FaceParts\\Eyelash_02.nif"));

    // NamesWord: ears in the Facial Hair slot, not beards
    CHECK(util::NamesWord("NYRCubbiEars", "ears") && util::NamesWord("Nyr\\ears\\GoamsElvenEars.nif", "ears") && !util::NamesWord("HumanBeard04", "ear") &&
          !util::NamesWord("HD1GoreBeard", "ears"));

    // GlobalLooks::SexFor: a follower made male keeps it, one whose sex the edit left alone goes with Lazy Followers NG
    CHECK(!GlobalLooks::SexFor(true, false, true) && !GlobalLooks::SexFor(false, false, true));
    CHECK(GlobalLooks::SexFor(true, true, true) && !GlobalLooks::SexFor(false, true, true) && GlobalLooks::SexFor(true, false, false));

    // GlobalLooks::SexForSave: a follower made male is female in the save, one with an untouched sex stays as it is
    CHECK(GlobalLooks::SexForSave(false, false, true) && !GlobalLooks::SexForSave(true, true, false));
    CHECK(GlobalLooks::SexForSave(true, true, true) && GlobalLooks::SexForSave(true, false, false) && !GlobalLooks::SexForSave(false, true, true));

    // HairValueMoves: Hair Positioner values worth putting on a mesh after a load
    CHECK(util::HairValueMoves("HPOS_C0", 13.62f) && util::HairValueMoves("HPOS_B_C5", -4.0f) && util::HairValueMoves("HPOS_G_0001AB_C7", 1.2f));
    CHECK(!util::HairValueMoves("HPOS_Present", 1.0f) && !util::HairValueMoves("HPOS_C0", 0.0f) && !util::HairValueMoves("HPOS_C6", 1.0f));
    CHECK(!util::HairValueMoves("HPOS_C8", 0.0f) && !util::HairValueMoves("HPOS_Pivot", 2.0f) && !util::HairValueMoves("", 1.0f));

    // NifHairTints: a nif with one hair shape (tint 566266) and one eye shape
    // names of an author's own expressions
    CHECK(util::IsExpressionName("Smile") && util::IsExpressionName("BlinkLeft_alt") && util::IsExpressionName("BigAah"));
    CHECK(!util::IsExpressionName("SkinnyMorph") && !util::IsExpressionName("EyeType2") && !util::IsExpressionName("SmallEyes"));
    CHECK(!util::IsExpressionName("HeadPitch") && !util::IsExpressionName("Kiss, left") && !util::IsExpressionName(""));
    CHECK(util::ExpressionLabel("BlinkLeft_alt") == "Blink Left Alt" && util::ExpressionLabel("Biting_lips_2") == "Biting Lips 2");
    CHECK(util::ExpressionLabel("Smile") == "Smile" && util::ExpressionLabel("FV") == "FV" && util::ExpressionLabel("Kiss2") == "Kiss 2");
    // TriMove: a movement of a .tri file on a face's points, there and back
    {
        const std::int16_t moves[]{ 0, -32768, 100, 32767, 1, -1 };
        std::vector<char>  data(sizeof(moves));
        std::memcpy(data.data(), moves, sizeof(moves));
        std::vector<float> points{ 1.0f, 2.0f, 3.0f, -4.0f, 5.0f, 6.0f };
        const auto         before = points;
        const float        most = TriMove::Add(points, data, 0.0001f);
        CHECK(std::abs(most - 3.2768f) < 0.0001f);
        CHECK(points[0] == 1.0f && std::abs(points[1] - (2.0f - 3.2768f)) < 0.0001f && std::abs(points[2] - 3.01f) < 0.0001f);
        TriMove::Add(points, data, -0.0001f);
        CHECK(std::ranges::equal(points, before, [](float a_l, float a_r) { return std::abs(a_l - a_r) < 0.00001f; }));
        data.pop_back();  // a file for another mesh: nothing moves
        CHECK(TriMove::Add(points, data, 1.0f) == 0.0f && std::abs(points[0] - 1.0f) < 0.00001f);
    }
    {
        std::string nif = "Gamebryo File Format, Version 20.2.0.7\n";
        const auto  put = [](std::string& a_to, auto a_value) { a_to.append(reinterpret_cast<const char*>(&a_value), sizeof(a_value)); };
        const auto  text = [&](std::string& a_to, std::string_view a_text) {
            put(a_to, static_cast<std::uint32_t>(a_text.size()));
            a_to += a_text;
        };
        const auto shape = [&](std::uint32_t a_name, std::uint32_t a_shader) {
            std::string b;
            put(b, a_name);
            put(b, std::uint32_t{ 1 });  // one extra data
            put(b, std::uint32_t{ 9 });
            b.append(4 + 4 + 52 + 4 + 16 + 4, '\0');
            put(b, a_shader);
            return b;
        };
        const auto shader = [&](std::uint32_t a_kind) {
            std::string b;
            put(b, a_kind);
            put(b, std::uint32_t{ 0 });
            put(b, std::uint32_t{ 0 });
            b.append(88, '\0');
            for (const float v : { 0.3373f, 0.3843f, 0.4f }) {
                put(b, v);
            }
            return b;
        };
        const std::string blocks[] = { shape(0, 1), shader(6), shape(1, 3), shader(16) };
        put(nif, std::uint32_t{ 0x14020007 });
        nif += '\1';
        put(nif, std::uint32_t{ 12 });
        put(nif, std::uint32_t{ 4 });
        put(nif, std::uint32_t{ 100 });
        nif += std::string("\2a\0\0\0", 5);  // author "a", no tools
        put(nif, std::uint16_t{ 2 });
        text(nif, "BSDynamicTriShape");
        text(nif, "BSLightingShaderProperty");
        for (const std::uint16_t type : { 0, 1, 0, 1 }) {
            put(nif, type);
        }
        for (const auto& b : blocks) {
            put(nif, static_cast<std::uint32_t>(b.size()));
        }
        put(nif, std::uint32_t{ 2 });
        put(nif, std::uint32_t{ 6 });
        text(nif, "0Hair2");
        text(nif, "Eyes");
        put(nif, std::uint32_t{ 0 });
        for (const auto& b : blocks) {
            nif += b;
        }
        const auto tints = NifHairTints::Read(nif);
        CHECK(tints && tints->size() == 1 && tints->contains("0Hair2") && tints->at("0Hair2") == 0x566266);
        CHECK(!NifHairTints::Read(std::string_view(nif).substr(0, nif.size() - 20)) && !NifHairTints::Read("") && !NifHairTints::Read("Gamebryo"));
    }

    // BorrowFace: a face twice as wide and moved takes over the movements of a normal one
    {
        const auto face = [](float a_wide, float a_up) {
            BorrowFace::Head head;
            for (int z = 0; z <= 16; ++z) {
                for (int x = -8; x <= 8; ++x) {
                    const float px = x * 0.5f, pz = z * 0.75f;
                    const float nose = 1.5f * std::exp(-(px * px + (pz - 6.0f) * (pz - 6.0f)));
                    head.points.push_back({ px * a_wide, 8.0f - px * px * 0.2f + nose, pz + a_up });
                }
            }
            const auto add = [&](const char* a_name, float a_x, float a_z) {
                BorrowFace::Move move{ a_name, {} };
                for (const auto& p : head.points) {
                    const float x = p[0] / a_wide - a_x, z = p[2] - a_up - a_z;
                    move.steps.push_back({ 0.0f, 0.0f, -0.5f * std::exp(-(x * x + z * z) * 2.0f) });
                }
                head.talk.push_back(std::move(move));
            };
            add("BlinkLeft", -1.5f, 9.0f);
            add("BlinkRight", 1.5f, 9.0f);
            add("OohQ", 0.0f, 3.0f);
            return head;
        };
        const auto normal = face(1.0f, 100.0f), wide = face(2.0f, 120.0f);
        const auto over = BorrowFace::Lay(BorrowFace::Places(wide), BorrowFace::Places(normal));
        CHECK(over.has_value());
        CHECK(!BorrowFace::Lay({}, BorrowFace::Places(normal)));  // eyes and lips not found: nothing is borrowed
        CHECK(BorrowFace::Places({ wide.points, {} }).empty());
        if (over) {
            const auto ties = BorrowFace::Tie(wide.points, normal.points, *over);
            CHECK(ties.mean < 0.5f);
            // the same point of the face moves, by about as much
            const auto  moved = BorrowFace::Carry(normal.talk[2].steps, ties);
            const auto  lowest = [](const BorrowFace::Points& a_steps) {
                return std::ranges::min_element(a_steps, {}, [](const auto& a_s) { return a_s[2]; }) - a_steps.begin();
            };
            CHECK(moved.size() == wide.points.size());
            CHECK(BorrowFace::Apart(wide.points[lowest(moved)], wide.points[lowest(wide.talk[2].steps)]) < 2.0f);
            CHECK(moved[lowest(moved)][2] < -0.2f && moved[lowest(moved)][2] > -1.1f);
            const auto still = BorrowFace::Carry(BorrowFace::Points(normal.points.size()), ties);
            CHECK(std::ranges::all_of(still, [](const auto& a_s) { return BorrowFace::Square(a_s) == 0.0f; }));
        }
    }

    // HairShell: a hair of a round head on one a quarter bigger that sits 1 unit higher
    {
        const auto ball = [](float a_size, float a_up, std::vector<BorrowFace::Triangle>& a_triangles) {
            BorrowFace::Points points;
            a_triangles.clear();
            for (std::uint32_t h = 0; h <= 20; ++h) {
                for (std::uint32_t r = 0; r <= 40; ++r) {
                    const float up = (h / 20.0f - 0.5f) * 3.14159265f, round = r / 20.0f * 3.14159265f;
                    points.push_back({ a_size * std::cos(up) * std::cos(round), a_size * std::cos(up) * std::sin(round), a_size * std::sin(up) + a_up });
                    if (h < 20 && r < 40) {
                        const std::uint32_t at = h * 41 + r;
                        a_triangles.push_back({ at, at + 1, at + 41 });
                        a_triangles.push_back({ at + 1, at + 42, at + 41 });
                    }
                }
            }
            return points;
        };
        std::vector<BorrowFace::Triangle> triangles;
        const auto                        normal = HairShell::SkullOf(ball(8.0f, 0.0f, triangles), triangles, 0.0f);
        const auto                        bigger = HairShell::SkullOf(ball(10.0f, 1.0f, triangles), triangles, 1.0f);
        CHECK(normal && bigger && !HairShell::SkullOf({}, {}, 0.0f));
        if (normal && bigger) {
            CHECK(HairShell::Between(*normal, *normal).apart < 0.01f);
            const auto fit = HairShell::Between(*normal, *bigger);
            CHECK(fit.apart > 1.5f && fit.apart < 3.5f && fit.apart > HairShell::kOtherSize);
            const auto top = fit({ 0.1f, 0.0f, 8.5f });  // half a unit over the skin stays that
            CHECK(std::abs(top[2] - 11.5f) < 0.3f);
            const auto side = fit({ 9.0f, 0.0f, 0.0f });
            CHECK(std::abs(side[0] - 11.0f) < 0.3f && std::abs(side[2] - 1.0f) < 0.3f);
            const auto low = fit({ 5.0f, -3.0f, -20.0f });  // a long strand's end stays
            CHECK(low[0] == 5.0f && low[1] == -3.0f && low[2] == -20.0f);
            const auto same = HairShell::Between(*normal, *normal)({ 3.0f, 4.0f, 7.0f });
            CHECK(std::abs(same[0] - 3.0f) + std::abs(same[1] - 4.0f) + std::abs(same[2] - 7.0f) < 0.01f);
        }
    }

    // HeightFix: Mu Joint Fix's height fix beside its SL-OStim patch
    {
        using HeightFix::Decide;
        using HeightFix::Do;
        CHECK(Decide(true, false, false, false) == Do::kOff);      // bird feet put on
        CHECK(Decide(true, true, false, false) == Do::kNothing);
        CHECK(Decide(true, true, true, false) == Do::kOff);        // the patch may have switched it on
        CHECK(Decide(false, true, false, false) == Do::kOn);       // own feet again
        CHECK(Decide(false, true, true, true) == Do::kNothing);    // not during a scene
        CHECK(Decide(false, false, true, false) == Do::kNothing);  // never on when it was not us
        HeightFix::Scenes scenes;
        CHECK(!scenes.Event("ostim_end", "") && !scenes.Running());
        scenes.Event("ostim_prestart", "");
        scenes.Event("ostim_start", "");
        scenes.Event("AnimationStart", "3");
        CHECK(scenes.Event("ostim_end", "") && scenes.Running());
        CHECK(!scenes.Event("AnimationEnd", "2") && scenes.Running());
        CHECK(scenes.Event("AnimationEnd", "3") && !scenes.Running());
        scenes.Event("ostim_start", "");
        scenes.Clear();
        CHECK(!scenes.Running() && !scenes.Event("RSM_Initialized", "") && !scenes.Running());
    }

    // MoveCheckCore: the game's code, shortened (1.6.1170's distances)
    {
        std::vector<std::uint8_t> code(0x800, 0xCC);
        const auto put = [&](std::size_t a_at, std::initializer_list<int> a_bytes) {
            for (const int b : a_bytes) {
                code[a_at++] = static_cast<std::uint8_t>(b);
            }
        };
        const auto place = [&](std::size_t a_at) {
            put(a_at, { 0xC6, 0x85, 0xD0, 0x01, 0, 0, 0, 0x39, 0x5F, 0x28, 0x76, 0x72, 0x66, 0x0F, 0x1F, 0x44, 0, 0 });
            put(a_at + 18, { 0x4C, 0x8D, 0x05, 1, 2, 3, 4, 0xBA, 0x04, 0x01, 0, 0, 0x48, 0x8D, 0x8D, 0xD0, 0x01, 0, 0, 0xFF, 0x15, 1, 2, 3, 4 });
            put(a_at + 0x16D, { 0x39, 0x9E, 0x18, 0x05, 0, 0, 0x76, 0x70 });
            put(a_at + 0x1E5, { 0x48, 0x83, 0x7C, 0x24, 0x78, 0 });
        };
        CHECK(!MoveCheckCore::Find(code));
        place(0x100);
        const auto found = MoveCheckCore::Find(code);
        CHECK(found && found->from == 0x100 && found->to == 0x100 + 0x1E5);
        code[0x100 + 0x1E5] = 0x90;  // the way out leads somewhere else
        CHECK(!MoveCheckCore::Find(code));
        code[0x100 + 0x1E5] = 0x48;
        place(0x400);  // twice: not sure which
        CHECK(!MoveCheckCore::Find(code));
        CHECK(!MoveCheckCore::Find(std::span(code).first(0x40)));
    }

    // PresetPreview: only what the preset list shows, the rest left out
    {
        const auto listed = PresetPreview::Of("{\n \"actor\" : { \"weight\" : 50.0 },\n \"transforms\" : [ { \"node\" : \"a } ] \\\" b\" } ],\n \"morphs\" : {\n"
                                             " \"custom\" : [ { \"name\" : \"x y\", \"value\" : 1 } ], \"sculpt\" : [ [ 1, 2 ] ], \"default\" : null },\n \"srmnpcLook\" : 5 }\n");
        CHECK(listed && *listed == "{\"actor\":{\"weight\":50.0},\"morphs\":{\"custom\":[{\"name\":\"x y\",\"value\":1}],\"default\":null}}");
        CHECK(PresetPreview::Of("{}") == "{}");
        CHECK(PresetPreview::Of("{ \"transforms\" : 1, \"mods\" : [] }") == "{\"mods\":[]}");
        CHECK(!PresetPreview::Of("") && !PresetPreview::Of("[]") && !PresetPreview::Of("{ \"mods\" : [ 1, 2"));
        CHECK(!PresetPreview::Of("{ \"mods\" : [] } x") && !PresetPreview::Of("{ // note\n \"mods\" : [] }"));
    }

    // RaceMenuOverlayOptions: the picked numbers of paint slots
    {
        namespace O = RaceMenuOverlayOptions;
        const O::Numbers own{ 6, 3, 3, 0 };
        CHECK(O::ToText(O::Picks{}).empty() && O::FromText("") == O::Picks{});
        const O::Picks some{ 12, std::nullopt, 127, 5 };
        CHECK(O::ToText(some) == "12 - 127 5" && O::FromText("12 - 127 5") == some && O::FromText("  12  -   127 5 9") == some);
        CHECK(O::FromText("0 128 -4 7x") == O::Picks{} && O::FromText("8") == (O::Picks{ 8 }));
        CHECK(O::Wanted(some, own) == (O::Numbers{ 12, 3, 127, 0 }));  // turned off in RaceMenu: stays off
        CHECK(O::Wanted(O::Picks{}, own) == own);
        CHECK(O::Wanted(O::Picks{ 1, 3, 2, 1 }, own) == own);  // never fewer than RaceMenu's own
    }

    // IniSwitch: RaceMenu Enhancer's own settings
    CHECK(util::IniSwitch("\xEF\xBB\xBF[Widget]\r\nMatchRaceSex = false\r\n", "Widget", "MatchRaceSex") == false);
    CHECK(util::IniSwitch("[widget]\nmatchracesex=1", "Widget", "MatchRaceSex") == true);
    CHECK(!util::IniSwitch("[Colour]\nMatchRaceSex = false\n[Widget]\n; MatchRaceSex = false\nMatchRaceSex2 = false", "Widget", "MatchRaceSex"));
    CHECK(!util::IniSwitch("", "Widget", "MatchRaceSex") && !util::IniSwitch("[Widget]\nMatchRaceSex = maybe", "Widget", "MatchRaceSex"));

    // PlayerBones: what goes back after an NPC session
    {
        using V = PlayerBonesCore::Value;
        using Places = std::vector<std::size_t>;
        const V here{ true, false }, gone{ false, false }, shoeGone{ false, true };
        CHECK(PlayerBonesCore::GoBack({}, true).empty() && PlayerBonesCore::GoBack({ here, here }, true).empty());
        CHECK(PlayerBonesCore::GoBack({ gone }, true) == Places{ 0 });
        CHECK(PlayerBonesCore::GoBack({ gone, gone, shoeGone }, true) == (Places{ 0, 1, 2 }));
        CHECK(PlayerBonesCore::GoBack({ gone, gone, shoeGone }, false) == (Places{ 0, 1 }));  // other shoes on
        CHECK(PlayerBonesCore::GoBack({ here, gone, gone }, true) == (Places{ 1, 2 }));       // one came again by itself
        CHECK(PlayerBonesCore::GoBack({ here, here, gone }, true).empty());                   // a script took its own off
        CHECK(PlayerBonesCore::GoBack({ shoeGone }, false).empty());
    }

    // AnsiExact: the log file check
    CHECK(AnsiExact(L"C:\\Users\\Me\\Documents"));
    CHECK(AnsiExact(L""));
    CHECK(!AnsiExact(kJapaneseWide) || WideCodePage());

    std::printf("ShowRaceMenu NPC tests: %d of %d checks passed (code page %u)\n", g_checked - g_failed, g_checked, ::GetACP());
    return g_failed;
}
