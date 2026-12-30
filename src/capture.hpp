#pragma once
#include "shelf.hpp"
#include <atomic>
#include <mutex>

namespace shelf {
// Keep a single body across the two PhysFS handles. Overlap, unusual write
// patterns and unavailable file identities all leave the file reader in charge.
class SaveCapture {
    struct Candidate {
        fs::path target;
        BY_HANDLE_FILE_INFORMATION info{};
        Bytes bytes;
    };
    static constexpr size_t maximum = 256 * chunk;
    std::mutex gate;
    std::atomic<void *> active{};
    std::atomic<bool> invalid{};
    DWORD owner{};
    fs::path temp;
    bool appending = false;
    Bytes body;
    BY_HANDLE_FILE_INFORMATION opened_file{}, first{};
    Candidate ready;

    static bool identify(const fs::path &p, BY_HANDLE_FILE_INFORMATION &info) {
        HANDLE f = CreateFileW(p.c_str(), FILE_READ_ATTRIBUTES,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (f == INVALID_HANDLE_VALUE)
            return false;
        bool ok = GetFileInformationByHandle(f, &info);
        CloseHandle(f);
        return ok &&
               !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
               (info.nFileIndexLow || info.nFileIndexHigh) && !info.nFileSizeHigh;
    }
    static bool same_file(const BY_HANDLE_FILE_INFORMATION &a, const BY_HANDLE_FILE_INFORMATION &b) {
        return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber && a.nFileIndexLow == b.nFileIndexLow &&
               a.nFileIndexHigh == b.nFileIndexHigh;
    }
    static bool same(const BY_HANDLE_FILE_INFORMATION &a, const BY_HANDLE_FILE_INFORMATION &b) {
        return same_file(a, b) && a.nFileSizeLow == b.nFileSizeLow && !b.nFileSizeHigh &&
               !CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime);
    }

  public:
    void opened(const fs::path &folder, const char *path, void *file, bool append) noexcept {
        try {
            std::string_view n(path ? path : "");
            if (!(n.starts_with("save games/") || n.starts_with("save games\\")) ||
                !n.ends_with("_temp.hoi4"))
                return;
            std::string name(n.substr(11));
            if (!safe_name(name))
                return;
            auto p = folder / fs::path(reinterpret_cast<const char8_t *>(name.c_str()));
            std::lock_guard lock(gate);
            BY_HANDLE_FILE_INFORMATION current{};
            if (active.exchange(nullptr) || !file || file == INVALID_HANDLE_VALUE ||
                (append &&
                 (temp != p || body.empty() || !identify(temp, current) || !same(first, current)))) {
                Bytes{}.swap(body);
                return;
            }
            if (!append) {
                ready = {};
                Bytes{}.swap(body);
                temp = std::move(p);
                // An async spool can defer file creation until after close.
                // In that case no early identity is available to bind the bytes.
                if (!identify(temp, opened_file) || opened_file.nFileSizeLow != 0)
                    return;
            }
            appending = append;
            invalid = false;
            owner = 0;
            active.store(file, std::memory_order_release);
        } catch (...) {
            invalid = true;
        }
    }

    void cancel(void *file) noexcept {
        if (file && file == active.load(std::memory_order_acquire))
            invalid = true;
    }
    void wrote(void *file, const void *buf, u64 requested, long long result) noexcept {
        if (!file || active.load(std::memory_order_acquire) != file ||
            invalid.load(std::memory_order_relaxed))
            return;
        try {
            std::unique_lock lock(gate, std::try_to_lock);
            if (!lock || active.load(std::memory_order_relaxed) != file ||
                (owner && owner != GetCurrentThreadId()) || result < 0 || u64(result) != requested ||
                requested > maximum - body.size() || (requested && !buf)) {
                invalid = true;
                return;
            }
            if (!requested)
                return;
            if (!owner)
                owner = GetCurrentThreadId();
            const auto *p = static_cast<const unsigned char *>(buf);
            if (requested > body.capacity() - body.size())
                body.reserve(std::min(maximum, std::max(body.size() + size_t(requested),
                                                        std::max(size_t(chunk), body.capacity() * 2))));
            body.insert(body.end(), p, p + requested);
        } catch (...) {
            invalid = true;
        }
    }
    void closed(void *file, int result) noexcept {
        if (!file || active.load() != file)
            return;
        try {
            std::lock_guard lock(gate);
            if (active.load() != file)
                return;
            active = nullptr;
            if (!result || invalid) {
                Bytes{}.swap(body);
                return;
            }
            if (!appending) {
                if (!identify(temp, first) || !same_file(first, opened_file) ||
                    first.nFileSizeLow != body.size())
                    Bytes{}.swap(body);
                return;
            }
            BY_HANDLE_FILE_INFORMATION info{};
            if (!identify(temp, info) || !same_file(first, info) || body.size() != info.nFileSizeLow) {
                Bytes{}.swap(body);
                return;
            }
            auto name = temp.filename().wstring();
            name.resize(name.size() - 10);
            ready = {temp.parent_path() / (name + L".hoi4"), info, std::move(body)};
            Bytes{}.swap(body);
        } catch (...) {
            invalid = true;
        }
    }
    Bytes take(const fs::path &path, const BY_HANDLE_FILE_INFORMATION &info) {
        std::lock_guard lock(gate);
        if (ready.target != path || !same(ready.info, info))
            return {};
        return std::move(ready.bytes);
    }
};
} // namespace shelf
