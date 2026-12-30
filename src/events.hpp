#pragma once
#include "shelf.hpp"
#include <chrono>

namespace shelf {
class EventLog {
    uintmax_t offset = 0;
    std::string partial;
    int64_t last_pulse = -1;
    static int64_t day(std::string_view line) {
        auto p = line.find("][");
        if (p == line.npos)
            return -1;
        unsigned y, m, d;
        if (std::sscanf(std::string(line.substr(p + 2, 16)).c_str(), "%4u.%2u.%2u", &y, &m, &d) != 3 ||
            m < 1 || m > 12 || d < 1 || d > 31)
            return -1;
        // HOI4's simulation uses calendar years without leap days.
        static constexpr int prior[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
        return int64_t(y) * 365 + prior[m - 1] + d;
    }

  public:
    uint8_t pending = 0;
    bool reset_timeline = false;
    void line(std::string_view row, const Settings &config) {
        if (row.ends_with('\r'))
            row.remove_suffix(1);
        if (row.find("Launching SINGLEPLAYER-game") != row.npos) {
            pending = 0;
            reset_timeline = true;
            last_pulse = -1;
        }
        auto p = row.find("SHELF_EVENT:");
        if (p == row.npos)
            return;
        auto kind = row.substr(p + 12);
        if (kind == "war" && config.mark_war)
            pending |= war;
        if (kind == "peace_start" && config.mark_peace)
            pending |= peace_start;
        if (kind == "peace_end" && config.mark_peace)
            pending |= peace_end;
        if (kind == "justify" && config.mark_justification) {
            auto now = day(row);
            if (now < 0 || last_pulse < 0 || now < last_pulse || now > last_pulse + 1)
                pending |= justify;
            last_pulse = now;
        }
    }
    void read(const fs::path &file, const Settings &config) {
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        if (!in || in.tellg() < 0)
            return;
        auto end = uintmax_t(in.tellg());
        if (end < offset) {
            offset = 0;
            reset_timeline = true;
            pending = 0;
            last_pulse = -1;
            partial.clear();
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
                    line(partial, config);
                    partial.clear();
                } else if (partial.size() < 4096)
                    partial += buf[i];
            }
        }
    }
};
} // namespace shelf
