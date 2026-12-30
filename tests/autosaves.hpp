#pragma once

// A game made of plain memory, driven by calls instead of frames.
struct FakeGame {
    struct Posted {
        void *command;
        char ai;
    };
    static inline std::vector<Posted> posted;
    static inline u64 clock = 0;
    static inline bool writes = true;
    static inline char session[0x80], app;
    static inline const void *server;
    static inline std::function<void()> published;
    static inline int saves = 0, descriptions = 0;
    static char post(void *, void *command, char ai) {
        posted.push_back({command, ai});
        return 1;
    }
    static void frame(char *) {}
    static char relation(char *status, char) {
        put(status, 0x2e8, static_cast<void *>(status));
        return 1;
    }
    static void *describe(void *info) {
        put(static_cast<char *>(info), 0x38, u64(15));
        ++descriptions;
        return info;
    }
    static void forget(void *) { --descriptions; }
    static char write(void *to, void *info, u64) {
        check(to == &app && descriptions == 1 &&
                  GameHost::at<u64>(info, 0x30) == strlen(static_cast<char *>(info) + 0x20) &&
                  !strcmp(static_cast<char *>(info) + 0x20, "shelf_auto.hoi4"),
              "wrong save description");
        if (!writes)
            return 0;
        ++saves;
        if (published)
            published();
        return 1;
    }
    // Addresses of these stand for the virtual tables.
    char diplomacy, declare, justify, join, assign, army, front, theater, disband, tick, ping, other, local,
        remote;
    alignas(8) char idler_memory[0x700]{}, state_memory[0x600]{};
    char *idler = idler_memory, *state = state_memory;
    GameHost host;
    static void become_idler(char *memory) {
        static void *(*methods[0x380 / 8])(void *);
        methods[0x88 / 8] = [](void *) { return static_cast<void *>(session); };
        methods[0x378 / 8] = [](void *) { return static_cast<void *>(&app); };
        put(memory, 0, &methods);
    }
    FakeGame() {
        posted.clear();
        clock = 1'000'000;
        writes = true;
        published = {};
        saves = descriptions = 0;
        server = &local;
        put(session, 0x3c, 1);
        put(session, 0x40, static_cast<const void *>(&server));
        put(state_memory, 0x524, 7);
        become_idler(idler_memory);
        host.post = post;
        host.frame = frame;
        host.relation = relation;
        host.describe = describe;
        host.forget = forget;
        host.write = write;
        host.idler = &idler;
        host.state = &state;
        host.diplomacy = &diplomacy;
        host.declare = &declare;
        host.justify = &justify;
        host.join = &join;
        host.assign = &assign;
        host.army = &army;
        host.front = &front;
        host.theater = &theater;
        host.disband = &disband;
        host.tick = &tick;
        host.ping = &ping;
        host.local = &local;
        host.now = [] { return clock; };
    }
    void hour(int value) { put(state, 0x468, value); }
    template <class T> static void put(char *p, size_t offset, T value) {
        memcpy(p + offset, &value, sizeof value);
    }
};
struct FakeOrder {
    alignas(8) char bytes[0x60]{}, action[0x40]{};
    explicit FakeOrder(const char *kind, int count = 0) {
        FakeGame::put(bytes, 0, kind);
        FakeGame::put(bytes, 0x30, count);
        FakeGame::put(bytes, 0x38, count);
    }
    FakeOrder(const FakeGame &game, const char *what, int recipient) : FakeOrder(&game.diplomacy) {
        FakeGame::put(bytes, 0x28, static_cast<char *>(action));
        FakeGame::put(action, 0, what);
        FakeGame::put(action, 0x1c, recipient);
    }
};
struct FakeRelation {
    alignas(8) char status[0x300]{}, owner[0x300]{}, first[0x10]{};
    FakeRelation(int a, int b) {
        FakeGame::put(status, 0x50, b);
        FakeGame::put(status, 0x1f0, static_cast<char *>(owner));
        FakeGame::put(owner, 0x2d0, static_cast<char *>(first));
        FakeGame::put(first, 8, a);
    }
};

