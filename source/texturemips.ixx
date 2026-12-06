module;

#include <common.hxx>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>
#include <TextureMipList.hpp>

export module texturemips;

import common;

// Container-scoped mip skipping.
//
// List entries (MaxPayne3.FusionFix.TextureMipSkip.txt, one per line):
//   texture_name                                   skip that texture everywhere
//   container.wdr\texture_name                     skip it only inside that container
//   pc\levels\x.rpf\container.wdr\texture.dds      same, with the full path (only the container name is used)
//
// Textures carry only their short name when they are uploaded, so the container is
// identified through the game's own streaming tables: the streaming index of the
// resource being placed (hooked in PlaceResource) gives a slot whose name hash
// (joaat of the name without extension) is compared with the hash of the list entry.
namespace TextureMips
{

    constexpr const char* kPlaceResourcePattern = "55 8B EC 83 E4 F8 81 EC ? ? ? ? 8B 45 08 0F B7 40 08";
    constexpr const char* kInfoArrayPattern = "8D 34 8A 0F B6 4E 0B";
    constexpr ptrdiff_t   kInfoArrayOperandOffset = 0;
    constexpr const char* kModuleTablePattern = "8B 15 ? ? ? ? 8B 1C 8A";
    constexpr ptrdiff_t   kModuleTableOperandOffset = 0;
    constexpr const char* kHolderArrayPattern = "8B 3C 9D ? ? ? ? B9";
    constexpr ptrdiff_t   kHolderArrayOperandOffset = 0;
    constexpr const char* kQualityPattern = "83 EC 18 B8 02 00 00 00 2B 05 ? ? ? ? 89 44 24 0C 75 06 33 C0 83 C4 18 C3";
    constexpr const char* kUploadPattern = "E8 ? ? ? ? 83 C4 18 33 D2 89 44 24 ? 88 46 2E 84 C0 76";
    constexpr const char* kEntryPattern = "83 EC ? 53 55 56 8B F1 8A 46 2C 8A C8 80 E1 1F";

    // ================================================================ layout constants (this exe)
    constexpr unsigned kDrawableModuleId = 0xA;   // CDrawableStreamingLoader (vtable 0x11AEA34); others are texture dictionaries
    // module object:   +12 first slot (WORD), +44 elements, +48 slot flags (bit 7 = free), +56 element size
    // dictionary slot: element + 8   = name hash
    // drawable holder: holder  + 60  = name hash

    // Set to true to log the container hash and the skip decision of the first uploads of
    // listed textures to mipskip.log next to the plugin (useful when re-doing the patterns).
    constexpr bool kDebugLog = false;

    NameList list;
    const int* textureQuality = nullptr;
    std::array<SafetyHookMid, 3> uploadHooks;
    SafetyHookInline placeHook;

    uintptr_t infoArrayGlobal = 0, moduleTableGlobal = 0, holderArrayGlobal = 0;
    bool containerScopeAvailable = false;

    // Streaming index of the resource being placed on THIS thread (several streaming threads place in parallel).
    thread_local int currentStreamIndex = -1;

