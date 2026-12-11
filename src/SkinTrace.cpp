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
// 0.4.224: + face block (her face vertex block, made by skee? skee's paint source shape) and each frozen overlay's block;
// + a line 1 s after a face slider (Docs/facepaint-playertint-structure.md 5.2).
// 0.4.234 (user: "is there a way to dig deeper?"): + head (baked FaceGen head or built at runtime), hair colour form +
// value, the colour on her hair / brow meshes (HairTint), body colour read from the body mesh (not a paint shape).
// 0.4.254 (Docs/oskin-structure.md 7.1): `Skin3D:` dump - every skin / eye mesh of her 3D (head vs body: texture set,
// loaded textures, face tint, body colour) + a compare line; at open, Skin Texture, Erin extra preset, Done, resets.
// 0.5.20: + each body skin shape's render settings (shine, glow, alpha, flags) and every SHOWN paint shape (Chooey body colour hunt).
// 0.5.88: diagnostic - RaceMenu.psc's copy of the player's colours read every 0.1 s for 6 s after a load (changes logged).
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

        // 0.4.224: what skee64's NiAllocate_Hooked writes in front of a vertex block it made (inside BSDynamicTriShape::
        // CreateClone D385B0): [-0x10] refcount, [-0x8] 0. skee shares only such blocks with face paint, others get a
        // frozen copy. Heuristic read, page checked first: "skee block (refs N)" / "not skee's" / "unreadable" / "-".
        std::string BlockState(const void* a_block)
        {
            if (!a_block) {
                return "-";
            }
            const auto               head = reinterpret_cast<std::uintptr_t>(a_block) - 0x10;
            MEMORY_BASIC_INFORMATION mbi{};
            constexpr DWORD          readable = PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE;
            if (!VirtualQuery(reinterpret_cast<const void*>(head), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
                (mbi.Protect & readable) == 0 || (mbi.Protect & PAGE_GUARD) != 0 ||
                head + 0x10 > reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize) {
                return "unreadable";
            }
            const auto refs = *reinterpret_cast<const std::uintptr_t*>(head);
            const auto zero = *reinterpret_cast<const std::uintptr_t*>(head + 8);
            return refs >= 1 && refs <= 64 && zero == 0 ? std::format("skee block (refs {})", refs) : "not skee's";
        }

        // 0.4.224: the face shape skee copies / shares for face paint (SKSETaskInstallFaceOverlay::Run): her face node's
        // child named after her CURRENT Face head part, its first FaceGen-shaded geometry. Null if none.
        RE::BSGeometry* SkeeFaceSource(RE::Actor* a_actor)
        {
            auto npc = a_actor->GetActorBase();
            auto faceNode = a_actor->GetFaceNode();
            auto part = npc && faceNode ? npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kFace) : nullptr;
            auto node = part ? faceNode->GetObjectByName(part->formEditorID) : nullptr;
            if (!node) {
                return nullptr;
            }
            RE::BSGeometry* found = nullptr;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                if (shader && shader->material && shader->material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen) {
                    found = a_geo;
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return found;
        }

        // 0.4.224: " | face block ..." part (Docs/facepaint-playertint-structure.md 5.2): her face's vertex block and
        // whether skee made it, and whether skee's face-paint source shape is the same face.
        std::string FaceBlockPart(RE::Actor* a_actor, const Face& a_face)
        {
            const auto faceData = DynData(a_face.geo);
            auto       skee = SkeeFaceSource(a_actor);
            const auto skeeData = DynData(skee);
            std::string src = !skee ? "none" :
                              skee == a_face.geo ? "same shape" :
                                                   std::format("OTHER shape '{}' block {:X} {}", skee->name.c_str(),
                                                       reinterpret_cast<std::uintptr_t>(skeeData), BlockState(skeeData));
            return std::format(" | face block {:X} {}, skee's paint source: {}", reinterpret_cast<std::uintptr_t>(faceData),
                BlockState(faceData), src);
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

        // 0.5.88 (user screenshot 2026-12-11 07:19: the player's colours lost within 2 s of a load - RaceMenu's copy good at the
        // load, race defaults 2 s later, the guard had run): diagnostic. Main thread: a short text of the copy (count, visible,
        // layer 0, type 0) and of the live list (count, visible, layer 0).
        std::string CopyAndLiveShort()
        {
            std::vector<Tint> copy;
            std::int32_t      type0 = -1;
            std::string       out = "copy not found";
            if (RaceMenuCopy(copy, type0)) {
                int visible = 0;
                for (const auto& x : copy) {
                    visible += (x.argb >> 24) != 0;
                }
                out = std::format("copy {} visible {} layer0 {} type0 {}", copy.size(), visible,
                    copy.empty() ? std::string("-") : std::format("{:08X}", copy.front().argb), type0);
            }
            auto player = RE::PlayerCharacter::GetSingleton();
            if (player) {
                int           visible = 0;
                std::uint32_t first = 0;
                bool          haveFirst = false;
                auto list = reinterpret_cast<RE::BSTArray<TintMaskRaw*>*>(reinterpret_cast<std::byte*>(player) + kPlayerTintList);  // like LogPlayer
                for (auto mask : *list) {
                    if (!mask) {
                        continue;
                    }
                    const auto a = static_cast<std::uint32_t>(std::clamp(mask->alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
                    visible += a != 0;
                    if (!haveFirst) {
                        haveFirst = true;
                        first = a << 24 | std::uint32_t(mask->red) << 16 | std::uint32_t(mask->green) << 8 | mask->blue;
                    }
                }
                out += std::format(" | live {} visible {} layer0 {}", list->size(), visible,
                    haveFirst ? std::format("{:08X}", first) : std::string("-"));
            }
            return out;
        }

        // 0.5.88 diagnostic: every 0.1 s for 6 s after a load the copy is read on the main thread; each change is logged with
        // its time since the load (what else ran then: the log lines around it).
        void WatchCopyAfterLoad()
        {
            auto last = std::make_shared<std::string>();
            std::thread([last]() {
                const auto start = std::chrono::steady_clock::now();
                for (int step = 1; step <= 60; ++step) {
                    std::this_thread::sleep_until(start + std::chrono::milliseconds(100 * step));
                    SKSE::GetTaskInterface()->AddTask([last, step]() {
                        try {
                            auto now = CopyAndLiveShort();
                            if (now != *last) {
                                logger::info("Skin: PLAYER copy watch +{:.1f} s after a load: {}{}", step / 10.0, now,
                                    last->empty() ? " (first read)" : " (CHANGED)");
                                *last = std::move(now);
                            }
                        } catch (...) {
                        }
                    });
                }
            }).detach();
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
                const std::string_view name = a_geo->name.c_str() ? a_geo->name.c_str() : "";
                if (name.find("[Ovl") != std::string_view::npos || name.find("[SOvl") != std::string_view::npos) {
                    return RE::BSVisit::BSVisitControl::kContinue;  // 0.4.234: a paint shape, not her body
                }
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

        // 0.4.234: " | head ... | hair ..." part: baked FaceGen head (tint from facegendata) or built at runtime, her hair
        // colour form + value, and the colour each hair-tinted mesh on her face node shows (hair, hairline, brows).
        std::string HeadHairPart(RE::Actor* a_actor, const Face& a_face)
        {
            std::string out;
            const auto  tint = TexName(FaceTint(a_face));
            std::string low = tint;
            for (auto& c : low) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            // 0.4.235: read from her face's colour texture (not the head mesh): a render can sit on a baked head too
            out += std::format(" | face colours from {}", low.find("facegendata") != std::string::npos ? "its FaceGen file (baked)" :
                                                          low.find("chargen") != std::string::npos      ? "a preset tint file" :
                                                          low.find("showracemenunpc") != std::string::npos ? "this plugin's render" :
                                                                                                         "a game render");
            auto base = a_actor->GetActorBase();
            auto color = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
            if (color) {
                out += std::format(" | hair colour {:08X} {:02X}{:02X}{:02X}", color->GetFormID(), color->color.red, color->color.green,
                    color->color.blue);
            } else {
                out += " | hair colour none";
            }
            auto node = a_actor->GetFaceNode();
            if (!node) {
                return out;
            }
            std::string meshes;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (mat && mat->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                    const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                    meshes += std::format(" {}={:02X}{:02X}{:02X}", a_geo->name.c_str() ? a_geo->name.c_str() : "?",
                        static_cast<int>(c.red * 255.0f + 0.5f), static_cast<int>(c.green * 255.0f + 0.5f), static_cast<int>(c.blue * 255.0f + 0.5f));
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            out += " | hair meshes" + (meshes.empty() ? std::string(" none") : meshes);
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
                if (data && data != faceData) {  // 0.4.224: a skee block here = shared with an OLD face block (candidate C)
                    shape += std::format(" block {:X} {}{}", reinterpret_cast<std::uintptr_t>(data), BlockState(data),
                        data == DynData(SkeeFaceSource(a_actor)) ? " = skee's paint source" : "");
                }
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
            // 0.4.237 (user: UBE brows light while hair black after Xina; brow mesh tint read dark): every mesh with
            // hidden flag, shader type, diffuse texture file and tint colour - which one draws what is on screen
            std::string out;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                auto        prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto        shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto        mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                const auto  feature = mat ? mat->GetFeature() : RE::BSShaderMaterial::Feature::kNone;
                std::string kind = !mat                                                  ? "noshader" :
                                   feature == RE::BSShaderMaterial::Feature::kHairTint    ? "HairTint" :
                                   feature == RE::BSShaderMaterial::Feature::kFaceGen     ? "FaceGen" :
                                   feature == RE::BSShaderMaterial::Feature::kFaceGenRGBTint ? "SkinTint" :
                                                                                            std::format("f{}", static_cast<int>(feature));
                if (feature == RE::BSShaderMaterial::Feature::kHairTint) {
                    const auto& c = static_cast<RE::BSLightingShaderMaterialHairTint*>(mat)->tintColor;
                    kind += std::format(" {:02X}{:02X}{:02X}", static_cast<int>(c.red * 255.0f + 0.5f), static_cast<int>(c.green * 255.0f + 0.5f),
                        static_cast<int>(c.blue * 255.0f + 0.5f));
                }
                const char* tex = mat && mat->textureSet ? mat->textureSet->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr;
                std::string file = tex && *tex ? PathText(std::filesystem::path(tex).filename()) : "-";
                // 0.4.240 (UBE brows light while the brow mesh is dark-tinted): drawing details for brow meshes - material
                // alpha, alpha property, skinning, world position + size, vertex data size
                std::string extra;
                const std::string_view geoName = a_geo->name.c_str() ? a_geo->name.c_str() : "";
                if (geoName.find("Brow") != std::string_view::npos || geoName.find("brow") != std::string_view::npos) {
                    auto        alphaProp = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kProperty].get();
                    auto        alpha = alphaProp ? netimmerse_cast<RE::NiAlphaProperty*>(alphaProp) : nullptr;
                    auto        dyn = a_geo->AsDynamicTriShape();
                    const auto& b = a_geo->worldBound;
                    extra = std::format(" [alpha {:.2f}, alphaProp {}, skin {}, at {:.1f} {:.1f} {:.1f} r {:.1f}, data {}]",
                        mat ? mat->materialAlpha : -1.0f,
                        alpha ? std::format("{:04X}/{}", alpha->alphaFlags, alpha->alphaThreshold) : std::string("none"),
                        a_geo->GetGeometryRuntimeData().skinInstance ? "yes" : "NO", b.center.x, b.center.y, b.center.z, b.radius,
                        dyn ? dyn->GetDynamicTrishapeRuntimeData().dataSize : 0u);
                }
                out += std::format(" {}({}{}, {}, {}{})", a_geo->name.c_str(), DynData(a_geo) ? "D" : "S",
                    a_geo->GetFlags().any(RE::NiAVObject::Flag::kHidden) ? " HIDDEN" : "", kind, file, extra);
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return " | parts" + (out.empty() ? std::string(" none") : out);
        }

        // 0.4.254: a texture path with its leading "textures\" cut ("-" for none).
        std::string ShortPath(const char* a_path)
        {
            if (!a_path || !*a_path) {
                return "-";
            }
            std::string_view p = a_path;
            if (p.size() > 9 && _strnicmp(p.data(), "textures\\", 9) == 0) {
                p.remove_prefix(9);
            }
            return std::string(p);
        }

        // 0.4.254: folder of a texture path, lower case ("-" for none) - head vs body compare.
        std::string FolderOf(const std::string& a_path)
        {
            const auto slash = a_path.find_last_of("\\/");
            if (a_path == "-" || slash == std::string::npos) {
                return "-";
            }
            std::string f = a_path.substr(0, slash);
            for (auto& c : f) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return f;
        }

        // 0.4.254: true if a_obj is a_node or sits under it.
        bool IsUnder(const RE::NiAVObject* a_obj, const RE::NiAVObject* a_node)
        {
            for (auto o = a_obj; o && a_node; o = o->parent) {
                if (o == a_node) {
                    return true;
                }
            }
            return false;
        }

        // 0.4.254: 0..1 colour as RRGGBB.
        std::string Rgb(const RE::NiColor& a_c)
        {
            return std::format("{:02X}{:02X}{:02X}", static_cast<int>(a_c.red * 255.0f + 0.5f), static_cast<int>(a_c.green * 255.0f + 0.5f),
                static_cast<int>(a_c.blue * 255.0f + 0.5f));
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
        line += HeadHairPart(a_actor, face);  // 0.4.234
        line += TintsPart(a_tints);
        line += RecordPart(a_actor);
        line += BodyPart(a_actor);
        line += SkeePart(a_actor);
        line += FaceBlockPart(a_actor, face);  // 0.4.224
        line += PaintPart(a_actor, face);
        if (a_parts || a_moment.find("colour edit") != std::string_view::npos || a_moment.find("Done") != std::string_view::npos) {  // 0.4.237
            line += PartsPart(a_actor);
        }
        logger::info("{}", line);
    }

    namespace
    {
        // 0.5.20 diagnostic (user 2026-12-09, Chooey's Eudora: body colour off after any RaceMenu session, Reset NPC fixes
        // it; textures + tint colour identical in the log): a skin shape's render settings - shine (specular colour / scale /
        // glossiness), glow (emissive colour x mult), alpha, rim / subsurface, shader flags, the loaded subsurface /
        // specular maps and alpha blending.
        std::string RenderPart(RE::BSGeometry* a_geo, RE::BSLightingShaderProperty* a_shader, RE::BSLightingShaderMaterialBase* a_mat)
        {
            const auto& sc = a_mat->specularColor;
            const auto  glow = a_shader->emissiveColor ? Rgb(*a_shader->emissiveColor) : std::string("-");
            auto        alphaProp = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kProperty].get();
            return std::format(" | shine {} x{:.2f} gloss {:.1f} | glow {} x{:.2f} | alpha {:.2f}/{:.2f} rim {:.2f} sss {:.2f} | flags {:016X} | "
                               "loaded sk/s {} | blend {}",
                Rgb(sc), a_mat->specularColorScale, a_mat->specularPower, glow, a_shader->emissiveMult, a_mat->materialAlpha,
                a_shader->alpha, a_mat->rimLightPower, a_mat->subSurfaceLightRolloff, a_shader->flags.underlying(),
                TexName(a_mat->specularBackLightingTexture.get()), alphaProp ? "yes" : "no");
        }
    }

    void Dump3D(RE::Actor* a_actor, std::string_view a_moment)
    {
        if (!kOn || !a_actor) {
            return;
        }
        auto       root = a_actor->Get3D(false);
        auto       base = a_actor->GetActorBase();
        auto       race = a_actor->GetRace();
        const auto skin = base && base->skin ? base->skin : race ? race->skin : nullptr;
        const std::string prefix = std::format("Skin3D: {} [{:08X}] {}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_moment);
        if (!root) {
            logger::info("{} | no 3D", prefix);
            return;
        }
        const auto& q = base ? base->bodyTintColor : RE::Color{};
        logger::info("{} | race {} | skin {:08X} ({}) | body QNAM {:02X}{:02X}{:02X}", prefix,
            race && race->GetFormEditorID() ? race->GetFormEditorID() : "?", skin ? skin->GetFormID() : 0u,
            base && base->skin ? "its own WNAM" : "race skin", q.red, q.green, q.blue);
        auto        faceNode = a_actor->GetFaceNode();
        int         overlays = 0;
        std::string headFolder = "-";
        std::string bodyFolder = "-";
        std::string headTint = "-";
        std::string bodyColour = "-";
        RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
            auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
            auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            const auto feature = mat ? mat->GetFeature() : RE::BSShaderMaterial::Feature::kNone;
            if (feature == RE::BSShaderMaterial::Feature::kEye) {  // eyes too (Erin Extra Preset "Eyes" bug)
                auto        set = mat->textureSet.get();
                const char* d = set ? set->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr;
                logger::info("Skin3D:   eye '{}'{} | set d={} | loaded d={}", a_geo->name.c_str() ? a_geo->name.c_str() : "",
                    a_geo->GetFlags().any(RE::NiAVObject::Flag::kHidden) ? " HIDDEN" : "", ShortPath(d), TexName(mat->diffuseTexture.get()));
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            if (feature != RE::BSShaderMaterial::Feature::kFaceGen && feature != RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                return RE::BSVisit::BSVisitControl::kContinue;  // skin shaders only (as OSkin's Diagnostics)
            }
            const std::string_view name = a_geo->name.c_str() ? a_geo->name.c_str() : "";
            if (name.find("[Ovl") != std::string_view::npos || name.find("[SOvl") != std::string_view::npos) {
                ++overlays;  // RaceMenu paint shapes: copies of the skin under them
                if (!a_geo->GetFlags().any(RE::NiAVObject::Flag::kHidden)) {  // 0.5.20: a shown one, with its settings
                    auto        set = mat->textureSet.get();
                    std::string colour = "-";
                    if (feature == RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                        colour = Rgb(static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat)->tintColor);
                    }
                    logger::info("Skin3D:   paint '{}' shown | d={} loaded {} | colour {}{}", name,
                        ShortPath(set ? set->GetTexturePath(RE::BSTextureSet::Textures::kDiffuse) : nullptr), TexName(mat->diffuseTexture.get()),
                        colour, RenderPart(a_geo, shader, mat));
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const bool  head = IsUnder(a_geo, faceNode);
            const bool  faceGen = feature == RE::BSShaderMaterial::Feature::kFaceGen;
            auto        set = mat->textureSet.get();
            const auto  path = [&](RE::BSTextureSet::Texture a_slot) { return ShortPath(set ? set->GetTexturePath(a_slot) : nullptr); };
            const auto  diffuse = path(RE::BSTextureSet::Textures::kDiffuse);
            const bool  hidden = a_geo->GetFlags().any(RE::NiAVObject::Flag::kHidden);
            std::string line = std::format("Skin3D:   {} '{}' {}{} | set d={} n={} sk={} det={} s={} | loaded d={} n={}", head ? "head" : "body",
                name, faceGen ? "FaceGen" : "SkinTint", hidden ? " HIDDEN" : "", diffuse, path(RE::BSTextureSet::Textures::kNormal),
                path(RE::BSTextureSet::Textures::kSubsurfaceTint), path(RE::BSTextureSet::Textures::kDetailMap),
                path(RE::BSTextureSet::Textures::kSpecular), TexName(mat->diffuseTexture.get()), TexName(mat->normalTexture.get()));
            if (faceGen) {
                // the face tint / detail / subsurface sit on the material without a path (OSkin KeepDirectFaceTextures)
                auto fg = static_cast<RE::BSLightingShaderMaterialFacegen*>(mat);
                line += std::format(" | tint {} detail {} subsurface {}", TexName(fg->tintTexture.get()), TexName(fg->detailTexture.get()),
                    TexName(fg->subsurfaceTexture.get()));
                if (head && !hidden && headFolder == "-") {
                    headFolder = FolderOf(diffuse);
                    headTint = TexName(fg->tintTexture.get());
                }
            } else {
                const auto colour = Rgb(static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat)->tintColor);
                line += " | colour " + colour;
                line += RenderPart(a_geo, shader, mat);  // 0.5.20
                if (!head && !hidden && bodyFolder == "-") {
                    bodyFolder = FolderOf(diffuse);
                    bodyColour = colour;
                }
            }
            logger::info("{}", line);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        logger::info("Skin3D:   compare: head folder {} / body folder {} ({}) | head tint {} | body colour {} | {} paint shapes left out", headFolder,
            bodyFolder, headFolder == "-" || bodyFolder == "-" ? "one missing" : headFolder == bodyFolder ? "same" : "DIFFERENT", headTint,
            bodyColour, overlays);
    }

    void Dump3DLater(RE::ActorHandle a_actor, std::string a_moment, int a_ms)
    {
        if (!kOn) {
            return;
        }
        std::thread([a_actor, a_moment = std::move(a_moment), a_ms]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
            SKSE::GetTaskInterface()->AddTask([a_actor, a_moment]() {
                if (auto actor = a_actor.get()) {
                    Dump3D(actor.get(), a_moment);
                }
            });
        }).detach();
    }

    void LogPlayer(std::string_view a_moment, bool a_with3D)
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
        line += TintsPart(&tints, "tints");
        line += CopyPart(tints);
        if (auto base = player->GetActorBase()) {
            const auto& b = base->bodyTintColor;
            line += std::format(" | body QNAM {:02X}{:02X}{:02X}", b.red, b.green, b.blue);
        }
        auto ui = RE::UI::GetSingleton();
        if (a_with3D && player->Is3DLoaded() && !(ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME))) {  // 0.5.61: not mid-load
            line += std::format(" | face tint {}", TexName(FaceTint(FaceOf(player))));
        } else {
            line += " | face tint not read (3D not rebuilt yet)";
        }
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
        WatchCopyAfterLoad();  // 0.5.88 diagnostic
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
