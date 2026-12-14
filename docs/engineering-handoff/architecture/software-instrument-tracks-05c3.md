# Phase 05C.3 · Software instrument tracks

**Status** Owner approved the specification and technical plan and explicitly accepted Phase 05C.2. Phase 05D remains pending. The isolated local `checkpoint/keys-05c2` at `22c8fc734f0867e97666ae62bc7f7828f398ec54` preserves the 15 accepted 05C.2 changes over `checkpoint/keys-05c1`.

## Current implementation audit

| Entry point | Existing capability | Gap for 05C.3 |
|---|---|---|
| KeysUI track rail | Bass and Drums buttons dispatch typed `CreateMidiTrack`. The list projects stable Track IDs and instrument labels. | Replace the two buttons with one **Add Track** chooser. [Workspace](../../../src/keysui/Workspace.mm) |
| KeysUI **Instrument** toolbar button | Sends `instrumentEditor` with the selected Track ID and hosted generation. It opens the existing floating JUCE editor when the owner has a ready processor. | Add a distinct **Change Instrument** action. Keep the editor action and label it **Open Editor** to distinguish the two. [Workspace](../../../src/keysui/Workspace.mm) · [Hosted owner](../../../src/CompositionHosted.cpp) |
| React MIDI Project | Instrument Track offers built-ins and catalogued AU/VST3 instruments. **Instrument** offers hosted assignment and replacement through `loadInstrument`. React also exposes retry, bypass and editor controls. | Reuse the existing v1 command path and preserve the reply and status shape. Share assignment history with KeysUI. [React controls](../../../frontend/src/CompositionView.tsx) · [v1 bridge](../../../frontend/src/compositionBridge.ts) |
| Catalogue and hosting | MainView owns one lazy registry. Discovery uses the worker and isolated scanner helper. Composition owns serialized preparation, per-track slots, generation and device checks, built-in preview fallback and editor retirement. | Expose a small native instrument-only read model and the existing scan entry point. Keep one registry and one per-track owner. [MainView](../../../src/Main.cpp) · [Registry](../../../src/plugins/PluginRegistry.h) · [Host](../../../src/CompositionHosted.cpp) |
| Project and history | Schema already stores instrument kind, slot identity, fallback and opaque bytes. Track delete undo restores durable state and queues a fresh processor. Existing asynchronous instrument replacement commits on successful preparation, outside undo history. | Add an ordered instrument-change history operation. Keep track creation's existing structural history policy, MIDI history and the writer. [Project document](../../../src/project/ProjectDocument.h) · [Track history](native-track-management-05c.md#05c2-implementation-and-history) |

## Proposed specification

1. **Add Track** opens a keyboard-focusable chooser with Bass, Drums and discovered AU/VST3 software instruments. Show name, vendor and format. Key plug-ins by format and stable catalogue identifier so duplicate names remain distinct. Omit effects. Built-ins are selectable when the catalogue is empty, scanning or unavailable. A small **Scan Instruments** action can request the existing isolated scan and show progress, errors and an empty result.
2. **Change Instrument** opens the same chooser for an existing MIDI track. Support built-in to hosted, hosted to hosted and hosted to built-in. Bind the sheet to the original project and Track ID. Commit an instrument change only to that track. Keep its name, clips, note identities, placements, scenes, output, mixer and selection. Keep compatible chord settings and existing preview-fallback rules under project validation. Use the current hosted slot ID for hosted-to-hosted replacement and a fresh ID when creating a new slot. The existing **Open Editor** path remains available for a ready hosted processor.
3. **Creation and failure behavior.** Reuse React's existing hosted-create semantics. Choosing a valid catalogue entry creates a durable selected track and queues its instrument. A failed load leaves the selected instrument identity and a usable track with the existing built-in preview fallback, plus a concise reason and **Retry** or **Change Instrument**. Failed or canceled replacements leave the prior instrument and its editor available. If old state capture fails, abort replacement before mutation. While a replacement is pending, expose the current and requested instruments clearly. Choosing the already assigned instrument leaves the document and history alone. An explicit Retry reloads the assignment.
4. **History and persistence.** A successful assignment or replacement is one transaction in the existing MIDI and track history. Record it at commit, so unrelated intervening edits keep their chronological place. Pending, failed and no-op replacements create no history. Undo and redo restore instrument metadata and opaque state. A hosted target gets a fresh preparation request and generation. Built-ins restore immediately. Retired editors stay closed. Track creation, clip creation, retry and bypass retain their existing history behavior in this slice. Project save/reopen retains the committed instrument choice and state through the existing schema. A pending replacement stays transient, so saving before it commits writes the current assignment. React sees the same durable state and can undo a KeysUI assignment, and vice versa.
5. **Playback and lifecycle.** Assignment, replacement and their history require preview, live Arranger and recording to be stopped. Recheck at async completion and across file or quit dialogs. The existing loader serializes requests. New requests supersede older intent for the same track. Cancel, deletion, project replacement, device restart and a history action on that assignment invalidate obsolete completions. Invalidation can discard a vendor call's eventual result without interrupting an in-flight vendor call. Skip apply if epoch, target, slot generation, device epoch or expected instrument identity is stale. Track selection changes alone never redirect the request. Detach and quiesce before retirement and destroy the editor before its processor. Use the existing prepared host and preview path.

