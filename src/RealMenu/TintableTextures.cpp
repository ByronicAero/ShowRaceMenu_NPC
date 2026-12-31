// TintableTextures - brightened copies of textures that are too dark to take a hair tint (UBE's lashes are pure black), for the beard,
// lashes and eyebrows with a colour of their own (PartColours). Read and made in the background, in memory only.

#include "Internal.h"

#include "PartColours.h"

#include "TintableImage.h"

#include <d3d11.h>
#include <DirectXTex.h>

namespace RealMenu
{
    namespace
    {
        constexpr std::size_t kLargest = 1024;  // a copy's width / height
        constexpr std::size_t kKept = 8;        // copies nothing shows any more are let go above this

        // The copy of one texture file. Main thread, but for `pixels` until the read is through.
        struct Copy
        {
            std::atomic<bool>                      read{ false };
            std::unique_ptr<DirectX::ScratchImage> pixels;   // with its smaller sizes; none: not needed or not readable
            RE::NiPointer<RE::NiSourceTexture>     texture;  // made from it
        };
        std::map<std::string, std::shared_ptr<Copy>> g_copies;  // by the texture's name

        // The file a_path as a brightened image with its smaller sizes. None: bright enough, or not readable. Any thread.
        std::unique_ptr<DirectX::ScratchImage> Read(const std::string& a_path)
        {
            using namespace DirectX;
            const auto low = Lower(a_path);
            GameFile   file(low.starts_with("textures\\") ? a_path : "Textures\\" + a_path);
            auto&      in = *file;
            if (!in.good() || !in.stream || in.stream->totalSize == 0) {
                return nullptr;
            }
            std::vector<std::uint8_t> bytes(in.stream->totalSize);
            ScratchImage              dds;
            if (!in.read(bytes.data(), static_cast<std::uint32_t>(bytes.size())) ||
                FAILED(LoadFromDDSMemory(bytes.data(), bytes.size(), DDS_FLAGS_NONE, nullptr, dds)) || !dds.GetImage(0, 0, 0)) {
                return nullptr;
            }
            auto source = dds.GetImage(0, 0, 0);
            for (std::size_t m = 1; (source->width > kLargest || source->height > kLargest) && m < dds.GetMetadata().mipLevels; ++m) {
                source = dds.GetImage(m, 0, 0);
            }
            constexpr auto kFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
            ScratchImage   flat;
            if (IsCompressed(source->format)) {
                if (FAILED(Decompress(*source, kFormat, flat))) {
                    return nullptr;
                }
            } else if (source->format == kFormat) {
                if (FAILED(flat.InitializeFromImage(*source))) {
                    return nullptr;
                }
            } else if (FAILED(Convert(*source, kFormat, TEX_FILTER_DEFAULT, TEX_THRESHOLD_DEFAULT, flat))) {
                return nullptr;
            }
            const std::span<std::uint8_t> pixels(flat.GetPixels(), flat.GetPixelsSize());
            if (!TintableImage::TooDark(TintableImage::Brightness(pixels))) {
                return nullptr;
            }
            TintableImage::Brighten(pixels);
            const auto size = [](std::size_t a_v) { return std::clamp<std::size_t>(a_v, 1, kLargest); };
            const auto image = flat.GetImage(0, 0, 0);
            if (size(image->width) != image->width || size(image->height) != image->height) {
                ScratchImage smaller;
                if (FAILED(Resize(*image, size(image->width), size(image->height), TEX_FILTER_LINEAR | TEX_FILTER_SEPARATE_ALPHA | TEX_FILTER_FORCE_NON_WIC, smaller))) {
                    return nullptr;
                }
                flat = std::move(smaller);
            }
            auto out = std::make_unique<ScratchImage>();
            if (FAILED(GenerateMipMaps(*flat.GetImage(0, 0, 0), TEX_FILTER_LINEAR | TEX_FILTER_SEPARATE_ALPHA | TEX_FILTER_FORCE_NON_WIC, 0, *out))) {
                *out = std::move(flat);  // 1 pixel wide or so: as it is
            }
            return out;
        }

