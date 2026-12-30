# Save capture and event detection

These are isolated experiments on the Windows game under Proton Experimental.
Both paths verify completed files. Stream capture is experimental and opt-in.
No experiment below uses automatic console input.
The optional checkpoints shipped with the plugin are described in [their own section](#shipped-checkpoints).

## What constitutes a complete write

The reference is the final published file, including its footer.
A local diagnostic loader followed successful PhysFS write calls between open and close,
recording the mode, path, thread, returned lengths and bytes.
The original writer and its filesystem operations ran normally.
The probe captured one open save handle at a time and wrote diagnostic copies for comparison.
It changes timing, so the samples cannot measure throughput, lag or memory savings.
Only compare captures without overlapping handles or seeks.

Each observed save used two opens of the same temporary path.
The writer closed the body, then the game used `PHYSFS_openAppend` to finish the value.
Both opens ran on one thread in the 1.16.10 samples and on different threads in 1.19.5.0 and 1.20.2.1.
This comparison does not isolate the cause of the scheduling difference.
In text the body already ends in `checksum=`.
The append contains a double quote, 32 hexadecimal characters and a closing double quote.
In binary the append starts with `0f 00 20 00`, followed by 32 hexadecimal characters.
Each observed append used three `PHYSFS_writeBytes` calls.

| Windows game | Format | Workload | Body + append example, bytes | Byte matches |
| --- | --- | --- | ---: | ---: |
| 1.20.2.1 | Text | Manual, scripted test, daily autosave | 53,125,154 + 34 | 3/3 |
| 1.20.2.1 | Text | Two rescue saves and a manual save after reloading | 54,865,902 + 34 | 3/3 |
| 1.20.2.1 | Binary | Manual, date and war tests, accelerator 1.2.5 spool active | 33,924,677 + 36 | 3/3 |
| 1.19.5.0 | Text | Paused manual saves | 49,966,514 + 34 | 6/6 |
| 1.16.10 | Binary | Manual and date test | 28,708,208 + 36 | 2/2 |

The older builds came from public Steam beta branches via Aurora's downloader in separate libraries.
The verifier reported seven files on 1.19.5.0 and five on 1.16.10.
Every flagged path had expected size zero, a zero-filled manifest hash and actual size zero.
No game executable was flagged.

Separate static check on 140 files across ten builds from 1.15.3.551d through 1.20.0.0:
12 text and 128 binary files passed the footer and campaign checks.
All failed the footer check when shortened by 34 bytes.
That checks the parser only. Static files cannot reveal when or how a value was appended.

A streaming implementation needs a bounded buffer per save generation and path across both handles.
Handle reuse, a seek, a short write, a missing close or overlapping generations should invalidate the candidate.
Wait for successful publication and check identity before treating it as a completed game save.
Keep the file reader as fallback.
The first text sample alone used 5,160,984 body calls.
Per-call locking and allocation need separate performance tests.

### Integrated capture

On 1.20.2.1 the thread opening the body differed from the thread writing it.
Track the first actual writer separately for each handle.
Two text autosaves in a diagnostic build and two binary autosaves in a candidate package
matched their original files byte for byte after offline recovery.
The binary run loaded the input method and accelerator with async save spooling disabled.
With spooling enabled the temporary file was absent at body close.
The plugin requires an identity at open and falls back to the published file in that case.
The final implementation also compares every captured block with the published file.
Identity, size and footer alone fail to detect a same-length edit in the middle of an open file.
The mock host exercises this case by writing through the native handle during append.
On mismatch the first different block and all later blocks come from the final file.
This preserves correctness at the cost of a full verification read.
An exit scan compares version keys using the last 40 bytes and metadata.
This avoids a second full read of known versions and does not verify their body integrity.

In a Wine microbenchmark, six loops of 5,160,984 ten-byte calls to the capture callback
took 85–98 ms each. Reading a recently written 54,318,467-byte file into a fresh buffer took 21–42 ms.
The fixed write size approximates the observed call count and payload.
The loop excludes actual PhysFS operations and compression.
It tests callback cost only and cannot predict end-to-end save latency.
Keep this path disabled by default.

## Independent trigger

The game's `tests/_documentation.info` describes a scripted test bundle.
In an isolated installation load only the experimental bundle.
An always-false success condition and a date or war failure condition create a native
`TEST_FAIL_<name>_<date>.hoi4` when tests are active.
Set `run_count = 1` for a one-shot test.
Pair it with a control that succeeds on the same date and never fails.
Read the test log and the actual save directory, then compare captured data with each published file.

On 1.20.2.1 with autosaves disabled, enabling `test_log` in the single-player console
produced the date test save on January 2 and no control save.
Declare war as Germany against Poland at 20:00 on January 2.
The condition `GER = { has_war_with = POL }` produced a save on January 3.
This is a check of war state at a later tick.
On 1.16.10 the launch argument `-test_log` alone did not enable tests.
Enabling them in the console on January 3 produced a date test save on January 4.
The successful control again produced no file.
On 1.20.2.1, separate launches with `-gamelog` and `-autotest` did not produce a new date test save
on the first daily boundary. With `-ai_testing` both the date test and its control ran,
but AI also took over unit organization in the player country.
This makes it unsuitable for normal play.

### Player control and rule isolation on 1.20.2.1

Use a separate installation and disposable profile under Proton Experimental.
Disable the native autosave and leave the plugin loader out of the experiment.
Start as Germany on January 1, 1936 and issue no military orders.
Check both the scripted `is_ai` result and the army assignments parsed from each saved file.
France is the AI control. Its flag alone does not prove normal AI behavior throughout the world.

| Activation | German AI flag | German divisions assigned on January 2 and 3 | French AI flag |
| --- | --- | --- | --- |
| `-ai_testing -nohumanai`, fresh start | Yes | 30 of 30 in nine armies | Yes |
| `-ai_testing -human_ai`, fresh start | Yes | 30 of 30 in nine armies | Yes |
| `-continuelastsave -ai_testing`, human save | Yes | 30 of 30 in nine armies | Yes |
| Interactive `test_log`, fresh start | No | 0 of 30 | Yes |

The continuation test used the same campaign ID as the manually created control.
Its initial save had no assigned divisions.
The presence of `player="GER"` in a file did not rule out AI control.
An inotify trace saw the test script opened but no access to `script/autoexec.lua` on the tested startup.
Do not rely on that Lua file to activate a rule.

The interactive run used a local mod with `replace_path="tests"` and all original test files present.
A successful control added to the base directory was absent from the test log.
The mod's date rule and both of its country controls ran on both days.
The directory replacement also hides other mods' test bundles.
Keep it confined to a disposable playset.
The game updated `continue_game.json` to point to the latest checkpoint.

### Calling the test switch without the console

The Windows 1.20.2.1 build can activate scripted checkpoints without enabling AI for human countries.
This is an internal implementation detail, outside the public plugin API.

The experiment used Steam build 27391996 under Proton Experimental.
The executable SHA-256 was `d4584fdaf6593ca08696715c8fb773a87bde28727c92b6b7f796c9b01aab16fe`.
Following the command registration entries for `test_log` and `human_ai` in the PE disassembly
identified two different callbacks and two separate state bytes.
The test callback toggles its byte and returns an on/off message.
The startup parser for `-ai_testing` sets both bytes and four additional flags.
The observed `-hands_off` and `-mr_hands_off` paths also set both bytes.
The `-human_ai` argument sets the human AI flag. It cannot undo that choice.

In a disposable installation a local diagnostic DLL waited for a single-player start,
the end of graphics initialization and exactly one active lab mod.
The game remained paused. With both flags initially off, a diagnostic thread called the game's
registered test callback once. It sent no keystrokes and did not patch the executable.
The callback returned `Test logs ON.` and only the test flag changed among the six observed flags.

With native autosaves disabled, the two-day fixture wrote text checkpoints on January 3 and 5.
Both retained player Germany with all 30 German divisions unassigned.
The human Germany and AI France controls succeeded every day from January 2 through January 5.
The fixture deliberately reports a failed test to request a save.

Restarting from the January 5 file reset the test flag to off.
The same probe enabled it once after loading, with Save Shelf history, the input method and
the accelerator's async save spool active. Both country controls passed on January 6–9.
The game wrote binary checkpoints on January 7 and 9. Both originals remained on disk.
The two compressed history entries appeared alongside the originals in the local load menu.
Loading the January 7 history entry returned the game clock to January 7 at 01:00.
The offline worker recovered both entries byte for byte against the native saves.

This proves separate activation for one build. The callback is private and has no documented
threading or lifetime contract. The startup log checks were specific to an isolated experiment.
They are insufficient to enforce single-player operation across mode changes or mod conflicts.
Never toggle blindly on a reload. The same call would disable a previously active test system.
The [filename collision](#checkpoint-filename-collisions) still needs independent protection.

### Bounded interval experiment

The [two-day fixture](fixtures/shelf_clock.txt) is a developer test outside the release ZIP.
For reproduction, put it alone in the isolated mod's `tests` directory.
Use non-Ironman single-player only. The country checks do not exclude multiplayer.
The schedule follows the game's total day count, independent of the time the command was entered.
The temporary variable pattern also appears in the game's `common/ai_strategy/GER.txt`.

Restart the game without `-ai_testing` and use `-continuelastsave -autosave=NEVER`
to load the human-controlled January 2 checkpoint made with tests enabled.
The first daily transition produced no test log.
Entering `test_log` on January 3 at 22:00 reported that testing was now on.
The setting did not survive this restart.

The two country controls succeeded daily from January 4 through 9.
The interval rule generated two local saves, on January 5 and 7 at 01:00.
The configured two runs were exhausted, so January 9 produced no checkpoint.
In the initial file and both checkpoints, all 30 German divisions remained unassigned.
The January 5 checkpoint loaded successfully from the local menu.
The test writes full files and does not detect a failed native save.

### Checkpoint filename collisions

Do not enable this fixture in a normal save directory.
The game names these files by test and date, with no campaign or branch identifier.
After the two-run limit was reached, loading January 5 and advancing past January 7
in the same process did not rewrite the original checkpoint.
Toggling testing off and back on did not restore the exhausted runs in that process.

Restart the process, load the January 5 checkpoint again and enter `test_log`.
In the disposable campaign, add 125 political power to distinguish the replay.
On January 7 the rule ran again.
The file watcher recorded deletion of the existing January 7 checkpoint followed by a rename
of the temporary file into its place. The old and new files had different SHA-256 values.
This test used the game alone, with no loader or Save Shelf history running.
Any future integration must preserve earlier branches even if history capture is disabled or fails.

### Failure experiment on 1.20.2.1

In a disposable profile, occupy only the native `autosave_temp.hoi4` path with a nonempty directory.
Keep the rest of the save directory writable. Enable daily native saves.
Use a separate test with `fail = { date > 1936.1.2 }`, `success = { always = no }` and `run_count = 2`.
The launch argument `-test_log` alone did not activate the control on January 2.
The interactive command reported that tests were now on.

* The game logged permission denied for the native temporary path on January 2, 3 and 4.
  No regular autosave was published.
* The independent rule saved January 3 and January 4 at 01:00.
  Both appeared in the normal load menu.
  Loading the January 3 file from January 4 and saving again reproduced the date, player and campaign ID.
* This is an independent scheduled checkpoint, with no failure detector.
  The experiment establishes recovery from a slot-specific open failure only.
  It does not establish recovery from disk exhaustion, an unwritable directory or serialization failure.

This mechanism still creates a game file and requires turning on the test system.
Without a mod that replaces the `tests` directory it also activates the bundled tests.
No supported background save entry point was identified among the Windows game's public exports.
The current evidence does not justify disabling native saves, fabricating success for writes
or typing commands automatically.

## Checkpoints and event saves

The plugin calls the save function of the game directly, on the main thread, from the function the game runs once per frame.
The game's own autosave calls the same save function from inside that per-frame function.
The scripted tests described above are no longer involved, so no mod is needed and the game's bundled tests stay available.

Each save description names the file, and the plugin always uses `shelf_auto.hoi4`.
Setting the request byte of the native autosave was tried first and has a flaw:
every executed hour of the clock clears that byte before the game decides on its own autosave.
With the clock running, a request could vanish and the held order waited for a save that never came.

Player and AI orders reach one submission function as command objects.
The game queues them and executes them about half a second later on the main thread.
Saving when an order arrives, without holding it, would race with the order.
The plugin holds the order, writes the save in the next frame and submits the order again.
Later player orders wait behind it. The clock and orders of other countries continue.

| Item in 1.20.2.1 | Relative address |
| --- | --- |
| Command submission `(session, command, is_ai)` | `0x22ce230` |
| Per-frame function | `0xe41430` |
| Creation of one war relation | `0xd86860` |
| Save function `(application, description, 0)`, returns success | `0xe14ef0` |
| Constructor and destructor of a save description, file name at `+0x20`, cloud flag at `+0x55` | `0xc18960`, `0xc18a40` |
| Pointer to the in-game interface, virtual getters for the session at `+0x88` and the application at `+0x378` | `0x33ee488` |
| Pointer to the game state, player tag at `+0x520` or `+0x524`, date in hours at `+0x468`, Ironman bit at `+0xc0` | `0x33ee030` |
| Native autosave request byte in the interface, not used | `+0x690` |

Commands are recognized by their virtual tables, listed in `src/game.hpp`.
A diplomatic command points to its action at `+0x28`, with the recipient tag at `+0x1c` of the action.
Division counts are at `+0x30` for assigning to an order and `+0x38` for moving between armies and drawing a front.
Focuses, events and calls to arms start a war without a declaration command,
so the plugin watches new war relations and saves after them.
Deleting an order also occurs without player input and is no trigger.

The plugin identifies the build by the SHA-256 of the whole executable.
It follows two lines in `game.log`.
Starting or loading a campaign from the main menu writes `Launching SINGLEPLAYER-game` or `Launching MULTIPLAYER-game`.
Leaving a campaign for the main menu writes `Resetting gamestate`.
Loading another save during a campaign writes neither. The multiplayer line was found by disassembly and not observed in game.
The log can lag, so the plugin also checks the session's server object before every save.
It must be a `CDummyServer` (virtual table `0x2bd9e90`).
The game itself recognizes multiplayer by a `CNetworkServer` or `CProxyServer` there.

The release ZIP ran on 1.20.2.1 under Proton Experimental with the input method and the accelerator,
native autosaves set to never and an existing `autosave.hoi4` in the folder.
The war column lists German wars found in the recovered file.
The first run used `checkpoint_days = 2`.

| Action as Germany | Save | Date and wars in the file |
| --- | --- | --- |
| Run the clock from January 1, 12:00 | Three checkpoints | January 3, 5 and 7 at 12:00, none |
| Declare war on Denmark | `Before-War` | January 7, 20:00, none |
| An event declares war on Luxembourg within 60 seconds | None | |
| Load January 3 from history | None | |
| An event declares war on Luxembourg | `After-War` | January 3, 12:00, Luxembourg |
| AI countries declare war on Germany | `Before-War` | January 4, 02:00, Luxembourg only |
| Replay January 5 | Checkpoint | January 5, 12:00, Luxembourg and the attackers. The first January 5 version remained in history |

The second run turned off checkpoints and the `declare` and `justify` triggers.

| Action as Germany | Save | Date and wars in the file |
| --- | --- | --- |
| Justify against the Netherlands | None, justification started | |
| Declare war on Denmark | None, war started | |
| An event declares war on Luxembourg after 60 seconds | `After-War` | January 1, 12:00, Denmark and Luxembourg |
| Run the clock to January 8 | None | |

A third run with `checkpoint_days = 1` and all events on saved `Before-Goal` for a justification,
then checkpoints on the next three days.
Returning to the main menu logged `Campaign saves off`.

The SHA-256 of `autosave.hoi4` did not change in any run.
A test mod supplied the event and the war goals and strategies that made the AI attack.

An earlier build held orders the same way but requested the native autosave.
With it, a new theater, armies of 9 and 17 divisions and a completed focus behaved as documented.
These cases were not repeated with the direct save.
Ironman, multiplayer, a failed save and leaving a campaign while an order waits are covered by synthetic tests only.

## Unit assignments

On 1.19.5.0, pause a fresh German campaign at 1936.1.2.10.
Select 14 unassigned divisions and save before and after each action without advancing the clock.
Run the current `front_state` and `front_changes` over adjacent files in modification order.
All six snapshots contained the same 30 German unit identities.

| Change | Army | Field marshal group | Theater | Front order | Distinct units |
| --- | ---: | ---: | ---: | ---: | ---: |
| Form an army | 14 | 0 | 14 | 0 | 14 |
| Create a field marshal group | 0 | 14 | 0 | 0 | 14 |
| Draw a front on the Polish border | 0 | 0 | 0 | 14 | 14 |
| Create a new theater, leaving the group | 0 | 14 | 14 | 0 | 14 |
| Save again without changes | 0 | 0 | 0 | 0 | 0 |

The collection also has 12 parseable text files for one campaign and player.
Seven pairs were adjacent without an intervening binary save, including one across game versions.
Five crossed the default threshold of 12.
These files have no action log, so the count cannot establish precision.
One pair had 323 shared units, with 0 army, 57 group, 191 theater and 65 order changes.
The union covered 203 units. Reversing the pair also counted 203.
The integrated parser skips a comparison when the date moves backward or is unavailable.
A new single-player launch marker or log truncation clears the previous baseline.
Equal dates remain eligible for paused changes, so same-hour reloads without a signal remain ambiguous.

In-memory field edits on a late save confirmed that replacing a commander or changing only front geometry
does not change the count.
Orders require a root front and are keyed by group and instance.
Area defense is outside this definition.
Automatic splits may change instance IDs. Test natural movement before grouping split orders.
