#pragma once
#include <cstdint>
#include <string>

namespace shelf {
enum Event : uint8_t { war = 1, peace_start = 2, peace_end = 4, justify = 8, fronts = 16 };
struct Labels {
    uint8_t before = 0, after = 0;
    std::string prefix() const {
        std::string out;
        auto add = [&](uint8_t mask, const char *side) {
            if (!mask)
                return;
            out += side;
            if (mask & war)
                out += "-War";
            if (mask & peace_start)
                out += "-Talks";
            if (mask & peace_end)
                out += "-Peace";
            if (mask & justify)
                out += "-Goal";
            if (mask & fronts)
                out += "-Front";
            out += " ";
        };
        add(after, "After");
        add(before, "Before");
        return out;
    }
};
} // namespace shelf
