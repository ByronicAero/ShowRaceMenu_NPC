// SkinTrace - skin data log (0.4.85, user 2026-11-15: "we probably can add a log system to track the skin data of the
// NPC"). Read-only diagnostic for the default-NPC skin problems (Docs/skin-structure.md): paints / makeup updating late,
// head tint wrong after leaving, face paint not following the lips, colours going grey. One `Skin:` line per moment:
//   face  = her face's tint texture and whether it is the PLAYER's (shared "Player face tint" render target)
//   tints = the session's tint list (what the menu edits): count, visible layers, Skin Tone (type 6)
//   record= her TESNPC tint layers (+0x260, what a head rebuild uses) and body colour (QNAM)
//   body  = the colour on her skin-tinted 3D (body / hands)
//   skee  = skee's player variable points at her? / skee's face-paint gate (HasOverlays) for her
//   paint = each `Face [OvlN]` node: texture, alpha, hidden, and whether it shares her face's vertex buffer
//           ("follows face") or not ("OWN buffer" = frozen copy: doesn't move with talking / sliders)
// Moments come from RealMenu (open, after colour / paint edits, Done, 1 / 3 / 6 s after) and from her 3D load later.
// 0.4.86: `Skin: PLAYER` lines too (the player's own tint list, user's pale-face-after-load bug): every RaceMenu open /
// close (+3 s), game save, 2 / 10 / 20 s after a load. 0.4.87: + RaceMenu.psc's own copy (what the save keeps).
// Off: set kOn = false.

#include "SkinTrace.h"

#include "RealMenu.h"

namespace SkinTrace
{
    namespace
    {
        constexpr bool kOn = true;
        // skee64 0.4.20: OverlayInterface::HasOverlays(this, refr) - true for skee's player or an AddOverlays'd actor
        // (the gate for re-adding face paint after a head rebuild). Its first instruction reads g_thePlayer +257FC8.
        constexpr std::uintptr_t kSkeeHasOverlays = 0xD6930;
        constexpr const char*    kSkeeHasOverlaysBytes = "4889742410574883ec20488b0587161800488bfa488bf148";
        constexpr std::uintptr_t kSkeeOverlayInterface = 0x238950;
        constexpr std::uintptr_t kSkeeThePlayer = 0x257FC8;
        constexpr int            kMaxFaceOverlays = 8;
        constexpr std::size_t    kPlayerTintList = 0xB18;  // PlayerCharacter tint masks (AE; same as RealMenu kTintList)  // skee64.ini [Overlays/Face] iNumOverlays (6 here); missing nodes skipped

        std::mutex                            g_soonLock;
        std::function<void()>                 g_soonFire;
        std::chrono::steady_clock::time_point g_soonDue;
        bool                                  g_soonWaiting = false;

        std::mutex                   g_rememberLock;
        std::unordered_set<RE::FormID> g_remembered;

        // Bytes from a hex string.
        std::vector<std::uint8_t> Hex(const char* a_hex)
        {
            std::vector<std::uint8_t> out;
            for (std::size_t i = 0; a_hex[i] && a_hex[i + 1]; i += 2) {
                out.push_back(static_cast<std::uint8_t>(std::stoul(std::string(a_hex + i, 2), nullptr, 16)));
            }
            return out;
        }

        // skee64.dll base if it is the checked 0.4.20 build, else 0.
        std::uintptr_t Skee()
        {
            static const std::uintptr_t base = []() -> std::uintptr_t {
                const auto skee = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
                const auto want = Hex(kSkeeHasOverlaysBytes);
                if (!skee || std::memcmp(reinterpret_cast<const void*>(skee + kSkeeHasOverlays), want.data(), want.size()) != 0) {
                    logger::warn("Skin: skee64 HasOverlays not found (not RaceMenu 0.4.20?) - skee part of the log left out");
                    return 0;
                }
                return skee;
            }();
            return base;
        }

        // Name of a loaded texture ("-" for none).
        std::string TexName(RE::NiSourceTexture* a_tex)
        {
            return a_tex && a_tex->name.c_str() && *a_tex->name.c_str() ? a_tex->name.c_str() : "-";
        }

