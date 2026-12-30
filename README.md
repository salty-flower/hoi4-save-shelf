# HOI4 Save Shelf

[简体中文](README.zh-CN.md) · [Download preview](https://github.com/salty-flower/hoi4-save-shelf/releases) · [Installation and recovery](docs/installation.md)

Keep old campaigns in the normal Hearts of Iron IV load menu while saving disk space.
Save Shelf keeps the latest 30 local saves unchanged and compresses eligible older saves after a clean exit.
Loading a save reads only the blocks the game requests.

**Preview — make an independent backup first.**
Install the win64 ZIP manually once.
Verify the plugin starts, then set `archive=1` to allow removal of verified originals.
Deleting an archived save in game still takes effect with archiving disabled.

| Platform | Status |
| --- | --- |
| Windows x64 game on Proton Experimental | Tested with HOI4 1.20.2.1 |
| Windows x64 | Native gameplay verification pending |
| Native Linux executable | Restore archives before switching |

Use local single-player saves.
Cloud saves, multiplayer and Ironman are unverified.
A game update may break integration.
The included worker can [recover files offline](docs/installation.md#recover-and-uninstall).

## How it works

Each campaign has batches of up to ten saves.
Deltas use a single full snapshot and fall back to independent compression when smaller or equal.
Deleting a snapshot hides it while its dependents still need it.
[Archive format and failure handling](docs/archive-format.md)

## Build and test

On x86-64 Linux with Nix flakes, run `nix build`.
Find the ZIP and SHA-256 checksum in `result/release`.
Run `wine result/tests/shelf-tests.exe` for synthetic tests.
The CI Windows job also exercises the ZIP with a simulated host.
[Publishing](docs/publishing.md) · [Security](SECURITY.md) · [Apache-2.0](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
