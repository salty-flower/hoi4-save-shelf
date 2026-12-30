#pragma once
#include "shelf.hpp"

namespace shelf {
// Follow one of the game's logs by complete lines.
class LogTail {
    uintmax_t offset = 0;
    std::string partial;

  public:
    // Calls reset() before reading again from the start of a truncated log.
    template <class Line, class Reset> void read(const fs::path &file, Line line, Reset reset) {
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        if (!in || in.tellg() < 0)
            return;
        auto end = uintmax_t(in.tellg());
        if (end < offset) {
            offset = 0;
            partial.clear();
            reset();
        }
        if (end == offset)
            return;
        in.seekg(offset);
        char buf[8192];
        while (offset < end && in) {
            in.read(buf, std::min<uintmax_t>(sizeof buf, end - offset));
            offset += in.gcount();
            for (std::streamsize i = 0; i < in.gcount(); ++i) {
                if (buf[i] == '\n') {
                    std::string_view row(partial);
                    if (row.ends_with('\r'))
                        row.remove_suffix(1);
                    line(row);
                    partial.clear();
                } else if (partial.size() < 4096)
                    partial += buf[i];
            }
        }
    }
};
} // namespace shelf
