# Piano roll to Live Arranger integration

> Historical Task 03 design. The [Task 03 audit](../audits/task03-arranger-integration.md) records its implementation. The [multitrack parts design](live-arranger-multitrack-parts.md) and [current project/style contract](../engineering-handoff/04-PROJECT-AND-MIDI.md) cover the later schema-3 workflow.

## 1. Current architecture

The inspected checkout is `handoff/keys-stage5-complete` at `e291ded`, with Task 02 code and both audit reports present as uncommitted work. The current source includes Task 02’s native project quit guard and single device renderer. The older handoff describes separate JUCE callbacks and predates those changes.

| Path | Verified source behavior |
| --- | --- |
| MIDI Project authoring | `PianoEditor.tsx` emits gestures. `CompositionView.tsx` sends native intent through `compositionBridge.ts`, with project epoch and expected clip instance, content and revision. `Main.cpp` forwards the composition request. `Composition.cpp` and `MidiEditService` validate and apply edits to the native `ProjectDocument`. Selection and gesture previews live in React. |
| Clip ownership | A track’s Arrangement placement refers to a clip instance. The instance refers to content and carries a source offset, length and loop flag. Linked instances share current content. Revisions are immutable and hold shared clip data. The project serializer preserves identities, revisions, placements and note data. |
| Project preview | `CompositionPreview` prepares a one-track built-in instrument plan and uses `MidiRevisionPlayer` to emit sample offsets. It loops or plays once according to the selected instance. Playback uses the current live tempo. The selected clip preview and the legacy renderer share `DeviceRender`, which gives legacy play and recording priority. |
| Live Arranger | `MainView` owns `StyleTimeline`. Each section points to an inclusive bar range in one timeline. Bars contain generated eighth-step masks with recorded-part flags, and the timeline contains exact-tick recorded notes. `Arranger::replaceTimeline` prepares per-bar events. `Arranger` renders built-in Drums and Bass directly to audio. Incoming MIDI and laptop controls drive live commands, chord detection and legacy recording. This production path has no external MIDI note dispatch. |
| Newer engine | `LaunchScheduler` and the two-track `SessionHandoff` exercise sample-domain section/source transitions in fixtures. `AudioEngine` and `RenderPlan` implement track and bus routing and are used by production single-clip preview. `TrackEdits` handles model transactions. The production arranger has its own transport, event cursors and instrument behavior. |

See [Architecture](../engineering-handoff/01-ARCHITECTURE.md), [Audio engine](../engineering-handoff/03-AUDIO-ENGINE.md), [Project and MIDI](../engineering-handoff/04-PROJECT-AND-MIDI.md), [Bridge](../engineering-handoff/05-FRONTEND-AND-BRIDGE.md), [Stage 5 audit](../audits/stage5-independent-audit.md) and [Task 02 remediation](../audits/task02-stability-remediation.md).

## 2. Verified integration gap

The composition bridge handles clip edits, selection, persistence and preview. Live Arranger’s Assign bars action sets the section’s range within the current style. Neither operation copies MIDI from a project clip into the style. `LegacyStyleAdapter` converts between full style and compatible project representations, with reverse conversion requiring legacy-specific tracks, scenes and lanes. It is useful as a reference for compatibility tests. A normal Drums clip authored in MIDI Project does not meet its full-style contract.

## 3. Recommended architecture

Treat **Assign to Arranger** as an explicit copy of the selected effective clip window into the current style. Use a native transaction on the JUCE message thread. Resolve the source from the exact project/clip revision, prepare and validate a candidate style, and install it through the existing quiescent arranger replacement path. Reuse the format’s recorded-Drums notes and flags. The current style then plays independently of the source project. Piano-roll edits affect the style when the user explicitly assigns again.

The first useful milestone is a non-empty one-bar Drums clip with loop enabled, assigned to a one-bar Main A range. Permit assignment and restoration with arranger transport and recording stopped. Use the existing Drums renderer, section selection and transport. Follow with other valid ranges and sections after their respective transition tests pass. Keep pitched accompaniment a separately approved extension.

## 4. Assignment data model

