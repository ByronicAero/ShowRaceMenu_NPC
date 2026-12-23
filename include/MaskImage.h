// MaskImage - the pixel work of BakedTint without any game code: a makeup mask (.dds) unpacked on all cores, the changed
// colour layers put on a colours file, and which part of the image a new set of layers can change at all.

#pragma once

#include <DirectXTex.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <execution>
#include <memory>
#include <vector>

namespace MaskImage
{
    // Pixels x0..x1-1, y0..y1-1 of an image (empty when x1 <= x0 or y1 <= y0).
    struct Rect
    {
        std::size_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;

        bool Empty() const { return x1 <= x0 || y1 <= y0; }

        // Grown so that a_o is inside too.
        void Add(const Rect& a_o)
        {
            if (a_o.Empty()) {
                return;
            }
            if (Empty()) {
                *this = a_o;
                return;
            }
            x0 = (std::min)(x0, a_o.x0);
            y0 = (std::min)(y0, a_o.y0);
            x1 = (std::max)(x1, a_o.x1);
            y1 = (std::max)(y1, a_o.y1);
        }
    };

    // A mask's red channel at the drawing size, 8 bits per pixel.
    struct Mask
    {
        std::vector<std::uint8_t> red;
        Rect                      used;  // everything outside it is 0
    };

    // One changed layer on top of the colours file.
    struct Op
    {
        std::shared_ptr<const Mask> mask;
        bool                        skin = false;  // Skin Tone: the file re-tinted by new / old colour (its other layers kept)
        float                       c[3]{};        // new colour
        float                       oc[3]{};       // Skin Tone: old colour
        float                       a = 0.0f;      // alpha

        // The same layer drawn the same way.
        bool Same(const Op& a_o) const
        {
            return mask == a_o.mask && skin == a_o.skin && a == a_o.a && std::equal(c, c + 3, a_o.c) && std::equal(oc, oc + 3, a_o.oc);
        }
    };

    // a_fn(begin, end) over [0, a_count) in parts of a_step on all cores (the parts never overlap).
    template <class F>
    void InSteps(std::size_t a_count, std::size_t a_step, F&& a_fn)
    {
        std::vector<std::size_t> parts;
        for (std::size_t i = 0; i < a_count; i += a_step) {
            parts.push_back(i);
        }
        std::for_each(std::execution::par, parts.begin(), parts.end(), [&](std::size_t a_begin) {
            a_fn(a_begin, (std::min)(a_count, a_begin + a_step));
        });
    }

    // The part of a_red (a_w wide) that is not 0.
    inline Rect UsedRect(const std::vector<std::uint8_t>& a_red, std::size_t a_w, std::size_t a_h)
    {
        constexpr std::size_t kRows = 64;
        std::vector<Rect>     found((a_h + kRows - 1) / kRows);
        InSteps(a_h, kRows, [&](std::size_t a_from, std::size_t a_to) {
            Rect r;
            for (std::size_t y = a_from; y < a_to; ++y) {
                const auto* row = a_red.data() + y * a_w;
                std::size_t x0 = 0, x1 = a_w;
                while (x0 < a_w && !row[x0]) {
                    ++x0;
                }
                if (x0 == a_w) {
                    continue;
                }
                while (!row[x1 - 1]) {
                    --x1;
                }
                r.Add({ x0, y, x1, y + 1 });
            }
            found[a_from / kRows] = r;
        });
        Rect all;
        for (const auto& r : found) {
            all.Add(r);
        }
        return all;
    }

