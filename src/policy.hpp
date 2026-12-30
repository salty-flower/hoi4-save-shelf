#pragma once
#include "shelf.hpp"
#include <span>

namespace shelf {
enum class SaveFormat { unknown, text, binary };
inline SaveFormat save_format(std::span<const unsigned char> bytes) {
    if (bytes.size() < 7)
        return SaveFormat::unknown;
    if (!std::memcmp(bytes.data(), "HOI4txt", 7))
        return SaveFormat::text;
    if (!std::memcmp(bytes.data(), "HOI4bin", 7))
        return SaveFormat::binary;
    return SaveFormat::unknown;
}

// Compare the complete serialized candidates. A marginal saving today
// can cost more than refreshing the dictionary for subsequent saves.
inline bool worthwhile_delta(u64 full, u64 delta) {
    return delta <= (full / 4) * 3 + (full % 4) * 3 / 4;
}

struct SnapshotPlan {
    Entry base;
    u64 ordinal = 0;
};
class SnapshotPolicy {
    struct Usage {
        u64 last = 0;
        size_t count = 1; // Includes the snapshot.
        void append(u64 ordinal) {
            last = std::max(last, ordinal);
            ++count;
        }
    };
    struct Batch {
        Entry snapshot;
        Usage used;
    };
    std::map<std::pair<std::string, SaveFormat>, Batch> latest;

  public:
    SnapshotPolicy() = default;
    explicit SnapshotPolicy(const Catalog &entries) {
        // H4SHELF1 stores a direct base ID but no format flag. Only a
        // snapshot's first block needs decoding, even for old mixed batches.
        std::map<std::string, Usage> used;
        for (auto &[_, a] : entries)
            if (*a->h.base)
                used[a->h.base].append(a->h.ordinal);
        for (auto &[id, a] : entries) {
            if (a->hidden || *a->h.base || !*a->h.game)
                continue;
            try {
                auto format = save_format(a->decode(0));
                if (format == SaveFormat::unknown)
                    continue;
                auto &batch = latest[{a->h.game, format}];
                if (!batch.snapshot || a->h.ordinal > batch.snapshot->h.ordinal) {
                    batch = {a, used[id]};
                    batch.used.last = std::max(batch.used.last, a->h.ordinal);
                }
            } catch (const std::exception &e) {
                log(a->path.parent_path(), "Skipped snapshot " + id + " - " + e.what());
            }
        }
    }

    SnapshotPlan plan(const std::string &game, SaveFormat format) const {
        auto it = latest.find({game, format});
        if (it == latest.end())
            return {};
        auto &[base, used] = it->second;
        check(used.last != UINT64_MAX, "archive ordinal exhausted");
        auto next = used.last + 1;
        // Ordinal gaps survive deletion of an intermediate delta. Count
        // dependencies too, in case legacy entries have duplicate ordinals.
        bool room = used.count < group && next - base->h.ordinal < group;
        return {room && !base->hidden ? base : nullptr, next};
    }

    // Only advance after publishing and verifying the selected candidate.
    void accept(const Entry &saved, SaveFormat format) {
        if (!*saved->h.game || format == SaveFormat::unknown)
            return;
        auto &batch = latest[{saved->h.game, format}];
        if (*saved->h.base)
            batch.used.append(saved->h.ordinal);
        else
            batch = {saved, Usage{saved->h.ordinal}};
    }
};
} // namespace shelf