Comprehensive catalogue management, effect chains, advanced routing, a new audio endpoint, and changes to the live Arranger feature gate remain outside this proposal. Phase 05D needs separate approval.

## Technical plan

1. Expose instrument-only metadata and revisioned scan status from the existing registry through MainView. Refresh the chooser on open and while scan status changes. Keep registry locks, catalogue formatting and native UI work off audio. Use stable catalogue keys for selection and re-resolve on the owner. Do not depend on periodically rebuilding the project or piano-roll snapshot for scan progress.
2. Add a typed assignment command and route React `loadInstrument` and the native picker through Composition. Reuse typed track creation for both clients. Keep a single async prepare path. Split admission, preparation and commit so a candidate has no authority until checked. Commit only instrument fields in the live document and preserve unrelated edits made while preparation was pending.
3. Use a small history delta for before/after instrument configuration and opaque state. Reuse the existing state capture, state ID and retirement handling, preserve shared references, and prevent an evicted history record from retaining a processor or editor. Account separately for memory held by bounded history and vendor-owned prepared state. If a history restore cannot prepare, keep the durable restored descriptor with the existing missing/failed fallback and retry state.
4. Add the shared chooser to the KeysUI track rail and a selected-track status/control surface for **Change Instrument**, **Open Editor** and applicable **Retry**. Preserve selection by ID, keyboard navigation, accessible labels, focus return on cancel, and separate refresh for the roll. When hosting is compiled out, present built-ins and explain hosted availability.
5. Qualify against the signed 05C.2 build with matched 8,192-note replay workloads. Hold steady scroll, move and resize at the existing 2 ms p95 CPU-submission ceiling, and investigate repeatable regression against the baseline. Target 8 ms p95 for ordinary chooser/control work, with discovery, vendor preparation, state capture, and viewport binding separately measured. Record build, hardware, device rate/buffer, fixture, samples, vendor and timing endpoint. Retain the existing audio and platform qualification boundaries.

**Constitution check.** Composition remains the single authoritative document and history owner. Track, clip, note and compatible slot identities stay stable. Existing prepared resources and one JUCE device callback remain in use. Discovery, loading, validation, state capture and retirement stay outside the callback. The writer, file format, local hosting capability gates, and React and legacy fallbacks remain in force. [Realtime contracts](realtime.md) · [Application core](application-core.md)

## Acceptance criteria

