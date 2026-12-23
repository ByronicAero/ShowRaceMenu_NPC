#pragma once

// LookPackCore - a face colour .dds made smaller (2048 wide when nothing visible is lost, then BC7: a quarter of the size, on
// disk and in video memory; the game reads it as it is), and Windows' file compression. No game code: needs only DirectXTex +
// the Windows API.

#include <Windows.h>
#include <winioctl.h>

#include <DirectXTex.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace LookPack
{
    constexpr std::size_t kFaceSize = 2048;  // face colours wider than this are made this wide when the loss is small

    // How much a_small (a_big halved one or more times, 4 bytes a pixel) lost: both compared at full size.
    struct Loss
    {
        double psnr = 99.0;   // over the whole picture, dB (higher = closer)
        double block = 0.0;   // the worst 32 x 32 block: mean difference per colour value (0 .. 255)
        bool   Small() const { return psnr >= 42.0 && block <= 4.0; }
    };

    // Half as wide and high: each pixel = the mean of 2 x 2. 4 bytes a pixel, even size.
    inline bool Halve(const DirectX::Image& a_from, DirectX::ScratchImage& a_to)
    {
        if (FAILED(a_to.Initialize2D(a_from.format, a_from.width / 2, a_from.height / 2, 1, 1))) {
            return false;
        }
        const auto& to = *a_to.GetImage(0, 0, 0);
        for (std::size_t y = 0; y < to.height; ++y) {
            const auto a = a_from.pixels + 2 * y * a_from.rowPitch;
            const auto b = a + a_from.rowPitch;
            const auto out = to.pixels + y * to.rowPitch;
            for (std::size_t i = 0; i < to.width * 4; ++i) {
                const auto x = i / 4 * 8 + i % 4;
                out[i] = static_cast<std::uint8_t>((a[x] + a[x + 4] + b[x] + b[x + 4] + 2) / 4);
            }
        }
        return true;
    }

    // a_small shown at a_big's size (between its pixels, as the game does) against a_big. Every 2nd pixel of every 2nd row.
    inline Loss LossOf(const DirectX::Image& a_big, const DirectX::Image& a_small)
    {
        const float  scale = static_cast<float>(a_small.width) / static_cast<float>(a_big.width);
        const auto   last = [](std::size_t a_n) { return static_cast<float>(a_n - 1); };
        double       squares = 0.0;
        std::size_t  count = 0;
        Loss         out;
        constexpr std::size_t kBlock = 32;
        for (std::size_t by = 0; by < a_big.height; by += kBlock) {
            for (std::size_t bx = 0; bx < a_big.width; bx += kBlock) {
                double      sum = 0.0;
                std::size_t n = 0;
                for (std::size_t y = by; y < (std::min)(by + kBlock, a_big.height); y += 2) {
                    const float fy = std::clamp((static_cast<float>(y) + 0.5f) * scale - 0.5f, 0.0f, last(a_small.height));
                    const auto  y0 = static_cast<std::size_t>(fy);
                    const auto  y1 = (std::min)(y0 + 1, a_small.height - 1);
                    const float ty = fy - static_cast<float>(y0);
                    const auto  r0 = a_small.pixels + y0 * a_small.rowPitch;
                    const auto  r1 = a_small.pixels + y1 * a_small.rowPitch;
                    const auto  big = a_big.pixels + y * a_big.rowPitch;
                    for (std::size_t x = bx; x < (std::min)(bx + kBlock, a_big.width); x += 2) {
                        const float fx = std::clamp((static_cast<float>(x) + 0.5f) * scale - 0.5f, 0.0f, last(a_small.width));
                        const auto  x0 = static_cast<std::size_t>(fx);
                        const auto  x1 = (std::min)(x0 + 1, a_small.width - 1);
                        const float tx = fx - static_cast<float>(x0);
                        for (std::size_t k = 0; k < 3; ++k) {
                            const float top = r0[x0 * 4 + k] * (1.0f - tx) + r0[x1 * 4 + k] * tx;
                            const float low = r1[x0 * 4 + k] * (1.0f - tx) + r1[x1 * 4 + k] * tx;
                            const float d = std::fabs(top * (1.0f - ty) + low * ty - static_cast<float>(big[x * 4 + k]));
                            sum += d;
                            squares += static_cast<double>(d) * d;
                            ++n;
                        }
                    }
                }
                count += n;
                out.block = (std::max)(out.block, n ? sum / static_cast<double>(n) : 0.0);
            }
        }
        const double mean = count ? squares / static_cast<double>(count) : 0.0;
        out.psnr = mean > 0.0 ? 10.0 * std::log10(255.0 * 255.0 / mean) : 99.0;
        return out;
    }

    // A quick number for a file's contents (its size + every 512th byte group), to know a save's older, bigger file again.
    inline std::uint64_t FileId(const char* a_data, std::size_t a_size)
    {
        std::uint64_t h = 14695981039346656037ull ^ a_size;
        for (std::size_t i = 0; i + 8 <= a_size; i += 512) {
            std::uint64_t word = 0;
            std::memcpy(&word, a_data + i, 8);
            h = (h ^ word) * 1099511628211ull;
        }
        return h;
    }

    // What this mod notes in a .dds it made smaller: the header's unused 44 bytes from 32 on ("SRMP", 0, FileId of the file it was
    // made from). Other programs skip them.
    constexpr std::size_t kNoteAt = 32;
    constexpr char        kNote[4] = { 'S', 'R', 'M', 'P' };

    inline void SetNote(std::vector<char>& a_dds, std::uint64_t a_madeFrom)
    {
        if (a_dds.size() >= 128) {
            std::memcpy(a_dds.data() + kNoteAt, kNote, sizeof(kNote));
            std::memcpy(a_dds.data() + kNoteAt + 8, &a_madeFrom, sizeof(a_madeFrom));
        }
    }

    // The FileId in a .dds' note (0: none).
    inline std::uint64_t MadeFrom(const char* a_dds, std::size_t a_size)
    {
        std::uint64_t id = 0;
        if (a_size >= 128 && std::memcmp(a_dds, "DDS ", 4) == 0 && std::memcmp(a_dds + kNoteAt, kNote, sizeof(kNote)) == 0) {
            std::memcpy(&id, a_dds + kNoteAt + 8, sizeof(id));
        }
        return id;
    }

    // a_in (a whole .dds file) smaller into a_out: at most kFaceSize wide if that loses nothing visible, as BC7. a_threads = worker
    // threads (low priority). a_why = what was done. False + a_why when nothing is to do (made smaller already, a size BC7 can't
    // have) or it failed: the file stays as it is.
    inline bool ToBC7(const std::vector<char>& a_in, unsigned a_threads, std::vector<char>& a_out, std::string& a_why)
    {
        using namespace DirectX;
        TexMetadata  meta{};
        ScratchImage src;
        if (FAILED(LoadFromDDSMemory(reinterpret_cast<const std::uint8_t*>(a_in.data()), a_in.size(), DDS_FLAGS_NONE, &meta, src))) {
            a_why = "not a readable .dds";
            return false;
        }
        const bool wasBC7 = meta.format == DXGI_FORMAT_BC7_UNORM || meta.format == DXGI_FORMAT_BC7_UNORM_SRGB;
        const bool big = meta.width > kFaceSize && meta.height > kFaceSize && meta.width % 8 == 0 && meta.height % 8 == 0;
        if (IsCompressed(meta.format) && (!wasBC7 || !big || MadeFrom(a_in.data(), a_in.size()) != 0)) {
            a_why = "compressed already";
            return false;
        }
        if (meta.dimension != TEX_DIMENSION_TEXTURE2D || meta.arraySize != 1 || meta.width % 4 || meta.height % 4 || meta.width < 256 ||
            meta.height < 256) {
            a_why = "its size can't be BC7 / isn't worth it";
            return false;
        }
        if (wasBC7) {  // an earlier version kept its full size
            ScratchImage plain;
            if (FAILED(Decompress(*src.GetImage(0, 0, 0), IsSRGB(meta.format) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM, plain))) {
                a_why = "not a readable .dds";
                return false;
            }
            src = std::move(plain);
            meta = src.GetMetadata();
        }
        const auto     id = FileId(a_in.data(), a_in.size());
        const Image*   image = src.GetImage(0, 0, 0);
        ScratchImage   half;
        a_why = "BC7";
        if (image && big && BitsPerPixel(meta.format) == 32 && BitsPerColor(meta.format) == 8) {
            const Image* now = image;
            while (now && now->width > kFaceSize && now->height > kFaceSize && now->width % 8 == 0 && now->height % 8 == 0) {
                ScratchImage next;
                if (!Halve(*now, next)) {
                    now = nullptr;
                    break;
                }
                half = std::move(next);
                now = half.GetImage(0, 0, 0);
            }
            if (now) {
                const auto loss = LossOf(*image, *now);
                char       text[128];
                std::snprintf(text, sizeof(text), "%zu -> %zu wide %s (%.1f dB, worst spot %.2f of 255), BC7", image->width, now->width,
                    loss.Small() ? "without a visible loss" : "would be visible: size kept", loss.psnr, loss.block);
                a_why = text;
                if (loss.Small()) {
                    image = now;
                    meta = half.GetMetadata();
                } else if (wasBC7) {  // noted, so it is not tried again
                    a_out = a_in;
                    SetNote(a_out, id);
                    return true;
                }
            }
        }
        if (!image) {
            a_why = "not a readable .dds";
            return false;
        }
        const auto   format = IsSRGB(meta.format) ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC7_UNORM;
        ScratchImage packed;
        if (FAILED(packed.Initialize2D(format, meta.width, meta.height, 1, 1))) {
            a_why = "no memory";
            return false;
        }
        // Strips of 32 rows, shared out to the threads (DirectXTex's own packing runs on one)
        constexpr std::size_t    kRows = 32;
        const Image&             to = *packed.GetImage(0, 0, 0);
        std::atomic<std::size_t> next{ 0 };
        std::atomic<bool>        failed{ false };
        auto                     work = [&]() {
            ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_LOWEST);
            for (std::size_t y = next.fetch_add(kRows); y < meta.height && !failed; y = next.fetch_add(kRows)) {
                Image strip = *image;
                strip.height = (std::min)(kRows, meta.height - y);
                strip.pixels = image->pixels + y * image->rowPitch;
                strip.slicePitch = strip.rowPitch * strip.height;
                ScratchImage part;
                if (FAILED(Compress(strip, format, TEX_COMPRESS_BC7_QUICK, TEX_THRESHOLD_DEFAULT, part)) ||
                    part.GetImage(0, 0, 0)->rowPitch != to.rowPitch) {
                    failed = true;
                    return;
                }
                std::memcpy(to.pixels + y / 4 * to.rowPitch, part.GetPixels(), part.GetPixelsSize());
            }
        };
        std::vector<std::thread> threads;
        for (unsigned i = 0; i < (std::max)(1u, a_threads); ++i) {
            threads.emplace_back(work);
        }
        for (auto& t : threads) {
            t.join();
        }
        Blob file;
        if (failed || FAILED(SaveToDDSMemory(to, DDS_FLAGS_NONE, file))) {
            a_why = "BC7 packing failed";
            return false;
        }
        const auto bytes = static_cast<const char*>(file.GetBufferPointer());
        a_out.assign(bytes, bytes + file.GetBufferSize());
        SetNote(a_out, id);
        return true;
    }

    // Windows' own file compression (NTFS) switched on for a_file: programs read it as before. True if it is on now; a_done =
    // it was switched on by this call. False on a drive without it.
    inline bool CompressOnDisk(const wchar_t* a_file, bool& a_done)
    {
        a_done = false;
        const DWORD attributes = ::GetFileAttributesW(a_file);
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            return false;
        }
        if (attributes & FILE_ATTRIBUTE_COMPRESSED) {
            return true;
        }
        const HANDLE file = ::CreateFileW(a_file, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return false;
        }
        USHORT     on = COMPRESSION_FORMAT_DEFAULT;
        DWORD      got = 0;
        const bool ok = ::DeviceIoControl(file, FSCTL_SET_COMPRESSION, &on, sizeof(on), nullptr, 0, &got, nullptr) != FALSE;
        ::CloseHandle(file);
        a_done = ok;
        return ok;
    }

    // Windows' stronger file compression (LZX, as compact /exe:lzx, Windows 10 +) for a_file: a file that is read, not changed.
    // Programs read it as before; writing to it makes it a normal file again. A small file, or one it does not work on: CompressOnDisk.
    // True if a compression is on now; a_done = it was switched on by this call.
    inline bool CompressStrong(const wchar_t* a_file, bool& a_done)
    {
        constexpr DWORD     kSet = 0x9030C, kGet = 0x90310;  // FSCTL_SET / GET_EXTERNAL_BACKING
        constexpr long long kSmall = 32 * 1024;
        struct Backing
        {
            DWORD version = 1, provider = 2;                 // WOF_EXTERNAL_INFO: the file provider
            DWORD fileVersion = 1, algorithm = 1, flags = 0;  // FILE_PROVIDER_EXTERNAL_INFO_V1: LZX
        };
        a_done = false;
        const HANDLE file = ::CreateFileW(a_file, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return false;
        }
        LARGE_INTEGER size{};
        Backing       now{};
        DWORD         got = 0;
        bool          on = ::DeviceIoControl(file, kGet, nullptr, 0, &now, sizeof(now), &got, nullptr) != FALSE;
        if (!on && ::GetFileSizeEx(file, &size) && size.QuadPart >= kSmall) {
            USHORT  off = COMPRESSION_FORMAT_NONE;  // not both kinds
            Backing want{};
            ::DeviceIoControl(file, FSCTL_SET_COMPRESSION, &off, sizeof(off), nullptr, 0, &got, nullptr);
            on = a_done = ::DeviceIoControl(file, kSet, &want, sizeof(want), nullptr, 0, &got, nullptr) != FALSE;
        }
        ::CloseHandle(file);
        return on || CompressOnDisk(a_file, a_done);
    }
}
