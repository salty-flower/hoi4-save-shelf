#pragma once
#include "policy.hpp"
namespace shelf {
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE v) : h(v) {
        check(h && h != INVALID_HANDLE_VALUE, "file or process unavailable");
    }
    ~Handle() { CloseHandle(h); }
    Handle(const Handle &) = delete;
};
struct Temp {
    fs::path path;
    ~Temp() {
        if (!path.empty())
            DeleteFileW(path.c_str());
    }
    void commit(const fs::path &dest, FILETIME *stamp = nullptr) {
        Handle f(CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, 0, nullptr));
        if (stamp)
            check(SetFileTime(f.h, nullptr, nullptr, stamp), "cannot restore timestamp");
        check(FlushFileBuffers(f.h), "flush failed");
        check(MoveFileExW(path.c_str(), dest.c_str(), MOVEFILE_WRITE_THROUGH),
              "commit failed or destination exists");
        path.clear();
    }
};
template <class Input> void encode_stream(Input &src, const Entry &base, std::ostream &out) {
    auto h = src.h;
    if (base)
        strcpy(h.base, utf8(base->path.stem()).c_str());
    std::vector<Part> parts((h.size + chunk - 1) / chunk);
    write_exact(out, &h, sizeof h);
    write_exact(out, parts.data(), parts.size() * sizeof(Part));
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> ctx(ZSTD_createCCtx(), ZSTD_freeCCtx);
    check(bool(ctx), "no encoder");
    Bytes coded(ZSTD_compressBound(chunk));
    for (size_t i = 0; i < parts.size(); ++i) {
        auto bytes = src.read(i);
        Bytes dict;
        if (base && i < base->parts.size())
            dict = base->decode(i);
        auto n = ZSTD_compress_usingDict(ctx.get(), coded.data(), coded.size(), bytes.data(),
                                         bytes.size(), dict.data(), dict.size(), 6);
        check(!ZSTD_isError(n), "compression failure");
        write_exact(out, coded.data(), n);
        parts[i] = {u32(n), crc(bytes.data(), bytes.size())};
        h.checksum = crc(bytes.data(), bytes.size(), h.checksum);
    }
    h.metadata = seal(h, parts);
    out.seekp(0);
    write_exact(out, &h, sizeof h);
    write_exact(out, parts.data(), parts.size() * sizeof(Part));
}
} // namespace shelf