        // a_image as a game texture named a_name (the original's: everything that compares names sees the texture it expects). Main thread.
        RE::NiPointer<RE::NiSourceTexture> Make(const DirectX::ScratchImage& a_image, const RE::BSFixedString& a_name)
        {
            for (const auto address : { kNewSourceTexture, kNewTintTarget, kTintRenderer }) {
                if (!Addr::Mapped(address)) {
                    return nullptr;
                }
            }
            REL::Relocation<RE::NiSourceTexture* (*)(const RE::BSFixedString*)> make{ Addr::Game(kNewSourceTexture) };
            REL::Relocation<void* (*)(void*, std::uint32_t, std::uint32_t)>     target{ Addr::Game(kNewTintTarget) };
            const auto&                                                         meta = a_image.GetMetadata();
            RE::NiPointer<RE::NiSourceTexture>                                  out(make(&a_name));
            // the game's own data block with a texture of that size; its texture is swapped for one with the smaller sizes too
            const auto data = out ? static_cast<RE::NiTexture::RendererData*>(target(reinterpret_cast<void*>(Addr::Game(kTintRenderer)),
                                        static_cast<std::uint32_t>(meta.width), static_cast<std::uint32_t>(meta.height))) :
                                    nullptr;
            if (!data) {
                return nullptr;
            }
            *reinterpret_cast<void**>(reinterpret_cast<std::byte*>(out.get()) + kTexRenderData) = data;
            ID3D11Device* device = nullptr;
            if (data->texture) {
                data->texture->GetDevice(&device);
            }
            if (!device) {
                return nullptr;
            }
            ID3D11Resource*           resource = nullptr;
            ID3D11Texture2D*          texture = nullptr;
            ID3D11ShaderResourceView* view = nullptr;
            const bool                made = SUCCEEDED(DirectX::CreateTexture(device, a_image.GetImages(), a_image.GetImageCount(), meta, &resource)) &&
                              SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&texture))) && SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &view));
            if (resource) {
                resource->Release();
            }
            device->Release();
            if (!made) {
                if (texture) {
                    texture->Release();
                }
                return nullptr;
            }
            const auto oldTexture = std::exchange(data->texture, texture);
            const auto oldView = std::exchange(data->resourceView, view);
            if (oldView) {
                oldView->Release();
            }
            oldTexture->Release();
            return out;
        }
    }

    RE::NiPointer<RE::NiSourceTexture> TintableTexture(RE::NiSourceTexture* a_texture)
    {
        if (!a_texture || a_texture->name.empty()) {
            return nullptr;
        }
        const std::string name = a_texture->name.c_str();
        static std::mutex copies;
        std::unique_lock  lock(copies, std::defer_lock);
        if (PartColours::OnlyReadyTextures()) {  // a head just being built, perhaps on another thread: only what is there
            const auto it = lock.try_lock() ? g_copies.find(name) : g_copies.end();
            return lock.owns_lock() && it != g_copies.end() && it->second ? it->second->texture : nullptr;
        }
        lock.lock();
        auto& copy = g_copies[name];
        if (!copy) {
            copy = std::make_shared<Copy>();
            std::thread([copy, name]() {
                try {
                    copy->pixels = Read(name);
                } catch (const std::exception& e) {
                    logger::warn("RealMenu: texture {} not read - {}", name, e.what());
                }
                copy->read = true;
            }).detach();
            for (auto it = g_copies.begin(); g_copies.size() > kKept && it != g_copies.end();) {
                // One without a copy is kept: it costs nothing, and its file would be read again at the next question
                const bool unused = it->second != copy && it->second->texture && it->second->texture->GetRefCount() <= 1;
                it = unused ? g_copies.erase(it) : std::next(it);
            }
            return nullptr;
        }
        if (copy->read && copy->pixels) {
            const auto pixels = std::move(copy->pixels);
            copy->texture = Make(*pixels, a_texture->name);
            logger::info("RealMenu: {} is too dark for a colour - a bright copy ({} x {}) {}", name, pixels->GetMetadata().width, pixels->GetMetadata().height,
                copy->texture ? "is used" : "could not be made");
        }
        return copy->texture;
    }
}