        // The actor's face geometry and its lit material (null if none).
        struct Face
        {
            RE::BSGeometry*                   geo = nullptr;
            RE::BSLightingShaderMaterialBase* mat = nullptr;
        };
        Face FaceOf(RE::Actor* a_actor)
        {
            Face f;
            auto obj = a_actor ? a_actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace) : nullptr;
            f.geo = obj ? obj->AsGeometry() : nullptr;
            auto prop = f.geo ? f.geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
            auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            f.mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            return f;
        }

        // The face's tint texture (FaceGen material slot +0xA0), null if none.
        RE::NiSourceTexture* FaceTint(const Face& a_face)
        {
            if (!a_face.mat || a_face.mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return nullptr;
            }
            return static_cast<RE::BSLightingShaderMaterialFacegen*>(a_face.mat)->tintTexture.get();
        }

        // Vertex buffer of a dynamic shape (expressions / face sliders write it), null if static.
        void* DynData(RE::BSGeometry* a_geo)
        {
            auto dyn = a_geo ? a_geo->AsDynamicTriShape() : nullptr;
            return dyn ? dyn->GetDynamicTrishapeRuntimeData().dynamicData : nullptr;
        }

        // " | face ..." part: her tint texture and whether it is the player's.
        std::string FacePart(RE::Actor* a_actor, const Face& a_face)
        {
            if (!a_face.geo) {
                return " | face: none loaded";
            }
            auto tint = FaceTint(a_face);
            std::string whose = "own";
            if (auto player = RE::PlayerCharacter::GetSingleton(); player && player != a_actor && tint &&
                                                                  tint == FaceTint(FaceOf(player))) {
                whose = "SAME AS PLAYER'S";
            }
            return std::format(" | face '{}' tint {} ({}) vertices {}", a_face.geo->name.c_str(), TexName(tint), whose,
                DynData(a_face.geo) ? "dynamic" : "static");
        }

        // The game's TintMask: texture, colour, alpha, type.
        struct TintMaskRaw
        {
            RE::TESTexture* texture;  // 00
            std::uint8_t    red;      // 08
            std::uint8_t    green;    // 09
            std::uint8_t    blue;     // 0A
            std::uint8_t    pad0B;    // 0B
            float           alpha;    // 0C
            std::uint32_t   type;     // 10
        };

        // " | <label> ..." part: a tint list (the session's / the player's).
        std::string TintsPart(const std::vector<Tint>* a_tints, std::string_view a_label = "session tints")
        {
            if (!a_tints) {
                return std::format(" | {}: none", a_label);
            }
            int         visible = 0;
            std::string skin = "-";
            std::string list;
            for (const auto& t : *a_tints) {
                if (t.type == 6 && skin == "-") {
                    skin = std::format("{:08X}", t.argb);
                }
                if ((t.argb >> 24) != 0) {
                    ++visible;
                    const auto slash = t.texture.find_last_of("\\/");
                    list += std::format(" {}:{:08X}:{}", t.type, t.argb, slash == std::string::npos ? t.texture : t.texture.substr(slash + 1));
                }
            }
            const std::string first = a_tints->empty() ? std::string("-") : std::format("{:08X}", a_tints->front().argb);
            return std::format(" | {} {} visible {} layer0 {} skin {} -{}", a_label, a_tints->size(), visible, first, skin,
                list.empty() ? " none" : list);
        }

