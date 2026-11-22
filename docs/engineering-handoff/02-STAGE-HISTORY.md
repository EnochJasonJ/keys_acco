# Stages 1–5 and recovery points

File and integration lists below are **VERIFIED (source/Git)**. Objectives, original runs and benchmark numbers are **HISTORICAL** unless identified in [the current verification log](06-TESTING-AND-BENCHMARKS.md). Reported stage completion applies to each stage’s implemented scope.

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
- **Tests/performance:** Schema 1/2, reference validation, immutable/linked revisions, explicit slots, project round-trip and exact before/after compatibility traces. Reported 4-/32-track project freeze costs 0.58/6.43 ms with shared MIDI payloads. Details in [benchmarks](06-TESTING-AND-BENCHMARKS.md).
- **Rollback point:** `checkpoint/stage2-pre-project` (`08d976f`).

## Stage 3 — Dynamic tracks and native mixer

- **Objective:** Implement a prepared multitrack render foundation while preserving the live arranger.
- **Implementation:** `TrackEdits::{create,duplicate,erase,reorder}`; `RenderPlan::prepare` with latency paths and graph validation; `AudioEngine::{publish,collectRetired,process,post,requestStop,readExternal,readMeter}`; test `SessionHandoff`.
- **Added:** `src/engine/{AudioEngine,RenderPlan,TrackEdits}.{h,cpp}`, `src/engine/SessionHandoff.h`, `tests/EngineTests.cpp`, `tests/EngineBenchmark.cpp`.
- **Modified:** `CMakeLists.txt`, `src/project/ProjectDocument.h`, `src/project/ProjectDocument.cpp`, `src/project/ProjectFile.cpp`. Added monitor/arm fields and identity high-water marks with defaults for older schema-1 files.
- **Integration/limits at delivery:** Test-only engine target. Stage 5 later reused the engine for a one-track preview, while the desktop still leaves multitrack playback, physical routing and live arranger integration open. Plan swaps preserve compatible voice state and reset delay history. Plugin slots remain metadata.
- **Tests/performance:** Routing matrix, gain/pan, mute/solo, latency alignment, shared note cleanup, stop under pressure, 300 concurrent plan transfers, no observed C++ allocations/frees, ASan/UBSan. 32-track active p99 was 164.17 µs at 48 kHz/256 frames with zero observed overruns in the paced run.
- **Rollback point:** `checkpoint/stage3-pre-engine` (`9b2b327`).

## Stage 4 — Native MIDI editing and revision playback

- **Objective:** Implement immutable editing and testable playback handoffs independent of the legacy rolls.
- **Implementation:** `MidiEditService` validates and commits gestures, clipboard, linked/fork edits and undo/redo. `PreparedMidiClip` and `MidiRevisionPlayer` compile notes and switch revisions safely. `TakeCommitter` creates editable source/instance/placement data and explicitly converts finalized legacy recordings.
- **Added:** `src/editing/MidiRevisionPlayer.{h,cpp}`, `src/project/MidiEditService.{h,cpp}`, `src/project/TakeCommitter.{h,cpp}`, `tests/MidiEditTests.cpp`.
- **Modified:** `CMakeLists.txt`, `src/project/ProjectDocument.h`, `src/project/ProjectDocument.cpp`, `src/project/ProjectFile.cpp`. Persists MIDI ID high-water data.
- **Integration/limits at delivery:** Headless. Both legacy rolls stayed read-only because the legacy note tuples lack revision targets. Stage 5 exposed editing in the separate project workspace. Take conversion still has no desktop command. Undo retains 128 session transactions, while persisted revision lists are separate.
- **Tests/performance:** Edit validation, stale conflict, undo/redo, persistence, conversion, one-shot and loop handoff, chord-pitch ownership and burst publication; ASan/UBSan reported. On 4,096 notes, gesture p95 157.5 µs, playback preparation p95 41.7 µs, callback p95 1.25 µs with or without player in a steady-state test.
- **Rollback point:** `checkpoint/stage4-pre-editing` (`6770a94`).

## Stage 5 — Editable React piano roll and MIDI Project

- **Objective:** Ship mouse-first MIDI composition ahead of audio-file work.
- **Implementation:** `Composition::request/state` owns project commands and native file dialogs. `CompositionPreview` hosts the prepared clip player with built-in Bass/Drums. React `CompositionView`, `PianoEditor`, and `compositionBridge` expose editing, selection, snap, linked copies, preview and project operations.
- **Added:** `src/Composition.cpp`, `src/Composition.h`, `src/CompositionPreview.h`, `frontend/src/CompositionView.tsx`, `frontend/src/PianoEditor.tsx`, `frontend/src/compositionBridge.ts`, `frontend/src/composition.css`.
- **Modified:** `CMakeLists.txt`, `src/Main.cpp`, `src/project/MidiEditService.h`, `frontend/src/main.tsx`, `frontend/src/Icon.tsx`.
- **Integration/limits:** Web-enabled desktop feature with a single selected preview. Native fallback remains legacy only. Project track create/select and clip create/link/fork are exposed. Full native track transactions, arrangement routing and Session launch are not exposed. No desktop audio media support or plugin hosting.
- **Tests/performance:** Historical WKWebView harness exercised mouse editing, shortcuts, stale targets, linked/fork, native save/reopen, nonzero preview samples, playhead, a 4,096-note operation and undo. One dense delete reached the next UI frame in 17 ms. Both builds and legacy harness passed historically. UI harness is outside this repository.
- **Rollback point:** `checkpoint/stage5-pre-composition` (`86e3271`). There is no post-Stage-5 checkpoint branch in the inspected repo.

## Rollback procedure

Checkpoints are local snapshot commits of the then-current working tree, including uncommitted work. Inspect their tree contents before relying on a ref. Compare consecutive pre-stage checkpoint trees with `git diff --name-status checkpoint/stage1-pre-scheduler checkpoint/stage2-pre-project` (substitute the two refs relevant to the stage). Compare the last checkpoint against current file contents with an inventory that includes untracked files. A regular working-tree diff alone omits them.

To undo one stage, preserve later or user changes first, then restore only that stage’s modified files from its pre-stage checkpoint and remove only the listed additions after review. Later stages depend on earlier ones, so use the checkpoint as a separate reference tree for historical reproduction instead of resetting the current work. Preserve `.keysstyle` and `.keysproject` user files independently. This handoff does not commit, push or undo a stage.

## Report versus source

- **VERIFIED (source):** README describes note editing as a future milestone and omits MIDI Project. Legacy note editing remains read-only, while Stage 5 implements editing in the separate project workspace.
- **VERIFIED (source):** The early README says Intro/Ending each run one bar. `Arranger::beginBar` uses assigned ranges. One bar is the starter default.
- **VERIFIED (source):** Stage 3's test-only status described that stage at delivery. Its render primitives are linked into Web-enabled production for preview now. The hybrid scheduler and `SessionHandoff` remain test exercised.
- **VERIFIED (Git):** A stage report that says “complete” is not evidence that the stage is on `main` history or pushed. Inspect the working tree and checkpoint refs.
