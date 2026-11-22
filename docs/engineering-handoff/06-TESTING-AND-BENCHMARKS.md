# Tests, builds and measurements

## Configuration and exact commands

**VERIFIED (source):** `CMakeLists.txt` registers exactly the following CTest executables. All four test options default OFF. `KEYS_BUILD_APP` defaults ON. `KEYS_WEB_UI` defaults ON on Apple targets and needs Node/npm and the embedded web path. `KEYS_NPM_CACHE` can override the build-local npm cache. JUCE's standard `FETCHCONTENT_SOURCE_DIR_JUCE` can substitute a local source checkout.

```sh
cmake -S . -B build-check -DCMAKE_BUILD_TYPE=Release -DKEYS_BUILD_APP=OFF \
  -DKEYS_BUILD_SCHEDULER_TESTS=ON -DKEYS_BUILD_PROJECT_TESTS=ON \
  -DKEYS_BUILD_ENGINE_TESTS=ON -DKEYS_BUILD_MIDI_EDIT_TESTS=ON
cmake --build build-check --parallel
ctest --test-dir build-check --output-on-failure
ctest --test-dir build-check -R '^KeysMidiEditTests$' --output-on-failure
```

| Executable and option | Source and exercised behavior |
|---|---|
| `KeysSchedulerTests` / `KEYS_BUILD_SCHEDULER_TESTS` | `tests/LaunchSchedulerTests.cpp`: sample rounding and block cutoff, 44.1/48 kHz × 64/128/256/512 frames, scene/override/return, slots, cancel/supersession, queue pressure, stop, C++ allocation watch |
| `KeysProjectTests` / `KEYS_BUILD_PROJECT_TESTS` | `tests/ProjectTests.cpp`, `tests/ProjectSchedulerFixture.cpp`: projects and validation, legacy schemas, silent ranges vs missing, shared revisions, save/reopen, fixture compile, exact legacy section/audio traces, voice cleanup and recording. Parity compares legacy engine before/after adapter conversion |
| `KeysEngineTests` / `KEYS_BUILD_ENGINE_TESTS` | `tests/EngineTests.cpp`, `tests/EngineBenchmark.cpp`: track transactions and older schema defaults, independent routes at the sample/block matrix, mixer/pan/mute/solo, latency, wire ownership, saturation, source handoff, 300 concurrent plan transfers, no observed C++ heap ops in exercised callbacks |
| `KeysMidiEditTests` / `KEYS_BUILD_MIDI_EDIT_TESTS` | `tests/MidiEditTests.cpp`: gesture groups, stale targets, linked/fork, history, IDs on disk, recorded take, trim/one-shot, loop adoption, stale note-off and chord output, bounded and rapid concurrent handoff, allocation guard |

Scheduler-only configuration with `KEYS_BUILD_APP=OFF` needs no JUCE fetch. Other headless targets link JUCE audio devices, with Threads where configured. For desktop build commands see [Start here](00-START-HERE.md). The CMake test entry points have no CTest target for the WKWebView smoke test.

### Sanitizers

**VERIFIED (execution):** Debug + AddressSanitizer and UndefinedBehaviorSanitizer were rerun with the following flag set for the scheduler and for engine/MIDI editing. No ThreadSanitizer or instrumented desktop-host run is claimed.

```sh
cmake -S . -B build-sanitized -DCMAKE_BUILD_TYPE=Debug -DKEYS_BUILD_APP=OFF \
  -DKEYS_BUILD_SCHEDULER_TESTS=ON -DKEYS_BUILD_ENGINE_TESTS=ON \
  -DKEYS_BUILD_MIDI_EDIT_TESTS=ON \
  '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer'
cmake --build build-sanitized --parallel
ctest --test-dir build-sanitized --output-on-failure
```

## Runs during this documentation task

**VERIFIED (execution), 2026-11-22:** Apple Silicon arm64, macOS 26.6, existing CMake 3.22.1 build trees. Rebuilt Release React and native-only desktop targets successfully; launching those binaries was outside this rerun. Rebuilt Release headless targets and ran all four CTest entries (4/4 passed). Rebuilt and reran the scheduler, engine, and editing sanitizer suites (passed). Reran the two retained `check-phase12` executables as described below. Historical benchmark sources and prior logs were inspected. Benchmarks and desktop interaction harnesses were not rerun during handoff.

## Historical production verification

**HISTORICAL:** Stage 5's embedded macOS harness reported mouse notes, movement, resize, velocity, selection, shortcuts, undo/redo, linking/fork, stale-revision rejection, native API save/reopen, preview clock and nonzero samples, and dense editing. The harness exercised native API save/reopen directly; the evidence does not cover completing OS file chooser sheets. The legacy harness reported embedded boot, native tempo/Play/Stop/Main/Fill, virtual MIDI mapping, shortcut repeat, version rejection, idle suppression, native fallback, range/track operations, recording, read-only roll and style round trip. Past native fixtures also reported immediate Fill/Ending, style validation/round-trip, and the current four-beat count-in and recording stop behavior.

