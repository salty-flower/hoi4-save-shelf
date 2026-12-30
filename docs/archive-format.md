# H4SHELF1

One GUID-named .h4s file holds one save under the save directory's Save Shelf subfolder.
Use the packed little-endian Header and Part structures in [shelf.hpp](../src/shelf.hpp) as the layout reference.

1. Header contains the eight-byte magic, original byte count, Windows FILETIME, UTF-8 filename, campaign ID, optional base GUID, campaign ordinal and two CRC-32 values.
2. The table has one pair of stored length and uncompressed CRC-32 per 1 MiB chunk, rounding up.
   The metadata CRC covers the header with that field zeroed followed by the table.
3. Concatenated Zstandard frames use the matching decoded chunk of the full base as dictionary where available.
   Readers reject missing bases, chained deltas and campaign mismatches.
   Full recovery verifies the original content CRC before renaming a temporary file.

The worker accepts HOI4txt and HOI4bin saves from 8 bytes through 1 GiB.
Unknown campaign IDs use independent compression.
Keep text and binary snapshots separate even when the campaign UUID matches.
Use a single direct base for at most nine deltas.
Start a new group when a delta would exceed 75% of the independently compressed size.
For old mixed-format groups, retain each existing base reference and infer the base format from its first decoded block.
See [experimental results](snapshot-experiment.md).
It compares compressed sizes and verifies decoded bytes against the locked source before retiring it.
CRC detects accidental corruption and provides no authentication.
Use only trusted backups.

A .deleted marker hides an entry before collection.
A .replacing marker records the identity of a temporary save until replacement can be checked.
An incomplete catalog prevents collection and automatic compression.
Offline recovery acquires the session lock and never collects, compresses or overwrites existing names.

History versions use the same archive format with a stable `SS-` recovery name.
The name includes a shortened slot name, UTC file time and a CRC of the slot, size, footer tail and timestamp.
Recognized autosave slots share a name so that renaming a file during rotation preserves its identity.
Checkpoints and event saves use the slot `shelf_auto`, which is an ordinary slot here.
The optional two-byte `.labels` sidecar stores before and after masks defined in [labels.hpp](../src/labels.hpp).
Only the mounted title includes those labels.

The first PhysFS close can precede a [second append stream](save-investigation.md).
The plugin reads the published file, checks its size, timestamp, campaign and footer structure,
then verifies every decoded block against the captured bytes.
It does not validate the game's checksum algorithm.
The pre-write hook also captures an existing slot before replacement.
The exit scan can catch a final save still present on disk.
History is best effort and cannot reconstruct an unsaved state.