- **Source** — project epoch, selected track, clip instance ID, content ID, expected revision ID and resolved instance window. Validate the placement belongs to the asserted Drums track. Neither React note arrays nor a path to the project are inputs.
- **Destination** — style edit generation, section enum, Drums part and resolved inclusive bar range. A replacement prompt is valid for that exact source and destination. Every style mutation invalidates stale prompts. Reject overlapping section ranges in the first release because sections share physical bars and a write could change another section. Reject duration mismatch instead of implicitly resizing a section or another lane.
- **Stored musical data** — existing `StyleNote` tuples at destination-global ticks and the Drums bit in each target bar’s `recordedTracks`. Set the bit even on silent bars so starter hits cannot leak in. Preserve the other part’s flags, masks and notes, plus all ranges and bars outside the target. Keep original destination Drums masks available to the legacy fallback or session restore.
- **Session undo** — store one bounded before/after delta for the latest assignment, including the prior notes and Drums recorded bits. Use a generation check for restore or redo. Invalidate on intervening style open, range changes, recording commits or other style content edits. Restore means restoring the exact previous drum pattern. A reassignment records the immediately previous pattern. Expose style undo/redo separately from the piano-roll note history.
- **Source changes** — later edits, project undo/redo, linked revision changes, forking, clip/track deletion and project closure leave the materialized style intact. A stale source before commit rejects the operation. Independent and linked instances copy their effective window at the chosen revision and then follow the same snapshot policy.

## 5. Playback and timing strategy

Both paths use 960 ticks per quarter, and the style uses 4/4 at 3,840 ticks per bar. Map each note interval by intersecting it with the half-open instance window `[offset, offset + length)`. Rebase surviving notes to the destination start and retain pitch and velocity. Duration is exact for intervals inside the window and trimmed at its edges. Reject unsupported placement or meter assumptions and non-note channel events in the first milestone. MIDI channel and note ID have no equivalent in style tuples. Validate pitch, velocity, bounds, maximum 64 style bars, 16,000 total style notes and the current file size limit. Reject an existing destination note spanning a replacement edge until a preservation policy is approved. Sort deterministically, using a stable source order for same-tick attacks. No quantization to the starter grid.

The transport controls BPM for both workspaces. Copying musical ticks preserves swing and syncopation without freezing seconds or sample indexes. `Arranger::audioDeviceIOCallbackWithContext` resolves its prepared events against the existing per-sample tick progression. Keep its existing block-responsive control timing and tick rounding. Prepare validation, conversion, storage and sorting on the message thread. Install while stopped, with the arranger quiescent through Task 02’s router. Serialize the stopped-state check and publication against incoming transport commands, or defer/reject a raced commit. A later Play must see either the complete old pattern or complete new pattern. Keep JUCE’s existing callback lock hold short, with preparation and destruction outside it.

| Section | Existing transition behavior to preserve |
| --- | --- |
| Main A/B/C | Main selection applies at the next eligible bar boundary during Main playback. At the range end, selected Main loops from its first bar. |
| Intro | Can start transport. Enters on start or at the eligible bar boundary, runs its range, then returns to selected Main unless another section is queued. |
| Break | Requested during playback, enters at a bar boundary, then returns to Main after its range unless a command takes precedence. |
| Fill | Immediate on callback handling during playback, preserving within-bar phase. The pre-entry prefix of the first Fill bar is skipped. Events exactly at entry remain eligible. Remaining Fill bars play normally, subject to queued transitions. The generated fallback snare is suppressed for recorded Drums. Ending ignores immediate Fill. |
| Ending | Queued for a bar boundary. Plays its assigned range and stops. Once inside Ending, the existing Ending branch controls completion. |

Stop clears arranger voices and cursor state, and restart schedules from the section’s start. Loop and jump tests must show one attack at each eligible boundary, with no stale or duplicate retrigger. Built-in drums are envelope-based one-shots. The copied duration is preserved in the style for editing/interchange, and it does not gate the drum envelope. Kick 35/36 and snare 38/40 map to the existing instruments. Note 42 and other pitches trigger the existing hat fallback. The renderer retains one state per drum voice type, so same-type overlaps and tails follow existing behavior. There is no chord transposition for Drums.

**Pitched extension.** The existing recorded Bass path interprets pitches relative to a C-based chord template, adds the current root and remaps written third/fifth pitch classes for chord quality. It is monophonic and sorts releases before attacks at equal ticks. Noncontiguous transitions clear the held Bass note. Enable Bass assignment only with an explicit **Follow chords, C-based monophonic Bass** mode and source validation for overlaps and boundary releases. Absolute pitch playback would require a separate persisted compatibility mode and changes to legacy rendering. Keep it unavailable until those semantics are approved and implemented.

## 6. Persistence strategy

