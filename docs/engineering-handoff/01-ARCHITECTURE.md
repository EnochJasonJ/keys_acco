# Architecture and runtime ownership

**VERIFIED (source)** throughout this page unless explicitly tagged otherwise. See [Tests](06-TESTING-AND-BENCHMARKS.md) for execution evidence.

```mermaid
flowchart LR
  UI["Native JUCE MainView"]
  Web["React WebBrowserComponent"]
  UI --- Web
  Web -- "legacy commands" --> Style["MainView / StyleTimeline"]
  UI --> Style
  MIDI["Selected JUCE MIDI input"] --> Live["LiveControls / ChordDetector"]
  MIDI --> Monitor["Monitor and MidiTake drain"]
  Style --> Legacy["Arranger"]
  Live --> Legacy
  Legacy --> Device["JUCE AudioDeviceManager"]
  Web -- "composition actions" --> Doc["Composition / ProjectDocument"]
  Doc --> Files["ProjectFile and MidiEditService"]
  Doc -- "selected clip only" --> Preview["CompositionPreview"]
  Preview --> Device
  Headless["LaunchScheduler / SessionHandoff"] -. "test fixtures" .-> Engine["AudioEngine"]
  Preview --> Engine
```

## Process lifetime

`src/Main.cpp` defines `ArrangerApplication`, `MainWindow`, and `MainView`. The app disallows multiple instances and owns one window. The window owns the view, starts React on Web-enabled builds unless passed `--native-ui`, and routes close to JUCE quit. The view owns the device manager, `LiveControls`, the legacy `Arranger`, MIDI input, settings, native components, and (when enabled) `WebTransport` and `Composition`. `setWebTransportEnabled` hides/restores the legacy controls, destroys the browser on switch, and stops preview before disengaging it. MIDI Setup is a native view. The composition document belongs to the enclosing view and survives browser toggling within the same process.

`ensureAudio` opens the default output (zero inputs, two outputs) lazily and attaches `Arranger`. A legacy style data replacement detaches the callback, rebuilds the timeline, then reattaches it. On destruction, the view stops timers, stops preview and destroys browser, disconnects MIDI/device listeners, removes the arranger callback, and closes audio. `Composition` owns its async chooser and checks a lifetime token in the completion. Read [Known issues](07-KNOWN-ISSUES.md) for dirty-quit behavior.

## Threads and boundaries

| Owner | Owns or performs | Interface crossing |
|---|---|---|
| JUCE message thread | MainView, file dialogs, property settings, style changes, project edits/validation, render preparation and retirement, native functions, snapshot serialization | Atomic commands and status, fixed FIFOs, prepared render/revision objects |
| JUCE MIDI input callback | Raw incoming messages, physical key state and chord recognition, matching MIDI transport/learn state | `LiveControls` atomic values and bounded monitor queue. UI timer drains for display and take capture |
| Legacy audio callback | Sample clock, section transitions, built-in synth, metronome, recording epoch/stop and playhead | Reads commands and prepared style. Reports sample-domain positions and timing via atomics |
| Preview audio callback | Chunks output, schedules prepared clip events, runs `AudioEngine::process` | Control publishes prepared clips. Callback owner retires them. A separate 30 Hz composition timer reclaims and emits playhead ticks only during preview |
| WKWebView/browser JS | React view, selection, tool/grid state, viewport canvas and gesture previews | Asynchronous `keysRequest(1, payload)`, native events, canonical project state snapshots |

Legacy audio, MIDI input and composition playback use separate state. The preview attaches a distinct callback to the same device manager and checks the legacy transport and recording flags. `Composition::play` rejects preview while those are active. The preview callback silences itself if the legacy path starts, and composition removes it on the control side. Legacy accompaniment stays on `Arranger`.

## Document and scheduler domains

| Domain | Canonical state | Output |
|---|---|---|
| Legacy style | `StyleTimeline` in MainView, `.keysstyle`, `LiveControls` for runtime | Legacy two-lane accompaniment and MIDI takes |
| MIDI Project | `Composition::document`, `ProjectDocument`, schema-1 `.keysproject`; one `MidiEditService` for the open document | Testable immutable revisions, visible editing state and selected-clip preview |
| Hybrid scheduling | Fixed Stage 1 fixture, separate from the composition project and live arranger | `LaunchScheduler::snapshot` and `BlockBoundary`, then test `SessionHandoff` generation events |
| Multitrack rendering primitive | `RenderPlan` from a project and `AudioEngine` runtime indexed by track IDs | Production use is scoped to the preview plan. Multitrack routing, mixer and external queues are exercised by tests |

The renderer consumes note events. Its track/bus graph does not traverse Arrangement, choose Session slots, or load media. `MidiRevisionPlayer` is a fixed-tempo clip player with its own audition clock, separate from `MusicalClock` in the test scheduler.

## Architectural constraints

- Keep device callback work bounded. Persistence, UI, plugin loading and plan building belong on control threads.
- Use the declared single producer/consumer contracts. Multiple producers need a separate control-side fan-in.
- Preserve clip and source identity through UI and audio handoff. Source replacement must release the preceding generation before new note-ons at the same frame.
- React presents canonical data and submits validated commands. Files and device control are native. Playhead events exclude clip data.
- Preserve separate legacy and project formats and mode behavior during future integration. Keep both regression paths.

See [Audio engine](03-AUDIO-ENGINE.md), [Project and MIDI](04-PROJECT-AND-MIDI.md) and [Frontend protocol](05-FRONTEND-AND-BRIDGE.md).
