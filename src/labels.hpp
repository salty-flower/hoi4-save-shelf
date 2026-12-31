#pragma once
#include <cstdint>
#include <string>
#include <utility>

namespace shelf {
enum Event : uint8_t { war = 1, peace_start = 2, peace_end = 4, justify = 8, fronts = 16 };
struct LabelNames {
#define SHELF_LABEL(name, initial) std::string name = initial;
#include "settings.inc"
};
struct Labels {
    uint8_t before = 0, after = 0;
    std::string text(const LabelNames &names = {}) const {
        std::string out;
        auto add = [&](uint8_t mask, const std::string &side) {
            std::string events;
            for (auto [bit, name] : {std::pair(war, &names.war), std::pair(peace_start, &names.talks),
                                     std::pair(peace_end, &names.peace), std::pair(justify, &names.justify),
                                     std::pair(fronts, &names.fronts)})
                if (mask & bit)
                    events += (events.empty() ? "" : "-") + *name;
            if (!mask)
                return;
            auto part = side;
            for (size_t at = 0; (at = part.find("{events}", at)) != part.npos; at += events.size())
                part.replace(at, 8, events);
            out += (out.empty() ? "" : " ") + part;
        };
        add(after, names.after);
        add(before, names.before);
        return out;
    }
};
} // namespace shelf
