# Stage history and recovery points

These are historical milestones with their delivery scope. Use [Project state](12-PROJECT-STATE.md) for current capabilities, checkout and open work. Original measurements appear in the dated audits and [Testing and benchmarks](06-TESTING-AND-BENCHMARKS.md).

## Stage 1 — Hybrid launch scheduler

- **Objective:** Prove bar-quantized scenes and per-track overrides without replacing legacy transport.
- **Implementation:** `MusicalClock` converts samples to musical ticks and computes boundaries. `LaunchScheduler` resolves two scenes/two tracks with explicit slots, bounded pending requests, request outcomes, cancel/stop, override/return, and sample-offset snapshots.
- **Added:** `src/session/MusicalClock.h`, `src/session/LaunchScheduler.h`, `src/session/LaunchScheduler.cpp`, `tests/LaunchSchedulerTests.cpp`.
- **Modified:** `CMakeLists.txt` for `KEYS_BUILD_APP` and the scheduler test.
- **Integration/limits:** Headless fixed-meter/fixed-tempo fixture, single owner, no production ingress or launcher. Deferred dynamic project scenes, runtime follow actions and device integration.
- **Tests/performance:** 44.1/48 kHz × 64/128/256/512 frames, boundaries, priorities, cancellations, overflow/stop and zero observed C++ allocations during advancement. ASan/UBSan reported. No Stage 1 callback percentile baseline was reported.
- **Rollback point:** `checkpoint/stage1-pre-scheduler` (`fe19eb8`).

## Stage 2 — Project model and legacy style adapter

- **Objective:** Persist independent track, content, clip and scene identities while retaining the legacy engine and format.
- **Implementation:** `ProjectDocument`, `ClipLibrary`, `ClipRevision`, `validate/snapshot`, `loadProject/saveProject/importLegacyStyle`, `LegacyStyleAdapter` and `compileFixture`.
- **Added:** `src/project/{ProjectDocument,ProjectFile,LegacyStyleAdapter}.{h,cpp}`, `tests/ProjectSchedulerFixture.{h,cpp}`, `tests/ProjectTests.cpp`. Braces here enumerate real files.
- **Modified:** `CMakeLists.txt`.
- **Integration/limits at delivery:** Headless API. Fixture compiles two selected bar-quantized Main scenes for two MIDI tracks. Legacy parity reconstructs a timeline for the *same* legacy arranger. No user-facing file operation at delivery. Stage 5 subsequently wired project files into the desktop. Generalized scheduling, plugin hosting and media were deferred.
- **Tests/performance:** Schema 1/2, reference validation, immutable/linked revisions, explicit slots, project round-trip and exact before/after compatibility traces. Details in [benchmarks](06-TESTING-AND-BENCHMARKS.md).
- **Rollback point:** `checkpoint/stage2-pre-project` (`08d976f`).

## Stage 3 — Dynamic tracks and native mixer

- **Objective:** Implement a prepared multitrack render foundation while preserving the live arranger.
- **Implementation:** `TrackEdits::{create,duplicate,erase,reorder}`; `RenderPlan::prepare` with latency paths and graph validation; `AudioEngine::{publish,collectRetired,process,post,requestStop,readExternal,readMeter}`; test `SessionHandoff`.
- **Added:** `src/engine/{AudioEngine,RenderPlan,TrackEdits}.{h,cpp}`, `src/engine/SessionHandoff.h`, `tests/EngineTests.cpp`, `tests/EngineBenchmark.cpp`.
- **Modified:** `CMakeLists.txt`, `src/project/ProjectDocument.h`, `src/project/ProjectDocument.cpp`, `src/project/ProjectFile.cpp`. Added monitor/arm fields and identity high-water marks with defaults for older schema-1 files.
- **Integration/limits at delivery:** Test-only engine target. Stage 5 later reused the engine for a one-track preview, while the desktop still leaves multitrack playback, physical routing and live arranger integration open. Plan swaps preserve compatible voice state and reset delay history. Plugin slots remain metadata.
- **Tests/performance:** Routing matrix, gain/pan, mute/solo, latency alignment, shared note cleanup, stop under pressure, 300 concurrent plan transfers, no observed C++ allocations/frees, ASan/UBSan.
- **Rollback point:** `checkpoint/stage3-pre-engine` (`9b2b327`).

## Stage 4 — Native MIDI editing and revision playback