The harnesses are workspace-local artifacts, known historically as `composition-regression`, `graphite-regression`, `check-phase10`, `check-phase11`, `check-phase12`, and `check-count-in`. They are not repository source paths. From a clean handoff checkout, use the tracked CTest and reproduce desktop acceptance manually or port the harness as separately authorized.

### Known failing baseline: `check-phase12`

**VERIFIED (execution of retained binaries):** Both the later retained `check-phase12` executable and the one compiled for the pre-Stage-1 baseline printed `FAIL: record clock and playhead start` and exited 1 during this task. The retained baseline `Arranger.cpp` and `Arranger.h` matched `checkpoint/stage1-pre-scheduler` byte-for-byte. This was a rerun of existing fixture builds, not a fresh rebuild from that checkpoint.

**VERIFIED (source/fixture inspection):** The older test asserts a positive recording epoch and bar 0 after `render(1024)`. Production starts with a one-bar count-in and publishes the recording epoch at the following downbeat. **HISTORICAL:** Earlier runs already reproduced this mismatch on the checkpoint and passed the newer count-in regression. Update the test expectation when porting a maintained regression; do not infer a new recording regression from this old failure alone.

## Benchmarks

**VERIFIED (source)** The executable modes below are implemented. For a multi-config toolchain use the appropriate configuration directory for executables. Run on an idle machine in Release.

```sh
./build-check/KeysProjectTests --measure-small
./build-check/KeysProjectTests --measure-large
for mode in idle active; do
  for engine in legacy 0 2 8 32; do
    ./build-check/KeysEngineTests --bench "$engine" "$mode"
  done
done
./build-check/KeysMidiEditTests --bench
```

**HISTORICAL Stage 2, Apple Silicon Release:** 4 tracks/16,384 notes across revisions/512 placements: process RSS 9.05 → 9.14 MiB on document → snapshot, 0.58 ms validation+freeze. 32 tracks/131,072 notes/4,096 placements: 12.08 → 12.36 MiB, 6.43 ms. Measurements use shared MIDI payloads, not replicated notes per placement.

**HISTORICAL Stage 3, Apple Silicon Release:** paced headless runs at 48 kHz/256 frames, 600 blocks per configuration/mode, synthetic active kick/bass workload. Idle CPU is whole-process %. Callback columns are active µs. RSS is process peak.

| Config | Idle CPU | Active mean | Active p95 | Active p99 | Worst active | Peak RSS MiB |
|---|---:|---:|---:|---:|---:|---:|
| Legacy | 0.244 | 7.40 | 8.83 | 10.50 | 18.00 | 8.66 |
| 0 tracks | 0.249 | 0.97 | 1.83 | 3.83 | 17.12 | 8.66 |
| 2 tracks | 0.309 | 12.86 | 15.33 | 17.38 | 21.12 | 8.67 |
| 8 tracks | 0.295 | 38.07 | 42.00 | 45.50 | 68.62 | 8.67 |
| 32 tracks | 0.315 | 140.85 | 154.92 | 164.17 | 189.00 | 8.69 |

All configurations recorded zero overruns and zero simulated scheduled deadline misses. Incremental mean cost over empty was about 4.4–5.9 µs/track. No hardware I/O round trip was measured.

**HISTORICAL Stage 4, Apple Silicon Release:** 4,096-note clip, 64 three-note edits. Gesture mean/p95 153.484/157.500 µs, revision preparation mean/p95 36.849/41.667 µs. Full project freeze 9,128.833 µs. Retained MIDI payload 6.09 MiB, peak process RSS 8.59 → 15.31 MiB. Matched steady-state rendering p95 1.25 µs with or without player (worst 1.334/1.375 µs). The callback comparison did not isolate a boundary adoption spike.

**HISTORICAL Stage 5:** One delete of 4,096 notes measured 17.00 ms to the next WebView frame, with successful undo. Built assets totaled roughly 78.7 kB gzip including CSS/HTML. Single observation, no distribution or memory profile.

## Verification gaps

**UNKNOWN:** Windows/Linux desktop behavior; sustained physical MIDI and audio-device benchmarks for the new project path; worst-case UI edit/save latency across the file cap; portable overwrite semantics; high-load callback deadline behavior with hosted processors; real graph-reconfiguration transients; production multitrack/Session transport; end-to-end file chooser automation; cross-platform sanitizer/race results. Packaging, signing and plugin compatibility are separate evidence requirements.
