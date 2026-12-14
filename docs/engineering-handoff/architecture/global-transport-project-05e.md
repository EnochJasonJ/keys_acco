# Phase 05E · Native transport and project workflow

**Status** HUMAN-ACCEPTED for the workflow reported on the integrated 05F.1 build.

**Owner-verified** Tempo control, seek, loop, stop and ordinary save/quit/reopen.

**Separate checks** Transport continuity across native views, separate Preview, Save As, native Open chooser, dirty New/Open/quit decisions and failed or cancelled save handling. [Acceptance reconciliation](../06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1)

Both native views expose the existing Arrangement playback, Stop, fixed tempo, loop and tick seek. The position reads the active Arrangement clock or the clip-preview clock in the piano roll. Timeline Space still controls Arrangement and piano-roll Space still previews the selected clip. Timeline clicks can cue or seek. The tick field also accepts Return, and changes the playback cue without editing a placement. Cue, tempo and loop controls are workspace state. New/Open reset the cue. Preview and Arrangement remain exclusive under Composition and DeviceRender. Live Arranger keeps its priority. There is no callback or schema change.

The native Project menu exposes New, Open, Save and Save As. Command-N/O/S and Shift-Command-S share those paths while the editing surface has focus. New and Open use Composition's existing save/discard/cancel logic, with a matching epoch and a busy guard. Cancel, a failed save or a cancelled Save As keeps the current project. Open replaces the project only after a valid file is selected and decoded. The established quit guard, atomic writer and React bridge remain in place. Native New/Open use the same hosted state capture as quit and stop Arrangement before capture.

## Qualification

- Release KeysUI 9/9, embedded fallback 8/8, native-only Release build, frontend 4/4 and focused ASan/UBSan 3/3 passed. The shared project fixture exercises stale New, clean New, save failure, bad Open, successful copy/write and exact note-field reopening. Existing guard and callback ownership tests passed.
- Signed desktop exercised Save As, Cancel on dirty New, saving before Open, cancelling the file picker, discarding on dirty New and quit, and opening a disposable file by exact path in the chooser. Playback started from the roll, stayed active across the view change and sought to tick 1920 while looping. The corrected layout build opened the saved copy in a fresh process with seven notes, then opened the eight-note original. File comparison found exactly the intended one-note removal, while tracks, buses, placements and instances matched. The original fixture checksum remained unchanged. The earlier layout candidate overlapped the roll footer count. The signed deliverable moves the workspace switch to the top and keeps clipboard controls clear of the count.
- The six matched replay traces finished with identical project hashes. At 4,096 and 65,536 placements, Arrangement CPU submission p95/p99 was 0.609/0.766 and 0.616/0.744 ms, compared with 0.595/0.706 and 0.598/0.692 ms in 05D.5. Combined placement owner/refresh p95 was 0.830 and 5.255 ms. Roll scroll/move/resize p95 was 0.974/0.558/0.587 ms versus 0.984/0.596/0.600 ms. Dense timeline steady replay RSS was 130.89 MiB versus 130.41 MiB. These measurements use CPU submission and separate polled GPU logs. The phase changed no render callback code. Acoustic, device timing, physical input and display latency, VoiceOver, IME and Windows/Linux remain open.

Raw logs, fixture hashes, provenance and replay launcher are next to the signed application.

## Human acceptance build

```sh
root="$HOME/Applications/Keys DAW - Phase 05E"
copy="$(mktemp -d)/Transport acceptance.keysproject"
cp "$root/fixtures/Integrated Arrangement acceptance.keysproject" "$copy"
open -n -a "$root/Keys DAW - Phase 05E.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" --args --keysui "--keys-project=$copy"
```

1. Enable Loop in the piano roll and start Arrangement. Switch to Arrangement while it plays. Enter 1920 in the seek field, select Seek and verify the moving position and loop wrap. Stop and audition a clip separately.
2. Use Project → Save As to save a different copy. Edit a note, choose New and cancel. Confirm the edit remains. Choose Open, save when prompted, cancel the chooser and verify the project is clean.
3. Change another note, test dirty quit with Cancel, then quit. Reopen the same saved copy and compare the expected notes. Independently test acoustic playback and note release with your output device.
