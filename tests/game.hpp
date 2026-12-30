#pragma once

void game_tests(const fs::path &root) {
    fs::create_directories(root);
    auto file = root / "game.log";
    std::ofstream(file) << "[[ Launching SINGLEPLAYER-game ]]\n";
    LaunchGate gate;
    gate.read(file, UINT64_MAX);
    check(!gate.single_player(), "read a log from an earlier session");
    gate.read(file, 0);
    check(gate.single_player() && gate.launches() == 1, "missed a launch");
    auto add = [&](const char *text) {
        std::ofstream(file, std::ios::app) << text;
        gate.read(file, 0);
        return gate.single_player();
    };
    check(!add("[t][1936.01.13.09]: Resetting gamestate\n"), "gate survived leaving the session");
    check(!add("\t\t[[ Launching MULTIPLAYER-game ]]\n"), "gate opened for multiplayer");
    check(add("\t\t[[ Launching SINGLEPLAYER-game ]]\n") && gate.launches() == 2,
          "gate missed a new session");
    std::ofstream(file) << "menu\n";
    gate.read(file, 0);
    check(!gate.single_player(), "gate survived a log restart");

    std::ofstream(root / "abc", std::ios::binary) << "abc";
    check(sha256(root / "abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "SHA-256");
    bool rejected = false;
    try {
        game_build(GetModuleHandleW(nullptr));
    } catch (const std::exception &) {
        rejected = true;
    }
    check(rejected, "unknown executable accepted");

    // The plugin's own slot is newer, yet the only manual save stays.
    auto dir = shelf_dir(root), saves = dir.parent_path();
    fs::create_directories(dir);
    auto text = "HOI4txt\r\ngame_unique_id=\"" + guid() + "\"\r\n" + std::string(8192, 'm') +
                "\r\nchecksum=\"" + std::string(32, 'a') + "\"";
    for (auto name : {"manual.hoi4", "shelf_auto.hoi4"})
        put(saves / name, Bytes(text.begin(), text.end()));
    fs::last_write_time(saves / "manual.hoi4", fs::file_time_type::clock::now() - std::chrono::hours(1));
    auto entries = catalog(dir);
    compact(saves, dir, entries, 1);
    check(fs::exists(saves / "manual.hoi4") && fs::exists(saves / "shelf_auto.hoi4") &&
              own_slot(L"Shelf_Auto") && !own_slot(L"shelf_auto2"),
          "own slot counted as a manual save");
    std::cout << "PASS launch gate, exact build and protection of the plugin's own slot\n";
}