    // The red channel of a .dds file in memory at a_w x a_h, null if it can't be decoded. Unpacked in strips of 64 rows
    // (whole 4 x 4 blocks) on all cores; another size is brought to a_w x a_h with linear filtering.
    inline std::shared_ptr<const Mask> FromDds(const std::uint8_t* a_bytes, std::size_t a_size, std::size_t a_w, std::size_t a_h)
    {
        DirectX::ScratchImage file;
        if (FAILED(DirectX::LoadFromDDSMemory(a_bytes, a_size, DirectX::DDS_FLAGS_NONE, nullptr, file))) {
            return nullptr;
        }
        const DirectX::Image* src = file.GetImage(0, 0, 0);
        if (!src || src->width == 0 || src->height == 0 || a_w == 0 || a_h == 0) {
            return nullptr;
        }
        constexpr std::size_t kRows = 64;
        const std::size_t     sw = src->width, sh = src->height;
        const bool            packed = DirectX::IsCompressed(src->format);
        std::vector<std::uint8_t> red(sw * sh);
        std::atomic<bool>         failed{ false };
        InSteps(sh, kRows, [&](std::size_t a_from, std::size_t a_to) {
            DirectX::Image strip = *src;
            strip.height = a_to - a_from;
            strip.pixels = src->pixels + (packed ? a_from / 4 : a_from) * src->rowPitch;
            strip.slicePitch = src->rowPitch * (packed ? (strip.height + 3) / 4 : strip.height);
            DirectX::ScratchImage flat;
            const HRESULT hr = packed ? DirectX::Decompress(strip, DXGI_FORMAT_R32G32B32A32_FLOAT, flat) :
                                        DirectX::Convert(strip, DXGI_FORMAT_R32G32B32A32_FLOAT, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, flat);
            const auto* im = SUCCEEDED(hr) ? flat.GetImage(0, 0, 0) : nullptr;
            if (!im) {
                failed = true;
                return;
            }
            for (std::size_t y = a_from; y < a_to; ++y) {
                const auto* in = reinterpret_cast<const float*>(im->pixels + (y - a_from) * im->rowPitch);
                auto*       out = red.data() + y * sw;
                for (std::size_t x = 0; x < sw; ++x) {
                    out[x] = static_cast<std::uint8_t>(std::clamp(in[x * 4], 0.0f, 1.0f) * 255.0f + 0.5f);
                }
            }
        });
        if (failed) {
            return nullptr;
        }
        auto mask = std::make_shared<Mask>();
        if (sw == a_w && sh == a_h) {
            mask->red = std::move(red);
        } else {
            // where each output pixel's centre lies in the source: the two neighbours and the share of the second
            struct Tap
            {
                std::size_t a, b;
                float       t;
            };
            auto taps = [](std::size_t a_out, std::size_t a_in) {
                std::vector<Tap> out(a_out);
                for (std::size_t i = 0; i < a_out; ++i) {
                    const float at = (std::max)(0.0f, (static_cast<float>(i) + 0.5f) * static_cast<float>(a_in) / static_cast<float>(a_out) - 0.5f);
                    const auto  low = (std::min)(static_cast<std::size_t>(at), a_in - 1);
                    out[i] = { low, (std::min)(low + 1, a_in - 1), at - static_cast<float>(low) };
                }
                return out;
            };
            const auto tx = taps(a_w, sw), ty = taps(a_h, sh);
            mask->red.resize(a_w * a_h);
            InSteps(a_h, kRows, [&](std::size_t a_from, std::size_t a_to) {
                for (std::size_t y = a_from; y < a_to; ++y) {
                    const auto* r0 = red.data() + ty[y].a * sw;
                    const auto* r1 = red.data() + ty[y].b * sw;
                    auto*       out = mask->red.data() + y * a_w;
                    for (std::size_t x = 0; x < a_w; ++x) {
                        const auto& t = tx[x];
                        const float top = r0[t.a] + (static_cast<float>(r0[t.b]) - r0[t.a]) * t.t;
                        const float low = r1[t.a] + (static_cast<float>(r1[t.b]) - r1[t.a]) * t.t;
                        out[x] = static_cast<std::uint8_t>(top + (low - top) * ty[y].t + 0.5f);
                    }
                }
            });
        }
        mask->used = UsedRect(mask->red, a_w, a_h);
        return mask;
    }

    // The part of the image that can differ between two layer lists: the areas of the layers that are not the same in
    // both (equal layers at the start and at the end of the lists change nothing).
    inline Rect ChangedRect(const std::vector<Op>& a_old, const std::vector<Op>& a_new)
    {
        std::size_t       head = 0, tail = 0;
        const std::size_t both = (std::min)(a_old.size(), a_new.size());
        while (head < both && a_old[head].Same(a_new[head])) {
            ++head;
        }
        while (tail < both - head && a_old[a_old.size() - 1 - tail].Same(a_new[a_new.size() - 1 - tail])) {
            ++tail;
        }
        Rect out;
        for (const auto* list : { &a_old, &a_new }) {
            for (std::size_t i = head; i + tail < list->size(); ++i) {
                out.Add((*list)[i].mask->used);
            }
        }
        return out;
    }

    // Pixel a_i of the colours file a_base (RGB) with every layer on it.
    inline void Pixel(const std::vector<float>& a_base, const std::vector<Op>& a_ops, std::size_t a_i, float (&a_v)[3])
    {
        a_v[0] = a_base[a_i * 3 + 0];
        a_v[1] = a_base[a_i * 3 + 1];
        a_v[2] = a_base[a_i * 3 + 2];
        for (const auto& op : a_ops) {
            const auto m = op.mask->red[a_i];
            if (!m) {
                continue;
            }
            const float w = m / 255.0f * op.a;
            for (int k = 0; k < 3; ++k) {
                auto&       v = a_v[k];
                const float to = op.skin ? (op.oc[k] > 0.02f ? v * (op.c[k] / op.oc[k]) : v + (op.c[k] - op.oc[k])) : op.c[k];
                v = v * (1.0f - w) + to * w;
            }
        }
    }

    // The part a_part of the 8-bit image a_bytes (a_w wide, RGBA or BGRA) drawn from the colours file + layers.
    inline void Draw(const std::vector<float>& a_base, const std::vector<Op>& a_ops, std::size_t a_w, const Rect& a_part, bool a_bgr,
        std::vector<std::uint8_t>& a_bytes)
    {
        if (a_part.Empty()) {
            return;
        }
        InSteps(a_part.y1 - a_part.y0, 32, [&](std::size_t a_from, std::size_t a_to) {
            float v[3];
            for (std::size_t y = a_part.y0 + a_from; y < a_part.y0 + a_to; ++y) {
                for (std::size_t x = a_part.x0; x < a_part.x1; ++x) {
                    const auto i = y * a_w + x;
                    Pixel(a_base, a_ops, i, v);
                    auto*      px = a_bytes.data() + i * 4;
                    const auto r = static_cast<std::uint8_t>(std::clamp(v[0], 0.0f, 1.0f) * 255.0f + 0.5f);
                    const auto g = static_cast<std::uint8_t>(std::clamp(v[1], 0.0f, 1.0f) * 255.0f + 0.5f);
                    const auto b = static_cast<std::uint8_t>(std::clamp(v[2], 0.0f, 1.0f) * 255.0f + 0.5f);
                    px[0] = a_bgr ? b : r;
                    px[1] = g;
                    px[2] = a_bgr ? r : b;
                    px[3] = 255;
                }
            }
        });
    }
}
