// BakedTint - 0.5.19 (user 2026-12-05, video 05-31-47, Ahlam from Northbourne NPCs of Whiterun Hold: "random colour /
// makeup / paint" on the first colour edit; user chose "keep the baked colours").
// Why: a replacer's baked FaceGen tint (FaceTint\<plugin>\<id>.dds) was not made from its record's colour layers -
// Ahlam's record has War Paint 01 (blue, 59 %) and 02 (black, 100 %) that the file never shows. The game's colour
// render (ApplyMasksToRenderTarget 435110 -> image-space shader ISAlphaBlend, 16 masks per pass) draws ONLY from the
// layers: out = layer0 colour * w + 0.5 * (1 - w), then each next layer out = lerp(out, colour, w), w = mask.r * alpha
// (shader read 2026-12-05 from Skyrim - Shaders.bsa, re-notes). So it can never start from the file.
// What this does: at the session's open the colours file its face shows (FaceGen tint, or its own look .dds) and the
// colour masks are read and decoded (DirectXTex), the record layers are drawn on the CPU with the shader's formula and
// compared with the file. A clear difference (mean > kDiffOn) = mode on: every colour render of the session is the
// file + only the layers changed since the open (Skin Tone: the file re-tinted by new / old colour; other layers: the
// shader's lerp on top), uploaded into the session's own tint texture (D3D11 UpdateSubresource under the game's
// renderer lock) instead of the game's render. Done's export (skee reads the face texture back) saves that image.
// Limits: a layer the file shows but the record does not know can't be taken off.
// 0.5.26 (user video 2026-12-05 12-11-00: back on its own race / sex the paint came back): the mode no longer ends on a
// race / sex change. Its baseline (colours file + its layers by mask path, on its race / sex) waits while another race /
// sex is on and is used again on return (layers mapped by mask path); Done keeps it in the look file
// ('srmnpcBakedTint'), a later session starts from it (also when it opens on another race / sex).
// 0.5.12 (user 2026-12-07, Serana Re-Imagined): also on when 4+ 16 x 16 blocks differ clearly (local makeup) - the mean
// over the whole face (0.027) hid her eye makeup.
// 0.5.122 (1.7.104, user 2026-12-17): SaveTexture - Done's face tint read-back + DDS write when skee can't (RaceMenu 0.5.0's
// export saves nothing).

#include "BakedTint.h"

#include "Addr.h"
#include "Tint.h"

#include <d3d11.h>

#include <DirectXTex.h>

#include <execution>

namespace BakedTint
{
    namespace
    {
        constexpr float          kDiffOn = 0.03f;            // mean |record render - file| (0..1) that turns the mode on
        // 0.5.12 (user 2026-12-07, Serana Re-Imagined: mean 0.027 = 'matches', its pale skin + dark eye makeup lost on the
        // first colour edit): a look that differs only in small areas (eyes, lips) is found per 16 x 16 block too
        constexpr std::size_t    kBlock = 16;
        constexpr float          kBlockOn = 0.12f;           // a block's mean difference that counts as clearly different
        constexpr std::size_t    kBlocksOn = 4;              // that many such blocks turn the mode on
        constexpr std::uintptr_t kRendererLock = 0xE44550;    // game renderer lock / unlock (RealMenu.cpp 0.4.186)
        constexpr std::uintptr_t kRendererUnlock = 0xE44570;
        constexpr std::uint8_t   kLockBytes[] = { 0x48, 0x81, 0xC1, 0xF0, 0x27, 0x00, 0x00, 0x48, 0xFF, 0x25 };
        constexpr std::uint32_t  kSkinTone = 6;               // tint mask type Skin Tone

        // A tint mask entry of the game's list (RealMenu.cpp TintEntry).
        struct Entry
        {
            RE::TESTexture* texture;
            std::uint8_t    red;
            std::uint8_t    green;
            std::uint8_t    blue;
            std::uint8_t    pad;
            float           alpha;
            std::uint32_t   type;
        };

        // A layer as it was at the session's open.
        struct Layer
        {
            RE::TESTexture* texture = nullptr;
            float           r = 0.0f, g = 0.0f, b = 0.0f, alpha = 0.0f;
            std::uint32_t   type = 0;
        };

        bool                                           g_on = false;
        bool                                           g_logged = false;
        std::uint32_t                                  g_w = 0, g_h = 0;
        std::uint32_t                                  g_gameW = 0, g_gameH = 0;  // 0.5.38: the game's face tint size (Begin)
        constexpr std::uint32_t                        kMaxSize = 4096;           // 0.5.38: largest colours size drawn here (user: 4096; 8k = ~2 GB per edit)
        std::vector<float>                             g_base;   // the file, RGB per pixel (0..1)
        std::vector<Layer>                             g_orig;   // the list at the open
        std::unordered_map<std::string, std::vector<float>> g_masks;  // mask path -> red channel (0..1), g_w x g_h

        // 0.5.26: a layer of the baseline, by mask path (lower case).
        struct SavedLayer
        {
            std::string path;
            float       r = 0.0f, g = 0.0f, b = 0.0f, alpha = 0.0f;
        };

        // 0.5.26: the baked colours of its own race / sex: the colours file + its layers there.
        struct Baseline
        {
            std::string             file;
            std::string             race;  // race editor ID
            bool                    female = false;
            std::vector<SavedLayer> layers;
        };
        std::optional<Baseline> g_baseline;
        nlohmann::ordered_json  g_saved;  // the baseline as written to the look file (kept after End)
        std::string             g_who;    // the actor's name (log)
        RE::FormID              g_whoId = 0;  // 0.5.39: the actor of the baseline (BodyColor)
        float                   g_bodyOpen[3] = { -1.0f, -1.0f, -1.0f };  // 0.5.103: its body colour (record QNAM) at the open, 0..1