| Capability | Required evidence |
|---|---|
| Add Track | In a signed Release build, create Bass, Drums, one discovered AU, and one discovered VST3 using the same chooser. Verify duplicate labels, instrument-only filtering, keyboard and cancel behavior, the empty catalogue, and scan failure/progress. Use disposable projects and the existing local qualification fixtures. |
| Change Instrument | In the actual desktop app, assign a plug-in to a built-in track with existing MIDI, replace it, then switch back to a built-in. Keep stable track and clip IDs, note data, placements, selected clip, and track mixer/output. Verify editor open/close and successful replacement with the old editor open. Confirm rename, reorder, deletion and dense MIDI gestures still work. |
| Failure and races | Deterministic fixtures cover missing and failed loads, capture failure, repeated requests, cancellation, deletion during load, project replacement, same-rate device restart, playback/dialog races, and rejection of wrong IDs or stale generations. Confirm the old assignment and editor survive failed replacement and retired editors close before their processors. |
| History and persistence | Verify single-step assignment undo/redo interleaved with note and track edits, stable slot IDs where applicable, restored opaque bytes, unloaded/missing fallback, and save/reopen from both frontends. Verify React undo of a native change and native undo of a React change. |
| Regression and performance | Run KeysUI Release, embedded fallback Release, native-only build, frontend, focused ASan/UBSan, matched viewport/edit replays, and signed Release desktop acceptance. Check selection and roll refresh instrumentation and verify no new Keys-owned callback dependencies. Keep acoustic, physical latency, raw callback and vendor-wide evidence separate. |

## Implementation and qualification

KeysUI exposes one AppKit chooser, native replacement controls, a separate editor action, and retry/cancel status. MainView supplies the existing registry snapshot and scan request. Typed `AssignMidiInstrument` is shared with React v1 hosted assignments. Composition commits replacement only after preparation and old-state capture succeed. It preserves selections, routes, MIDI and placements. Undo/redo shares the bounded structural and MIDI history, restores the recorded descriptor and bytes, and reloads a hosted processor with a fresh generation. The control owner invalidates stale work and retires editors before processors. There is no change to the audio callback or document format.

Release passed 9/9 with KeysUI and 8/8 with embedded fallback. The native-only build succeeded, frontend passed 4/4, and focused ASan/UBSan passed 2/2 with leak detection disabled. The hosted fixtures covered failed replacement preserving an editor, cancel and late completion, independent instances of the same plug-in, saved state and shared assignment undo/redo. Existing lifetime cases also cover deletion during load, stale generations and device restart.

In the signed persistent build, desktop input exercised built-in creation and both catalogue formats through **Add Track**, and used **Change Instrument** for AU-to-VST3, built-in-to-AU and AU-to-built-in changes. The Apple DLS and VST3 fixture editors opened. Two tracks using the same VST3 had distinct stable track and slot IDs. React undid and redid a native assignment with Clip 1 selected. The save and native reopen retained the instruments, MIDI content, clip instances and placements. Loader failures and races were exercised in deterministic tests. The isolated scanner helper produced both desktop catalogue entries. The chooser surfaced an invalid disposable catalogue during setup. A complete scan of the installed vendor library, VoiceOver, acoustic listening and independent real-time callback qualification remain open.

Matched serial Release replays used the same 8,192-note fixture, window geometry and 44.1 kHz / 512-frame route on the MacBook Air M5. The 450-step viewport and 182-step edit runs stopped preview with zero deferred submissions on both builds. Each p95 below has 89 steady samples from scripted input to CPU submission.

| Action | 05C.2 p95 (ms) | 05C.3 p95 (ms) |
|---|---:|---:|
| Scroll | 1.009 | 0.991 |
| Move draft | 0.512 | 0.526 |
| Resize draft | 0.491 | 0.494 |

Desktop command-return samples were 0.037–0.053 ms for enqueueing hosted replacement, 0.086–0.146 ms for hosted track creation and 1.023 ms for switching the AU to a built-in, including synchronous state capture. Hosted async preparation, chooser interaction and display presentation are outside these command samples. This is a small observed range. It does not establish vendor preparation or input latency. Instrument-only changes preserve the existing roll binding.

## Reopen selection correction

The reported disposable file serialized all three MIDI tracks and the four placed clips. Clip 4 was empty. Clips 5, 6 and 8 held 11, 48 and 8 notes respectively. The original signed 05C.3 release opened Clip 4 and continued showing zero notes after hosted restoration completed. The signed 05C.2 release reproduced this selection, and selecting Clip 5 displayed its 11 notes. The accepted 05C.2 checkpoint (`22c8fc7`) has the same first-track/first-editable-clip rule. The original 05C.3 acceptance fixture started with a populated Clip 1, so its reopen check did not exercise this case.

