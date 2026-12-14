# Phase 05A and 05B.1 · Qualification and native MIDI gestures

**Status** Phase 05A completed where the local setup and input tools permitted. Phase 05B.1 is implemented in the opt-in macOS workspace. The remaining qualification items and large-clip commit cost apply before wider adoption. Approval covers these two slices and the existing [ADR 0003](../adr/0003-keysui-sdl-backend-proposed.md) scope.

[Phase 05B.2](midi-edit-performance-05b2.md) follows this record with stage timings and optimized measurements.

## Phase 05A baseline

The retained Phase 04F Release bundle on MacBook Air M5 (arm64 macOS 26.6 25G72, 2× internal display, MacBook Air Speakers 48 kHz/512 frames) completed two dense and two 262,144-note replays. Each ran 450 steps using the existing production clip preview, stopped and submitted its final frame with zero deferred acquisitions. Desktop Control observed keyboard selection and cancellation, history actions, actual playhead progression and Stop, minimize/restore and React handoff. Earlier Phase 04F acceptance covers disposable Open/Save, a drag beyond the resized window edge and dirty-quit cancellation. [Phase 04F report](keysui-phase-04f-implementation.md)

The existing read-only catalogue at the JUCE-resolved `~/Library/Keys/PluginCatalog-v1.json` supplied two descriptors to a disposable home. `HOME` and `CFFIXED_USER_HOME` scoped the process, and Foundation returned the disposable directory as the resolved home. The original catalogue hash matched entry. No vendor-library scan was performed.

| Plug-in | Actual Phase 04F desktop result |
|---|---|
| Apple DLSMusicDevice AU 1.6.0 · `aumu,dls ,appl` | Native Instrument opened the floating JUCE editor. Pointer focused a value field, Tab selected the next field, and closing restored focus to the roll. Reopen and Quit followed the existing dirty-project confirmation; Discard closed the disposable project. |
| MT-PowerDrumKit VST3 2.1.4.0 · `manda audio:18ca9410` | Native Instrument opened the installed vendor editor. The vendor showed a write-access warning in the isolated home. Hide returned focus to the roll (N selected a note), reopen restored the editor, and Quit/Discard exited. Vendor-internal keyboard navigation, settings persistence and audition remain open. |
| Project replacement | The existing VST3 fixture and Apple DLS owner trials cover editor retirement on project replacement. The actual vendor window switch while open still needs a dedicated desktop check. |

Physical trackpad and listening checks need hands-on input. This machine exposed only its internal Retina display, and the configured hardware input layout was U.S. VoiceOver speech and live IME were not directly verified. The Command Line Tools install lacks a working `xctrace` Instruments environment. Raw callback tails, underruns and physical input to drawable presentation remain open. The position and smoothed load telemetry cover live preview readback only. Maintain the 33.4 ms p95 presentation gate for a directly measured endpoint.

## Phase 05B.1 interaction and transaction

- Click a note body to select and drag it to move in time and pitch. Grab a left or right edge to change that edge only. Shift/Command-click toggles a note in the selection. Beginning a drag on an already selected note retains the group. The original hit winner, real edge positions and a handle width of at most six logical points (one-third of the note width at most) determine the target. A viewport-clipped edge is ineligible. Blank drags still marquee.
- **Snap** is an AppKit checkbox with roll shortcut **G**. It starts on with the shared 240-tick Grid setting, like React's straight default. Turning Snap off uses one-tick precision. An invalid grid field leaves Q's existing validation error and uses the default 240 ticks for a snapped gesture. Capture freezes the step for the current gesture. Content coordinates and full revision extents follow the existing React edit and Phase 04F view contracts. Trimmed placements still frame playback at their offset and refer to the shared content for edits.
- `PianoRollView::pressNote` captures the epoch, instance/content/revision, original selected Note IDs and values, hit mode, anchor and allowable group deltas. A three-logical-point Manhattan threshold starts the draft. Snapping uses the grabbed edge and React's later-line midpoint rule. Model limits constrain a common delta across all selected notes, including offscreen members. Minimum duration is one tick. MIDI pitch remains in 0–127, and both resizes preserve pitch.
- `updateNoteDrag` and `draftNotes` draw a clipped accent overlay. Pointer motion updates dynamic geometry only. Escape, focus loss, modal action, clip/revision/offset/epoch change or layout/scroll/zoom cancels the draft. The first Escape cancels an active gesture and retains selection. The next Escape clears selection. AppKit delivers release beyond the window edge. Content bounds constrain the final intent. Clicks below threshold and zero deltas create no edit.
- `finishNoteDrag` emits at most one `application::AdjustSelectedMidiNotes` command. `Composition::execute` runs the same epoch/busy and active revision checks as quantize, then forwards one `project::AdjustNotes` to `MidiEditService::commit`. React v1 decodes its original `adjust` fields into the same command. Immutable history, selection IDs, error and conflict behaviour, save/reopen and preview refresh stay with the existing owner. No note-edit keyboard shortcut was added. Keyboard selection, scroll, quantize, clipboard, history and preview remain available.
- Roll back through **React UI**, omit `--keysui`, or build with `KEYS_BUILD_KEYSUI=OFF`. The document schema, live Arranger, audio device, callback, preview owner and floating editors retain their existing paths. [Viewport adapter](../../../src/keysui/PianoRollView.cpp) · [Native input and overlay](../../../src/keysui/Workspace.mm) · [Command](../../../src/application/AdjustSelectedMidiNotes.h) · [Owner](../../../src/Composition.cpp)

