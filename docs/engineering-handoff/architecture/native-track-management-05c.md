# Phase 05C · Native track management

The project owner accepted Phase 05B.4 and approved Phase 05C.1 on 2026-12-09. The owner accepted Phase 05C.1 and approved Phase 05C.2 on 2026-12-10, including shared transactional undo and redo for track edits.

## Source contracts

- [ProjectDocument](../../../src/project/ProjectDocument.h) stores tracks in document order and references them by `TrackId` in Arrangement placements and Session slots. [TrackEdits](../../../src/engine/TrackEdits.cpp) already creates, erases and reorders tracks. Creation allocates IDs above the persisted watermark. Erase removes placements and scene slots and retains clip-library data. Ordering has no separate persisted representation.
- [Composition](../../../src/Composition.cpp) owns project epoch, track and clip selection, preview, and publication to both views. React's existing track and clip commands create built-in and hosted instrument tracks, associate new clips with the selected MIDI track and reject a selected clip on the wrong track. Choosing a track clears clip selection. [React MIDI Project](../../../frontend/src/CompositionView.tsx)
- [CompositionHosted](../../../src/CompositionHosted.cpp) owns per-track plugin instances, load generations and floating editors. Deletion currently enters through a hosted-build v1 action. It refuses active preview, Arranger playback or recording, retires the per-track slot and prunes unreferenced instrument state. Hosted completions check owner and device scope.
- Track mixer and arm data exist in the project schema. Detached Arrangement rendering evaluates mixer routing. Production MIDI Project preview has a single selected clip and the direct built-in and hosted paths treat mixer fields differently. The live Arranger arm button targets a distinct style lane. [Preview](../../../src/CompositionPreview.h) · [Audio owners](../03-AUDIO-ENGINE.md#production-composition-preview)
- Existing Undo/Redo uses clip-content and link history. Track changes have no existing structural history. [MidiEditService](../../../src/project/MidiEditService.cpp)

## Specification and acceptance

### 05C.1 · Track list, creation and clip selection

- Add a compact, keyboard-focusable, scrollable MIDI track list with stable-ID selection, track names and instrument labels. Keep the existing clip picker and floating instrument editor. Use the document order and keep equal display names distinct. Empty projects offer built-in Bass and Drums creation.
- Create a clip on the selected track using the existing bar-length contract. Explicit track changes clear the clip and pending roll gesture, and retain the current behavior of stopping preview. A clip selection binds only if its placement belongs to the selected track. Preserve the remaining track under a React/KeysUI switch. Opening a replacement project uses the owner's existing initial MIDI track and clip rule.
- Acceptance covers empty project, both built-in instruments, duplicate labels, wrong-track clip rejection, active preview switch, roll reset, scrolling and keyboard navigation, save/reopen, and React-to-KeysUI and KeysUI-to-React project visibility.

### 05C.2 · Rename, ordering and deletion

- Rename in a native text field. Trim and limit to the existing 64-character naming convention. Reject empty, stale or invalid targets. Cancel leaves the prior name. A same-name request leaves document state unchanged. Keep text shortcuts with AppKit.
- Move a selected MIDI track one position among visible MIDI tracks, using stable IDs and existing document-order transactions. Preserve all track IDs, placement and clip references, and relative order among audio tracks. Keep selection by identity.
- Confirm deletion by track name because it also removes the track's placements and scene slots. Capture the original epoch, revision and track ID across the confirmation. Refuse running preview, live playback and recording, including races at confirmation. Preserve slot retirement and late-load handling. After selected-track deletion, select the first surviving MIDI track and clear the clip, as in the current v1 action. Deleting another track keeps the current target. The last deletion leaves an empty track list and roll.
- Acceptance covers cancellation and stale confirmation, same-name and invalid rename, order and selection stability, first/last deletion, unrelated and linked clips, pending and loaded hosted slot removal, opaque plugin state, stable-ID non-reuse, MIDI undo/redo after track operations, save/reopen and fallback interoperability.

### Scope boundaries

The native editor continues to open an existing hosted instrument through its current owner. React retains the instrument catalogue, assignment, bypass and retry controls. Keep mixer and record-arm flags intact on save and track edits. Adding editable mixer or arm controls here would require defining project preview, multitrack playback or recording behavior. Rename, reorder and delete are in the same undo/redo sequence as MIDI edits and link independence. Phase 05D and desktop multitrack playback require their own approval.

## Technical plan and constitution check

1. Extend the immutable workspace projection with track summary data from Composition. Extract reusable typed track and clip commands and use Composition's epoch/busy checks. Retain existing React v1 selection, creation, delete and reply semantics. Scope new native rename, relative move and confirmed delete to an exact captured workspace version. Resolve any new target on the control thread before mutation.
2. Reuse `engine::TrackEdits` for ordering, creation and validated deletion. Keep preview stop/detach, plugin slot ownership and generation checks in Composition, and persist through the current project writer. Rename changes metadata only. For deletion, retain the existing clip library and document-wide MIDI history policy. Add focused tests before exposing destructive UI actions.
3. Bind a native AppKit list and controls in a collapsible sidebar alongside the SDL roll. Keep list selection and commands based on track IDs. Refresh sidebar data only when the projected rows or selected track change. Reserve a single layout boundary between the rail and roll so the track list can be reused by a future Arrangement view. Preserve the canvas renderer, clip interaction, pan/zoom and keyboard routing.
4. Qualify enabled Release, embedded fallback Release, legacy native-only build, frontend, and focused ASan/UBSan. Run 450-step viewport and 182-step edit replays against the same dense workloads used in Phase 05B.4, plus disposable interactive acceptance. Report paired CPU-submit p95 for scroll and move/resize drafts, with a working budget of 2 ms for steady p95. Benchmark selection and track-list refresh on sparse and dense projects with 1 and 32 tracks, separating owner work, AppKit list refresh and piano-roll bind. Aim for 8 ms p95 on ordinary controls and report dense roll rebuild separately. Reuse existing Arranger, project playback and plugin tests to guard unchanged paths.

The plan uses one document, one active project preview owner, a single JUCE device callback and the existing hosted lifecycle. All new track operations and view allocations run on the control thread. Existing formats, routing and capability gates stay in force. The prior acoustic, vendor, raw callback, presentation, VoiceOver, live IME and display-transfer evidence gaps remain open.

## Entry baseline

2026-12-07. Branch `handoff/keys-stage5-complete` at `1503e47062eac429e1483455b34fbda3239378d8`, with an empty index and 47 modified tracked and 107 untracked paths before this plan. Existing Release binaries passed 9/9 enabled CTest and 8/8 embedded fallback CTest. The native-only target built. Frontend passed 4/4 and focused ASan/UBSan CTest passed 2/2 with leak detection disabled. The retained signed Release app loaded the 8,192-note fixture and reached window-ready during a fresh replay attempt. The attempt was stopped after more than 40 seconds without a logged first submission. Use an unlocked desktop to rerun the matched baseline before making a performance comparison. The earlier Phase 05B.4 replays retain their original passing evidence. Entry logs are in `/private/tmp/keys-phase05c.WYASnOFO`.

## 05C.1 preservation and replay baseline

2026-12-09. The 47 modified tracked and 108 untracked paths matched the handoff manifest. The owner approved a local checkpoint of 154 paths, including the tested overlapping instrument and Arranger work and linked engineering history. The pre-edit tree was stored at `checkpoint/keys-05b4` (`ba4dbd30f479d151517fa7ca2fa4ddd72fcbf2d7`) through an isolated index. The private project, ignored metadata and generated build outputs were outside the checkpoint. The current branch and real index stayed in place.

The retained signed Release bundle passed strict signature verification. A default-home launch exited before initialization while the user's MIDI Arranger instance held the named JUCE interprocess lock. Using a disposable `CFFIXED_USER_HOME` gave the same binary and fixture an independent lock and application data. Both replay modes completed on the 8,192-note copy, with 450 viewport steps and 182 edit steps, stopped preview and zero deferred submissions. One intervening edit run stalled after frame 83 with ongoing preview ticks and a live workspace timer, then a fresh isolated repeat completed. AppKit visibility and occlusion gate frame submission, and replay waits for submission. That is consistent with the intermittent behavior. The original window-ready stall had already passed the lock check and its actual window state was not recorded. Its precise cause remains unconfirmed. The successful matched runs qualify the baseline without a production change.

## 05C.1 implementation checkpoint

`Composition::execute` now admits typed track creation, track/clip selection and clip creation from native controls and the v1 bridge. Existing track allocation and clip validation remain the point of mutation. The native clip create captures the selected stable track ID and rejects a changed target. The AppKit table projects MIDI tracks in document order. It preserves duplicate names as separate rows, supports keyboard selection and reuses the existing clip menu. Sidebar data refresh and piano-roll binding are independent. A changed track clears the clip, stops preview through the existing device owner, and cancels the pending gesture. The legacy preview/render and hosting paths are unchanged.

The desktop opens the track list by default. The matched replay starts with the list collapsed to retain the earlier roll dimensions. Native creation, preview switching and list interaction are separately exercised in the signed desktop build.

## 05C.1 qualification

- Enabled Release CTest passed 9/9. Embedded fallback Release passed 8/8, legacy native-only Release built, frontend passed 4/4 and focused ASan/UBSan passed 2/2 with leak detection disabled. The sanitized 182-step replay stopped preview, discarded edits and shut down with zero deferred submissions.
- `workspaceTrackContract` exercises both built-ins and duplicate names, distinct IDs, empty project and track, invalid length, stale epoch and destination rejection, wrong-track clip rejection, preview stop, draft cancellation, roll clearing, v1 compatibility and persisted identities after reopen. Existing MIDI edit and Arranger suites also passed.
- Signed Release desktop acceptance on disposable projects exercised the empty-state workflow, Bass and Drums creation, one-bar clips, Pencil entry, Up/Down focus, selection and scrolling in a 32-track list, preview stop on track switch, and track-specific clip rebinding. React saw the saved KeysUI tracks and Bass note. KeysUI reopened the saved project and selected Clip 3 created in React. The saved placements were track 1 / clip 1, track 2 / clip 2 and track 1 / clip 3. Acoustic listening, physical input and display presentation timing, VoiceOver, live IME and cross-display behavior remain open.

### Performance

On the same MacBook Air M5, the retained and candidate signed Release builds replayed the same 8,192-note fixture at the same roll dimensions. Each action has 89 steady samples from scripted receipt to CPU submission. Both builds completed 450 viewport and 182 edit steps and had zero deferred submissions in the completed runs.

| Action | 05B.4 rerun p95 (ms) | 05C.1 p95 (ms) |
|---|---:|---:|
| Scroll | 0.967 | 0.948 |
| Move draft | 0.551 | 0.510 |
| Resize draft | 0.599 | 0.515 |

The hosted track-switch fixture sampled 32 iterations per case after four warmups, with preview stopped. At one and 32 tracks, owner p95 was at most 0.1 µs and snapshot projection p95 at most 1.3 µs. Returning to the populated clip bound the nine-note roll in at most 1.0 µs p95 and the 8,192-note roll in 0.150–0.156 ms p95. The 32-track signed desktop sample measured 0.051–0.204 ms for list/menu refresh on track switches. A switch between empty tracks reported `rebound=0`. A populated-to-empty switch separately reported 0.027 ms of roll binding. The interactive sample is a range, and the fixture excludes AppKit, preview detachment and GPU work. These endpoints do not measure hardware or acoustic latency.

### Reproduction

Use the build, test and signing matrix in [Agent continuation](../AGENT-CONTINUATION.md#build-launch-and-measure). Copy the same 8,192-note fixture for both binaries. For each invocation use a fresh temporary Foundation home when another instance is running. Keep the replay window visible.

```sh
CFFIXED_USER_HOME="$test_home" "$app" --keysui --keysui-replay "--keys-project=$dense"
CFFIXED_USER_HOME="$test_home" "$app" --keysui --keysui-replay-edits "--keys-project=$dense"
"$b/release-ON/KeysHostedProjectTests" --bench-track-switch "$sparse"
"$b/release-ON/KeysHostedProjectTests" --bench-track-switch "$dense"
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 CFFIXED_USER_HOME="$san_home" \
  "$san_app" --keysui --keysui-replay-edits "--keys-project=$dense"
```

For AppKit list and model timing, run the signed candidate with `--keysui --keysui-metrics` and inspect `keysui_track_owner_ms` and `keysui_track_refresh_ms` during track and clip switches. Local evidence, including the interrupted baseline trace, is at `/private/tmp/keys-05c1.vO2h9Mms/phase-05c1-evidence.zip`.

## 05C.2 implementation and history

- The AppKit track controls dispatch a typed `EditMidiTrack` using the selected TrackId and captured workspace version. A move identifies the adjacent MIDI track by ID. Rename filters the name through the established trim and 64-character convention. The delete sheet names the track, explains the removed associations and defaults to Cancel. Composition rejects stale confirmations and deletion or deletion history while the project preview, live Arranger or recording is active.
- Composition uses TrackEdits for relative ordering and validated erase. Removal history keeps the track, ordered placements, scene slots and referenced opaque state. The existing clip library and linked content stay in the project. Undo restores saved associations and restores the removed track and its prior clip selection if it was selected. Deleting the selected track chooses the first remaining MIDI track with no clip. The last deletion clears the track and clip. Same-name rename leaves version and history unchanged.
- The existing bounded history interleaves track and MIDI changes in chronological order. Selection remains scoped to the same track and clip during rename or reorder. Metadata history suppresses note-preview re-preparation. An invalid history operation leaves the undo or redo item available. Undo history is in-memory and project reopen starts a new history. As with MIDI changes, a new edit clears redo. Track and clip creation also clear redo because they can depend on the restored target.
- Before retiring a prepared instrument, the owner checks playback is stopped and captures its current state on the control thread. Capture failure leaves the track and editor intact. Successful removal invalidates the load slot and destroys the editor before its processor. Undo restores durable descriptor and bytes, and queues a fresh load with a new generation. The previous editor and live processor lifetime end at deletion. A late completion from a retired generation is dropped. Missing instruments continue through the existing unavailable/fallback path.
- The acceptance implementation uses the same project format and React v1 state and history responses. Replay-only launches use a floating test window and report startup occlusion and deferred submissions. The ordinary workspace retains its window level and normal visibility gate.

## 05C.2 qualification

2026-12-10. Release passed 9/9 with KeysUI and 8/8 with embedded React fallback. The legacy native-only Release app built, the frontend suite passed 4/4 and focused ASan/UBSan passed 2/2 with leak detection disabled. Signed Release completed both recorded replay modes. Debug ASan/UBSan completed the 182-step edit replay. Each completed replay stopped preview and reported zero deferred submissions.

- `workspaceStructuralTracks` covers stale and invalid commands, duplicate names, reordering with a bound clip, delete refusal during preview, deletion of the selected and final tracks, linked placements and scene slots, persistence, ID non-reuse and ordered MIDI and structural history. `undoHostedTrackRemoval` exercises an open fixture editor, failure to capture state, retirement, deletion and restoration across a pending load, rejection of the retired completion, restoration of opaque bytes in a fresh processor and no resurrection of the old editor.
- Signed desktop input on a disposable project verified rename via the native text field, reordering with Clip 1 still bound, disabled deletion during preview, confirmation and cancellation, selected-track recovery, undo/redo, and final-track empty state. React displayed the native result and used its Undo and Redo to apply the same delete history. Saved data reopened in the final signed native app with track IDs 2 and 1 in that order, the name Melody, and three preserved placements. Hosted deletion and undo were qualified by fixtures. Vendor editor retirement was outside this desktop session.
- The initial candidate replay stalls were investigated. The startup diagnostic observed `visible=1 miniaturized=0 occlusion_visible=0 dirty=1 deferred=0`. Preview ticks also continued during a partially submitted run from the same build. The completed runs used the isolated, floating replay window via LaunchServices. This identifies the gate in the instrumented reproduction. The older 05C.1 window-ready stall has no matching diagnostic and its exact cause remains unconfirmed.

### Performance

The signed builds replayed the same 8,192-note fixture and viewport dimensions on the MacBook Air M5. Each value is p95 from scripted receipt to CPU submission over 89 steady samples. The retained 05C.1 log used 48 kHz/512 frames and the 05C.2 run used 44.1 kHz/512 frames, so this is a UI-workload comparison with a different preview route configuration. No audio deadline or presentation conclusion follows.

| UI action | Qualified 05C.1 (ms) | 05C.2 (ms) |
|---|---:|---:|
| Scroll | 0.948 | 0.897 |
| Move draft | 0.510 | 0.459 |
| Resize draft | 0.515 | 0.463 |

In the stopped 32-track hosted fixture, dense clip bind was 0.156 ms p95 in 05C.1 and 0.146 ms p95 in 05C.2 on the same 8,192-note fixture. New operations used 32 samples after four warmups. Preview prep was idle and AppKit refresh was measured separately.

| 32-track operation | 9-note owner p95 (µs) | 8,192-note owner p95 (µs) | 8,192-note roll bind p95 (µs) |
|---|---:|---:|---:|
| Rename | 0.25 | 0.41 | 0.04 |
| Move | 0.13 | 0.17 | 0.04 |
| Delete | 3.13 | 12.95 | 1.16 |
| Undo deletion | 4.61 | 13.93 | 213.90 |

Desktop rename and move reported `rebound=0` and list/menu refresh of 0.061 and 0.842 ms. The command samples exclude the confirmation interaction. Hosted vendor state capture and large clip-library validation may increase destructive-edit cost. History retains deleted plugin state on the control side, bounded by the shared 128-entry history limit. Acoustic listening, physical input latency, display presentation, callback tails and device-transition qualification remain open.

The existing 05C.1 test and replay commands remain valid. Use `KeysHostedProjectTests --bench-track-edits "$disposable"` on a single-track fixture to reproduce the 32-track cases. The signed app can be launched with `open -n -W -a "$bundle" --env "CFFIXED_USER_HOME=$test_home" --stdout "$log" --args --keysui --keysui-replay "--keys-project=$dense"`. Use the edit replay flag for the second mode and separate test homes when an existing instance is open. Raw results are at `/private/tmp/keys-05c2.1JckrVdJ/phase-05c2-evidence.zip`.
