# Phase 04A · JUCE viewport baseline

**Status** Isolated comparison application. The Phase 03 desktop workflow gate was exercised on 2026-12-07. JUCE provides the control case for later renderer comparisons. [Phase 03 desktop evidence](../06-TESTING-AND-BENCHMARKS.md#desktop-acceptance) · [Technology evaluation](ui-technology-and-poc.md)

The Phase 04A results below retain the original four-phase replay scope. Phase 04B adds shared marquee operations and updates ruler and note geometry in both profiles. See the [matched five-phase comparison](sdl-gpu-viewport.md) for the updated JUCE timings and desktop status.

## Build and run

From the repository root with CMake 3.22 or later and a C++20 compiler:

```sh
cmake -S . -B build-viewport -DCMAKE_BUILD_TYPE=Release \
  -DKEYS_BUILD_APP=OFF -DKEYS_BUILD_UI_VIEWPORT_BASELINE=ON
cmake --build build-viewport --parallel
ctest --test-dir build-viewport --output-on-failure

viewport_dir=build-viewport/experiments/keysui-viewport
baseline="$viewport_dir/KeysUIViewportBaseline_artefacts/Release/KeysUI Viewport Baseline.app"
open "$baseline"
```

The root build fetches pinned JUCE 8.0.12. For an offline build pass `-DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE-8.0.12`. The macOS bundle uses `com.keys.experimental.viewport`. The build option defaults off. Its target links the viewport model and `juce_gui_basics`. The model and tests use standard C++ only. Native production code, device services, plugin hosts, WebView, project documents and packaging stay outside the target. [Target definition](../../../experiments/keysui-viewport/CMakeLists.txt)

- **Play** starts the synthetic playhead. **Stop** returns to bar 1, beat 1. Space toggles playback from the grid. Click the BPM readout to edit 40–240 BPM.
- Wheel or arrow keys scroll. Shift-wheel moves time. Ctrl/Cmd-wheel and `+`/`−` zoom time. Option-wheel and Option with the zoom keys change pitch height. Wheel zoom anchors at the pointer. Keyboard zoom anchors at the grid center.
- Click a note to select it. Shift/Ctrl/Cmd-click toggles membership. Empty space or Escape clears the selection. Focus is shown on the grid. Selection has no production or disk side effects.

## Architecture and provenance

The experiment owns an immutable `NoteIndex` and its input state on the JUCE message thread. The integer domain uses 960 ticks per quarter note, positive durations, MIDI pitches 0–127, and unique IDs. One logical-pixel transform and half-open viewport projection define which note rectangles can draw or hit. Cursor zoom transforms the anchor back to music coordinates and then solves for the new origin, subject to bounds. A balanced interval tree stored per pitch prunes by earliest start and maximum subtree end. It retains long notes that begin before the view. Overlaps hit in reverse draw order, with latest start then greatest ID winning within a pitch. The grid makes one time-line projection per viewport change. JUCE consumes batched rectangle lists for grid and notes and updates an independent playhead without rebuilding those lists. [Model](../../../experiments/keysui-viewport/ViewportModel.cpp) · [Window and replay](../../../experiments/keysui-viewport/Baseline.cpp)

The viewport shares grid coordinates and clips interactions to visible geometry, following the concepts reviewed in SoundCraft 0.21.0 at `bebeea7bf9a167f884734209b27eb93403320be3`. The C++ implements its own tick/pitch projection, interval index and stable IDs. No upstream implementation, fixture, asset or runtime dependency was copied. [Shared grid](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/ui-egui/src/edit_window/clips.rs#L29) · [Original piano roll](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/ui-egui/src/panels/midi_editor.rs#L87) · [Provenance audit](../research/soundcraft-qualification.md#license-and-provenance)

## Replay and measurements

```sh
viewport_exe="$baseline/Contents/MacOS/KeysUI Viewport Baseline"
for notes in 4096 65536 262144 dense; do
  "$viewport_exe" --notes="$notes" --replay --frames=600 > "viewport-$notes.csv"
done
"$viewport_exe" --idle-seconds=12
```

The native app window must remain visible for replay. `--notes=dense` uses the 8,192-note 16-beat fixture. Replay requests 60 Hz and drives scroll, zoom, selection and playhead actions through the same view operations used by native input. It waits for a paint before advancing and fails on a paint stall. The CSV records input values, projection and CPU paint time, event-to-CPU-paint end time, note count, observed logical clip bounds area and number of rebuilt projections. The first line separately reports time from binary initialization to first CPU grid paint, logical grid size, scale and the active JUCE renderer. CPU paint completion precedes actual GPU/compositor presentation. Input injection starts on the message thread and excludes the OS input path.

### Measured screening run

2026-12-07, Apple M5 (Mac17,3), 10 CPU cores, 16 GiB RAM, arm64 macOS 26.6, Apple Clang 21.0.0, CMake 3.31.10, JUCE 8.0.12, Release. Native CoreGraphics at 2× backing scale on the built-in 2560 × 1664 display, with a 1,226 × 695 logical note area. The experiment uses current system fonts. Each fixture ran five times with 120 events per phase. Runs that overlapped compilation were repeated after the builds stopped. The table uses pooled p95 per phase, with the highest of the four phase p95s in each timing column.

| Fixture | Peak notes visible | CPU projection + paint p95 | Replay input to CPU paint end p95 |
|---|---:|---:|---:|
| 4,096 notes | 1,039 | 0.369 ms | 17.51 ms |
| 65,536 notes | 1,039 | 0.392 ms | 17.38 ms |
| 262,144 notes | 1,039 | 0.421 ms | 17.36 ms |
| 8,192 dense notes | 8,192 | 0.757 ms | 17.71 ms |

- All 9,600 replay samples completed. Selection and playhead-only phases rebuilt zero note projections. The p95 playhead clip bounds covered 10,425 logical px² versus 922,880 px² for a full grid-component paint.
- Ten warmed launches reached first CPU grid paint at 115.12 ms p50 and 131.76 ms p95. The signed executable was 7,379,584 bytes. A new build directory using the existing JUCE source configured in 14.87 s and built in 15.33 s with seven jobs.
- Three stopped foreground runs sampled CPU and RSS from 5 to 11 seconds. Process CPU was approximately 0.83% of one core at the available sampling resolution. End RSS was 103.3–103.7 MiB. Each run reported two total grid paints.

The raw logs and phase-by-phase p50/p95/p99/max summary are in `/private/tmp/keys-phase04a.9q4fj4yp`. The run measures CPU work and wake-to-paint timing at one display scale. Compositor presentation, GPU duration, OS input-to-display latency, hidden-window behavior, 1× and monitor transitions, and cross-platform profiles remain open. The proposed presentation and input-to-display thresholds need the corresponding measurements.

## Verification

The Release CTest and a standalone Clang ASan/UBSan run passed. The oracle checks transforms, anchor preservation, bounds, selection, duplicate IDs, invalid notes, offscreen starts, touching edges and overlapping notes. It compares visible IDs and hit order with a full scan at 60 fixture/view combinations from 4,096 to 262,144 notes and the dense case. The macOS Release bundle passed ad hoc signature verification. Its dynamic dependency list contains platform graphics frameworks and has no WebKit or audio framework. The native replay opened and repainted its own window at 2× backing scale using CoreGraphics.

The desktop control service denied access to the new bundle ID. The replay covers the shared interaction operations and real native paints. Direct pointer, keyboard, tempo-field and screen-reader checks on the experiment remain open.