void autosave_tests(const fs::path &dir) {
    fs::create_directories(dir);
    Settings events;
    using T = SaveTrigger;
    constexpr T::Choice all[] = {T::declare, T::attacked, T::war_started, T::justify, T::reorganize, T::theater};
    for (auto choice : all)
        events.save_triggers.add(choice);
    auto now = [] {
        FILETIME t;
        GetSystemTimeAsFileTime(&t);
        return ticks(t);
    };
    auto forwarded = [](std::initializer_list<FakeOrder *> orders) {
        return FakeGame::posted.size() == orders.size() &&
               std::equal(orders.begin(), orders.end(), FakeGame::posted.begin(),
                          [](auto *order, auto &sent) { return order->bytes == sent.command; });
    };
    {
        FakeGame game;
        AutoSaves saves(game.host, events, dir);
        FakeOrder early(game, &game.declare, 9);
        saves.frame(game.idler); // Learns the main thread.
        saves.post(game.session, early.bytes, 0);
        check(forwarded({&early}), "acted outside a campaign");
        saves.set_active(true);
        game.posted.clear();
        FakeOrder declare(game, &game.declare, 9), later(&game.other), tick(&game.tick);
        FakeOrder ai(&game.army, 40);
        check(saves.post(game.session, declare.bytes, 0) == 1, "held order reported as refused");
        saves.post(game.session, later.bytes, 0);
        check(forwarded({}), "order overtook its save");
        saves.post(game.session, tick.bytes, 0);
        std::thread([&] { saves.post(game.session, ai.bytes, 1); }).join();
        check(forwarded({&tick, &ai}) && !game.saves, "clock or AI held");
        game.published = [&] { check(game.posted.size() == 2, "released before the write"); };
        saves.frame(game.idler);
        game.published = {};
        check(forwarded({&tick, &ai, &declare, &later}) && game.saves == 1, "order sequence");
        check(!saves.take(now() - 600'000'000).before, "label on an older file");
        auto label = saves.take(now());
        check(label.before == war && !label.after && !saves.take(now()).before, "war label");
        // The same war then starts. Its earlier save is enough.
        FakeRelation relation(7, 9);
        saves.relation(relation.status, 1);
        saves.frame(game.idler);
        check(game.saves == 1, "declared war saved twice");
    }
    {
        FakeGame game;
        AutoSaves saves(game.host, events, dir);
        saves.frame(game.idler);
        saves.set_active(true);
        FakeOrder small(&game.army, 9), assign(&game.assign, 10), front(&game.front, 24);
        FakeOrder goal(game, &game.justify, 9), theater(&game.theater, 1);
        saves.post(game.session, small.bytes, 0);
        check(forwarded({&small}), "small order held");
        saves.post(game.session, assign.bytes, 0);
        saves.frame(game.idler);
        check(forwarded({&small, &assign}) && game.saves == 1 && saves.take(now()).before == fronts,
              "large order");
        saves.post(game.session, front.bytes, 0);
        check(forwarded({&small, &assign, &front}), "saved every step of a reorganization");
        saves.post(game.session, goal.bytes, 0);
        Labels seen;
        game.published = [&] { seen = saves.take(now()); }; // The history is faster.
        saves.frame(game.idler);
        game.published = {};
        check(game.saves == 2 && seen.before == justify && !saves.take(now()).before, "justification");
        game.clock += 60'000;
        saves.post(game.session, theater.bytes, 0);
        check(game.posted.size() == 4, "theater order not held");
        saves.frame(game.idler);
        check(game.saves == 3 && game.posted.size() == 5, "theater order");
    }
    {
        // Other countries' orders matter only when they target the player.
        FakeGame game;
        AutoSaves saves(game.host, events, dir);
        saves.frame(game.idler);
        saves.set_active(true);
        FakeOrder elsewhere(game, &game.declare, 9), attack(game, &game.declare, 7);
        std::thread([&] {
            saves.post(game.session, elsewhere.bytes, 1);
            saves.post(game.session, attack.bytes, 1);
        }).join();
        check(forwarded({&elsewhere}), "attack on the player not held");
        saves.frame(game.idler);
        check(forwarded({&elsewhere, &attack}) && game.posted[1].ai == 1 &&
                  saves.take(now()).before == war,
              "AI order changed on release");
        // The attack arrives while the game writes the save for another order.
        FakeOrder goal(game, &game.justify, 9);
        saves.post(game.session, goal.bytes, 0);
        game.published = [&] { saves.post(game.session, attack.bytes, 1); };
        saves.frame(game.idler);
        game.published = {};
        check(game.posted.size() == 4 && saves.take(now()).before == (justify | war),
              "label missed a late order");
    }
    {
        // A war without an order: save right after it starts, once.
        FakeGame game;
        AutoSaves saves(game.host, events, dir);
        saves.frame(game.idler);
        saves.set_active(true);
        FakeRelation foreign(3, 4), first(9, 7), second(7, 8);
        saves.relation(foreign.status, 1);
        saves.frame(game.idler);
        check(game.saves == 0, "saved a foreign war");
        saves.relation(first.status, 1);
        saves.relation(second.status, 1);
        saves.frame(game.idler);
        auto label = saves.take(now());
        check(game.saves == 1 && label.after == war && !label.before, "scripted war");
        game.clock += 60'000;
        saves.relation(first.status, 1); // Already at war.
        saves.frame(game.idler);
        check(game.saves == 1, "existing war saved again");
    }
    {
        // Leaving one trigger out of the list affects no other.
        for (auto off : all)
            for (auto event : all) {
                FakeGame game;
                auto config = events;
                config.save_triggers.bits &= ~(1u << off);
                AutoSaves saves(game.host, config, dir);
                saves.frame(game.idler);
                saves.set_active(true);
                FakeOrder declare(game, &game.declare, 9), attack(game, &game.declare, 7);
                FakeOrder goal(game, &game.justify, 9), large(&game.army, 10), disband(&game.disband);
                FakeRelation relation(9, 7);
                if (event == T::war_started)
                    saves.relation(relation.status, 1);
                else if (event == T::attacked)
                    std::thread([&] { saves.post(game.session, attack.bytes, 1); }).join();
                else
                    saves.post(game.session,
                               (event == T::declare      ? declare
                                : event == T::justify    ? goal
                                : event == T::reorganize ? large
                                                                       : disband)
                                   .bytes,
                               0);
                saves.frame(game.idler);
                check(game.saves == (event != off) &&
                          game.posted.size() == (event != T::war_started),
                      "trigger list");
                if (off == T::declare && event == off) {
                    saves.relation(relation.status, 1);
                    saves.frame(game.idler);
                    check(!game.saves, "ignored declaration saved as a scripted war");
                }
            }
    }
    {
        // The schedule needs no event saves and no order.
        FakeGame game;
        Settings config;
        config.checkpoints = true;
        config.checkpoint_days = 2;
        AutoSaves saves(game.host, config, dir);
        auto step = [&](int hour) {
            game.hour(hour);
            saves.frame(game.idler);
            return game.saves;
        };
        step(5000);
        check(step(9000) == 0, "checkpoint outside a campaign");
        saves.set_active(true);
        check(step(10000) == 0 && step(10047) == 0 && step(10048) == 1 && step(10048) == 1 &&
                  step(10095) == 1 && step(10096) == 2,
              "checkpoint interval");
        auto label = saves.take(now());
        check(!label.before && !label.after, "label on a checkpoint");
        check(step(10010) == 2 && step(10057) == 2 && step(10058) == 3, "checkpoint after an earlier load");
        // Loading a later save than the last checkpoint is a rewind too.
        check(step(10080) == 3 && step(10070) == 3 && step(10106) == 3 && step(10118) == 4,
              "rewind within the interval");
        saves.set_active(false);
        saves.set_active(true);
        check(step(20000) == 4 && step(20048) == 5, "new campaign inherited the schedule");
        game.writes = false;
        config.checkpoint_days = 30;
        AutoSaves monthly(game.host, config, dir);
        monthly.set_active(true);
        auto later = [&](int hour) {
            game.hour(hour);
            monthly.frame(game.idler);
            return game.saves;
        };
        later(0);
        later(720);
        game.writes = true;
        check(later(743) == 5 && later(744) == 6 && later(745) == 6, "failed checkpoint not repeated");
        game.state[0xc0] = 1;
        check(later(9000) == 6, "checkpoint in an Ironman campaign");
        game.state[0xc0] = 0;
        game.put(game.session, 0x3c, 0);
        check(later(9001) == 6, "checkpoint before the session is ready");
        game.put(game.session, 0x3c, 1);
        game.server = &game.remote;
        check(later(9002) == 6, "checkpoint in a multiplayer session");
        game.server = &game.local;
        check(later(9003) == 7 && !game.descriptions, "checkpoint did not resume");
    }
    {
        // Two saves in a row keep their own labels.
        FakeGame game;
        AutoSaves saves(game.host, events, dir);
        saves.set_active(true);
        saves.frame(game.idler);
        FakeOrder declare(game, &game.declare, 9), goal(game, &game.justify, 9);
        u64 first = 0;
        game.published = [&] {
            first = now();
            Sleep(20); // The game still renames the file and cleans up.
        };
        saves.post(game.session, declare.bytes, 0);
        saves.frame(game.idler);
        game.published = {};
        Sleep(40);
        saves.post(game.session, goal.bytes, 0);
        saves.frame(game.idler);
        saves.frame(game.idler);
        check(saves.take(first).before == war && saves.take(now()).before == justify,
              "labels swapped between saves");
    }
    {
        // One write serves a due checkpoint and a held order.
        FakeGame game;
        auto config = events;
        config.checkpoints = true;
        AutoSaves saves(game.host, config, dir);
        saves.set_active(true);
        saves.frame(game.idler);
        game.hour(720);
        FakeOrder declare(game, &game.declare, 9);
        saves.post(game.session, declare.bytes, 0);
        saves.frame(game.idler);
        saves.frame(game.idler);
        check(game.saves == 1 && forwarded({&declare}) && saves.take(now()).before == war,
              "checkpoint and order saved apart");
    }
    {
        FakeGame game;
        AutoSaves saves(game.host, events, dir);
        saves.frame(game.idler);
        saves.set_active(true);
        FakeOrder declare(game, &game.declare, 9), next(game, &game.declare, 8);
        game.writes = false;
        saves.post(game.session, declare.bytes, 0);
        saves.frame(game.idler);
        check(forwarded({&declare}) && !saves.take(now()).before, "order lost when the save failed");
        game.writes = true;
        // The campaign ends while an order waits. Its objects no longer exist.
        saves.post(game.session, next.bytes, 0);
        saves.set_active(false);
        saves.frame(game.idler);
        saves.set_active(true);
        saves.frame(game.idler);
        check(forwarded({&declare}) && !game.saves, "order crossed campaigns");
        saves.post(game.session, next.bytes, 0);
        alignas(8) char replaced[0x700]{};
        game.become_idler(replaced);
        game.idler = replaced;
        saves.frame(game.idler);
        check(forwarded({&declare}) && !game.saves, "order reached a replaced session");
        // A new session's order arrives before a frame could drop the old batch.
        saves.post(game.session, declare.bytes, 0);
        alignas(8) char again[0x700]{};
        game.become_idler(again);
        game.idler = again;
        game.posted.clear();
        saves.post(game.session, next.bytes, 0);
        saves.frame(game.idler);
        check(forwarded({&next}) && game.saves == 1, "new order dropped with the old batch");
        // The log can still say single-player when a network session has begun.
        game.server = &game.remote;
        game.posted.clear();
        saves.post(game.session, declare.bytes, 0);
        FakeRelation joined(7, 9);
        saves.relation(joined.status, 1);
        saves.frame(game.idler);
        check(forwarded({&declare}) && game.saves == 1, "touched a multiplayer session");
        game.server = &game.local;
        game.posted.clear();
        game.state[0xc0] = 1;
        saves.post(game.session, next.bytes, 0);
        saves.frame(game.idler);
        check(forwarded({&next}) && game.saves == 1, "touched an Ironman campaign");
    }
    std::cout << "PASS event saves, trigger list, schedule, labels and campaign changes\n";
}