        // Main thread (0.4.87): RaceMenu.psc's own copy of the player's tints (script variables _tintColors int[128] /
        // _tintTextures string[128] of the "RaceMenu" script on quest RaceMenu.esp 0x800). SaveTints fills it, the save
        // keeps it, LoadTints puts it back ~5 s after a load. false = script / arrays not found.
        bool RaceMenuCopy(std::vector<Tint>& a_out, std::int32_t& a_type0)
        {
            auto object = RealMenu::RaceMenuScript();
            auto colors = object ? object->GetVariable("_tintColors") : nullptr;
            auto textures = object ? object->GetVariable("_tintTextures") : nullptr;
            if (!colors || !textures || !colors->IsArray() || !textures->IsArray()) {
                return false;
            }
            auto types = object->GetVariable("_tintTypes");
            auto ta = types && types->IsArray() ? types->GetArray() : nullptr;
            a_type0 = ta && !ta->empty() && (*ta)[0].IsInt() ? (*ta)[0].GetSInt() : -1;
            auto c = colors->GetArray();
            auto t = textures->GetArray();
            if (!c || !t) {
                return false;
            }
            const auto n = std::min(c->size(), t->size());
            for (std::uint32_t i = 0; i < n; ++i) {
                const auto& cv = (*c)[i];
                const auto& tv = (*t)[i];
                const auto  color = cv.IsInt() ? static_cast<std::uint32_t>(cv.GetSInt()) : 0u;
                const auto  texture = tv.IsString() ? std::string(tv.GetString()) : std::string();
                if (color == 0 && texture.empty()) {
                    break;  // SaveTints clears the rest of the 128 slots
                }
                a_out.push_back({ 0, color, texture });
            }
            return true;
        }

        // " | RaceMenu copy ..." part (0.4.87): the copy's count / visible / layer 0 and the layers where it differs from
        // the live list (colour RGB or texture). A save made while it shows race defaults loads with a pale face.
        std::string CopyPart(const std::vector<Tint>& a_live)
        {
            std::vector<Tint> copy;
            std::int32_t      type0 = -1;
            if (!RaceMenuCopy(copy, type0)) {
                return " | RaceMenu copy: not found";
            }
            int visible = 0;
            for (const auto& x : copy) {
                visible += (x.argb >> 24) != 0;
            }
            std::string diff;
            const auto  n = std::max(copy.size(), a_live.size());
            for (std::size_t i = 0; i < n; ++i) {
                const bool same = i < copy.size() && i < a_live.size() &&
                                  (copy[i].argb & 0xFFFFFF) == (a_live[i].argb & 0xFFFFFF) &&
                                  _stricmp(copy[i].texture.c_str(), a_live[i].texture.c_str()) == 0;
                if (!same) {
                    diff += std::format("{}{}", diff.empty() ? "" : ",", i);
                }
            }
            return std::format(" | RaceMenu copy {} visible {} layer0 {} type0 {}{} - {}", copy.size(), visible,
                copy.empty() ? std::string("-") : std::format("{:08X}", copy.front().argb), type0,
                type0 == 0 ? " (next load saves defaults over it)" : "",
                diff.empty() ? std::string("same as live") : "DIFFERS from live at " + diff);
        }

        // " | record ..." part: her TESNPC tint layers and body colour (what a head rebuild / 3D load uses).
        std::string RecordPart(RE::Actor* a_actor)
        {
            auto base = a_actor->GetActorBase();
            if (!base) {
                return " | record: none";
            }
            std::string out;
            int         count = 0;
            int         used = 0;
            if (auto layers = base->tintLayers) {
                for (auto layer : *layers) {
                    if (!layer) {
                        continue;
                    }
                    ++count;
                    if (layer->interpolationValue > 0) {
                        ++used;
                        out += std::format(" {}:{:02X}{:02X}{:02X}@{:.2f}", layer->tintIndex, layer->tintColor.red, layer->tintColor.green,
                            layer->tintColor.blue, layer->interpolationValue / 100.0f);
                    }
                }
            }
            const auto& b = base->bodyTintColor;
            return std::format(" | record layers {} used {}{} body {:02X}{:02X}{:02X}", count, used, out, b.red, b.green, b.blue);
        }

