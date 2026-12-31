#pragma once
#include "codec.hpp"
#include "autosaves.hpp"
#include "capture.hpp"
#include "events.hpp"
#include "front.hpp"
#include "source.hpp"
#include <sstream>

namespace shelf {
inline std::wstring lower(std::wstring stem) {
    for (auto &ch : stem)
        if (ch >= L'A' && ch <= L'Z')
            ch += L'a' - L'A';
    return stem;
}
// The one slot the plugin itself asks the game to write.
inline bool own_slot(const std::wstring &stem) { return lower(stem) == L"shelf_auto"; }
inline bool autosave(std::wstring stem) {
    stem = lower(std::move(stem));
    if (stem == L"autosave" || stem == L"oldautosave" || stem == L"olderautosave")
        return true;
    constexpr std::wstring_view prefix = L"autosave_";
    return stem.starts_with(prefix) && stem.size() > prefix.size() &&
           stem.find_first_not_of(L"0123456789", prefix.size()) == stem.npos;
}
inline u64 ticks(FILETIME t) { return (u64(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

// Only accept complete local saves. PHYSFS_close can precede the game's
// final checksum append, including with the accelerator's async spool.
inline bool finalized(const Bytes &bytes) {
    if (bytes.size() < 64)
        return false;
    std::string_view s(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    while (s.ends_with('\n') || s.ends_with('\r'))
        s.remove_suffix(1);
    if (s.size() < 44)
        return false;
    if (s.starts_with("HOI4txt")) {
        if (!s.ends_with('"'))
            return false;
        s.remove_suffix(1);
        if (!s.substr(0, s.size() - 32).ends_with("checksum=\""))
            return false;
    } else if (!s.starts_with("HOI4bin") ||
               !s.substr(0, s.size() - 32)
                    .ends_with(std::string_view("\x79\x01\x01\x00\x0f\x00\x20\x00", 8))) {
        return false;
    }
    return s.substr(s.size() - 32).find_first_not_of("0123456789abcdefABCDEF") == s.npos;
}
// Stable version name from the normalized slot, size, write time and last 40 bytes.
// Shared by full captures and the exit-time tail probe, so both yield identical keys.
inline std::string version_name(const fs::path &p, u64 size, FILETIME stamp, const unsigned char *tail) {
    auto stem = p.stem().wstring();
    // Rotation may move the same file to a different numbered slot.
    bool rotating = autosave(stem);
    if (rotating)
        stem = L"autosave";
    if (stem.size() > 72) {
        stem.resize(72);
        if (stem.back() >= 0xd800 && stem.back() <= 0xdbff)
            stem.pop_back();
    }
    auto original = rotating ? utf8(stem) + ".hoi4" : utf8(p.filename());
    char id[64];
    SYSTEMTIME time{};
    check(FileTimeToSystemTime(&stamp, &time), "invalid save timestamp");
    auto hash = crc(tail, 40, crc(original.data(), original.size()));
    hash = crc(&size, sizeof size, hash);
    std::snprintf(id, sizeof id, "%04u%02u%02u-%02u%02u%02u-%08x", time.wYear, time.wMonth, time.wDay,
                  time.wHour, time.wMinute, time.wSecond, crc(&stamp, sizeof stamp, hash));
    auto name = "SS-" + utf8(stem) + "-" + id + ".hoi4";
    check(safe_name(name), "unsupported version name");
    return name;
}
struct MemorySave {
    Header h;
    Bytes raw;
    std::span<const unsigned char> read(size_t i) const {
        auto offset = i * chunk;
        return std::span<const unsigned char>(raw).subspan(offset,
                                                           std::min(chunk_size(), raw.size() - offset));
    }
    static constexpr size_t chunk_size() { return chunk; }
    void init(const fs::path &p, FILETIME stamp) {
        check(finalized(raw), "missing complete save footer");
        auto header = Bytes(raw.begin(), raw.begin() + std::min<size_t>(8192, raw.size()));
        auto game = campaign(header);
        check(valid_id(game), "missing campaign ID");
        strcpy(h.game, game.c_str());
        h.size = raw.size();
        h.time = stamp;
        auto name = version_name(p, h.size, stamp, raw.data() + raw.size() - 40);
        strcpy(h.name, name.c_str());
    }
};
inline MemorySave read_save(const fs::path &p, SaveCapture *stream = nullptr) {
    // No write or delete access, and never block the game's atomic rename.
    Handle f(CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE | FILE_SHARE_WRITE,
                         nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{}, after{};
    check(GetFileInformationByHandle(f.h, &info) &&
              !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
              !info.nFileSizeHigh && info.nFileSizeLow >= 64 && info.nFileSizeLow <= limit,
          "unsupported save");
    MemorySave capture;
    if (stream)
        capture.raw = stream->take(p, info);
    bool hit = capture.raw.size() == info.nFileSizeLow;
    capture.raw.resize(info.nFileSizeLow);
    // Identity and footer checks cannot detect an in-place change in the body.
    // Compare every block, switching to the published bytes at the first difference.
    Bytes scratch(hit ? std::min(chunk, u32(info.nFileSizeLow)) : 0);
    for (size_t at = 0; at < capture.raw.size();) {
        DWORD n = DWORD(std::min<size_t>(chunk, capture.raw.size() - at));
        DWORD got{};
        auto *dst = capture.raw.data() + at;
        check(ReadFile(f.h, hit ? scratch.data() : dst, n, &got, nullptr) && got == n, "short save read");
        if (hit && std::memcmp(dst, scratch.data(), n)) {
            std::memcpy(dst, scratch.data(), n);
            hit = false;
        }
        at += n;
    }
    check(GetFileInformationByHandle(f.h, &after) && !after.nFileSizeHigh &&
              after.nFileSizeLow == info.nFileSizeLow &&
              ticks(info.ftLastWriteTime) == ticks(after.ftLastWriteTime),
          "save changed during capture");
    capture.init(p, info.ftLastWriteTime);
    if (hit)
        log(p.parent_path() / L"Save Shelf", "Stream hit " + utf8(p.filename()));
    return capture;
}
// Reads only the last 40 bytes and checks the handle metadata before and after.
// Returns the version name a full read would produce, or empty on any doubt.
inline std::string tail_name(const fs::path &p) {
    try {
        Handle f(CreateFileW(p.c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_DELETE | FILE_SHARE_WRITE, nullptr,
                             OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        BY_HANDLE_FILE_INFORMATION info{}, after{};
        if (!GetFileInformationByHandle(f.h, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            info.nFileSizeHigh || info.nFileSizeLow < 64 || info.nFileSizeLow > limit)
            return {};
        unsigned char tail[40];
        LARGE_INTEGER pos{};
        pos.QuadPart = static_cast<LONGLONG>(info.nFileSizeLow) - 40;
        DWORD got = 0;
        if (!SetFilePointerEx(f.h, pos, nullptr, FILE_BEGIN) ||
            !ReadFile(f.h, tail, sizeof tail, &got, nullptr) || got != sizeof tail ||
            !GetFileInformationByHandle(f.h, &after) || after.nFileSizeHigh ||
            after.nFileSizeLow != info.nFileSizeLow ||
            ticks(after.ftLastWriteTime) != ticks(info.ftLastWriteTime))
            return {};
        return version_name(p, info.nFileSizeLow, info.ftLastWriteTime, tail);
    } catch (const std::exception &) {
        return {};
    }
}
inline std::string packed(MemorySave &src, const Entry &base) {
    std::ostringstream out(std::ios::binary);
    encode_stream(src, base, out);
    check(bool(out), "history encoding failed");
    return std::move(out).str();
}
inline Entry publish_version(MemorySave &src, const fs::path &dir, SnapshotPolicy &policy) {
    auto format = save_format(src.raw);
    auto [base, ordinal] = policy.plan(src.h.game, format);
    if (base && fs::exists(base->marker()))
        base.reset();
    src.h.ordinal = ordinal;
    std::string bytes = packed(src, nullptr);
    if (base) {
        auto delta = packed(src, base);
        if (worthwhile_delta(bytes.size(), delta.size()))
            bytes = std::move(delta);
        else
            base.reset();
    }
    check(fs::space(dir).available >= bytes.size() + 64 * chunk, "not enough space for history");
    auto id = guid();
    Temp tmp{dir / (id + ".full.tmp")};
    {
        std::ofstream out(tmp.path, std::ios::binary);
        write_exact(out, bytes.data(), bytes.size());
        out.close();
        check(bool(out), "history close failed");
    }
    auto saved = std::make_shared<Archive>(tmp.path);
    saved->base = base;
    check(saved->h.size == src.raw.size(), "history size mismatch");
    for (size_t i = 0; i < saved->parts.size(); ++i) {
        auto block = saved->decode(i);
        auto raw = src.read(i);
        check(std::equal(block.begin(), block.end(), raw.begin(), raw.end()),
              "history round trip failed");
    }
    auto target = dir / (id + ".h4s");
    tmp.commit(target);
    saved->path = target;
    policy.accept(saved, format);
    return saved;
}

struct History {
    fs::path dir;
    Settings config;
    SnapshotPolicy policy;
    EventLog events;
    AutoSaves *triggers = nullptr;
    Entry previous;
    FrontState last_front;
    std::map<std::string, Entry> recorded;
    // Exact file times. MinGW's last_write_time has whole seconds only.
    std::map<fs::path, u64> seen;
    std::map<fs::path, std::pair<u64, unsigned>> failures;
    std::map<std::string, u64> captured;

    History(const fs::path &folder, Settings options, const Catalog &entries)
        : dir(folder), config(options), policy(entries) {
        for (auto &[id, a] : entries) {
            if (!std::string_view(a->h.name).starts_with("SS-"))
                continue;
            recorded.emplace(a->h.name, a);
        }
    }
    Entry append(MemorySave &input, bool prior = false) {
        auto key = std::string(input.h.name);
        if (auto it = recorded.find(key); it != recorded.end()) {
            if (prior && !previous && !it->second->hidden && !fs::exists(it->second->marker())) {
                previous = it->second;
                if (config.mark_fronts)
                    last_front = front_state(input.raw);
            }
            return {};
        }
        auto saved = publish_version(input, dir, policy);
        recorded.emplace(key, saved);
        log(dir, "History " + key);
        if (triggers && key.starts_with("SS-shelf_auto-")) {
            try {
                if (auto why = triggers->take(ticks(input.h.time)); why.before || why.after)
                    saved->mark(why);
            } catch (const std::exception &e) {
                log(dir, std::string("Label failed: ") + e.what());
            }
        }
        if (prior && previous)
            return saved;
        auto current = config.mark_fronts ? front_state(input.raw) : FrontState{};
        if (!prior) {
            auto flags = events.pending;
            if (config.mark_fronts && front_changes(last_front, current) >= config.front_threshold)
                flags |= fronts;
            if (flags) {
                try {
                    if (previous && !previous->hidden && !fs::exists(previous->marker()) &&
                        !strcmp(previous->h.game, saved->h.game))
                        previous->mark({flags, 0});
                    saved->mark({0, flags});
                    log(dir, "Event " + saved->tags.text() + " " + saved->h.name);
                } catch (const std::exception &e) {
                    log(dir, std::string("Label failed: ") + e.what());
                }
            }
            events.pending = 0;
        }
        previous = saved;
        last_front = std::move(current);
        return saved;
    }
    // The game writes via *_temp.hoi4 and publishes a fully finalized file by rename.
    // A fresh worker can also run this scan once after a clean exit.
    template <class Notify>
    void scan(u64 since, Notify notify, bool final_scan = false, SaveCapture *stream = nullptr) {
        auto saves = dir.parent_path();
        std::vector<std::pair<u64, fs::path>> changed;
        for (auto &entry : fs::directory_iterator(saves)) {
            auto p = entry.path();
            if (p.extension() != ".hoi4" || p.stem().wstring().ends_with(L"_temp") ||
                !fs::is_regular_file(entry.symlink_status()))
                continue;
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &data))
                continue;
            auto stamp = ticks(data.ftLastWriteTime);
            if (auto it = seen.find(p); it != seen.end() && it->second == stamp)
                continue;
            changed.emplace_back(stamp, p);
        }
        std::sort(changed.begin(), changed.end());
        for (auto &[stamp, p] : changed) {
            try {
                WIN32_FILE_ATTRIBUTE_DATA data{};
                if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &data))
                    continue;
                if (ticks(data.ftLastWriteTime) >= since) {
                    // Exit scan: an already recorded exact version needs no full read.
                    // Any probe doubt falls through to the normal capture path.
                    if (final_scan) {
                        auto key = tail_name(p);
                        if (!key.empty() && recorded.contains(key)) {
                            failures.erase(p);
                            captured[utf8(p.filename())] = ticks(data.ftLastWriteTime);
                            seen[p] = stamp;
                            continue;
                        }
                    }
                    auto input = read_save(p, stream);
                    auto saved = append(input);
                    if (saved)
                        notify(saved);
                    captured[utf8(p.filename())] = ticks(input.h.time);
                }
                failures.erase(p);
                seen[p] = stamp;
            } catch (const std::exception &e) {
                auto &[failed_stamp, attempts] = failures[p];
                if (failed_stamp != stamp) {
                    failed_stamp = stamp;
                    attempts = 0;
                }
                if (final_scan || ++attempts >= 3) {
                    log(dir, "History skipped " + utf8(p.filename()) + " - " + e.what());
                    seen[p] = stamp;
                    failures.erase(p);
                }
            }
        }
    }
};
} // namespace shelf
