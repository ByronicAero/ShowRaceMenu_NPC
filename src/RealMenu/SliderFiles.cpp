// SliderFiles - RaceMenu's slider files (morphs.ini, .tri): expressions and sliders for head parts that come without them.

#include "Internal.h"

namespace RealMenu
{
    // Why: Expressions on Nyrified Riverwood Delphine moved only the mouth.
    // RaceMenu's Expressions sliders (COtR addon's sliders\Trixter.ini: female EXPR_<name>, male EXPR1_<name>) move morphs of
    // the extra tris a morphs.ini names for a part's face slider (chargen) tri path. Nyrified's head (3832 vertices, HPH
    // mesh) names the vanilla path, whose expression tri has 996 vertices - skee skips a tri of another vertex count
    // (TRIFile::Apply), so only the vanilla mouth moved. Here: a part with no expression tri of its own vertex count gets a
    // copy of its OWN expression tri (the game's dialogue faces) with the morphs renamed EXPR_ / EXPR1_, named in a
    // morphs.ini in its plugin's FaceGenMorphs folder (skee reads <plugin>\morphs.ini of every loaded plugin, lines add up).
    // '#' - skee 0.5.0 does not take ';' as a comment (skee.log 'ReadMorphs Error - Line (1) ... no left-hand side');
    // files written before start with kExprMarkOld (still ours: read past / deleted the same way)
    constexpr const char* kExprMark = "# ShowRaceMenu NPC - expressions for replacer heads (written at game start)";
    constexpr const char* kExprMarkOld = "; ShowRaceMenu NPC - expressions for replacer heads (written at game start)";
    // First line of our old files in FaceGenMorphs\<plugin>\ (a plugin's BSA list copied loose) - deleted
    // at plugin load since 0.5.81
    constexpr const char* kBsaCopyMark = "# ShowRaceMenu NPC - loose copy of this plugin's morphs.ini from its BSA (RaceMenu reads loose ones only)";
    // First line of Meshes\ShowRaceMenuNPC\morphs.ini (plugins' BSA-only morph lists, CopyBsaMorphInis)
    constexpr const char* kListMark = "# ShowRaceMenu NPC - RaceMenu morph lists of plugins whose list is only in their BSA (written at game start)";

    // Why: our morph lists go in a ShowRaceMenuNPC folder, not in other plugins' FaceGenMorphs folders.
    // Skee64 0.4.20 FaceMorphInterface::ReadMorphs (re-notes 'skee 0.4.20 morph lists') is hooked; at its first call
    // (LoadMods, kDataLoaded) it also reads our two list files. skee takes the 3 path strings BY VALUE and destroys them -
    // each part is <= 15 chars, so the text stays inside the string object (no heap block crosses the two DLLs' runtimes).
    // Its address per RaceMenu build: Skee::Get().readMorphs (0.4.20 B9120, 0.4.16 5C270).
    using ReadMorphsFn = void (*)(void* a_this, std::string* a_fixedPath, std::string* a_modName, std::string* a_fileName);

    ReadMorphsFn g_readMorphs = nullptr;    // skee's original (MinHook trampoline)
    void*        g_morphInterface = nullptr;  // skee's FaceMorphInterface - set at its first ReadMorphs

    // one of our list files: its path (fixedPath + modName + fileName for skee) and its Data path for writing
    struct ListFile
    {
        std::string_view a, b, c;
        const char*      data;
    };

    constexpr ListFile kBsaList{ "Meshes\\ShowRace", "MenuNPC\\", "morphs.ini", "Data/meshes/ShowRaceMenuNPC/morphs.ini" };
    constexpr ListFile kExprList{ "Meshes\\ShowRace", "MenuNPC\\", "expressions.ini", "Data/meshes/ShowRaceMenuNPC/expressions.ini" };
    constexpr ListFile kRaceList{ "Meshes\\ShowRace", "MenuNPC\\", "races.ini", "Data/meshes/ShowRaceMenuNPC/races.ini" };
    constexpr const char* kExprSliders = "exprsliders.ini";  // next to it: the slider file it names

    static_assert(kBsaList.a.size() <= 15 && kBsaList.b.size() <= 15 && kBsaList.c.size() <= 15 && kExprList.c.size() <= 15 && kRaceList.c.size() <= 15,
        "skee frees these strings - they must fit std::string's inline buffer");

    // skee reads one of our list files into its morph map (duplicates are ignored there).
    void ReadOurList(void* a_this, const ListFile& a_file, ReadMorphsFn a_read = nullptr)
    {
        const auto read = a_read ? a_read : g_readMorphs;
        if (!read || !a_this) {
            return;
        }
        alignas(std::string) std::byte raw[3][sizeof(std::string)];
        auto* fixedPath = ::new (static_cast<void*>(raw[0])) std::string(a_file.a);
        auto* modName = ::new (static_cast<void*>(raw[1])) std::string(a_file.b);
        auto* fileName = ::new (static_cast<void*>(raw[2])) std::string(a_file.c);
        if (fixedPath->capacity() > 15 || modName->capacity() > 15 || fileName->capacity() > 15) {
            std::destroy_at(fixedPath);  // not inline (another STL?) - never handed to skee
            std::destroy_at(modName);
            std::destroy_at(fileName);
            logger::warn("RealMenu: morph list {} not read - its path strings are not inline", a_file.data);
            return;
        }
        read(a_this, fixedPath, modName, fileName);  // skee destroys all three (inline text - nothing freed)
    }

    // RaceMenu lists its extra sliders by race: COtR's only for the DZ races. A fitted head is COtR's on a vanilla race, where most of the
    // listed ones are made for other heads and do nothing. It gets the list of the DZ race of the same name instead, in the menu
    // and when RaceMenu puts the values on a new head.
    std::unordered_map<RE::TESRace*, RE::TESRace*> g_sliderRace;  // race -> its DZ race. Written once at kDataLoaded
    thread_local RE::TESRace*                      t_sliderRace = nullptr;  // the DZ race while the values of a fitted head go on

    using SliderVector = std::vector<std::shared_ptr<void>>;  // skee's SliderList
    using SliderListFn = SliderVector* (*)(void*, RE::TESRace*, std::uint8_t);
    using SliderOfFn = void* (*)(void*, void*, RE::TESRace*, std::uint8_t, void*);
    using ApplyMorphFn = void (*)(void*, RE::TESNPC*, void*, void*);
    using ApplyMorphsFn = void (*)(void*, RE::TESNPC*, void*);

    SliderListFn  g_sliderList = nullptr;
    SliderOfFn    g_sliderOf = nullptr;
    ApplyMorphFn  g_applyMorph = nullptr;
    ApplyMorphsFn g_applyMorphs = nullptr;

    using UpdateMorphFn = std::uintptr_t (*)(RE::TESNPC*, void*, void*);

    UpdateMorphFn g_updateMorph = nullptr;  // RaceMenu 0.5.0 only

