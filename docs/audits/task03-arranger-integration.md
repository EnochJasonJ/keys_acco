# Task 03 — Piano roll to Live Arranger

| Scope | Result |
| --- | --- |
| Milestone A | Main A Drums implemented. Its Release CTest gate passed before other destinations were enabled. A macOS smoke verified mouse entry, preview controls, assignment, undo/redo, style save, restart, standalone reopen and playback state. |
| Milestone B | Main B/C, Intro, Fill, Break and Ending use the same assignment path. Deterministic audio traces cover their existing transition rules, including a two-bar Break with a silent second bar. |
| Dirty styles | Native Save Style, Save Style As, protected Open Style and coordinated application quit. Project and style saves are independent. |
| Hosting | Stage 6 remains a separate approval and implementation. |

## Architecture and assignment flow

1. Select a looping clip on a Drums track. The v1 composition bridge extension receives the project epoch and the selected clip instance, content and revision. Inspect runs the native converter against a copy of the style and returns destination range, replacement status and style generation.
2. Confirm **Assign to Arranger**. Commit validates the selection and style generation again and reruns conversion against the current style. The converter intersects note intervals with the instance window, rebases their ticks to the destination’s first bar, and keeps pitch and velocity. Note duration is preserved inside the window and clipped at its edges. Notes starting at the exclusive end are excluded.
3. Only Drums notes and Drums recorded flags in the target range change. A silent bar gets the recorded bit to suppress generated hits. Bass, range assignments and other sections retain their data. Each result uses the existing schema-2 style format and the legacy renderer.
4. `Arranger::prepareTimeline` builds and sorts event lists before the commit on the message thread. A transport-bit compare/exchange arbitrates against incoming Play or MIDI Start/Continue. If playback wins, commit is rejected. While the short commit owns the bit, a competing transport start is ignored. The router detaches the arranger, the complete prepared data and style are swapped, and playback is reattached. Old buffers retire on the message thread after releasing the gate. Recording initiation is message-thread owned and existing takes veto assignment.
5. A single bounded prior style snapshot supports reversible assignment undo/redo. It is exchanged with the current style and uses the current style generation. Section changes, new bars, recording commits and style opens invalidate history. Project note history is independent.

## UI and persistence

In MIDI Project, choose a section beside the clip actions, choose **Assign to Arranger**, and confirm the destination and replacement. Success identifies the section and prompts **Save Style**. Undo and redo are beside the clip actions. To hear the result, switch to **Live Arranger** and use its existing section controls.

Save the editable clip as `.keysproject` and the performance pattern as `.keysstyle`. Style playback survives project closure, further edits, revision deletion or a restart. Reassign explicitly after editing. Assignment history is session-only. The style file stores the musical result and has no source reference. Existing schema-1 import and schema-2 playback continue through the existing codecs. Save Style uses an existing path when explicitly invoked. Save Style As opens a chooser. Writes require a `.keysstyle` extension, and an implicit extension cannot cause an overwrite.

Style mutations mark the native style dirty and the arranger title shows an asterisk. Opening another style first offers Save Style, Discard and Cancel. Normal quit resolves the style first and then the MIDI Project. A failed or cancelled save leaves the affected document open. Choosing Discard merely approves the pending exit/open. If the operation is later cancelled, the existing style is still present. Successful saves clear only the document they wrote.

## Supported timing and limitations

All seven section destinations require non-overlapping valid ranges and a looping clip whose effective window matches the destination length in 4/4 at 960 PPQ. The feature does not resize sections. It rejects empty effective clips, controller events, invalid notes, ambiguous ranges, crossing destination notes, and style-note capacity overflow. Bass assignment is unavailable. Imported drum durations remain in style data, while the built-in one-shot drum renderer controls sound envelopes. Drum pitches are never transposed. Main loops, Intro and Break return, Fill preserves its immediate within-bar phase and skips the prefix, and Ending stops with the existing engine rules.

No conversion, sorting, file I/O or allocation was added to audio processing. Task 02’s single device entry point remains. JUCE’s existing device-level lock and temporary-buffer sizing remain. Device callback allocation tracing, device reconnect during recording, external MIDI hardware and production deadline measurements remain separate verification.

## Files added and modified

- `src/project/ArrangerClipAssignment.h` — focused clip-window converter.
- `src/Arranger.h`, `src/Arranger.cpp` — prepared timeline swap and transport arbitration.
- `src/Main.cpp` — style transaction/history, style file actions, dirty confirmation and quit coordination.
- `src/Composition.h`, `src/Composition.cpp`, `src/ProjectQuit.h` — source-revision validation, additive bridge actions and deferred project quit decision.
- `frontend/src/CompositionView.tsx`, `frontend/src/compositionBridge.ts`, `frontend/src/composition.css` — assignment controls and feedback.
- `frontend/src/Arrange.tsx`, `frontend/src/bridge.ts` — Save Style As.
- `tests/ProjectTests.cpp` — conversion, transport arbitration and standalone playback/section regression.
- This report. Existing Task 02 work, design documents and original audit were preserved.

## Verification

- Release CTest passed all four suites. New tests cover off-grid ticks, duration trims, velocity, pitch, silent bars, half-open boundaries, invalid intervals, controller rejection, exact ranges, capacity, Bass preservation, reassign idempotence, style codec round-trip, stopped/racing transport orders, Main A loop/stop, and section transitions. The test renderer uses actual `Arranger` sample output.
- Debug ASan/UBSan CTest passed all four suites.
- Embedded macOS Release built, including TypeScript and Vite. Native-only macOS Release built. The prior project, edit, scheduler, engine and count-in regression suites ran unchanged except for the added project tests. No historical assertion was edited.
- An isolated Release app used a different app name, settings namespace and bundle ID so the user’s running MIDI Arranger was left intact. With MIDI input Off, mouse-drew a ten-note Drums pattern, reached preview and Live Arranger Playing states, exercised undo and redo, and saved a temporary schema-2 style containing ten drum notes. On a fresh process with no project open, opened the style and reached Playing and Stopped. Desktop audio was not independently heard or captured. Native sample assertions establish audio output for the tested fixtures.
- The desktop run tested cancelling style Save As during quit, saving style then reaching the separate dirty MIDI Project prompt, cancelling the project prompt, and cancelling a dirty style replacement. Stale protocol requests and forced filesystem write failures were not exercised through the desktop UI. Physical MIDI and desktop playback of every additional section were not verified.

## Performance

Apple M5 MacBook Air, macOS 26.6, 48 kHz, 256 frames. The paced engine driver samples 600 headless blocks with synthetic Drums/Bass. Routed legacy active p95 was 4.46 µs and peak RSS was 8.75 MiB, compared with Task 02’s 9.88 µs and 8.72 MiB. The 32-track active workload measured 65.50 µs p95 and 8.75 MiB peak. No render overrun occurred in these runs. The idle routed run recorded two scheduled misses, which include wake-up jitter. The 4,096-note MIDI editing benchmark measured engine-plus-player p95 at 1.625 µs and peak RSS at 15.41 MiB. Builds and host scheduling can affect the comparison. These runs do not measure hardware callback latency or assignment commit time at the style capacity.

## Stage 6 compatibility

The integration stays at the document-to-pattern boundary. The arranger still uses its existing built-in instruments, and composition still retains its source clips for future hosted tracks. No plugin lifecycle, graph, editor or persistence feature was added. Before relying on stronger real-time guarantees for hosting, finish Task 02’s device-level checks and independently listen to the standalone style on the target audio device.
