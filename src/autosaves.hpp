#pragma once
#include "game.hpp"
#include <atomic>
#include <mutex>

// Saves the plugin makes by itself, on a schedule and around important events.
// All of them call the game's own save function on the main thread and go to one
// slot. The history keeps every version.
//
// Player orders and AI orders reach one submission function as command objects
// and run later. An important order is held until the save is written, which
// keeps the state from before it.
namespace shelf {
// Everything the logic touches in the game. Tests supply their own.
struct GameHost {
    // Submit a command. `ai` is set by the AI's wrappers and clear for the interface.
    using Post = char (*)(void *session, void *command, char ai);
    using Frame = void (*)(char *idler);                  // Runs after the session's update.
    using Relation = char (*)(char *status, char attack); // Creates one war relation.
    using Describe = void *(*)(void *info);               // Constructs a save description.
    using Forget = void (*)(void *info);                  // Destroys it.
    using Write = char (*)(void *app, void *info, u64 unused);
    Post post = nullptr;
    Frame frame = nullptr;
    Relation relation = nullptr;
    Describe describe = nullptr;
    Forget forget = nullptr;
    Write write = nullptr;
    char *const *idler = nullptr;
    char *const *state = nullptr;
    const void *diplomacy, *declare, *justify, *join;
    const void *assign, *army, *front, *theater, *disband;
    const void *tick, *ping;
    const void *local; // The server object of a single-player session.
    u64 (*now)() = [] { return u64(GetTickCount64()); };

    template <class T> static T at(const void *p, size_t offset) {
        T value;
        memcpy(&value, static_cast<const char *>(p) + offset, sizeof value);
        return value;
    }
    // Objects behind the in-game interface, through its own virtual getters.
    static void *part(char *idler, size_t slot) {
        return (*reinterpret_cast<void *(***)(void *)>(idler))[slot / 8](idler);
    }
    static void *session(char *idler) { return part(idler, 0x88); }
    // Write "save games/shelf_auto.hoi4" as an ordinary local save.
    bool save(char *idler) const {
        // Exactly fills the inline buffer of the game's string, so nothing is allocated.
        constexpr char name[] = "shelf_auto.hoi4";
        static_assert(sizeof name == 16);
        alignas(16) char info[0x400]{};
        auto app = part(idler, 0x378);
        if (!app)
            return false;
        describe(info);
        bool ok = false;
        if (at<u64>(info, 0x30) == 0 && at<u64>(info, 0x38) == 15) {
            const u64 length = 15;
            memcpy(info + 0x20, name, sizeof name);
            memcpy(info + 0x30, &length, sizeof length);
            ok = write(app, info, 0);
        }
        forget(info);
        return ok;
    }
};
struct SaveNote {
    Labels labels;
    u64 from, until; // File times that may belong to this save.
};

class AutoSaves {
    struct Order {
        void *session, *command;
        char ai;
    };
    GameHost &host;
    const Settings config;
    const SaveTrigger triggers;
    const int divisions;
    const int64_t interval; // In-game hours.
    const fs::path dir;
    std::mutex mutex;
    std::vector<Order> held;
    std::vector<SaveNote> notes;
    char *holder = nullptr; // The session interface the pending save belongs to.
    void *owner = nullptr;  // Its session.
    void *scheduled = nullptr;
    int64_t base = 0, last_hour = 0; // The in-game hour the schedule counts from, and the last one seen.
    Labels labels{};
    u64 last_reform = 0, last_war = 0;
    u64 finished = 0; // File time after the last write.
    unsigned epoch = 0, held_epoch = 0, scheduled_epoch = 0;
    bool active = false, requested = false;
    std::atomic<bool> joined{};
    std::atomic<DWORD> main_thread{};
    static constexpr u64 pause = 60'000;

