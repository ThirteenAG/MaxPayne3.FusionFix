module;

#include <common.hxx>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <dxgiformat.h>

export module texturemips;

import common;

// The largest mip of many textures is the next one with every pixel doubled, which looks blocky up close at very high
// texture quality. These textures start at the next mip, the way the game starts every texture at high quality.
class TextureMips
{
private:
    struct Texture
    {
        uint8_t pad0[32];
        uint16_t width;
        uint16_t height;
        uint16_t depth;
        uint16_t pitch;
        uint32_t format; // a D3DFORMAT with DirectX 9, a DXGI_FORMAT with DirectX 10 and 11
        uint8_t type; // lower 5 bits, 0 is an ordinary 2D texture
        uint8_t mips;
        uint8_t pad46[34];
        const uint8_t* pixels;
    };
    static_assert(offsetof(Texture, pixels) == 80);

    // Per pixel, all channels together
    static constexpr int MaxMipDifference = 96;

    struct Pixel
    {
        int channels[4];
    };

    // A compressed block of 4x4 pixels
    using Block = std::array<Pixel, 16>;

    static Block Decode(const uint8_t* data, bool hasAlpha)
    {
        const auto color = hasAlpha ? data + 8 : data;
        const auto first = *reinterpret_cast<const uint16_t*>(color);
        const auto second = *reinterpret_cast<const uint16_t*>(color + 2);
        const auto indices = *reinterpret_cast<const uint32_t*>(color + 4);

        auto expand = [](uint16_t value) -> Pixel
        {
            return { (value >> 11) * 255 / 31, ((value >> 5) & 63) * 255 / 63, (value & 31) * 255 / 31, 255 };
        };
        Pixel colors[4] = { expand(first), expand(second) };
        if (hasAlpha || first > second)
        {
            for (int i = 0; i < 3; ++i)
            {
                colors[2].channels[i] = (colors[0].channels[i] * 2 + colors[1].channels[i]) / 3;
                colors[3].channels[i] = (colors[0].channels[i] + colors[1].channels[i] * 2) / 3;
            }
            colors[2].channels[3] = colors[3].channels[3] = 255;
        }
        else
        {
            for (int i = 0; i < 3; ++i)
                colors[2].channels[i] = (colors[0].channels[i] + colors[1].channels[i]) / 2;
            colors[2].channels[3] = 255;
            colors[3] = {};
        }

        Block block;
        for (int i = 0; i < 16; ++i)
            block[i] = colors[(indices >> (i * 2)) & 3];

        if (hasAlpha)
        {
            const int steps = data[0] > data[1] ? 7 : 5;
            int alphas[8] = { data[0], data[1] };
            for (int i = 1; i < steps; ++i)
                alphas[i + 1] = (data[0] * (steps - i) + data[1] * i) / steps;
            if (steps == 5)
                alphas[7] = 255;

            const auto alphaIndices = *reinterpret_cast<const uint64_t*>(data) >> 16;
            for (int i = 0; i < 16; ++i)
                block[i].channels[3] = alphas[(alphaIndices >> (i * 3)) & 7];
        }
        return block;
    }

    static int Difference(const Pixel& a, const Pixel& b)
    {
        int result = 0;
        for (int i = 0; i < 4; ++i)
            result += std::abs(a.channels[i] - b.channels[i]);
        return result;
    }

    static bool IsLargestMipDoubled(const Texture& texture)
    {
        bool hasAlpha = false;
        switch (texture.format)
        {
            case MAKEFOURCC('D', 'X', 'T', '1'):
            case DXGI_FORMAT_BC1_UNORM:
            case DXGI_FORMAT_BC1_UNORM_SRGB:
                break;
            case MAKEFOURCC('D', 'X', 'T', '5'):
            case DXGI_FORMAT_BC3_UNORM:
            case DXGI_FORMAT_BC3_UNORM_SRGB:
                hasAlpha = true;
                break;
            default:
                return false;
        }

        // A thousand blocks all over the texture are enough. The odd step doesn't stay in the same columns.
        const int blockSize = hasAlpha ? 16 : 8;
        const int columns = texture.width / 4;
        const int blocks = columns * (texture.height / 4);
        const int step = (blocks / 1024) | 1;

        // Within a block, the pixels of a doubled pair are the same and those on either side of its middle aren't
        int64_t withinColumns = 0, betweenColumns = 0, withinRows = 0, betweenRows = 0;
        for (int i = 0; i < blocks; i += step)
        {
            const auto block = Decode(texture.pixels + i * blockSize, hasAlpha);
            for (int j = 0; j < 4; ++j)
            {
                withinColumns += Difference(block[j * 4], block[j * 4 + 1]) + Difference(block[j * 4 + 2], block[j * 4 + 3]);
                betweenColumns += Difference(block[j * 4 + 1], block[j * 4 + 2]) * 2;
                withinRows += Difference(block[j], block[j + 4]) + Difference(block[j + 8], block[j + 12]);
                betweenRows += Difference(block[j + 4], block[j + 8]) * 2;
            }
        }

        // Some textures were changed a little after they were doubled, others were resized again in one direction
        const auto within = withinColumns + withinRows;
        const auto between = betweenColumns + betweenRows;
        const bool oneDirection = withinColumns * 50 < betweenColumns || withinRows * 50 < betweenRows;
        if (within * 10 >= between * (oneDirection ? 3 : 1))
            return false;

        // The next mip of a few patterns, such as the scanlines of screens, is a different image
        const auto nextMip = texture.pixels + texture.height * texture.pitch;
        int64_t difference = 0, count = 0;
        for (int i = 0; i < blocks; i += step)
        {
            const int column = i % columns, row = i / columns;
            const auto block = Decode(texture.pixels + i * blockSize, hasAlpha);
            const auto next = Decode(nextMip + (row / 2 * (columns / 2) + column / 2) * blockSize, hasAlpha);
            for (int y = 0; y < 2; ++y)
            {
                for (int x = 0; x < 2; ++x)
                    difference += Difference(block[y * 8 + x * 2], next[(row % 2 * 2 + y) * 4 + column % 2 * 2 + x]);
            }
            count += 4;
        }
        return difference < count * MaxMipDifference;
    }

    // eax is the number of mips the game skips for the texture quality setting
    static void SkipDoubledMip(SafetyHookContext& regs)
    {
        const auto& texture = *reinterpret_cast<const Texture*>(regs.esi);
        if (regs.eax != 0 || !texture.pixels || (texture.type & 0x1F) != 0 || texture.mips < 2)
            return;

        if (std::min(texture.width, texture.height) >= 8 && IsLargestMipDoubled(texture))
            regs.eax = 1;
    }

public:
    TextureMips()
    {
        FusionFix::onInitEvent() += []()
        {
            // Texture creation of DirectX 9, 10 and 11
            auto pattern = hook::pattern("E8 ? ? ? ? 83 C4 18 33 D2 89 44 24 ? 88 46 2E 84 C0 76").count(3);
            static auto CreateTexture1 = safetyhook::create_mid(pattern.get(0).get<void>(5), SkipDoubledMip);
            static auto CreateTexture2 = safetyhook::create_mid(pattern.get(1).get<void>(5), SkipDoubledMip);
            static auto CreateTexture3 = safetyhook::create_mid(pattern.get(2).get<void>(5), SkipDoubledMip);
        };
    }
} TextureMips;
