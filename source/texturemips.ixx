module;

#include <common.hxx>
#include <algorithm>
#include <cstddef>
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

    // The 4x4 pixel indices of a compressed block (2 bits each for colors, 3 bits for alpha): every second column and
    // row repeats the one before it
    static bool IsColorDoubled(const uint8_t* block)
    {
        const auto indices = *reinterpret_cast<const uint32_t*>(block + 4);
        return ((indices ^ (indices >> 2)) & 0x33333333) == 0 && ((indices ^ (indices >> 8)) & 0x00FF00FF) == 0;
    }

    static bool IsAlphaDoubled(const uint8_t* block)
    {
        const auto indices = *reinterpret_cast<const uint64_t*>(block) >> 16;
        return ((indices ^ (indices >> 3)) & 0x1C71C71C71C7) == 0 && ((indices ^ (indices >> 12)) & 0x000FFF000FFF) == 0;
    }

    // Stops at the first block with detail of its own, for other textures usually the first few
    static bool IsLargestMipDoubled(const Texture& texture)
    {
        const auto end = texture.pixels + texture.height * texture.pitch;
        switch (texture.format)
        {
            case MAKEFOURCC('D', 'X', 'T', '1'):
            case DXGI_FORMAT_BC1_UNORM:
            case DXGI_FORMAT_BC1_UNORM_SRGB:
                for (auto block = texture.pixels; block < end; block += 8)
                {
                    if (!IsColorDoubled(block))
                        return false;
                }
                return true;
            case MAKEFOURCC('D', 'X', 'T', '5'):
            case DXGI_FORMAT_BC3_UNORM:
            case DXGI_FORMAT_BC3_UNORM_SRGB:
                for (auto block = texture.pixels; block < end; block += 16)
                {
                    if (!IsColorDoubled(block + 8) || !IsAlphaDoubled(block))
                        return false;
                }
                return true;
        }
        return false;
    }

    // eax is the number of mips the game skips for the texture quality setting
    static void SkipDoubledMip(SafetyHookContext& regs)
    {
        const auto& texture = *reinterpret_cast<const Texture*>(regs.esi);
        if (regs.eax != 0 || !texture.pixels || (texture.type & 0x1F) != 0 || texture.mips < 2)
            return;

        // The next mip of some small patterns, such as the scanlines of screens, is a different image
        const auto [smaller, larger] = std::minmax(texture.width, texture.height);
        if (smaller >= 8 && larger >= 256 && IsLargestMipDoubled(texture))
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
