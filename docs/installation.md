# HOI4 Save Shelf · Installation and recovery

[Releases](https://github.com/salty-flower/hoi4-save-shelf/releases) · [简体中文](https://github.com/salty-flower/hoi4-save-shelf/blob/main/docs/installation.zh-CN.md)

**Back up your entire local save folder separately before enabling compression.**
This preview removes verified originals.
One damaged snapshot can affect several saves.
Use local single-player saves only.
The Windows x64 build was tested with HOI4 1.20.2.1 under Proton Experimental.
Native Windows gameplay, Ironman, cloud saves and multiplayer are unverified.
Custom user directories are unsupported.

## Find your files

* **Game** — Steam → Library → Hearts of Iron IV → Manage → Browse local files.
  Confirm this folder contains `hoi4.exe`.
* **Saves** — under your Windows Documents folder, open
  `Paradox Interactive\Hearts of Iron IV\save games`.
  Back up this whole folder, including `Save Shelf` and its marker files.
* **Linux** — force Proton in Steam Properties → Compatibility.
  Wait for the Windows game download and check for `hoi4.exe` again.
  Set Launch Options to `WINEDLLOVERRIDES="version=n,b" %command%`.
  Documents normally lives under `steamapps/compatdata/394360/pfx/drive_c/users/steamuser/Documents` in the Steam library.
  Follow any symlinks to the actual saves.
  Native Linux cannot read archived entries, even with shared saves.

## Install once

1. Close HOI4 and wait for any previous worker to exit.
   Extract the win64 release ZIP to a temporary folder.
   A Workshop subscription or playset entry alone cannot install the plugin.
2. Merge the extracted `plugins` directory into the game folder.
   Check for `plugins/hoi4_shelf.dll`, `plugins/hoi4_shelf_worker.exe` and `plugins/hoi4_shelf.toml` in the game folder.
   Avoid a nested `plugins/plugins` folder.
3. If you already use a compatible loader, keep it.
   Otherwise copy only `optional-loader/version.dll` beside `hoi4.exe`.
   Never overwrite another loader or change Windows system files.
   The performance accelerator itself is optional.
4. Leave `archive = false` for the first launch.
   Reach the main menu and look in `save games/Save Shelf/shelf.log` for a new `Ready` or `Mounted` line.
   Quit normally.
5. To opt in, set `archive = true` under `[shelf]` in the TOML file.
   For uninterrupted compression, let `hoi4_shelf_worker.exe` finish before relaunching.
   With more manual saves than your retention setting, check for `Full` or `Delta` log entries and load an older save from the normal local list.

## Configuration

Edit `plugins/hoi4_shelf.toml` while the game and worker are closed.
Keep both options under `[shelf]`.

<!-- shelf-options -->
| Option | Default | Meaning |
| --- | --- | --- |
| `archive` | `false` | Set to `true` to compress eligible old local saves after a clean exit and remove verified originals. Set to `false` to stop automatic compression while retaining access to archived saves. |
| `keep_manual` | `30` | Positive integer. Keep this many of the newest manual saves by modification time across all campaigns, in addition to every recognized autosave. |
<!-- shelf-options -->

With seven autosaves and `keep_manual = 1`, all seven and the latest manual save stay uncompressed.
Save Shelf excludes `autosave.hoi4`, numbered variants such as `autosave_6.hoi4`, `oldautosave.hoi4` and `olderautosave.hoi4`.
Reserved names also protect manually named files.
The game controls rotation.
Increasing the setting does not unpack existing archives.
Restore any previously archived autosaves before relying on rotation.

TOML takes precedence over the old `hoi4_shelf.ini`.
Without TOML, the old `[shelf]` setting `archive=1` still works with the default manual count.
Invalid TOML, unknown keys and invalid values disable automatic compression and are logged in `plugins/shelf.log`.

## Use and troubleshooting
Older saves are grouped by campaign and format in batches of up to ten.
When a delta would save less than 25% over a full archive, the worker starts a new batch.
The worker keeps unsupported files and originals that would not shrink.
Reading uses 1 MiB blocks without a temporary uncompressed save.
Compression, recovery and new saves still require free space.
If space runs low, clear space elsewhere and retry.
Recovery needs the original sizes plus at least 64 MiB of headroom.

If you restart while compression is running, unfinished saves stay in their original files.
On Proton the new session may be unable to start the worker.
After limited retries the plugin logs `Worker deferred`.
Keep `archive = true` and let the old worker finish.
The next session with a working helper rescans the folder on clean exit and uses the current retention setting.
You do not need to save again.
If deferral repeats on a fresh launch, check both logs and confirm the worker EXE is installed.

Use the game to delete or overwrite saves.
Even with automatic compression off, deletion still applies and recovery skips deleted names.
A hidden base remains until its last dependent disappears.
Never remove individual archive files or markers manually.

If no new log appears, check `plugins/shelf.log`, the loader log, file layout and Proton options.
If startup reports unsupported PhysFS exports after an update, use offline recovery.
If deletion fails, keep the archives and check the log before trying again.

## Recover and uninstall

Set `archive = false` and close the game before recovery.
Wait for the previous worker to exit, including in other Wine prefixes.
Existing files must match content and timestamp.
Different or ambiguous names (including case collisions) cause incomplete recovery.
For case-only archive collisions, request one exact spelling at a time in separate backup copies.
Keep all archives and inspect conflicts on a separate backup before uninstalling.

* **Through the game** — create UTF-8 `plugins/hoi4_shelf_restore.txt`.
  On line one put the exact filename including `.hoi4`, or `*` for all.
  Start the game and exit normally.
  Wait for the worker, check the log for `Restore finished`, then remove the request file.
* **Offline** — with the game closed, open PowerShell in the game folder.
  The worker can also run from a freshly extracted ZIP, without a working game or loader.
  Adjust the path for a backup or redirected Documents folder.

```powershell
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Paradox Interactive\Hearts of Iron IV\save games'
& .\plugins\hoi4_shelf_worker.exe --restore "$saves" '*' | Out-Null
$LASTEXITCODE
```

On Linux with Wine installed, use the absolute path to the actual saves.
For example, from the extracted ZIP with a shared native save folder:

```sh
saves="$HOME/.local/share/Paradox Interactive/Hearts of Iron IV/save games"
wine plugins/hoi4_shelf_worker.exe --restore "$(winepath -w "$saves")" '*'
```

Replace `'*'` with a quoted filename to restore one save.
The worker has no window.
Exit code 1 means failure or partial recovery.
Inspect both logs, check for conflicts, and verify the recovered files in game.

Before uninstalling, switching to native Linux or replacing a Proton prefix, restore all and verify the copies.
For upgrades replace only the Shelf DLL and EXE, preserving your TOML or legacy INI.
To uninstall remove those two files, the Shelf TOML and any legacy INI and any request file.
Keep shared loaders, other plugins and the archive backup.
Unsubscribing does not remove manually installed files.
