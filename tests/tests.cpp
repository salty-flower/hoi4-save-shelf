#define SHELF_TEST
#include "archive.cpp"
#include "plugin.cpp"
#include "front.hpp"
#include <ctime>
#include <functional>
#include <iostream>
#include <thread>

namespace {
Bytes all(const fs::path &p) {
    Bytes bytes(fs::file_size(p));
    std::ifstream f(p, std::ios::binary);
    read_exact(f, bytes.data(), bytes.size());
    return bytes;
}
void put(const fs::path &p, const Bytes &bytes) {
    std::ofstream f(p, std::ios::binary);
    write_exact(f, bytes.data(), bytes.size());
}
void launch_tests(const fs::path &dir) {
    fs::create_directories(dir);
    auto drive = [&](std::vector<DWORD> results, std::vector<int> expected) {
        WorkerLaunch launch;
        std::vector<int> calls;
        for (int t = 0; t <= 120; ++t)
            launch.tick(t, dir, [&] {
                calls.push_back(t);
                return results.at(calls.size() - 1);
            });
        launch.defer(dir);
        check(calls == expected, "worker retry schedule");
    };
    drive({731, 1359, 731, 731}, {0, 1, 5, 17});
    std::ifstream log(dir / "shelf.log");
    std::string line;
    int deferred = 0, errors = 0;
    while (std::getline(log, line)) {
        deferred += line.starts_with("Worker deferred");
        errors += line.starts_with("CreateProcessW failed");
    }
    check(deferred == 1 && errors == 2, "worker log deduplication");
    drive({ERROR_FILE_NOT_FOUND}, {0});
    drive({ERROR_SHARING_VIOLATION, ERROR_SUCCESS}, {0, 1});
    drive({ERROR_SUCCESS}, {0});
    std::cout << "PASS bounded worker retries, permanent failure, recovery and log deduplication\n";
}
void catch_up(const fs::path &root) {
    auto dir = shelf_dir(root), saves = dir.parent_path();
    fs::create_directories(dir);
    std::ofstream(root / "hoi4_shelf.ini") << "[shelf]\narchive=1\n";
    const auto epoch = fs::file_time_type::clock::now() - std::chrono::hours(80);
    auto file = [&](int i) { return saves / ("slot" + std::to_string(i) + ".hoi4"); };
    auto header = "HOI4txt\r\ngame_unique_id=\"" + guid() + "\"\r\n";
    auto data = [&](int i) {
        Bytes bytes(64 * 1024, static_cast<unsigned char>(i));
        std::copy(header.begin(), header.end(), bytes.begin());
        return bytes;
    };
    for (int i = 0; i < 36; ++i) {
        put(file(i), data(i));
        fs::last_write_time(file(i), epoch + std::chrono::hours(i));
    }
    // Claim game.lock mid-batch. The worker finishes the current save, then yields.
    static std::unique_ptr<FileLock> restarting;
    auto interrupt = [](const fs::path &folder) -> u64 {
        if (!restarting)
            restarting = std::make_unique<FileLock>(folder / "game.lock");
        return available(folder);
    };
    Catalog entries;
    compact(saves, dir, entries, Settings{}.keep_manual, interrupt);
    check(entries.size() == 1 && !fs::exists(file(0)) && fs::exists(file(1)), "restart boundary");
    entries.clear();
    // No worker in the overlapping session. A queued file becomes the newest save.
    put(file(1), data(99));
    put(file(36), data(36));
    restarting.reset();
    run(root, root);
    for (int i = 0; i <= 36; ++i)
        check(fs::exists(file(i)) == (i == 1 || i >= 8), "catch-up retention order");
    check(catalog(dir).size() == 7, "missing catch-up archives");
    run(root, root);
    check(catalog(dir).size() == 7, "catch-up repeated work");
    offline(saves, "*");
    for (int i = 0; i <= 36; ++i)
        check(all(file(i)) == data(i == 1 ? 99 : i), "catch-up content mismatch");
    std::cout << "PASS interrupted batch, missed session, catch-up, newest 30 and full restore\n";
}
void configuration(const fs::path &root) {
    auto dir = shelf_dir(root), saves = dir.parent_path();
    fs::create_directories(dir);
    auto toml = root / "hoi4_shelf.toml";
    check(!settings(root).archive && settings(root).keep_manual == 30, "defaults");
    std::ofstream(root / "hoi4_shelf.ini") << "[shelf]\narchive=1\n";
    check(settings(root).archive, "legacy INI");
    for (auto bad : {"archive = false", "archive = 1", "archive = true\nkeep_manual = 0",
                     "archive = true\nkeep_manual = -1", "archive = true\nkeep_manual = 1.5",
                     "archive = true\nkeep_manaul = 2", "archive = true\narchive = true",
                     "archive = true\n[extra]", "archive = true\nkeep_manual = ",
                     "archive = true\nsave_triggers = true", "archive = true\nsave_triggers = \"declare\"",
                     "archive = true\nsave_triggers = [\"war\"]", "archive = true\nsave_triggers = [\"\"]",
                     "archive = true\nsave_triggers = [\"declare\", 1]"}) {
        std::ofstream(toml) << "[shelf]\n" << bad << "\n";
        check(!settings(root).archive, "invalid or disabled TOML fell back to INI");
    }
    check(!settings(root).save_triggers.any(), "triggers on by default");
    std::ofstream(toml) << "[shelf]\nsave_triggers = [\"theater\", \"declare\"]\n";
    auto chosen = settings(root).save_triggers;
    check(chosen.has(chosen.declare) && chosen.has(chosen.theater) && !chosen.has(chosen.attacked) &&
              !chosen.has(chosen.reorganize),
          "trigger list");
    for (auto bad : {"save_name = \"{slot}: {day}\"", "save_name = \"{nmae}\"", "save_name = \"{slot\"",
                     "save_name = \"}\"", "save_name = \"{slot}_temp\"", "label_names = { war = \"a/b\" }",
                     "label_names = { before = \"{war}\" }"}) {
        std::ofstream(toml) << "[shelf]\narchive = true\n" << bad << "\n";
        auto result = settings(root);
        check(result.archive && result.save_name == "{label} {name}" && result.label_names.war == "War" &&
                  result.label_names.before == "Before-{events}",
              "bad name format");
    }
    for (auto bad : {"save_name = 1", "label_names = \"war\"", "label_names = { wra = \"x\" }"}) {
        std::ofstream(toml) << "[shelf]\narchive = true\n" << bad << "\n";
        check(!settings(root).archive, "wrong type or unknown label");
    }
    LabelNames twice;
    twice.before = "{events} before {events}";
    check(Labels{war, 0}.text(twice) == "War before War", "repeated placeholder");
    std::ofstream(toml) << "[shelf]\nsave_name = \"{slot} {month}-{day} {hour}.{minute}.{second}\"\n"
                           "[shelf.label_names]\nwar = \"战争\"\nbefore = \"{events}前\"\n";
    auto named = settings(root);
    check(Labels{war | justify, war}.text(named.label_names) == "After-战争 战争-Goal前" &&
              render_name(named, {}, "SS-a b-20260102-030405-0123abcd.hoi4", FILETIME{0, 30'000'000}).size() ==
                  std::string("a b 01-02 03.04.05").size(),
          "custom names");
    std::ofstream(toml) << "[shelf]\narchive = true\nkeep_manual = 1 # manual only\n";
    auto sample = Bytes(16384, 'x');
    std::string magic = "HOI4txt";
    std::copy(magic.begin(), magic.end(), sample.begin());
    auto old = fs::file_time_type::clock::now() - std::chrono::hours(48);
    for (auto name : {"autosave", "AUTOSAVE_1", "autosave_6", "autosave_123", "oldautosave", "olderautosave"}) {
        auto path = saves / (std::string(name) + ".hoi4");
        put(path, sample);
        fs::last_write_time(path, old);
    }
    put(saves / "autosave_notes.hoi4", sample);
    fs::last_write_time(saves / "autosave_notes.hoi4", old + std::chrono::hours(1));
    put(saves / "new.hoi4", sample);
    run(root, root);
    check(catalog(dir).size() == 1 && !fs::exists(saves / "autosave_notes.hoi4") &&
              fs::exists(saves / "new.hoi4"), "manual retention or autosave rotation");
    std::cout << "PASS TOML precedence, invalid config, legacy INI, protected autosaves + one manual\n";
}
void adaptive_policy(const fs::path &root) {
    check(worthwhile_delta(100, 75) && !worthwhile_delta(100, 76) &&
              worthwhile_delta(103, 77) && !worthwhile_delta(103, 78),
          "serialized savings threshold");
    auto dir = shelf_dir(root), saves = dir.parent_path();
    fs::create_directories(dir);
    auto game = guid();
    auto sample = [&](bool binary, u32 seed) {
        Bytes bytes(128 * 1024);
        auto header = binary ? std::string("HOI4bin\x80\x3b\x01\x00\x0f\x00\x24\x00", 15) + game
                             : "HOI4txt\r\ngame_unique_id=\"" + game + "\"\r\n";
        std::copy(header.begin(), header.end(), bytes.begin());
        for (size_t i = 128; i < bytes.size() / 2; ++i) {
            seed = seed * 1664525u + 1013904223u;
            bytes[i] = static_cast<unsigned char>(seed >> 24);
        }
        return bytes;
    };
    // Reopen the catalog before and after each append, as separate clean exits do.
    auto append = [&](std::string name, const Bytes &bytes) {
        name += ".hoi4";
        put(saves / name, bytes);
        auto entries = catalog(dir);
        compact(saves, dir, entries, 0);
        auto entry = local_entry(catalog(dir), "save games/" + name);
        check(entry && entry->decode(0) == bytes && !fs::exists(saves / name), "adaptive append");
        return entry;
    };
    auto text = sample(false, 7), binary = sample(true, 7), changed = sample(false, 321);
    auto first = append("text", text);
    auto other = append("binary", binary);
    check(!first->base && !other->base, "mixed format shared a base");
    auto t = append("text2", text), b = append("binary2", binary);
    check(t->base && t->base->path == first->path && b->base && b->base->path == other->path,
          "did not resume independent formats");
    auto fresh = append("changed", changed);
    check(!fresh->base && fresh->h.ordinal == 2, "weak delta kept an obsolete snapshot");
    for (int i = 1; i < 10; ++i) {
        auto next = append("same" + std::to_string(i), changed);
        check(next->base && next->base->path == fresh->path && next->h.ordinal == u64(2 + i),
              "failed to resume refreshed snapshot");
    }
    auto entries = catalog(dir);
    local_entry(entries, "save games/same4.hoi4")->hide();
    collect(entries);
    check(!append("rollover", changed)->base, "deletion incorrectly reset the group span");
    other->hide();
    auto after = append("binary3", binary);
    check(!after->base && catalog(dir).at(utf8(b->path.stem()))->decode(0) == binary,
          "reused deleted base or broke old dependents");

    // A v0.2.1 preview archive may contain a binary delta on a text snapshot.
    // Reading that pair must still work, but it cannot seed another binary delta.
    auto legacy = shelf_dir(root / "legacy");
    fs::create_directories(legacy);
    auto fixture = [&](std::string name, const Bytes &bytes, const Entry &base) {
        auto p = root / name;
        put(p, bytes);
        Source source(p);
        source.h.ordinal = base ? 1 : 0;
        auto target = legacy / (guid() + ".h4s");
        encode(source, base, target);
        return std::make_shared<Archive>(target);
    };
    auto old = fixture("old.hoi4", text, nullptr);
    auto oldDelta = fixture("old-delta.hoi4", binary, old);
    auto before = all(oldDelta->path);
    auto mixed = catalog(legacy);
    SnapshotPolicy policy(mixed);
    auto plan = policy.plan(game, SaveFormat::text);
    check(plan.base && plan.base->path == old->path && plan.ordinal == 2 &&
              !policy.plan(game, SaveFormat::binary).base &&
              !policy.plan(guid(), SaveFormat::text).base &&
              mixed.at(utf8(oldDelta->path.stem()))->decode(0) == binary && all(oldDelta->path) == before,
          "legacy mixed batch compatibility");
    std::cout << "PASS adaptive threshold, format isolation, incremental groups, deletion and legacy reads\n";
}
#include "history.hpp"
#include "game.hpp"
#include "autosaves.hpp"
void tests(const fs::path &root) {
    history_tests(root / "history");
    game_tests(root / "game");
    autosave_tests(root / "autosaves");
    front_tests();
    adaptive_policy(root / "adaptive");
    configuration(root / "config");
    launch_tests(root / "launch");
    catch_up(root / "restart");
    auto saves = root / "save games", dir = shelf_dir(root);
    fs::create_directories(saves);
    fs::create_directory(dir);
    auto debris = dir / (guid() + ".full.tmp");
    auto unrelated = dir / "notes.full.tmp";
    put(debris, {});
    put(unrelated, {});
    run(root, root);
    check(!fs::exists(debris) && fs::exists(unrelated), "unsafe temporary cleanup");
    auto game = guid();
    auto seed = "HOI4txt\r\ngame_unique_id=\"" + game + "\"\r\n";
    Bytes sample(chunk + 311);
    std::copy(seed.begin(), seed.end(), sample.begin());
    for (size_t i = 100; i < 450000; i++)
        sample[i] = static_cast<unsigned char>(rand());
    for (int i = 0; i < 42; i++) {
        sample[92] = i;
        auto path = saves / ("Local " + std::to_string(i) + ".hoi4");
        put(path, sample);
        fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::hours(100 - i));
    }
    auto bin = std::string("HOI4bin\x80\x3b\x01\x00\x0f\x00\x24\x00", 15) + game;
    check(campaign(Bytes(bin.begin(), bin.end())) == game, "binary campaign");
    check(campaign(Bytes(40, 'x')).empty(), "unknown campaign");
    check(!safe_name("../save.hoi4") && !safe_name("x:y.hoi4"), "unsafe name");
    run(root, root);
    check(catalog(dir).empty(), "archive enabled without opt-in");
    auto no_space = [](const fs::path &) -> u64 { return 0; };
    Catalog empty;
    compact(saves, dir, empty, 30, no_space);
    check(catalog(dir).empty() && fs::exists(saves / "Local 0.hoi4"), "low space removed original");
    {
        FileLock waiting(dir / "game.lock");
        compact(saves, dir, empty, 30);
        check(empty.empty() && fs::exists(saves / "Local 0.hoi4"), "restart did not stop compression");
    }
    std::ofstream(root / "hoi4_shelf.ini") << "[shelf]\narchive=1\n";
    run(root, root);
    auto c = catalog(dir);
    check(same_name("Foo.hoi4", "foo.hoi4"), "case folding");
    check(c.size() == 12, "retention");
    for (int i = 0; i < 42; ++i)
        check(fs::exists(saves / ("Local " + std::to_string(i) + ".hoi4")) == (i >= 12),
              "retention order");
    int deltas = 0;
    auto first = c.begin()->second;
    check(local_entry(c, "save games/" + std::string(first->h.name)) == first &&
              local_entry(c, "save games\\" + std::string(first->h.name)) == first &&
              !local_entry(c, "save games/../" + std::string(first->h.name)) &&
              !local_entry(c, "other/" + std::string(first->h.name)) &&
              !local_entry(c, "save games/unrelated.hoi4") &&
              mount_name(first) == "shelf-" + c.begin()->first + ".zip",
          "delete scope");
    bool rejected = false;
    try {
        restore(first, saves, no_space);
    } catch (const std::exception &) {
        rejected = true;
    }
    check(rejected && !fs::exists(saves / first->h.name), "low space restore published a file");
    std::ofstream(root / request_name) << first->h.name << "\n";
    run(root, root);
    check(fs::exists(saves / first->h.name), "named recovery failed");
    check(catalog(dir).size() == 12, "restore changed archive");
    for (auto &[id, a] : c) {
        int index = std::stoi(std::string(a->h.name).substr(6));
        sample[92] = index;
        if (a->base) {
            deltas++;
            check(!a->base->base, "delta chain");
            check(std::string(a->base->h.name) == "Local " + std::to_string(index / 10 * 10) + ".hoi4",
                  "wrong group");
        }
        auto view = std::make_shared<View>(a);
        Stream stream(view);
        check(stream.seek(&stream, view->front.size()), "seek failed");
        auto copy = std::unique_ptr<Io, void (*)(Io *)>(stream.duplicate(&stream), stream.destroy);
        Bytes output(sample.size());
        check(copy->read(copy.get(), output.data(), output.size()) == i64(output.size()) &&
                  output == sample,
              "virtual bytes");
        check(stream.tell(&stream) == i64(view->front.size()), "shared cursor");
        check(!stream.seek(&stream, view->size + 1), "bad seek");
        restore(a, saves);
        check(all(saves / a->h.name) == sample, "restore");
    }
    {
        auto path = saves / first->h.name;
        auto original = all(path);
        put(path, Bytes(32, 'x'));
        bool conflict = false;
        try { offline(saves, "*"); } catch (const std::exception &) { conflict = true; }
        check(conflict && all(path) == Bytes(32, 'x'), "collision silently succeeded");
        fs::remove(path);
        offline(saves, first->h.name);
        check(all(path) == original, "conflict recovery");
        auto duplicate = dir / (guid() + ".h4s");
        auto duplicateHeader = first->h;
        duplicateHeader.name[0] = 'l';
        duplicateHeader.metadata = seal(duplicateHeader, first->parts);
        auto legacy = all(first->path);
        memcpy(legacy.data(), &duplicateHeader, sizeof duplicateHeader);
        put(duplicate, legacy);
        conflict = false;
        try { offline(saves, "*"); } catch (const std::exception &) { conflict = true; }
        check(conflict, "ambiguous recovery");
        fs::remove(path);
        offline(saves, first->h.name);
        check(all(path) == original, "exact legacy recovery");
        fs::remove(duplicate);
    }
    check(deltas > 0, "no delta produced");
    fs::remove(saves / first->h.name);
    offline(saves, first->h.name);
    check(fs::exists(saves / first->h.name), "offline named restore");
    fs::remove(saves / first->h.name);
    offline(saves, "*");
    check(fs::exists(saves / first->h.name) && catalog(dir).size() == 12, "offline restore all");
    // A crash between deleting the old name and renaming the temp save
    // must leave recovery possible. Exercise this on an independent catalog.
    auto replacement_root = root / "overwrite";
    auto rdir = shelf_dir(replacement_root);
    fs::create_directories(rdir);
    auto raw = rdir.parent_path() / "slot.hoi4";
    auto temp = rdir.parent_path() / "slot_temp.hoi4";
    put(raw, sample);
    Catalog slots;
    compact(rdir.parent_path(), rdir, slots, 0);
    check(slots.size() == 1, "missing overwrite fixture");
    auto slot = slots.begin()->second;
    sample[93] ^= 1;
    put(temp, sample);
    slot->stage(temp);
    run(replacement_root, replacement_root);
    check(catalog(rdir).size() == 1 && !fs::exists(slot->pending()),
          "interrupted overwrite lost the old save");
    slot->stage(temp);
    fs::copy_file(temp, raw);
    fs::remove(temp);
    run(replacement_root, replacement_root);
    check(catalog(rdir).size() == 1 && !fs::exists(slot->pending()), "external copy retired an archive");
    fs::rename(raw, temp);
    slot->stage(temp);
    auto rescued = replacement_root / "save games" / "rescued.hoi4";
    fs::rename(temp, rescued);
    run(replacement_root, replacement_root);
    check(catalog(rdir).size() == 1 && !fs::exists(slot->pending()), "salvaged file retired an archive");
    fs::rename(rescued, temp);
    slot->stage(temp);
    fs::rename(temp, raw);
    run(replacement_root, replacement_root);
    check(all(raw) == sample && catalog(rdir).empty(), "committed replacement left a stale archive");
    fs::remove(raw);
    check(catalog(rdir).empty(), "deleted replacement resurrected an old save");
    // Deleting a snapshot must leave its dependent saves readable across a restart.
    Entry dependent;
    for (auto &[_, a] : c)
        if (a->base && a->base->h.ordinal == 0)
            dependent = a;
    check(bool(dependent), "missing dependent fixture");
    auto base = dependent->base;
    auto payload = dependent->decode(0);
    base->hide();
    fs::remove(saves / base->h.name);
    std::ofstream(root / request_name) << "*\n";
    run(root, root);
    check(!fs::exists(saves / base->h.name), "restore-all resurrected deleted snapshot");
    auto restarted = catalog(dir);
    check(!local_entry(restarted, "save games/" + std::string(base->h.name)), "hidden entry exposed");
    collect(restarted);
    check(restarted.at(utf8(base->path.stem()))->hidden &&
              restarted.at(utf8(dependent->path.stem()))->decode(0) == payload,
          "dangling delta after snapshot deletion");
    for (auto &[_, a] : restarted)
        if (a->base && a->base->path == base->path)
            a->hide();
    {
        Handle busy(CreateFileW(dependent->path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, 0, nullptr));
        collect(restarted);
        check(fs::exists(base->path) && fs::exists(dependent->path), "failed unlink dropped base");
    }
    collect(restarted);
    check(!fs::exists(base->path) && !fs::exists(base->marker()) && !fs::exists(dependent->path),
          "unreferenced archive survived collection");
    c = catalog(dir);
    check(c.size() >= 2, "unrelated group collected");
    auto last =
        std::find_if(c.begin(), c.end(), [](const auto &pair) { return pair.second->h.ordinal == 11; });
    check(last != c.end(), "unrelated delta collected");
    auto entry = last->second;
    put(saves / entry->h.name, Bytes(8, 'A'));
    restore(entry, saves);
    check(all(saves / entry->h.name) == Bytes(8, 'A'), "clobbered replacement");
    fs::remove(saves / entry->h.name);
    auto broken = all(entry->path);
    broken.back() ^= 1;
    put(entry->path, broken);
    bool failed = false;
    try {
        restore(entry, saves);
    } catch (const std::exception &) {
        failed = true;
    }
    check(failed && !fs::exists(saves / entry->h.name), "published corrupt save");
    failed = false;
    try {
        offline(saves, "*");
    } catch (const std::exception &) {
        failed = true;
    }
    check(failed && !fs::exists(saves / entry->h.name) && fs::exists(entry->path),
          "offline recovery masked corruption");
    fs::resize_file(entry->path, 4);
    bool incomplete = false;
    auto usable = catalog(dir, &incomplete);
    check(incomplete && !usable.empty() && usable.size() < c.size(), "index failure not isolated");
    std::cout
        << "PASS retention, snapshots, " << deltas
        << " direct deltas, virtual reads, restore, corruption, low space, delete, GC, replacement\n";
}
} // namespace
int main(int argc, char **argv) {
    auto root = fs::temp_directory_path() / guid();
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--hold") {
            FileLock lock(shelf_dir(fs::current_path()) / L"worker.lock");
            std::cout << "locked" << std::endl;
            Sleep(12000);
            return 0;
        }
        if (argc == 2 && (std::string_view(argv[1]) == "--fixture" ||
                          std::string_view(argv[1]) == "--host-fixture")) {
            bool host = std::string_view(argv[1]) == "--host-fixture";
            auto dir = shelf_dir(fs::current_path());
            check(fs::create_directories(dir), "fixture directory already exists");
            Bytes sample(chunk, 0);
            std::string seed = "HOI4txt";
            std::copy(seed.begin(), seed.end(), sample.begin());
            put(dir.parent_path() / "Test save.hoi4", sample);
            if (host)
                put(dir.parent_path() / "Second.hoi4", sample);
            Catalog entries;
            compact(dir.parent_path(), dir, entries, 0);
            check(entries.size() == (host ? 2u : 1u), "fixture creation failed");
            if (host)
                std::ofstream(dir / "fixture.ready") << "ok";
            return 0;
        }
        tests(root);
        fs::remove_all(root);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << " in " << root << "\n";
        return 1;
    }
}
