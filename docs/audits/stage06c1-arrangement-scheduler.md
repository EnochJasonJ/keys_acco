# Stage 6C.1 shared Arrangement scheduler

## Implementation

The Stage 6C design records fixed tempo per run, a shared absolute sample clock, stopped-only seek, loop configuration and structural edits, and no note chase. It also records the later integration contracts for silent unavailable routes with preserved plugin state, explicit disclosure of pending loads, and a required basic plugin playhead in 6C.2.

`ProjectTimeline` builds a bounded headless schedule from the canonical project and current immutable MIDI revisions. It reuses `PreparedMidiClip` for trimming and release-before-attack ordering. It sorts placements by stable track ID, start tick and placement ID. Gaps and adjacent placements are supported. Overlap, invalid document references, unsupported timing settings, out-of-range placement ends and preparation capacity violations return diagnostics. Unsupported non-MIDI placements are counted for the caller.

Each render advances one sample clock. A track has an independent cursor and generation. Event frames are relative to the caller's block, and generation zero releases the track's previous source. At a source boundary, cleanup precedes same-frame attacks. A seek inside a placement ignores attacks that preceded the cursor and suppresses their later releases. The scheduler rounds up from absolute 960-PPQ ticks and keeps project loop ticks unwrapped for conversion, retaining fractional sample phase across wraps. A placement plays once even if its instance loops in clip audition. Start uses the stopped seek cursor, or the loop start when the cursor is outside the configured loop. A loop must be at least one maximum render block long. Natural-end cleanup at an exact block end appears at frame zero of the following block. Explicit Stop requires a valid render call to drain cleanup before a restart or seek.

Render uses caller-owned track blocks with no allocation, locking or I/O. Preparation caps 32 tracks and 1,048,576 staged events. Render accepts 1–1,024 frames, emits at most 1,023 ordinary events per track per block, and bounds inspected entries even when it suppresses releases after seek. Overflow replaces the affected track's partial output with a cleanup event at frame zero, reports that track's overflow and quarantines it for the run. Other tracks continue. The scheduler only generates note events and cleanup markers. The downstream renderer must consume those markers, including on overflow. A run-tick ceiling prevents arithmetic overflow.

Changed `CMakeLists.txt`, `src/editing/ProjectTimeline.{h,cpp}`, `src/editing/MidiRevisionPlayer.{h,cpp}`, `tests/MidiEditTests.cpp` and the Stage 6C design. The new scheduler is compiled by the headless MIDI test target. Desktop device routing, Live Arranger, hosted plugin processing, frontend and project schema were outside this milestone.

## Verification

All six Release CTest suites and all six ASan/UBSan CTest suites passed. Embedded and native-only macOS Release builds passed. TypeScript typecheck and Vite build passed. The headless tests compare exact per-track event traces at 44.1 and 48 kHz with 128, 256 and 512 frames. They cover staggered and adjacent placements, identical pitches on independent tracks, release/retrigger ordering, trimmed notes, no chase, multiple loops over 400 periods with an independent absolute-clock reference, natural and explicit stop, exact block-edge cleanup, far and invalid timestamps, overlap and overflow isolation. Existing clip audition, plugin lifecycle and Live Arranger regression suites also passed. The test allocation guard observed zero C++ heap allocations or deallocations during the instrumented render calls.

## Measurements

On the arm64 macOS 26.6 development machine, the pre-feature Release `KeysEngineTests --bench 8 active` measured the existing eight-track engine at 48 kHz/256 frames. Over 600 paced blocks after 20 warmups, mean/p95/p99/max were **35.20/44.29/52.54/78.46 µs**, with zero measured render overruns and zero scheduled misses, 0.904% process CPU and 8.66 MiB peak RSS.

The Release `KeysMidiEditTests --bench-arrangement` measured only scheduler render with allocation guarding. Eight staggered tracks share a one-bar source with 128 short notes per track at 137 BPM. Each cell contains 20,000 unpaced blocks, including starts, gaps and loop seams.

| Rate / frames | p50 µs | p95 µs | p99 µs | Max µs |
| --- | ---: | ---: | ---: | ---: |
| 44.1 kHz / 128 | 0.042 | 0.042 | 0.083 | 5.542 |
| 44.1 kHz / 256 | 0.042 | 0.042 | 0.084 | 0.292 |
| 44.1 kHz / 512 | 0.042 | 0.084 | 0.125 | 4.667 |
| 48 kHz / 128 | 0.041 | 0.042 | 0.083 | 5.750 |
| 48 kHz / 256 | 0.042 | 0.042 | 0.084 | 3.209 |
| 48 kHz / 512 | 0.042 | 0.084 | 0.125 | 0.292 |

Small values approach timer granularity. These are different synthetic workloads, so their timings are not a before/after comparison. Neither measured third-party processing, a physical device callback, or hardware underruns. Desktop and real-device qualification remain future gates. The scheduler has no plugin playhead or audio integration in this checkpoint.
