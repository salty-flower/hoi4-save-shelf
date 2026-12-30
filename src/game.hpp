#pragma once
#include "log_tail.hpp"
#include <bcrypt.h>

// What the plugin knows about the running game: one exact build, its private
// addresses, and whether the current campaign is a single-player one.
namespace shelf {
// Private addresses relative to the image base. The classes are identified by
// their virtual tables.
struct GameAddresses {
    u32 post, frame, relation;
    u32 describe, forget, write;
    u32 idler, state;
    u32 diplomacy, declare, justify, join;
    u32 assign, army, front, theater, disband;
    u32 tick, ping;
    u32 local;
};
// Compare the whole file: after a game update, a pattern match could land on
// unrelated code.
struct GameBuild {
    const char *version;
    const char *sha256;
    u32 image_size;
    GameAddresses addresses;
};
constexpr GameBuild supported_builds[] = {
    {"1.20.2.1",
     "d4584fdaf6593ca08696715c8fb773a87bde28727c92b6b7f796c9b01aab16fe",
     0x38b5000,
     {.post = 0x22ce230,
      .frame = 0xe41430,
      .relation = 0xd86860,
      .describe = 0xc18960,
      .forget = 0xc18a40,
      .write = 0xe14ef0,
      .idler = 0x33ee488,
      .state = 0x33ee030,
      .diplomacy = 0x2a13cb8,
      .declare = 0x2a13e48,
      .justify = 0x2a142b8,
      .join = 0x2a15008,
      .assign = 0x2a91fb0,
      .army = 0x2a917e0,
      .front = 0x2a929d8,
      .theater = 0x2ab8240,
      .disband = 0x2ab83d0,
      .tick = 0x2a00070,
      .ping = 0x27aa888,
      .local = 0x2bd9e90}},
};
inline std::string sha256(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    check(bool(in), "cannot read game executable");
    struct Hash {
        BCRYPT_ALG_HANDLE algorithm{};
        BCRYPT_HASH_HANDLE state{};
        ~Hash() {
            if (state)
                BCryptDestroyHash(state);
            if (algorithm)
                BCryptCloseAlgorithmProvider(algorithm, 0);
        }
    } hash;
    check(BCryptOpenAlgorithmProvider(&hash.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
              BCryptCreateHash(hash.algorithm, &hash.state, nullptr, 0, nullptr, 0, 0) >= 0,
          "SHA-256 unavailable");
    Bytes buffer(chunk);
    while (in) {
        in.read(reinterpret_cast<char *>(buffer.data()), buffer.size());
        check(BCryptHashData(hash.state, buffer.data(), ULONG(in.gcount()), 0) >= 0, "SHA-256 failed");
    }
    check(in.eof(), "cannot read game executable");
    std::array<unsigned char, 32> digest;
    check(BCryptFinishHash(hash.state, digest.data(), digest.size(), 0) >= 0, "SHA-256 failed");
    std::string out;
    for (auto byte : digest) {
        out += "0123456789abcdef"[byte >> 4];
        out += "0123456789abcdef"[byte & 15];
    }
    return out;
}
inline const GameBuild &game_build(HMODULE game) {
    auto base = reinterpret_cast<char *>(game);
    auto headers = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(
        base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
    wchar_t exe[32768];
    auto length = GetModuleFileNameW(game, exe, 32768);
    check(length && length < 32768, "game path unavailable");
    auto digest = sha256(exe);
    for (auto &build : supported_builds)
        if (digest == build.sha256 && headers->OptionalHeader.SizeOfImage == build.image_size)
            return build;
    throw std::runtime_error("unsupported game build " + digest);
}

// Follow the game's own log to notice launches and returns to the main menu.
class LaunchGate {
    LogTail game;
    enum class Mode { menu, single, multi } mode = Mode::menu;
    unsigned launched = 0;

  public:
    // Every launch from the main menu writes one of these lines. Leaving a session
    // writes the reset, but loading another save within it writes neither.
    void line(std::string_view row) {
        if (row.ends_with("Resetting gamestate"))
            mode = Mode::menu;
        if (row.find("Launching SINGLEPLAYER-game") != row.npos) {
            mode = Mode::single;
            ++launched;
        }
        if (row.find("Launching MULTIPLAYER-game") != row.npos)
            mode = Mode::multi;
    }
    // A log from an earlier session stays on disk until the game replaces it.
    void read(const fs::path &log, u64 since) {
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (GetFileAttributesExW(log.c_str(), GetFileExInfoStandard, &info) &&
            ((u64(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime) >=
                since)
            game.read(
                log, [&](std::string_view row) { line(row); }, [&] { mode = Mode::menu; });
    }
    unsigned launches() const { return launched; }
    bool single_player() const { return mode == Mode::single; }
};
} // namespace shelf
