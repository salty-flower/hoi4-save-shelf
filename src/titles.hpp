#pragma once
#include "shelf.hpp"
#include <functional>
#include <set>

// Names shown in the load menu. The stored recovery name never changes.
namespace shelf {
// Fill in a template. An empty value takes a following space with it.
inline std::string fill(std::string_view format, const std::function<std::string(std::string_view)> &value) {
    std::string out;
    while (!format.empty()) {
        auto open = format.find_first_of("{}");
        out += format.substr(0, open);
        if (open == format.npos)
            break;
        auto close = format.find('}', open);
        check(format[open] == '{' && close != format.npos, "unmatched brace");
        auto text = value(format.substr(open + 1, close - open - 1));
        out += text;
        format.remove_prefix(close + 1);
        if (text.empty() && (out.empty() || out.ends_with(' ')) && format.starts_with(' '))
            format.remove_prefix(1);
    }
    while (out.ends_with(' '))
        out.pop_back();
    return out;
}
// The slot in "SS-<slot>-<date>-<time>-<id>.hoi4", as written by version_name.
// Empty for every other name.
inline std::string_view version_slot(std::string_view name) {
    constexpr std::string_view shape = "-dddddddd-dddddd-xxxxxxxx.hoi4";
    if (!name.starts_with("SS-") || name.size() <= 3 + shape.size())
        return {};
    auto tail = name.substr(name.size() - shape.size());
    for (size_t i = 0; i < shape.size(); ++i) {
        auto c = static_cast<unsigned char>(tail[i]);
        if (shape[i] == 'd' ? !std::isdigit(c) : shape[i] == 'x' ? !std::isxdigit(c) : c != shape[i])
            return {};
    }
    return name.substr(3, name.size() - 3 - shape.size());
}
inline std::string version_id(std::string_view name) { return std::string(name.substr(name.size() - 13, 8)); }
inline std::string render_name(const Settings &config, const Labels &tags, std::string_view name,
                               FILETIME stamp) {
    SYSTEMTIME utc{}, t{};
    check(FileTimeToSystemTime(&stamp, &utc) && SystemTimeToTzSpecificLocalTime(nullptr, &utc, &t),
          "invalid save time");
    auto number = [](int value) { return (value < 10 ? "0" : "") + std::to_string(value); };
    return fill(config.save_name, [&](std::string_view key) -> std::string {
        if (key == "label")
            return tags.text(config.label_names);
        if (key == "name")
            return std::string(name.substr(0, name.size() - 5));
        if (key == "slot")
            return std::string(version_slot(name));
        if (key == "id")
            return version_id(name);
        if (key == "year")
            return std::to_string(t.wYear);
        if (key == "month")
            return number(t.wMonth);
        if (key == "day")
            return number(t.wDay);
        if (key == "hour")
            return number(t.wHour);
        if (key == "minute")
            return number(t.wMinute);
        if (key == "second")
            return number(t.wSecond);
        throw std::runtime_error("unknown placeholder {" + std::string(key) + "}");
    });
}
inline bool usable_title(const std::string &title) {
    return safe_name(title) && title.size() <= 240 && !title.starts_with(' ') &&
           !title.ends_with("_temp.hoi4");
}
inline void check_names(const Settings &config) {
    for (auto side : {&config.label_names.before, &config.label_names.after})
        fill(*side, [](std::string_view key) {
            check(key == "events", "before and after accept only {events}");
            return std::string();
        });
    FILETIME stamp{};
    stamp.dwHighDateTime = 30'000'000;
    const Labels every{31, 31};
    // All labels at once can be long. Only the characters matter here.
    auto sample = render_name(config, every, "SS-slot-20000101-000000-00000000.hoi4", stamp) + ".hoi4";
    check(safe_name(sample) && !sample.ends_with("_temp.hoi4"),
          "a name cannot contain / \\ : < > | * ? or quotation marks");
}
// One distinct title for every visible save. Deletion finds a save by its title.
inline std::map<std::string, std::string> titles(const Catalog &entries, const Settings &config,
                                                 const fs::path &saves) {
    std::map<std::string, std::string> out;
    std::set<std::string, NameLess> taken, files, stored;
    std::vector<std::pair<std::string, Entry>> versions;
    for (auto &[id, a] : entries) {
        if (a->hidden)
            continue;
        if (auto slot = version_slot(a->h.name); !slot.empty()) {
            versions.emplace_back(id, a);
            stored.insert(a->h.name); // The fallback, so nobody else may take it.
            files.insert(std::string(slot) + ".hoi4"); // The game will write this slot again.
        } else {
            taken.insert(out[id] = a->h.name);
        }
    }
    for (auto &file : fs::directory_iterator(saves))
        if (file.path().extension() == ".hoi4")
            files.insert(utf8(file.path().filename()));
    // Earlier saves keep their title when a later one would get the same.
    std::sort(versions.begin(), versions.end(), [](auto &x, auto &y) {
        if (auto order = CompareFileTime(&x.second->h.time, &y.second->h.time))
            return order < 0;
        return x.first < y.first;
    });
    for (auto &[id, a] : versions) {
        const std::string name = a->h.name;
        auto free = [&, &a = a](const std::string &title) {
            if (title == name)
                return true;
            if (!usable_title(title) || taken.contains(title) || stored.contains(title))
                return false;
            // A replacement still to be confirmed may share the name.
            return !files.contains(title) || fs::exists(a->pending());
        };
        auto title = name;
        try {
            auto stem = render_name(config, a->tags, name, a->h.time);
            for (auto &candidate : {stem + ".hoi4", stem + " " + version_id(name) + ".hoi4"})
                if (free(candidate)) {
                    title = candidate;
                    break;
                }
        } catch (const std::exception &) {
        }
        taken.insert(title);
        out[id] = title;
    }
    return out;
}
} // namespace shelf
