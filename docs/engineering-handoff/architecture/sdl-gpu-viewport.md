# Phase 04B · SDL3 + SDL GPU viewport experiment

2026-12-07. This macOS arm64 experiment runs a separate, audio-free window with the same synthetic note scene and viewport operations as the JUCE CoreGraphics profile. Each profile has its own default-off build option and bundle identity. All device, plugin, project and React/WebView services stay in the production application. Backend selection remains open. The [Phase 04A record](viewport-baseline.md) retains its original measurements and acceptance scope.

## Build and launch

From the repository root with the macOS SDK, CMake and a C++20 compiler:

```sh
cmake -S . -B /tmp/keys-viewport-sdl -DCMAKE_BUILD_TYPE=Release \
  -DKEYS_BUILD_APP=OFF -DKEYS_BUILD_UI_VIEWPORT_SDL=ON
cmake --build /tmp/keys-viewport-sdl --target KeysUIViewportSDL KeysUIViewportTests
ctest --test-dir /tmp/keys-viewport-sdl --output-on-failure
sdl="/tmp/keys-viewport-sdl/experiments/keysui-viewport/sdl/KeysUI SDL GPU Viewport.app/Contents/MacOS/KeysUI SDL GPU Viewport"
"$sdl" --notes=4096
"$sdl" --notes=dense --probe
"$sdl" --notes=dense --capture=/tmp/keys-viewport-dense.bmp
```

For a matched run, configure a fresh directory with both `KEYS_BUILD_UI_VIEWPORT_BASELINE=ON` and `KEYS_BUILD_UI_VIEWPORT_SDL=ON`, then build both app targets. These are the single-config CMake paths. Run on an active macOS desktop. The runner uses Python's standard library and macOS `ps` and requires a new output directory.

```sh
compare=/tmp/keys-viewport-compare
cmake -S . -B "$compare" -DCMAKE_BUILD_TYPE=Release -DKEYS_BUILD_APP=OFF \
  -DKEYS_BUILD_UI_VIEWPORT_BASELINE=ON -DKEYS_BUILD_UI_VIEWPORT_SDL=ON
cmake --build "$compare" --target KeysUIViewportBaseline KeysUIViewportSDL KeysUIViewportTests
ctest --test-dir "$compare" --output-on-failure
juce="$compare/experiments/keysui-viewport/KeysUIViewportBaseline_artefacts/Release/KeysUI Viewport Baseline.app/Contents/MacOS/KeysUI Viewport Baseline"
sdl="$compare/experiments/keysui-viewport/sdl/KeysUI SDL GPU Viewport.app/Contents/MacOS/KeysUI SDL GPU Viewport"
caffeinate -di python3 experiments/keysui-viewport/measure.py \
  --juce "$juce" --sdl "$sdl" --out /tmp/keys-viewport-results
```

The SDL-only configuration avoids fetching JUCE. CMake downloads SDL **3.4.22** from the official release archive and verifies SHA-256 `60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427`. The archive records `release-3.4.22-0-g4efb4a0d9` in `REVISION.txt`. To work offline, verify the archive hash before extracting it and pass `-DFETCHCONTENT_SOURCE_DIR_KEYS_SDL3=/absolute/path/to/SDL3-3.4.22`. The JUCE profile uses the existing 8.0.12 pin. [SDL release](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22) · [SDL build configuration](../../../experiments/keysui-viewport/sdl/CMakeLists.txt) · [JUCE pin](../../../CMakeLists.txt)

