# Phase 04F · Production KeysUI MIDI Project workspace

**Implementation and verification date** 2026-12-07. The workspace is available in an opt-in macOS build and launch. React remains the default workspace. The native JUCE fallback remains available via `--native-ui`. [Approved scope](keysui-phase-04f.md) · [ADR 0003](../adr/0003-keysui-sdl-backend-proposed.md)

The follow-on qualification and implemented move/resize interactions are in [Phase 05](keysui-phase-05.md). This page preserves the 04F implementation and its original evidence.

## Entry point and owners

| Owner | Phase 04F responsibility |
|---|---|
| `ArrangerApplication`, `MainWindow`, `MainView` | One JUCE application entry and AppKit event pump, one `Composition`, one `AudioDeviceManager` and one `DeviceRender`. An opted-in launch shows the SDL workspace and keeps the JUCE content owner alive behind it. It defers WebView creation until React UI is chosen. [Main.cpp](../../../src/Main.cpp) |
| `keys::ui::Workspace`, `NativeRoll` | Own the SDL video scope and window, SDL GPU/Metal renderer, AppKit overlay, CoreText labels, toolbar, focus, viewport gestures and coalesced invalidation. The JUCE message-thread timer drains up to 128 SDL events per tick via `SDL_PeepEvents`. AppKit sends pointer, keyboard, text and native UI callbacks on that same thread. [Workspace.mm](../../../src/keysui/Workspace.mm) |
| `PianoRollView` | Uses the shared C++ interval index, transforms, grid, hit and marquee queries. A selected MIDI revision is projected using its instance offset and length. The view maintains stable `NoteId` selection, prunes vanished IDs on revisions, and clears selection on clip or document epoch changes. ID selection and hit-testing remain independent of the native renderer. [PianoRollView.cpp](../../../src/keysui/PianoRollView.cpp) · [Shared model](../../../experiments/keysui-viewport/ViewportModel.h) |
| `Composition` and `MidiEditService` | Own document, edit history, chooser, persistence, preview and the selected instrument. `workspaceSnapshot` supplies an immutable revision and typed selection context. Quantize enters the existing `execute(QuantizeSelectedMidiNotes)` path with clip ID, expected content revision, project epoch and selected IDs. Undo, redo, selection, clipboard, save/open, Preview, Stop and Instrument share the existing validated request path. Native callers omit the WebView state response. [MidiWorkspace.h](../../../src/application/MidiWorkspace.h) · [Composition.cpp](../../../src/Composition.cpp) |
| `CompositionPreview`, `DeviceRender`, `CompositionHosted` | Preview prepares and attaches through the existing owner and retains the existing built-in renderer and hosted instrument routes. UI reads the actual preview clock through `workspacePlayback` and applies the clip offset. The JUCE floating editor owns editor lifetime under the current track instance. Device, scheduling, render-plan and plugin scanner boundaries follow the existing production paths. [CompositionPreview.h](../../../src/CompositionPreview.h) · [DeviceRender.h](../../../src/DeviceRender.h) · [CompositionHosted.cpp](../../../src/CompositionHosted.cpp) |

AppKit owns button roles, focus and a native numeric Grid field. The roll exposes its name, keyboard hints and selected count through AppKit accessibility. **Q** quantizes selected notes using the React defaults of 240 ticks, 100% strength and zero swing. The Grid field changes the straight grid. **N** selects an adjacent visible note and **Option+N** extends selection. Arrow keys scroll, **+/−** zoom, command-scroll anchors zoom to the pointer, and **Space** toggles preview from the roll. AppKit owns text-field shortcuts and clipboard handling while the field edits. The roll sends the existing MIDI copy/paste commands and supports Shift/Command multi-selection, anchored scroll/zoom, mouse marquee, Escape and focus-loss cancellation. Swing and strength controls remain in the existing React tools.

