#pragma once

// NifHairTints - the hair tint of each shape in a nif, read from the file's bytes (no game code, checked by tests\Tests.cpp). Loading
// the nif with the game gives the colour of a material the game shares: painted already when an NPC with this head is on screen.

#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace NifHairTints
{
    // Reads forward through the bytes; past the end: zeros, and ok goes false.
    class Reader
    {
    public:
        explicit Reader(std::string_view a_bytes, std::size_t a_at = 0) :
            bytes(a_bytes), at(a_at)
        {}

        template <class T>
        T Get()
        {
            T value{};
            if (at > bytes.size() || bytes.size() - at < sizeof(T)) {
                ok = false;
                return value;
            }
            std::memcpy(&value, bytes.data() + at, sizeof(T));
            at += sizeof(T);
            return value;
        }

        std::string Text(std::size_t a_length)
        {
            if (at > bytes.size() || bytes.size() - at < a_length) {
                ok = false;
                return {};
            }
            at += a_length;
            return std::string(bytes.substr(at - a_length, a_length));
        }

        void Skip(std::size_t a_bytes) { at += a_bytes; }

        std::string_view bytes;
        std::size_t      at;
        bool             ok = true;
    };

    // Shape name -> tint (RGB) of the shapes with a Hair Tint shader. Nothing: not a Skyrim SE nif.
    inline std::optional<std::map<std::string, std::uint32_t>> Read(std::string_view a_file)
    {
        const auto line = a_file.substr(0, 64).find('\n');
        if (!a_file.starts_with("Gamebryo") || line == std::string_view::npos) {
            return std::nullopt;
        }
        Reader     in(a_file, line + 1);
        const auto version = in.Get<std::uint32_t>();
        in.Skip(1);  // endian
        in.Get<std::uint32_t>();
        const auto count = in.Get<std::uint32_t>();
        const auto stream = in.Get<std::uint32_t>();
        if (!in.ok || version != 0x14020007 || stream != 100 || count > 100000) {
            return std::nullopt;
        }
        for (int i = 0; i < 3; ++i) {  // author, tools
            in.Skip(in.Get<std::uint8_t>());
        }
        std::vector<std::string> types(in.Get<std::uint16_t>());
        for (auto& type : types) {
            type = in.Text(in.Get<std::uint32_t>());
        }
        struct Block
        {
            std::size_t type = 0, at = 0;
        };
        std::vector<Block> blocks(count);
        for (auto& block : blocks) {
            block.type = in.Get<std::uint16_t>() & 0x7FFF;
        }
        std::vector<std::uint32_t> sizes(count);
        for (auto& size : sizes) {
            size = in.Get<std::uint32_t>();
        }
        const auto texts = in.Get<std::uint32_t>();
        in.Skip(4);  // the longest one
        if (!in.ok || texts > 100000) {
            return std::nullopt;
        }
        std::vector<std::string> names(texts);
        for (auto& name : names) {
            name = in.Text(in.Get<std::uint32_t>());
        }
        in.Skip(std::size_t{ 4 } * in.Get<std::uint32_t>());
        for (std::uint32_t i = 0; i < count; ++i) {
            blocks[i].at = in.at;
            in.Skip(sizes[i]);
        }
        if (!in.ok || in.at > a_file.size()) {
            return std::nullopt;
        }
        const auto typeOf = [&](std::uint32_t a_block) { return a_block < count && blocks[a_block].type < types.size() ? std::string_view(types[blocks[a_block].type]) : ""; };
        std::map<std::string, std::uint32_t> out;
        for (std::uint32_t i = 0; i < count; ++i) {
            if (!typeOf(i).ends_with("TriShape")) {
                continue;
            }
            Reader     shape(a_file, blocks[i].at);
            const auto name = shape.Get<std::uint32_t>();
            shape.Skip(std::size_t{ 4 } * shape.Get<std::uint32_t>());  // extra data
            shape.Skip(4 + 4 + 52 + 4 + 16 + 4);                        // controller, flags, place, collision, bound, skin
            const auto property = shape.Get<std::uint32_t>();
            if (!shape.ok || name >= names.size() || typeOf(property) != "BSLightingShaderProperty") {
                continue;
            }
            Reader shader(a_file, blocks[property].at);
            if (shader.Get<std::uint32_t>() != 6) {  // Hair Tint
                continue;
            }
            shader.Skip(4);
            shader.Skip(std::size_t{ 4 } * shader.Get<std::uint32_t>());
            shader.Skip(4 + 8 + 16 + 4 + 16 + 4 + 12 + 16 + 8);  // controller, flags, UV, textures, glow, clamp, alpha / refraction / gloss, specular, lighting
            std::uint32_t rgb = 0;
            for (int k = 0; k < 3; ++k) {
                const auto value = shader.Get<float>() * 255.0f + 0.5f;
                rgb = rgb << 8 | static_cast<std::uint32_t>(value > 0.0f ? value < 255.0f ? value : 255.0f : 0.0f);
            }
            if (shader.ok) {
                out[names[name]] = rgb;
            }
        }
        return out;
    }
}