Save the performance result in standalone schema-2 `.keysstyle` using the existing Save Style action. Save the editable source in `.keysproject`. To resume both workflows, reopen the project and its style. Opening only the project leaves the active style alone. Opening only the style restores the actual arrangement and sounds without the project, including when it was deleted. The materialized style duplicates only the assigned playable notes, and no engine holds a cross-document reference.

Mark style dirty on assign, restore and redo. The style title and file workflow expose this independently of the project dirty flag. **Before enabling assignment**, add Save/Discard/Cancel protection for replacing a dirty style and for normal application exit. Keep one coordinated quit request, sequence project and style decisions without recursive quit, and retain documents on failed or cancelled writes. Save an existing custom style only on explicit user action. Offer Save Style As for a separate performance copy. Do not equate Save Project with Save Style.

Schema 2 stores playable notes and flags. Session provenance and exact restore history end when the style is reopened. The restored style plays the assigned pattern, and the user may replace it again or open a separate prior style file to recover the original. A persistent Remove Assignment action, same-file baseline restore, source links and automatic project-to-style reopen would require explicit format or workspace decisions. Retain the current schema-1 import path and verify the generated schema-2 file with existing schema-2 consumers. Validate round trips and old-style fixtures.

## 7. UI/UX workflow

1. Open the MIDI Project and select a clip on a Drums track. Draw the beat in the piano roll.
2. Place **Assign to Arranger** near existing clip actions. Enable it for eligible selections and surface a concise reason for stopped-state, length, overlap or data restrictions.
3. Open a compact confirmation with **Section** and **Part**. Default to Main A and Drums for the first milestone. Expose additional choices only when the native capability exists. Show destination style name, bar range, replacement summary and the note that later edits require assigning again.
4. Confirm replacement when the destination has a generated or recorded pattern. Keep focus in the dialog on native failure and return focus to the originating clip action when closed. Show a concise status such as **Assigned to Main A · Drums. Save Style to keep it.** Provide a session-scoped **Undo assignment** and **Redo assignment** where valid.
5. Choose **Live Arranger**, select Main A and press Play. Reuse existing section indicators, transport and timeline note previews. Keep the Save Style dirty indicator visible. Use existing graphite controls, accessible labels, keyboard focus and track color conventions.

This is an interaction proposal based on the checked-in design system, current source and prior desktop audit. No new UI was rendered for this planning task.

## 8. File-by-file implementation plan

| Step | Files and API | Dependencies, risks and acceptance |
| --- | --- | --- |
| 1. Native transaction | Add a small pure converter under `src/project/` such as `ArrangerClipAssignment.h/.cpp`. Read `ProjectDocument` clip windows and produce a validated edit and reversible delta against `StyleTimeline`. Register sources in `CMakeLists.txt`. | Depends on approving snapshot and replace semantics. Unsupported data, range aliases, size/crossing errors and stale inputs leave both models untouched. |
| 2. Style commit and persistence | `src/Main.cpp`, `src/StyleFile.h` as needed, and `src/ProjectQuit.h` / `src/Composition.cpp` for coordinated close. Use existing style-v2 encoding and track-specific dirty state. | Publish the style only after validation. Reopen restores playback without the source. Dirty style replacement and combined quit preserve both documents on failure or cancellation. |
| 3. Rendering | Reuse `src/Arranger.cpp`, `src/Arranger.h` and `src/DeviceRender.h` through the current replacement entry point. Change these only if transport handoff or exact traces require it. | Depends on stopped-state commit safety. Verify no file or conversion work on the callback and no partial publication if MIDI transport races a commit. Exact Main A trace first. |
| 4. Bridge | `src/Composition.h/.cpp`, `src/Main.cpp`, `src/WebTransport.h` if required, and `frontend/src/compositionBridge.ts`. Add versioned capability/inspect and commit/undo/redo commands. Carry source epoch/target and destination generation. Return structured errors and authoritative style status. | Requires both native owners. Preserve existing v1 requests and event behavior. Validate strict enum/range types and both revisions again at commit. |
| 5. Controls | `frontend/src/CompositionView.tsx` and `composition.css` only as necessary. Reuse current clip actions and dialog conventions. Existing Arrange can render committed style notes through existing publications. | Bridge ahead of UI. The user can draw, assign, reach playing Main A and save the style. No enabled unsupported actions. |
| 6. Automated gates | Extend `tests/ProjectTests.cpp`, `tests/MidiEditTests.cpp` and existing quit/device coverage. Add converter cases within an existing CTest target where practical. | Main A complete in Release and ASan/UBSan before broadening sections. Preserve prior count-in assertions and test current recorded playback traces. |
| 7. Desktop gate and extension | Embedded and native-only builds. Use existing arranger sections as capabilities after tests. Pitched Bass needs a separate contract and test gate. | Test app against built-in audio and with MIDI input Off first, then regression-check external input and recording if available. No Stage 6 change is required. |

