# Phase 04C · AppKit + Metal viewport reference

## Approved scope and technical plan

Build a default-off `KeysUIViewportMetal` macOS bundle. Keep the production app, JUCE and SDL profiles independently buildable. Use the existing fixture, viewport model and five replay traces, with a 1280×800 logical window and the same grid, note, selection and glyph geometry as SDL. Share the CPU quad generation and system glyph atlas between the two GPU profiles. Keep platform input, the native control tree, rendering and GPU ownership in the adapter.

Use AppKit for the window, transport, native text entry and focus. Give the custom grid a small accessibility surface and test a disposable child view through attach, focus, resize and detach. Keep all model and UI state on the AppKit main thread. Have Metal completion and presentation handlers publish frame timestamps without borrowing the view. Use bounded in-flight work and retain GPU resources through completion. Measure clock stages independently and retain the original Phase 04A/04B evidence. Confirm no new audio, plugin, schema, dependency or production renderer changes. This follows the production clock, real-time, document, interaction and approval boundaries in the [constitution](../../../.specify/memory/constitution.md) and [ADR 0002](../adr/0002-keys-next-preservation-boundaries.md).

Acceptance requires Release launch and deterministic replay matching the earlier profiles, native Metal command completion and presented-drawable timestamps, logical/backing resize, native input and transport checks, local accessibility/text/child-view probes, sanitizer runs where supported, and production regression. Hands-on input, VoiceOver, real IME, display changes and actual plugin-editor integration require their own evidence.

## Build and run

From the repository root with the macOS SDK and CMake:

```sh
metal_build=/tmp/keys-viewport-metal
cmake -S . -B "$metal_build" -DCMAKE_BUILD_TYPE=Release \
  -DKEYS_BUILD_APP=OFF -DKEYS_BUILD_UI_VIEWPORT_METAL=ON
cmake --build "$metal_build" --parallel 7 --target KeysUIViewportMetal KeysUIViewportTests
ctest --test-dir "$metal_build" --output-on-failure
bundle="$metal_build/experiments/keysui-viewport/metal/KeysUI Metal Viewport.app"
open "$bundle"
metal="$bundle/Contents/MacOS/KeysUI Metal Viewport"
"$metal" --notes=dense --probe
"$metal" --notes=dense --capture=/tmp/keys-metal-grid.png
"$metal" --notes=dense --trace-input
```

The target uses Objective-C++20 and links AppKit, Metal, QuartzCore, CoreText and CoreGraphics from the OS SDK. A Metal-only build fetches neither JUCE nor SDL. It links the common viewport model and the CPU scene library. The custom Metal surface shares its system-font raster path with SDL, so it carries no additional font or shader packages. Fonts for the native controls come from AppKit. The Metal shader source is original to the experiment and compiled locally by Metal. [Target](../../../experiments/keysui-viewport/metal/CMakeLists.txt) · [Shared scene](../../../experiments/keysui-viewport/GpuScene.cpp) · [Metal renderer](../../../experiments/keysui-viewport/metal/MetalRenderer.mm)