    static bool SafeRead(uintptr_t address, uintptr_t& value)
    {
        __try { value = *reinterpret_cast<const uintptr_t*>(address); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    static bool IsPlaceholder(const char* pattern)
    {
        return std::string_view(pattern).starts_with("PUT IN PATTERN");
    }

    // Resolves a global through an instruction that embeds its absolute address.
    static uintptr_t ResolveGlobal(const char* pattern, ptrdiff_t operandOffset)
    {
        if (IsPlaceholder(pattern)) return 0;
        auto found = hook::pattern(pattern);
        if (found.size() != 1) return 0;
        return *found.get_first<uintptr_t>(operandOffset);
    }

    // Slot -> module object and local index.
    static bool Locate(int index, uintptr_t& moduleId, uintptr_t& module, int& local)
    {
        uintptr_t infos = 0, modules = 0, row = 0, first = 0;
        if (index < 0 || !SafeRead(infoArrayGlobal, infos) || !SafeRead(moduleTableGlobal, modules) || !infos || !modules) return false;
        if (!SafeRead(infos + 12 * static_cast<uintptr_t>(index) + 8, row)) return false;
        moduleId = row >> 24;
        if (!SafeRead(modules + 4 * moduleId, module) || !module || !SafeRead(module + 12, first)) return false;
        local = index - static_cast<int>(first & 0xFFFF);
        return local >= 0;
    }

    static bool DictionaryHash(uintptr_t module, int local, unsigned& hash)
    {
        uintptr_t elements = 0, flags = 0, size = 0, used = 0, value = 0;
        if (!SafeRead(module + 44, elements) || !SafeRead(module + 48, flags) || !SafeRead(module + 56, size)) return false;
        if (elements < 0x10000 || flags < 0x10000 || size < 12 || size > 256) return false;
        if (!SafeRead(flags + local, used) || static_cast<int8_t>(used & 0xFF) < 0) return false;
        if (!SafeRead(elements + static_cast<uintptr_t>(local) * size + 8, value)) return false;
        hash = static_cast<unsigned>(value);
        return true;
    }

    static bool DrawableHash(int local, unsigned& hash)
    {
        uintptr_t holder = 0, value = 0;
        if (!SafeRead(holderArrayGlobal + 4 * static_cast<uintptr_t>(local), holder) || holder < 0x10000) return false;
        if (!SafeRead(holder + 60, value) || value == 0) return false;
        hash = static_cast<unsigned>(value);
        return true;
    }

    // Name hash of the container the streaming slot belongs to.
    static bool ContainerHash(int index, unsigned& hash)
    {
        uintptr_t moduleId = 0, module = 0;
        int local = 0;
        if (!Locate(index, moduleId, module, local)) return false;
        if (moduleId == kDrawableModuleId) return holderArrayGlobal && DrawableHash(local, hash);
        return DictionaryHash(module, local, hash);
    }

    char __stdcall PlaceResource(int request)
    {
        const int previous = currentStreamIndex;
        currentStreamIndex = *reinterpret_cast<const uint16_t*>(static_cast<uintptr_t>(request) + 8);
        const char result = placeHook.unsafe_stdcall<char>(request);   // older SafetyHook: placeHook.stdcall<char>(request)
        currentStreamIndex = previous;
        return result;
    }

    static void DebugLog(const char* name, unsigned container, bool haveContainer, bool hit, bool skip)
    {
        static std::atomic<int> budget{ 60 };
        if (budget.fetch_sub(1) <= 0) return;
        char line[200];
        if (haveContainer)
            sprintf_s(line, "tex=%s container=%08X match=%d skip=%d", name, container, hit ? 1 : 0, skip ? 1 : 0);
        else
            sprintf_s(line, "tex=%s container=none match=%d skip=%d", name, hit ? 1 : 0, skip ? 1 : 0);
        if (std::ofstream f(GetThisModulePath() / L"mipskip.log", std::ios::app); f) f << line << '\n';
    }

    void SelectMip(SafetyHookContext& regs)
    {
        // The three upload paths keep grcTexturePC in ESI and the native skip
        // count in EAX. The resource constructor has already relocated its name.
        const auto texture = reinterpret_cast<const uint8_t*>(regs.esi);
        const auto name = *reinterpret_cast<const char* const*>(texture + 24);
        if (!name) return;

        bool hit = list.Contains(name);
        unsigned container = 0;
        bool haveContainer = false;
        if (!hit && containerScopeAvailable && list.HasScoped(name))
        {
            haveContainer = ContainerHash(currentStreamIndex, container);
            hit = haveContainer && list.ContainsIn(name, container);
        }

        const bool skip = hit && CanSkip(*textureQuality, regs.eax, texture[44] & 0x1f, texture[45],
            *reinterpret_cast<const uint16_t*>(texture + 32),
            *reinterpret_cast<const uint16_t*>(texture + 34),
            *reinterpret_cast<const uint16_t*>(texture + 38));
        if constexpr (kDebugLog)
        {
            if (list.HasScoped(name)) DebugLog(name, container, haveContainer, hit, skip);
        }
        if (skip) regs.eax = 1;
        // Let the game advance the pixel pointer and reduce dimensions, pitch
        // and mip count together. It also records the skip for recreation.
    }

    // Container-scoped entries need the streaming tables; without them only bare names work.
    static void InstallContainerScope()
    {
        infoArrayGlobal   = ResolveGlobal(kInfoArrayPattern, kInfoArrayOperandOffset);
        moduleTableGlobal = ResolveGlobal(kModuleTablePattern, kModuleTableOperandOffset);
        holderArrayGlobal = ResolveGlobal(kHolderArrayPattern, kHolderArrayOperandOffset);
        if (!infoArrayGlobal || !moduleTableGlobal || !holderArrayGlobal || IsPlaceholder(kPlaceResourcePattern)) return;

        auto place = hook::pattern(kPlaceResourcePattern);
        if (place.size() != 1) return;
        placeHook = safetyhook::create_inline(place.get_first(), PlaceResource);
        containerScopeAvailable = static_cast<bool>(placeHook);
    }

    void Init()
    {
        const auto directory = GetThisModulePath();
        std::ifstream input(directory / L"MaxPayne3.FusionFix.TextureMipSkip.txt");
        list.Read(input);
        if (list.Empty()) return;

        auto quality = hook::pattern(kQualityPattern);
        auto uploads = hook::pattern(kUploadPattern);
        auto entries = hook::pattern(kEntryPattern);
        if (quality.size() != 1 || uploads.size() != uploadHooks.size() || entries.size() != 3)
        {
            return;
        }
        for (size_t i = 0; i < uploadHooks.size(); ++i)
        {
            const auto call = uploads.get(i).get<uint8_t>();
            const auto entry = entries.get(i).get<uint8_t>();
            if (injector::GetBranchDestination(call).as_int() != reinterpret_cast<uintptr_t>(quality.get_first())
                || call != entry + (i == 0 ? 0x5a : 0x50))
            {
                return;
            }
        }
        textureQuality = *quality.get_first<const int*>(10);

        InstallContainerScope();

        for (size_t i = 0; i < uploadHooks.size(); ++i)
        {
            uploadHooks[i] = safetyhook::create_mid(uploads.get(i).get<void>(5), SelectMip);
            if (!uploadHooks[i])
            {
                for (auto& installed : uploadHooks) installed.reset();
                containerScopeAvailable = false;
                placeHook.reset();
                return;
            }
        }
    }
}

class TextureMipSkip
{
public:
    TextureMipSkip()
    {
        FusionFix::onInitEventAsync() += TextureMips::Init;
    }
} TextureMipSkip;
