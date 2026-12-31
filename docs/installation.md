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
Keep all options under `[shelf]`.

<!-- shelf-options -->
| Option | Default | Meaning |
| --- | --- | --- |
| `archive` | `false` | Set to `true` to compress eligible old local saves after a clean exit and remove verified originals. Set to `false` to stop automatic compression while retaining access to archived saves. |
| `keep_manual` | `30` | Positive integer. Keep this many of the newest manual saves by modification time across all campaigns, in addition to every recognized autosave. |
| `history` | `false` | Also retain compressed versions of local automatic and manual saves during play. Independent of `archive`. Requires a game restart. |
| `stream_capture` | `false` | Experimental. Capture bytes the game writes to a temporary save from several threads, up to 256 MiB per save, and use them for history. Requires `history = true` and a game restart. |
| `checkpoints` | `false` | Save the campaign on a schedule, independently of the game's autosave. Requires `history = true`, HOI4 1.20.2.1 and a game restart. |
| `checkpoint_days` | `30` | Positive integer. In-game days between checkpoints. |
| `save_triggers` | `[]` | List of events that make the game save, any of `"declare"`, `"attacked"`, `"war_started"`, `"justify"`, `"reorganize"` and `"theater"`. See [event saves](#event-saves). An empty list turns them off. Requires `history = true`, HOI4 1.20.2.1 and a game restart. |
| `reorganize_divisions` | `10` | Positive integer. Divisions in one order that count as `"reorganize"`. |
| `mark_war` | `true` | Label the saves around a declaration of war involving the player. Requires history and Event Markers. |
| `mark_peace` | `true` | Label the start and end of a peace conference involving the player. Requires history and Event Markers. |
| `mark_justification` | `true` | Label the first observed daily pulse of a player war goal justification. Requires history and Event Markers. |
| `mark_fronts` | `true` | Compare player unit assignments between consecutive text history saves. Requires history. |
| `front_threshold` | `12` | Minimum number of existing player units with changed assignments to label a front reorganization. Positive integer. |
| `save_name` | `"{label} {name}"` | Name of a history save in the load menu. See [custom names](#custom-names). Requires a game restart. |
| `label_names` | `[shelf.label_names]` | Table with the texts of `"war"`, `"talks"`, `"peace"`, `"justify"`, `"fronts"`, `"before"` and `"after"`. Keep it at the end of the file. |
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

## Optional save history

Set `history = true` and restart to keep compressed versions of automatic and manual saves.
Leave `archive = false` to retain the normal originals.
Save twice to the same slot, then reopen the local load menu and look for `SS-` entries.
The game date is the actual save date.
The suffix records UTC file time and a short identifier.
Delete unwanted versions in game. History has no automatic expiry or `keep_manual` limit.

By default the plugin reads finalized local saves into memory and verifies the compressed copy before publishing it.
It cannot rescue a failed game save.
Rapid overwrites, an abrupt exit, incomplete files, low memory or insufficient disk space can leave gaps.
Check `History` and `History skipped` in the shelf log.

### Experimental stream capture

Set `stream_capture = true` together with `history = true`, then restart.
The plugin can join a body and a later append written by different threads.
It captures at most 256 MiB per save. The game still writes the normal save to disk.
Capture can lengthen writes and raise peak memory.
`Stream hit` means every captured byte matched the published file.
The plugin still reads the whole file for verification in blocks of up to 1 MiB.
Check for a corresponding `History` line to confirm a new version.
Overlapping writes, seeks and uncertain file identity fall back to reading the completed file.
The accelerator's async save spool can defer file creation and prevent capture.
Keep your usual accelerator settings and leave capture off unless testing it.

### Independent checkpoints

Set `history = true` and `checkpoints = true`, then restart. No mod is needed.
Every `checkpoint_days` in-game days the plugin asks the game to save the campaign, even with the game's own autosave set to never.
Start or load a single-player campaign and look for `Campaign saves on` in the shelf log, then `Checkpoint saved`.

* The count starts when you start or load a campaign. Loading an earlier save starts it again.
* If a save fails, the log says so and the plugin tries again one in-game day later.
* A checkpoint pauses the game like a normal autosave and does not help when the disk is full.

### Event saves

List the events you want, then restart. No mod is needed.

```toml
history = true
save_triggers = ["declare", "attacked", "war_started", "justify", "reorganize", "theater"]
```

| Event | Name | When the game saves | Label in the load menu |
| --- | --- | --- | --- |
| You declare war or join an ally's war | `"declare"` | Before the order takes effect | `Before-War` |
| Another country declares war on you | `"attacked"` | Before the order takes effect | `Before-War` |
| A focus, an event or an ally brings you into a war | `"war_started"` | Right after the war starts | `After-War` |
| You start justifying a war goal | `"justify"` | Before the order takes effect | `Before-Goal` |
| You move, assign or draw a front with at least `reorganize_divisions` divisions | `"reorganize"` | Before the order takes effect | `Before-Front` |
| You move an army to another theater or disband a theater | `"theater"` | Before the order takes effect | `Before-Front` |

The plugin holds the order until the game has written the save, then passes it on.
If the save fails, the order goes through anyway and the log says so.

* Reorganizing in several steps within 60 seconds saves once, before the first step.
  A war from a focus, an event or an ally within 60 seconds of another war is not saved again.

### Where these saves go

Checkpoints and event saves share the file `shelf_auto.hoi4`. The game's own autosaves are never touched.
Each new save replaces that file, and history keeps every version as `SS-shelf_auto-...`.
Do not use the name `shelf_auto` for a manual save.

* The file is always local, even with autosaves stored in the cloud.
* It does not count toward `keep_manual` and is never compressed in place.
* Ironman and multiplayer campaigns are left alone. Neither has been tested in game.
* Works only with the exact Windows build of HOI4 1.20.2.1.
  After a game update the log reports `unsupported game build` and both features stay off. Everything else keeps working.

### Custom names

`save_name` sets how history saves appear in the load menu. For short names with labels in your language:

```toml
save_name = "{label} {slot} {month}-{day} {hour}.{minute}"

[shelf.label_names]
war = "WAR"
before = "before {events}"
```

A save made before a war then reads `before WAR shelf_auto 12-31 14.29`.

| Placeholder | Meaning |
| --- | --- |
| `{label}` | Event label, empty without an event |
| `{name}` | Full stored name such as `SS-manual-20261231-062902-62bd5abb`, with the time in UTC |
| `{slot}` | Name of the original save |
| `{id}` | Short identifier |
| `{year}` `{month}` `{day}` `{hour}` `{minute}` `{second}` | Local time when the game wrote the save |

* Only the displayed name changes, for existing history saves too. Offline recovery always uses the stored name.
* If two names would be equal, or a real save already has the name, the plugin adds the short identifier.
* Names cannot contain `/ \ : < > * ? "` or a vertical bar. With an invalid format the plugin uses the default names and says so in `plugins/shelf.log`.
* Compressed old saves from `archive = true` keep their original names.

### Event labels

For diplomacy labels, merge `optional-events/mod` into the HOI4 Documents profile beside `save games`.
Enable **HOI4 Save Shelf - Event Markers** in the launcher's active playset.
Use only in single-player outside Ironman. This companion changes the game checksum.
Disable it and remove `mod/shelf_events.mod` and `mod/shelf_events` to uninstall it.

* `War`, `Talks` and `Peace` indicate a declaration, conference start and conference end.
  `Goal` marks the first observed day of a continuous justification. Overlapping goals can merge.
* `Front` works without the companion on text saves.
  It counts existing player units reassigned between armies, field marshal groups, theaters or front orders.
  Changing only the commander does not count.
  A date rollback skips comparison. Changes in the same game hour still count, including after some reloads.
  Normal border movement alone does not count.
* `Before` and `After` bracket signals with available history saves.
  A war at 15:00 between saves at 12:00 and 18:00 labels those two saves.
  No extra save is forced. Signals can merge, arrive late or lack one side.
  For named recovery use the filename starting at `SS-` in the history log, omitting labels.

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

Close the game and set `archive = false` and `history = false` before recovery.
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