For a three-way comparison, configure with all three `KEYS_BUILD_UI_VIEWPORT_*` flags on, `KEYS_BUILD_APP=OFF` and `CMAKE_BUILD_TYPE=Release`. Build `KeysUIViewportBaseline`, `KeysUIViewportSDL`, `KeysUIViewportMetal` and `KeysUIViewportTests`. Resolve each app executable from its bundle. The [Phase 04B page](sdl-gpu-viewport.md#build-and-launch) gives the JUCE/SDL paths and acquisition pins. The Phase 04C screening run used:

```sh
caffeinate -di python3 experiments/keysui-viewport/measure.py \
  --juce "$juce" --sdl "$sdl" --metal "$metal" --trials 2 --frames 60 \
  --startup-trials 5 --idle-trials 2 --out /tmp/keys-viewport-results-04c
```

For the Metal-only sanitizer build, use the isolated configuration with `CMAKE_BUILD_TYPE=Debug` and set both `CMAKE_CXX_FLAGS` and `CMAKE_OBJCXX_FLAGS` to `-fsanitize=address,undefined -fno-omit-frame-pointer`. Run CTest and the bundle executable with `--notes=dense --probe`. The local macOS runtime does not support LeakSanitizer. Results here use `ASAN_OPTIONS=detect_leaks=0` and `UBSAN_OPTIONS=halt_on_error=1`.

## Ownership and evidence boundaries

AppKit keeps event dispatch, the viewport, selection, controls and Metal submission on the main thread. Scrolling and zooming rebuild projected grid and note geometry. Selection refreshes its own batch. Playhead updates reuse both batches and redraw the Metal surface. One command buffer may execute at a time. Shared buffers are updated only after the previous command reaches a terminal state. A backing-scale change swaps the atlas texture, with in-flight commands retaining their old resources. On close, the renderer waits for the last command before releasing resources. Callbacks own only per-frame timestamp state and publish through atomics.

A replay step posts an application-defined NSEvent and records when the AppKit application receives it. The posted-event delay is independent from receipt through submission, GPU start/end, and `MTLDrawable.presentedTime`. Native key and mouse events in `--probe` are posted inside the app and use its standard responder path. `--trace-input` can also sample real keyboard and pointer events. It measures from an NSEvent timestamp through a drawable selected for that update, with parallel edits potentially coalesced. Hardware-to-photon latency remains a separate measurement. An initial unpresented drawable is counted and retried separately. Zero presentation timestamps from callbacks are counted as reported drops. Missing callbacks are marked unavailable. [NSEvent timestamp](https://developer.apple.com/documentation/appkit/nsevent/timestamp?language=objc) · [Metal execution clock](https://developer.apple.com/documentation/metal/mtlcommandbuffer/gpustarttime) · [Drawable presentation clock](https://developer.apple.com/documentation/metal/mtldrawable/presentedtime?changes=_7_1)

The grid surface and its 1280×800 logical layout match SDL's. Metal gets its drawable size from AppKit backing coordinates. Its toolbar uses real AppKit controls over the Metal surface, so native control compositing and the small overlay batch differ from SDL's custom-drawn toolbar. The captures show the Metal framebuffer, which excludes the AppKit controls. Both standard and dense captures resolved the ruler, piano-key labels, selection and warm playhead. The dense SDL framebuffer matched the Phase 04B reference byte for byte after sharing the geometry and atlas. The synthetic reference transport uses four bars as in the previous profiles. The earlier SDL loop and tempo logic were preserved. [Apple backing-size guidance](https://developer.apple.com/documentation/metal/managing-your-game-window-for-metal-in-macos?language=objc) · [Phase 04B human observations](sdl-gpu-viewport.md#human-observed-phase-04b-release-acceptance)

## Matched screening procedure

The Release run uses Apple M5, macOS 26.6 (25G72), Apple Clang 21.0.0, CMake 3.31.10, one built-in 60 Hz display, 1280×800 logical points and 2× backing density. It discards a 24-frame-per-phase run per fixture and profile. It then uses two 60-frame trials per phase and fixture, rotating the launch order and rejecting any mismatch in input coordinates, visible counts, or rebuilds. It measures five new warm-cache processes and two stopped foreground samples per profile. This is a shorter matched screen than Phase 04B. The owner's SDL session stayed open in the background while the foreground profiles ran.

Projection, CPU paint, GPU submission, GPU execution and drawable presentation refer to separate intervals. AppKit's presented-time field supports this comparison independently of the other profiles' instrumentation. JUCE's CSV ends at the CPU grid paint callback and SDL's asynchronous CSV ends at the submit API. SDL's separate synchronous fence probe changes the workload cadence. Platform-level presentation is available only for the direct Metal profile in this run.

## Verification matrix

| Area | Executed coverage | Outstanding evidence |
|---|---|---|
| Viewport and drawing | Shared transform, selection/marquee, hit, resize and replay CTest. Screened dense and standard framebuffer captures. The live drawing probe checked a 1000×650 logical resize against the 2× drawable. | Physical cross-display or backing-scale transitions and hands-on visual acceptance. |
| Input and transport | AppKit posted Right arrow, zoom key, click, and start/stop keys and recorded their drawable presentation. The native field editor applied 200 and 50 BPM while playing. A known tick position crossed the four-bar boundary. | Hardware pointer, wheel, keyboard/focus workflow, and input-to-display timing. |
| Accessibility | In-process probe checked play button and tempo field roles, grid name and the selected-count value. | VoiceOver, external AX clients, individual note semantics, keyboard-accessible selection and full accessibility acceptance. |
| Text input | Probe assigned marked Japanese text to the child view's native field editor, checked marked state, and committed replacement text. | Real IME, candidate positioning, alternate input sources and text-service parity. [AppKit marked-text API](https://developer.apple.com/documentation/appkit/nstextinputclient/setmarkedtext%28_%3Aselectedrange%3Areplacementrange%3A%29) |
| Native child view | Plain AppKit child view attached, took focus, tracked resize, detached and restored grid focus. Window then closed. | Vendor plugin views, host handoffs, modal behavior, scaling and lifetime. |
| Safety and isolation | Release and ASan/UBSan profiles, standard production builds and regression suites with all experiment options off. | Physical audio/MIDI, production callback timing and installed plugin behaviour remain independent qualification. |

### Desktop Control observations

A separate Release desktop session opened the AppKit window and displayed the grid, readable ruler, notes and native transport controls at 2×. Clicking a note changed the exposed grid selection value to 1. Dragging a marquee changed it to 23. Play advanced the position. Typing 200 and then 50 into the focused tempo field and pressing Return updated the corresponding value during playback. Stop returned the display to `01 . 1`, and the test window closed. A clipboard-paste attempt through Desktop Control left the tempo value at 120. Native numeric keystrokes completed the edit. These are observations of the desktop UI. Clipboard support, accessibility, IME and hardware timing remain unqualified.

### Screening results

All 7,200 replay samples matched across the three apps. The replay covered 4,096, 65,536, 262,144 and 8,192 dense fixture notes. All 2,400 measured Metal replays recorded a positive drawable timestamp with zero reported drops or missing presentation callbacks. Three of five AppKit startup launches retried one unpresented drawable before logging the first presentation. The replay statistics below exclude startup.

| Dense workload | JUCE receipt → CPU paint p95 | SDL receipt → submit p95 | Metal receipt → submit p95 | Metal receipt → GPU end p95 | Metal receipt → drawable presented p50 / p95 / p99 |
|---|---:|---:|---:|---:|---:|
| Scroll | 17.76 ms | 10.37 ms | 0.67 ms | 3.80 ms | 32.68 / 32.79 / 32.80 ms |
| Anchored zoom | 17.79 ms | 0.69 ms | 0.65 ms | 3.35 ms | 32.69 / 32.72 / 32.74 ms |
| Hit/select | 17.95 ms | 0.46 ms | 0.40 ms | 2.34 ms | 32.69 / 32.72 / 32.72 ms |
| Marquee | 16.98 ms | 0.54 ms | 0.49 ms | 3.10 ms | 32.69 / 32.73 / 32.77 ms |
| Playhead | 17.62 ms | 0.34 ms | 0.26 ms | 2.26 ms | 32.69 / 32.75 / 32.78 ms |

The Metal dense scroll GPU command executed in 2.76 ms p95. Consecutive dense presentations were 16.67 ms apart at p50, p95 and p99. AppKit replay posting to dispatch took 14.42 ms p95. Using paired samples, posting through presentation was 38.50 / 46.77 / 48.02 ms at p50/p95/p99. The 15 separate posted native key/click events across three Release probes reached the drawable 20.96–41.24 ms after receipt. These timings include the local scheduling and display path of this adapter. Physical-device timing remains a separate measurement. SDL's dense asynchronous scroll p95 includes 10.19 ms p95 command/swapchain acquisition. A separate SDL fence run, with synchronous waiting and altered cadence, measured 4.05 ms p95 from receipt to fence for dense scroll.

| Warm startup and idle | JUCE | SDL GPU | AppKit + Metal |
|---|---:|---:|---:|
| First CPU grid paint, p50 / p95 | 109.68 / 113.27 ms | — | — |
| First submit return, p50 / p95 | — | 86.01 / 86.70 ms | 123.97 / 148.43 ms |
| First observed GPU fence, p50 / p95 | — | 90.52 / 91.16 ms | — |
| First shown drawable, p50 / p95 | — | — | 157.47 / 176.57 ms |
| Stopped foreground CPU, median fraction of one core | 0.75% | 0.00% at sampling resolution | 0.00% at sampling resolution |
| Stopped end RSS, median | 121.41 MiB | 86.97 MiB | 90.42 MiB |
| Signed executable bytes | 7,383,360 | 1,965,104 | 209,488 |

Startup starts from the binary's own initialization marker. A five-launch p95 is the largest observed sample. Stopped runs produced 2 JUCE paints, 4 SDL submissions and 3 Metal submissions each over 12 seconds including startup. GPU memory residency, performance under other displays or operating systems, and equivalent presentation markers in JUCE and SDL remain open. Backend selection and production integration remain open.

Release and ASan/UBSan CTest each passed 1/1. The live AppKit probe passed in three signed Release launches and under ASan/UBSan. A separate SDL Release probe passed with the re-used atlas and scene. Embedded and native-only production Release builds passed with all experiment flags off. The production suites passed 8/8 native and 4/4 frontend. The original Phase 04B sanitizer crash remains undiagnosed.

The raw logs, CSV, summaries and 2× Metal framebuffer PNGs are in `/private/tmp/keys-phase04c.UisgjqpN`. See `phase-04c-evidence.zip` for the selected logs and captures. Branch, HEAD and index match entry. All 105 out-of-scope dirty files match their entry hashes. [Current state](../12-PROJECT-STATE.md) · [Next qualification](../13-NEXT-STEPS.md)
