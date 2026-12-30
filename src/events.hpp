#pragma once
#include "log_tail.hpp"
#include <chrono>

namespace shelf {
class EventLog {
    LogTail tail;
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
        tail.read(
            file, [&](std::string_view row) { line(row, config); },
            [&] {
                reset_timeline = true;
                pending = 0;
                last_pulse = -1;
            });
    }
};
} // namespace shelf
