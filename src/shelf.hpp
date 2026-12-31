#pragma once
#define NOMINMAX
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <windows.h>
#include <objbase.h>
#include <zstd.h>
#include "labels.hpp"

namespace shelf {
namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;
using u32 = uint32_t;
using u64 = uint64_t;
constexpr u32 chunk = 1024 * 1024;
constexpr u64 limit = 1024ULL * chunk;
constexpr size_t group = 10;
// Keep the compressed data on the same volume as the saves, including when
// Proton's "save games" is a link into the native Linux profile.
inline fs::path shelf_dir(const fs::path &root) { return root / L"save games" / L"Save Shelf"; }
constexpr auto request_name = L"hoi4_shelf_restore.txt";
inline void check(bool ok, const char *what) {
    if (!ok)
        throw std::runtime_error(what);
}
inline void log(const fs::path &dir, const std::string &msg) {
    std::ofstream(dir / "shelf.log", std::ios::app) << msg << '\n';
}
inline std::string utf8(const fs::path &name) {
    auto s = name.u8string();
    return {s.begin(), s.end()};
}
inline std::string guid() {
    GUID g;
    wchar_t buf[40]{};
    check(CoCreateGuid(&g) == S_OK && StringFromGUID2(g, buf, 40) == 39, "cannot create ID");
    return std::string(buf + 1, buf + 37);
}
struct NameLess {
    bool operator()(std::string_view a, std::string_view b) const {
        auto wide = [](std::string_view s) {
            return fs::path(std::u8string(s.begin(), s.end())).wstring();
        };
        auto x = wide(a), y = wide(b);
        auto result = CompareStringOrdinal(x.c_str(), -1, y.c_str(), -1, TRUE);
        check(result != 0, "filename comparison failed");
        return result == CSTR_LESS_THAN;
    }
};
inline bool same_name(std::string_view a, std::string_view b) {
    return !NameLess{}(a, b) && !NameLess{}(b, a);
}
// Deny sharing inside a wineserver and use byte-range locking across prefixes.
// Keep the acquired handle alive until the session or operation ends.
struct FileLock {
    HANDLE file = INVALID_HANDLE_VALUE;
    explicit FileLock(const fs::path &path, unsigned retries = 0) {
        for (;;) {
            file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                               FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            DWORD error = GetLastError();
            if (file != INVALID_HANDLE_VALUE) {
                OVERLAPPED ov{};
                if (LockFileEx(file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                               0, 1, 0, &ov))
                    return;
                error = GetLastError();
                CloseHandle(file);
                file = INVALID_HANDLE_VALUE;
            }
            check((error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION) && retries,
                  "session lock unavailable");
            --retries;
            Sleep(100);
        }
    }
    FileLock(const FileLock &) = delete;
    ~FileLock() { CloseHandle(file); }
};
inline bool safe_name(const std::string &s) {
    return s.size() > 5 && s.size() < 1024 && s.ends_with(".hoi4") &&
           s.find_first_of("/\\:<>|*?\"") == s.npos &&
           std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32; });
}
inline bool valid_id(const std::string &s) {
    if (s.size() != 36)
        return false;
    for (int i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-')
                return false;
        } else if (!std::isxdigit(static_cast<unsigned char>(s[i])))
            return false;
    }
    return true;
}
inline std::string campaign(const Bytes &bytes) {
    std::string_view s(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    std::string_view key;
    if (s.starts_with("HOI4txt"))
        key = "game_unique_id=\"";
    else if (s.starts_with("HOI4bin"))
        key = std::string_view("\x80\x3b\x01\x00\x0f\x00\x24\x00", 8);
    else
        return {};
    auto pos = s.find(key);
    if (pos == s.npos)
        return {};
    std::string id(s.substr(pos + key.size(), 36));
    return valid_id(id) ? id : "";
}
inline u32 crc(const void *data, size_t n, u32 previous = 0) {
    static const auto table = [] {
        std::array<u32, 256> t{};
        for (u32 i = 0; i < 256; i++) {
            u32 v = i;
            for (int j = 0; j < 8; j++)
                v = (v >> 1) ^ ((v & 1) ? 0xedb88320 : 0);
            t[i] = v;
        }
        return t;
    }();
    auto p = static_cast<const unsigned char *>(data);
    u32 v = ~previous;
    while (n--)
        v = (v >> 8) ^ table[(v ^ *p++) & 255];
    return ~v;
}
// Little-endian disk format for Windows x64. Offsets are derived from the checked lengths.
#pragma pack(push, 1)
struct Header {
    char magic[8] = {'H', '4', 'S', 'H', 'E', 'L', 'F', '1'};
    u64 size = 0;
    FILETIME time{};
    char name[1024]{};
    char game[37]{};
    char base[37]{};
    u64 ordinal = 0;
    u32 checksum = 0;
    u32 metadata = 0;
};
struct Part {
    u32 stored, checksum;
};
#pragma pack(pop)
inline u32 seal(Header h, const std::vector<Part> &parts) {
    h.metadata = 0;
    return crc(parts.data(), parts.size() * sizeof(Part), crc(&h, sizeof h));
}
inline void read_exact(std::istream &f, void *p, size_t n) {
    check(bool(f.read(static_cast<char *>(p), n)), "short read");
}
inline void write_exact(std::ostream &f, const void *p, size_t n) {
    check(bool(f.write(static_cast<const char *>(p), n)), "write failed (disk full?)");
}
struct Archive {
    fs::path path;
    Header h;
    std::vector<Part> parts;
    std::vector<u64> offsets;
    std::shared_ptr<Archive> base;
    bool hidden = false;
    Labels tags{};
    fs::path tag_path() const { return fs::path(path).replace_extension(".labels"); }
    void mark(Labels additions) {
        Labels updated{uint8_t(tags.before | additions.before), uint8_t(tags.after | additions.after)};
        if (updated.before != tags.before || updated.after != tags.after) {
            publish(tag_path(), &updated, sizeof updated);
            tags = updated;
        }
    }
    fs::path marker() const { return fs::path(path).replace_extension(".deleted"); }
    explicit Archive(fs::path p) : path(std::move(p)) {
        std::ifstream in(path, std::ios::binary);
        read_exact(in, &h, sizeof h);
        check(!memcmp(h.magic, "H4SHELF1", 8) && h.size && h.size <= limit, "bad shelf header");
        check(!h.name[1023] && !h.game[36] && !h.base[36] && safe_name(h.name) &&
                  (!*h.game || valid_id(h.game)) && (!*h.base || valid_id(h.base)),
              "invalid shelf metadata");
        parts.resize((h.size + chunk - 1) / chunk);
        read_exact(in, parts.data(), parts.size() * sizeof(Part));
        check(seal(h, parts) == h.metadata, "damaged index");
        u64 pos = sizeof h + parts.size() * sizeof(Part);
        for (auto part : parts) {
            check(part.stored && part.stored <= ZSTD_compressBound(chunk), "invalid chunk");
            offsets.push_back(pos);
            pos += part.stored;
        }
        check(pos == fs::file_size(path), "incomplete archive");
        if (std::string_view(h.name).starts_with("SS-")) {
            std::ifstream labels(tag_path(), std::ios::binary);
            Labels found{};
            if (labels.read(reinterpret_cast<char *>(&found), sizeof found) && labels.peek() == EOF)
                tags = found;
        }
        if (fs::exists(marker())) {
            std::ifstream f(marker(), std::ios::binary);
            u32 seal_value;
            read_exact(f, &seal_value, sizeof seal_value);
            check(seal_value == h.metadata && f.peek() == EOF, "invalid deletion marker");
            hidden = true;
        }
    }
    fs::path pending() const { return fs::path(path).replace_extension(".replacing"); }
    // Only a rename of the observed temporary file counts as an overwrite.
    // A restore or an unrelated copy with the same name must not retire a save.
    using Signature = std::array<DWORD, 8>;
    Signature identity(HANDLE handle) const {
        BY_HANDLE_FILE_INFORMATION info{};
        check(GetFileInformationByHandle(handle, &info) &&
                  !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
                  (info.nFileIndexHigh || info.nFileIndexLow),
              "missing replacement identity");
        return {h.metadata,
                info.dwVolumeSerialNumber,
                info.nFileIndexHigh,
                info.nFileIndexLow,
                info.nFileSizeHigh,
                info.nFileSizeLow,
                info.ftLastWriteTime.dwHighDateTime,
                info.ftLastWriteTime.dwLowDateTime};
    }
    void publish(const fs::path &dest, const void *bytes, DWORD size) const {
        auto tmp = dest;
        tmp += "." + guid() + ".tmp";
        auto file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_WRITE_THROUGH, nullptr);
        check(file != INVALID_HANDLE_VALUE, "cannot create save marker");
        DWORD n = 0;
        bool ok = WriteFile(file, bytes, size, &n, nullptr) && n == size && FlushFileBuffers(file);
        CloseHandle(file);
        if (!ok || !MoveFileExW(tmp.c_str(), dest.c_str(),
                                MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(tmp.c_str());
            throw std::runtime_error("cannot commit save marker");
        }
    }
    Signature temporary_id(const fs::path &temp) const {
        auto f = CreateFileW(temp.c_str(), FILE_READ_ATTRIBUTES,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        check(f != INVALID_HANDLE_VALUE, "cannot inspect temporary save");
        Signature info;
        try {
            info = identity(f);
        } catch (...) {
            CloseHandle(f);
            throw;
        }
        CloseHandle(f);
        return info;
    }
    void stage(const fs::path &temp) const {
        // The displayed name can change before the worker runs. Record the destination.
        auto info = temporary_id(temp);
        auto stem = temp.stem().wstring();
        check(stem.ends_with(L"_temp"), "not a temporary save");
        auto dest = utf8(fs::path(stem.substr(0, stem.size() - 5) + L".hoi4"));
        std::string bytes(reinterpret_cast<const char *>(info.data()), sizeof info);
        bytes += dest;
        publish(pending(), bytes.data(), DWORD(bytes.size()));
    }
    // Keep the .h4s path intact: a delta can still open it for dictionary blocks.
    void hide() {
        if (hidden)
            return;
        publish(marker(), &h.metadata, sizeof h.metadata);
        hidden = true;
        DeleteFileW(pending().c_str());
    }
    Bytes decode(size_t i) const {
        auto part = parts.at(i);
        std::ifstream in(path, std::ios::binary);
        in.seekg(offsets.at(i));
        Bytes src(part.stored), dst(std::min<u64>(chunk, h.size - i * chunk));
        read_exact(in, src.data(), src.size());
        Bytes dict;
        if (*h.base) {
            check(base && !*base->h.base && strcmp(base->h.game, h.game) == 0, "bad snapshot reference");
            if (i < base->parts.size())
                dict = base->decode(i);
        }
        std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> ctx(ZSTD_createDCtx(), ZSTD_freeDCtx);
        check(bool(ctx), "no decoder");
        auto n = ZSTD_decompress_usingDict(ctx.get(), dst.data(), dst.size(), src.data(), src.size(),
                                           dict.data(), dict.size());
        check(n == dst.size() && crc(dst.data(), n) == part.checksum, "damaged block");
        return dst;
    }
};
using Entry = std::shared_ptr<Archive>;
using Catalog = std::map<std::string, Entry>;
inline Catalog catalog(const fs::path &dir, bool *incomplete = nullptr) {
    Catalog c;
    for (auto &file : fs::directory_iterator(dir)) {
        auto p = file.path();
        if (p.extension() != ".h4s" || !valid_id(utf8(p.stem())) ||
            !fs::is_regular_file(file.symlink_status()))
            continue;
        try {
            c.emplace(utf8(p.stem()), std::make_shared<Archive>(p));
        } catch (const std::exception &e) {
            if (!incomplete)
                throw;
            *incomplete = true;
            log(dir, utf8(p.filename()) + " - " + e.what());
        }
    }
    std::erase_if(c, [&](const auto &pair) {
        auto &a = pair.second;
        if (*a->h.base) {
            auto it = c.find(a->h.base);
            if (it == c.end() || *it->second->h.base || strcmp(it->second->h.game, a->h.game) != 0) {
                check(incomplete != nullptr, "missing or invalid snapshot");
                *incomplete = true;
                log(dir, pair.first + " - missing or invalid snapshot");
                return true;
            }
            a->base = it->second;
        }
        return false;
    });
    return c;
}
inline fs::path module_dir(HMODULE mod) {
    wchar_t buf[32768];
    auto n = GetModuleFileNameW(mod, buf, 32768);
    check(n && n < 32768, "module path unavailable");
    return fs::path(buf).parent_path();
}
// A list option names any of its choices. The empty list is the default.
template <class Names> struct Choices : Names {
    unsigned bits = 0;
    bool has(typename Names::Choice choice) const { return bits >> choice & 1; }
    bool any() const { return bits; }
    void add(typename Names::Choice choice) { bits |= 1u << choice; }
};
#define SHELF_CHOICES(type, name, ...)                                                                 \
    struct type##Names {                                                                               \
        enum Choice { __VA_ARGS__ };                                                                   \
        static constexpr std::string_view names = #__VA_ARGS__;                                        \
    };                                                                                                 \
    using type = Choices<type##Names>;
#include "settings.inc"
struct Settings {
#define SHELF_OPTION(type, name, initial) type name = initial;
#define SHELF_CHOICES(type, name, ...) type name;
#define SHELF_TEXT(name, initial) std::string name = initial;
#include "settings.inc"
    LabelNames label_names;
};
Settings settings(const fs::path &plugins);
} // namespace shelf