        // " | body ..." part: the colour on her first skin-tinted mesh (body / hands).
        std::string BodyPart(RE::Actor* a_actor)
        {
            auto root = a_actor->Get3D(false);
            if (!root) {
                return " | body: no 3D";
            }
            std::string out = " | body: no skin-tinted mesh";
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                    const auto& c = static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat)->tintColor;
                    out = std::format(" | body '{}' {:02X}{:02X}{:02X}", a_geo->name.c_str(), static_cast<int>(c.red * 255.0f + 0.5f),
                        static_cast<int>(c.green * 255.0f + 0.5f), static_cast<int>(c.blue * 255.0f + 0.5f));
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return out;
        }

        // " | skee ..." part: skee's player variable / face-paint gate for her.
        std::string SkeePart(RE::Actor* a_actor)
        {
            const auto skee = Skee();
            if (!skee) {
                return " | skee: ?";
            }
            auto       var = *reinterpret_cast<RE::Actor***>(skee + kSkeeThePlayer);
            const bool isPlayer = var && *var == a_actor;
            using HasOverlays = bool (*)(void*, RE::TESObjectREFR*);
            const bool gate = reinterpret_cast<HasOverlays>(skee + kSkeeHasOverlays)(reinterpret_cast<void*>(skee + kSkeeOverlayInterface), a_actor);
            return std::format(" | skee player = her: {}, face paint re-added on head rebuild: {}", isPlayer ? "yes" : "no", gate ? "yes" : "NO");
        }

        // " | paint ..." part: each `Face [OvlN]` node on her 3D.
        std::string PaintPart(RE::Actor* a_actor, const Face& a_face)
        {
            auto root = a_actor->Get3D(false);
            if (!root) {
                return " | paint: no 3D";
            }
            const auto  faceData = DynData(a_face.geo);
            std::string out;
            int         blank = 0;
            int         missing = 0;
            for (int i = 0; i < kMaxFaceOverlays; ++i) {
                const RE::BSFixedString name(std::format("Face [Ovl{}]", i));
                auto                    obj = root->GetObjectByName(name);
                auto                    geo = obj ? obj->AsGeometry() : nullptr;
                if (!geo) {
                    ++missing;
                    continue;
                }
                auto        prop = geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto        shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto        mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                const char* path = mat && mat->textureSet ? mat->textureSet->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr;
                std::string tex = path && *path ? path : TexName(mat ? mat->diffuseTexture.get() : nullptr);
                const auto  low = [&]() {
                    std::string l = tex;
                    for (auto& c : l) {
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    }
                    return l;
                }();
                if (tex == "-" || low.find("default.dds") != std::string::npos) {
                    ++blank;
                    continue;
                }
                const auto  data = DynData(geo);
                std::string shape = !data ? "static copy" : (faceData && data == faceData ? "follows face" : "OWN buffer (frozen)");
                out += std::format(" [Ovl{}] {} alpha {:.2f}{} {}", i, tex, mat ? mat->materialAlpha : 0.0f,
                    obj->GetFlags().any(RE::NiAVObject::Flag::kHidden) ? " hidden" : "", shape);
            }
            if (missing == kMaxFaceOverlays) {
                return " | paint: no Face [Ovl] nodes on her";
            }
            return std::format(" | paint{} ({} blank, {} nodes)", out.empty() ? " none" : out, blank, kMaxFaceOverlays - missing);
        }

        // " | parts ..." part: her face node's meshes, dynamic (D, morphs live) or static (S).
        std::string PartsPart(RE::Actor* a_actor)
        {
            auto node = a_actor->GetFaceNode();
            if (!node) {
                return " | parts: no face node";
            }
            std::string out;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                out += std::format(" {}({})", a_geo->name.c_str(), DynData(a_geo) ? "D" : "S");
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return " | parts" + (out.empty() ? std::string(" none") : out);
        }

        // Main thread: the player's line after a_seconds.
        void PlayerLater(std::string a_moment, int a_seconds)
        {
            std::thread([a_moment, a_seconds]() {
                std::this_thread::sleep_for(std::chrono::seconds(a_seconds));
                SKSE::GetTaskInterface()->AddTask([a_moment]() { LogPlayer(a_moment); });
            }).detach();
        }

        // RaceMenu open / close: the player's line then and 3 s later (0.4.86).
        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!a_event || a_event->menuName != RE::RaceSexMenu::MENU_NAME) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const std::string what = std::format("RaceMenu {} ({})", a_event->opening ? "opened" : "closed",
                    RealMenu::Active() ? "NPC session" : "own");
                SKSE::GetTaskInterface()->AddTask([what]() { LogPlayer(what); });  // queued after RealMenu's End on close
                PlayerLater(what + ", 3 s after", 3);
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // Logs her line again a little after her 3D loaded (head / paint built by then).
        class LoadSink : public RE::BSTEventSink<RE::TESObjectLoadedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                if (!a_event || !a_event->loaded) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                {
                    std::lock_guard lock(g_rememberLock);
                    if (!g_remembered.contains(a_event->formID)) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                }
                const auto id = a_event->formID;
                std::thread([id]() {
                    std::this_thread::sleep_for(std::chrono::seconds(2));
                    SKSE::GetTaskInterface()->AddTask([id]() {
                        if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor->Is3DLoaded()) {
                            Log(actor, "3D loaded (2 s after)", nullptr);
                        }
                    });
                }).detach();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    bool On()
    {
        return kOn;
    }

    void Log(RE::Actor* a_actor, std::string_view a_moment, const std::vector<Tint>* a_tints, bool a_parts)
    {
        if (!kOn || !a_actor) {
            return;
        }
        const auto face = FaceOf(a_actor);
        std::string line = std::format("Skin: {} [{:08X}] {}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_moment);
        line += FacePart(a_actor, face);
        line += TintsPart(a_tints);
        line += RecordPart(a_actor);
        line += BodyPart(a_actor);
        line += SkeePart(a_actor);
        line += PaintPart(a_actor, face);
        if (a_parts) {
            line += PartsPart(a_actor);
        }
        logger::info("{}", line);
    }

    void LogPlayer(std::string_view a_moment)
    {
        auto player = RE::PlayerCharacter::GetSingleton();
        if (!kOn || !player) {
            return;
        }
        std::vector<Tint> tints;
        auto list = reinterpret_cast<RE::BSTArray<TintMaskRaw*>*>(reinterpret_cast<std::byte*>(player) + kPlayerTintList);
        for (auto mask : *list) {
            if (!mask) {
                continue;
            }
            const auto a = static_cast<std::uint32_t>(std::clamp(mask->alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            tints.push_back({ mask->type, a << 24 | std::uint32_t(mask->red) << 16 | std::uint32_t(mask->green) << 8 | mask->blue,
                mask->texture ? mask->texture->textureName.c_str() : "" });
        }
        std::string line = std::format("Skin: PLAYER {}", a_moment);
        line += TintsPart(&tints, "her tints");
        line += CopyPart(tints);
        if (auto base = player->GetActorBase()) {
            const auto& b = base->bodyTintColor;
            line += std::format(" | body QNAM {:02X}{:02X}{:02X}", b.red, b.green, b.blue);
        }
        line += std::format(" | face tint {}", TexName(FaceTint(FaceOf(player))));
        logger::info("{}", line);
    }

    void PlayerAfterLoad()
    {
        if (!kOn) {
            return;
        }
        for (int s : { 2, 10, 20 }) {
            PlayerLater(std::format("{} s after a load", s), s);
        }
    }

    void Soon(std::function<void()> a_fire, int a_delayMs)
    {
        if (!kOn) {
            return;
        }
        std::lock_guard lock(g_soonLock);
        g_soonFire = std::move(a_fire);
        g_soonDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(a_delayMs);
        if (g_soonWaiting) {
            return;  // the waiting thread picks up the new deadline / moment
        }
        g_soonWaiting = true;
        std::thread([]() {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                std::function<void()> fire;
                {
                    std::lock_guard lock(g_soonLock);
                    if (std::chrono::steady_clock::now() < g_soonDue) {
                        continue;
                    }
                    fire = std::move(g_soonFire);
                    g_soonFire = nullptr;
                    g_soonWaiting = false;
                }
                if (fire) {
                    SKSE::GetTaskInterface()->AddTask(fire);
                }
                return;
            }
        }).detach();
    }

    void Remember(RE::Actor* a_actor)
    {
        if (!kOn || !a_actor) {
            return;
        }
        std::lock_guard lock(g_rememberLock);
        g_remembered.insert(a_actor->GetFormID());
    }

    void Install()
    {
        if (!kOn) {
            return;
        }
        static LoadSink sink;
        if (auto holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESObjectLoadedEvent>(&sink);
        }
        static MenuSink menuSink;
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&menuSink);
        }
        logger::info("Skin: skin data log on (lines 'Skin:')");
    }
}
