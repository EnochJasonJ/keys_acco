# Live Arranger multitrack parts — Stage 1

## Model and assignment

Schema-3 styles carry ordered, section-local parts and retain the existing shared bars, section ranges and recorded Drums/Bass lanes. `StyleParts.h` defines stable style-wide Part IDs, a persisted high-water mark, built-in and hosted instrument metadata, mixer and playback settings, and opaque state records. IDs 1–14 identify the legacy section/lane pairs. A replacement of a legacy lane stores a section-local override with the same ID. Removing the override reveals the original lane underneath. Shared legacy bar ranges remain independent for part edits.

`project/ArrangerPartEdits.h` prepares a detached snapshot of the exact requested MIDI revision and trim. It clips crossing notes, rebases ticks, copies MIDI channel/pitch/velocity and durations, and preserves the order of channel messages at the same tick. The snapshot carries the track mixer, instrument identity, bypass, and either a supplied detached preset capture or the saved opaque bytes. It owns its data independently of the source project. Tracks without a local sound can supply an explicit built-in choice. The default part plays written pitches once per section pass. Chord following and repeat are stored settings for later rendering work.

Add allocates a fresh ID. Replace keeps the selected ID, list position and mixer. Remove deletes only the selected addition or override and its associated state. The editor keeps one undo/redo transaction, with monotonic IDs even when an Add is undone. The owner must invalidate that history on external part mutations or style replacement. State references are one-to-one with parts, so identical plugin classes still have independent state records.

## Codec and file I/O

`StylePartsFile.h` validates the enhanced payload under the schema-3 `parts` field. The payload contains the ID high-water mark, seven ordered section lists, seven legacy mixer override lists, and a state table of Part IDs and base64 bytes. List indices use the existing section enum. Notes and channel messages use typed compact rows. Limits are eight parts per section including the legacy lanes, 32 hosted parts, 16,000 MIDI records per part, 64,000 aggregate records, 4 MiB per preset and 32 MiB per schema-3 file. The reader bounds file size, JSON nesting, record counts and decoded state. Validation rejects invalid ranges, duplicate IDs, bad note/channel values, stale source revisions, missing or orphaned references and malformed base64.

`StyleFile.h` continues reading schemas 1 and 2 and emits schema 2 for legacy-only documents. A style that has issued new Part IDs retains its watermark in schema 3 even after its last new part is removed. This preserves ID non-reuse across save/reopen. The legacy Project style adapter explicitly rejects enhanced data it cannot import losslessly.

`Main.cpp` uses bounded style file I/O for the existing Open and Save commands. Saving validates a complete candidate and uses a sibling temporary followed by rename. A failed capture, validation, size check or write leaves the previous file intact. The capture seam is available to a future detached style processor owner. Stage 1 neither instantiates Arranger plugins nor connects new assignment commands. Opening an enhanced file preserves its parts and discloses that the build plays only the legacy lanes. Arranger, DeviceRender, tempo, Fill, recording and callback paths were unchanged.

## Verification

The Project suite covers schema-1/2 compatibility, schema-3 round trips, 4 MiB state acceptance, oversized capture failure, distinct presets for the same plugin, trimmed notes and channel event ordering, stale revisions, source independence, Add/Replace/Remove, undo/redo and monotonic IDs, shared-bar sections, malformed references and MIDI, trailing data, wrong schema and failed/throwing capture with byte-identical previous files. Existing tests cover legacy section timing and recording behavior. This milestone introduces no enhanced runtime rendering, plugin capture or desktop assignment UI. Desktop playback across actual enhanced parts remains a later acceptance gate.

All eight Release CTest suites and all eight Debug ASan/UBSan CTest suites passed. The embedded and native-only macOS Release builds, TypeScript typecheck and Vite production build passed. No new real-device measurements were made because the rendering path is unchanged.
