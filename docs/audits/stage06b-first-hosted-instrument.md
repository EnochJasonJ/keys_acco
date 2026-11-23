# Stage 6B — First hosted instrument

Stage 6A was checkpointed on `handoff/keys-stage5-complete` at `a630c0e4f27e257637a5787839441f1547554d15`. Its six Release and six ASan/UBSan CTest suites passed before the checkpoint. The final verification covers the Stage 6B checkpoint scope.

## Architecture and changed files

| Files | Responsibility |
| --- | --- |
| `CMakeLists.txt`, `src/Main.cpp` | Build the hosted composition controller in the embedded frontend configuration and expose the existing native catalogue to it. |
| `src/Composition.cpp`, `src/Composition.h`, `src/CompositionHosted.cpp` | Own the selected track’s single prepared instrument, asynchronous load status, editor, and save/restore coordination. |
| `src/CompositionPreview.h`, `src/DeviceRender.h`, `src/plugins/HostedInstrument.h` | Borrow the instrument for the existing clip preview, carry the device configuration, and render into prepared scratch through the single existing device callback. |
| `src/plugins/PluginRegistry.{h,cpp}`, `src/plugins/PluginLifecycle.{h,cpp}` | Look up scanned instruments and create and prepare a mono/stereo instrument on the control path. |
| `src/project/ProjectDocument.h`, `src/project/ProjectFile.cpp` | Persist identity, display metadata, built-in fallback role, bypass and existing opaque state references. |
| `frontend/src/CompositionView.tsx`, `frontend/src/PluginBrowser.tsx`, `frontend/src/compositionBridge.ts` | Choose an instrument from the existing browser and expose loading, failure, editor, and built-in fallback controls. |
| `tests/PluginLifecycleTests.cpp`, `tests/ProjectTests.cpp` | Exercise deterministic MIDI/audio behavior and project serialization. |

The native catalogue resolves only entries classified as instruments. The controller validates the resulting processor and supported output layout. Async completion checks the request generation, controller lifetime, selected slot, device configuration and application state before publishing. Replacement requires stopped preview. Failed loads preserve the previous assignment. After preview detaches, the control path can send note cleanup, release resources and destroy the processor. Detachment through `DeviceRender` waits for an in-flight render to finish using JUCE's existing device callback synchronization. Keys adds no mutex inside preview processing and registers no additional device callback. The controller destroys the native editor before retiring its processor.

## MIDI and audio

The existing clip revision player supplies MIDI events and sample offsets. Preview forwards note pitch, channel and velocity to the hosted processor, tracks overlapping held notes, and cleans up at the loop seam before the next attack. Stop detaches before flushing held notes and resetting the processor. Audio is rendered into prepared mono or stereo scratch, mixed with track gain/mute and duplicated across output channels for mono. Blocks larger than the preparation size are processed in chunks. Device restart stops the active preview. The next start requires a compatible prepared configuration. The built-in path is used when explicitly selected or when a saved instrument cannot be restored. Live Arranger continues through its existing built-in render path.

Keys sizes scratch and the MIDI buffer before publication. Plugin code can allocate, alter MIDI data, block, or crash. C++ processing exceptions can be caught and the affected output silenced. In-process rendering cannot contain native crashes or hangs. The device-level JUCE synchronization remains present.

## UI, editor and persistence

Choose **Instrument** on the selected MIDI Project track, select an instrument, then wait for native readiness. **Open Editor** opens a separate JUCE window, with a generic parameter view available when a custom editor cannot be created. Closing the window hides it for reopening during the current processor lifetime. The first open requires stopped preview. **Use built-in** changes playback while retaining the hosted assignment.

The project uses its existing schema version and plugin state table. Optional slot fields carry display metadata and the built-in preview role. Existing projects with those fields absent remain readable. The controller captures state off the callback after detachment, caps each captured state at 4 MiB, and retains the existing project document limit. An unavailable plugin retains its identity and opaque state. Restore reports failure and the project can continue with built-in preview. Live Arranger style files are independent of this assignment.

## Automated verification

The Release and ASan/UBSan runs covered all six CTest suites: scheduler, project, engine, MIDI edit, plugin scanner and plugin lifecycle. All six passed in each configuration. The macOS embedded Release build, native-only Release build, frontend TypeScript check and Vite production build succeeded. The native-only build retains its existing fallback interface. The hosted composition controls are in the embedded frontend.

