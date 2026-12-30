#include "shelf.hpp"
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
#include "settings.def"
#undef SHELF_OPTION
            throw std::runtime_error("unknown [shelf] option: " + std::string(key.str()));
        }
        return config;
    } catch (const std::exception &e) {
        log(plugins, std::string("Invalid hoi4_shelf.toml, automatic archiving disabled: ") + e.what());
        return {};
    }
}
} // namespace shelf