    template <class T> static T at(const void *p, size_t offset) { return GameHost::at<T>(p, offset); }
    static u64 file_time() {
        FILETIME t;
        GetSystemTimeAsFileTime(&t);
        return (u64(t.dwHighDateTime) << 32) | t.dwLowDateTime;
    }
    int player() const {
        auto first = at<int>(*host.state, 0x520);
        return first > 0 ? first : at<int>(*host.state, 0x524);
    }
    // The log lags behind. Ask the session itself whether it is a local one.
    bool local(const void *session) const {
        if (!active || !session || !*host.state || !*host.idler)
            return false;
        auto server = at<const void *>(session, 0x40);
        return server && at<const void *>(server, 0) == host.local;
    }
    // The game's own timer checks the same session field before it saves.
    // An Ironman campaign is meant to have a single save.
    bool usable(const void *session) const {
        return local(session) && at<int>(session, 0x3c) && !(at<char>(*host.state, 0xc0) & 1);
    }
    bool recent(u64 last) const { return last && host.now() - last < pause; }
    uint8_t trigger(const void *command, bool ai) {
        auto kind = at<const void *>(command, 0);
        if (kind == host.diplomacy) {
            auto action = at<const void *>(command, 0x28);
            auto what = action ? at<const void *>(action, 0) : nullptr;
            const bool attacked = ai && what == host.declare && at<int>(action, 0x1c) == player();
            if (attacked || (!ai && (what == host.declare || what == host.join))) {
                // Even with the trigger off, the war that follows was announced.
                last_war = host.now();
                return (triggers.has(attacked ? SaveTrigger::attacked : SaveTrigger::declare)) ? war : 0;
            }
            return !ai && what == host.justify && triggers.has(SaveTrigger::justify) ? justify : 0;
        }
        if (ai || recent(last_reform))
            return 0;
        const bool large = (kind == host.assign && at<int>(command, 0x30) >= divisions) ||
                           ((kind == host.army || kind == host.front) && at<int>(command, 0x38) >= divisions);
        const bool theater = kind == host.theater || kind == host.disband;
        if (!(large && triggers.has(SaveTrigger::reorganize)) && !(theater && triggers.has(SaveTrigger::theater)))
            return 0;
        last_reform = host.now();
        return fronts;
    }
    // Drop whatever belonged to a campaign that no longer exists.
    void begin(void *session) {
        if (held_epoch == epoch && (!requested || (holder == *host.idler && owner == session)))
            return;
        held.clear();
        labels = {};
        requested = false;
        held_epoch = epoch;
    }
    void request(void *session, Labels why) {
        labels.before |= why.before;
        labels.after |= why.after;
        requested = true;
        holder = *host.idler;
        owner = session;
    }
    // Counts from the start or load. Going back in time starts a new count.
    bool due(void *session) {
        const int64_t hour = at<int>(*host.state, 0x468);
        if (scheduled != session || scheduled_epoch != epoch || hour < last_hour) {
            scheduled = session;
            scheduled_epoch = epoch;
            base = hour;
        }
        last_hour = hour;
        if (hour - base < interval)
            return false;
        base = hour;
        return true;
    }
    void say(const std::string &text) noexcept {
        try {
            log(dir, text);
        } catch (...) {
        }
    }

  public:
    AutoSaves(GameHost &game, const Settings &options, fs::path folder)
        : host(game), config(options), triggers(options.save_triggers),
          divisions(int(std::min<size_t>(options.reorganize_divisions, INT_MAX))),
          interval(int64_t(std::min<size_t>(options.checkpoint_days, INT_MAX)) * 24),
          dir(std::move(folder)) {}

