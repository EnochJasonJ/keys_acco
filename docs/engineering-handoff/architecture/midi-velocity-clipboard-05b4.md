# Phase 05B.4 · Native MIDI velocity and clipboard

Approved scope follows the Phase 05B.3 proposal. The opt-in KeysUI velocity lane shares the clip time axis. A velocity-bar click selects by stable ID and a drag applies one absolute value to the selected group via the existing typed `AdjustNotes` command. Values are 1–127. Movement below the existing gesture threshold selects without editing. Shift/Command extends or toggles selection, and the same cancellation paths apply to the draft. Overlapping onsets use a deterministic hit order by later onset and then later source order.

Copy, Cut and Paste use Composition's existing in-memory MIDI clipboard and v1 semantics. The roll's last click establishes the snapped paste cursor, with one-tick precision when Snap is off. The cursor defaults to tick 0 on a clip or project switch. Cut publishes clipboard contents only after the delete transaction succeeds. Native paste selects its newly allocated stable IDs. The same atomic clip bounds, validated target and preview ownership apply to both clients. AppKit keeps editing shortcuts while a text field has focus.

## Implementation

- [PianoRollView](../../../src/keysui/PianoRollView.cpp) builds a time-ordered velocity projection from the immutable clip revision. The lane queries by visible tick range, including notes outside the visible pitch range. Pointer-down captures stable IDs and the edit target. A drag updates a transient absolute value. Release uses one typed edit and the existing history entry, while Escape, focus loss and a revision or transform change cancel the draft.
- [Workspace](../../../src/keysui/Workspace.mm) renders velocity bars, selection and the draft in the existing SDL GPU layers. Command+C/X/V and the clipboard buttons dispatch through the native roll. The lower lane shares horizontal scroll and zoom with the note grid.
- [Composition](../../../src/Composition.cpp) owns the shared [typed clipboard commands](../../../src/application/EditMidiNotes.h). React v1 forwards the same actions and retains its wire replies and post-paste selection behavior. Copy only updates the in-memory clipboard. Paste preserves relative ticks, durations, pitches, channels and velocities, allocates fresh IDs and rejects an out-of-bounds group atomically. The existing preview revision publication handles edits on the control side. The audio callback, document schema and plugin ownership require no changes.

## Verification

On the MacBook Air M5, the opt-in Release configuration passed 9/9 CTest tests and the React-enabled configuration with KeysUI disabled passed 8/8. The legacy native-only Release app built. The frontend suite passed 4/4. Focused Debug ASan/UBSan passed `KeysHostedProjectTests` and `KeysUIViewportTests` with leak detection disabled, plus one dense 182-step desktop edit replay. Release completed the 450-step viewport and 182-step move/resize replays on the dense fixture. Both stopped preview and shut down without a deferred submission. The edit replay discarded its changes.

The hosted fixtures `workspaceNoteLifecycle` and `velocityGestures` cover stable IDs, group velocity including clamp, stale and invalid targets, cancelled drafts, snap and cursor reset, clipboard command and v1 parity, boundary rejection, cut/paste history and save/reopen under the shared owner. The hosted preview fixture checks publication during edits. Arranger scheduler, engine and project playback regression suites passed in Release. [Build and replay commands](../AGENT-CONTINUATION.md#build-launch-and-measure)

The ad hoc-signed Release bundle passed strict signature verification. On a disposable seven-note project, desktop input verified a single velocity change, Shift-group selection and one absolute group edit, Command+C/V at a 240-tick snapped cursor, and Command+X followed by undo and redo. The project history records the native paste at ticks 2160 and 2640 and confirms cut/undo/redo restored and removed both notes together. A separate velocity edit committed while the playhead advanced and Stop cleared activity. React used the native clipboard and pasted two notes at ticks 0 and 480. Save followed by a fresh signed KeysUI replay reopened nine notes. The persisted revision retained IDs 1–7, assigned IDs 10–11 for the React paste, and retained velocity 105 on ID 1. The desktop pass used the visible UI and preview state. Acoustic listening, hardware event latency, presentation timing, VoiceOver, live IME, display transfer and vendor-editor checks remain open.

## Performance

The Release hosted fixture ran 32 samples per operation and per size/selection combination, varying 1, 128 and 2,048 affected notes. The preview was running on the fixture route. Each row below gives the range of paired owner-return plus native model bind p95 across the three selection counts, followed by the stage p95 for the 2,048-note case. Stage percentiles are independent. Native bind covers projection/index construction. The results exclude GPU submission and display presentation.

| Clip notes | Edit | Owner + bind p95 across counts (ms) | Transaction p95 at 2,048 (ms) | Preview prepare p95 at 2,048 (ms) | Native bind p95 at 2,048 (ms) |
|---:|---|---:|---:|---:|---:|
| 4,096 | Velocity | 0.163–0.305 | 0.011 | 0.086 | 0.210 |
| 4,096 | Cut | 0.178–0.226 | 0.082 | 0.050 | 0.072 |
| 4,096 | Paste | 0.188–0.739 | 0.025 | 0.324 | 0.369 |
| 8,192 dense | Velocity | 0.397–0.530 | 0.017 | 0.195 | 0.318 |
| 8,192 dense | Cut | 0.527–0.591 | 0.160 | 0.265 | 0.170 |
| 8,192 dense | Paste | 0.509–0.712 | 0.017 | 0.454 | 0.241 |
| 65,536 | Velocity | 2.724–3.216 | 0.105 | 1.644 | 1.481 |
| 65,536 | Cut | 2.850–4.573 | 1.235 | 2.038 | 1.399 |
| 65,536 | Paste | 3.066–3.124 | 0.117 | 1.954 | 1.118 |
| 262,144 | Velocity | 11.368–13.141 | 0.456 | 7.275 | 5.501 |
| 262,144 | Cut | 12.376–16.981 | 4.651 | 7.470 | 4.995 |
| 262,144 | Paste | 11.730–12.271 | 0.483 | 7.422 | 3.981 |

The headless velocity draft update stayed at or below 0.32 µs p95 after pointer-down, excluding rendering and initial ID capture. Four interactive velocity draft submissions ranged from 0.27 to 9.11 ms on the small desktop fixture. The sample cannot establish a velocity drag tail on dense projects. The existing dense Release scroll, move and resize replays recorded 1.084, 0.734 and 0.676 ms p95 respectively from scripted receipt to CPU submit, with 89 steady samples each. The previous dense move and resize runs recorded 0.613 and 0.600 ms p95. Preview preparation and revision indexing dominate at 262,144 notes. Group cut also grows with selection size.

Rerun against each fixture from the [continued benchmark matrix](../AGENT-CONTINUATION.md#build-launch-and-measure) using the enabled Release build. Use the signed Release bundle for the desktop checklist and a disposable copy for save testing.

```sh
"$b/release-ON/KeysHostedProjectTests" --bench-note-lifecycle "$disposable" > lifecycle.csv
"$app" --keysui --keysui-replay "--keys-project=$disposable" > viewport.log 2>&1
"$app" --keysui --keysui-replay-edits "--keys-project=$disposable" > edits.log 2>&1
san_app="$b/asan/MidiArranger_artefacts/Debug/MIDI Arranger.app/Contents/MacOS/MIDI Arranger"
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 \
  "$san_app" --keysui --keysui-replay-edits "--keys-project=$disposable" > edits-asan.log 2>&1
```

Local raw evidence is retained at `/private/tmp/keys-phase05b4.FEWzG1oS/phase-05b4-evidence.zip`. [Exact continuation instructions](../AGENT-CONTINUATION.md#exact-next-action)