`Composition::replace` now selects the first MIDI track in document order with a populated arranged clip, then the first such clip for that track in arrangement order. A note must overlap the instance’s editable span. When all arranged clips are empty, the first MIDI track and its first editable clip remain the authoring target. This applies to both KeysUI and the React state projection. Selection is derived on open and is not persisted. File encoding, stable identities, placements and async plug-in ownership are unchanged. The selection scan only runs when replacing the document on the control thread.

`KeysHostedProjectTests` now starts a writer process and three separate reopen processes. The writer builds a multi-track, multi-clip project through both typed and React v1 edits, replaces an instrument, exercises undo/redo and saves. The readers check the initial native binding and projected notes, fail AU preparation, simulate missing VST3, then compare all track/clip and note projections and the full re-saved file. This covers the shared frontend protocol and process-separated owner/codec behavior. Signed desktop additionally verified the preserved report copy after reopen at Clip 5 and explicitly selected Clip 6 (Apple DLS AU) and Clip 8 (Diva VST3). The native roll reported 11, 48 and 8 notes, respectively. The preserved file is byte-identical to the reported save and kept read-only.

A second signed desktop test used a separate AU, built-in Drums and VST3 project. It drew four notes across three clips and saved them. The saved file recorded varied pitches, ticks and lengths, alongside seeded notes of varied velocities. The original process exited, and an explicit relaunch of that path displayed three notes each in the edited Clips 1, 5 and 7. The saved file hash was unchanged on reopen.

Post-fix KeysUI Release passed 9/9, embedded fallback Release passed 8/8, focused ASan/UBSan passed 2/2 and frontend passed 4/4. Native-only Release built successfully. The 450-step viewport and 182-step edit replays completed, including the ASan/UBSan edit replay with leak detection disabled. Preview stopped and all three reported zero deferred submissions. A Release edit run overlapped the desktop checks and recorded a 6.529 ms nearest-rank resize p95. The separate rerun below used the completed, unobstructed resize sequence for comparison.

| Scripted input to CPU submission | Original 05C.3 p95 (ms) | Corrected 05C.3 p95 (ms) |
|---|---:|---:|
| Scroll | 0.991 | 0.923 |
| Move draft | 0.526 | 0.493 |
| Resize draft | 0.494 | 0.382 |

These are interpolated p95 values over 89 steady samples each on the 8,192-note fixture at 44.1 kHz / 512 frames. The production replay flags are `--keysui-replay` and `--keysui-replay-edits`, used with `--keysui "--keys-project=<fixture>"`. Raw logs, the saved-note comparison, and signing/build provenance are in the persistent qualification directory. Acoustic listening, physical latency, display presentation and independent callback qualification remain open.

## Human acceptance build

The refreshed locally ad-hoc-signed Release, build provenance and logs are under `~/Applications/Keys DAW - Phase 05C.3 Persistence Fix`. There are two separate project files. Use `fixtures/Persistence acceptance.keysproject` for edits. Keep `evidence/Reported acceptance - preserved.keysproject` read-only as diagnostic evidence. The isolated manual catalogue contains Apple DLSMusicDevice AU and the local KeysUI Editor Fixture VST3.

```sh
root="$HOME/Applications/Keys DAW - Phase 05C.3 Persistence Fix"
open -n -a "$root/Keys DAW - Phase 05C.3 Persistence Fix.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" \
  --args --keysui "--keys-project=$root/fixtures/Persistence acceptance.keysproject"
```

1. Confirm Clip 1 opens with its saved note even though Clip 4 is empty and comes first in the file. Show the **Tracks** sidebar if hidden.
2. Choose the built-in Drums track, the track with Apple DLSMusicDevice in the Instrument column and a track with KeysUI Editor Fixture in that column. Use the **MIDI clip** menu after each track switch. Add a clip with **+ Clip** as needed. Press **P** to use Pencil, click or drag to draw notes of different lengths, and edit some velocities in the lane below.
3. Optionally use **Change Instrument** on a populated track and check it through **Undo** and **Redo**. Click **Save**, then press **Command-Q** to fully quit the test app.
4. Run the same command to explicitly reopen the same file. Confirm the initial populated clip and select each edited track and clip to verify the pitches, positions, lengths and velocities. Repeat the save–quit–reopen cycle. The owner reported this workflow passed and accepted Phase 05C.3 on 2026-12-11.
