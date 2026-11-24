# Live Arranger multitrack parts · Stage 4

## Workflow and ownership

MIDI Project clips can be added to any section or explicitly replace a selected Part ID. The review shows source instrument, clip and section durations, truncation, and the default one-shot, authored-pitch policy. Instrumentless or external-MIDI tracks can use a built-in local sound. Native validation checks the project epoch and revision, track, clip revision, style generation, section and explicit replacement confirmation. Project preset capture quiesces audition and copies the selected instrument's state. A missing processor can still supply its saved bytes.

The Arranger inspector uses section-local part identities. It exposes readiness, gain, pan, mute, solo, one-shot/repeat, chord following and source root, native editor, targeted retry, replacement, removal, and one bounded undo/redo transaction. Replacement preserves destination order, ID and mix. Structural edits require stopped playback. Editor open/close uses the existing message-thread ownership. Unchanged hosted slots with the same preset and device configuration can retain their processor and editor across stopped edits.

Mix updates publish precomputed gains and flags atomically per route. The prepared mixer consumes bounded dense trims at chunk boundaries. Muting sends note cleanup before skipping a route. Unmute resumes at the current position without note chase. Gain and pan changes are chunk-quantized and do not add a new smoothing ramp. The arranger clock and device callback are shared with Stage 3. The original direct-sum renderer remains available. The inspector fetches status on section or style changes and polls at a limited cadence while playing or waiting for plugins.

Style saves use the existing atomic schema-3 writer, separated from Project saves. The ordinary bar-grid bridge sends legacy timeline data without serializing plugin state into React. Older style files remain readable. Pending loads inhibit enhanced transport. Missing, incompatible and failed routes stay visible and silent. The inspector offers explicit legacy Drums/Bass playback.

## Verification

- Release CTest 8/8 and ASan/UBSan CTest 8/8. Embedded and native-only macOS Release builds, TypeScript, Vite and Git whitespace checks passed.
- The native Composition fixture checks MIDI/preset copying, stale project revision and stale track rejection. Existing model fixtures cover add, replacement, removal, shared legacy bars, separate same-class presets, state bounds, and failed save. The render fixture verifies mute cleanup, independent route continuation, solo, pan, gain and allocation instrumentation across 44.1/48 kHz and 128/256/512 frames.
- Desktop smoke test created a Drums track and two-bar clip, reviewed the one-bar Main A truncation warning, added the clip and observed the success message and enabled undo. This exercised a default-gate launch and an empty test clip. The full gated, audible four-part workflow and native editor interactions remain for desktop acceptance.
- Simulated device with installed TyrellN6 VST3, Diva AU, added built-in Drums and Bass. Muted the legacy lanes, captured and saved style state, reopened in a fresh owner without the source project or a rescan, rendered nonzero output in isolated note windows for both hosted parts at all six settings. Physical-device deadlines, underruns, audible confirmation, actual device switching, and a pair of real same-class plugins with different presets remain unverified.

## Performance

macOS 26.6 arm64, Release, simulated JUCE device. Each run rendered roughly three seconds offline through the mixed style. Callback figures include both host and vendor cost. CPU is process CPU divided by rendered audio duration, not a physical playback CPU measurement. RSS below is cumulative process peak. The harness did not time vendor processing separately or track sustained RSS.

| Sample rate / frames | p50 / p95 / p99 / max (µs) | CPU equiv. | Peak RSS MiB | Simulated deadline misses |
|---|---:|---:|---:|---:|
| 44,100 / 128 | 65.50 / 68.88 / 72.17 / 134.71 | 1.85% | 118.31 | 0 |
| 44,100 / 256 | 130.58 / 135.71 / 140.96 / 146.83 | 1.82% | 118.41 | 0 |
| 44,100 / 512 | 258.96 / 267.92 / 271.29 / 277.67 | 1.81% | 118.55 | 0 |
| 48,000 / 128 | 65.67 / 68.79 / 70.96 / 111.75 | 2.01% | 118.61 | 0 |
| 48,000 / 256 | 129.92 / 134.75 / 137.46 / 176.38 | 1.97% | 118.64 | 0 |
| 48,000 / 512 | 259.17 / 267.42 / 272.33 / 322.67 | 1.96% | 118.70 | 0 |

Separately, the 48 kHz / 256-frame fixture with two mock instruments measured 3.96 µs total p50, 3.92 µs mean host residual and 0.05 µs mean fixture cost. This workload cannot be used to subtract a real plugin's cost or qualify maximum part counts.

## Build and manual acceptance

From the repository root, with CMake and Node available, quit any running Keys instance before launching the gated build.

```sh
cmake -S . -B build-stage4 -DCMAKE_BUILD_TYPE=Release -DKEYS_WEB_UI=ON -DKEYS_PLUGIN_HOSTING=ON
cmake --build build-stage4 --parallel
ctest --test-dir build-stage4 --output-on-failure
open "build-stage4/MidiArranger_artefacts/Release/MIDI Arranger.app" --args --arranger-parts
```

- Draw clips on Drums, Bass, TyrellN6 VST3 and Diva AU tracks. Use **Assign to Arranger → Main A → Review assignment → Add Part** for each.
- Play Main A and verify synchronized output. Open and close both native editors during playback. Change gain, pan, mute and solo. Confirm Fill returns to Main A and repeat at a different tempo.
- Stop, replace only Diva, then remove a part and exercise undo/redo. Save Style, quit and reopen the style without opening or saving the Project or rescanning plugins.
- Repeat with two instances of one real plugin using different presets. Exercise unavailable-plugin retry, explicit legacy recovery, audio-device changes, legacy styles, and ordinary Project audition. Profile real-device callback deadlines and underruns before removing the gate.

Files include the React assignment and inspector components, their styles and bridge types, native Composition/Main bridge handling, style instrument ownership, AudioEngine/Arranger renderer and the two fixture suites.
