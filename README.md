# HOI4 Save Shelf

[简体中文](README.zh-CN.md) · [Download preview](https://github.com/salty-flower/hoi4-save-shelf/releases) · [Installation and recovery](docs/installation.md)

Keep old campaigns in the normal Hearts of Iron IV load menu while saving disk space.
Save Shelf protects autosaves and keeps the newest 30 manual saves by default and compresses eligible older saves after a clean exit.
Loading a save reads only the blocks the game requests.

Enable [optional history](docs/installation.md#optional-save-history) to revisit overwritten manual saves and rotated autosaves.
Event labels identify nearby saves in the normal load menu.
[Independent checkpoints](docs/installation.md#independent-checkpoints) can save on a schedule without the game's own autosave.
[Event saves](docs/installation.md#event-saves) save around wars, war goal justifications and large reorganizations.
Set the interval and list the events in `plugins/hoi4_shelf.toml`.
History occupies additional disk space until you delete versions.

**Preview — make an independent backup first.**
Install the win64 ZIP manually once.
Verify the plugin starts, then set `archive = true` in `plugins/hoi4_shelf.toml` to allow removal of verified originals.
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

Each campaign and save format has its own batches of up to ten saves.
A delta must save at least 25% over independent compression, or the save becomes the next snapshot.
See the [snapshot experiment](docs/snapshot-experiment.md).
Deleting a snapshot hides it while its dependents still need it.
[Archive format and failure handling](docs/archive-format.md)

Change `keep_manual` to adjust how many manual originals to keep alongside autosaves.
See [all configuration options](docs/installation.md#configuration).

## Build and test

Run `prek install` once to enable the configuration check before each commit.
CI runs the same `nix-instantiate --eval --strict config/check.nix` check against the C++ option registry, shipped TOML and both guides.

On x86-64 Linux with Nix flakes, run `nix build`.
Find the ZIP and SHA-256 checksum in `result/release`.
Run `wine result/tests/shelf-tests.exe` for synthetic tests.
The CI Windows job also exercises the ZIP with a simulated host.
[Publishing](docs/publishing.md) · [Security](SECURITY.md) · [Apache-2.0](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
