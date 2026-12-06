#pragma once

#include <istream>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace TextureMips
{
    inline unsigned char NameLower(unsigned char c)
    {
        return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
    }

    inline std::string NormalizePath(std::string_view path)
    {
        std::string normalized;
        normalized.reserve(path.size());
        for (const char c : path)
        {
            if (c == '\\') normalized.push_back('/');
            else normalized.push_back(static_cast<char>(NameLower(static_cast<unsigned char>(c))));
        }
        if (normalized.compare(0, 6, "pack:/") == 0) normalized.erase(0, 6);
        while (!normalized.empty() && normalized.front() == '/') normalized.erase(normalized.begin());
        if (normalized.size() >= 4 && normalized.compare(normalized.size() - 4, 4, ".dds") == 0)
            normalized.resize(normalized.size() - 4);
        return normalized;
    }

    inline std::string_view TextureName(std::string_view name)
    {
        const auto slash = name.find_last_of("/\\");
        if (slash != std::string_view::npos) name.remove_prefix(slash + 1);
        if (name.size() >= 4)
        {
            const auto suffix = name.substr(name.size() - 4);
            if (suffix[0] == '.' && NameLower(suffix[1]) == 'd'
                && NameLower(suffix[2]) == 'd' && NameLower(suffix[3]) == 's')
                name.remove_suffix(4);
        }
        return name;
    }

    // Drops the "pc/" platform folder so "pc/levels/x.rpf/y.wdr" and "levels/x.rpf/y.wdr" compare equal.
    inline std::string NormalizeContainer(std::string_view path)
    {
        auto normalized = NormalizePath(path);
        if (normalized.compare(0, 3, "pc/") == 0) normalized.erase(0, 3);
        while (!normalized.empty() && normalized.back() == '/') normalized.pop_back();
        return normalized;
    }

    // True when `suffix` is a whole-segment tail of `path` ("a/b/c.wdr" ends with "b/c.wdr", not "/c.wdr" fragments like "xc.wdr").
    inline bool EndsWithPath(std::string_view path, std::string_view suffix)
    {
        if (suffix.empty() || path.size() < suffix.size()) return false;
        if (path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0) return false;
        return path.size() == suffix.size() || path[path.size() - suffix.size() - 1] == '/';
    }

    // RAGE-style name hash (lowercase, backslash == slash).
    inline unsigned Joaat(std::string_view s)
    {
        unsigned h = 0;
        for (unsigned char c : s)
        {
            if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + 32);
            else if (c == '\\') c = '/';
            h += c; h += h << 10; h ^= h >> 6;
        }
        h += h << 3; h ^= h >> 11; h += h << 15;
        return h;
    }

    // "a/b/c.rpf/pof6_shell.wdr" -> "pof6_shell"
    inline std::string_view ContainerStem(std::string_view path)
    {
        const auto slash = path.find_last_of("/\\");
        if (slash != std::string_view::npos) path.remove_prefix(slash + 1);
        const auto dot = path.find_last_of('.');
        if (dot != std::string_view::npos && dot > 0) path.remove_suffix(path.size() - dot);
        return path;
    }

    struct NameLess
    {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const
        {
            const auto length = a.size() < b.size() ? a.size() : b.size();
            for (size_t i = 0; i < length; ++i)
            {
                const auto left = NameLower(static_cast<unsigned char>(a[i]));
                const auto right = NameLower(static_cast<unsigned char>(b[i]));
                if (left != right) return left < right;
            }
            return a.size() < b.size();
        }
    };

    // Immutable after startup: textures can be loaded by several streaming threads.
    class NameList
    {
        std::set<std::string, NameLess> names;
        std::set<std::string, NameLess> paths;
        // texture name -> container path tails ("pof6_shell.wdr", "int_polic_f6.rpf/pof6_shell.wdr", ...)
        std::map<std::string, std::vector<std::string>, NameLess> scoped;
        // texture name -> hashes of the container's last segment (stem and "stem.ext")
        std::map<std::string, std::vector<unsigned>, NameLess> scopedHashes;
    public:
        void Read(std::istream& input)
        {
            names.clear();
            paths.clear();
            scoped.clear();
            scopedHashes.clear();
            std::string line;
            bool first = true;
            while (std::getline(input, line))
            {
                if (first && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
                first = false;
                const auto comment = line.find_first_of("#;");
                if (comment != std::string::npos) line.erase(comment);
                const auto start = line.find_first_not_of(" \t\r\n");
                if (start == std::string::npos) continue;
                const auto end = line.find_last_not_of(" \t\r\n");
                const std::string_view entry(line.data() + start, end - start + 1);
                if (entry.find_first_of("/\\") != std::string_view::npos)
                {
                    auto path = NormalizePath(entry);
                    if (path.empty()) continue;
                    // "<container...>/<texture>": remember it as a scoped entry too, because
                    // dictionary textures only expose their short name at upload time.
                    const auto slash = path.find_last_of('/');
                    if (slash != std::string::npos)
                    {
                        auto container = NormalizeContainer(std::string_view(path).substr(0, slash));
                        const auto texture = path.substr(slash + 1);
                        if (!container.empty() && !texture.empty())
                        {
                            const auto last = container.find_last_of('/');
                            const std::string_view leaf = last == std::string::npos
                                ? std::string_view(container) : std::string_view(container).substr(last + 1);
                            auto& hashes = scopedHashes[texture];
                            hashes.push_back(Joaat(ContainerStem(leaf)));
                            hashes.push_back(Joaat(leaf));
                            scoped[texture].push_back(std::move(container));
                        }
                    }
                    paths.emplace(std::move(path));
                }
                else
                {
                    const auto name = TextureName(entry);
                    if (!name.empty()) names.emplace(name);
                }
            }
        }
        bool Empty() const { return names.empty() && paths.empty() && scoped.empty(); }
        // True when some entry restricts this texture to a container.
        bool HasScoped(std::string_view resourceName) const { return scoped.find(TextureName(resourceName)) != scoped.end(); }
        // Container identified by the game's own name hash (no string needed).
        bool ContainsIn(std::string_view resourceName, unsigned containerHash) const
        {
            const auto entry = scopedHashes.find(TextureName(resourceName));
            if (entry == scopedHashes.end()) return false;
            for (const auto hash : entry->second) if (hash == containerHash) return true;
            return false;
        }
        // resourceName: the texture's own name (short name for dictionary textures, full path for loose ones).
        // container:    name/path of the resource being placed right now (e.g. "pof6_shell.wdr"), may be empty.
        bool Contains(std::string_view resourceName, std::string_view container = {}) const
        {
            if (resourceName.find_first_of("/\\") != std::string_view::npos
                && paths.find(NormalizePath(resourceName)) != paths.end())
                return true;
            const auto texture = TextureName(resourceName);
            if (names.find(texture) != names.end()) return true;
            if (container.empty() || scoped.empty()) return false;
            const auto entry = scoped.find(texture);
            if (entry == scoped.end()) return false;
            const auto path = NormalizeContainer(container);
            for (const auto& tail : entry->second)
                if (EndsWithPath(path, tail)) return true;
            return false;
        }
    };

    inline bool CanSkip(int quality, unsigned nativeSkip, unsigned type, unsigned mips,
        unsigned width, unsigned height, unsigned stride)
    {
        // Type 0 is an ordinary 2D texture. Keep cube/volume textures, single-level
        // textures and the final compression block on the game's original path.
        return quality == 2 && nativeSkip == 0 && type == 0 && mips > 1
            && width >= 8 && height >= 8 && stride >= 2;
    }
}
