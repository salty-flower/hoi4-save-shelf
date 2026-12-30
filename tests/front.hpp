#pragma once
#include <front.hpp>
#include <array>
#include <stdexcept>

// Synthetic excerpts in the game's tab-indented text format.
inline void front_tests() {
    using namespace shelf;
    auto fixture = [](int army, int theater, int plan, int destination, int extra, int foreign,
                       std::string date = "1936.1.2.10") {
        auto country = [](int army, int theater, int plan, int destination, int extra) {
            auto id = [](int n, int type) {
                return "{ id=" + std::to_string(n) + " type=" + std::to_string(type) + " }\n";
            };
            return std::string("\n\t\tname=\"a } brace\"\n\t\ttheatres={\n\t\t\ttheatre={\n") +
                   "\t\t\t\torders_group={\n\t\t\t\t\tid=" + id(army, 53) +
                   "\t\t\t\t\tmember={\n\t\t\t\t\t\tunit=" + id(9, 51) + "\t\t\t\t\t}\n" +
                   "\t\t\t\t\tmember={\n\t\t\t\t\t\tunit=" + id(9, 4713) + "\t\t\t\t\t}\n" +
                   "\t\t\t\t\torder_instance={\n\t\t\t\t\t\tinstance_id=" + std::to_string(plan) +
                   "\n\t\t\t\t\t\troot_front=" + id(destination, 66) +
                   "\t\t\t\t\t\tscheduled_member=" + id(9, 51) + "\t\t\t\t\t}\n\t\t\t\t}\n" +
                   "\t\t\t\ttheater_group={\n\t\t\t\t\tid=" + id(theater, 68) +
                   "\t\t\t\t\torders_group=" + id(army, 53) + "\t\t\t\t}\n" +
                   "\t\t\t\tunit=" + id(9, 51) + "\t\t\t\tunit=" + id(9, 4713) +
                   "\t\t\t\tunit=" + id(extra, 51) + "\t\t\t}\n\t\t}\n\t}\n";
        };
        return std::string("HOI4txt\r\nplayer=\"AAA\"\r\ngame_unique_id=\"12345678-1234-1234-1234-123456789012\"\r\n") +
               (date.empty() ? "" : "date=\"" + date + "\"\r\n") +
               "countries={\n\tBBB={" + country(foreign, 44, 4, 5, 8) +
               "\tAAA={" + country(army, theater, plan, destination, extra) + "}\n";
    };
    auto read = [](const std::string &s) {
        return front_state({reinterpret_cast<const unsigned char *>(s.data()), s.size()});
    };
    auto raw = fixture(1, 2, 3, 4, 5, 6);
    auto before = read(raw);
    auto expect = [&](const FrontState &after, size_t changes) {
        if (front_changes(before, after) != changes || front_changes(after, before) != changes)
            throw std::runtime_error("unexpected front assignment count");
    };
    expect(read(fixture(1, 2, 3, 7, 8, 9)), 0); // border, new unit and AI change
    expect(read(fixture(1, 2, 4, 4, 5, 6)), 1);
    expect(read(fixture(1, 3, 3, 4, 5, 6)), 2);
    expect(read(fixture(2, 3, 4, 4, 5, 6)), 2); // simultaneous changes count once
    auto reassigned = raw;
    reassigned.insert(reassigned.rfind("\t\t\t\ttheater_group="),
                      "\t\t\t\tfield_marshal_group={\n\t\t\t\t\tid={ id=32 type=53 }\n"
                      "\t\t\t\t\torders_group={ id=1 type=53 }\n\t\t\t\t}\n");
    expect(read(reassigned), 2);
    auto changed = fixture(2, 3, 4, 4, 5, 6);
    expect(read(changed.substr(0, changed.size() - 12)), 0);
    expect(read(std::string(changed).replace(0, 7, "HOI4bin")), 0);
    expect(read(std::string(changed).replace(changed.find("12345678"), 1, "9")), 0);
    expect(read(std::string(changed).replace(changed.find("AAA"), 3, "BBB")), 0);

    // Clock gating: a later save counts, an earlier one (loaded back) does not.
    auto clock = [&](const char *a, const char *b, size_t forward, size_t backward) {
        auto first = read(fixture(1, 2, 3, 4, 5, 6, a));
        auto second = read(fixture(2, 3, 4, 4, 5, 6, b));
        if (front_changes(first, second) != forward || front_changes(second, first) != backward)
            throw std::runtime_error(std::string("unexpected front clock result ") + a + " -> " + b);
    };
    clock("1936.1.2.10", "1936.1.2.10", 2, 2); // same hour still detects a pause-time reorder
    clock("1936.1.2.10", "1936.1.2.11", 2, 0);
    clock("1936.1.2.10", "1936.1.3.1", 2, 0);
    clock("1936.2.1.1", "1936.1.30.24", 0, 2);
    clock("1936.12.31.24", "1937.1.1.1", 2, 0);
    clock("1936.2.28.24", "1936.3.1.1", 2, 0); // valid calendar edges
    clock("1936.4.30.1", "1936.5.31.1", 2, 0);
    clock("1936.1.2.9","1936.1.2.10", 2, 0); // numeric, not lexical: 9 < 10
    for (auto bad : {"", "1936.1.2", "1936.1.2.10.5", "1936.13.2.10", "1936.0.2.10", "1936.1.32.10",
                     "1936.2.29.10", "1940.2.29.10", "1936.4.31.10", "1936.6.31.10", "1936.9.31.10",
                     "1936.11.31.10", "1936.2.30.10", "1936.1.2.25", "1936.1.2.x", "1936..2.10", "-1936.1.2.10", "1936.1.2.99999999999"}) {
        clock("1936.1.2.10", bad, 0, 0);
        if (read(fixture(1, 2, 3, 4, 5, 6, bad)).date)
            throw std::runtime_error(std::string("accepted bad date ") + bad);
    }
    if (read(raw).date != std::array<unsigned, 4>{1936, 1, 2, 10})
        throw std::runtime_error("date not parsed");
}