    // The DZ race whose sliders fit a_npc's head on a_race (null: RaceMenu's own list is right).
    RE::TESRace* SliderRaceOf(RE::TESNPC* a_npc, RE::TESRace* a_race)
    {
        const auto it = a_npc && a_npc->IsFemale() ? g_sliderRace.find(a_race) : g_sliderRace.end();
        if (it == g_sliderRace.end()) {
            return nullptr;
        }
        for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
            if (auto part = a_npc->headParts[i]; part && part->type == RE::BGSHeadPart::HeadPartType::kFace && FittedPart(part)) {
                return it->second;
            }
        }
        return nullptr;
    }

    // skee's CreateSliderList (the menu fills its lists): the two races' lists change places, nothing is copied. The next call for
    // either race builds it anew.
    SliderVector* SliderListHook(void* a_this, RE::TESRace* a_race, std::uint8_t a_sex)
    {
        // Not in a session: the player, who can wear such a head from a preset
        const auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        const auto other = npc && a_sex == 1 ? SliderRaceOf(npc->GetActorBase(), a_race) : nullptr;
        const auto theirs = other ? g_sliderList(a_this, other, a_sex) : nullptr;
        const auto mine = g_sliderList(a_this, a_race, a_sex);
        if (theirs && mine && theirs != mine && !theirs->empty()) {
            logger::info("RealMenu: {} - RaceMenu lists the {} extra sliders of {} (made for its head) instead of the {} of {}", npc->GetDisplayFullName(),
                theirs->size(), other->GetFormEditorID(), mine->size(), a_race->GetFormEditorID());
            theirs->swap(*mine);
        }
        return mine;
    }

    // skee's GetSlider (a saved value's slider by name).
    void* SliderOfHook(void* a_this, void* a_out, RE::TESRace* a_race, std::uint8_t a_sex, void* a_name)
    {
        return g_sliderOf(a_this, a_out, t_sliderRace ? t_sliderRace : a_race, a_sex, a_name);
    }

    // skee's ApplyMorph (one head part) / ApplyMorphs (the whole head).
    void ApplyMorphHook(void* a_this, RE::TESNPC* a_npc, void* a_part, void* a_face)
    {
        const auto before = std::exchange(t_sliderRace, SliderRaceOf(a_npc, a_npc ? a_npc->race : nullptr));
        g_applyMorph(a_this, a_npc, a_part, a_face);
        t_sliderRace = before;
    }

    void ApplyMorphsHook(void* a_this, RE::TESNPC* a_npc, void* a_face)
    {
        const auto before = std::exchange(t_sliderRace, SliderRaceOf(a_npc, a_npc ? a_npc->race : nullptr));
        g_applyMorphs(a_this, a_npc, a_face);
        t_sliderRace = before;
    }

    // RaceMenu 0.5.0's UpdateMorph (one head part) has its own copy of ApplyMorph inside, so ApplyMorphHook never sees that call.
    std::uintptr_t UpdateMorphHook(RE::TESNPC* a_npc, void* a_part, void* a_face)
    {
        const auto before = std::exchange(t_sliderRace, SliderRaceOf(a_npc, a_npc ? a_npc->race : nullptr));
        const auto result = g_updateMorph(a_npc, a_part, a_face);
        t_sliderRace = before;
        return result;
    }

    // RaceMenu 0.5.0's menu code has its own copy of CreateSliderList inside, so SliderListHook never sees that call. The copy
    // becomes a call of the function itself: race rdi, sex sil, the list back in rsi, edi -1 as the copy leaves it.
    constexpr std::uintptr_t kMenuListCopy = 0x2BC14B;
    constexpr std::uintptr_t kMenuListAfter = 0x2BC2CB;
    constexpr const char*    kMenuListBytes = "48897c243840887424304c8d442438488d542450488d0d";
    constexpr const char*    kMenuListAfterBytes = "488935e65648004885f60f840f090000";
    constexpr std::uintptr_t kUpdateMorph = 0x2B9B70;
    constexpr const char*    kUpdateMorphBytes = "488bc453565741544155415641574881ec600200000f2970b80f2978a8440f29";

    void CallSliderListInMenu(std::uintptr_t a_list)
    {
        std::array<std::uint8_t, 25> code{
            0x48, 0x8B, 0xD7,              // mov rdx, rdi
            0x44, 0x0F, 0xB6, 0xC6,        // movzx r8d, sil
            0xE8, 0, 0, 0, 0,              // call CreateSliderList
            0x48, 0x8B, 0xF0,              // mov rsi, rax
            0xBF, 0xFF, 0xFF, 0xFF, 0xFF,  // mov edi, -1
            0xE9, 0, 0, 0, 0,              // jmp kMenuListAfter
        };
        const auto call = static_cast<std::int32_t>(static_cast<std::int64_t>(a_list) - static_cast<std::int64_t>(kMenuListCopy + 12));
        const auto jump = static_cast<std::int32_t>(kMenuListAfter - (kMenuListCopy + code.size()));
        std::memcpy(code.data() + 8, &call, sizeof(call));
        std::memcpy(code.data() + 21, &jump, sizeof(jump));
        REL::safe_write(Skee::Base() + kMenuListCopy, code.data(), code.size());
    }

    // skee's CreateSliderList, GetSlider, ApplyMorph, ApplyMorphs per RaceMenu build: same arguments and result in all of them. races = its
    // ReadRaces (a plugin's races.ini: which race has which slider file), called like ReadMorphs.
    struct SliderBuild
    {
        const char*    name;
        std::uintptr_t list, of, morph, morphs;
        const char *   listBytes, *ofBytes, *morphBytes, *morphsBytes;
        std::uintptr_t races;
        const char*    racesBytes;
    };

    constexpr SliderBuild kSliderBuilds[] = {
        { "0.4.20", 0xBCCE0, 0xBCA60, 0xBD160, 0xBD6D0, "44884424184889542410555356574156488d6c24c94881ec90000000", "48895c240844884c242055565741564157488d6c24d14881ecc00000",
            "488bc4488958085556574154415541564157488da878feffff4881ec50020000", "488bc4488958085556574154415541564157488da808feffff4881ecc0020000",
            0xB9BD0, "40555356574154415541564157488dac2438f9ffff4881ecc8070000" },
        { "0.4.20 GOG", 0xBCFB0, 0xBCD30, 0xBD430, 0xBD9A0, "44884424184889542410555356574156488d6c24c94881ec90000000", "48895c240844884c242055565741564157488d6c24d14881ecc00000",
            "488bc4488958085556574154415541564157488da878feffff4881ec50020000", "488bc4488958085556574154415541564157488da808feffff4881ecc0020000",
            0xB9EA0, "40555356574154415541564157488dac2438f9ffff4881ecc8070000" },
        { "0.4.16", 0x5F060, 0x5ECB0, 0x5F480, 0x5F9E0, "48895c242044884424184889542410555657488d6c24b94881ec90000000", "44884c2420555356574156488d6c24d14881ecb0000000488b05",
            "488bc4488958085556574154415541564157488da868feffff4881ec60020000", "488bc4488958085556574154415541564157488da828feffff4881eca0020000",
            0x5CA10, "40555356574154415541564157488dac2468faffff4881ec98060000" },
        { "UBE 2.0 (SE)", 0x62140, 0x61D80, 0x62520, 0x62AD0, "44884424184889542410555356574156488d6c24c94881ec90000000", "48895c240844884c242055565741564157488d6c24d14881ecd00000",
            "488bc4488958085556574154415541564157488da878feffff4881ec50020000", "488bc4488958085556574154415541564157488da848feffff4881ec80020000",
            0x5F8E0, "40555356574154415541564157488dac2468faffff4881ec98060000" },
        { "0.5.0", 0xCCEE0, 0xCCA20, 0xCD3C0, 0xCDE30, "4488442418488954241048894c240855535657488bec4883ec78", "48895c240844884c242055565741564157488d6c24d14881eca0000000",
            "488bc4488958085556574154415541564157488da878feffff4881ec50020000", "488bc4488958085556574154415541564157488da868feffff4881ec60020000",
            0xC9750, "40555356574154415541564157488dac2428feffff4881ecd8020000" },
    };

    // The row of the RaceMenu that runs (null: not a known one). Looked at once: the hooks below change the bytes it goes by.
    const SliderBuild* KnownSliderBuild()
    {
        static const SliderBuild* const known = []() -> const SliderBuild* {
            const auto build = std::ranges::find_if(kSliderBuilds, [](const SliderBuild& a_b) {
                return Skee::CodeIs(a_b.list, a_b.listBytes) && Skee::CodeIs(a_b.of, a_b.ofBytes) && Skee::CodeIs(a_b.morph, a_b.morphBytes) &&
                       Skee::CodeIs(a_b.morphs, a_b.morphsBytes);
            });
            return build == std::end(kSliderBuilds) ? nullptr : build;
        }();
        return known;
    }

    // Main thread, kDataLoaded: the pairs of races, then the four hooks (all or none; not on a RaceMenu build that is not listed).
    void GiveFittedHeadSliders()
    {
        auto& races = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRace>();
        std::unordered_map<RE::TESRace*, RE::TESRace*> pairs;
        for (auto dz : races) {
            const std::string id = dz && dz->GetFormEditorID() ? dz->GetFormEditorID() : "";
            const auto        cut = id.find('_');
            if (_strnicmp(id.c_str(), "00DZ", 4) != 0 || cut == std::string::npos) {
                continue;
            }
            for (auto race : races) {
                if (race && race->GetFormEditorID() && _stricmp(race->GetFormEditorID(), id.c_str() + cut + 1) == 0) {
                    pairs.emplace(race, dz);
                }
            }
        }
        if (pairs.empty()) {
            return;  // no COtR races
        }
        struct Hook
        {
            std::uintptr_t rva;
            void*          to;
            void**         original;
        };
        const auto build = KnownSliderBuild();
        if (!build) {
            logger::warn("RealMenu: RaceMenu's slider list code is not a known one - fitted heads keep the slider list of their race");
            return;
        }
        const bool copies = std::string_view(build->name) == "0.5.0";  // it has two of the four built into their callers as well
        if (copies && (!Skee::CodeIs(kMenuListCopy, kMenuListBytes) || !Skee::CodeIs(kMenuListAfter, kMenuListAfterBytes) ||
                          !Skee::CodeIs(kUpdateMorph, kUpdateMorphBytes))) {
            logger::warn("RealMenu: RaceMenu's menu code is not the known one - fitted heads keep the slider list of their race");
            return;
        }
        std::vector<Hook> hooks{
            { build->list, reinterpret_cast<void*>(&SliderListHook), reinterpret_cast<void**>(&g_sliderList) },
            { build->of, reinterpret_cast<void*>(&SliderOfHook), reinterpret_cast<void**>(&g_sliderOf) },
            { build->morph, reinterpret_cast<void*>(&ApplyMorphHook), reinterpret_cast<void**>(&g_applyMorph) },
            { build->morphs, reinterpret_cast<void*>(&ApplyMorphsHook), reinterpret_cast<void**>(&g_applyMorphs) },
        };
        if (copies) {
            hooks.push_back({ kUpdateMorph, reinterpret_cast<void*>(&UpdateMorphHook), reinterpret_cast<void**>(&g_updateMorph) });
        }
        const auto init = MH_Initialize();
        bool       good = init == MH_OK || init == MH_ERROR_ALREADY_INITIALIZED;
        for (const auto& h : hooks) {
            good = good && MH_CreateHook(reinterpret_cast<void*>(Skee::Base() + h.rva), h.to, h.original) == MH_OK;
        }
        for (const auto& h : hooks) {
            good = good && MH_EnableHook(reinterpret_cast<void*>(Skee::Base() + h.rva)) == MH_OK;
        }
        if (!good) {
            logger::error("RealMenu: RaceMenu's slider list could not be hooked - fitted heads keep the slider list of their race");
            return;  // no pairs: the hooks that are in pass everything on
        }
        if (copies) {
            CallSliderListInMenu(build->list);
        }
        g_sliderRace = std::move(pairs);
        logger::info("RealMenu: fitted heads get the sliders of the DZ race of the same name ({} races, RaceMenu {})", g_sliderRace.size(), build->name);
    }

    // skee's ReadMorphs (one call per plugin in LoadMods): our lists first, once.
    void ReadMorphsHook(void* a_this, std::string* a_fixedPath, std::string* a_modName, std::string* a_fileName)
    {
        if (!g_morphInterface && a_this) {
            g_morphInterface = a_this;
            ReadOurList(a_this, kBsaList);
            ReadOurList(a_this, kExprList);
            logger::info("RealMenu: RaceMenu reads our morph lists (Meshes\\ShowRaceMenuNPC\\morphs.ini + expressions.ini)");
        }
        g_readMorphs(a_this, a_fixedPath, a_modName, a_fileName);
    }

    // NiBinaryStream::read(T*, count) reads count * sizeof(T)
    // bytes - every read here goes through char* with a byte count (uint32 / float pointers read 4x too much).
    std::optional<TriFile> ReadTri(const std::string& a_path)
    {
        GameFile inFile(util::InMeshes(a_path));
        auto& in = *inFile;
        char                         magic[8]{};
        TriFile                      tri;
        if (!in.good() || !in.read(magic, 8) || std::memcmp(magic, "FRTRI003", 8) != 0 || !in.read(reinterpret_cast<char*>(tri.head.data()), sizeof(tri.head))) {
            return std::nullopt;
        }
        const auto n = tri.head[0], tris = tri.head[1], quads = tri.head[2], uv = tri.head[5], morphs = tri.head[7];
        if (quads != 0 || n == 0 || morphs > 512) {
            return std::nullopt;  // skee's reader assumes no quads too
        }
        tri.geometry.resize(static_cast<std::size_t>(n) * 12 + static_cast<std::size_t>(tris) * 12 * 2 + static_cast<std::size_t>(uv) * 8);
        if (!tri.geometry.empty() && !in.read(tri.geometry.data(), static_cast<std::uint32_t>(tri.geometry.size()))) {
            return std::nullopt;
        }
        for (std::uint32_t i = 0; i < morphs; ++i) {
            std::uint32_t len = 0;
            TriMorph      m;
            if (!in.read(reinterpret_cast<char*>(&len), 4) || len == 0 || len > 256) {
                return std::nullopt;
            }
            std::string name(len, '\0');
            if (!in.read(name.data(), len) || !in.read(reinterpret_cast<char*>(&m.mult), 4)) {
                return std::nullopt;
            }
            m.name = name.c_str();  // stops at its trailing zero
            m.data.resize(static_cast<std::size_t>(n) * 6);
            if (!in.read(m.data.data(), static_cast<std::uint32_t>(m.data.size()))) {
                return std::nullopt;
            }
            tri.morphs.push_back(std::move(m));
        }
        return tri;
    }

    // The reference vertices of the morph file a_path (relative to Meshes\\). Empty: not there.
    std::vector<RE::NiPoint3> TriPoints(const std::string& a_path)
    {
        const auto                tri = a_path.empty() ? std::nullopt : ReadTri(a_path);
        std::vector<RE::NiPoint3> out(tri ? tri->head[0] : 0);
        if (!out.empty()) {
            std::memcpy(out.data(), tri->geometry.data(), out.size() * sizeof(RE::NiPoint3));
        }
        return out;
    }

    // A tri with any EXPR / EXPR1 morph (an expression tri for RaceMenu's Expressions sliders) and its vertex count.
    bool HasExprMorphs(const std::string& a_path, std::uint32_t& a_vertices)
    {
        const auto tri = ReadTri(a_path);
        if (!tri) {
            return false;
        }
        a_vertices = tri->head[0];
        return std::ranges::any_of(tri->morphs, [](const TriMorph& a_m) { return _strnicmp(a_m.name.c_str(), "EXPR", 4) == 0; });
    }

    // a_tri with every morph renamed a_prefix + name (no modifiers), into a_out. False if it can't be written.
    bool WriteExprTri(const TriFile& a_tri, const char* a_prefix, const std::filesystem::path& a_out)
    {
        std::error_code ec;
        std::filesystem::create_directories(a_out.parent_path(), ec);
        std::ofstream out(a_out, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        auto head = a_tri.head;
        head[8] = 0;  // no modifiers
        head[9] = 0;
        out.write("FRTRI003", 8);
        out.write(reinterpret_cast<const char*>(head.data()), sizeof(head));
        out.write(a_tri.geometry.data(), static_cast<std::streamsize>(a_tri.geometry.size()));
        for (const auto& m : a_tri.morphs) {
            const std::string name = std::string(a_prefix) + m.name;
            const auto        len = static_cast<std::uint32_t>(name.size() + 1);
            out.write(reinterpret_cast<const char*>(&len), 4);
            out.write(name.c_str(), len);
            out.write(reinterpret_cast<const char*>(&m.mult), 4);
            out.write(m.data.data(), static_cast<std::streamsize>(m.data.size()));
        }
        return static_cast<bool>(out);
    }

    // Morph lists as read for the replacer expressions: chargen path (lower) -> the vertex counts expression tris of its
    // list entries cover / its list entries (mods' + BSA lists).
    struct ExprLists
    {
        std::unordered_map<std::string, std::set<std::uint32_t>>  covered;
        std::unordered_map<std::string, std::vector<std::string>> listed;
    };

    // One morph list file read for 'extension' lines (a mod's own FaceGenMorphs\<plugin>\morphs.ini, or our BSA lists)
    void ScanExprList(const std::filesystem::path& a_ini, ExprLists& a_lists)
    {
        auto& listed = a_lists.listed;
        auto& covered = a_lists.covered;
        std::ifstream in(a_ini);
        std::string   line;
        bool          first = true;
        while (std::getline(in, line)) {
            if (std::exchange(first, false) && (line.starts_with(kExprMark) || line.starts_with(kExprMarkOld) || line.starts_with(kBsaCopyMark))) {
                return;  // an old file of ours (deleted at plugin load; left only if that failed)
            }
            const auto low = Lower(line);
            const auto eq = low.find('=');
            if (low.rfind("extension", 0) != 0 || eq == std::string::npos) {
                continue;
            }
            std::vector<std::string> items;
            std::stringstream        ss(line.substr(eq + 1));
            for (std::string item; std::getline(ss, item, ',');) {
                item.erase(0, item.find_first_not_of(" \t"));
                item.erase(item.find_last_not_of(" \t\r") + 1);
                if (!item.empty()) {
                    items.push_back(item);
                }
            }
            if (items.size() < 2) {
                continue;
            }
            auto& list = listed[Lower(items[0])];  // every list entry, for same-mesh paths below
            for (std::size_t i = 1; i < items.size(); ++i) {
                if (std::ranges::none_of(list, [&](const std::string& a_e) { return _stricmp(a_e.c_str(), items[i].c_str()) == 0; })) {
                    list.push_back(items[i]);
                }
            }
            auto& counts = covered[Lower(items[0])];
            for (std::size_t i = 1; i < items.size(); ++i) {
                std::uint32_t n = 0;
                if (HasExprMorphs("actors\\character\\FaceGenMorphs\\morphs\\" + items[i], n)) {
                    counts.insert(n);
                }
            }
        }
    }

    // Why: on Chooey's Eudora RaceMenu's extra sliders barely moved the face.
    // Its face part's chargen tri 'CCAssets\Head\FemaleHeadCharGen.tri' (3832, HPH mesh) has no list - every add-on
    // (HPH, ECE, RaceMenu, COtR, LDD) lists 'KL\High Poly Head\FemaleHeadCharGen.tri'. A face / eyes / brows chargen path
    // with no list gets the list of a listed path of the same part type whose tri has the same mesh (vertex count and
    // reference vertices close, mean < 1.5 like 0.5.64 - another vertex order would tear it). Lines go in expressions.ini.
    // Returns how many paths got a list; a_lines gets their 'extension' lines.
    int AddSameMeshLists(ExprLists& a_lists, std::vector<std::string>& a_lines)
    {
        auto& listed = a_lists.listed;
        auto& covered = a_lists.covered;
        auto& sameMeshLines = a_lines;
        int   sameMesh = 0;
        using HT = RE::BGSHeadPart::HeadPartType;
        using HM = RE::BGSHeadPart::MorphIndices;
        struct PathInfo
        {
            std::string path;
            HT          type;
        };
        std::map<std::string, PathInfo> paths;  // chargen path (lower) -> as written + part type
        for (auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
            const auto type = part ? part->type.get() : HT::kMisc;
            const char* chargen = part ? part->morphs[HM::kChargenMorph].GetModel() : nullptr;
            if (part && chargen && *chargen && (type == HT::kFace || type == HT::kEyes || type == HT::kEyebrows)) {
                paths.emplace(Lower(chargen), PathInfo{ chargen, type });
            }
        }
        std::unordered_map<std::string, std::uint32_t>      counts;  // tri vertex count (0 = unreadable)
        std::unordered_map<std::string, std::vector<float>> refs;    // tri reference vertices
        auto vertexCount = [&](const std::string& a_key, const std::string& a_path) {
            if (auto it = counts.find(a_key); it != counts.end()) {
                return it->second;
            }
            std::uint32_t                count = 0;
            GameFile inFile(util::InMeshes(a_path));
            auto& in = *inFile;
            char                         head[12]{};
            if (in.good() && in.read(head, 12) && std::memcmp(head, "FRTRI003", 8) == 0) {
                std::memcpy(&count, head + 8, 4);
            }
            counts.emplace(a_key, count);
            return count;
        };
        auto refVerts = [&](const std::string& a_key, const std::string& a_path) -> const std::vector<float>& {
            if (auto it = refs.find(a_key); it != refs.end()) {
                return it->second;
            }
            std::vector<float> v;
            if (auto tri = ReadTri(a_path)) {
                v.resize(static_cast<std::size_t>(tri->head[0]) * 3);
                std::memcpy(v.data(), tri->geometry.data(), v.size() * sizeof(float));
            }
            return refs.emplace(a_key, std::move(v)).first->second;
        };
        for (const auto& [key, info] : paths) {
            if (listed.contains(key)) {
                continue;  // it has a list of its own
            }
            const auto n = vertexCount(key, info.path);
            if (n == 0) {
                continue;
            }
            const std::string* best = nullptr;
            double             bestMean = 1.5;
            for (const auto& [other, otherInfo] : paths) {
                const auto l = listed.find(other);
                if (other == key || otherInfo.type != info.type || l == listed.end() || l->second.empty() || vertexCount(other, otherInfo.path) != n) {
                    continue;
                }
                const auto& mine = refVerts(key, info.path);
                const auto& theirs = refVerts(other, otherInfo.path);
                if (mine.empty() || mine.size() != theirs.size()) {
                    continue;
                }
                double sum = 0.0;
                for (std::size_t i = 0; i + 2 < mine.size(); i += 3) {
                    const double dx = mine[i] - theirs[i], dy = mine[i + 1] - theirs[i + 1], dz = mine[i + 2] - theirs[i + 2];
                    sum += std::sqrt(dx * dx + dy * dy + dz * dz);
                }
                const double mean = sum / static_cast<double>(n);
                if (mean < bestMean) {
                    bestMean = mean;
                    best = &other;
                }
            }
            if (!best) {
                continue;
            }
            const auto& entries = listed.at(*best);
            std::string line;
            for (const auto& e : entries) {  // skee reads at most 1023 chars a line - several lines of one path add up
                if (!line.empty() && line.size() + e.size() + 2 > 900) {
                    sameMeshLines.push_back(std::move(line));
                    line.clear();
                }
                line += (line.empty() ? "extension = " + info.path : std::string()) + ", " + e;
            }
            if (!line.empty()) {
                sameMeshLines.push_back(std::move(line));
            }
            auto& got = covered[key];  // its new list may hold expression tris - no copy of ours then
            for (const auto& e : entries) {
                std::uint32_t c = 0;
                if (HasExprMorphs("actors\\character\\FaceGenMorphs\\morphs\\" + e, c)) {
                    got.insert(c);
                }
            }
            ++sameMesh;
            logger::info("RealMenu: RaceMenu sliders for '{}' ({} vertices) - no morph list names it; '{}' has the same mesh (mean {:.2f}): "
                         "its {} list entries used",
                info.path, n, paths.at(*best).path, bestMean, entries.size());
        }
        return sameMesh;
    }

    std::wstring TriKey(const std::filesystem::path& a_tri);

    // A fitted part (FittedPart) whose mesh has more vertices than the COtR part it was made from: its own face slider tri.
    struct CarriedTri
    {
        std::string                donor;    // the COtR part's face slider tri
        std::uint32_t              donorVertices = 0;
        std::string                name;     // file name part
        TriFile                    own;      // its expression tri (mesh data)
        std::vector<std::array<std::pair<std::uint32_t, float>, 4>> nearest;  // own vertex -> the donor vertices next to it, their share
        std::vector<std::string>   extras;   // RaceMenu's extra slider files of the COtR part
    };

    std::map<std::string, CarriedTri> g_carried;  // its new face slider tri (lower case) -> where it is from. Filled at kDataLoaded, only read after it

    // Which piece (a tooth, the gums, the tongue) each vertex of a_tri's mesh belongs to: pieces share no triangle and no point.
    std::vector<std::uint32_t> PiecesOf(const TriFile& a_tri)
    {
        const auto                 n = a_tri.head[0], tris = a_tri.head[1];
        std::vector<std::uint32_t> up(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            up[i] = i;
        }
        auto root = [&up](std::uint32_t a_i) {
            while (up[a_i] != a_i) {
                a_i = up[a_i] = up[up[a_i]];
            }
            return a_i;
        };
        std::map<std::array<std::int32_t, 3>, std::uint32_t> at;  // the same point twice (texture seams) = one piece
        for (std::uint32_t i = 0; i < n; ++i) {
            float v[3];
            std::memcpy(v, a_tri.geometry.data() + static_cast<std::size_t>(i) * 12, 12);
            const auto [it, fresh] = at.try_emplace({ std::lround(v[0] * 1000.0f), std::lround(v[1] * 1000.0f), std::lround(v[2] * 1000.0f) }, i);
            if (!fresh) {
                up[root(i)] = root(it->second);
            }
        }
        for (std::uint32_t t = 0; t < tris; ++t) {
            std::uint32_t v[3];
            std::memcpy(v, a_tri.geometry.data() + static_cast<std::size_t>(n) * 12 + static_cast<std::size_t>(t) * 12, 12);
            if (v[0] < n && v[1] < n && v[2] < n) {
                up[root(v[0])] = root(v[1]);
                up[root(v[1])] = root(v[2]);
            }
        }
        for (std::uint32_t i = 0; i < n; ++i) {
            up[i] = root(i);
        }
        return up;
    }

    // a_donor's morphs for a_to's mesh: every vertex moves like the donor vertices next to it.
    TriFile CarryMorphs(const TriFile& a_donor, const CarriedTri& a_to)
    {
        TriFile out;
        out.head = a_to.own.head;
        out.head[7] = static_cast<std::uint32_t>(a_donor.morphs.size());
        out.geometry = a_to.own.geometry;
        for (const auto& m : a_donor.morphs) {
            TriMorph moved{ m.name, m.mult, std::vector<char>(a_to.nearest.size() * 6) };
            for (std::size_t i = 0; i < a_to.nearest.size(); ++i) {
                float sum[3]{};
                for (const auto& [vertex, share] : a_to.nearest[i]) {
                    std::int16_t d[3];
                    std::memcpy(d, m.data.data() + static_cast<std::size_t>(vertex) * 6, 6);
                    for (int k = 0; k < 3; ++k) {
                        sum[k] += d[k] * share;
                    }
                }
                const std::int16_t out3[3]{ static_cast<std::int16_t>(std::lround(sum[0])), static_cast<std::int16_t>(std::lround(sum[1])),
                    static_cast<std::int16_t>(std::lround(sum[2])) };
                std::memcpy(moved.data.data() + i * 6, out3, 6);
            }
            out.morphs.push_back(std::move(moved));
        }
        return out;
    }

    // a_tri without its movements: they are in memory (BorrowedSliders), but RaceMenu's sculpting reads a part's points and triangles from its
    // face slider file.
    TriFile ShapeOnly(const TriFile& a_tri)
    {
        TriFile out;
        out.head = a_tri.head;
        out.head[7] = 0;
        out.geometry = a_tri.geometry;
        return out;
    }

    // The face slider file a_path with its movements, also where those are only in memory.
    std::optional<TriFile> SliderTri(const std::string& a_path)
    {
        const auto it = g_morphCallsHooked ? g_carried.find(Lower(a_path)) : g_carried.end();
        if (it == g_carried.end()) {
            return ReadTri(a_path);
        }
        const auto donor = ReadTri(it->second.donor);
        return donor ? std::optional(CarryMorphs(*donor, it->second)) : std::nullopt;
    }

    // Main thread, kDataLoaded: Redguarddiaspora's women's mouths, eyes and lashes name no face slider tri, so face sliders and RaceMenu's
    // Expressions leave them behind. They are COtR's parts: lashes with the same vertices get COtR's tri, mouth and eyes
    // (more vertices, the same place) a copy of it made for them. Needs the COtR addon; without it they stay as they are.
    void GiveFittedPartsMorphs()
    {
        using M = RE::BGSHeadPart::MorphIndices;
        constexpr std::pair<std::string_view, const char*> kDonors[] = { { "mouth", "!COR\\Mouth\\MouthHumanFChargen.tri" },
            { "eyesfemale", "!COR\\Eyes\\EyesFemaleChargen.tri" }, { "lashes", "!COR\\Lashes\\EyeFemaleLashesChargen.tri" } };
        g_carried.clear();
        for (auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            const char* chargen = part ? part->morphs[M::kChargenMorph].GetModel() : nullptr;
            const char* id = part ? part->GetFormEditorID() : nullptr;
            if (!expr || !*expr || !id || !*id || (chargen && *chargen) || !FittedPart(part) || !part->flags.all(RE::BGSHeadPart::Flag::kFemale)) {
                continue;
            }
            const auto file = Lower(expr).substr(Lower(expr).find_last_of('\\') + 1);
            const auto from = std::ranges::find_if(kDonors, [&](const auto& a_d) { return file.find(a_d.first) != std::string::npos; });
            if (from == std::end(kDonors)) {
                continue;
            }
            auto donor = ReadTri(from->second);
            auto own = donor ? ReadTri(expr) : std::nullopt;
            if (!donor || !own) {
                continue;
            }
            const auto n = own->head[0], d = donor->head[0];
            if (n == d) {
                part->morphs[M::kChargenMorph].SetModel(from->second);
                logger::info("RealMenu: fitted part {} [{:08X}] - face slider morphs '{}' used ({} vertices)", id, part->GetFormID(), from->second, n);
                continue;
            }
            CarriedTri c{ from->second, d, id, std::move(*own), {}, {} };
            c.nearest.resize(n);
            std::vector<RE::NiPoint3> mine(n), theirs(d);
            std::memcpy(mine.data(), c.own.geometry.data(), n * sizeof(RE::NiPoint3));
            std::memcpy(theirs.data(), donor->geometry.data(), d * sizeof(RE::NiPoint3));
            // Piece by piece: with the jaw shut an upper tooth is next to a lower one, and would be torn between the two
            double                                              sum = 0.0;
            const auto                                          myPiece = PiecesOf(c.own), itsPiece = PiecesOf(*donor);
            std::map<std::uint32_t, std::map<std::uint32_t, int>> votes;  // own piece -> the donor pieces next to it
            for (std::uint32_t i = 0; i < n; ++i) {
                float         best = FLT_MAX;
                std::uint32_t at = 0;
                for (std::uint32_t k = 0; k < d; ++k) {
                    if (const auto dist = mine[i].GetSquaredDistance(theirs[k]); dist < best) {
                        best = dist;
                        at = k;
                    }
                }
                sum += std::sqrt(best);
                ++votes[myPiece[i]][itsPiece[at]];
            }
            std::map<std::uint32_t, std::vector<std::uint32_t>> pieces;  // donor piece -> its vertices
            for (std::uint32_t k = 0; k < d; ++k) {
                pieces[itsPiece[k]].push_back(k);
            }
            for (std::uint32_t i = 0; i < n; ++i) {
                const auto& vote = votes[myPiece[i]];
                const auto  piece = std::ranges::max_element(vote, {}, [](const auto& a_v) { return a_v.second; })->first;
                std::array<std::pair<float, std::uint32_t>, 4> four;
                four.fill({ FLT_MAX, 0 });
                for (const auto k : pieces[piece]) {
                    if (const auto dist = mine[i].GetSquaredDistance(theirs[k]); dist < four[3].first) {
                        four[3] = { dist, k };
                        std::ranges::sort(four);
                    }
                }
                float all = 0.0f;
                for (std::size_t s = 0; s < four.size(); ++s) {
                    const float share = four[s].first == FLT_MAX ? 0.0f : 1.0f / (four[s].first + 1e-4f);
                    c.nearest[i][s] = { four[s].second, share };
                    all += share;
                }
                for (auto& [vertex, share] : c.nearest[i]) {
                    share /= all;
                }
            }
            const auto mean = sum / n;
            if (mean > 1.5) {
                logger::info("RealMenu: fitted part {} [{:08X}] - '{}' is another shape ({:.2f} units apart), no face slider morphs for it", id,
                    part->GetFormID(), from->second, mean);
                continue;
            }
            const auto rel = std::format("ShowRaceMenuNPC\\Fitted\\{}_Chargen.tri", id);
            if (g_morphCallsHooked) {
                BorrowCarried(part, Lower(rel));
            }
            if (!WriteExprTri(g_morphCallsHooked ? ShapeOnly(c.own) : CarryMorphs(*donor, c), "", std::filesystem::path("Data/meshes/ShowRaceMenuNPC/Fitted") / std::format("{}_Chargen.tri", id))) {
                logger::warn("RealMenu: {} could not be written - face sliders and expressions leave this part behind", rel);
                continue;
            }
            part->morphs[M::kChargenMorph].SetModel(rel.c_str());
            logger::info("RealMenu: fitted part {} [{:08X}] - face slider morphs made for it from '{}' ({} -> {} vertices, {:.2f} units apart)", id,
                part->GetFormID(), from->second, d, n, mean);
            g_carried.emplace(Lower(rel), std::move(c));
        }
    }

    // A mod's face that names no face slider file (Frieren): the game moves only parts that name one with a slider, so
    // Expressions did nothing. Its parts get their expression file there too. It has no face slider's morphs: nothing else changes.
    void GiveOwnFacesMorphs()
    {
        using M = RE::BGSHeadPart::MorphIndices;
        const auto names = [](RE::BGSHeadPart* a_part, M::MorphIndex a_slot) {
            const char* path = a_part->morphs[a_slot].GetModel();
            return path && *path;
        };
        std::set<const RE::TESFile*>  own;
        std::vector<RE::BGSHeadPart*> faces;
        auto& parts = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>();
        for (auto part : parts) {
            if (part && part->type.get() == RE::BGSHeadPart::HeadPartType::kFace && part->GetFile(0) && !RaceList::OfTheGame(part->GetFile(0)) &&
                names(part, M::kDefaultMorph) && !names(part, M::kChargenMorph)) {
                own.insert(part->GetFile(0));
                faces.push_back(part);
            }
        }
        // Hair and its hairlines are fitted to the head's plain shape: they keep naming none
        std::set<const RE::BGSHeadPart*> hair;
        for (auto part : parts) {
            if (part && part->type.get() == RE::BGSHeadPart::HeadPartType::kHair) {
                hair.insert(part);
                hair.insert(part->extraParts.begin(), part->extraParts.end());
            }
        }
        for (auto part : parts) {
            if (!part || hair.contains(part) || !own.contains(part->GetFile(0)) || !names(part, M::kDefaultMorph) || names(part, M::kChargenMorph)) {
                continue;
            }
            const std::string expr = part->morphs[M::kDefaultMorph].GetModel();
            if (const auto tri = ReadTri(expr); tri && !tri->morphs.empty()) {
                part->morphs[M::kChargenMorph].SetModel(expr.c_str());
                if (g_morphCallsHooked) {
                    const bool men = part->flags.all(RE::BGSHeadPart::Flag::kMale) && !part->flags.all(RE::BGSHeadPart::Flag::kFemale);
                    const auto face = std::ranges::find_if(faces, [&](RE::BGSHeadPart* a_f) {
                        return a_f->GetFile(0) == part->GetFile(0) && (a_f == part || part->type.get() != RE::BGSHeadPart::HeadPartType::kFace) &&
                               men == (a_f->flags.all(RE::BGSHeadPart::Flag::kMale) && !a_f->flags.all(RE::BGSHeadPart::Flag::kFemale));
                    });
                    if (face != faces.end()) {
                        BorrowForFace(part, *face);
                    }
                }
                logger::info("RealMenu: head part {} [{:08X}] names no face slider file - its '{}' named there for Expressions",
                    part->GetFormEditorID(), part->GetFormID(), expr);
            }
        }
    }

    // The face slider tri a_chargen made by GiveFittedPartsMorphs is there: made again when Clean Everything deleted it in this game
    // run. The game crashes on a head part whose morph file is gone. Any other file: nothing. Any thread, before the game reads it.
    void MakeCarriedTri(const char* a_chargen)
    {
        const auto it = a_chargen && *a_chargen ? g_carried.find(Lower(a_chargen)) : g_carried.end();
        if (it == g_carried.end()) {
            return;
        }
        static std::mutex lock;
        std::lock_guard   guard(lock);
        const auto        file = std::filesystem::path("Data/meshes/ShowRaceMenuNPC/Fitted") / std::format("{}_Chargen.tri", it->second.name);
        std::error_code   ec;
        if (std::filesystem::exists(file, ec)) {
            return;
        }
        auto part = file;  // under another name first: a half written file never counts as made
        part += ".new";
        const auto donor = g_morphCallsHooked ? std::nullopt : ReadTri(it->second.donor);
        const bool ok = g_morphCallsHooked ? WriteExprTri(ShapeOnly(it->second.own), "", part) : donor && WriteExprTri(CarryMorphs(*donor, it->second), "", part);
        if (ok) {
            std::filesystem::rename(part, file, ec);
        }
        logger::info("RealMenu: head part {} - its face slider file was deleted, {}", it->second.name, ok && !ec ? "made again" : "it could NOT be made again");
    }

    std::vector<float> CarriedSteps(const std::string& a_carried, const std::string& a_name)
    {
        const auto         it = g_carried.find(a_carried);
        std::vector<float> out;
        if (it == g_carried.end()) {
            return out;
        }
        const auto& c = it->second;
        const auto  from = [&](const std::string& a_file) {
            const auto tri = TriFileOf(a_file.c_str());
            if (!tri || tri->head[0] != c.donorVertices) {
                return false;
            }
            const auto morph = std::ranges::find_if(tri->morphs, [&](const TriMorph& a_m) { return _stricmp(a_m.name.c_str(), a_name.c_str()) == 0; });
            if (morph == tri->morphs.end()) {
                return false;
            }
            out.assign(c.nearest.size() * 3, 0.0f);
            for (std::size_t i = 0; i < c.nearest.size(); ++i) {
                for (const auto& [vertex, share] : c.nearest[i]) {
                    std::int16_t d[3];
                    std::memcpy(d, morph->data.data() + static_cast<std::size_t>(vertex) * 6, 6);
                    for (int k = 0; k < 3; ++k) {
                        out[i * 3 + k] += static_cast<float>(d[k]) * share * morph->mult;
                    }
                }
            }
            return true;
        };
        if (!from(c.donor)) {
            [[maybe_unused]] const bool extra = std::ranges::any_of(c.extras, from);
        }
        return out;
    }

    // RaceMenu's extra sliders (lips, eyes, face) of the COtR part for each tri of GiveFittedPartsMorphs: copies made for it, and
    // their 'extension' lines. Expressions are left out - the part has its own (MakeExprTris).
    void CarryExtraSliders(const std::filesystem::path& a_root, const ExprLists& a_lists, std::vector<std::string>& a_lines, std::set<std::wstring>& a_usedTris)
    {
        for (auto& [chargen, c] : g_carried) {
            const auto list = a_lists.listed.find(Lower(c.donor));
            if (list == a_lists.listed.end()) {
                continue;
            }
            int made = 0;
            for (const auto& entry : list->second) {
                const auto tri = ReadTri("actors\\character\\FaceGenMorphs\\morphs\\" + entry);
                if (!tri || tri->head[0] != c.donorVertices ||
                    std::ranges::any_of(tri->morphs, [](const TriMorph& a_m) { return _strnicmp(a_m.name.c_str(), "EXPR", 4) == 0; })) {
                    continue;
                }
                if (g_morphCallsHooked) {
                    c.extras.push_back("actors\\character\\FaceGenMorphs\\morphs\\" + entry);
                    ++made;
                    continue;
                }
                auto stem = entry.substr(entry.find_last_of("\\/") == std::string::npos ? 0 : entry.find_last_of("\\/") + 1);
                const auto rel = std::format("ShowRaceMenuNPC\\Fitted\\{}_{}", c.name, stem);
                const auto path = a_root / "morphs" / PathOf(std::format("ShowRaceMenuNPC/Fitted/{}_{}", c.name, stem));
                if (WriteExprTri(CarryMorphs(*tri, c), "", path)) {
                    a_lines.push_back(std::format("extension = {}, {}", chargen, rel));
                    a_usedTris.insert(TriKey(path));
                    ++made;
                }
            }
            logger::info("RealMenu: fitted part {} - {} extra slider file(s) {} it", c.name, made, g_morphCallsHooked ? "read for" : "made for");
        }
    }

    // A head part whose expression tri may be renamed for RaceMenu's Expressions.
    struct ExprCand
    {
        RE::BGSHeadPart*    part = nullptr;
        std::string         expr, chargen, folder, name;
        bool                female = false, male = false;  // whose sliders move it; a part its mod marked for no sex: both
        std::vector<float>  verts;  // the expression tri's reference vertices
    };

    // NYRFemaleHead and
    // OCR_npcasset_head_nordrace both name the vanilla chargen path with 3832 vertices; 0.5.62-0.5.63 made ONE tri for
    // that path from the first part (OCR's) - its vertices are in another order, so its moves tore Nyrified's head (skee
    // applies a tri to every head of that path and vertex count). Now every part of a path + vertex count is collected,
    // and a tri is made only when all their expression tris have the same mesh (reference vertices close).
    // Collects them by chargen path + vertex count (paths RaceMenu add-ons cover already left out).
    void CollectExprCandidates(const ExprLists& a_lists, std::map<std::string, std::vector<ExprCand>>& a_groups,
        std::map<std::string, TriFile>& a_firstTri)
    {
        const auto& covered = a_lists.covered;
        auto&       groups = a_groups;
        auto&       firstTri = a_firstTri;
        using M = RE::BGSHeadPart::MorphIndices;
        using T = RE::BGSHeadPart::HeadPartType;
        const auto take = [&](RE::BGSHeadPart* part) {
            const char* expr = part->morphs[M::kDefaultMorph].GetModel();
            const char* chargen = part->morphs[M::kChargenMorph].GetModel();
            auto        file = part->GetFile(0);
            if (!expr || !*expr || !chargen || !*chargen || !file) {
                return;
            }
            auto tri = ReadTri(expr);
            if (!tri || tri->morphs.empty()) {
                return;
            }
            const auto n = tri->head[0];
            const auto key = Lower(chargen);
            if (auto it = covered.find(key); it != covered.end() && it->second.contains(n)) {
                return;  // RaceMenu add-ons cover it already
            }
            ExprCand c;
            c.part = part;
            c.expr = expr;
            c.chargen = chargen;
            c.folder = file->GetFilename();
            c.female = part->flags.all(RE::BGSHeadPart::Flag::kFemale);
            c.male = part->flags.all(RE::BGSHeadPart::Flag::kMale);
            if (!c.female && !c.male) {
                c.female = c.male = true;
            }
            const char* edid = part->GetFormEditorID();
            for (const char ch : std::string(edid ? edid : "")) {
                c.name += std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' ? ch : '_';
            }
            if (c.name.empty()) {
                c.name = std::format("{:08X}", part->GetFormID());
            }
            c.verts.resize(static_cast<std::size_t>(n) * 3);
            std::memcpy(c.verts.data(), tri->geometry.data(), c.verts.size() * sizeof(float));
            const auto gkey = key + "|" + std::to_string(n);
            if (!firstTri.contains(gkey)) {
                firstTri.emplace(gkey, std::move(*tri));
            }
            groups[gkey].push_back(std::move(c));
        };
        const auto faceEyesBrows = [](RE::BGSHeadPart* a_part) {
            const auto type = a_part->type.get();
            return type == T::kFace || type == T::kEyes || type == T::kEyebrows || FittedPart(a_part);
        };
        auto& parts = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>();
        for (auto part : parts) {
            if (part && faceEyesBrows(part)) {
                take(part);
            }
        }
        // A plugin with a race and a face of its own: its lashes, mouth... are made for that face and move with it. One with a
        // races.ini brings its own expressions (Erin's race)
        const auto listed = [](const RE::TESFile* a_file) {
            std::error_code ec;
            return std::filesystem::exists(std::filesystem::path("Data/meshes/actors/character/facegenmorphs") / a_file->GetFilename() / "races.ini", ec);
        };
        std::set<const RE::TESFile*> withRace, own;
        for (auto race : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRace>()) {
            if (race && race->data.flags.all(RE::RACE_DATA::Flag::kFaceGenHead) && race->GetFile(0) && !withRace.contains(race->GetFile(0)) &&
                !listed(race->GetFile(0))) {
                withRace.insert(race->GetFile(0));
            }
        }
        for (const auto& [gkey, cands] : groups) {
            for (const auto& c : cands) {
                if (c.part->type.get() == T::kFace && withRace.contains(c.part->GetFile(0))) {
                    own.insert(c.part->GetFile(0));
                }
            }
        }
        // A mod's race with a normal human head (Gore): RaceMenu's add-ons cover the head, not the mod's own beard and scars on it
        std::set<const RE::TESFile*> human;
        for (auto race : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRace>()) {
            if (race && withRace.contains(race->GetFile(0)) && (RaceList::HumanHead(race, false) || RaceList::HumanHead(race, true))) {
                human.insert(race->GetFile(0));
            }
        }
        for (auto part : parts) {
            if (part && !faceEyesBrows(part) &&
                (own.contains(part->GetFile(0)) ||
                    (human.contains(part->GetFile(0)) && (part->type.get() == T::kFacialHair || part->type.get() == T::kScar)))) {
                take(part);
            }
        }
    }

    // A tri path as a set key (normalised, lower case).
    std::wstring TriKey(const std::filesystem::path& a_tri)
    {
        auto key = a_tri.lexically_normal().native();
        std::ranges::transform(key, key.begin(), [](wchar_t a_c) { return static_cast<wchar_t>(std::towlower(a_c)); });
        return key;
    }

    // Spare expression tri number a_i, below FaceGenMorphs\morphs.
    std::string SpareTri(int a_i) { return std::format("ShowRaceMenuNPC\\Spare\\expr{:02}.tri", a_i); }

    // One expression tri per group whose parts share one mesh: a_lines gets its 'extension' line, a_usedTris its path.
    // Returns how many were made; a_mixed counts groups left out (heads of different meshes).
    int MakeExprTris(const std::filesystem::path& a_root, const std::map<std::string, std::vector<ExprCand>>& a_groups,
        const std::map<std::string, TriFile>& a_firstTri, std::vector<std::string>& a_lines, std::set<std::wstring>& a_usedTris, int& a_mixed)
    {
        const auto& root = a_root;
        const auto& groups = a_groups;
        const auto& firstTri = a_firstTri;
        auto&       lines = a_lines;
        auto&       usedTris = a_usedTris;
        auto&       mixed = a_mixed;
        int         made = 0;
        int         spares = 0;
        for (const auto& [gkey, cands] : groups) {
            const auto& first = cands.front();
            std::string other;
            for (const auto& c : cands) {
                if (_stricmp(c.expr.c_str(), first.expr.c_str()) == 0) {
                    continue;
                }
                double sum = 0.0;
                for (std::size_t i = 0; i + 2 < c.verts.size(); i += 3) {
                    const double dx = c.verts[i] - first.verts[i], dy = c.verts[i + 1] - first.verts[i + 1], dz = c.verts[i + 2] - first.verts[i + 2];
                    sum += std::sqrt(dx * dx + dy * dy + dz * dz);
                }
                const double mean = sum / std::max<std::size_t>(1, c.verts.size() / 3);
                if (mean > 1.5) {  // another mesh (vertex order) - its moves would tear this one
                    other = std::format("{} ({:.1f} units apart on average)", c.name, mean);
                    break;
                }
            }
            if (!other.empty()) {
                ++mixed;
                logger::info("RealMenu: Expressions for replacer heads - '{}' ({} vertices) is used by heads of different meshes ({} vs {}) - no "
                             "expression tri for it (it would tear one of them)",
                    first.chargen, first.verts.size() / 3, first.name, other);
                continue;
            }
            const auto n = static_cast<std::uint32_t>(first.verts.size() / 3);
            const bool women = std::ranges::any_of(cands, &ExprCand::female);
            const bool men = std::ranges::any_of(cands, &ExprCand::male);
            for (const bool female : { true, false }) {  // RaceMenu names the morphs of women and men differently: a file for each
                if (female ? !women : !men) {
                    continue;
                }
                const char* prefix = female ? "EXPR_" : "EXPR1_";
                const auto  rel = std::format("ShowRaceMenuNPC\\{}\\{}_{}{}.tri", first.folder, first.name, n, women && !female ? "_men" : "");
                const auto triPath = root / "morphs" / std::filesystem::path(std::u8string(rel.begin(), rel.end()));
                std::error_code ec;
                const bool      isNew = !std::filesystem::exists(triPath, ec);
                if (!WriteExprTri(firstTri.at(gkey), prefix, triPath)) {
                    continue;
                }
                // Skyrim does not find a file made after its start: in this run a new one is read from a spare file that was there
                auto named = rel;
                if (isNew && spares < kSpareTris) {
                    const auto spare = SpareTri(spares++);
                    if (std::filesystem::copy_file(triPath, root / "morphs" / PathOf(spare), std::filesystem::copy_options::overwrite_existing, ec)) {
                        named = spare;
                    }
                }
                lines.push_back(std::format("extension = {}, {}", first.chargen, named));
                usedTris.insert(TriKey(triPath));
                ++made;
                logger::info("RealMenu: head part {} [{:08X}] (+{} more on its path) - no expression tri of its {} vertices for '{}': its own '{}' "
                             "renamed {}* for RaceMenu's Expressions",
                    first.name, first.part->GetFormID(), cands.size() - 1, n, first.chargen, first.expr, prefix);
            }
        }
        return made;
    }

    // a tri in
    // FaceGenMorphs\morphs\ShowRaceMenuNPC\ that expressions.ini does not name is deleted (RaceMenu loads only named
    // ones). Only when expressions.ini on disk is this start's list. Empty folders: RemoveEmptyMorphFolders, next step.
    // Returns how many were deleted.
    int DeleteUnusedExprTris(const std::filesystem::path& a_root, const std::set<std::wstring>& a_usedTris)
    {
        const auto& root = a_root;
        const auto& usedTris = a_usedTris;
        std::error_code ec;
        int             unused = 0;
        const auto ours = root / "morphs" / "ShowRaceMenuNPC";
        std::vector<std::filesystem::path> stale;
        if (std::filesystem::is_directory(ours, ec)) {
            for (auto it = std::filesystem::recursive_directory_iterator(ours, ec); !ec && it != std::filesystem::recursive_directory_iterator();
                 it.increment(ec)) {
                std::error_code fec;
                if (it->is_regular_file(fec) && _wcsicmp(it->path().extension().c_str(), L".tri") == 0 && !usedTris.contains(TriKey(it->path())) &&
                    it->path().parent_path().filename() != "Spare") {
                    stale.push_back(it->path());
                }
            }
        }
        for (const auto& tri : stale) {
            std::error_code rec;
            if (std::filesystem::remove(tri, rec)) {
                ++unused;
            }
        }
        return unused;
    }

    // The spare files hold copies of an earlier start: empty again, nothing names them now.
    void EmptySpareTris(const std::filesystem::path& a_root)
    {
        std::error_code ec;
        for (int i = 0; i < kSpareTris; ++i) {
            const auto file = a_root / "morphs" / PathOf(SpareTri(i));
            if (const auto size = std::filesystem::file_size(file, ec); !ec && size > 64) {
                std::ofstream(file, std::ios::binary | std::ios::trunc) << "ShowRaceMenu NPC spare file";
            }
        }
    }

    // Main thread, kDataLoaded (end of FillMissingMorphs). The work itself (AddReplacerExpressions catches any error).
    void AddReplacerExpressionsImpl()
    {
        const auto start = std::chrono::steady_clock::now();
        const std::filesystem::path root("Data/meshes/actors/character/facegenmorphs");
        std::error_code                                            ec;
        ExprLists lists;
        if (std::filesystem::is_directory(root, ec)) {
            for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
                try {  // each folder in its own try
                    std::error_code fec;
                    if (const auto ini = it->path() / "morphs.ini"; it->is_directory(fec) && std::filesystem::exists(ini, fec)) {
                        ScanExprList(ini, lists);
                    }
                } catch (const std::exception& e) {
                    logger::warn("RealMenu: Expressions for replacer heads - a FaceGenMorphs folder skipped ({})", e.what());
                }
            }
        }
        ScanExprList(kBsaList.data, lists);  // plugins' BSA-only lists (CopyBsaMorphInis)
        std::vector<std::string> sameMeshLines;
        const int                sameMesh = AddSameMeshLists(lists, sameMeshLines);
        std::map<std::string, std::vector<ExprCand>> groups;   // chargen path + vertex count -> its parts
        std::map<std::string, TriFile>               firstTri;  // group -> the first part's tri
        // The parts' own expression files are read as they are (TriReader). Renamed copies of them only where that can't work
        const bool direct = g_morphCallsHooked;
        if (direct) {
            StartTriReader(lists.covered);
            EmptySpareTris(root);
            logger::info("TriReader: on - Expressions read the .tri a head part talks with ({} face slider file(s) have add-on files)", lists.covered.size());
        } else {
            logger::warn("TriReader: off (a face morph call is not hooked) - Expressions use renamed copies of the .tri files");
            CollectExprCandidates(lists, groups, firstTri);
        }
        // Our lines (chargen path + our tri), all in one file of ours
        std::vector<std::string> lines;
        // The tris those lines name (as written - lower case, '\\'), for the clean-up below
        std::set<std::wstring> usedTris;
        int       mixed = 0;
        const int made = MakeExprTris(root, groups, firstTri, lines, usedTris, mixed);
        CarryExtraSliders(root, lists, lines, usedTris);
        std::string text = std::string(kExprMark) + "\n";
        if (!sameMeshLines.empty()) {
            text += "# same-mesh lists: chargen paths no list names get the list of a path with the same mesh\n";
            for (const auto& l : sameMeshLines) {
                text += l + "\n";
            }
            text += "# expressions for replacer heads\n";
        }
        for (const auto& l : lines) {
            text += l + "\n";
        }
        std::string was;
        {
            std::ifstream old(kExprList.data);
            was.assign(std::istreambuf_iterator<char>(old), std::istreambuf_iterator<char>());
        }
        bool changed = false;
        if (was != text) {
            std::filesystem::create_directories(std::filesystem::path(kExprList.data).parent_path(), ec);
            std::ofstream out(kExprList.data, std::ios::trunc);
            out << text;
            changed = static_cast<bool>(out);
        }
        // Skee read the file before this (its kDataLoaded ran first) - it reads the new one now; a slider loads
        // its tri when used, so lines added after LoadMods work (re-notes)
        const bool readNow = changed && g_morphInterface;
        if (readNow) {
            ReadOurList(g_morphInterface, kExprList);
        }
        const int unused = changed || was == text ? DeleteUnusedExprTris(root, usedTris) : 0;
        logger::info("RealMenu: Expressions for replacer heads - {} expression tri(s) made{}{}{}, {} ({:.0f} ms)", made,
            sameMesh ? std::format(", {} chargen path(s) given a same-mesh list", sameMesh) : std::string(),
            mixed ? std::format(", {} path(s) left out (heads of different meshes share them)", mixed) : std::string(),
            unused ? std::format(", {} unused tri(s) of earlier starts deleted", unused) : std::string(),
            !changed       ? "expressions.ini unchanged" :
            readNow        ? "expressions.ini written - RaceMenu read it again now" :
            g_readMorphs   ? "expressions.ini written - RaceMenu reads it with its lists" :
                             "expressions.ini written - NOT read (the RaceMenu hook is off)",
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }

    // The Expressions sliders of races RaceMenu has none for: the game's dialogue faces, named like the add-ons name them.
    // a_hidden: faces left out, men / women.
    using HiddenFaces = std::array<std::set<std::string>, 2>;

    // a_more: faces only this race has, the same way.
    std::string ExprSliderText(const HiddenFaces& a_hidden = {}, const HiddenFaces& a_more = {})
    {
        constexpr const char* kFaces[] = { "Aah", "BigAah", "BlinkLeft", "BlinkRight", "BMP", "BrowDownLeft", "BrowDownRight", "BrowInLeft", "BrowInRight",
            "BrowUpLeft", "BrowUpRight", "ChJSh", "CombatAnger", "CombatShout", "DialogueAnger", "DialogueDisgusted", "DialogueFear", "DialogueHappy",
            "DialoguePuzzled", "DialogueSad", "DialogueSurprise", "DST", "Eee", "Eh", "FV", "I", "K", "LookDown", "LookLeft", "LookRight", "LookUp",
            "MoodAnger", "MoodDisgusted", "MoodFear", "MoodHappy", "MoodPuzzled", "MoodSad", "MoodSurprise", "N", "Oh", "OohQ", "R", "SquintLeft",
            "SquintRight", "Th", "W" };
        std::string sliders = "# ShowRaceMenu NPC - RaceMenu's Expressions for races without extra sliders (written at game start)\n";
        for (const auto& [sex, prefix] : { std::pair{ "[Male]", "EXPR1_" }, std::pair{ "[Female]", "EXPR_" } }) {
            sliders += std::string(sex) + "\n";
            for (const auto face : kFaces) {
                if (a_hidden[prefix == std::string_view("EXPR_") ? 1 : 0].contains(face)) {
                    continue;
                }
                sliders += std::format("EXPR_{} = 1024, Slider, None, {}{}\n", face, prefix, face);  // 1024 = the Expressions tab
            }
            for (const auto& face : a_more[prefix == std::string_view("EXPR_") ? 1 : 0]) {
                sliders += std::format("EXPR_{} = 1024, Slider, None, {}{}\n", face, prefix, face);
            }
        }
        return sliders;
    }

    // The lines a_lines into a_file, only when they are not there already. False: could not be written.
    // Windows line ends: RaceMenu cuts the last character of every line off - without the \r that is a letter of the text.
    bool WriteIfNew(const std::filesystem::path& a_file, const std::string& a_lines)
    {
        std::string text;
        for (const char c : a_lines) {
            text += c == '\n' ? "\r\n" : std::string(1, c);
        }
        std::string was;
        {
            std::ifstream old(a_file, std::ios::binary);
            was.assign(std::istreambuf_iterator<char>(old), std::istreambuf_iterator<char>());
        }
        if (was == text) {
            return true;
        }
        std::ofstream out(a_file, std::ios::binary | std::ios::trunc);
        out << text;
        return static_cast<bool>(out);
    }

    // The dialogue faces of a mod's race that do nothing on its default head: the author left them empty (Ms. Marvel's moods). A mood that
    // moves only the lash or brow part counts as empty too. None when the head's files can't be read.
    // a_more: movements its author added that RaceMenu has no slider for.
    std::set<std::string> DeadFaces(RE::TESRace* a_race, bool a_female, std::set<std::string>& a_more)
    {
        using T = RE::BGSHeadPart::HeadPartType;
        std::set<std::string>        dead;
        const auto                   data = a_race->faceRelatedData[a_female ? RE::SEX::kFemale : RE::SEX::kMale];
        std::map<std::string, float> face, rest;  // how far each one moves the face, eyes and mouth / the other parts
        bool                         read = false;
        const auto                   note = [&](RE::BGSHeadPart* a_part, bool a_extra) {
            const char* path = a_part ? a_part->morphs[RE::BGSHeadPart::MorphIndices::kDefaultMorph].GetModel() : nullptr;
            const auto  tri = path && *path ? ReadTri(path) : std::nullopt;
            if (!tri) {
                return;
            }
            const auto type = a_part->type.get();
            read = read || type == T::kFace;
            auto& moves = !a_extra && (type == T::kFace || type == T::kEyes || type == T::kMisc) ? face : rest;
            for (const auto& morph : tri->morphs) {
                int most = 0;
                for (std::size_t i = 0; i + 1 < morph.data.size(); i += 2) {
                    std::int16_t value;
                    std::memcpy(&value, morph.data.data() + i, 2);
                    most = std::max(most, std::abs(static_cast<int>(value)));
                }
                auto& reach = moves[morph.name];
                reach = std::max(reach, static_cast<float>(most) * std::abs(morph.mult));
            }
        };
        for (std::uint32_t i = 0; data && data->headParts && i < data->headParts->size(); ++i) {
            if (const auto part = (*data->headParts)[i]) {
                note(part, part->IsExtraPart());
                for (const auto extra : part->extraParts) {
                    note(extra, true);
                }
            }
        }
        if (!read) {
            return dead;
        }
        const auto still = [](const std::map<std::string, float>& a_moves, const std::string& a_name) {
            const auto it = a_moves.find(a_name);
            return it == a_moves.end() || it->second < 0.02f;
        };
        std::set<std::string> known;  // lower case
        std::istringstream    lines(ExprSliderText());
        for (std::string line; std::getline(lines, line);) {
            if (line.starts_with("EXPR_")) {
                const auto name = line.substr(5, line.find(' ') - 5);
                known.insert(Lower(name));
                if (still(face, name) && (name.starts_with("Mood") || still(rest, name))) {
                    dead.insert(name);
                }
            }
        }
        for (const auto& [name, reach] : face) {
            if (reach >= 0.02f && a_more.size() < 40 && util::IsExpressionName(name) && known.insert(Lower(name)).second) {
                a_more.insert(name);
            }
        }
        return dead;
    }

    std::set<std::string> g_ownExpressions;  // main thread: movements of authors that got a slider, as the file names them

    void NameOwnExpressions()
    {
        const auto   ui = g_ownExpressions.empty() ? nullptr : RE::UI::GetSingleton();
        const auto   menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        const auto   movie = menu ? menu->uiMovie : nullptr;
        RE::GFxValue list, entries;
        if (!movie || !movie->GetVariable(&list, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance.itemList") || !list.IsObject() ||
            !list.GetMember("entryList", &entries) || !entries.IsArray()) {
            return;
        }
        constexpr std::string_view kStart = "$EXPR_";
        bool                       named = false;
        for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
            RE::GFxValue entry, text;
            if (!entries.GetElement(i, &entry) || !entry.IsObject() || !entry.GetMember("text", &text) || !text.IsString()) {
                continue;
            }
            const std::string_view shown = text.GetString();
            if (!shown.starts_with(kStart)) {
                continue;
            }
            const std::string face(shown.substr(kStart.size()));
            if (g_ownExpressions.contains(face)) {
                RE::GFxValue label;
                movie->CreateString(&label, util::ExpressionLabel(face).c_str());
                entry.SetMember("text", label);
                named = true;
            }
        }
        if (named) {
            list.Invoke("requestInvalidate");
        }
    }

    // Slider file number a_i for a race with dead faces, next to exprsliders.ini.
    std::string OwnSliderFile(int a_i) { return std::format("exprsliders{:02}.ini", a_i); }

    // Why: a follower's own race (Ms. Marvel's) is in no add-on's races.ini, so RaceMenu lists no extra slider for it and its Expressions tab
    // is empty, also for a player with such a preset. Main thread, after RaceMenu has read its files: every race with a face and
    // no extra slider at all gets the Expressions (the game's dialogue faces, named like the add-ons name them), as one more races.ini.
    // The morphs behind them: AddReplacerExpressions. A race that has a list keeps just that.
    void GiveRacesExpressions()
    {
        const auto build = KnownSliderBuild();
        if (!build || !g_morphInterface || !Skee::CodeIs(build->races, build->racesBytes)) {
            logger::info("RealMenu: races without extra sliders keep an empty Expressions tab (RaceMenu's lists not found)");
            return;
        }
        const auto  list = g_sliderList ? g_sliderList : reinterpret_cast<SliderListFn>(Skee::Base() + build->list);
        std::string races, names;
        int         count = 0;
        std::vector<std::string> own;  // the slider files of races with dead faces, by number
        const auto  sliderFolder = std::filesystem::path(kRaceList.data).parent_path();
        const auto  fileFor = [&](RE::TESRace* a_race) -> std::string {
            // a mod's race, also one that can be picked for the player (Frieren's)
            HiddenFaces hidden, more;
            if (!RaceList::OfTheGame(a_race->GetFile(0))) {
                hidden = { DeadFaces(a_race, false, more[0]), DeadFaces(a_race, true, more[1]) };
            }
            if (hidden[0].empty() && hidden[1].empty() && more[0].empty() && more[1].empty()) {
                return kExprSliders;
            }
            for (const auto& faces : more) {
                for (const auto& face : faces) {
                    g_ownExpressions.insert(face);
                    logger::info("RealMenu: {} - its author's own expression '{}' gets a slider", a_race->GetFormEditorID(), face);
                }
            }
            const auto text = ExprSliderText(hidden, more);
            auto       at = std::ranges::find(own, text);
            if (at == own.end()) {
                if (own.size() >= kOwnSliderFiles || !WriteIfNew(sliderFolder / OwnSliderFile(static_cast<int>(own.size())), text)) {
                    return kExprSliders;
                }
                at = own.insert(own.end(), text);
            }
            logger::info("RealMenu: {} - Expressions its head has no movement for are not listed: {} for men, {} for women", a_race->GetFormEditorID(),
                hidden[0].size(), hidden[1].size());
            return OwnSliderFile(static_cast<int>(at - own.begin()));
        };
        for (auto race : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRace>()) {
            const char* id = race ? race->GetFormEditorID() : nullptr;
            if (!id || !*id || !race->data.flags.all(RE::RACE_DATA::Flag::kFaceGenHead) || race->data.flags.all(RE::RACE_DATA::Flag::kChild)) {
                continue;
            }
            const auto none = [&](std::uint8_t a_sex) {
                const auto sliders = list(g_morphInterface, race, a_sex);
                return !sliders || sliders->empty();
            };
            if (none(0) && none(1)) {
                races += std::format("{} = {}\n", id, fileFor(race));
                names += (names.empty() ? "" : ", ") + std::string(id);
                ++count;
            }
        }
        if (count == 0) {
            return;
        }
        races = "# ShowRaceMenu NPC - races without extra sliders (written at game start)\n" + races;
        const auto folder = std::filesystem::path(kRaceList.data).parent_path();
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        if (!WriteIfNew(kRaceList.data, races) || !WriteIfNew(folder / kExprSliders, ExprSliderText())) {
            logger::warn("RealMenu: the Expressions of {} race(s) could not be written - their tab stays empty", count);
            return;
        }
        ReadOurList(g_morphInterface, kRaceList, reinterpret_cast<ReadMorphsFn>(Skee::Base() + build->races));
        int now = 0;
        for (auto race : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRace>()) {
            const char* id = race ? race->GetFormEditorID() : nullptr;
            if (id && *id && races.find("\n" + std::string(id) + " = ") != std::string::npos) {
                const auto has = list(g_morphInterface, race, 1);
                now += has && !has->empty() ? 1 : 0;
            }
        }
        logger::info("RealMenu: {} of {} race(s) without extra sliders got RaceMenu's Expressions: {}", now, count, names);
    }

    // One LZ4 block (BSA v105 file data is an LZ4 frame of these) appended to a_out. False = broken data.
    bool Lz4Block(const std::uint8_t* a_src, std::size_t a_n, std::string& a_out)
    {
        std::size_t i = 0;
        while (i < a_n) {
            const std::uint8_t token = a_src[i++];
            std::size_t        len = token >> 4;
            if (len == 15) {
                for (std::uint8_t b = 255; b == 255;) {
                    if (i >= a_n) {
                        return false;
                    }
                    b = a_src[i++];
                    len += b;
                }
            }
            if (len > a_n - i) {
                return false;
            }
            a_out.append(reinterpret_cast<const char*>(a_src + i), len);
            i += len;
            if (i >= a_n) {
                break;  // the last sequence has no match part
            }
            if (a_n - i < 2) {
                return false;
            }
            const std::size_t off = a_src[i] | (static_cast<std::size_t>(a_src[i + 1]) << 8);
            i += 2;
            std::size_t match = token & 15;
            if (match == 15) {
                for (std::uint8_t b = 255; b == 255;) {
                    if (i >= a_n) {
                        return false;
                    }
                    b = a_src[i++];
                    match += b;
                }
            }
            match += 4;
            if (off == 0 || off > a_out.size() || a_out.size() + match > (64u << 20)) {
                return false;
            }
            const std::size_t from = a_out.size() - off;
            for (std::size_t k = 0; k < match; ++k) {
                a_out.push_back(a_out[from + k]);  // byte by byte: a match may overlap what it writes
            }
        }
        return true;
    }

    // An LZ4 frame (magic 184D2204) -> a_out. False = not a frame / broken.
    bool Lz4Frame(const std::string& a_in, std::string& a_out)
    {
        const auto*       d = reinterpret_cast<const std::uint8_t*>(a_in.data());
        const std::size_t n = a_in.size();
        if (n < 7 || d[0] != 0x04 || d[1] != 0x22 || d[2] != 0x4D || d[3] != 0x18) {
            return false;
        }
        const std::uint8_t flg = d[4];
        std::size_t        i = 6 + ((flg & 0x08) ? 8 : 0) + ((flg & 0x01) ? 4 : 0) + 1;  // FLG BD [content size] [dict id] HC
        while (i + 4 <= n) {
            std::uint32_t bs = 0;
            std::memcpy(&bs, d + i, 4);
            i += 4;
            if (bs == 0) {
                return true;  // end mark
            }
            const std::size_t size = bs & 0x7FFFFFFF;
            if (size > n - i) {
                return false;
            }
            if (bs & 0x80000000) {
                a_out.append(reinterpret_cast<const char*>(d + i), size);  // stored block
            } else if (!Lz4Block(d + i, size, a_out)) {
                return false;
            }
            i += size + ((flg & 0x10) ? 4 : 0);  // block checksum
        }
        return false;
    }

    // a morphs.ini found in a BSA
    struct BsaIni
    {
        std::string folder;  // plugin folder as the BSA names it (lower case)
        std::string bsa;     // BSA file name (log)
        std::string text;    // its lines, '\n' line ends, no BOM
    };

    // Every Data\*.bsa (SSE v105) read with our own reader - not the game's file system, which is not up yet at
    // plugin load. Returns lower-case plugin folder -> Meshes\actors\character\FaceGenMorphs\<plugin>\morphs.ini in it
    // (the first BSA in name order wins if two have one).
    std::map<std::string, BsaIni> ReadBsaMorphInis(int& a_bsas, int& a_otherVersion, int& a_broken)
    {
        constexpr std::string_view    kPrefix = "meshes\\actors\\character\\facegenmorphs\\";
        std::map<std::string, BsaIni> found;
        std::vector<std::filesystem::path> files;
        std::error_code               ec;
        for (std::filesystem::directory_iterator it("Data", ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_regular_file(ec) && _wcsicmp(it->path().extension().c_str(), L".bsa") == 0) {
                files.push_back(it->path());
            }
        }
        std::ranges::sort(files);
        for (const auto& path : files) {
            const auto u8name = path.filename().u8string();  // UTF-8: a name the code page can't hold must not throw
            const std::string bsaName(u8name.begin(), u8name.end());
            std::ifstream f(path, std::ios::binary);
            char          h[36];
            if (!f.read(h, sizeof(h)) || std::memcmp(h, "BSA\0", 4) != 0) {
                continue;
            }
            std::uint32_t v[8];  // version, folder offset, archive flags, folders, files, folder names, file names, file flags
            std::memcpy(v, h + 4, sizeof(v));
            const auto [ver, offset, aflags, folderCount, fileCount, folderNames, fileNames, fflags] =
                std::tuple{ v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7] };
            (void)fflags;
            if (ver != 105) {
                ++a_otherVersion;  // 103 / 104 = Oldrim archives (the game does not read them right either)
                continue;
            }
            // The file type flags are not checked - RaceMenu.bsa has junk there (F7F0FF04, no 'meshes' bit) and was
            // skipped, so its RaceMenu.esp copy was deleted as stale (log 04:50 '1 old copies deleted')
            if (!(aflags & 1) || !(aflags & 2)) {
                ++a_broken;  // no folder / file names stored - can't be searched
                continue;
            }
            ++a_bsas;
            // folder names: the header's total leaves out each name's length byte (+1 per folder)
            const std::uint64_t size = static_cast<std::uint64_t>(folderCount) * 25 + folderNames + static_cast<std::uint64_t>(fileCount) * 16;
            if (size > (256ull << 20)) {
                ++a_broken;
                continue;
            }
            std::string block(static_cast<std::size_t>(size), '\0');
            f.seekg(offset);
            if (!f.read(block.data(), static_cast<std::streamsize>(size))) {
                ++a_broken;
                continue;
            }
            // folder records (hash, count, pad, offset) -> then per folder: name (length byte incl. 0, chars) + file records
            struct Want
            {
                std::string                                  folder;
                std::uint32_t                                firstFile;
                std::vector<std::pair<std::uint32_t, std::uint32_t>> recs;  // size, offset
            };
            std::vector<Want> wants;
            std::size_t       p = static_cast<std::size_t>(folderCount) * 24;
            std::uint32_t     fileIndex = 0;
            bool              bad = false;
            for (std::uint32_t k = 0; k < folderCount && !bad; ++k) {
                std::uint32_t count = 0;
                std::memcpy(&count, block.data() + static_cast<std::size_t>(k) * 24 + 8, 4);
                if (p >= block.size()) {
                    bad = true;
                    break;
                }
                const std::size_t len = static_cast<std::uint8_t>(block[p++]);
                if (len > block.size() - p || static_cast<std::uint64_t>(count) * 16 > block.size() - p - len) {
                    bad = true;
                    break;
                }
                std::string name(block.data() + p, len ? len - 1 : 0);
                p += len;
                const std::string low = Lower(name);
                if (low.starts_with(kPrefix) && low.size() > kPrefix.size() && low.find('\\', kPrefix.size()) == std::string::npos &&
                    low.substr(kPrefix.size()) != "morphs") {
                    Want w{ low.substr(kPrefix.size()), fileIndex, {} };
                    for (std::uint32_t r = 0; r < count; ++r) {
                        std::uint32_t rs = 0, ro = 0;
                        std::memcpy(&rs, block.data() + p + r * 16 + 8, 4);
                        std::memcpy(&ro, block.data() + p + r * 16 + 12, 4);
                        w.recs.emplace_back(rs, ro);
                    }
                    wants.push_back(std::move(w));
                }
                p += static_cast<std::size_t>(count) * 16;
                fileIndex += count;
            }
            if (bad) {
                ++a_broken;
                continue;
            }
            if (wants.empty()) {
                continue;
            }
            std::string names(fileNames, '\0');  // file names block follows the folder block
            if (!f.read(names.data(), fileNames)) {
                ++a_broken;
                continue;
            }
            std::vector<std::string_view> nameList;
            for (std::size_t s = 0; s < names.size();) {
                const auto e = names.find('\0', s);
                nameList.emplace_back(names.data() + s, (e == std::string::npos ? names.size() : e) - s);
                if (e == std::string::npos) {
                    break;
                }
                s = e + 1;
            }
            for (const auto& w : wants) {
                if (found.contains(w.folder)) {
                    continue;
                }
                for (std::uint32_t r = 0; r < w.recs.size(); ++r) {
                    const auto idx = w.firstFile + r;
                    if (idx >= nameList.size() || nameList[idx].size() != 10 || _strnicmp(nameList[idx].data(), "morphs.ini", 10) != 0) {
                        continue;
                    }
                    auto [rawSize, dataOffset] = w.recs[r];
                    const bool compressed = ((aflags & 4) != 0) != ((rawSize & 0x40000000) != 0);
                    rawSize &= 0x3FFFFFFF;
                    if (rawSize > (16u << 20)) {
                        ++a_broken;
                                break;
                    }
                    std::string data(rawSize, '\0');
                    f.clear();
                    f.seekg(dataOffset);
                    if (!f.read(data.data(), rawSize)) {
                        ++a_broken;
                                break;
                    }
                    if (aflags & 0x100) {  // file data starts with its full path (length byte + chars)
                        const std::size_t skip = data.empty() ? 0 : 1 + static_cast<std::uint8_t>(data[0]);
                        data.erase(0, std::min(skip, data.size()));
                    }
                    std::string text;
                    if (compressed) {
                        if (data.size() < 4 || !Lz4Frame(data.substr(4), text)) {  // u32 original size, then the frame
                            ++a_broken;
                                        break;
                        }
                    } else {
                        text = std::move(data);
                    }
                    if (text.starts_with("\xEF\xBB\xBF")) {
                        text.erase(0, 3);
                    }
                    std::erase(text, '\r');
                    if (!text.empty() && text.back() != '\n') {
                        text += '\n';
                    }
                    if (!text.empty()) {
                        found[w.folder] = BsaIni{ w.folder, bsaName, std::move(text) };
                    }
                    break;
                }
            }
        }
        return found;
    }

    // Never lets an error out (an uncaught one at kDataLoaded ends the game, 0xC0000409).
    void AddReplacerExpressions()
    {
        try {
            AddReplacerExpressionsImpl();
        } catch (const std::exception& e) {
            logger::error("RealMenu: Expressions for replacer heads stopped - {}", e.what());
        } catch (...) {
            logger::error("RealMenu: Expressions for replacer heads stopped - unknown error");
        }
    }

    // CopyBsaMorphInis deletes our old morphs.ini but kept its
    // folder. After the morph list work: empty plugin folders in FaceGenMorphs and empty folders in our tri folder
    // (FaceGenMorphs\morphs\ShowRaceMenuNPC) are deleted, deepest first. An empty folder does nothing for skee.
    void RemoveEmptyMorphFolders()
    {
        const std::filesystem::path root("Data/meshes/actors/character/facegenmorphs");
        std::error_code             ec;
        if (!std::filesystem::is_directory(root, ec)) {
            return;
        }
        std::vector<std::filesystem::path> dirs;
        for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_directory(ec)) {
                dirs.push_back(it->path());  // plugin folders (and 'morphs')
            }
        }
        const auto ours = root / "morphs" / "ShowRaceMenuNPC";
        if (std::filesystem::is_directory(ours, ec)) {
            for (auto it = std::filesystem::recursive_directory_iterator(ours, ec); !ec && it != std::filesystem::recursive_directory_iterator();
                 it.increment(ec)) {
                if (it->is_directory(ec)) {
                    dirs.push_back(it->path());
                }
            }
            dirs.push_back(ours);
        }
        std::ranges::sort(dirs, [](const auto& a, const auto& b) { return a.native().size() > b.native().size(); });  // deepest first
        int removed = 0;
        for (const auto& dir : dirs) {
            std::error_code dec;
            if (std::filesystem::is_empty(dir, dec) && !dec && std::filesystem::remove(dir, dec)) {
                ++removed;
            }
        }
        if (removed) {
            logger::info("RealMenu: {} empty morph folder(s) deleted", removed);
        }
    }

    // Plugin load (SKSEPluginLoad) - the game's file system is not up yet,
    // skee reads the morph lists at kDataLoaded (LoadMods). skee gets only LOOSE morphs.ini files in practice, so the lists that
    // are only in a plugin's BSA (High Poly Head, ECE, RaceMenu.esp) are read from the BSAs with our own reader. 0.5.81: written
    // into ONE file of ours, Meshes\ShowRaceMenuNPC\morphs.ini, which skee reads through our ReadMorphs hook; our old files in
    // FaceGenMorphs\<plugin>\ (0.5.62-0.5.80) are deleted (at plugin load a deleted file does not hide a BSA list this start).
    // A plugin with its own loose morphs.ini (a mod's file) is left out - skee reads that one.
    void ReserveMeshFiles()
    {
        const auto      folder = std::filesystem::path("Data/meshes/ShowRaceMenuNPC/Spare");
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        int made = 0;
        for (int i = 0; i < kSpareMeshes; ++i) {
            const auto file = folder / std::format("mesh{:02}.nif", i);
            if (const auto size = std::filesystem::file_size(file, ec); !ec && size < 64) {
                continue;  // there and empty
            }
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << "ShowRaceMenu NPC spare file";
            made += out ? 1 : 0;
        }
        logger::info("RealMenu: {} spare mesh files ready ({} made now)", kSpareMeshes, made);
        const std::filesystem::path tris("Data/meshes/actors/character/facegenmorphs/morphs");
        std::filesystem::create_directories((tris / PathOf(SpareTri(0))).parent_path(), ec);
        for (int i = 0; i < kSpareTris; ++i) {
            if (const auto file = tris / PathOf(SpareTri(i)); !std::filesystem::exists(file, ec)) {
                std::ofstream(file, std::ios::binary) << "ShowRaceMenu NPC spare file";
            }
        }
        // The game never sees a loose file made after its start: both lists of GiveRacesExpressions are there from now on
        const auto lists = std::filesystem::path(kRaceList.data).parent_path();
        WriteIfNew(lists / kExprSliders, ExprSliderText());
        for (int i = 0; i < kOwnSliderFiles; ++i) {
            if (const auto file = lists / OwnSliderFile(i); !std::filesystem::exists(file, ec)) {
                WriteIfNew(file, "# ShowRaceMenu NPC - RaceMenu's Expressions for one race (written at game start)\n");
            }
        }
        if (!std::filesystem::exists(kRaceList.data, ec)) {
            WriteIfNew(kRaceList.data, "# ShowRaceMenu NPC - races without extra sliders (written at game start)\n");
        }
    }

    void CopyBsaMorphInis()
    {
        try {
            const auto                  start = std::chrono::steady_clock::now();
            int                         bsas = 0, otherVersion = 0, broken = 0;
            const auto                  found = ReadBsaMorphInis(bsas, otherVersion, broken);
            const std::filesystem::path root("Data/meshes/actors/character/facegenmorphs");
            int                         old = 0, used = 0, mods = 0;
            std::string                 names;
            std::error_code             ec;
            if (std::filesystem::is_directory(root, ec)) {
                for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
                    try {
                        const auto      ini = it->path() / "morphs.ini";
                        std::error_code fec;
                        if (!it->is_directory(fec) || !std::filesystem::exists(ini, fec)) {
                            continue;
                        }
                        std::string first;
                        {
                            std::ifstream in(ini);
                            std::getline(in, first);
                        }
                        if ((first.starts_with(kExprMark) || first.starts_with(kExprMarkOld) || first.starts_with(kBsaCopyMark)) && std::filesystem::remove(ini, fec)) {
                            ++old;
                        }
                    } catch (...) {
                        // a folder name the code page can't hold - left alone
                    }
                }
            }
            std::string text = std::string(kListMark) + "\n";
            for (const auto& [key, ini] : found) {
                const auto loose = root / std::filesystem::path(std::u8string(ini.folder.begin(), ini.folder.end())) / "morphs.ini";
                if (std::filesystem::exists(loose, ec)) {
                    ++mods;  // the mod's own loose list (it wins over the BSA in game too) - skee reads it
                    continue;
                }
                text += std::format("\n# {} ({})\n", ini.folder, ini.bsa) + ini.text;
                ++used;
                names += " " + ini.folder;
            }
            std::string was;
            {
                std::ifstream in(kBsaList.data);
                was.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            bool written = false;
            if (was != text) {
                std::filesystem::create_directories(std::filesystem::path(kBsaList.data).parent_path(), ec);
                std::ofstream out(kBsaList.data, std::ios::trunc);
                out << text;
                written = static_cast<bool>(out);
                if (!written) {
                    logger::warn("RealMenu: could not write {}", kBsaList.data);
                }
            }
            logger::info("RealMenu: BSA-only RaceMenu morph lists (read from {} BSA file(s) at plugin load) - {} in Meshes\\ShowRaceMenuNPC\\morphs.ini{}{} "
                         "({}), {} left out (a mod's own loose morphs.ini), {} old file(s) of ours deleted from FaceGenMorphs{}{} ({:.0f} ms)",
                bsas, used, used ? ":" : "", names, written ? "written" : "unchanged", mods, old,
                otherVersion ? std::format(", {} BSA(s) not SSE v105 skipped", otherVersion) : std::string(),
                broken ? std::format(", {} BSA(s) / lists unreadable", broken) : std::string(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        } catch (const std::exception& e) {
            logger::warn("RealMenu: BSA morph lists not copied - {}", e.what());
        } catch (...) {
            logger::warn("RealMenu: BSA morph lists not copied - unknown error");
        }
    }

    // kPostLoad (skee64.dll is loaded, its LoadMods runs at kDataLoaded): hooks skee's ReadMorphs so it reads our lists.
    void InstallMorphListHook()
    {
        const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
        if (!module) {
            logger::warn("RealMenu: skee64.dll not loaded - our RaceMenu morph lists are not read");
            return;
        }
        const auto readMorphs = Skee::Get().readMorphs;
        if (!Skee::CodeIs(readMorphs, Skee::Get().readMorphsBytes)) {
            logger::warn("RealMenu: skee64 code differs at +{:X} (not RaceMenu 0.4.20 / 0.4.16?) - our RaceMenu morph lists are not read "
                         "(High Poly Head / ECE extra sliders, Expressions on replacer heads)",
                readMorphs);
            return;
        }
        const auto init = MH_Initialize();  // the other hooks accept MH_ERROR_ALREADY_INITIALIZED
        auto       target = reinterpret_cast<void*>(module + readMorphs);
        if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(target, reinterpret_cast<void*>(&ReadMorphsHook), reinterpret_cast<void**>(&g_readMorphs)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            logger::error("RealMenu: skee ReadMorphs hook FAILED - our RaceMenu morph lists are not read");
            return;
        }
        logger::info("RealMenu: skee ReadMorphs hooked (skee64+{:X}) - RaceMenu reads Meshes\\ShowRaceMenuNPC\\morphs.ini + expressions.ini", readMorphs);
    }

    void FillMissingMorphs()
    {
        auto dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            return;
        }
        const auto                                     start = std::chrono::steady_clock::now();
        std::unordered_map<std::string, std::uint32_t> vertices;  // lower-case path -> its tri's vertex count (0 = missing)
        auto triVertices = [&](const char* a_path) -> std::uint32_t {
            if (!a_path || !*a_path) {
                return 0;
            }
            const auto key = Lower(a_path);
            if (auto it = vertices.find(key); it != vertices.end()) {
                return it->second;
            }
            std::uint32_t               count = 0;
            GameFile inFile(key.starts_with("meshes\\") ? std::string(a_path) : std::format("Meshes\\{}", a_path));
            auto& in = *inFile;
            char                        head[12]{};
            if (in.good() && in.read(head, 12) && std::memcmp(head, "FRTRI", 5) == 0) {
                std::memcpy(&count, head + 8, 4);
            }
            vertices.emplace(key, count);
            return count;
        };
        using M = RE::BGSHeadPart::MorphIndices;
        constexpr M::MorphIndex kSlots[] = { M::kRaceMorph, M::kChargenMorph };
        auto&       parts = dh->GetFormArray<RE::BGSHeadPart>();
        // expression tri (lower case) -> a part's race / chargen tri that is there (the first part found)
        std::unordered_map<std::string, std::array<std::string, M::kTotal>> donors;
        for (auto part : parts) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            if (!expr || !*expr) {
                continue;
            }
            auto& donor = donors[Lower(expr)];
            for (auto slot : kSlots) {
                const char* path = part->morphs[slot].GetModel();
                if (donor[slot].empty() && triVertices(path) > 0) {
                    donor[slot] = path;
                }
            }
        }
        int fixed = 0;
        for (auto part : parts) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            const auto  count = triVertices(expr);
            auto        donor = count ? donors.find(Lower(expr)) : donors.end();
            if (donor == donors.end()) {
                continue;
            }
            for (auto slot : kSlots) {
                const char* path = part->morphs[slot].GetModel();
                const auto& use = donor->second[slot];
                if (!path || !*path || triVertices(path) > 0 || use.empty() || triVertices(use.c_str()) != count) {
                    continue;
                }
                const std::string was = path;
                part->morphs[slot].SetModel(use.c_str());
                ++fixed;
                logger::info("RealMenu: head part {} [{:08X}] - its {} morphs '{}' are not installed - '{}' used ({} vertices, like its expression morphs '{}')",
                    part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", was, use, count, expr);
            }
        }
        // a part that names NO
        // race / face slider tri at all (only its expression tri, 3832 vertices = High Poly Head) gets the one an installed
        // part of the same type and the same vertex count names - the part whose expression tri has the same file name
        // first. Only where such parts name one (vanilla hair / hairlines name none, so they stay as they are).
        auto fileOf = [](const char* a_path) {
            const auto low = Lower(a_path ? a_path : "");
            const auto cut = low.find_last_of("\\/");
            return cut == std::string::npos ? low : low.substr(cut + 1);
        };
        std::map<std::tuple<int, std::uint32_t, int>, std::string>              byMesh;  // (type, vertices, slot) -> tri
        std::map<std::tuple<int, std::uint32_t, int, std::string>, std::string> byName;  // + expression tri file name
        for (auto part : parts) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            const auto  count = triVertices(expr);
            if (!count) {
                continue;
            }
            const int type = static_cast<int>(part->type.get());
            for (auto slot : kSlots) {
                const char* path = part->morphs[slot].GetModel();
                if (path && *path && triVertices(path) == count) {
                    byMesh.emplace(std::tuple{ type, count, static_cast<int>(slot) }, path);
                    byName.emplace(std::tuple{ type, count, static_cast<int>(slot), fileOf(expr) }, path);
                }
            }
        }
        // a tri's reference vertices, centred (0.5.24-style placement offsets, e.g. 120 z, don't count)
        std::unordered_map<std::string, std::vector<RE::NiPoint3>> refs;
        auto triRef = [&](const std::string& a_path) -> const std::vector<RE::NiPoint3>& {
            const auto key = Lower(a_path);
            if (auto it = refs.find(key); it != refs.end()) {
                return it->second;
            }
            std::vector<RE::NiPoint3> out;
            GameFile inFile(key.starts_with("meshes\\") ? a_path : std::format("Meshes\\{}", a_path));
            auto& in = *inFile;
            char                        head[64]{};
            std::uint32_t               n = 0;
            if (in.good() && in.read(head, 64) && std::memcmp(head, "FRTRI003", 8) == 0) {
                std::memcpy(&n, head + 8, 4);
                if (n > 0 && n < 200000) {
                    out.resize(n);
                    if (!in.read(reinterpret_cast<char*>(out.data()), n * sizeof(RE::NiPoint3))) {
                        out.clear();
                    }
                }
            }
            if (!out.empty()) {
                RE::NiPoint3 mid{};
                for (const auto& v : out) {
                    mid += v;
                }
                mid = mid / static_cast<float>(out.size());
                for (auto& v : out) {
                    v -= mid;
                }
            }
            return refs.emplace(key, std::move(out)).first->second;
        };
        // same vertex order: mean distance of the centred reference vertices <= 1.5 (0.5.64's limit)
        auto sameOrder = [&](const std::string& a_a, const std::string& a_b) {
            const auto& a = triRef(a_a);
            const auto& b = triRef(a_b);
            if (a.empty() || a.size() != b.size()) {
                return false;
            }
            double sum = 0.0;
            for (std::size_t i = 0; i < a.size(); ++i) {
                sum += a[i].GetDistance(b[i]);
            }
            return sum / static_cast<double>(a.size()) <= 1.5;
        };
        int added = 0, refit = 0;
        using T = RE::BGSHeadPart::HeadPartType;
        for (auto part : parts) {
            const char* expr = part ? part->morphs[M::kDefaultMorph].GetModel() : nullptr;
            const auto  count = part ? triVertices(expr) : 0;
            // only face / eyes / brows - hair, hairlines and scalps are fitted to vanilla shapes and keep naming none
            const auto partType = part ? part->type.get() : T::kMisc;
            if (!count || (partType != T::kFace && partType != T::kEyes && partType != T::kEyebrows)) {
                continue;
            }
            const int type = static_cast<int>(partType);
            for (auto slot : kSlots) {
                const char* path = part->morphs[slot].GetModel();
                // Why: on Nyrified Delphine face sliders moved only the eyes and the face came apart.
                // NYRFemaleHead (3832 vertices, High Poly Head order) names the VANILLA FemaleHeadCharGen.tri (996) - the game skips
                // a tri of another vertex count, so the head never moved. A named tri with another vertex count than the part's
                // expression tri is replaced like a missing one (same vertex order checked).
                const auto named = path && *path ? triVertices(path) : 0u;
                if (path && *path && (named == 0 || named == count)) {
                    continue;  // named (installed or filled above) - or missing with nothing to fill it
                }
                std::string use;
                if (auto it = byName.find({ type, count, static_cast<int>(slot), fileOf(expr) }); it != byName.end()) {
                    use = it->second;
                } else if (auto it2 = byMesh.find({ type, count, static_cast<int>(slot) }); it2 != byMesh.end()) {
                    use = it2->second;
                }
                if (use.empty()) {
                    continue;
                }
                if (named) {
                    if (!sameOrder(use, expr)) {
                        logger::info("RealMenu: head part {} [{:08X}] - its {} morphs '{}' have {} vertices, its mesh {} - '{}' not used (other vertex order)",
                            part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", path, named, count, use);
                        continue;
                    }
                    const std::string was = path;
                    part->morphs[slot].SetModel(use.c_str());
                    ++refit;
                    logger::info("RealMenu: head part {} [{:08X}] - its {} morphs '{}' have {} vertices, its mesh {} - '{}' used (same vertex order)",
                        part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", was, named, count, use);
                    continue;
                }
                if (!sameOrder(use, expr)) {  // another shape with as many points (Frieren's eyes, the Khajit UBE race's)
                    logger::info("RealMenu: head part {} [{:08X}] names no {} morphs - '{}' has as many points but another shape, not used",
                        part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", use);
                    continue;
                }
                part->morphs[slot].SetModel(use.c_str());
                ++added;
                logger::info("RealMenu: head part {} [{:08X}] names no {} morphs - '{}' used ({} vertices, like its expression morphs '{}')",
                    part->GetFormEditorID(), part->GetFormID(), slot == M::kRaceMorph ? "race" : "face slider", use, count, expr);
            }
        }
        // (0.5.44's RaceMenu morphs.ini fill was removed in 0.5.54 - made for Redguarddiaspora heads, now not supported)
        logger::info("RealMenu: missing head part morph files - {} filled in, {} added to parts that name none, {} of the wrong "
                     "vertex count replaced, from parts of the same mesh ({} tri files checked, {:.0f} ms)",
            fixed, added, refit, vertices.size(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        GiveFittedPartsMorphs();
        GiveOwnFacesMorphs();
        FindFittedLashes();
        GiveFittedHeadSliders();
        ClearUnseenSliders();
        AddReplacerExpressions();  // after the fills (the chargen paths are final now)
        SKSE::GetTaskInterface()->AddTask([]() { SafeStep("GiveRacesExpressions", [] { GiveRacesExpressions(); }); });  // RaceMenu reads its files in between
        try {
            RemoveEmptyMorphFolders();  // after both (they may delete or fill folders)
        } catch (...) {
        }
    }
}
