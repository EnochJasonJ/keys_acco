# Audio, launch timing and real-time ownership

**VERIFIED (source)** unless tagged otherwise. [Testing and benchmarks](06-TESTING-AND-BENCHMARKS.md) qualifies the timing and allocation evidence.

## Legacy device path

`MidiInput::handleIncomingMidiMessage` receives JUCE MIDI, records a raw `MidiEvent`, updates `LiveControls`, and feeds the monitor. `ChordDetector` tracks held notes by channel and pitch class. It publishes chord IDs as quality × 12 + pitch-class root. Tempo and transport flags are read by `Arranger::audioDeviceIOCallbackWithContext`. The callback keeps beat phase across tempo changes, advances eight steps per 4/4 bar, and renders built-in accompaniment from step masks and prepared recorded events.

`Arranger::beginBar` consumes queued transitions, switches selected Main variations at a downbeat, and plays Intro/Break/Ending according to the assigned ranges. Immediate Fill is consumed at a callback boundary while playing and outside Ending. It enters the Fill range at the current step/phase and skips earlier events in that bar. Ending stops at its final bar. This is the existing user-facing arranger, separate from the hybrid scheduler prototype.

`MainView::startRecording` attaches a prepared take when input is selected and transport is stopped. The callback produces an accented one-bar count-in and publishes the actual recording start epoch at the following downbeat. On macOS it uses the JUCE host timestamp when supplied, with a clock/latency fallback. The message thread drains MIDI into `MidiTake`, which ignores events before the epoch. `finishRecording` applies a successful take to the armed lane/range, updates views, and reloads a prepared timeline. See [Project and MIDI](04-PROJECT-AND-MIDI.md).

## Hybrid launch prototype

- `src/session/MusicalClock.h`: 960 ticks/beat, 3,840 ticks/bar, fixed tempo and meter; samples-to-ticks floors and bar-to-sample mapping rounds up to the first eligible sample. Accepted configuration: 8,000–384,000 Hz and 40–240 BPM.
- `src/session/LaunchScheduler.*`: fixed arrays for two tracks, two scenes and up to eight clips. Project-local IDs are distinct from the typed IDs in the project namespace. Resolve parent slots before launching. An unassigned slot blocks a full scene. Start commits at sample zero; advance treats blocks as half-open intervals and returns the boundary offset inside the block.
- Actions: `PlayClip` selects a source and anchor; scene `Continue` retains the prior base; scene `Stop` clears it; scene `Inherit` resolves a parent slot. A track play/stop is an override; track inherit clears it and resumes the advancing base. Track continue leaves the source unchanged.
- Pending requests are bounded (maximum four), with a 32-result history. A newer command for the same destination supersedes the older one. A scene at a boundary wins and clears overrides. Clear-all supersedes older same-boundary track requests while allowing later ones. Stop cancels pending work without a queue slot. A caller can distinguish cancellation, already executed/too late, superseded and unknown.
- `tests/ProjectSchedulerFixture.*` adapts a valid two-MIDI-track project and two selected bar-quantized Main scenes. Unsupported cases are refused rather than widened to arbitrary projects.
- `src/engine/SessionHandoff.h` turns changed effective sources into `replaceClip` timed events. Track IDs survive source changes. The handoff gives a source activation a fresh generation even on return from an override to the same underlying clip. Its caller supplies corresponding note events. The only current caller found is the test in `tests/EngineTests.cpp`. Neither this adapter nor `LaunchScheduler` drives production.

## Render plan and engine

`TrackEdits` validates/project-applies track create, duplicate, erase and reorder off the callback. Duplicate creates fresh track, placement and plugin-slot IDs and copies scene/placement references to shared instances. A duplicate starts disarmed. Erase removes associated placements and slots, preserving the library. Reorder changes display order without changing IDs. The composition controller calls only create directly.

