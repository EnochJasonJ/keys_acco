# Phase 05D.1 · Native Arrangement viewport

**Status** HUMAN-ACCEPTED for the workflow reported on the integrated 05F.1 build.

**Owner-verified** Timeline scrolling, zooming and visible placement targeting.

**Separate checks** Dedicated empty project/lane and legacy-overlap fixtures, keyboard traversal and focus, selection-only clean-state check, and unsupported-media presentation. [Acceptance reconciliation](../06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1)

**Baseline** Local accepted Phase 05C.3 checkpoint `6e1b843`.

**Scope** [Specification](../../../specs/002-native-arrangement-workspace/spec.md) · [Implementation plan](../../../specs/002-native-arrangement-workspace/plan.md#05d1--read-only-viewport)

## Implementation

- `Composition::arrangementSnapshot` publishes ordered track lanes with stable track, placement, instance and content IDs. Records retain placement start and instance offset/length and share compact content metadata. It reads MIDI source emptiness without traversing notes. The arrangement version changes with document replacement, track/clip authoring and edit/history changes that can affect the projection. Selection, preview position, load status and view navigation leave it unchanged.
- `ArrangementView` sorts placements within each track by start and ID. Its balanced interval index prunes on subtree max end and minimum start, and lane lookup skips rows outside the viewport. Overlapping placements occupy separate strips within the original track lane, including coincident and nested intervals. The widened exclusive end preserves imported long spans. Unsupported media or timebase is counted and labelled without inventing a musical position.
- `Workspace.mm` uses the existing SDL GPU window, text atlas and persistent geometry buffers. The ruler, lanes, clipped placements and labels reuse the base batch, with separate selection and cursor passes. Arrow keys, wheel/trackpad and zoom controls change the local viewport. Click and **N**/**Shift-N** select exact placements. Selection stays local, including when opening and returning to the piano roll. Arrangement-first launch defers piano-roll indexing until needed.
- There are no placement edits, scheduling changes or new audio callback work. Track and preview controls still use the accepted 05C.3 routes. The project format continues to accept overlaps. The detached Arrangement scheduler's current overlap restriction applies to playback qualification.

## Qualification

The Release hosted suite includes authored fixture coverage for stable IDs, source offset and length, linked content, overlapping and empty clips, an unavailable audio sample placement, a widened end tick, keyboard navigation and a culling oracle. It compares the full v1 Composition projection before and after interaction and verifies selection reset on another document epoch.

The signed local mixed-project UI check showed Bass, Drums, Apple DLS AU and VST3 lanes, empty and linked clips, and separate strips for overlaps. It selected an overlapping empty clip by pointer, advanced to another clip by keyboard, zoomed, scrolled and cleared selection. Returning to the piano roll preserved the clip and undo availability. AU and VST3 editors opened. Existing preview started and stopped across the view switch. A separate signed launch verified the empty project; accessibility inspection showed the ruler, visible lane and clip labels, and selected clip summary. The disposable file hash stayed identical. Acoustic, physical input, display presentation, VoiceOver and independent callback/device evidence remain open.

### Build and replay matrix

Release KeysUI CTest passed 9/9. Embedded fallback Release passed 8/8. Native-only Release built successfully. Frontend passed 4/4. Focused ASan/UBSan passed 2/2, and the sanitized app completed the 4,096-placement replay with leak detection disabled. Signed Release completed all 360-step timeline runs with zero deferred submissions, a clean document and unchanged file hashes. The 450-step piano-roll viewport and 182-step edit replays both completed and stopped preview.

### Performance

Measured on the MacBook Air M5 (Mac17,3), macOS 26.6, Apple Clang 21.0.0, with the same 1280×800 logical viewport and 2× backing. Each input column is p50 / p95 / p99 / maximum in milliseconds from scripted input to CPU submission. Rows use 89 steady samples per gesture. The initial sample of each gesture is retained in raw logs.

| Lanes / placements | Peak visible | Horizontal scroll | Vertical scroll | Zoom | Selection |
|---|---:|---:|---:|---:|---:|
| 16 / 512 | 480 | 0.329 / 0.421 / 0.463 / 0.537 | 0.342 / 0.427 / 0.438 / 0.444 | 0.319 / 0.399 / 0.433 / 0.462 | 0.340 / 0.685 / 0.839 / 0.869 |
| 32 / 4,096 | 1,440 | 0.449 / 0.587 / 0.642 / 0.819 | 0.488 / 0.580 / 0.630 / 0.708 | 0.434 / 0.537 / 0.555 / 0.581 | 0.323 / 0.657 / 0.738 / 0.880 |
| 128 / 65,536 | 1,440 | 0.446 / 0.530 / 0.583 / 0.606 | 0.481 / 0.579 / 0.598 / 0.606 | 0.425 / 0.548 / 0.580 / 0.590 | 0.325 / 0.612 / 0.732 / 0.805 |

| Placements | Fresh app project open (ms) | Projection + index/cull p95 (ms) | Workspace construction to first CPU submission (ms) | Geometry GPU buffer capacity (KiB) |
|---|---:|---:|---:|---:|
| 512 | 2.227 | 0.014 | 166.147 | 216 |
| 4,096 | 7.680 | 0.066 | 155.014 | 408 |
| 65,536 | 106.540 | 0.827 | 154.712 | 408 |

The project-open endpoint includes codec validation and owner replacement. The projection endpoint uses 32 fresh views per already-open fixture, after four warmups. It excludes file decode, renderer/window setup and the first upload. The GPU capacity column excludes the atlas, drawable and matching upload buffers. GPU fence observation was about 20.1 ms p95 at the timer's polling cadence. Display presentation and physical input latency remain unmeasured. At 4,096 and 65,536 placements, median idle RSS of the Arrangement process was 0.67 and 4.28 MiB above the same project opened in the roll. Median short-window idle process CPU was 1.1% and 1.0% in both views. The serial active replay sampled peaks of 106.91 and 130.38 MiB with the track rail hidden. These short runs leave prolonged switching and memory plateau qualification open.

The accepted 05C.3 and candidate piano-roll replays used the same 8,192-note project at 44.1 kHz / 512 frames. Scroll was 1.007 → 0.941 ms p95. Interleaved repeats showed move draft 0.494–0.515 → 0.568–0.575 ms and resize 0.499–0.502 → 0.573–0.583 ms. Candidate draft timing remains within the 1 ms p95 budget. The roughly 0.06–0.08 ms increase reproduced in the paired runs; acquire and encoding were similar and the exact cause remains unconfirmed.

Run timeline replay with `--keysui-replay-arrangement` in place of `--keysui-arrangement` in the launch command. Use the included `Timeline-512`, `Timeline-4096` and `Timeline-65536` fixtures. Run the headless endpoint with `KeysHostedProjectTests --bench-arrangement <fixture>`. The evidence directory contains raw replay and test logs, projection samples, fixture generator, RSS/CPU sampling and the disposable desktop file comparison.

## Human acceptance build

The local ad hoc signed app, disposable projects, build provenance and raw evidence are under `~/Applications/Keys DAW - Phase 05D.1`.

```sh
root="$HOME/Applications/Keys DAW - Phase 05D.1"
open -n -a "$root/Keys DAW - Phase 05D.1.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" \
  --args --keysui --keysui-arrangement "--keys-project=$root/fixtures/Arrangement acceptance.keysproject"
```

1. Verify the ruler, document track order and the empty, populated and linked clip blocks. The first three tracks contain deliberate overlaps, drawn on separate strips. Linked clips use a teal lower edge.
2. Scroll horizontally and vertically with the trackpad or arrow keys. With a conventional wheel, hold **Shift** for horizontal travel and **Option** for pointer-anchored zoom. Try **Zoom In**, **Zoom Out**, **+** and **–**. Scroll to the final empty lane.
3. Select an empty or overlapping placement, then use **N** and **Shift-N** to move through clips and **Escape** to clear selection. Click the ruler to move the timeline cursor. The project should stay clean.
4. Choose **Piano Roll** and verify the original clip, instrument controls and Preview. Quit and reopen the same fixture. Try `Empty Arrangement.keysproject` and `Timeline-65536.keysproject` separately.