- **Objective:** Implement immutable editing and testable playback handoffs independent of the legacy rolls.
- **Implementation:** `MidiEditService` validates and commits gestures, clipboard, linked/fork edits and undo/redo. `PreparedMidiClip` and `MidiRevisionPlayer` compile notes and switch revisions safely. `TakeCommitter` creates editable source/instance/placement data and explicitly converts finalized legacy recordings.
- **Added:** `src/editing/MidiRevisionPlayer.{h,cpp}`, `src/project/MidiEditService.{h,cpp}`, `src/project/TakeCommitter.{h,cpp}`, `tests/MidiEditTests.cpp`.
- **Modified:** `CMakeLists.txt`, `src/project/ProjectDocument.h`, `src/project/ProjectDocument.cpp`, `src/project/ProjectFile.cpp`. Persists MIDI ID high-water data.
- **Integration/limits at delivery:** Headless. Both legacy rolls stayed read-only because the legacy note tuples lack revision targets. Stage 5 exposed editing in the separate project workspace. Take conversion still has no desktop command. Undo retains 128 session transactions, while persisted revision lists are separate.
- **Tests/performance:** Edit validation, stale conflict, undo/redo, persistence, conversion, one-shot and loop handoff, chord-pitch ownership and burst publication; ASan/UBSan reported.
- **Rollback point:** `checkpoint/stage4-pre-editing` (`6770a94`).

## Stage 5 — Editable React piano roll and MIDI Project

- **Objective:** Ship mouse-first MIDI composition ahead of audio-file work.
- **Implementation:** `Composition::request/state` owns project commands and native file dialogs. `CompositionPreview` hosts the prepared clip player with built-in Bass/Drums. React `CompositionView`, `PianoEditor`, and `compositionBridge` expose editing, selection, snap, linked copies, preview and project operations.
- **Added:** `src/Composition.cpp`, `src/Composition.h`, `src/CompositionPreview.h`, `frontend/src/CompositionView.tsx`, `frontend/src/PianoEditor.tsx`, `frontend/src/compositionBridge.ts`, `frontend/src/composition.css`.
- **Modified:** `CMakeLists.txt`, `src/Main.cpp`, `src/project/MidiEditService.h`, `frontend/src/main.tsx`, `frontend/src/Icon.tsx`.
- **Integration/limits:** Web-enabled desktop feature with a single selected preview. Native fallback remains legacy only. Project track create/select and clip create/link/fork are exposed. Full native track transactions, arrangement routing and Session launch are not exposed. No desktop audio media support or plugin hosting.
- **Tests/performance:** Historical WKWebView harness exercised mouse editing, shortcuts, stale targets, linked/fork, native save/reopen, nonzero preview samples, playhead, a 4,096-note operation and undo. Both builds and legacy harness passed historically. UI harness is outside this repository.
- **Rollback point:** `checkpoint/stage5-pre-composition` (`86e3271`). The later Stage 1–5 preservation point is `3401604`; use the full SHA in [Project state](12-PROJECT-STATE.md).

## Subsequent milestones

| Checkpoint | Delivered scope at the milestone | Historical evidence |
|---|---|---|
| `8f169c2` | Dirty-project quit workflow and one device callback | [Task 02](../audits/task02-stability-remediation.md), following the [Stage 5 independent audit](../audits/stage5-independent-audit.md) |
| `e3064fb` | Initial MIDI Project clip assignment to legacy arranger and protected style file lifecycle | [Task 03](../audits/task03-arranger-integration.md) |
| `a630c0e` | Stage 6A scanner subprocess, catalogue and detached plugin lifecycle | [6A audit](../audits/stage06a-plugin-infrastructure.md) |
| `85a010f`, `adba931`, `c183f65` | Stage 6B hosted audition, catalogue restore tolerance and independent editor opening | [First host](../audits/stage06b-first-hosted-instrument.md), [restore fix](../audits/stage06b-plugin-restoration-hotfix.md), [editor fix](../audits/stage06b-plugin-editor-hotfix.md) |
| `fde412c`, `e32e1e1`, `0bab450` | Stage 6C.1–6C.3 scheduler, detached playback delegate and per-track host ownership | [Scheduler](../audits/stage06c1-arrangement-scheduler.md), [rendering](../audits/stage06c2-multitrack-rendering.md), [track ownership](../audits/stage06c3-per-track-plugin-ownership.md) |
| `3110f0a`, `413d1d9`, `e07704c`, `1503e47` | Standalone arranger parts, legacy stems/trace, gated hosted rendering and assignment/inspector | [Stage 1](../audits/live-arranger-parts-stage1.md), [Stage 2](../audits/live-arranger-parts-stage2.md), [Stage 3](../audits/live-arranger-parts-stage3.md), [Stage 4](../audits/live-arranger-parts-stage4.md) |
| Local changes at Phase 00 entry | Part identity/selection correction and instrument-picker/AU work | [Selection audit](../audits/arranger-part-selection-baseline.md), [Git baseline](12-PROJECT-STATE.md#git-baseline) |

## Recovery points

Inspect a checkpoint tree and verify its contents before using it for reproduction. Compare two refs with `git diff --name-status checkpoint/stage1-pre-scheduler checkpoint/stage2-pre-project`. Use an isolated reference tree for a historical experiment. Compare current files with a Git inventory that includes untracked paths. Keep user project/style files and later working changes preserved. Ask for explicit approval before changing branch history, restoring user files or creating commit checkpoints.