The renderer reuses the Keys-owned SDL GPU implementation from the Phase 04B experiment, including the pin and atlas. The C++ view and shared scene are from this repository. SoundCraft remains a research reference and the Phase 04F port adds no SoundCraft source. The GPU keeps base, highlight and dynamic buffers separate. Playhead updates reuse stable note geometry, and a stopped clean window does not submit more frames. If the drawable is unavailable, the invalidation stays pending. GPU submission uses `SDL_AcquireGPUSwapchainTexture`; acquisition can still wait for vsync. Constructor failure activates the React fallback, and a runtime renderer exception defers the same handoff on the message thread. The workspace detaches the AppKit controls, releases telemetry fences and drains the GPU before destroying the SDL window. The owner keeps the document and its dirty state. React handoff stops preview, restores bridge publishing and uses that document. Application quit uses the existing dirty prompts and the existing owner shutdown path. [Shared SDL renderer](../../../experiments/keysui-viewport/sdl/GpuRenderer.cpp) · [SDL acquisition contract](https://wiki.libsdl.org/SDL3/SDL_AcquireGPUSwapchainTexture)

## Build and launch

From the repository root on macOS, with the existing frontend prerequisites and JUCE toolchain:

```sh
cmake -S . -B /tmp/keys-04f-release -DCMAKE_BUILD_TYPE=Release \
  -DKEYS_BUILD_KEYSUI=ON -DKEYS_WEB_UI=ON -DKEYS_PLUGIN_HOSTING=ON \
  -DKEYS_BUILD_PROJECT_TESTS=ON -DKEYS_BUILD_ENGINE_TESTS=ON \
  -DKEYS_BUILD_MIDI_EDIT_TESTS=ON -DKEYS_BUILD_SCHEDULER_TESTS=ON \
  -DKEYS_BUILD_PLUGIN_TESTS=ON
cmake --build /tmp/keys-04f-release --parallel 6
ctest --test-dir /tmp/keys-04f-release --output-on-failure
npm --prefix frontend test

app='/tmp/keys-04f-release/MidiArranger_artefacts/Release/MIDI Arranger.app'
"$app/Contents/MacOS/MIDI Arranger" --keysui \
  "--keys-project=/absolute/path/to/a/disposable copy.keysproject"
```

Omit `--keys-project` to open from the native file chooser. Launch with no flags for React, or with `--native-ui` for legacy JUCE. The build option is default OFF, requires the macOS desktop target and `KEYS_WEB_UI=ON`, and leaves additional viewport experiment executables off by default. A native-only control configuration builds with `KEYS_BUILD_KEYSUI=OFF`, `KEYS_WEB_UI=OFF` and `KEYS_PLUGIN_HOSTING=OFF`. Use separate temporary directories for build variants and disposable project copies.

`cmake/KeysSDL.cmake` fetches the official SDL 3.4.22 release tarball and validates SHA-256 `60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427`. The optional target links SDL statically, creates a Metal GPU device, initializes the SDL video subsystem and packages the unmodified zlib license as `Contents/Resources/SDL-LICENSE.txt`. Phase 04F reused an independently hash-checked local copy. JUCE remains pinned at 8.0.12. A disposable bundle copy passed local ad hoc deep/strict verification after signing. Production distribution signing and installer qualification remain open. [SDL declaration](../../../cmake/KeysSDL.cmake) · [SDL release](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22) · [Pin and packaging](../../../CMakeLists.txt)

## Verification and desktop evidence

| Check | Result and scope |
|---|---|
| Release builds | Opt-in macOS with plugin hosting and fallback built. CTest passed 9/9, including `KeysHostedProjectTests` and `KeysUIViewportTests`. With the option off, embedded-UI CTest passed 8/8 and the native-only app built. Maintained frontend tests passed 4/4. |
| Native contracts | Hosted-project tests cover snapshot/revision/epoch, stable IDs, typed quantize, undo/redo, simulated device preview and valid clock readback, Stop, save/reopen and shared fallback state. The viewport suite and projected live-revision test cover transformations, overlapping hits, marquee, anchored zoom and selection refresh. |
| ASan/UBSan | Debug `MidiArranger`, `KeysHostedProjectTests` and `KeysUIViewportTests` built with `-fsanitize=address,undefined -fno-omit-frame-pointer` in C++ and Objective-C++. Focused CTest passed 2/2. The 450-step native dense preview replay completed and shut down with no reported diagnostics. The hosted VST3 fixture and Apple DLS AU lifecycle trials passed under Release and the instrumented host. `ASAN_OPTIONS=detect_leaks=0` and `UBSAN_OPTIONS=halt_on_error=1` were used. SDL C/Objective-C, the fixture binary and system AU were outside instrumentation. The original Phase 04B sanitizer crash remains undiagnosed. |
| Native desktop | Opened a disposable MIDI Project through the chooser and relaunched using an absolute path with spaces. Observed real notes and track/clip names, single and multi-selection, in-grid marquee, resize, scroll/zoom, Q Quantize, Undo/Redo, text entry, command-copy/paste and Save. The resized-window drag extending past the left edge selected all four expected IDs. Actual preview advanced and looped with the built-in instrument route, and Stop cleared active playback. Dirty quit showed the existing prompt. Cancel restored the native workspace and Discard exited without overwriting the saved disposable file. |
| Existing frontend | React UI reopened the same saved Composition through the toolbar handoff. The MIDI Project showed the same project name, track and clip. A fresh launch of the disabled embedded build also opened the default React Arranger and then its MIDI Project. Both workspaces use the unchanged project reader and writer. |
| Floating editor | `KeysHostedProjectTests --keysui-vst3 "/absolute/path/KeysUI Editor Fixture.vst3"` and `--keysui-apple-au` used the production `Composition` and editor owner with a known local fixture descriptor and the real JUCE format loader. Both opened, hid, reopened and retired the JUCE editor on project replacement. The system AU emitted Apple framework duplicate-class warnings in both variants. The local desktop project had no catalogued instrument, so the native Instrument button and cross-window keyboard/pointer focus still need hands-on qualification with an existing instrument project. No catalog update or vendor-library scan was required. |
| Remaining device and platform evidence | Built-in-device initialization, native callback readback and visual position were observed. Acoustic output, drift/glitch listening, underruns, external MIDI and physical input-to-display timing remain open. Roll semantics, keyboard shortcuts and focused text entry have local coverage. VoiceOver, live IME, real display-scale transfer, direct plugin-editor embedding and representative installed-vendor editors remain open. Windows and Linux need separate qualification. |

Recreate the optional VST3 fixture with the experimental `KEYS_BUILD_UI_VIEWPORT_SDL=ON` and `KEYS_BUILD_UI_SDL_QUALIFICATION=ON` options and the `KeysUIEditorFixture_VST3` target. Use separate configuration directories for the product and experimental targets. [Fixture source and workflow](keysui-backend-qualification.md) · [Test source](../../../tests/HostedProjectTests.cpp)

## Production performance screen

Release on MacBook Air M5, arm64 macOS 26.6 (25G72), built-in 60 Hz display, 2× backing density, CMake 3.31.10 and Node v24.22.0. Versioned disposable MIDI Project files use generated note arrangements on the real project schema and preview path. Replays were two launches per fixture with 90 steps each for scroll, anchored zoom, hit selection, marquee and playhead. Each launches the existing preview against the built-in audio device. `--keysui-replay` exercises the same view operations with a supplied `.keysproject`; `--keysui-metrics` logs interactive samples. The optional `--keysui-capture=/absolute/path.bmp` adds a diagnostic GPU readback and is kept out of timed runs. Captures show the GPU roll, ruler, pitch keys and overlay. AppKit controls are visible in the desktop observation.

| Fixture | Scroll p50 / p95 ms | Zoom p95 ms | Select p95 ms | Marquee p95 ms | Playhead p95 ms |
|---|---:|---:|---:|---:|---:|
| 4,096 notes | 0.364 / 0.473 | 0.451 | 0.426 | 0.409 | 0.353 |
| 8,192 notes in 16 beats | 0.640 / 0.789 | 0.742 | 0.477 | 0.599 | 0.338 |
| 65,536 notes | 0.354 / 0.462 | 0.461 | 0.395 | 0.402 | 0.350 |
| 262,144 indexed notes | 0.389 / 0.541 | 0.501 | 0.397 | 0.410 | 0.352 |

- Each cell represents 180 in-process samples beginning at the replay operation and ending at CPU submit return. Dense acquire p95 was 0.118 ms. The measured endpoints are inside the 16.67 ms work budget. The Phase 04C historical synthetic SDL and AppKit trials had dense scroll p95 of 10.37 ms and 0.67 ms respectively. Production uses the non-waiting acquisition API, a different replay cadence and actual project preview. The figures provide context with those differences. The 33.4 ms presentation gate still needs presentation data. Dense submit-to-observed-fence p50/p95 was 16.94/20.11 ms at timer polling cadence. Neither software marker measures display timing. [Historical comparison](keysui-backend-qualification.md#consolidated-measurements)
- Two dense runs recorded app initialization of 93–94 ms and workspace construction to first returned submit of 144 ms each. Across all eight replays, those intervals were 93–772 ms and 144–234 ms (rounded). The first interval includes project loading, and the second overlaps initialization. There is no process-to-present timestamp. The original SDL control measured 86.01 ms median from experiment startup to first return, without the production owner or project loading. [Historical startup methodology](appkit-metal-viewport.md#screening-results)
- Stopped dense project RSS was 101.52–101.55 MiB and average CPU ranged from 1.16–1.33% of one core in two adjacent six-second windows. Exactly one startup frame plus orderly shutdown were logged during the idle run. The historical isolated SDL run used 86.97 MiB and rounded to 0.00% CPU at its sampler resolution. Production includes the existing application owner and the timer for native events and preview readback. [Historical footprint](keysui-backend-qualification.md#consolidated-measurements)
- All eight runs completed 450 steps, stopped preview and exited, with zero deferred acquisitions reported. Playhead submissions uploaded the small dynamic overlay only, around 3.2 KiB per frame. During interaction the built-in device reported 48 kHz and 512 frames (10.67 ms callback period). For the dense fixture, 60 timed reads of JUCE's smoothed callback load gave 0.058% median and 0.072% p95 of callback period. The largest fixture gave 0.536% and 0.562%. These are sampled averages during active preview and characterize UI coexistence. Per-callback execution tail, xrun counters and acoustic acceptance need separate instrumentation and observation.

Phase 04F selected logs, disposable seed, replay and analysis scripts, and framebuffer PNGs are in `/private/tmp/keys-phase04f.EyVUIaLu/phase-04f-evidence.zip`. Use disposable copies for future live acceptance. [Next migration slice](../13-NEXT-STEPS.md)

## Working-tree preservation

The phase started and ended on `handoff/keys-stage5-complete` at `1503e47062eac429e1483455b34fbda3239378d8` with an empty index. Hash checks preserved all 111 out-of-scope dirty files. Phase 04F updated 24 previously dirty files in scope and added eight files. The working tree contains prior uncommitted phase work. The phase used disposable project copies and left commits and pushes to the owner.
