# Phase 05D.5 · Integrated Arrangement qualification

**Status** HUMAN-ACCEPTED for the workflow reported on the integrated 05F.1 build.

**Owner-verified** Integrated edit, instrument replacement, undo/redo, save, complete quit and reopen. Notes, placements and instruments verified.

**Separate checks** Explicit native-to-React edit/save round trip, repeated reopen, empty-first-clip selection, and missing or failed restored instruments. [Acceptance reconciliation](../06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1)

Composition now reports preparation and exclusive attachment timing when requested by KeysUI diagnostics. Both measurements run on control. The separate-process `KeysHostedProjectTests` regression exercises linked and independent placement duplication, shared history and playback before saving, then playback after failed AU and missing VST3 restoration. It compares complete project serialization across reopen cycles, including stable IDs and all MIDI note fields.

Signed desktop opened the six-track fixture with built-ins, Apple DLS AU, two VST3 tracks and an unresolved AU. It played Arrangement, edited linked content through the native piano roll, saved, edited independent content in React and saved again. After complete process quit, the same file reopened on a populated placement despite the first clip record being empty. Arrangement callback readback resumed at 44.1 kHz/512 frames. The saved file retained all existing note fields, tracks, placements and source windows, with one new note in each intended content ID. The automated fixture separately verifies failures during restoration. Acoustic listening, real-time device underruns and physical timing remain open.

## Verification and performance

- KeysUI Release CTest 9/9, embedded fallback 8/8, native-only Release build, frontend 4/4 and focused ASan/UBSan 3/3 passed. The sanitizer targets were `KeysProjectPlaybackTests`, `KeysHostedProjectTests` and `KeysUIViewportTests`. Six matched signed replays and two repeated dense tail probes completed with fixture file hashes unchanged.
- Warm `KeysHostedProjectTests --bench-arrangement-preparation` used 32 repetitions with 16 tracks, 4,096 notes and eight hosted fixture routes. Preparation p95 was 0.115 ms, attachment maximum 0.0001 ms, and the first simulated block p95 0.032 ms. Mixed signed desktop control logged 0.076–0.181 ms preparation and 0.0008–0.0012 ms attachment. The first observed device cursor has the UI polling cadence. None of these endpoints measures device output latency.
- At 4,096 and 65,536 placements, timeline input to CPU submission p95/p99 was 0.595/0.706 ms and 0.598/0.692 ms over 360 samples. The 65,536-placement run repeated a roughly 8.3 ms first horizontal swapchain acquisition, also present in 05D.4. Its per-action p99 includes that startup sample. Combined owner/refresh p95 was 0.943 and 5.205 ms. First submitted timeline frame was 163 and 161 ms from process startup. The steady replay RSS was 108.34 and 130.41 MiB. Replay CPU is active workload CPU. The distinct idle and incremental-memory experiment remains the 05D.1 record.
- Matched 8,192-note roll scroll/move/resize p95 was 0.984/0.596/0.600 ms, compared with 0.957/0.500/0.495 ms in 05D.4. These figures end at CPU submission. Polled GPU completion is preserved separately in logs. Display presentation and physical input latency remain open.
- `KeysProjectPlaybackTests --arrangement-built-in-bench` rendered 60 simulated seconds per buffer/rate combination at 44.1/48 kHz and 64–1,024 frames. Guarded fixtures recorded zero C++ heap operations and zero simulated deadline misses. Eight built-in routes reached 3.000–50.250 µs p99. The hosted `--bench` fixture at 48 kHz/512 frames reached 19.62 µs p99 versus 19.92 µs in 05D.4. These results exclude production vendor callback internals.

Raw build logs, replay traces, commands and hashes are in the persistent artifact's `evidence` directory.

## Human acceptance build

```sh
root="$HOME/Applications/Keys DAW - Phase 05D.5"
copy="$(mktemp -d)/Arrangement acceptance.keysproject"
cp "$root/fixtures/Integrated Arrangement acceptance.keysproject" "$copy"
open -n -a "$root/Keys DAW - Phase 05D.5.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" \
  --args --keysui --keysui-arrangement "--keys-project=$copy"
```

1. Play, loop, seek and stop. Check audible instrument output and note release independently. Confirm that the missing AU is identified as silent.
2. Select the second Bass linked placement and press Enter. Edit a note, undo and redo. Confirm that both linked placements show the same content and the independent placement retains its own notes.
3. Save, hand off to React, choose the independent placement, edit it and save. Quit completely and repeat the launch command with the same copy. Confirm both edits and the populated selection on reopen.
4. Exercise the legacy overlap fixture separately and confirm that its placements remain visible when playback is refused.