The deterministic processor tests cover sample offsets, pitch/channel/velocity, mono output on both device channels, variable blocks, loop cleanup ordering, stale generation note-off suppression, explicit stop cleanup and preparation configuration. Project tests cover identity/display metadata and opaque state round-trip in the absence of a resolved plugin. The instrument's native editor and actual state restoration were checked on the desktop. The sanitizer run exercises the test targets and fixtures. The linked desktop application and third-party binaries were not sanitizer-instrumented for the manual run.

## Desktop acceptance and device measurements

On an Apple M5 Mac with macOS 26.6, an isolated desktop build loaded u-he TyrellN6 3.0.0 as both an arm64 VST3 and an AU. Both native editors opened and closed. A mouse-drawn four-note, two-bar MIDI clip reached both instruments. For VST3, the Chorus parameter was turned on, the project saved, the application quit and restarted, and the reopened project showed the restored track and editor setting. The restored VST3 and built-in Bass fallback both produced output. The AU was selected while stopped and played the same clip. Live Arranger transport was checked separately. The user independently confirmed audible VST3 output. A follow-up saved the AU assignment to a separate project, quit and relaunched Keys, opened that project, played the restored AU, and closed and reopened its native editor. AU parameter changes were not independently compared and AU listening or physical loopback was unavailable.

A temporary probe in a separate desktop build measured preview processing on the default macOS output at **44.1 kHz, 512 frames**, with the same clip. It timed the preview routine and the JUCE plugin processing call separately and observed peak PCM in device-route buffers. Times are microseconds. The probe was excluded from repository changes.

| Route | Blocks | p50 | p95 | p99 | Max | Plugin call p95 | Peak PCM | Preview blocks over 11.61 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Built-in Bass | 46 | 10.50 | 17.21 | 18.08 | 18.38 | — | 0.134 | 0 |
| TyrellN6 VST3 | 635 | 431.38 | 1380.00 | 1629.00 | 1650.38 | 1375.50 | 0.208 | 0 |
| TyrellN6 VST3 after reopen | 47 | 393.04 | 903.08 | 910.46 | 915.96 | 892.71 | 0.150 | 0 |
| TyrellN6 AU | 1070 | 328.17 | 1256.12 | 1499.12 | 1551.96 | 1252.67 | 0.173 | 0 |
| TyrellN6 AU after reopen | 691 | 311.58 | 849.79 | 1511.29 | 1539.54 | 839.67 | 0.140 | 0 |

These timings exclude the outer JUCE/Core Audio callback. They do not establish backend underruns or whole-process CPU and memory. The 48 kHz runs, 128/256-frame runs, physical device switching, sustained soak and independent acoustic verification remain open. The desktop probe preceded the final control-path validation and transactional preparation adjustments. The final Release run covers those adjustments.

## Readiness for Stage 6C

The selected-track hosted preview is implemented, with real VST3 and AU processing and a verified VST3 project-state round-trip. Stage 6C remains gated on approval and broader device and lifecycle verification. Single-clip preview and one prepared instrument are the scope of this milestone.

## Final stabilization and regression rerun

The hosted start now checks the scheduler's sample rate against the attachment-time device rate as well as the prepared instance configuration. The test fixture exercises overflow cleanup, silence and rejection of an oversized block. The normal built-in and hosted branches remain mutually exclusive. The JUCE callback lock is the retirement fence. Callback work cannot destroy the processor or its editor. Keys preallocates host MIDI and audio storage and bounds input by the clip player's 1,024-event block and the held-note ledger. Vendor mutation and allocation through JUCE's MIDI buffer remain outside the host's guarantees.

Release and ASan/UBSan each passed all six CTest suites again. Embedded and native-only macOS Release builds passed. The standalone TypeScript/Vite command passed with the JUCE frontend path supplied, as in CMake. Missing state was verified through the project and lifecycle fixtures.

Both project sizing benchmarks, the legacy and 0/2/8/32-track engine benchmarks in both modes, and the MIDI editing benchmark completed. At 48 kHz/256 frames, the headless active legacy mean/p95/p99/max was 7.13/9.17/11.12/20.58 µs, 0.388% process CPU and 8.69 MiB peak RSS, with zero render overruns or scheduled misses. The idle two-track case recorded two scheduled misses and zero render overruns. Engine plus clip player measured 1.417 µs p95 and 9.750 µs max, with 15.42 MiB peak RSS after edits and freeze. These CPU and RSS figures refer to headless fixtures. Matched physical-device host CPU, memory and hardware underrun counts remain unmeasured.
