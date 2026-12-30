#pragma once
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace shelf {
// Compare assignments, not province borders (which move during normal combat).
struct FrontState {
    struct Assignment {
        std::string army, marshal, theater;
        std::set<std::string> orders;
        bool operator==(const Assignment &) const = default;
    };
    std::string player, campaign;
    // Header date as {year, month, day, hour}; unset when missing or malformed.
    std::optional<std::array<unsigned, 4>> date;
    std::map<std::string, Assignment> units;
};

namespace front_detail {
using View = std::string_view;
struct Invalid {};
// Resource-rights tables can contain unindented closing braces. Balance
// the country container instead of treating the first such brace as its end.
inline View country_block(View text, View player) {
    constexpr View section = "\ncountries={";
    auto pos = text.find(section);
    if (pos == View::npos)
        throw Invalid{};
    auto tag = "\n\t" + std::string(player) + "={";
    size_t start = View::npos;
    unsigned depth = 1;
    bool quoted = false;
    for (pos += section.size(); pos < text.size(); ++pos) {
        auto ch = text[pos];
        if (quoted && ch == '\\') {
            ++pos;
        } else if (ch == '"') {
            quoted = !quoted;
        } else if (!quoted && ch == '{') {
            if (depth == 1 && text.substr(pos + 1 - tag.size(), tag.size()) == tag)
                start = pos + 1;
            ++depth;
        } else if (!quoted && ch == '}') {
            if (!--depth)
                break;
            if (depth == 1 && start != View::npos)
                return text.substr(start, pos - start);
        }
    }
    throw Invalid{};
}
// Inside the theatre data, match the line format used by the game writer.
inline std::vector<View> fields(View scope, size_t depth, View key) {
    std::string indent = "\n" + std::string(depth, '\t');
    auto prefix = indent + std::string(key) + "=";
    std::vector<View> values;
    size_t pos = 0;
    while ((pos = scope.find(prefix, pos)) != View::npos) {
        auto begin = pos + prefix.size();
        pos = scope.find('\n', begin);
        if (pos == View::npos)
            throw Invalid{};
        auto value = scope.substr(begin, pos - begin);
        if (value.ends_with('\r'))
            value.remove_suffix(1);
        if (value == "{") {
            auto end = scope.find(indent + "}", pos);
            if (end == View::npos)
                throw Invalid{};
            value = scope.substr(pos, end - pos + 1);
            pos = end + indent.size() + 1;
            if (pos < scope.size() && scope[pos] != '\r' && scope[pos] != '\n')
                throw Invalid{};
        }
        values.push_back(value);
    }
    return values;
}
inline View one(View scope, size_t depth, View key) {
    auto values = fields(scope, depth, key);
    if (values.size() != 1 || values[0].empty())
        throw Invalid{};
    return values[0];
}
inline std::string quoted(View header, View key) {
    auto value = one(header, 0, key);
    if (value.size() <= 2 || value.front() != '"' || value.back() != '"')
        throw Invalid{};
    return std::string(value.substr(1, value.size() - 2));
}
inline bool number(View v) {
    return !v.empty() && v.size() <= 10 && v.find_first_not_of("0123456789") == View::npos;
}
// header date="Y.M.D.H"; any deviation yields no date so callers skip the comparison.
inline std::optional<std::array<unsigned, 4>> game_date(View header) {
    try {
        auto value = quoted(header, "date");
        std::array<unsigned, 4> parts{};
        size_t begin = 0;
        for (size_t i = 0; i < 4; ++i) {
            auto end = i == 3 ? value.size() : value.find('.', begin);
            if (end == std::string::npos || end == begin || end - begin > 5)
                return std::nullopt;
            auto part = View(value).substr(begin, end - begin);
            if (!number(part))
                return std::nullopt;
            parts[i] = static_cast<unsigned>(std::stoul(std::string(part)));
            begin = end + 1;
        }
        // The HOI4 calendar has no leap day: February is always 28 days.
        constexpr unsigned days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        if (parts[1] < 1 || parts[1] > 12 || parts[2] < 1 || parts[2] > days[parts[1] - 1] ||
            parts[3] > 24)
            return std::nullopt;
        return parts;
    } catch (const Invalid &) {
        return std::nullopt;
    }
}
// Both components identify the unit. Different unit pools can reuse a number.
inline std::string id(View value) {
    if (!value.starts_with("{ id=") || !value.ends_with(" }"))
        throw Invalid{};
    value.remove_prefix(5);
    value.remove_suffix(2);
    auto split = value.find(" type=");
    if (split == View::npos || !number(value.substr(0, split)) || !number(value.substr(split + 6)))
        throw Invalid{};
    return std::string(value);
}
inline void read_theatre(View block, FrontState &result) {
    for (auto u : fields(block, 4, "unit"))
        if (!result.units.try_emplace(id(u)).second)
            throw Invalid{};
    std::map<std::string, std::string> theaters, marshals;
    auto groups = [&](View key, auto &parents) {
        for (auto group : fields(block, 4, key)) {
            auto parent = id(one(group, 5, "id"));
            for (auto ref : fields(group, 5, "orders_group"))
                if (!parents.emplace(id(ref), parent).second)
                    throw Invalid{};
        }
    };
    groups("theater_group", theaters);
    groups("field_marshal_group", marshals);
    for (auto group : fields(block, 4, "orders_group")) {
        auto army = id(one(group, 5, "id"));
        for (auto member : fields(group, 5, "member")) {
            auto unit = result.units.find(id(one(member, 6, "unit")));
            if (unit == result.units.end())
                continue;
            auto &a = unit->second;
            if (!a.army.empty())
                throw Invalid{};
            a.army = army;
            a.marshal = marshals[army];
            a.theater = theaters[army];
        }
    }
    for (View key : {"orders_group", "field_marshal_group"}) {
        for (auto group : fields(block, 4, key)) {
            auto army = id(one(group, 5, "id"));
            for (auto order : fields(group, 5, "order_instance")) {
                if (fields(order, 6, "root_front").empty())
                    continue;
                auto instance = one(order, 6, "instance_id");
                if (!number(instance))
                    throw Invalid{};
                auto assignment = army + "/" + std::string(instance);
                for (auto ref : fields(order, 6, "scheduled_member")) {
                    auto unit = result.units.find(id(ref));
                    if (unit != result.units.end())
                        unit->second.orders.insert(assignment);
                }
            }
        }
    }
}
} // namespace front_detail

inline FrontState front_state(std::span<const unsigned char> raw) {
    if (raw.empty())
        return {};
    using namespace front_detail;
    View text(reinterpret_cast<const char *>(raw.data()), raw.size());
    if (!text.starts_with("HOI4txt\n") && !text.starts_with("HOI4txt\r\n"))
        return {};
    try {
        FrontState state;
        auto header = text.substr(0, 8192);
        state.player = quoted(header, "player");
        state.campaign = quoted(header, "game_unique_id");
        if (state.player.size() != 3 ||
            state.player.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") != View::npos ||
            state.campaign.size() != 36)
            return {};
        state.date = game_date(header);
        auto country = country_block(text, state.player);
        auto theatres = one(country, 2, "theatres");
        for (auto group : fields(theatres, 3, "theatre"))
            read_theatre(group, state);
        return state;
    } catch (const Invalid &) {
        return {};
    }
}
inline size_t front_changes(const FrontState &before, const FrontState &after) {
    if (before.player.empty() || before.player != after.player ||
        before.campaign.empty() || before.campaign != after.campaign)
        return 0;
    // Unknown dates are skipped; a rewind (load of an older save) is not a command.
    if (!before.date || !after.date || *after.date < *before.date)
        return 0;
    size_t changed = 0;
    for (const auto &[id, assignment] : before.units) {
        auto current = after.units.find(id);
        if (current != after.units.end() && current->second != assignment)
            ++changed;
    }
    return changed;
}
} // namespace shelf