SDL is linked statically. The experiment carries the original zlib `LICENSE.txt` in its bundle resources. The build disables SDL audio, camera, game controller and sensor services, and the app initializes only `SDL_INIT_VIDEO`. It uses SDL GPU directly with MSL compiled by the platform driver. The only other libraries are macOS frameworks. CoreText supplies the installed system UI font at runtime. The bundle contains no font files or third-party text libraries. CoreGraphics rasterizes local glyph masks. A shipping text or font distribution decision would require a separate rights review. [SDL license](https://github.com/libsdl-org/SDL/blob/release-3.4.22/LICENSE.txt) · [SDL GPU API](https://wiki.libsdl.org/SDL3/CategoryGPU) · [CoreText font roles](https://developer.apple.com/documentation/coretext/ctfontuifonttype?language=objc)

## Shared behavior and rendering

| Source | Responsibility |
|---|---|
| [ViewportModel](../../../experiments/keysui-viewport/ViewportModel.h) | `Viewport` owns integer tick and pitch transforms, clamped scrolling and anchored zoom. `NoteIndex` owns deterministic fixtures, culling, and overlap-resolving hit tests. `Selection` uses stable note IDs. |
| [ViewportModel.cpp](../../../experiments/keysui-viewport/ViewportModel.cpp) | `Selection::marquee` intersects the current projection with a normalized, half-open rectangle, replacing or extending selection. Shared `noteInk` leaves a small visual gutter while preserving full hit bounds. Both changes apply to JUCE and SDL. |
| [Replay](../../../experiments/keysui-viewport/Replay.cpp) | The same five deterministic traces, options and CSV fields drive scroll, anchored zoom, hit/select, marquee and playhead in both profiles. |
| [Baseline.cpp](../../../experiments/keysui-viewport/Baseline.cpp) | JUCE components and CoreGraphics painting. `GridView` applies the shared operations and records dispatch, invalidation and paint timings. Playhead movement invalidates narrow strips. |
| [SdlViewport.cpp](../../../experiments/keysui-viewport/sdl/SdlViewport.cpp) | `Workspace` owns the SDL event loop, synthetic transport, focus, tempo input and logical resize and pointer coordinates. It prepares background/grid/notes, selection and overlay batches separately. |
| [GpuRenderer.cpp](../../../experiments/keysui-viewport/sdl/GpuRenderer.cpp) | `GpuRenderer` owns the Metal device through SDL GPU, its window claim, pipeline, atlas, transfer buffers and instance buffers. It emits up to three instanced quad draws in one color pass. |
| [TextAtlas.cpp](../../../experiments/keysui-viewport/TextAtlas.cpp) | CoreText and CoreGraphics create ASCII glyphs with simple advances. A white atlas texel handles solid quads. The backing-density bucket determines raster scale and atlas regeneration. |
| [ViewportTests](../../../experiments/keysui-viewport/ViewportTests.cpp) and [measure.py](../../../experiments/keysui-viewport/measure.py) | Model/oracle coverage and an end-to-end comparison that rejects mismatched replay inputs, visible counts or projection rebuilds. |

The plot footprint is 1226×695 logical pixels in a 1280×800 window. Its ruler labels each bar as `bar.1` and labels the remaining beats 2–4. Notes, grid, keys, selection, controls and status use the same viewport dimensions and note fixtures. JUCE draws text with its native component path. SDL uses a linear-filtered glyph atlas and an explicitly colored playhead. The grid uses logical points and the GPU viewport uses backing pixels. The 2× atlas measures 768×288 RGBA pixels (884,736 bytes before driver allocation).

Scroll and zoom invalidate projection and geometry. Selection refreshes the highlight batch. Playhead-only frames reuse note projection and static buffers. Instance and transfer buffers grow geometrically and are reused with SDL cycling when data changes. Each SDL frame still draws the cached geometry into the acquired swapchain texture. CPU upload byte counts exclude driver allocations and the startup atlas. The window, GPU work, and renderer live on the SDL application thread. The renderer waits for submitted work during teardown before releasing resources, the window claim and device. Fence waits per frame are reserved for diagnostics and captures.

The existing SoundCraft research informed the shared viewport strategy. Phase 04B adds original Keys code and reuses the Phase 04A components. Source lineage and review for the upstream reference remain at the pinned [viewport and interaction research](../research/soundcraft-phase-01.md).

## Input, display and platform observations

Play and Stop control the local clock. Tab and Shift-Tab move focus among the SDL controls and grid. Space or Enter activates the focused control. Arrow keys or the wheel scroll. Ctrl/Cmd-wheel zooms time at the pointer and Option-wheel zooms pitch. The zoom keys use the viewport center. A click selects a stable note ID. A drag starting on empty grid space draws a marquee, with Shift/Ctrl/Cmd extending selection. Escape cancels a drag and clears selection. Tempo accepts 40–240 BPM.

| Area | Evidence and implementation | Outstanding qualification |
|---|---|---|
| JUCE pointer and keyboard | Replay exercised scroll, anchored zoom, stable-ID selection and marquee through the view's underlying operations | Desktop Control denied access to the experiment. Physical wheel/trackpad, pointer drag, modifier and keyboard focus behavior remain open. |
| SDL window and input | Real window and GPU lifecycle on macOS at 2×. The probe commanded a resize to 1000×650 logical points and observed 2000×1300 backing pixels. Synthetic events exercised arrow scrolling, anchored zoom, stable-ID selection, marquee release and Space transport. | Desktop Control also denied access to SDL. The probe dispatches software events and seeds the marquee release. Hardware pointer capture, modifier routing, keyboard focus and live UI interaction still need desktop acceptance. |
| High DPI | Shared transform tests cover 1×, 1.5× and 2× logical-coordinate round trips. SDL reacts to logical window size and backing-scale events. All matched desktop samples ran at 2×. | Verify physical display transitions and glyph clarity across scales in both profiles. |
| Text rendering | The SDL atlas covers printable ASCII, with simple glyph advances. The tempo field starts and stops SDL text input and accepts numeric input. | Full shaping, Unicode fallback, bidi, editable composition and IME candidate positioning need a text path and real desktop evidence. [SDL text input](https://wiki.libsdl.org/SDL3/SDL_StartTextInput) |
| Accessibility | JUCE provides native component infrastructure and named controls. SDL currently draws custom controls and supplies keyboard routes. | VoiceOver could not be exercised. SDL needs a semantic tree, focus and accessible edit/control actions wired to platform providers. |
| Native editor integration | SDL window properties can expose the Cocoa window and platform handles on Windows and Linux. | A handle is only the parent candidate. Test child-view attachment, resize, DPI, focus, event routing and teardown independently before hosting vendors. Verify Wayland constraints separately. [SDL window properties](https://wiki.libsdl.org/SDL3/SDL_GetWindowProperties) · [SDL mouse capture](https://wiki.libsdl.org/SDL3/SDL_CaptureMouse) |

### Human-observed Phase 04B Release acceptance

On 2026-12-07, the owner launched a freshly compiled Release build on a MacBook Air M5. The window opened, scrolling and zooming felt smooth, and dense note selection had no noticeable lag. Visual playback worked, including changing the tempo to 200 BPM and then to 50 BPM while playing. The transport returned to bar 1 after bar 4. These are human observations at the desktop. The replay and fence timings below are separate measurements.

The four-bar loop is intentional. `Workspace::run` advances the local clock in ticks and wraps it modulo `16 * ticksPerBeat`. The displayed position uses four beats per bar, so the wrap occurs at the bar 5 boundary. The JUCE baseline applies the same loop length. This clock drives the experiment's UI independently of any physical device. [SDL clock](../../../experiments/keysui-viewport/sdl/SdlViewport.cpp#L103) · [JUCE clock](../../../experiments/keysui-viewport/Baseline.cpp#L592)

Accessibility, IME, physical-device timing and plugin-editor embedding remain unverified. The earlier sanitizer crash has no confirmed root cause. The passing automated sanitized probe and the owner's Release session describe their own exercised configurations.

The 2× SDL framebuffer captures show the ruler and piano-key labels, readable static text, the violet notes, selection treatments and the warm playhead. The dense case has heavy intentional overlap. A narrow row gutter preserves pitch separators. Capture uses a full-size offscreen SDL GPU color pass and fence-backed readback. It supplies rendering evidence independent of display presentation. Physical audio and MIDI device qualification are outside this audio-free scope. The measured-run captures are `screenshots/04b-4096.png` and `screenshots/04b-dense.png` under the evidence directory below.

## Matched measurements and boundaries

The runner records the three standard fixture sizes and an 8,192-note dense fixture at matching logical dimensions, scale and build configuration. It discards a 24-frame-per-phase warmup per profile/fixture, then records three paired trials of 120 frames per phase, alternating launch order. The summary pools 360 samples per phase/profile/fixture and records p50/p95/p99/max. It checks frame-by-frame equivalence of actions, input locations, visible note counts and projection rebuilds before producing a summary. It also checks startup across ten fresh warm-cache processes per profile, and idle in three 12-second trials per profile with a 4-second settle and 6-second CPU sampling interval. The SDL dense fence replay runs separately because waiting per frame affects scheduling and CPU work.

The timing clock starts at software replay receipt, ahead of the shared view operation. JUCE records dispatch to invalidation, scheduling from invalidation to paint entry, and CPU paint end. SDL records dispatch, CPU prepare, swapchain acquisition, encoding, submit API duration and return from submit. The separate fence probe measures software-observed completion of the graphics command buffer and includes waiting overhead. A fence does not supply a compositor, scanout or display timestamp. Startup similarly ends at first CPU paint completion or first GPU submission/observed completion as labeled. Process startup excludes time before each program's startup marker. Replay uses a nominal 16 ms scheduling interval and SDL requests VSYNC. Neither cadence measures displayed refresh or dropped display frames. [SDL fence contract](https://wiki.libsdl.org/SDL3/SDL_SubmitGPUCommandBufferAndAcquireFence) · [SDL high-DPI model](https://wiki.libsdl.org/SDL3/README-highdpi)

### Replay results

Run on Apple M5 (Mac17,3, 10 CPU and 8 GPU cores, 16 GiB RAM), arm64 macOS 26.6 (25G72), Apple Clang 21.0.0 and CMake 3.31.10. Both ad hoc signed Release binaries ran at 2× backing density on the same built-in 60 Hz display with AC power. The logical plot was 1226×695 and the window was 1280×800. All 14,400 paired measured frames completed and matched the replay signatures. Peak visible counts were 1,039 for each standard fixture and 8,192 for dense. Selection, marquee and playhead rebuilt zero note projections. Scroll and zoom rebuilt one per step in each app.

| Fixture | JUCE projection p95¹ | SDL projection p95¹ | JUCE receipt → CPU paint end p95¹ | SDL receipt → submit return p95¹ |
|---|---:|---:|---:|---:|
| 4,096 | 0.092 ms | 0.099 ms | 17.96 ms | 8.72 ms |
| 65,536 | 0.109 ms | 0.121 ms | 18.11 ms | 2.42 ms |
| 262,144 | 0.136 ms | 0.132 ms | 17.84 ms | 8.54 ms |
| 8,192 dense | 0.288 ms | 0.400 ms | 18.02 ms | 0.81 ms |

¹ Highest pooled p95 across the five phases. SDL projection includes CPU creation of GPU instance geometry. JUCE projection includes its rectangle lists. The final two columns use separate pipeline endpoints, both upstream of presentation.

| Dense interaction | JUCE receipt → CPU paint end p50 / p95 / p99 | SDL receipt → submit return p50 / p95 / p99 |
|---|---:|---:|
| Scroll | 9.953 / 18.024 / 23.773 ms | 0.670 / 0.808 / 5.478 ms |
| Anchored zoom | 9.375 / 17.717 / 18.541 ms | 0.660 / 0.773 / 0.833 ms |
| Hit/select | 9.859 / 17.855 / 22.953 ms | 0.388 / 0.475 / 0.515 ms |
| Marquee | 9.490 / 17.737 / 18.569 ms | 0.516 / 0.614 / 0.663 ms |
| Playhead | 10.255 / 17.847 / 21.327 ms | 0.276 / 0.350 / 0.377 ms |

JUCE dense scroll spent 0.272 ms p95 from receipt to invalidation and 0.786 ms p95 inside the grid's CPU paint. The measured gap between invalidation and the paint callback was 17.084 ms p95, compared with 1.017 ms p95 for projection plus paint and 18.024 ms p95 for receipt through paint end. Similar gaps occurred across the other phases, including playhead motion with a narrow invalidation area. The measured waiting interval accounts for most of the difference seen in Phase 04A. It includes scheduling before the component paint callback, and this experiment did not attribute that interval to a particular operating-system or JUCE subsystem.

Measured SDL dense scroll p95 was 0.402 ms dispatch through invalidation, below 0.001 ms invalidation to render entry, 0.007 ms overlay preparation, 0.132 ms command and swapchain acquisition, 0.223 ms encoding/upload operations, and 0.048 ms in the submit call. Scroll acquisition reached 5.307 ms p99 in the dense case. Standard-size scroll and 4,096-note zoom also showed swapchain waits. Stage percentiles are calculated independently. Hit/select dispatch, including the hit test and selection updates, measured 0.165 ms p95 for JUCE and 0.148 ms for SDL in the dense case. Marquee dispatch was 0.269 and 0.277 ms p95, respectively.

A separate Release C++ model probe measured the shared `hitTest` call on 10,000 deterministic points against 8,192 visible notes after 200 warmup calls. The 9,298 hits took 3.79 / 7.88 / 9.50 μs at p50/p95/p99 and the 702 misses took 7.50 / 10.08 / 12.83 μs. This probe excludes both adapters and selection state changes.

In the dense fixture, SDL submitted approximately 8,553 quads and uploaded 410,544 geometry bytes at scroll p95. Playhead-only frames submitted 8,739 cached quads with 2,112 uploaded overlay bytes per frame in that trace. JUCE playhead paint had 10,425 logical px² p95 clip bounds, compared with 922,880 px² for its full grid component. SDL drew a 1,024,000 logical px² swapchain pass (2,560×1,600 physical pixels). JUCE's clip bounding rectangle can overstate two disjoint invalidated strips. These counters describe work issued by the apps. GPU-resident usage, driver-managed allocations, peak RSS and compositor damage were outside the instrumentation.

The separate SDL synchronous fence run measured the following dense replay intervals. These samples include wait calls and an altered submission cadence. The completion intervals include command execution, queue residence and observation overhead.

| Dense interaction | SDL receipt → fence observation p50 / p95 / p99 | SDL submit return → fence observation p50 / p95 / p99 |
|---|---:|---:|
| Scroll | 2.82 / 7.99 / 8.52 ms | 2.11 / 3.72 / 3.87 ms |
| Anchored zoom | 2.85 / 3.97 / 4.66 ms | 2.17 / 3.34 / 4.00 ms |
| Hit/select | 2.52 / 3.46 / 3.90 ms | 2.11 / 3.03 / 3.52 ms |
| Marquee | 2.66 / 3.74 / 4.31 ms | 2.14 / 3.55 / 3.82 ms |
| Playhead | 2.44 / 3.28 / 4.02 ms | 2.15 / 2.99 / 3.80 ms |

### Startup, idle and footprint

| Metric | JUCE CoreGraphics | SDL GPU / Metal |
|---|---:|---:|
| First CPU grid paint p50 / p95 | 111.77 / 135.82 ms | — |
| First submit return p50 / p95 | — | 82.99 / 94.53 ms |
| First GPU fence observation p50 / p95 | — | 87.29 / 98.93 ms |
| Foreground idle CPU, median % of one core | 0.83% | 0.00% at sampling resolution |
| Foreground idle end RSS, median (range) | 121.6 MiB (121.1–143.4) | 86.7 MiB (86.0–86.8) |
| Total native grid paints/submissions in each 12 s idle run | 2, 3, 2 | 4, 4, 4 |
| Ad hoc signed executable | 7,383,232 bytes | 1,963,568 bytes |
| Ad hoc signed bundle, allocated disk blocks | 7,228 KiB | 1,932 KiB |
| Fresh configure / build with source cached and seven jobs | 14.78 / 16.50 s | 14.02 / 5.15 s |

JUCE took 38.12 ms p50 from the binary marker to application entry, 29.18 ms more to construct the scene and controls, 6.04 ms to request window show, and 34.97 ms from show request to completed grid paint. SDL took 52.42 ms to video ready, 27.32 ms more to create the window, 2.23 ms from scene ready to GPU pipeline/text ready, and a further 0.86 ms to project the grid. Its first fence was observed 4.36 ms after first submission at p50. Per-launch fixture and index construction was below 0.13 ms p95 for both profiles in the 4,096-note startup case. Timings start at each binary's marker and exclude pre-marker process loading. The separate intervals use per-launch differences.

Idle uses process CPU time reported by `ps` with 0.01 s resolution. The SDL samples recorded no increase in the six-second windows. The paint/submission counts include initialization and window events over the 12-second runs. They show sparse redraw under this stopped foreground workload. Hidden/minimized and active-playhead idle CPU, peak RSS, energy and wakeups were outside this run. Bundle sizes describe these signed Release experiments and include SDL's license, with no extra font or shader package. Stripped installer deltas and clean-profile shader/font cache costs remain unmeasured. Fresh build times came from separate empty Unix Makefiles directories with each profile and its CTest enabled. Both used local verified dependency source, excluding download time. JUCE also builds its helper during configure.

The raw CSVs, startup and idle logs, fence diagnostic, `summary.json`, screenshots and verification logs are in the local evidence directory `/private/tmp/keys-phase04b.95js8w8n`. The checked-in runner reproduces the paired measurements and summary.

## Integration trade-offs

SDL's window and graphics API cover Cocoa, Win32, X11 and Wayland with Metal, D3D12 or Vulkan as supported. This implementation supplies MSL and CoreText for macOS. A Windows/Linux build would need GPU shader variants or a build-time translation path, a text/raster provider, and platform-specific DPI, focus, accessibility and editor testing. SDL keeps the custom pipeline small but the project owns glyph caching, batching, invalidation, semantics and their regression coverage. JUCE brings existing input, font, component and editor infrastructure and a software-facing paint path. Its package and licensing assessment depends on the project's existing distribution terms. Embedding a native child view, including installation, parenting, scale, focus and lifetime, is a separate test for either profile. [SDL GPU shader formats](https://wiki.libsdl.org/SDL3/SDL_GPUShaderFormat) · [Technology and maintenance matrix](ui-technology-and-poc.md#technology-matrix)

## Verification and preserved work

- The shared CTest passed in Release with both profiles enabled and in an SDL-only Debug build using `-DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"`. This instruments the experimental C++ model, adapter and test code. SDL's vendored C and Objective-C objects used their normal build flags. The macOS runtime rejected LeakSanitizer, so the SDL runtime probe was rerun with leak detection disabled. ASan and UBSan passed.
- The model oracle checks projection and reverse-order hit resolution against a linear scan on the standard and dense fixtures. It also checks stable IDs, invalid/overlapping notes, empty projection and marquee, edge contact, scroll bounds, anchored zoom, DPI coordinates, resize and deterministic replay. The SDL Release and sanitized probes both cover setup, resize, selection and teardown of a real Metal swapchain. The benchmark runs native JUCE and SDL windows and checks the replay signatures across all fixtures.
- The embedded production Release build with tests and plugin support on, and the native-only Release build with hosting off, passed with both experimental flags disabled. Production CTest passed 8/8 and `npm --prefix frontend test` passed 4/4. These are automated results. [Production build configurations](../06-TESTING-AND-BENCHMARKS.md)
- Both experiment bundles were verified with strict ad hoc code signing. The SDL bundle's copied license matches the archive. Dynamic dependency inspection showed system frameworks and no WebView or audio framework for either binary.
- Branch `handoff/keys-stage5-complete`, HEAD `1503e47062eac429e1483455b34fbda3239378d8` and the index match entry. The 100 pre-existing dirty paths outside the 13 build, experiment and handoff files updated in this phase match their entry hashes. Production source and the user project included in that snapshot match their entry bytes.

## Phase 04C candidate scope

Phase 04C implements the isolated AppKit + Metal reference using the shared model, five interactions, fixtures and visual workload. The Phase 04C handoff describes the additional native event and presentation timings, local text and accessible control probes, and test child view. Display transitions and vendor-editor integration retain separate acceptance. [AppKit + Metal reference](appkit-metal-viewport.md) [Technology evaluation](ui-technology-and-poc.md) · [Migration gates](migration.md)