        // The list's entries (null entries skipped).
        std::vector<Entry*> Entries(void* a_list)
        {
            std::vector<Entry*> out;
            auto                list = static_cast<RE::BSTArray<Entry*>*>(a_list);
            if (!list) {
                return out;
            }
            for (auto e : *list) {
                out.push_back(e);
            }
            return out;
        }

        // A texture path for the game's file system ("Textures\..." added when missing).
        std::string TexturePath(std::string a_path)
        {
            std::string low = a_path;
            std::ranges::transform(low, low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (low.starts_with("data\\") || low.starts_with("data/")) {
                a_path = a_path.substr(5);
                low = low.substr(5);
            }
            return low.starts_with("textures\\") || low.starts_with("textures/") ? a_path : "Textures\\" + a_path;
        }

        // Reads a .dds through the game's file system (loose or BSA), decodes it to a_w x a_h float RGBA.
        bool Decode(const std::string& a_path, std::uint32_t a_w, std::uint32_t a_h, DirectX::ScratchImage& a_out)
        {
            GameFile inFile(a_path);
            auto& in = *inFile;
            if (!in.good() || !in.stream || in.stream->totalSize == 0) {
                return false;
            }
            std::vector<std::uint8_t> bytes(in.stream->totalSize);
            if (!in.read(bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
                return false;
            }
            DirectX::ScratchImage file;
            if (FAILED(DirectX::LoadFromDDSMemory(bytes.data(), bytes.size(), DirectX::DDS_FLAGS_NONE, nullptr, file))) {
                return false;
            }
            const DirectX::Image* src = file.GetImage(0, 0, 0);
            if (!src) {
                return false;
            }
            DirectX::ScratchImage flat;
            const HRESULT hr = DirectX::IsCompressed(src->format) ?
                                   DirectX::Decompress(*src, DXGI_FORMAT_R32G32B32A32_FLOAT, flat) :
                                   DirectX::Convert(*src, DXGI_FORMAT_R32G32B32A32_FLOAT, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, flat);
            if (FAILED(hr) || !flat.GetImage(0, 0, 0)) {
                return false;
            }
            src = flat.GetImage(0, 0, 0);
            if (src->width == a_w && src->height == a_h) {
                a_out = std::move(flat);
                return true;
            }
            return SUCCEEDED(DirectX::Resize(*src, a_w, a_h, DirectX::TEX_FILTER_LINEAR, a_out));
        }

        // 0.5.38 (user 2026-12-10, Mjoll's 1024 x 1024 colours file came back 512 x 512 after an edit + Done): the size the
        // colours of a_path are drawn at - its own size (DDS header), at least the game's face tint size, at most kMaxSize.
        // The game's size if the header can't be read.
        std::pair<std::uint32_t, std::uint32_t> DrawSize(const std::string& a_path)
        {
            std::uint32_t                w = g_gameW, h = g_gameH;
            GameFile inFile(a_path);
            auto& in = *inFile;
            std::uint8_t                 head[20]{};
            if (in.good() && in.read(head, sizeof(head)) && std::memcmp(head, "DDS ", 4) == 0) {
                std::uint32_t fh = 0, fw = 0;
                std::memcpy(&fh, head + 12, 4);
                std::memcpy(&fw, head + 16, 4);
                if (fw > 0 && fh > 0) {
                    w = (std::max)(g_gameW, (std::min)(fw, kMaxSize));
                    h = (std::max)(g_gameH, (std::min)(fh, kMaxSize));
                }
            }
            return { w, h };
        }

        // Pixel (x, y) of a decoded float RGBA image.
        const float* Pixel(const DirectX::Image& a_img, std::size_t a_x, std::size_t a_y)
        {
            return reinterpret_cast<const float*>(a_img.pixels + a_y * a_img.rowPitch) + a_x * 4;
        }

        // The red channel of a mask (decoded once per session), null if it can't be read.
        const std::vector<float>* Mask(RE::TESTexture* a_texture)
        {
            if (!a_texture || !a_texture->textureName.c_str() || !*a_texture->textureName.c_str()) {
                return nullptr;
            }
            const std::string path = TexturePath(a_texture->textureName.c_str());
            if (auto it = g_masks.find(path); it != g_masks.end()) {
                return it->second.empty() ? nullptr : &it->second;
            }
            auto&                 red = g_masks[path];
            DirectX::ScratchImage img;
            if (!Decode(path, g_w, g_h, img)) {
                logger::info("BakedTint: mask {} not readable - left out", path);
                return nullptr;
            }
            const auto* im = img.GetImage(0, 0, 0);
            red.resize(static_cast<std::size_t>(g_w) * g_h);
            for (std::size_t y = 0; y < g_h; ++y) {
                for (std::size_t x = 0; x < g_w; ++x) {
                    red[y * g_w + x] = Pixel(*im, x, y)[0];
                }
            }
            return &red;
        }

        // The game's render of the list (ISAlphaBlend): first 16 visible layers, mid grey under the first.
        std::vector<float> RenderRecord(const std::vector<Entry*>& a_entries)
        {
            std::vector<float> out(static_cast<std::size_t>(g_w) * g_h * 3, 0.5f);
            int                drawn = 0;
            for (auto e : a_entries) {
                if (!e || e->alpha <= 0.0f || drawn >= 16) {
                    continue;
                }
                const auto* m = Mask(e->texture);
                if (!m) {
                    continue;
                }
                ++drawn;
                const float c[3] = { e->red / 255.0f, e->green / 255.0f, e->blue / 255.0f };
                for (std::size_t i = 0; i < m->size(); ++i) {
                    const float w = (*m)[i] * e->alpha;
                    for (int k = 0; k < 3; ++k) {
                        auto& v = out[i * 3 + k];
                        v = v * (1.0f - w) + c[k] * w;  // the first layer: 0.5 * (1 - w) + c * w, the same lerp from 0.5
                    }
                }
            }
            return out;
        }

        // True when entry a_e differs from its layer at the open. 0.5.27 (user video 2026-12-05 12-22-29: more paint after a
        // Done; log '6 layer(s) changed' with no edit): a look file keeps alpha in 1 / 255 steps (WarPaint_03 0.38 -> 0x60 =
        // 0.376), so the record's war paints counted as changed and were drawn - up to 2 / 255 is the same now.
        bool Changed(const Entry* a_e, const Layer& a_o)
        {
            constexpr float kSame = 2.5f / 255.0f;
            return a_e->texture != a_o.texture || std::fabs(a_e->alpha - a_o.alpha) > kSame || std::fabs(a_e->red / 255.0f - a_o.r) > kSame ||
                   std::fabs(a_e->green / 255.0f - a_o.g) > kSame || std::fabs(a_e->blue / 255.0f - a_o.b) > kSame;
        }

        // The game's renderer lock (its bytes checked) around a_fn.
        void Locked(const std::function<void()>& a_fn)
        {
            auto       renderer = RE::BSGraphics::Renderer::GetSingleton();
            const auto lockAt = Addr::Game(kRendererLock);
            const auto unlockAt = Addr::Game(kRendererUnlock);
            // 0.5.109: on 1.5.97 the twin's bytes (add rcx, 0x2790 there)
            std::uint8_t lockBytes[sizeof(kLockBytes)]{};
            const auto   hex = Addr::Expect(kRendererLock, "4881C1F027000048FF25");
            for (std::size_t i = 0; i < sizeof(lockBytes) && 2 * i + 1 < hex.size(); ++i) {
                lockBytes[i] = static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(2 * i, 2)), nullptr, 16));
            }
            const bool canLock = renderer && Addr::Supported() && std::memcmp(reinterpret_cast<const void*>(lockAt), lockBytes, sizeof(lockBytes)) == 0 &&
                                 std::memcmp(reinterpret_cast<const void*>(unlockAt), lockBytes, sizeof(lockBytes)) == 0;
            if (!canLock) {
                a_fn();
                return;
            }
            REL::Relocation<void (*)(void*)> lock{ lockAt };
            REL::Relocation<void (*)(void*)> unlock{ unlockAt };
            lock(renderer);
            a_fn();
            unlock(renderer);
        }

