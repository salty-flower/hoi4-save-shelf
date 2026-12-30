# Snapshot selection on local HOI4 saves

## Decision

Keep the newest full snapshot per campaign UUID and encoding (text or binary).
Refresh at ten files or when a candidate delta exceeds 75% of a full archive.
A new source needs only the current snapshot and the two encodings the worker already computes.
No re-encoding of existing files, future saves or delta chains is required.

## Measurement

The correctness criterion is byte identity after decoding.
The optimization target is the sum of serialized archive bytes, including index and header.
These numbers describe one local collection, not an independent estimate for other campaigns.

The matrix covers 139 manual saves ordered by modification time, excluding the native autosave.
The default retention window leaves 109 eligible (all binary).
The 139-file sensitivity run includes the remaining saves, including 12 text files.
For each target, measure standalone compression and the preceding nine eligible bases
under each grouping rule with Zstandard 1.6.0, level 6 and matching 1 MiB blocks.
Verify all 1,066 encodings by decoding every block and comparing with the source.
Replay each policy in order, using the first save of each batch as its base.
The matrix measures storage, not loading time or memory pressure.

| Policy | 109 eligible, MiB | All 139, MiB |
| --- | ---: | ---: |
| Standalone | 317.94 | 468.47 |
| Campaign, fixed 10 | 247.25 | 359.39 |
| Campaign and format, fixed 10 | 247.25 | 369.47 |
| Campaign and format, fixed 4 | 222.70 | 321.42 |
| Refresh below 15% saving | 233.51 | 336.06 |
| Refresh below 20% | 225.03 | 326.74 |
| Refresh below 25% | 210.75 | 315.52 |
| Refresh below 30% | 213.04 | 314.60 |
| Refresh below 35% | 210.73 | 312.29 |
| Refresh below 40% | 217.04 | 322.93 |
| Best batch boundaries with future knowledge | 199.86 | 292.18 |

The last row minimizes total cost over contiguous batches of 1–10 in each campaign and format.
For each position, minimize the prior prefix cost plus the cost of one full snapshot and direct deltas for the final batch.
This is a lower bound for these batch rules only.

The 25% and 35% thresholds were close on eligible saves.
The former used 27 snapshots versus 37, with less sensitivity to small changes in moderately useful deltas.
It is a heuristic, not a universal optimum.
On the 109-save run, 19 individual saves grew relative to the prior policy and 43 shrank.
An isolated last save may be unnecessarily promoted because subsequent savings never materialize.

## End-to-end cross-check

Run the Windows worker's actual compact routine on private copies under Wine.
Interrupt after 77 archives, reopen the catalog and resume.
The resulting 27 full snapshots and 82 deltas occupied 220,981,728 bytes, matching the replay.
Offline recovery followed by byte comparisons passed for all 140 files, including retained originals.

## Late campaigns

Select the 25 saves dated 1945–1962 by filename and replay them separately in modification order.
This subset overlaps the collection above and contains 2,502.05 MiB of raw data.
Campaign IDs can include divergent runs after a reload.
Dates alone cannot establish that two saves share a single timeline.

The previous policy used 131.99 MiB and separating formats alone used 108.37 MiB.
The 25% policy used 103.76 MiB, down 21.4% from the previous policy.
The 35% policy used 100.81 MiB on this subset.
The Windows worker with one newer sentinel retained and `keep_manual = 1`
produced nine snapshots and sixteen deltas totaling 108,795,302 bytes.
All 25 recovered files matched their sources.
This comparison measures archive size, including headers and block tables, without filesystem overhead.
