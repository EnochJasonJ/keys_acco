# Phase 05B.3 · Native MIDI note creation, deletion and duplication

The user approved the native note-lifecycle slice on 2026-12-07. It adds editing to the opt-in macOS KeysUI piano roll through the same Composition transactions that serve React. [Prior workspace and gesture baseline](keysui-phase-05.md) · [Transaction performance](midi-edit-performance-05b2.md)

## Approved behavior and implementation

| Action | Native behavior and React reference |
|---|---|
| Tool choice | **Pointer** is the native startup tool, preserving the existing empty-space marquee. **V** selects Pointer, **P** selects Pencil and the same tool choices are in the toolbar. In either tool, a note's body and real left/right edges retain their existing select/move/resize behavior. |
| Pencil click | Empty space maps through `Viewport::toMusic`. Pitch is the clicked piano row, channel is 1 and velocity is 100. Start snaps to the configured step, or one tick with Snap off. Click length is one configured grid step even with Snap off. The start is clamped to the final valid tick and length fits the revision. These are the existing React Pencil rules. |
| Pencil drag | After three logical points of motion, drag forward to choose the end, using the captured snap step and the clip bounds. The original pitch stays fixed and the shortest possible note is one tick. A provisional accent rectangle renders in the dynamic overlay. Release commits once, and Escape, focus or transform changes, modal actions and stale clip/project scope cancel. No document mutation runs on pointer motion. |
| Delete | **Delete** or **Backspace** in the roll, or the exposed Delete control, dispatches all selected stable IDs, including offscreen notes. Invalid selections reject the whole transaction. Revision refresh removes deleted IDs from the selection. |
| Duplicate | **Command+D** in the roll, or the Duplicate control, uses the existing duplicate rule. The earliest selected start maps to the first grid line at or after the selection's latest end, with one-tick spacing when Snap is off. Relative timing, duration, pitch, channel and velocity are preserved. An out-of-range group is rejected atomically. The current clipboard is retained. |
| Native selection and history | Successful create and duplicate select the newly allocated IDs without scanning the project a second time. Cancel and rejected commands retain the current selection. Undo/redo restores the note revisions and prunes selection to IDs still present. Redo restores the IDs in the model without forcing an old view selection back into focus. React preserves its prior selection and v1 response. |

The Pencil and snap settings are transient. Current scope excludes velocity editing, additional clipboard workflows, changes to React's default tool/selection, and any change to document formats or audio ownership.

## Source and ownership

- `application::EditMidiNotes` carries the project epoch, expected `MidiEditTarget` and one typed insert, delete or duplicate operation. `Composition::execute(EditMidiNotes)` runs the existing epoch, busy and active target checks. The v1 adapter keeps its original fields, defaults and reply shape. Success updates the single existing history and preview owner. [Command](../../../src/application/EditMidiNotes.h) · [Composition dispatch](../../../src/Composition.cpp)
- `MidiEditService::duplicate` uses the existing capture-relative-to-earliest and paste operations with one scan for selection and latest end. Insert and paste reserve the single candidate note buffer once when the size increase is known. Delete validates the count removed from that private candidate. Each path uses the Phase 05B.2 validator and existing history. `MidiEditResult::allocatedNotes` returns the inclusive new-ID range from the edit allocator. The range is transient and is absent from the v1 response and on-disk document. [Service](../../../src/project/MidiEditService.cpp)
- `PianoRollView::pressNote/updateNoteDrag/finishNoteCreation` maintain the transient pencil draft and captured scope. `PianoRollView::bind` applies the allocated-range selection during the normal revision pass. `NativeRoll::applyNoteCommand` uses the existing control-thread release, refresh and telemetry. The application retains the one Composition, DeviceRender and preview owner and the existing prepared-revision loop boundary. [View](../../../src/keysui/PianoRollView.cpp) · [Workspace](../../../src/keysui/Workspace.mm)

## Regression scope

`workspaceNoteLifecycle` tests invalid ticks/durations/pitches and stale scope, exact native/v1 grouping and deletion parity, clipping rejection, stable allocated IDs with history, clipboard preservation, preview state, and persistence. `pencilGesturesAndSelection` tests both snap paths, fixed pitch, clip-end shortening, leftward clamping, cancellation, draft geometry and a newly selected note outside the viewport. In `KeysMidiEditTests`, `deletionReleasesLoopNote` checks that a sounding note emits its exact release at the next loop boundary after deletion, emits no replacement onset, and has no new callback allocation. Existing tests exercise note drag, scheduler and Arranger, device and legacy playback paths. [Hosted tests](../../../tests/HostedProjectTests.cpp) · [MIDI and callback tests](../../../tests/MidiEditTests.cpp)

## Reproduction