        // Uploads an RGB float image (g_w x g_h) into a_target's D3D11 texture (mip 0). False if it can't.
        // 0.5.57 (user video 2026-12-10 12-07-29: Makeup tab lag on a 4096 x 4096 colours file, ~250 ms per colour step): a_fn(begin,
        // end) over [0, a_count) in 64 parts on all cores (the parts never overlap).
        template <class F>
        void InParts(std::size_t a_count, F&& a_fn)
        {
            constexpr std::size_t kParts = 64;
            std::array<std::size_t, kParts> parts{};
            for (std::size_t k = 0; k < kParts; ++k) {
                parts[k] = k;
            }
            const std::size_t step = (a_count + kParts - 1) / kParts;
            std::for_each(std::execution::par, parts.begin(), parts.end(), [&](std::size_t k) {
                const std::size_t begin = k * step;
                const std::size_t end = std::min(a_count, begin + step);
                if (begin < end) {
                    a_fn(begin, end);
                }
            });
        }

        // 0.5.58: a_target's D3D11 texture when it is an 8-bit RGBA / BGRA (not sRGB) one of the draw size, else null (a_bgr: BGRA).
        ID3D11Texture2D* ByteTarget(RE::NiSourceTexture* a_target, bool& a_bgr)
        {
            auto rd = a_target ? reinterpret_cast<RE::NiTexture::RendererData*>(a_target->rendererTexture) : nullptr;
            auto tex = rd ? rd->texture : nullptr;
            if (!tex) {
                return nullptr;
            }
            D3D11_TEXTURE2D_DESC desc{};
            tex->GetDesc(&desc);
            if (desc.Usage == D3D11_USAGE_IMMUTABLE || desc.Width != g_w || desc.Height != g_h ||
                (desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM && desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM)) {
                return nullptr;
            }
            a_bgr = desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
            return tex;
        }

        // 0.5.58: a_bytes (g_w x g_h x 4) into a_tex (mip 0), the game's renderer locked. False if it can't.
        bool UploadBytes(ID3D11Texture2D* a_tex, const std::vector<std::uint8_t>& a_bytes)
        {
            ID3D11Device*        device = nullptr;
            ID3D11DeviceContext* context = nullptr;
            a_tex->GetDevice(&device);
            if (device) {
                device->GetImmediateContext(&context);
            }
            if (!context) {
                if (device) {
                    device->Release();
                }
                return false;
            }
            Locked([&]() { context->UpdateSubresource(a_tex, 0, nullptr, a_bytes.data(), g_w * 4, 0); });
            context->Release();
            device->Release();
            return true;
        }