## Verification

| Scope | Result |
|---|---|
| Enabled and disabled Release | CTest 9/9 with KeysUI and 8/8 in the disabled embedded build. Disabled native-only app built. Node tests 4/4. The validated desktop bundle was a temporary copy signed ad hoc and checked with `codesign --verify --deep --strict`. |
| Focused Debug ASan/UBSan | Both suites and the 182-step dense desktop edit replay passed, with `detect_leaks=0` on macOS and `halt_on_error=1`. SDL C/ObjC, vendor modules and system AU are outside host sanitizer coverage. |
| Contracts | `noteDragGestures` covers overlapped hit winner, no-op, group movement with an offscreen note, actual versus clipped edges, snapped and one-tick movement, resize bounds/pitch and scope cancellation. `workspaceAdjustContract` covers active/stale project and revision, busy and malformed v1, invalid selections, no-op redo retention, exact typed/v1 parity, one history item, linked versus independent content, save/reopen and playback/Stop. The hosted timing fixture checks old and moved note onsets at exact samples around loop-revision adoption. |
| Native desktop | In a disposable three-note project, moved one note while actual preview played, Shift-selected a group, resized both left edges with Snap on and both right edges with Snap off, then stopped, undid/redid, saved, opened the same project in React and relaunched the saved copy in KeysUI. A mouse-up beyond the left edge produced one bounded edit. Undo and dirty Quit/Discard preserved the saved file. On disk the accepted notes were `(id,tick,length,pitch) = (1,240,738,61), (2,960,738,64), (3,2640,360,67)`. Original note IDs and unselected note stayed intact. |

Reuse the builds and disposable project generator in the [continuation document](../AGENT-CONTINUATION.md#build-launch-and-measure). For edit replay, replace `--keysui-replay` with `--keysui-replay-edits`. This diagnostic explicitly selects a central band of visible notes, runs 90 drafts and one release per gesture under actual preview, stops, discards its in-memory test changes and quits. It writes no project files. Run only on a disposable fixture and allow one app instance at a time. Expected terminal marker is `keysui_edit_replay_complete=182 preview_stopped=1 discarded=1`.

## Performance and open gate

Compared serial Release runs on the same M5 and display. The original replay used 180 samples per action per fixture in each phase. Edit replay used three runs per fixture with 90 frames per draft and one release per action. Draft p95 excludes each gesture's initial selection upload and measures replay operation receipt to CPU submit return. Dynamic payload includes draft notes and the usual small overlay. Release spans draft finalisation, the owner transaction and existing preview refresh, up to the typed return. The subsequent view refresh is outside that interval.

| Fixture | Scroll p95 05A / 05B.1 | Move / resize draft p95 | Largest steady overlay | Release range, six events |
|---|---:|---:|---:|---:|
| 8,192 dense | 0.751 / 0.792 ms | 0.496 / 0.520 ms | 207,120 bytes | 2.10–4.31 ms (4,247 notes selected) |
| 262,144 indexed | 0.587 / 0.500 ms | 0.367 / 0.373 ms | 28,560 bytes | 32.09–64.52 ms (512–526 notes selected) |

Drafts met the 16.67 ms p95 work gate, with no commit or note-index rebuild per pointer move. All six edit replays applied move and resize, stopped and discarded the changes, with zero deferred acquisitions. Large-clip releases take multiple refresh periods on this display. Source traces show that the shared service copies and validates the revision and the existing preview update prepares and sorts revision-wide MIDI events synchronously on control. This run does not attribute elapsed time between those steps. Measure them separately before introducing a release budget or promoting larger workloads. Keep the current opt-in gate. The display presentation gate and the physical/hosted evidence above remain open.

Local run logs and the replay runner are under `/private/tmp/keys-phase05.o8z4SWxT`. The timings are evidence for the declared workloads and software endpoints. [Next steps](../13-NEXT-STEPS.md)