## 9. Testing strategy

- **Conversion** — exact swing ticks, offbeat attacks, velocity extremes, note numbers, trim at both edges, silent bars in multi-bar clips, same-tick ordering and notes at the exclusive end. Reject wrong type, stale revision, zero/invalid intervals, unsupported data, overlaps, out-of-range enums and exceeded note/bar/file limits.
- **Transitions** — deterministic callback traces at 44.1 and 48 kHz across small and large blocks. Compare pattern starts, Main loops, Main switching, Intro and Break return, mid-bar Fill prefix skipping, recorded Fill fallback suppression, multi-bar traversal, Ending stop and stop/restart. Verify no duplicate attack at a seam and no sustained voice after stop. For future Bass, test chord changes, tied-note policy and same-frame release before attack.
- **State and persistence** — reassignment, undo/redo and exact original restoration, history invalidation, stale destination confirmation, copy independence after delete/fork/linked edit, style reopen without a project, project reopen without style side effects, and old style fixtures. Test both dirty documents through Cancel, Discard, Save, failed write and cancelled chooser.
- **Callback safety** — deterministic race with incoming Play/Record/section commands during commit, prepare/detach/resource retirement and allocation guard. Replay legacy arranger, MIDI Learn, recording and count-in coverage. Measure real-device callback tails where feasible and distinguish JUCE overhead from Keys processing.
- **Manual acceptance** — start with MIDI input Off. Make a one-bar Drums clip and pencil C2 kick, D2 snare and F♯2 hats with visibly different velocities and at least one off-grid hit. Preview, assign to Main A, switch to Live Arranger and listen for placement, accent and loop seam while Bass remains intact. Stop, undo and hear the previous beat, redo, save the style, restart Keys and reopen the style alone. Repeat with reassign, failed save, and extension-section smoke tests. Do not infer identical timbre between the preview and arranger engines.

## 10. Risks and alternatives

| Risk or option | Consequence |
| --- | --- |
| Style ranges alias a shared timeline | Overlap rejection and exact-length validation keep initial mutations local. Later support may allocate independent ranges, which changes capacity and layout. |
| Source-linked assignment | Would need a resolver and runtime ownership protocol, missing-source behavior, lifecycle integration and a standalone export policy. It couples two independent documents. |
| Persist both materialization and provenance | Could support durable restore, explicit refresh and automatic pairing at the cost of migration and backup-state rules. Revisit when those workflows justify a schema. |
| Switch arranger to Session engine now | Would expand the change into production scheduler, MIDI ownership, recording and routing integration. Fixture coverage cannot establish legacy performance parity. |
| Real-time commit race and dense bursts | Test transport synchronization and measure dense simultaneous events. Reject capacity violations and avoid renderer changes without a demonstrated need. JUCE’s residual lock and scratch growth remain Task 02 verification work. |

## 11. Decisions requiring approval

1. Approve **snapshot-to-style**, separate project/style saves, and session-only restoration. Confirm that reopening a project and its style separately is acceptable.
2. Approve the first milestone scope of one-bar Main A and Drums, exact-length matching, overlap rejection, and stopped-only assignment. Approve the additional dirty-style protection as part of shipping the feature.
3. Approve the extension sequence for other sections. Decide separately whether persistent assignment metadata or fixed-pitch and chord-aware Bass modes justify a format change.

## 12. Stage 6 compatibility considerations

This integration stays at the native document-to-pattern boundary. It adds no processor lifecycle ownership, plugin metadata semantics, callback registrations or multitrack transport dependencies. Keep source clips in the project for future hosted tracks. Treat style playback as the existing built-in renderer path. Future hosting can use prepared per-track plans with explicit processor and device contracts while this snapshot feature retains standalone style playback. Complete Task 02’s device verification before making stronger host real-time guarantees. Stage 6 remains a separate task after integration validation.

**READY TO IMPLEMENT** — approve the snapshot semantics and Main A milestone before changing code.