        bool Upload(const std::vector<float>& a_rgb, RE::NiSourceTexture* a_target)
        {
            // +0x48 render data: its D3D11 texture first (NiTexture::RendererData; RealMenu kTexRenderData)
            auto rd = a_target ? reinterpret_cast<RE::NiTexture::RendererData*>(a_target->rendererTexture) : nullptr;
            auto tex = rd ? rd->texture : nullptr;
            if (!tex) {
                logger::warn("BakedTint: the session's tint texture has no D3D11 texture - the game's render is used");
                return false;
            }
            D3D11_TEXTURE2D_DESC desc{};
            tex->GetDesc(&desc);
            if (desc.Usage == D3D11_USAGE_IMMUTABLE || desc.Width != g_w || desc.Height != g_h) {
                logger::warn("BakedTint: tint texture {} x {} usage {} - not writable here (want {} x {}); the game's render is used", desc.Width,
                    desc.Height, static_cast<int>(desc.Usage), g_w, g_h);
                return false;
            }
            // 0.5.57: the usual 8-bit (not sRGB) formats are written straight, in parallel - no float image + Convert
            // (0.5.58: Render's one-pass draw writes these bytes itself and calls UploadBytes; this stays for other formats' callers)
            if (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM || desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM) {
                const bool                bgr = desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
                static std::vector<std::uint8_t> bytes;
                bytes.resize(static_cast<std::size_t>(g_w) * g_h * 4);
                InParts(g_h, [&](std::size_t a_from, std::size_t a_to) {
                    for (std::size_t y = a_from; y < a_to; ++y) {
                        for (std::size_t x = 0; x < g_w; ++x) {
                            const auto i = (y * g_w + x) * 3;
                            auto*      px = bytes.data() + (y * g_w + x) * 4;
                            const auto r = static_cast<std::uint8_t>(std::clamp(a_rgb[i + 0], 0.0f, 1.0f) * 255.0f + 0.5f);
                            const auto g = static_cast<std::uint8_t>(std::clamp(a_rgb[i + 1], 0.0f, 1.0f) * 255.0f + 0.5f);
                            const auto b = static_cast<std::uint8_t>(std::clamp(a_rgb[i + 2], 0.0f, 1.0f) * 255.0f + 0.5f);
                            px[0] = bgr ? b : r;
                            px[1] = g;
                            px[2] = bgr ? r : b;
                            px[3] = 255;
                        }
                    }
                });
                ID3D11Device*        device8 = nullptr;
                ID3D11DeviceContext* context8 = nullptr;
                tex->GetDevice(&device8);
                if (device8) {
                    device8->GetImmediateContext(&context8);
                }
                if (!context8) {
                    if (device8) {
                        device8->Release();
                    }
                    return false;
                }
                Locked([&]() { context8->UpdateSubresource(tex, 0, nullptr, bytes.data(), g_w * 4, 0); });
                context8->Release();
                device8->Release();
                return true;
            }
            DirectX::ScratchImage img;
            if (FAILED(img.Initialize2D(DXGI_FORMAT_R32G32B32A32_FLOAT, g_w, g_h, 1, 1))) {
                return false;
            }
            const auto* im = img.GetImage(0, 0, 0);
            for (std::size_t y = 0; y < g_h; ++y) {
                auto row = reinterpret_cast<float*>(im->pixels + y * im->rowPitch);
                for (std::size_t x = 0; x < g_w; ++x) {
                    const auto i = (y * g_w + x) * 3;
                    row[x * 4 + 0] = std::clamp(a_rgb[i + 0], 0.0f, 1.0f);
                    row[x * 4 + 1] = std::clamp(a_rgb[i + 1], 0.0f, 1.0f);
                    row[x * 4 + 2] = std::clamp(a_rgb[i + 2], 0.0f, 1.0f);
                    row[x * 4 + 3] = 1.0f;
                }
            }
            DirectX::ScratchImage conv;
            if (FAILED(DirectX::Convert(*im, desc.Format, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, conv)) || !conv.GetImage(0, 0, 0)) {
                logger::warn("BakedTint: tint texture format {} not supported - the game's render is used", static_cast<int>(desc.Format));
                return false;
            }
            const auto*          out = conv.GetImage(0, 0, 0);
            ID3D11Device*        device = nullptr;
            ID3D11DeviceContext* context = nullptr;
            tex->GetDevice(&device);
            if (device) {
                device->GetImmediateContext(&context);
            }
            if (!context) {
                if (device) {
                    device->Release();
                }
                return false;
            }
            Locked([&]() { context->UpdateSubresource(tex, 0, nullptr, out->pixels, static_cast<UINT>(out->rowPitch), 0); });
            context->Release();
            device->Release();
            return true;
        }
        // 0.5.26: a mask path in lower case ("" if none).
        std::string LowPath(RE::TESTexture* a_texture)
        {
            const char* name = a_texture ? a_texture->textureName.c_str() : nullptr;
            std::string low = name ? name : "";
            std::ranges::transform(low, low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return low;
        }

        // 0.5.26: g_baseline as JSON for the look file.
        nlohmann::ordered_json ToJson(const Baseline& a_b)
        {
            auto layers = nlohmann::ordered_json::array();
            for (const auto& l : a_b.layers) {
                layers.push_back({ l.path, l.r, l.g, l.b, l.alpha });
            }
            return { { "file", a_b.file }, { "race", a_b.race }, { "female", a_b.female }, { "layers", std::move(layers) } };
        }

        // 0.5.26: a look file's 'srmnpcBakedTint' read back (nullopt if unusable).
        std::optional<Baseline> FromJson(const nlohmann::ordered_json& a_j)
        {
            if (!a_j.is_object() || !a_j.contains("layers") || !a_j["layers"].is_array()) {
                return std::nullopt;
            }
            Baseline b;
            b.file = a_j.value("file", std::string());
            b.race = a_j.value("race", std::string());
            b.female = a_j.value("female", false);
            for (const auto& l : a_j["layers"]) {
                if (l.is_array() && l.size() >= 5 && l[0].is_string()) {
                    b.layers.push_back({ l[0].get<std::string>(), l[1].get<float>(), l[2].get<float>(), l[3].get<float>(), l[4].get<float>() });
                }
            }
            if (b.file.empty() || b.race.empty() || b.layers.empty()) {
                return std::nullopt;
            }
            return b;
        }

        // 0.5.26: the baseline from the list now (its race / sex).
        Baseline MakeBaseline(const std::string& a_file, const std::vector<Entry*>& a_entries, RE::TESRace* a_race, bool a_female)
        {
            Baseline b;
            b.file = a_file;
            b.race = a_race && a_race->GetFormEditorID() ? a_race->GetFormEditorID() : "";
            b.female = a_female;
            for (auto e : a_entries) {
                if (e) {
                    b.layers.push_back({ LowPath(e->texture), e->red / 255.0f, e->green / 255.0f, e->blue / 255.0f, e->alpha });
                }
            }
            return b;
        }

        // 0.5.26: on the baseline's race / sex.
        bool OnBaseline(RE::TESRace* a_race, bool a_female)
        {
            return g_baseline && a_race && a_race->GetFormEditorID() && g_baseline->race == a_race->GetFormEditorID() &&
                   g_baseline->female == a_female;
        }

        // 0.5.26: the baseline's file into g_base (once) and its layers onto the list's entries (by mask path, in order;
        // a layer it does not have = not shown there). False if the file can't be read.
        bool UseBaseline(const std::vector<Entry*>& a_entries)
        {
            if (g_base.empty()) {
                DirectX::ScratchImage img;
                if (!Decode(TexturePath(g_baseline->file), g_w, g_h, img)) {
                    logger::info("BakedTint: {} - its baked colours file {} not readable - the game's render is used", g_who, g_baseline->file);
                    return false;
                }
                const auto* im = img.GetImage(0, 0, 0);
                g_base.resize(static_cast<std::size_t>(g_w) * g_h * 3);
                for (std::size_t y = 0; y < g_h; ++y) {
                    for (std::size_t x = 0; x < g_w; ++x) {
                        const float* p = Pixel(*im, x, y);
                        const auto   i = (y * g_w + x) * 3;
                        g_base[i + 0] = p[0];
                        g_base[i + 1] = p[1];
                        g_base[i + 2] = p[2];
                    }
                }
            }
            std::vector<bool> used(g_baseline->layers.size(), false);
            g_orig.clear();
            for (auto e : a_entries) {
                Layer l;
                if (e) {
                    l = { e->texture, 0.0f, 0.0f, 0.0f, 0.0f, e->type };
                    const auto path = LowPath(e->texture);
                    for (std::size_t i = 0; i < g_baseline->layers.size(); ++i) {
                        const auto& s = g_baseline->layers[i];
                        if (!used[i] && s.path == path) {
                            used[i] = true;
                            l.r = s.r;
                            l.g = s.g;
                            l.b = s.b;
                            l.alpha = s.alpha;
                            break;
                        }
                    }
                }
                g_orig.push_back(l);
            }
            return true;
        }
    }