    // Only a single-player campaign. A change invalidates orders still held.
    void set_active(bool on) {
        std::lock_guard lock(mutex);
        if (active == on)
            return;
        active = on;
        ++epoch;
        joined = false;
        last_reform = last_war = 0;
        say(on ? "Campaign saves on" : "Campaign saves off");
    }
    char post(void *session, void *command, char ai) noexcept {
        try {
            std::lock_guard lock(mutex);
            auto kind = at<const void *>(command, 0);
            // The clock keeps running. Later orders wait to keep their sequence.
            const bool own = !ai && GetCurrentThreadId() == main_thread;
            const bool clock = kind == host.tick || kind == host.ping;
            if (!clock && (own || ai) && usable(session)) {
                begin(session);
                auto why = trigger(command, ai);
                if (why || (own && !held.empty())) {
                    held.push_back({session, command, ai});
                    if (why)
                        request(session, {why, 0});
                    return 1;
                }
            }
        } catch (...) {
        }
        return host.post(session, command, ai);
    }
    void frame(char *idler) noexcept {
        main_thread = GetCurrentThreadId();
        save(idler);
        host.frame(idler);
    }
    char relation(char *status, char attack) noexcept {
        const bool existed = at<void *>(status, 0x2e8);
        auto result = host.relation(status, attack);
        if (!existed && result && *host.state) {
            auto owner = at<char *>(at<char *>(status, 0x1f0), 0x2d0);
            auto me = player();
            // Focuses, events and allies have no order to hold. Save right after.
            if (at<int>(owner, 8) == me || at<int>(status, 0x50) == me)
                joined = true;
        }
        return result;
    }
    // Labels for a version of the slot captured by the history, once.
    Labels take(u64 stamp) {
        std::lock_guard lock(mutex);
        std::erase_if(notes, [&](auto &note) { return note.until < stamp; });
        // The history can miss a version. The latest save before this time wrote the file.
        for (auto it = notes.rbegin(); it != notes.rend(); ++it)
            if (it->from <= stamp) {
                auto found = it->labels;
                notes.erase(std::next(it).base());
                return found;
            }
        return {};
    }

  private:
    // Write a pending or scheduled save, then let the held orders go.
    void save(char *idler) noexcept {
        std::vector<Order> orders;
        // File times can lag by some milliseconds, but not back into the last save.
        const auto from = std::max(file_time() - 1'000'000, finished);
        unsigned campaign;
        bool write, checkpoint = false;
        {
            std::lock_guard lock(mutex);
            const bool started = joined.exchange(false);
            if (!active)
                return;
            auto session = *host.idler == idler ? host.session(idler) : nullptr;
            write = usable(session);
            if (write) {
                if (started && triggers.has(SaveTrigger::war_started) && !recent(last_war)) {
                    begin(session);
                    last_war = host.now();
                    request(session, {0, war});
                }
                if (config.checkpoints && due(session)) {
                    begin(session);
                    request(session, {});
                    checkpoint = true;
                }
            }
            if (!requested)
                return;
            if (held_epoch != epoch || holder != idler || owner != session || !local(session)) {
                // The campaign is gone, and its orders with it.
                held.clear();
                labels = {};
                requested = false;
                return;
            }
            campaign = epoch;
            if (write) {
                // The history can see the file before the game's function returns.
                try {
                    notes.push_back({labels, from, UINT64_MAX});
                } catch (...) {
                }
            }
        }
        // Unlocked: other threads can still submit orders. Theirs wait for this save too.
        const bool written = write && host.save(idler);
        {
            std::lock_guard lock(mutex);
            finished = file_time();
            auto note = std::find_if(notes.begin(), notes.end(),
                                     [&](auto &n) { return n.from == from && n.until == UINT64_MAX; });
            if (note != notes.end()) {
                if (written) {
                    note->labels = labels;
                    note->until = finished + 300'000'000; // The accelerator can publish later.
                } else {
                    notes.erase(note);
                }
            }
            // Another campaign began during the write. The next frame sorts out what is left.
            if (campaign != epoch)
                return;
            // Try a failed checkpoint again after a day.
            if (checkpoint && !written)
                base -= std::max<int64_t>(interval - 24, 0);
            say(!written                         ? "Save failed: shelf_auto"
                : labels.before || labels.after ? "Event save " + labels.prefix()
                                                : "Checkpoint saved");
            labels = {};
            requested = false;
            orders.swap(held);
        }
        for (auto &order : orders)
            host.post(order.session, order.command, order.ai);
    }
};
} // namespace shelf