Use the Release and sanitizer builds in the [continuation document](../AGENT-CONTINUATION.md#build-launch-and-measure). Launch KeysUI against a disposable schema-1 built-in Bass project. `--keysui-metrics` logs release, control-side transaction, preview preparation, publication, native refresh and draft submission independently. Switch to React from the toolbar or omit `--keysui` to roll back. No project migration is required.

```sh
app="$build/MidiArranger_artefacts/Release/MIDI Arranger.app/Contents/MacOS/MIDI Arranger"
"$app" --keysui --keysui-metrics "--keys-project=$disposable"
"$build/KeysHostedProjectTests" --bench-note-lifecycle "$disposable_benchmark" > note-lifecycle.csv
```

The benchmark fixture uses one looped clip, IDs starting at 1, pre-roll space for the Pencil, and enough headroom for duplicated intervals. Its corresponding fixture generator and raw output are included in the evidence archive.

## Measured performance

Release on MacBook Air M5, arm64 macOS 26.6. Each row has 32 samples after four warmups, using production Composition and a simulated 48 kHz/512-frame audio device. Audio blocks run outside measured calls. Fixtures include staggered projects at 4,096, 65,536 and 262,144 notes, and 8,192 notes in 16 beats with duplicate headroom. The transaction finishes before composing audition events. Running owner measures through preparation and publication. Native refresh measures snapshot plus a headless PianoRollView bind with actual selection rules.

| Notes | Operation | Affected | Transaction p95 ms | Running owner p95 ms | Preview preparation p95 ms | Native refresh p95 ms |
|---:|---|---:|---:|---:|---:|---:|
| 4,096 | create | 1 | 0.008 | 0.105 | 0.098 | 0.068 |
| 4,096 | delete | 1 | 0.008 | 0.107 | 0.100 | 0.057 |
| 4,096 | delete | 128 | 0.025 | 0.149 | 0.126 | 0.070 |
| 4,096 | delete | 2048 | 0.040 | 0.085 | 0.045 | 0.063 |
| 4,096 | duplicate | 1 | 0.009 | 0.125 | 0.117 | 0.058 |
| 4,096 | duplicate | 128 | 0.025 | 0.185 | 0.161 | 0.072 |
| 4,096 | duplicate | 2048 | 0.049 | 0.348 | 0.300 | 0.177 |
| 8,192 dense | create | 1 | 0.015 | 0.364 | 0.352 | 0.132 |
| 8,192 dense | delete | 1 | 0.014 | 0.369 | 0.356 | 0.134 |
| 8,192 dense | delete | 128 | 0.044 | 0.384 | 0.339 | 0.145 |
| 8,192 dense | delete | 2048 | 0.079 | 0.338 | 0.260 | 0.154 |
| 8,192 dense | duplicate | 1 | 0.015 | 0.370 | 0.355 | 0.128 |
| 8,192 dense | duplicate | 128 | 0.049 | 0.432 | 0.386 | 0.169 |
| 8,192 dense | duplicate | 2048 | 0.089 | 0.600 | 0.515 | 0.259 |
| 65,536 | create | 1 | 0.099 | 2.324 | 2.233 | 0.812 |
| 65,536 | delete | 1 | 0.120 | 1.875 | 1.762 | 0.784 |
| 65,536 | delete | 128 | 0.351 | 2.074 | 1.727 | 0.929 |
| 65,536 | delete | 2048 | 0.630 | 2.310 | 1.696 | 1.132 |
| 65,536 | duplicate | 1 | 0.135 | 2.366 | 2.243 | 0.788 |
| 65,536 | duplicate | 128 | 0.376 | 3.577 | 3.222 | 0.928 |
| 65,536 | duplicate | 2048 | 0.658 | 3.590 | 2.939 | 1.318 |
| 262,144 | create | 1 | 0.454 | 9.607 | 9.233 | 3.144 |
| 262,144 | delete | 1 | 0.487 | 7.706 | 7.240 | 3.145 |
| 262,144 | delete | 128 | 1.439 | 8.671 | 7.270 | 3.770 |
| 262,144 | delete | 2048 | 2.480 | 9.900 | 7.453 | 4.578 |
| 262,144 | duplicate | 1 | 0.590 | 9.451 | 8.923 | 3.149 |
| 262,144 | duplicate | 128 | 1.507 | 14.675 | 13.219 | 3.686 |
| 262,144 | duplicate | 2048 | 2.585 | 14.281 | 11.716 | 5.198 |

The model-only Pencil draft update plus rectangle projection was 0.042 µs p95 through 65,536 notes and 0.144 µs at 262,144. This excludes native input delivery, GPU encoding and display. Publication rounded below 0.001 ms p95 for these fixture runs. At 65,536 notes all tested operations stayed under 5 ms p95 for combined owner and view work. On the largest fixture, the highest p95 across operations was 12.681 ms for one note and 19.468 ms for groups of 2,048. Preview event sorting and viewport indexing remain the major large-clip follow-ups. No raw physical callback, acoustic or presentation results are inferred from this matrix.

## Verification status

Release CTest passed 9/9 with KeysUI and 8/8 with the embedded fallback build. Native-only Release built and frontend tests passed 4/4. ASan/UBSan passed four focused project/engine/playback suites and two workspace suites with leak detection disabled on macOS. Device handoff timing was verified at the fixture/sample level. No new files were written outside the disposable build and test locations.

The earlier locked-console blocker cleared. On the same signed Release bundle, Desktop Control verified Pointer/Pencil, snapped click, unsnapped drag, single/group selection, boundary rejection and successful duplication, Backspace during preview, Stop, undo/redo, save/reopen and React handoff. The saved file and reopened native snapshot contained seven notes. Logs are in `/private/tmp/keys-phase05b3.J1mIyu9D/{desktop,acceptance-reopen}.log`. Acoustic listening remains open.

## Phase 05B.4 proposal for approval

Add native velocity editing and complete the MIDI clipboard workflow through the current Composition owner. Reuse `AdjustNotes`' optional velocity, the existing `copy/cut/paste` validation and the owner-held clipboard. Approve the velocity interaction and group rules, paste position and selection handoff before implementation. Preserve saved data, existing small scope and the current preview/undo behavior. Verify native and React command parity, focus, cancellation, linked revisions and sample-safe audition. Keep preview event sorting and index rebuild as separate approved performance follow-ups.