`RenderPlan::prepare(document, options)` validates the project, resolves input/output port names to supplied stable `MidiPort` IDs, computes upstream-first bus order, derives mute/solo and gain/pan, prepares oscillator coefficients and allocates per-bus scratch and delay paths. Limits: 32 tracks, 16 buses, 1,024-frame processing blocks, up to 32 input channels and 8,192 samples of plan latency. Gains above 16 are refused by the render layer. An audible track depends on its own flags and upstream-to-master bus flags. Mono/stereo gain laws, monitoring and stable-ID gain ramps live in `src/engine/RenderPlan.cpp` and `src/engine/AudioEngine.cpp`.

`LatencyPlan` uses explicit test latency declarations. At each bus, short paths are delayed to the longest arrival, intrinsic bus latency is added, and cumulative latency propagates toward master. Test declarations are not measurements of physical interfaces or plugins. Swapping plans resets prepared delay-buffer history. Hosted slots and inserts do not host processors.

```mermaid
sequenceDiagram
  participant C as Control producer
  participant Q as Bounded exchange
  participant R as Audio callback
  C->>C: Validate, allocate scratch, prepare plan
  C->>Q: publish ownership if pending slot is free
  R->>Q: adopt at block start when retirement slot is free
  R->>R: Match runtime by track ID and release invalidated voices
  R->>Q: Return previous plan to retired slot
  C->>Q: collectRetired and destroy on control side
  R->>R: Apply stop or ingest events, mix and emit meter
```

A failed `publish` leaves ownership with the caller. The callback preserves compatible voice and ramp state by stable track/bus ID. The public ownership contract is one callback owner for `process` and one control owner for publish, post, collect and read operations. To shut down an external-output instance, request stop, render a final block, drain MIDI, then disconnect and destroy after both sides have stopped.

### Callback order and note ownership

1. Adopt if possible. Observe stop. Clear output buffers and validate frame/count/order constraints.
2. Drain bounded commands at the block start, then split rendering at ascending timed event offsets. Input/output spans must not alias. Same-frame events execute in caller order.
3. Apply route, monitoring, audibility and generation checks. Mix internal voices or monitored input to track output buses, upstream to master. Report peak/held-note meter frames through a best-effort FIFO.
4. `replaceClip` invalidates the old clip generation, releases its owned voices, then enables new generation note events. Live notes match channel/source pitch and use oldest matching ownership. Clip notes match generation and note token. Drum pitch stays fixed. Chord-enabled routes compute emitted pitch at note-on and store it for note-off; the off does not recalculate against the newest chord.
5. External wire ownership is keyed by port/channel/emitted pitch. Shared notes coalesce to the first on and last off. A per-wire release slot is reserved before taking a new wire. No channel-wide all-notes-off command is required.

The engine has 32 voice slots per track, 256 wire slots, 256 queued commands, 1,024 timed events, 512 external output slots and 8 meter frames. Queue/voice/wire exhaustion requests safe stop where coded. Invalid blocks/events stop and report an explicit result. `requestStop` bypasses the command queue. Stop clears voices, clip generations and delay history. The engine does not deliver the external queue to hardware itself.

## Production composition preview

`Composition::play` checks stopped legacy transport, an editable clip and a built-in instrument, opens default output, and creates `CompositionPreview` with device rate and current legacy BPM sampled at launch. It prepares one track and one master bus rather than the entire project graph. The callback chunks device blocks for the engine, asks `MidiRevisionPlayer` for timed events, mixes output, updates atomic position, and silences preview on conflicting legacy transport/recording.

`PreparedMidiClip::prepare` compiles trimmed note events off-thread. `MidiRevisionPlayer::publish` accepts bounded prepared ownership, supersedes pending candidates, and keeps retirement on the control side. Start uses the latest prepared revision. A loop adopts at its next musical boundary. A playing one-shot defers adoption until relaunch. Source releases precede same-sample onsets. Per-block output reserves room for a source release when the event buffer would overflow. `Composition::tick` reclaims and publishes playhead ticks. See [Project and MIDI](04-PROJECT-AND-MIDI.md).

**VERIFIED (source)** The experimental callback code uses fixed event/voice queues and prepared buffers with no explicit heap building, file I/O, plugin processing or browser calls in the observed callback paths. **VERIFIED (execution)** CTest allocation guards passed on the exercised paths only. **UNKNOWN** general hardware timing, sustained multi-device routing, plugin callback behavior and glitch-free live reconfiguration.