    void Begin(RE::Actor* a_actor, void* a_list, std::uint32_t a_w, std::uint32_t a_h, const nlohmann::ordered_json& a_saved)
    {
        End();
        g_saved = nullptr;
        g_baseline.reset();
        if (!a_actor || !a_list || a_w == 0 || a_h == 0) {
            return;
        }
        g_who = a_actor->GetDisplayFullName();
        g_whoId = a_actor->GetFormID();
        if (auto npc = a_actor->GetActorBase()) {  // 0.5.103: before the session's ApplyBodyTint changes it
            g_bodyOpen[0] = npc->bodyTintColor.red / 255.0f;
            g_bodyOpen[1] = npc->bodyTintColor.green / 255.0f;
            g_bodyOpen[2] = npc->bodyTintColor.blue / 255.0f;
        } else {
            g_bodyOpen[0] = -1.0f;
        }
        g_w = a_w;
        g_h = a_h;
        g_gameW = a_w;
        g_gameH = a_h;
        auto       race = a_actor->GetRace();
        auto       base = a_actor->GetActorBase();
        const bool female = base && base->IsFemale();
        const auto entries = Entries(a_list);
        // 0.5.26: an earlier session's baseline (its look file) - used as it is, the file of the face now not compared
        if (auto saved = FromJson(a_saved)) {
            g_baseline = std::move(saved);
            g_saved = a_saved;
            std::tie(g_w, g_h) = DrawSize(TexturePath(g_baseline->file));  // 0.5.38: drawn at the file's own size
            if (!OnBaseline(race, female)) {
                logger::info("BakedTint: {} - its baked colours ({}, {} {}) wait: it is on another race / sex now", g_who, g_baseline->file,
                    g_baseline->race, g_baseline->female ? "female" : "male");
                return;
            }
            if (!UseBaseline(entries)) {
                End();
                g_baseline.reset();
                g_saved = nullptr;
                return;
            }
            g_on = true;
            logger::info("BakedTint: {} - its baked colours from an earlier Done ({}): colour edits are drawn on top of that file", g_who,
                g_baseline->file);
            return;
        }
        const std::string file = Tint::LoadedTintPath(a_actor);
        std::string       low = file;
        std::ranges::transform(low, low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!low.ends_with(".dds")) {
            logger::info("BakedTint: {} - its face shows no colours file ('{}') - the game's render is used", g_who, file);
            return;
        }
        const auto            start = std::chrono::steady_clock::now();
        DirectX::ScratchImage img;
        if (!Decode(TexturePath(file), g_w, g_h, img)) {
            logger::info("BakedTint: {} - {} not readable - the game's render is used", g_who, file);
            End();
            return;
        }
        const auto* im = img.GetImage(0, 0, 0);
        g_base.resize(static_cast<std::size_t>(g_w) * g_h * 3);
        for (std::size_t y = 0; y < g_h; ++y) {
            for (std::size_t x = 0; x < g_w; ++x) {
                const float* p = Pixel(*im, x, y);
                const auto   i = (y * g_w + x) * 3;
                g_base[i + 0] = p[0];
                g_base[i + 1] = p[1];
                g_base[i + 2] = p[2];
            }
        }
        for (auto e : entries) {
            Layer l;
            if (e) {
                l = { e->texture, e->red / 255.0f, e->green / 255.0f, e->blue / 255.0f, e->alpha, e->type };
            }
            g_orig.push_back(l);
        }
        const auto rec = RenderRecord(entries);
        double     sum = 0.0;
        for (std::size_t i = 0; i < rec.size(); ++i) {
            sum += std::fabs(rec[i] - g_base[i]);
        }
        const double diff = rec.empty() ? 0.0 : sum / static_cast<double>(rec.size());
        // 0.5.12: blocks whose mean difference is clearly visible (local makeup the record layers don't make)
        std::size_t blocks = 0;
        float       worst = 0.0f;
        if (rec.size() == g_base.size()) {
            for (std::size_t by = 0; by + kBlock <= g_h; by += kBlock) {
                for (std::size_t bx = 0; bx + kBlock <= g_w; bx += kBlock) {
                    double bsum = 0.0;
                    for (std::size_t y = by; y < by + kBlock; ++y) {
                        for (std::size_t x = bx; x < bx + kBlock; ++x) {
                            const auto i = (y * g_w + x) * 3;
                            bsum += std::fabs(rec[i] - g_base[i]) + std::fabs(rec[i + 1] - g_base[i + 1]) + std::fabs(rec[i + 2] - g_base[i + 2]);
                        }
                    }
                    const auto bmean = static_cast<float>(bsum / static_cast<double>(kBlock * kBlock * 3));
                    worst = (std::max)(worst, bmean);
                    if (bmean > kBlockOn) {
                        ++blocks;
                    }
                }
            }
        }
        g_on = diff > kDiffOn || blocks >= kBlocksOn;
        const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        logger::info("BakedTint: {} - its colours file {} vs its {} colour layers drawn the game's way: mean difference {:.3f}, {} block(s) "
                     "clearly different (worst {:.3f}) -> {} ({} masks, {} x {}, {:.0f} ms)",
            g_who, file, entries.size(), diff, blocks, worst,
            g_on ? "the file does NOT match its layers: colour edits are drawn on top of the file" : "matches: the game's render is used", g_masks.size(), g_w,
            g_h, ms);
        if (!g_on) {
            End();
            return;
        }
        g_baseline = MakeBaseline(file, entries, race, female);  // 0.5.26: kept for a race / sex round trip and Done
        g_saved = ToJson(*g_baseline);
        // 0.5.38: compared at the game's size; edits are drawn at the file's own size (Mjoll 1024 x 1024)
        if (const auto size = DrawSize(TexturePath(file)); size.first != g_w || size.second != g_h) {
            std::tie(g_w, g_h) = size;
            g_base.clear();
            g_masks.clear();
            if (!UseBaseline(entries)) {
                g_baseline.reset();
                g_saved = nullptr;
                End();
                return;
            }
            logger::info("BakedTint: {} - colour edits drawn at its colours file's own size {} x {}", g_who, g_w, g_h);
        }
    }

