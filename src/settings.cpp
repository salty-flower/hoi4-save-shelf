#include "titles.hpp"
#include <toml++/toml.hpp>

namespace shelf {
namespace {
void assign(bool &dest, const toml::node &value) {
    check(value.is_boolean(), "expected true or false");
    dest = value.as_boolean()->get();
}
void assign(size_t &dest, const toml::node &value) {
    check(value.is_integer() && value.as_integer()->get() >= 1, "expected a positive integer");
    dest = static_cast<size_t>(value.as_integer()->get());
}
template <class Names> void assign(Choices<Names> &dest, const toml::node &value) {
    const auto expected = "expected a list of: " + std::string(Names::names);
    auto list = value.as_array();
    check(list, expected.c_str());
    dest.bits = 0;
    for (const auto &item : *list) {
        auto text = item.as_string();
        bool known = false;
        int choice = 0;
        for (std::string_view rest = Names::names; text && !known && !rest.empty(); ++choice) {
            auto end = rest.find(", ");
            known = rest.substr(0, end) == text->get();
            if (known)
                dest.add(typename Names::Choice(choice));
            rest = end == rest.npos ? std::string_view{} : rest.substr(end + 2);
        }
        check(known, expected.c_str());
    }
}
void assign(std::string &dest, const toml::node &value) {
    check(value.is_string(), "expected text");
    dest = value.as_string()->get();
}
void assign(LabelNames &dest, const toml::node &value) {
    check(value.is_table(), "expected a table of label names");
    for (const auto &[key, text] : *value.as_table()) {
#define SHELF_LABEL(name, initial) if (key == #name) { assign(dest.name, text); continue; }
#include "settings.inc"
        throw std::runtime_error("unknown label name: " + std::string(key.str()));
    }
}
} // namespace

Settings settings(const fs::path &plugins) {
    try {
        Settings config;
        auto path = plugins / L"hoi4_shelf.toml";
        if (!fs::exists(path)) {
            auto ini = plugins / L"hoi4_shelf.ini";
            config.archive = GetPrivateProfileIntW(L"shelf", L"archive", 0, ini.c_str()) == 1;
            return config;
        }
        std::ifstream input(path, std::ios::binary);
        check(bool(input), "cannot open configuration");
        auto doc = toml::parse(input);
        check(!input.bad(), "cannot read configuration");
        auto section = doc["shelf"].as_table();
        check(section && doc.size() == 1, "expected only [shelf]");
        for (const auto &[key, value] : *section) {
#define SHELF_OPTION(type, name, initial) if (key == #name) { assign(config.name, value); continue; }
#define SHELF_CHOICES(type, name, ...) SHELF_OPTION(type, name, )
#define SHELF_TEXT(name, initial) SHELF_OPTION(std::string, name, initial)
#include "settings.inc"
            if (key == "label_names") {
                assign(config.label_names, value);
                continue;
            }
            throw std::runtime_error("unknown [shelf] option: " + std::string(key.str()));
        }
        // A bad name format must not switch the other features off.
        try {
            check_names(config);
        } catch (const std::exception &e) {
            log(plugins, std::string("Invalid save_name or label_names, using the default names: ") + e.what());
            config.save_name = Settings{}.save_name;
            config.label_names = {};
        }
        return config;
    } catch (const std::exception &e) {
        log(plugins, std::string("Invalid hoi4_shelf.toml, automatic archiving disabled: ") + e.what());
        return {};
    }
}
} // namespace shelf
