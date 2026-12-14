# Tests, builds and measurements

## macOS-first KeysUI qualification policy

Use macOS for the first production runtime evidence. WIN-01 is **CROSS-BUILD-PASSED / RUNTIME-DEFERRED** on the standalone showcase. Retain the Windows x64 cross-compilation, PE/import and shader checks for applicable shared UI, SDL GPU, shader, adapter and build changes. Physical Windows qualification, real MSVC runtime and WIN-02 await suitable hardware. Keep macOS device, callback, acoustic, display presentation, input latency, accessibility and IME evidence separate from the compile gate. [Production integration qualification matrix](architecture/keysui-production-integration.md#qualification-matrix)

## Owner acceptance on integrated 05F.1

On 2026-12-11 the owner reported all 15 manual checks passed on the qualified integrated Phase 05F.1 build at `8221961`. The seven milestones below are **HUMAN-ACCEPTED for the reported workflow** using cumulative build evidence. Earlier individual builds were not retested in this owner run. The final column lists criteria not reported in the run. Existing automated and signed engineer-run results still apply as recorded in the individual milestone documents.

| Milestone | Verified checkpoint | Human-accepted criteria | Additional criteria not covered by the owner report |
|---|---|---|---|
| 05D.1 | `a51aacc` | Timeline scrolling, zooming and visible placement targeting. | Dedicated empty project/lane and legacy-overlap fixtures, keyboard traversal and focus, selection-only clean-state check, and unsupported-media presentation. |
| 05D.2 | `4e69c52` | Create, move, resize and duplicate placements. Linked and independent copies, undo/redo and reopening. | Both trim edges individually, cross-lane moves, snapping and tie behavior, keyboard actions, deletion/recovery, rejected overlaps and stale or cancelled gestures. |
| 05D.3 | `69e2a24` | Open a timeline clip in the piano roll and edit linked and independent copies. | Exact React placement handoff, changing selection during preview or a draft, deletion/reordering recovery, and explicit velocity and source-window cases. |
| 05D.4 | `672c1b4` | Three-track playback, bar seek, looping and stop without stuck notes during the reported run. | Preview/Arrangement/Live Arranger priority transitions, device changes, no-chase and loop boundary cases, missing routes and legacy-overlap playback refusal. |
| 05D.5 | `7b2e0a6` | Integrated edit, instrument replacement, undo/redo, save, complete quit and reopen. Notes, placements and instruments verified. | Explicit native-to-React edit/save round trip, repeated reopen, empty-first-clip selection, and missing or failed restored instruments. |
| 05E | `97c7b0d` | Tempo control, seek, loop, stop and ordinary save/quit/reopen. | Transport continuity across native views, separate Preview, Save As, native Open chooser, dirty New/Open/quit decisions and failed or cancelled save handling. |
| 05F.1 | `8221961` | AU/VST3 instrument search, replacement preserving MIDI, undo/redo and restored instrument selection. | No-match and keyboard details, explicit rescan progress/failure, independent same-instrument instances, floating editor and retry/cancel workflows. |

The owner's note-release observation applies to the tested project and device configuration. Raw callback and underrun evidence, measured physical input/display timing, accessibility and IME, multi-display behavior, cross-platform and vendor-wide qualification remain separate. Phase 05F.2 is outside this owner acceptance.

## ADR 0006 bounded dependency review

The fixed-poll mixed audio/editor failure did not reproduce in the instrumented 120-second repeat. Simultaneous processing/reset faults were independently contained while an incumbent route continued. The legacy watchdog age ambiguity is established, while the cause of the historical stall and physical device qualification remain open. [Test evidence and limits](architecture/insert-worker-dependency-investigation-05f2.md)

## ADR 0006 worker scheduling and recovery · attachment blocked

Wire v2 recovered from single missing input and consecutive missed blocks without reusing stale output. Release and focused ASan/UBSan passed. The nominal 16-track/64-frame gate still failed. Reports distinguish bounded host timing, worker pickup and processing, rejected sequences, raw misses and recovery. [Scheduling evidence](architecture/insert-worker-scheduling-05f2.md)

## ADR 0006 disconnected worker · attachment blocked

Release and focused ASan/UBSan covered real AU/VST3 processing, state round-trip, worker-owned floating editor open/close and deterministic containment. The short nominal matrix included missed blocks and drops. The sustained 16-track/64-frame fixture also missed and dropped blocks. The standalone worker has no production device, so physical callback timing, underruns and acoustic verification remain open. [Evidence](architecture/disconnected-insert-worker-05f2.md) · [Conditional attachment proposal](architecture/track-insert-worker-attachment-05f2.md)

## Phase 05F.2 track inserts · qualification blocked

Release 9/9, fallback 8/8, native-only, frontend 4/4 and focused ASan/UBSan 5/5 passed. Signed desktop prepared Apple AULowpass. An installed VST3 hung in vendor controller initialization on the JUCE message thread. No 05F.2 checkpoint promotion. [Results and diagnostic build](architecture/prepared-track-inserts-05f2.md)

## Phase 05F.1 native plugin catalogue

Release 9/9, fallback 8/8, native-only, frontend 4/4 and focused ASan/UBSan 3/3 passed. Signed desktop verified search, scan failure detail, AU assignment and VST3 replacement/editor. [Evidence](architecture/native-plugin-catalogue-05f.md)

## Phase 05E global transport and project workflow

Release 9/9, fallback 8/8, native-only, frontend 4/4 and focused sanitizer 3/3 passed. Signed desktop exercised project dialogs, cross-view transport and fresh-process reopen. [Evidence and signed build](architecture/global-transport-project-05e.md)

## Phase 05D.5 integrated Arrangement qualification

Release 9/9, fallback 8/8, native-only build, frontend 4/4, sanitizer 3/3 and the integrated signed native/React save–quit–reopen workflow passed. Warm preparation was 0.115 ms p95 on the 16-track fixture. [Measurements and acceptance](architecture/arrangement-qualification-05d5.md)

## Phase 05D.4 Arrangement playback

Release 9/9, fallback 8/8, native-only build, frontend 4/4 and focused ASan/UBSan 3/3. Signed desktop verified mixed instrument transport, loop/seek, owner changes and overlap refusal. Fixture matrix observed zero C++ heap operations in render and zero simulated deadline misses. [Evidence and manual build](architecture/arrangement-playback-05d4.md)

## Phase 05D.3 Arrangement and piano-roll integration

Release KeysUI 9/9, embedded fallback 8/8, native-only build, frontend 4/4, ASan/UBSan 2/2 and sanitized placement replay passed. Signed desktop verified linked note and velocity edits, independent content, preview interruption, process reopen and React exact placement selection. [Results](architecture/arrangement-roll-05d3.md)

## Phase 05D.2 placement transactions

Passed KeysUI Release 9/9, embedded Release 8/8, native-only Release, frontend 4/4 and ASan/UBSan 2/2 plus sanitized placement replay. Signed desktop verified both trims, cross-lane movement, linked and independent copies, history and process reopen in both frontends. At 4,096 placements, synchronous owner plus refresh p95 was 0.838 ms, measured separately from CPU submission. [Results and manual gate](architecture/arrangement-placements-05d2.md)

## Phase 05D.1 native Arrangement viewport

KeysUI Release 9/9, embedded fallback 8/8, native-only Release, frontend 4/4 and focused ASan/UBSan 2/2 passed. Signed dense timeline replays and sanitized Arrangement replay completed. The 65,536-placement timeline reached 0.612 ms p95 across the measured input phases with at most 1,440 placements visible. The fresh projection/index p95 was 0.827 ms, measured separately from project open. The matched piano-roll draft runs stayed within 1 ms p95 with a small reproduced increase. The signed mixed-project desktop interaction preserved the file hash and existing preview. [Evidence and human acceptance build](architecture/arrangement-viewport-05d1.md)

## Phase 05C.3 software instrument tracks

KeysUI Release passed 9/9, embedded fallback 8/8, frontend 4/4 and focused ASan/UBSan 2/2. Native-only Release built. Signed desktop exercised Apple DLS AU and the VST3 fixture, replacement, editor launch, React undo/redo and native reopen. Matched signed replay p95 was 0.991/0.526/0.494 ms for scroll/move/resize to CPU submission. [Evidence, endpoints and manual build](architecture/software-instrument-tracks-05c3.md#implementation-and-qualification)

The reopen correction reran the same matrix with a process-separated regression test covering a saved empty first clip, populated clips across built-in/AU/VST3 tracks, shared frontend edits and failed or missing plug-in restoration. The corrected signed release opened the reported file copy on a populated clip. The owner accepted Phase 05C.3 on 2026-12-11, including the corrected save and reopen workflow. [Persistence evidence and fresh app](architecture/software-instrument-tracks-05c3.md#reopen-selection-correction)

## Phase 05C.2 native track editing

Release passed 9/9 with KeysUI and 8/8 with embedded fallback. The native-only build, 4/4 frontend and 2/2 focused ASan/UBSan passed, along with signed viewport/edit and sanitized edit replays. Signed desktop verified rename, ordering, confirmed delete, undo/redo, React history and reopen. Hosted fixtures verified open-editor retirement and fresh load on undo. Dense candidate replay p95 was 0.897/0.459/0.463 ms for scroll/move/resize to CPU submission. [Results and endpoints](architecture/native-track-management-05c.md#05c2-qualification)

## Phase 05C.1 native track and clip workflow

Release passed 9/9 enabled and 8/8 embedded fallback, native-only Release built, frontend passed 4/4 and focused ASan/UBSan passed 2/2 plus the edit replay. Signed desktop acceptance covered creation, keyboard and scroll selection, preview stop on track switch, save/reopen and React interoperability. The signed baseline reproduced with isolated application data. The earlier missing-first-frame cause remains unconfirmed. Matched dense candidate scroll/move/resize p95 was 0.948/0.510/0.515 ms to CPU submission. [Qualification, commands and limits](architecture/native-track-management-05c.md#05c1-qualification)

## Phase 05B.4 native velocity and MIDI clipboard

Release passed 9/9 CTest with KeysUI and 8/8 with the embedded fallback. The native-only Release app built, the frontend suite passed 4/4 and focused ASan/UBSan passed 2/2 plus a dense desktop edit replay. Signed Release desktop input verified velocity and clipboard gestures, cut undo/redo, visual preview, React paste and save/reopen. At 65,536 notes, every measured owner-plus-bind p95 was below 4.6 ms. The 262,144-note fixture reached 17.0 ms for a 2,048-note cut. [Measurements, endpoints and commands](architecture/midi-velocity-clipboard-05b4.md)

## Phase 05B.3 native note lifecycle

Release passed 9/9 enabled and 8/8 disabled embedded, the native-only build succeeded, Node passed 4/4 and six focused ASan/UBSan suites passed. The exact sample/loop test covers release of a currently sounding note deleted during playback. At 65,536 notes, all tested operations stayed below 5 ms p95 for fixture owner plus native bind. Interactive acceptance passed on the signed Release build. Acoustic listening remains open. [Gesture, scaling and verification evidence](architecture/midi-note-lifecycle-05b3.md)

## Phase 05B.2 transaction performance

On the M5 matched matrix, 262,144-note running-owner p95 improved from 28.023 to 7.782 ms for one selected note and 34.763 to 8.555 ms for full selection. The paired desktop replay still measured 20.317–23.356 ms from release through owner return at that size, down from 43.413–63.983 ms. Dense steady drafts remained below 0.62 ms p95. Release, focused ASan/UBSan, desktop replay and frontend regressions passed. [Endpoints, full scaling results and verification](architecture/midi-edit-performance-05b2.md)

## Phase 05A and 05B.1 KeysUI verification

The retained Phase 04F baseline passed the local production replay and desktop scope. Actual native editor launch/hide/reopen ran on Apple DLS AU and MT-PowerDrumKit VST3. The opt-in gesture build passed 9/9 enabled Release CTest, 8/8 disabled embedded Release CTest, 2/2 focused ASan/UBSan and 4/4 frontend tests. Native-only Release built. Desktop verified note move, left/right resize, history and save/reopen. Dense draft p95 stayed below 0.53 ms to CPU submit. The 262,144-note project's shared release path took 32.09–64.52 ms. [Exact evidence and coverage limits](architecture/keysui-phase-05.md)

## Phase 04F production KeysUI

The opt-in Release build passed 9/9 CTest suites. The disabled embedded build passed 8/8 and the disabled native-only build completed. The frontend suite passed 4/4. ASan/UBSan passed both focused native suites, a desktop dense preview replay, and the hosted local VST3 and Apple DLS AU editor lifecycle checks. The disposable desktop project exercised native selection, editing, preview, persistence and React handoff. The production screen measured dense scroll to CPU submit at 0.789 ms p95 and observed the asynchronous GPU fence at 20.11 ms p95 from submit at the polling cadence. Live output was observed through transport and callback readback. Acoustic, raw callback and display timing remain open. [Commands, test scope and complete readout](architecture/keysui-phase-04f-implementation.md)

## Phase 04D and 04E renderer qualification

The consolidated MacBook Air M5 screen retains the earlier three-way replay and timing boundaries. A new isolated SDL/Cocoa probe exercised native view parenting, Retina resize, Unicode clipboard and composition delivery, menu actions, dialog cancel and embedded/floating editor lifecycle using a local VST3 and the Apple DLS AU. Direct pointer capture and live DPI/IME/VoiceOver remain open. Both production Release builds and suites passed with experiment flags off. [Consolidated evidence and commands](architecture/keysui-backend-qualification.md)

## Phase 04C viewport verification

The AppKit + Metal profile passed Release and ASan/UBSan model tests and native-window probes. The 7,200-frame matched run captured all 2,400 AppKit drawable timestamps. Desktop Control verified selection, marquee, playback and typed tempo entry. VoiceOver and live IME testing remain open. Both production Release configurations, 8/8 native CTest suites and 4/4 frontend tests passed. [Phase 04C build, timings and coverage](architecture/appkit-metal-viewport.md)

## Phase 04B viewport verification

The isolated JUCE and SDL GPU profiles built in Release, and the shared viewport CTest passed in Release and ASan/UBSan. The SDL-only sanitized build also passed the native window and GPU probe. The end-to-end replay checks identical input coordinates, visible note counts and projection rebuilds for both binaries. The SDL probe and GPU framebuffer captures ran on a macOS desktop at 2×. Desktop Control access to both experiment windows was denied, leaving hardware input, display transitions and screen-reader checks open. [Commands, results and desktop scope](architecture/sdl-gpu-viewport.md)

An owner-run fresh SDL Release build on the MacBook Air M5 launched and responded smoothly to scroll, zoom and dense note selection. Visual transport ran through live changes to 200 and 50 BPM, and wrapped after four bars as designed. These observations describe perceived responsiveness. The original sanitizer crash remains undiagnosed. [Human observations and loop trace](architecture/sdl-gpu-viewport.md#human-observed-phase-04b-release-acceptance)

The embedded and native-only production Release builds passed with both experiments disabled. Production CTest passed 8/8 and the frontend passed 4/4.

## Phase 04A viewport verification

The isolated JUCE target passed its Release and sanitized viewport tests on macOS arm64. The standalone native replay covered four note fixtures through the same view operations as native input. The production embedded and native-only Release builds, 8/8 native CTest suites, and 4/4 frontend tests passed with the experiment option disabled. [Viewport commands, measurement scope and results](architecture/viewport-baseline.md)

## Phase 03A and 03B verification

2026-12-06–07 on Mac17,3 arm64, 10 CPU cores, 16 GiB RAM, macOS 26.6 (25G72), Apple Clang 21.0.0, CMake 3.31.10, Node 24.22.0, npm 11.19.1 and JUCE 8.0.12. The run reused the Phase 00 out-of-tree build configurations and cached dependencies. Fresh logs, the saved 03A benchmark binary and stage-specific source/test patches are under `/private/tmp/keys-phase03.8ihwxcnp`. The patches were checked sequentially against a snapshot of the dirty entry source. The working tree was neither staged nor committed.

| Verification | Entry | Phase 03A | Phase 03B |
|---|---|---|---|
| Embedded Release with macOS hosting | Built | Built | Built with TypeScript and Vite |
| Native-only Release | Phase 00 baseline | Built | Built |
| Release CTest | 8/8 | 8/8 | 8/8 |
| Debug ASan/UBSan CTest | 8/8 | 8/8 | 8/8 |
| Node tests | 4/4 | 4/4 | 4/4 |

The straight-grid v1 fixture passed against the original and 03A handlers. It checks later-line midpoint parity, stable IDs and unselected notes, invalid and stale response shape, no-op state, one history step, reopen and a fixture-hosted sample-exact revision switch at the loop boundary. The direct typed entry also covers successful dispatch and a stale retry. The fixture instrument applies event offsets when rendering the test signal. 03B checks 14 documented examples, 101,920 wide-grid nearest-line oracle comparisons, legacy straight arithmetic across strengths, 32-bit bounds, atomic rejection, no-op redo retention, linked/forked revisions, unchanged channel events and schema-1 reopen. The v1 opt-in fixture also checks the explicit-parameter path, invalid optional values, undo/redo and the first sample of the edited audition. A standalone C++20 include check used only `-Isrc` to compile the command and arithmetic headers without JUCE.

Reproduce with the [Phase 00 configure flags](#phase-00-environment-and-exact-commands). Run the first and second patches separately in the entry source snapshot for a stage-by-stage comparison.

```sh
phase00=/private/tmp/keys-phase00.9OPVB8
cmake_bin="$phase00/tooling/cmake/data/bin/cmake"
ctest_bin="$phase00/tooling/cmake/data/bin/ctest"
NPM_CONFIG_OFFLINE=true "$cmake_bin" --build "$phase00/web" --parallel 6
"$ctest_bin" --test-dir "$phase00/web" --output-on-failure
"$cmake_bin" --build "$phase00/native" --parallel 3
npm --prefix frontend test
"$cmake_bin" --build "$phase00/sanitized" --parallel 6 --target   KeysSchedulerTests KeysProjectTests KeysEngineTests KeysMidiEditTests   KeysPluginScannerTests KeysPluginLifecycleTests KeysProjectPlaybackTests KeysHostedProjectTests
"$ctest_bin" --test-dir "$phase00/sanitized" --output-on-failure
```

### Matched quantize benchmark

Run `KeysMidiEditTests --bench-quantize` in Release. The fixture contains 4,096 off-grid notes, a 240-tick grid and 16 warmups followed by 64 measured gestures per case. Undo runs outside the timed region to restore the workload. Run each binary five times serially, alternating which stage goes first. Three-note cases select IDs 2, 401 and 4001. The dense case selects all 4,096 IDs. Stage B uses 100% strength, with swing 0% or 100%. Timing covers native validation and commit and a separate prepared preview snapshot. Wire/UI work is outside the timings.

| Measure | Median run p95 | Range of run p95 | Worst sample across runs | Approved gate |
|---|---:|---:|---:|---|
| 03A straight edit | 142.792 µs | 133.416–289.416 µs | 295.459 µs | Matched baseline |
| 03B straight edit | 146.333 µs | 136.041–148.166 µs | 156.375 µs | 1.025× baseline, ≤1.2× |
| 03B swung edit | 137.125 µs | 127.375–171.333 µs | 178.334 µs | 0.937× matched straight, ≤1.3× |
| 03A straight preparation | 38.000 µs | 34.959–74.958 µs | 81.792 µs | Matched baseline |
| 03B straight preparation | 38.959 µs | 37.083–40.667 µs | 52.667 µs | 1.025× baseline, ≤1.2× |
| 03B swung preparation | 29.583 µs | 28.834–33.291 µs | 37.542 µs | 0.779× baseline, ≤1.2× |
| 03B dense swung edit | 226.917 µs | 213.000–232.750 µs | 244.584 µs | ≤4 ms |
| 03B dense swung preparation | 92.958 µs | 85.500–110.292 µs | 143.209 µs | Measured separately |

One untimed control-side sample per run had 8,197 C++ heap operations in commit and 4 in snapshot preparation for each case, using the fixture counter for allocations and frees. Overall peak process RSS across cases was at most 17.19 MiB in 03A and 17.12 MiB in 03B. The timings support the approved gates on this fixture. The edit and preparation times vary with machine load and changed note order.

The detached and legacy arranger tests passed their deterministic event/sample fixtures. At 48 kHz/256 frames, `KeysEngineTests --bench legacy-routed active` recorded render p95 9.88 µs before and 10.58 µs after, with zero render overruns and one vs zero scheduled misses. `KeysEngineTests --bench-legacy-mixer` and `KeysProjectPlaybackTests --arranger-bench` also completed. These are simulated or fixture runs. The MIDI player and engine allocation guards passed. Physical MIDI, vendor plugin and device underrun tests remain open.

### Desktop acceptance

The ad hoc signed embedded Release copy launched on macOS. The native Open chooser loaded a disposable schema-1 project with two notes and a built-in Bass track. After a screen lock interrupted the initial run, desktop acceptance resumed on 2026-12-07.

| Check | Observed result |
|---|---|
| Note selection and straight quantization | Ctrl+A selected both notes. The Quantize button and Q each moved starts from 120/840 to 240/960 ticks on a 1/16 grid. Undo between actions restored the original starts |
| Swing, strength, undo and redo | 100% swing at 50% strength moved starts to 60/820. Undo restored 120/840 and Redo restored 60/820 |
| Preview | Play clip started the built-in Bass preview. The playhead advanced and Stop returned the workspace to its idle state. Automated native fixtures cover sample output. The desktop automation does not supply an acoustic recording |
| Save and reopen | Save cleared the dirty indicator. Reopen through the native chooser restored the two edited notes with selection cleared. The saved file confirmed each revision, schema 1, stable IDs 1/2 and both 160-tick durations |
| Arranger | The Starter style played Intro, handed off to Main A, queued and entered Main B, accepted Fill, then played Ending and returned to Stopped. The UI reported bar/beat progression and the queued sections |

This satisfies the Phase 04A desktop workflow prerequisite in the available environment. Physical audio monitoring, MIDI hardware and installed-vendor qualification remain separate.

## Phase 00 environment and exact commands

2026-12-06, macOS 26.6 (25G72), arm64, Apple Clang 21.0.0 (clang-2100.3.34.2), Command Line Tools macOS 27.0 SDK. CMake/CTest 3.31.10 with Unix Makefiles, Node 24.22.0 and npm 11.19.1. Evidence is for the [dirty working-tree baseline](12-PROJECT-STATE.md#git-baseline).

Commands below use the temporary root `/private/tmp/keys-phase00.9OPVB8` recorded for this run. For a rerun, use a new temporary directory and the same tool versions. CMake was provisioned in that directory because the system PATH lacked it. The pinned JUCE archive SHA-256 matched CMake's declared hash, `dec1a8baee5aaec4502b717a421b850e257ab7e9c2efd03766185ec1957cf102`. Sandbox DNS access initially failed for the tooling and dependencies. The approved downloads populated the temporary tree and cache.

```sh
phase_dir=/private/tmp/keys-phase00.9OPVB8
python3 -m pip install --no-cache-dir --target "$phase_dir/tooling" --disable-pip-version-check --no-input cmake==3.31.10
curl --fail --location --max-time 50 --output "$phase_dir/juce-8.0.12.tar.gz" https://codeload.github.com/juce-framework/JUCE/tar.gz/refs/tags/8.0.12
shasum -a 256 "$phase_dir/juce-8.0.12.tar.gz"
tar -xzf "$phase_dir/juce-8.0.12.tar.gz" -C "$phase_dir"
mkdir -p "$phase_dir/npm-prefetch"
cp frontend/package.json frontend/package-lock.json "$phase_dir/npm-prefetch/"
npm --prefix "$phase_dir/npm-prefetch" ci --cache "$phase_dir/npm-cache" --ignore-scripts --no-audit --no-fund --fetch-retries=0

cmake_bin="$phase_dir/tooling/cmake/data/bin/cmake"
ctest_bin="$phase_dir/tooling/cmake/data/bin/ctest"
juce_src="$phase_dir/JUCE-8.0.12"

"$cmake_bin" -S . -B "$phase_dir/web" -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE="$juce_src" -DKEYS_BUILD_APP=ON \
  -DKEYS_WEB_UI=ON -DKEYS_PLUGIN_HOSTING=ON -DKEYS_NPM_CACHE="$phase_dir/npm-cache" \
  -DKEYS_BUILD_SCHEDULER_TESTS=ON -DKEYS_BUILD_PROJECT_TESTS=ON \
  -DKEYS_BUILD_ENGINE_TESTS=ON -DKEYS_BUILD_MIDI_EDIT_TESTS=ON -DKEYS_BUILD_PLUGIN_TESTS=ON
NPM_CONFIG_OFFLINE=true "$cmake_bin" --build "$phase_dir/web" --parallel 6
"$ctest_bin" --test-dir "$phase_dir/web" --output-on-failure

"$cmake_bin" -S . -B "$phase_dir/native" -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_JUCE="$juce_src" -DKEYS_BUILD_APP=ON \
  -DKEYS_WEB_UI=OFF -DKEYS_PLUGIN_HOSTING=OFF
"$cmake_bin" --build "$phase_dir/native" --parallel 3

npm --prefix frontend test
cp -R frontend/src "$phase_dir/npm-prefetch/"
cp frontend/index.html frontend/tsconfig.json frontend/vite.config.mjs "$phase_dir/npm-prefetch/"
KEYS_JUCE_FRONTEND="$juce_src/modules/juce_gui_extra/native/javascript/index.js" \
  npm --prefix "$phase_dir/npm-prefetch" run build
```

Debug sanitizer configuration used test targets only, with hosting and its fixtures enabled.

```sh
"$cmake_bin" -S . -B "$phase_dir/sanitized" -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_JUCE="$juce_src" -DKEYS_BUILD_APP=ON \
  -DKEYS_WEB_UI=ON -DKEYS_PLUGIN_HOSTING=ON \
  -DKEYS_BUILD_SCHEDULER_TESTS=ON -DKEYS_BUILD_PROJECT_TESTS=ON \
  -DKEYS_BUILD_ENGINE_TESTS=ON -DKEYS_BUILD_MIDI_EDIT_TESTS=ON -DKEYS_BUILD_PLUGIN_TESTS=ON \
  '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer'
"$cmake_bin" --build "$phase_dir/sanitized" --parallel 7 --target \
  KeysSchedulerTests KeysProjectTests KeysEngineTests KeysMidiEditTests \
  KeysPluginScannerTests KeysPluginLifecycleTests KeysProjectPlaybackTests KeysHostedProjectTests
"$ctest_bin" --test-dir "$phase_dir/sanitized" --output-on-failure
```

The framework-free scheduler also passed standalone using `clang++ -std=c++20 -O2 -Isrc src/session/LaunchScheduler.cpp tests/LaunchSchedulerTests.cpp -o "$phase_dir/KeysSchedulerTests"`, then running that binary. Its standalone ASan/UBSan run used `-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer` in place of `-O2`.

### Results

| Verification | Result |
|---|---|
| Embedded macOS Release, WebView and macOS hosting enabled | App and helper built. Embedded Vite/TypeScript build passed |
| Minimal native-only macOS Release | App built with Web UI and plugin hosting disabled |
| Release CTest | 8/8 passed in 5.72 s |
| Debug ASan/UBSan CTest | 8/8 passed in 19.26 s |
| Node test, local selection suite | 4/4 passed |
| Standalone TypeScript / Vite | Passed. Vite output 0.52 kB HTML, 14.60 kB CSS, 266.46 kB JS before gzip |
| Raw bundle signature | Both strict checks exited 1 with `code has no resources but signature indicates they must be present`. The embedded main executable had only a linker ad hoc signature |
| Ad hoc verification on temporary copies | Both bundles and the embedded helper passed strict checks after explicit local signing. Original build outputs were preserved |

The only build warning classes observed were from the pinned JUCE frontend's `eval` and bundled VST3 SDK's deprecated `std::wstring_convert`. The packaging check below verifies local bundle structure. Distribution signing, notarization and installation were not exercised.

```sh
mkdir -p "$phase_dir/sign/web" "$phase_dir/sign/native"
for config in web native; do
  original="$phase_dir/$config/MidiArranger_artefacts/Release/MIDI Arranger.app"
  bundle="$phase_dir/sign/$config/MIDI Arranger.app"
  codesign --verify --strict --verbose=2 "$original"
  ditto "$original" "$bundle"
  helper="$bundle/Contents/Helpers/KeysPluginScanner"
  if test -f "$helper"; then
    codesign --force --sign - "$helper"
    codesign --verify --strict --verbose=2 "$helper"
  fi
  codesign --force --sign - "$bundle"
  codesign --verify --strict --deep --verbose=2 "$bundle"
done
```

### Test target reference

Test options default OFF. `KEYS_BUILD_APP` defaults ON. The scheduler-only configuration can set app OFF and needs no JUCE. For the first four suites without the app, enable their options and set app OFF. Plugin tests require the macOS app/hosting configuration and `KEYS_BUILD_PLUGIN_TESTS=ON`. On Apple, `KEYS_WEB_UI` and `KEYS_PLUGIN_HOSTING` default ON. An explicit native no-Web/no-host build requires neither Node nor WebKit.

| Executable | Coverage in the maintained fixture |
|---|---|
| KeysSchedulerTests | Clock mapping, boundary offsets, launch/cancel/stop, overrides, slot resolution, pressure and allocation guard at 44.1/48 kHz × 64/128/256/512 frames |
| KeysProjectTests | Schema validation, legacy and standalone style round-trip, recording epochs, trace/parity, assignment, stale or mismatched part edits and restore/undo |
| KeysEngineTests | Track transactions, routing, mix and latency, voice/wire cleanup, plan swap and pressure, concurrent transfer and heap guard |
| KeysMidiEditTests | Gestures, stale revisions, linked/fork, history, takes, loop/seek/overflow, Arrangement events and quit decision state |
| KeysPluginScannerTests | Child helper protocol, errors, timeout/race boundaries exercised by fixtures, catalogue/cache parsing |
| KeysPluginLifecycleTests | Preparation and release, editor lifetime and prepared audition |
| KeysProjectPlaybackTests | Mixed built-in/hosted detached playback, part rendering, timing/mute/cleanup, multibus host fixture and allocation guard |
| KeysHostedProjectTests | Composition/track commands, isolated plugin state, device epoch, stale completion, audition and save/open failure behavior |

No current desktop launch, installed-vendor test, physical I/O/underrun run, TSan or cross-platform build was performed. The fixture guards cover observed application C++ heap calls in their exercised paths.

## Phase 00 benchmark evidence

All repository benchmark modes exited 0. Run the Release executables on the same machine with comparable background load. The first matrix ran serially. The routed legacy cases were added as a follow-up along with targeted repeat runs.

```sh
cd "$phase_dir/web"
./KeysProjectTests --measure-small
./KeysProjectTests --measure-large
for mode in idle active; do
  for engine in legacy 0 2 8 32; do
    ./KeysEngineTests --bench "$engine" "$mode"
  done
done
./KeysEngineTests --bench-legacy-mixer
./KeysMidiEditTests --bench
./KeysMidiEditTests --bench-arrangement
./KeysProjectPlaybackTests --bench
./KeysProjectPlaybackTests --arranger-bench

./KeysEngineTests --bench legacy-routed idle
./KeysEngineTests --bench legacy-routed active
./KeysEngineTests --bench 32 idle
./KeysEngineTests --bench 0 active
```

- The paced engine harness uses 48 kHz/256 frames, 20 warm-up and 600 timed blocks per case. The first run observed zero render-duration overruns and four elapsed scheduled misses across two cases. The repeat reported one miss in 32-track idle and zero in empty active. Wall deadlines include host scheduling and are distinct from elapsed render duration and device underruns. The routed case exercises DeviceRender with a simulated device, bypassing the actual JUCE device manager callback.
- Legacy stems benchmarks use 10,000 unpaced blocks after 100 warmups per row. The MIDI edit benchmark exercises a 4,096-note revision. The Arrangement scheduler benchmark uses eight tracks and 20,000 unpaced blocks per rate/block pair. Its smallest timings approach clock resolution.
- Detached ProjectPlayback times 5,000 unpaced fixture blocks per cell, with one unbound route plus the stated sources. The fixture splits its processor body time from the total. Arranger parts use 512 blocks at 48 kHz/256 frames with mock instruments. These workloads exercise different paths. Their numbers cannot establish vendor cost or real-device performance.

### Recorded output

Paced engine CSV columns are target, mode, mean/p95/p99/max in µs, render overruns, scheduled misses, CPU percent and peak RSS MiB. Raw logs and builds were written under the temporary run directory. Output below retains the measured values for future comparison.

```text
KeysProjectTests --measure-small
4 tracks, 16 contents, 16384 notes across revisions, 512 placements, 0.375 MiB MIDI payload
Process RSS MiB: baseline 8.531, document 9.062, with snapshot 9.141
Build 0.06 ms, validate and snapshot 0.52 ms

KeysProjectTests --measure-large
32 tracks, 128 contents, 131072 notes across revisions, 4096 placements, 3.000 MiB MIDI payload
Process RSS MiB: baseline 8.531, document 12.109, with snapshot 12.438
Build 0.36 ms, validate and snapshot 4.01 ms

KeysEngineTests --bench legacy idle
legacy,idle,0.55,0.92,1.29,3.25,0,0,0.261,8.80

KeysEngineTests --bench 0 idle
0,idle,1.09,1.54,2.08,10.92,0,0,0.266,8.81

KeysEngineTests --bench 2 idle
2,idle,4.38,4.96,6.08,18.88,0,0,0.329,8.83

KeysEngineTests --bench 8 idle
8,idle,3.87,5.04,6.58,12.67,0,0,0.315,8.83

KeysEngineTests --bench 32 idle
32,idle,4.73,6.12,8.75,19.46,0,1,0.341,8.88

KeysEngineTests --bench legacy active
legacy,active,8.46,9.29,10.04,29.04,0,0,0.402,8.80

KeysEngineTests --bench 0 active
0,active,1.17,1.71,2.25,5.83,0,3,0.269,8.81

KeysEngineTests --bench 2 active
2,active,12.81,13.96,15.71,18.79,0,0,0.488,8.83

KeysEngineTests --bench 8 active
8,active,37.25,40.67,50.92,67.96,0,0,0.939,8.83

KeysEngineTests --bench 32 active
32,active,133.36,145.62,162.67,192.75,0,0,2.739,8.84

KeysEngineTests --bench-legacy-mixer
44100/128 direct p50/p95/p99/max 1.125/1.375/1.542/28.000 us, overruns 0
44100/128 stems+trace p50/p95/p99/max 1.708/2.209/2.375/18.042 us, overruns 0
44100/256 direct p50/p95/p99/max 1.334/1.750/1.875/38.334 us, overruns 0
44100/256 stems+trace p50/p95/p99/max 2.333/2.625/2.834/15.375 us, overruns 0
44100/512 direct p50/p95/p99/max 2.166/3.209/3.250/12.459 us, overruns 0
44100/512 stems+trace p50/p95/p99/max 3.917/4.584/4.708/21.125 us, overruns 0
48000/128 direct p50/p95/p99/max 0.500/0.542/0.667/7.042 us, overruns 0
48000/128 stems+trace p50/p95/p99/max 1.000/1.083/1.209/13.250 us, overruns 0
48000/256 direct p50/p95/p99/max 1.000/1.125/1.334/7.667 us, overruns 0
48000/256 stems+trace p50/p95/p99/max 1.958/2.084/2.334/14.916 us, overruns 0
48000/512 direct p50/p95/p99/max 1.917/2.542/2.875/13.084 us, overruns 0
48000/512 stems+trace p50/p95/p99/max 3.917/4.583/4.625/21.458 us, overruns 0

KeysMidiEditTests --bench
measurement,mean_us,p95_us,worst_us
three-note gesture on 4096-note clip,129.573,140.708,149.375
prepare MIDI playback snapshot,33.300,38.334,42.958
engine only,1.092,1.250,6.667
engine plus clip player,1.104,1.250,20.458
validated project snapshot,7620.417 us
retained MIDI note payload,6.09 MiB
peak RSS baseline,8.77 MiB
peak RSS after edits and freeze,15.48 MiB

KeysMidiEditTests --bench-arrangement
44100 Hz/128 frames p50 0.041 p95 0.042 p99 0.083 max 8.791 us
44100 Hz/256 frames p50 0.042 p95 0.042 p99 0.083 max 9.208 us
44100 Hz/512 frames p50 0.042 p95 0.084 p99 0.084 max 0.250 us
48000 Hz/128 frames p50 0.041 p95 0.042 p99 0.042 max 0.209 us
48000 Hz/256 frames p50 0.042 p95 0.042 p99 0.083 max 17.250 us
48000 Hz/512 frames p50 0.042 p95 0.084 p99 0.084 max 0.292 us

KeysProjectPlaybackTests --bench
rate/frames sources total, Keys residual, mean per-fixture us (p50/p95/p99/max)
bytes: delegate inline 171520, scheduler block 49176 per route, hosted instrument inline 8568
44100/128 1 + 1 unavailable 0.88/0.96/0.96/7.96 0.83/0.92/0.92/7.88 0.04/0.08/0.08/0.79 cpu 0.91 us/block
44100/128 2 + 1 unavailable 1.17/1.88/1.92/8.38 1.04/1.75/1.83/8.29 0.04/0.08/0.08/0.15 cpu 1.40 us/block
44100/128 8 + 1 unavailable 2.62/4.79/4.92/23.00 2.17/4.29/4.42/14.42 0.04/0.07/0.07/2.22 cpu 3.02 us/block
44100/128 16 + 1 unavailable 4.46/7.96/8.67/22.75 3.67/7.38/7.83/20.42 0.04/0.06/0.07/1.05 cpu 4.65 us/block
44100/256 1 + 1 unavailable 1.71/2.79/2.83/8.79 1.62/2.67/2.75/8.71 0.08/0.12/0.12/0.25 cpu 1.81 us/block
44100/256 2 + 1 unavailable 2.12/3.71/3.83/14.21 1.96/3.50/3.62/13.96 0.08/0.12/0.12/6.17 cpu 2.29 us/block
44100/256 8 + 1 unavailable 4.79/9.79/9.92/21.58 4.04/9.04/9.17/20.58 0.09/0.11/0.11/1.29 cpu 5.54 us/block
44100/256 16 + 1 unavailable 8.21/16.96/17.79/28.58 6.79/15.75/16.33/27.30 0.09/0.10/0.11/0.72 cpu 8.68 us/block
44100/512 1 + 1 unavailable 3.21/3.54/5.67/10.00 3.08/3.29/5.50/9.83 0.17/0.17/0.21/4.42 cpu 3.34 us/block
44100/512 2 + 1 unavailable 4.12/7.71/7.79/17.67 3.79/7.38/7.46/17.33 0.17/0.19/0.21/5.40 cpu 4.56 us/block
44100/512 8 + 1 unavailable 9.17/19.75/20.08/29.58 7.83/18.54/18.75/28.12 0.16/0.18/0.19/1.09 cpu 10.27 us/block
44100/512 16 + 1 unavailable 15.88/20.96/36.33/46.75 13.25/17.42/33.71/44.41 0.16/0.17/0.18/1.20 cpu 16.59 us/block
48000/128 1 + 1 unavailable 0.88/1.33/1.38/12.58 0.83/1.29/1.33/12.54 0.04/0.08/0.08/0.12 cpu 0.98 us/block
48000/128 2 + 1 unavailable 1.08/1.83/1.88/17.83 1.00/1.75/1.79/17.79 0.04/0.08/0.08/0.10 cpu 1.24 us/block
48000/128 8 + 1 unavailable 2.67/4.79/4.88/15.33 2.17/4.29/4.38/14.87 0.04/0.07/0.07/0.82 cpu 3.29 us/block
48000/128 16 + 1 unavailable 3.96/7.96/8.58/21.92 3.42/7.42/7.79/21.12 0.04/0.05/0.06/0.34 cpu 4.58 us/block
48000/256 1 + 1 unavailable 1.67/2.71/2.79/17.33 1.58/2.67/2.71/17.21 0.08/0.12/0.12/0.21 cpu 1.76 us/block
48000/256 2 + 1 unavailable 2.12/3.79/3.83/11.29 1.96/3.62/3.67/11.12 0.08/0.12/0.12/0.17 cpu 2.50 us/block
48000/256 8 + 1 unavailable 4.71/9.75/9.83/22.79 3.96/9.00/9.12/22.08 0.08/0.10/0.11/1.39 cpu 5.24 us/block
48000/256 16 + 1 unavailable 8.12/10.33/17.71/27.50 6.71/8.29/16.29/26.25 0.08/0.09/0.10/0.79 cpu 8.35 us/block
48000/512 1 + 1 unavailable 3.25/3.33/5.62/15.29 3.08/3.17/5.46/15.12 0.17/0.17/0.21/3.12 cpu 3.31 us/block
48000/512 2 + 1 unavailable 4.04/7.62/7.75/17.25 3.75/7.33/7.42/16.88 0.15/0.17/0.19/0.65 cpu 4.56 us/block
48000/512 8 + 1 unavailable 8.83/19.58/19.79/27.83 7.67/18.42/18.58/26.75 0.15/0.17/0.18/0.83 cpu 9.73 us/block
48000/512 16 + 1 unavailable 15.21/18.92/35.62/50.29 12.92/16.29/33.33/48.12 0.14/0.16/0.17/0.53 cpu 16.09 us/block

KeysProjectPlaybackTests --arranger-bench
Arranger 48000/256 routes=1 us p50/p95/p99/max 3.04/3.08/3.17/4.21 mean fixture/host 0.02/3.02
Arranger 48000/256 routes=2 us p50/p95/p99/max 3.71/3.83/7.08/12.83 mean fixture/host 0.06/3.75
Arranger 48000/256 routes=4 us p50/p95/p99/max 5.29/5.38/5.46/14.58 mean fixture/host 0.10/5.24
Arranger 48000/256 routes=6 us p50/p95/p99/max 6.58/6.71/6.96/27.42 mean fixture/host 0.15/6.51

KeysEngineTests follow-up: --bench legacy-routed idle, legacy-routed active, 32 idle, 0 active
legacy-routed,idle,0.84,1.54,2.38,4.33,0,0,0.261,8.80
legacy-routed,active,7.95,10.00,13.67,39.38,0,0,0.405,8.80
32,idle,4.70,7.54,16.38,38.17,0,1,0.325,8.84
0,active,1.72,3.12,5.67,16.04,0,0,0.278,8.81
```

## Historical production verification

The 2026-11-22 handoff ran both macOS Release builds, four then-current CTest suites, and scheduler/engine/MIDI-edit ASan/UBSan suites under CMake 3.22.1. It did not rerun the desktop interaction harnesses or historical benchmarks. Later stage audits have their own exact evidence. [Stage history](02-STAGE-HISTORY.md)

**HISTORICAL:** Stage 5's embedded macOS harness reported mouse notes, movement, resize, velocity, selection, shortcuts, undo/redo, linking/fork, stale-revision rejection, native API save/reopen, preview clock and nonzero samples, and dense editing. The harness exercised native API save/reopen directly; the evidence does not cover completing OS file chooser sheets. The legacy harness reported embedded boot, native tempo/Play/Stop/Main/Fill, virtual MIDI mapping, shortcut repeat, version rejection, idle suppression, native fallback, range/track operations, recording, read-only roll and style round trip. Past native fixtures also reported immediate Fill/Ending, style validation/round-trip, and the current four-beat count-in and recording stop behavior.

The harnesses are workspace-local artifacts, known historically as `composition-regression`, `graphite-regression`, `check-phase10`, `check-phase11`, `check-phase12`, and `check-count-in`. They are not repository source paths. From a clean handoff checkout, use the tracked CTest and reproduce desktop acceptance manually or port the harness as separately authorized.

### Known failing baseline: `check-phase12`

**HISTORICAL (2026-11-22 retained binaries):** Both the later retained `check-phase12` executable and the one compiled for the pre-Stage-1 baseline printed `FAIL: record clock and playhead start` and exited 1 during the 2026-11-22 handoff. The retained baseline `Arranger.cpp` and `Arranger.h` matched `checkpoint/stage1-pre-scheduler` byte-for-byte. This was a rerun of existing fixture builds, not a fresh rebuild from that checkpoint.

**HISTORICAL (fixture inspection):** The older test asserts a positive recording epoch and bar 0 after `render(1024)`. Production starts with a one-bar count-in and publishes the recording epoch at the following downbeat. **HISTORICAL:** Earlier runs already reproduced this mismatch on the checkpoint and passed the newer count-in regression. This is a historical mismatch with count-in. The maintained recording fixtures are in KeysProjectTests and KeysMidiEditTests.

## Historical benchmark anchors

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

### Owner closure of 05G.1

Owner accepted 26/26 checks on the corrected signed build, with zero failed or pending interactive items. An additional disposable Composition save and reopen probe verified exact track/bus insert order, every slot field, and opaque state IDs and binary bytes. Tested playback listening reported no unexpected clicks, freezes, missing output or stuck notes. These sessions do not establish physical-device deadlines or Windows support. Windows production compile/runtime remain deferred. The intermittent earlier replay timeout was not reproduced or classified. [Track B evidence](../../../Keys-Core-DAW/docs/engineering-handoff/TRACK-B-EXECUTION.md)

05G.2: matched accepted and candidate signed builds passed 5/5 Arrangement and 2/2 dense note edit replays per build. The isolated bench reported 0 callback overruns across 12 rows. The 32-track active p99 was 189.12 µs accepted and 151.46 µs with a pan adjustment on every candidate block. [Trace, caveats and candidate instructions](../../../Keys-Core-DAW/docs/engineering-handoff/architecture/live-mixer-controls-05g2.md)