    bool DrawSizeFor(RE::TESRace* a_race, bool a_female, std::uint32_t& a_w, std::uint32_t& a_h)
    {
        if (!OnBaseline(a_race, a_female) || g_w == 0 || g_h == 0) {
            return false;
        }
        a_w = g_w;
        a_h = g_h;
        return true;
    }

    bool Active() { return g_on; }

    bool Render(void* a_list, RE::NiSourceTexture* a_target, RE::TESRace* a_race, bool a_female)
    {
        if (!g_baseline) {
            return false;
        }
        const auto entries = Entries(a_list);
        // 0.5.26: another race / sex - the mode waits (the game's render); back on its own - on again, layers mapped anew
        if (!OnBaseline(a_race, a_female)) {
            if (g_on) {
                g_on = false;
                logger::info("BakedTint: {} - another race / sex: the game's render until it is back on {} {}", g_who, g_baseline->race,
                    g_baseline->female ? "female" : "male");
            }
            return false;
        }
        if (!g_on || entries.size() != g_orig.size()) {
            if (!UseBaseline(entries)) {
                g_baseline.reset();
                End();
                return false;
            }
            if (!g_on) {
                logger::info("BakedTint: {} - back on {} {}: colour edits drawn on top of its baked colours again", g_who, g_baseline->race,
                    g_baseline->female ? "female" : "male");
            }
            g_on = true;
        }
        // 0.5.58 (user video 2026-12-10 12-22-22: still a small hitch per colour step, 38 ms at 4096): the changed layers are
        // collected first, then ONE pass on all cores takes each pixel of the file, puts every changed layer on it and writes the
        // final bytes (was: copy the file, one full pass per layer, then a conversion pass - each 200 MB at 4096)
        struct Op
        {
            const std::vector<float>* mask;
            bool                      skin;   // Skin Tone: the file re-tinted by new / old colour (its other layers kept)
            float                     c[3];   // new colour
            float                     oc[3];  // Skin Tone: old colour
            float                     a;      // alpha
        };
        std::vector<Op> ops;
        int             changed = 0;
        std::string     names;  // 0.5.27: which layers count as changed (first log)
        for (std::size_t n = 0; n < entries.size(); ++n) {
            auto e = entries[n];
            if (!e || !Changed(e, g_orig[n])) {
                continue;
            }
            ++changed;
            if (!g_logged) {
                const auto path = LowPath(e->texture);
                names += std::format(" {} {:02X}{:02X}{:02X}@{:.2f} (was {:.2f})", path.substr(path.find_last_of("\\/") + 1), e->red, e->green, e->blue,
                    e->alpha, g_orig[n].alpha);
            }
            const auto* m = Mask(e->texture);
            if (!m || m->size() * 3 != g_base.size()) {
                continue;
            }
            const auto& o = g_orig[n];
            Op op{ m, e->type == kSkinTone && e->texture == o.texture && o.alpha > 0.0f, { e->red / 255.0f, e->green / 255.0f, e->blue / 255.0f },
                { o.r, o.g, o.b }, e->alpha };
            if (op.skin) {
                op.a = std::max(e->alpha, o.alpha);
            }
            ops.push_back(op);
        }
        // one pixel: the file's colour with every changed layer on it
        auto pixel = [&](std::size_t a_i, float (&a_v)[3]) {
            a_v[0] = g_base[a_i * 3 + 0];
            a_v[1] = g_base[a_i * 3 + 1];
            a_v[2] = g_base[a_i * 3 + 2];
            for (const auto& op : ops) {
                const float w = (*op.mask)[a_i] * op.a;
                if (w <= 0.0f) {
                    continue;
                }
                for (int k = 0; k < 3; ++k) {
                    auto& v = a_v[k];
                    const float to = op.skin ? (op.oc[k] > 0.02f ? v * (op.c[k] / op.oc[k]) : v + (op.c[k] - op.oc[k])) : op.c[k];
                    v = v * (1.0f - w) + to * w;
                }
            }
        };
        const std::size_t pixels = g_base.size() / 3;
        bool              bgr = false;
        bool              uploaded = false;
        if (auto tex = ByteTarget(a_target, bgr)) {
            static std::vector<std::uint8_t> bytes;  // kept between renders
            bytes.resize(pixels * 4);
            InParts(pixels, [&](std::size_t a_from, std::size_t a_to) {
                float v[3];
                for (std::size_t i = a_from; i < a_to; ++i) {
                    pixel(i, v);
                    auto*      px = bytes.data() + i * 4;
                    const auto r = static_cast<std::uint8_t>(std::clamp(v[0], 0.0f, 1.0f) * 255.0f + 0.5f);
                    const auto g = static_cast<std::uint8_t>(std::clamp(v[1], 0.0f, 1.0f) * 255.0f + 0.5f);
                    const auto b = static_cast<std::uint8_t>(std::clamp(v[2], 0.0f, 1.0f) * 255.0f + 0.5f);
                    px[0] = bgr ? b : r;
                    px[1] = g;
                    px[2] = bgr ? r : b;
                    px[3] = 255;
                }
            });
            uploaded = UploadBytes(tex, bytes);
        } else {
            static std::vector<float> img;  // other formats: the float image + Upload's conversion, as before
            img.resize(g_base.size());
            InParts(pixels, [&](std::size_t a_from, std::size_t a_to) {
                float v[3];
                for (std::size_t i = a_from; i < a_to; ++i) {
                    pixel(i, v);
                    img[i * 3 + 0] = v[0];
                    img[i * 3 + 1] = v[1];
                    img[i * 3 + 2] = v[2];
                }
            });
            uploaded = Upload(img, a_target);
        }
        if (!uploaded) {
            g_baseline.reset();
            End();
            return false;
        }
        if (!std::exchange(g_logged, true)) {
            logger::info("BakedTint: colour edit drawn on top of its colours file ({} layer(s) changed{}) - logged once", changed,
                names.empty() ? "" : ":" + names);
        }
        return true;
    }

