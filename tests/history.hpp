#pragma once

void history_tests(const fs::path &root) {
    auto dir = shelf_dir(root), saves = dir.parent_path();
    fs::create_directories(dir);
    auto slot = saves / "manual.hoi4";
    auto game = guid();
    auto data = [&](char c) {
        std::string text = "HOI4txt\r\ngame_unique_id=\"" + game + "\"\r\n" + std::string(8192, c) +
                           "\r\nchecksum=\"" + std::string(32, c) + "\"\r\n";
        return Bytes(text.begin(), text.end());
    };
    auto bin = std::string("HOI4bin\x80\x3b\x01\x00\x0f\x00\x24\x00", 15) + game +
               std::string("\x79\x01\x01\x00\x0f\x00\x20\x00", 8) + std::string(32, 'f');
    check(finalized(Bytes(bin.begin(), bin.end())), "valid binary rejected");
    bin.pop_back();
    check(!finalized(Bytes(bin.begin(), bin.end())), "partial binary");
    auto raw = data('a');
    put(slot, raw);
    put(saves / "skipped_temp.hoi4", raw);
    put(saves / "partial.hoi4", Bytes(raw.begin(), raw.end() - 10));
    std::ofstream(root / "hoi4_shelf.toml") << "[shelf]\nhistory = true\n";
    auto config = settings(root);
    check(config.history && !config.archive, "history opt-in");
    History h(dir, config, {});
    std::vector<Entry> versions;
    auto capture = [&](const Entry &a) { versions.push_back(a); };
    h.scan(1, capture);
    h.scan(1, capture);
    check(versions.size() == 1 && all(slot) == raw, "capture filtering");
    auto log_file = root / "game.log";
    std::ofstream(log_file) << "[t][1936.01.01.01]: SHELF_EVENT:wa";
    h.events.read(log_file, config);
    check(!h.events.pending, "partial marker");
    std::ofstream(log_file, std::ios::app) << "r\n";
    h.events.read(log_file, config);
    auto stamp = fs::last_write_time(slot);
    put(slot, data('b'));
    fs::last_write_time(slot, stamp + std::chrono::seconds(2));
    h.scan(1, capture);
    check(versions.size() == 2 && all(slot) == data('b'), "overwrite");
    check(!h.captured.contains("partial.hoi4") && h.captured.contains("manual.hoi4"),
          "failed read suppressed pre-write capture");
    auto entries = catalog(dir);
    {
        auto first = utf8(versions[0]->path.stem()), second = utf8(versions[1]->path.stem());
        const std::string name = versions[0]->h.name, other = versions[1]->h.name;
        auto names = titles(entries, config, saves);
        check(names.at(first) == "Before-War " + name && names.at(second) == "After-War " + other, "labels");
        auto custom = config;
        custom.label_names.war = "战争";
        custom.label_names.before = "{events}前";
        custom.label_names.after = "{events}后";
        custom.save_name = "{label} {slot} {year}";
        auto year = std::to_string(1900 + [&] {
            auto t = std::time(nullptr);
            return std::localtime(&t)->tm_year;
        }());
        names = titles(entries, custom, saves);
        check(names.at(first) == "战争前 manual " + year + ".hoi4" &&
                  names.at(second) == "战争后 manual " + year + ".hoi4",
              "custom name");
        // Same titles, the slot's own name and a file on disk all get the short id.
        custom.save_name = "{slot} old";
        names = titles(entries, custom, saves);
        check(names.at(first) == "manual old.hoi4" &&
                  names.at(second) == "manual old " + version_id(other) + ".hoi4",
              "duplicate title");
        put(saves / "MANUAL old.hoi4", raw);
        check(titles(entries, custom, saves).at(first) == "manual old " + version_id(name) + ".hoi4",
              "title hides a real save");
        fs::remove(saves / "MANUAL old.hoi4");
        custom.save_name = "{slot}";
        names = titles(entries, custom, saves);
        check(names.at(first) == "manual " + version_id(name) + ".hoi4", "title equals its slot");
        custom.save_name = "same";
        names = titles(entries, custom, saves);
        check(names.at(first) == "same.hoi4" && names.at(second) == "same " + version_id(other) + ".hoi4",
              "constant title");
        // A label equal to another version's stored name must not take it.
        custom.save_name = "{label}";
        custom.label_names.after = name.substr(0, name.size() - 5);
        auto untagged = std::exchange(entries.at(first)->tags, Labels{});
        names = titles(entries, custom, saves);
        check(names.at(first) == name && !same_name(names.at(second), name), "took a stored name");
        entries.at(first)->tags = untagged;
        custom.save_name = std::string(300, 'x');
        check(titles(entries, custom, saves).at(first) == name, "overlong title");
        custom.save_name = "{label}";
        auto tags = std::exchange(entries.at(first)->tags, Labels{});
        check(titles(entries, custom, saves).at(first) == " " + version_id(name) + ".hoi4" ||
                  titles(entries, custom, saves).at(first) == name,
              "empty title");
        entries.at(first)->tags = tags;
        check(version_slot("SS-manual.hoi4").empty() && version_slot(name) == "manual", "version name");
    }
    run(root, root, 1);
    check(catalog(dir).size() == 2, "exit duplicate");
    offline(saves, versions[0]->h.name);
    check(all(saves / versions[0]->h.name) == raw, "previous version changed");
    fs::remove(saves / versions[0]->h.name);
    config.mark_peace = false;
    h.events.line("SHELF_EVENT:peace_end", config);
    check(!h.events.pending, "disabled marker");
    h.events.line("[t][1936.01.31.01]: SHELF_EVENT:justify", config);
    check(h.events.pending == justify, "initial goal");
    h.events.pending = 0;
    h.events.line("[t][1936.02.01.01]: SHELF_EVENT:justify", config);
    check(!h.events.pending, "repeated goal");
    auto data_before = data('b');
    game = guid();
    h.events.line("SHELF_EVENT:war", config);
    put(saves / "autosave.hoi4", data('c'));
    h.scan(1, capture);
    check(versions.size() == 3 && !versions[1]->tags.before, "cross-campaign tag");
    h.events.pending = peace_start;
    fs::rename(saves / "autosave.hoi4", saves / "autosave_1.hoi4");
    h.scan(1, capture);
    check(versions.size() == 3 && h.events.pending == peace_start, "renamed autosave stole event");
    fs::rename(saves / "autosave_1.hoi4", saves / "autosave.hoi4");
    versions[0]->hide();
    versions[2]->hide();
    run(root, root, 1);
    offline(saves, "*");
    check(!fs::exists(saves / versions[2]->h.name) && all(saves / "autosave.hoi4") == data('c'),
          "exit resurrected deleted version");
    check(!fs::exists(saves / versions[0]->h.name) && all(saves / versions[1]->h.name) == data_before,
          "independent history deletion");

    auto other = root / "archived", store = shelf_dir(other), folder = store.parent_path();
    fs::create_directories(store);
    auto file = folder / "slot.hoi4";
    put(file, raw);
    Catalog original;
    compact(folder, store, original, 0);
    check(original.size() == 1, "fixture archive");
    auto a = original.begin()->second;
    auto temp = folder / "slot_temp.hoi4";
    put(temp, data('d'));
    a->stage(temp);
    fs::rename(temp, file);
    run(other, root);
    offline(folder, "*");
    bool found = false;
    for (auto &[_, e] : catalog(store))
        if (!e->hidden && all(folder / e->h.name) == raw)
            found = true;
    check(found && all(file) == data('d'), "archived overwrite lost original");
    auto repaired = saves / "partial.hoi4";
    auto original_stamp = fs::last_write_time(repaired);
    put(repaired, data('e'));
    fs::last_write_time(repaired, original_stamp);
    auto before_write = read_save(repaired);
    auto retry = h.append(before_write, true);
    check(retry && retry->decode(0) == data('e'), "previously failed slot could not be rescued");

    // Two overwrites within one second differ only below the whole second.
    auto quick = saves / "quick.hoi4";
    auto set_time = [&](u64 value) {
        FILETIME time{DWORD(value), DWORD(value >> 32)};
        Handle f(CreateFileW(quick.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        check(SetFileTime(f.h, nullptr, nullptr, &time), "fixture time");
    };
    constexpr u64 second = 10000000, base_time = 13400000000ULL * second;
    auto recorded = [&](const Bytes &bytes) {
        return std::any_of(versions.begin(), versions.end(),
                           [&](const Entry &a) { return fs::exists(a->path) && a->decode(0) == bytes; });
    };
    put(quick, data('1'));
    set_time(base_time);
    h.scan(1, capture);
    put(quick, data('2'));
    set_time(base_time + second / 2);
    h.scan(1, capture);
    check(recorded(data('1')) && recorded(data('2')),
          "missed an overwrite within one second");

    // Independent opt-ins.
    for (auto [name, text] : {std::pair{"cfg-history", "[shelf]\nhistory = true\n"},
                              std::pair{"cfg-stream", "[shelf]\nstream_capture = true\n"}}) {
        auto cfg_root = root / name;
        fs::create_directories(cfg_root);
        std::ofstream(cfg_root / "hoi4_shelf.toml") << text;
        auto cfg = settings(cfg_root);
        if (std::string_view(name) == "cfg-history") {
            check(cfg.history, "history = true ignored");
            check(!cfg.stream_capture, "history alone enabled stream capture");
        } else {
            check(cfg.stream_capture && !cfg.history, "stream_capture alone enabled history");
        }
    }

    // Runs in its own shelf so earlier offline restores and deletions cannot interfere.
    auto isolated = root / "exit-only";
    auto idir = shelf_dir(isolated), isaves = idir.parent_path();
    fs::create_directories(idir);
    auto islot = isaves / "exitslot.hoi4";
    put(islot, data('b'));
    auto istamp = fs::last_write_time(islot);
    fs::last_write_time(islot, istamp);
    istamp = fs::last_write_time(islot);
    std::vector<Entry> recorded_versions;
    auto record = [&](const Entry &a) { recorded_versions.push_back(a); };
    {
        History first(idir, config, {});
        first.scan(1, record);
        check(recorded_versions.size() == 1, "exit-only fixture not recorded");
    }
    auto long_slot = isaves / (std::string(80, 'x') + ".hoi4");
    auto rotated = isaves / "autosave_7.hoi4";
    for (auto &p : {islot, rotated, long_slot}) {
        if (!fs::exists(p))
            put(p, data('b'));
        check(tail_name(p) == read_save(p).h.name, "tail probe name differs from full read");
    }
    check(tail_name(isaves / "missing.hoi4").empty(), "tail probe accepted missing file");
    fs::remove(rotated);
    fs::remove(long_slot);
    {
        History exit_scan(idir, config, catalog(idir));
        exit_scan.scan(1, record, true);
        check(recorded_versions.size() == 1 && exit_scan.captured.contains("exitslot.hoi4"),
              "exit scan re-read a recorded version");
    }
    // Same size, time and tail but a damaged head: only a skipped full read is silent.
    auto damaged = data('b');
    damaged[damaged.size() / 2] ^= 1;
    damaged[30] = '!';
    put(islot, damaged);
    fs::last_write_time(islot, istamp);
    check(tail_name(islot) == recorded_versions.front()->h.name, "exit-only slot key drifted");
    {
        History exit_scan(idir, config, catalog(idir));
        exit_scan.scan(1, record, true);
        check(recorded_versions.size() == 1 && exit_scan.captured.contains("exitslot.hoi4"),
              "recorded exit probe fell back to a full read");
        History normal(idir, config, catalog(idir));
        normal.scan(1, record);
        check(recorded_versions.size() == 1 && !normal.captured.contains("exitslot.hoi4"),
              "damaged head should fail a full read");
    }
    // Only the tail differs: same size and write time, new key. The exit scan must
    // fall back to a full read and capture it.
    auto retailed = data('b');
    retailed[retailed.size() - 10] = 'c'; // inside the 32 hex checksum digits
    put(islot, retailed);
    fs::last_write_time(islot, istamp);
    {
        History exit_scan(idir, config, catalog(idir));
        exit_scan.scan(1, record, true);
        check(recorded_versions.size() == 2, "exit scan skipped an unrecorded version");
    }
    std::cout
        << "PASS history, overwrite, event brackets, exit deduplication, deletion and offline rescue\n";
}
