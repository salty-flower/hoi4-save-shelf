#pragma once
#include "codec.hpp"

namespace shelf {
// Holds the original open without write sharing from the first read to its removal.
struct Source {
    Handle file;
    Header h;
    SaveFormat format;
    explicit Source(const fs::path &p)
        : file(CreateFileW(p.c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT, nullptr)) {
        BY_HANDLE_FILE_INFORMATION info;
        check(GetFileInformationByHandle(file.h, &info) &&
                  !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
                  info.nNumberOfLinks == 1,
              "not a regular save");
        h.size = (u64(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
        check(h.size >= 8 && h.size <= limit, "save outside supported size range");
        h.time = info.ftLastWriteTime;
        auto name = utf8(p.filename());
        check(safe_name(name), "unsafe save name");
        strcpy(h.name, name.c_str());
        auto header = read(0, 8192);
        format = save_format(header);
        check(format != SaveFormat::unknown, "unknown save format");
        strcpy(h.game, campaign(header).c_str());
    }
    Bytes read(size_t i, size_t max = chunk) {
        LARGE_INTEGER pos{};
        pos.QuadPart = i * chunk;
        Bytes buf(std::min<u64>(max, h.size - i * chunk));
        DWORD got = 0;
        check(SetFilePointerEx(file.h, pos, nullptr, FILE_BEGIN) &&
                  ReadFile(file.h, buf.data(), DWORD(buf.size()), &got, nullptr) && got == buf.size(),
              "save read failed");
        return buf;
    }
    void retire() {
        FILE_DISPOSITION_INFO disposition{TRUE};
        check(SetFileInformationByHandle(file.h, FileDispositionInfo, &disposition, sizeof disposition),
              "cannot retire verified original");
    }
};
inline bool same(Source &src, const Entry &a) {
    if (src.h.size != a->h.size || CompareFileTime(&src.h.time, &a->h.time))
        return false;
    for (size_t i = 0; i < a->parts.size(); ++i)
        if (src.read(i) != a->decode(i))
            return false;
    return true;
}
} // namespace shelf