    bool BodyColor(RE::Actor* a_actor, void* a_list, RE::TESRace* a_race, bool a_female, std::uint8_t (&a_rgb)[3])
    {
        if (!a_actor || a_actor->GetFormID() != g_whoId || !g_baseline || !OnBaseline(a_race, a_female)) {
            return false;
        }
        const auto entries = Entries(a_list);
        if (g_base.empty() && !UseBaseline(entries)) {
            return false;
        }
        // its skin in the file: the neck strip at the bottom middle of the face tint (rows 88-97 %, columns 35-65 %), median
        std::array<std::vector<float>, 3> ch;
        for (std::size_t y = g_h * 88 / 100; y < g_h * 97 / 100; ++y) {
            for (std::size_t x = g_w * 35 / 100; x < g_w * 65 / 100; ++x) {
                const auto i = (y * g_w + x) * 3;
                for (int k = 0; k < 3; ++k) {
                    ch[k].push_back(g_base[i + k]);
                }
            }
        }
        if (ch[0].empty()) {
            return false;
        }
        float neck[3]{};
        for (int k = 0; k < 3; ++k) {
            auto mid = ch[k].begin() + static_cast<std::ptrdiff_t>(ch[k].size() / 2);
            std::nth_element(ch[k].begin(), mid, ch[k].end());
            neck[k] = *mid;
        }
        // its Skin Tone at the open vs now (the same new / old ratio the face gets)
        float was[3] = { -1.0f, -1.0f, -1.0f }, now[3] = { -1.0f, -1.0f, -1.0f };
        for (std::size_t n = 0; n < entries.size() && n < g_orig.size(); ++n) {
            if (entries[n] && entries[n]->type == kSkinTone && g_orig[n].alpha > 0.0f) {
                was[0] = g_orig[n].r, was[1] = g_orig[n].g, was[2] = g_orig[n].b;
                now[0] = entries[n]->red / 255.0f, now[1] = entries[n]->green / 255.0f, now[2] = entries[n]->blue / 255.0f;
                break;
            }
        }
        // the strip is far from its Skin Tone: not skin (another UV layout, paint) - the Skin Tone stays the body colour
        float off = 0.0f;
        for (int k = 0; k < 3 && was[0] >= 0.0f; ++k) {
            off = (std::max)(off, std::fabs(neck[k] - was[k]));
        }
        // 0.5.103 (user video 2026-12-16 01-04-42, Kitana / JGG_Kitana.esp: body light before RaceMenu, dark after just opening
        // it): its plugin's body colour (QNAM A8866D) IS its baked neck (0.66 0.53 0.43) while its Skin Tone layer is a dark
        // 473327 the author never used - the strip is its skin after all: the body keeps the record's colour (times the
        // Skin Tone change, as the face)
        float offBody = 1.0f;
        if (g_bodyOpen[0] >= 0.0f) {
            offBody = 0.0f;
            for (int k = 0; k < 3; ++k) {
                offBody = (std::max)(offBody, std::fabs(neck[k] - g_bodyOpen[k]));
            }
        }
        if (was[0] >= 0.0f && off > 0.35f && offBody <= 0.10f) {
            static RE::FormID logged = 0;
            if (std::exchange(logged, g_whoId) != g_whoId) {
                logger::info("BakedTint: {} - its colours file's neck {:.2f} {:.2f} {:.2f} is far from its Skin Tone ({:.2f} {:.2f} {:.2f}) but is "
                             "its record's body colour ({:.2f} {:.2f} {:.2f}) - the body keeps it",
                    g_who, neck[0], neck[1], neck[2], was[0], was[1], was[2], g_bodyOpen[0], g_bodyOpen[1], g_bodyOpen[2]);
            }
        } else if (was[0] < 0.0f || off > 0.35f) {
            logger::info("BakedTint: {} - its colours file's neck {:.2f} {:.2f} {:.2f} is not its skin (Skin Tone {:.2f} {:.2f} {:.2f}) - body colour from the Skin Tone",
                g_who, neck[0], neck[1], neck[2], was[0], was[1], was[2]);
            return false;
        }
        for (int k = 0; k < 3; ++k) {
            const float v = was[k] > 0.02f ? neck[k] * (now[k] / was[k]) : neck[k] + (now[k] - was[k]);
            a_rgb[k] = static_cast<std::uint8_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f));
        }
        return true;
    }

    nlohmann::ordered_json Saved() { return g_saved; }

    void End()
    {
        g_on = false;
        g_logged = false;
        g_base.clear();
        g_orig.clear();
        g_masks.clear();
    }

    // 0.5.122: read back like skee 0.4.20's export (DirectXTex CaptureTexture on the game's device, renderer locked), written
    // through a file stream (MO2's virtual Data folder sees it like the other files this plugin writes).
    bool SaveTexture(RE::NiSourceTexture* a_texture, const std::filesystem::path& a_path, std::string& a_error)
    {
        auto rd = a_texture ? reinterpret_cast<RE::NiTexture::RendererData*>(a_texture->rendererTexture) : nullptr;
        auto tex = rd ? rd->texture : nullptr;
        if (!tex) {
            a_error = "its face tint has no D3D11 texture";
            return false;
        }
        ID3D11Device*        device = nullptr;
        ID3D11DeviceContext* context = nullptr;
        tex->GetDevice(&device);
        if (device) {
            device->GetImmediateContext(&context);
        }
        if (!context) {
            if (device) {
                device->Release();
            }
            a_error = "no D3D11 device context";
            return false;
        }
        DirectX::ScratchImage image;
        HRESULT               hr = E_FAIL;
        Locked([&]() { hr = DirectX::CaptureTexture(device, context, tex, image); });
        context->Release();
        device->Release();
        if (FAILED(hr)) {
            a_error = std::format("reading it back failed ({:08X})", static_cast<std::uint32_t>(hr));
            return false;
        }
        DirectX::Blob blob;
        hr = DirectX::SaveToDDSMemory(image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::DDS_FLAGS_NONE, blob);
        if (FAILED(hr) || !blob.GetBufferPointer()) {
            a_error = std::format("DDS not made ({:08X})", static_cast<std::uint32_t>(hr));
            return false;
        }
        std::error_code ec;
        std::filesystem::create_directories(a_path.parent_path(), ec);
        std::ofstream out(a_path, std::ios::binary | std::ios::trunc);
        out.write(static_cast<const char*>(blob.GetBufferPointer()), static_cast<std::streamsize>(blob.GetBufferSize()));
        out.close();
        if (!out) {
            a_error = "file not written";
            return false;
        }
        return true;
    }
}
