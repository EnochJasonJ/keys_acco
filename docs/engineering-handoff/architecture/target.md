# Phase 02 · Target architecture and subsystem reconciliation

**Status** Proposed contracts and implementation map, 2026-12-06. [ADR 0001](../adr/0001-keys-next-direction.md) and [ADR 0002](../adr/0002-keys-next-preservation-boundaries.md) record the accepted direction. Phase 02 delivers design artifacts. The inspected runtime and dated execution evidence remain in the [current architecture](../01-ARCHITECTURE.md) and [project state](../12-PROJECT-STATE.md).

## Executive summary

Keep the C++ arranger, document identity system, prepared render and isolated scanner as foundations. Extract app-facing semantics only where both frontends have a real caller. Let the present WebView and a future native workspace call the same typed operations. Keep the production Arranger clock in charge of live sections and its gated parts path, and preserve separate MIDI Project preview and detached scheduling until their respective device integration decisions. Use the selected-note quantize pilot to prove one command path under current playback. Evaluate native UI window/render candidates separately using an audio-free executable.

## Current wiring

Arrows show the principal command/data direction. Reverse readback surfaces are described in the [bridge guide](../05-FRONTEND-AND-BRIDGE.md).

```mermaid
flowchart TB
    React["React / WebView"] --> Bridge["WebTransport / keysRequest v1"]
    Fallback["Legacy JUCE controls"] --> Main["MainView"]
    Bridge --> Main
    Main --> Style["StyleTimeline + LiveControls + legacy file / take"]
    Main --> Comp["Composition: MIDI Project, editor, lifecycle"]
    Comp --> Project["ProjectDocument / MidiEditService / ProjectFile"]
    Comp --> Preview["CompositionPreview"]
    Main --> Host["StyleInstrumentOwner + registry / scan helper"]
    Comp --> Hosted["CompositionHosted + shared plugin lifecycle"]
    Device["JUCE device manager"] --> DR["DeviceRender"]
    DR --> Arranger["Arranger by default"]
    DR --> Parts["ArrangerPartRenderer under flag"]
    DR --> Preview
    Parts -->|authoritative section trace and stems| Arranger
    Detached["Detached: ProjectPlayback + ProjectTimeline / LaunchScheduler"]
```

[Main.cpp](../../../src/Main.cpp) registers one callback. Preview yields when legacy play or Record is active. The part renderer is an alternate gated route, with one authoritative legacy schedule. Detached targets exercise scheduler/render logic in test fixtures. [Build and ownership map](../01-ARCHITECTURE.md)

## Proposed structure

Arrows denote allowed dependencies or point at an interface supplied by the composition root. Each box is a responsibility. Existing files can fulfill multiple responsibilities during migration.

```mermaid
flowchart TB
    Shell["Desktop composition root / lifecycle"] --> Bridge["React bridge adapter"]
    Shell --> Native["KeysUI workspace and DAW widgets"]
    Shell --> Legacy["Legacy fallback adapter"]
    Shell --> Platform["Platform adapters: device, files, plugin, window"]
    Bridge --> App["Application commands, queries and read models"]
    Native --> App
    Native --> UIF["KeysUI framework"]
    Legacy --> App
    App --> Domain["Project / style / editing / history"]
    App --> Prep["Transport coordination and render preparation"]
    App --> Platform
    Platform --> UIF
    Prep --> Domain
    Prep --> Render["Render execution / runtime handoff"]
    Render --> Timing["Time, MIDI, arranger schedule and mixer values"]
    Platform --> Render
```

## Existing-to-target mapping and reconciliation

Disposition applies per capability. Preserve means carry the existing contract. Port means reproduce a bounded algorithm against native types. Adapt means use a concept with a Keys-specific contract. Defer requires an upstream feature or approval. Reject means the reviewed implementation is unsuitable here. The migration column identifies what stays in place, what gets extracted as usage warrants, and what needs new implementation. SoundCraft means v0.21.0 `bebeea7bf9a167f884734209b27eb93403320be3`, with Craft libraries `8fa4db64a9bb943520259ea95331a303ba788f21`. See the [pinned source traces](../research/soundcraft-source.md) and [prioritized matrix](../research/soundcraft-candidates.md) for function-level evidence.

| Target boundary and current Keys source | SoundCraft reference and disposition | Migration, dependency and verification |
|---|---|---|
| **Lifecycle/platform** · `MainView`, `ProjectQuit`, `WebTransport`, platform setup in CMake | Desktop `SoundApp` builds Engine/Player, installs OS services and wires alternate shells. **Adapt** composition-root separation. | Retain JUCE startup, device, menu, chooser and teardown ownership. Extract orchestration in slices behind existing requests and a future native shell. Requires completion/cancel and shutdown tests on actual desktop. |
| **Project model** · `ProjectDocument`, `ClipLibrary`, `StyleTimeline`, `StyleParts` | Craft `Session` has typed track/clip/source IDs and copy-on-write snapshots, with a separate placement and note selection model. **Preserve** Keys' model, **adapt** immutable read projections. | Keep project and style as separate authorities, IDs and formats in place. New app projections borrow immutable revisions at the control boundary. Verify link/independent behavior, missing IDs, schema fixtures and Arranger assignment copies. |
| **Commands, queries, transactions and undo/redo** · `Composition::request/edit`, `MidiEditService`, `MainView` style assignment/history, `TrackEdits` | `Engine::execute` and command registry, rollback and gesture merging. **Adapt** scoped semantic commands and atomic gesture concepts. | Extract only actual call sites, first quantize. Preserve edit service and current scoped histories until cross-document history policy is approved. Verify redo invalidation, stale outcomes, no-op and failure atomicity. |
| **Selection and interaction** · `Composition` selected track/clip, `PianoEditor`, `arrangerSelection.ts`, MainView range/record arm | `SoundApp` gestures and note index remapping. **Adapt** scope/interaction layering, **reject** positional note identity. | New typed selection context and revision-keyed frontend geometry after command parity. Independent focus, selection, arm and sounding state. Check selection after reorder, replacement and undo, plus keyboard and desktop handoff. |
| **Transport and time** · legacy `Arranger`/`LiveControls`, `TimelineGrid`, detached `MusicalClock`, `LaunchScheduler`, `ProjectTimeline`, preview playhead | `Player` sample cursor and locate/chase, Craft `TempoMap` prefix segments and 960 PPQ. **Preserve** each Keys clock policy, **adapt** a Project-only time index later. | A scoped control facade can expose intent and readback. New tempo index first as a read-only oracle. Desktop Arrangement/Session and tempo schema need separate approval. Check exact sample/block eligibility around rate, tempo, meter and discontinuities. |
| **MIDI processing** · `MidiInput`, `MidiRevisionPlayer`, `MidiEditService`, `ArrangerPartRenderer`, `ProjectPlayback` | `midi::ops` swing, `mix::schedule_notes` pitch-ledger playback and `MidiFeed`. **Port** swing arithmetic behavior under Keys rules, **preserve** note ownership, **reject** per-pitch-only replacement. | Use existing stable note/route ownership, leases and offset transport. Future input/overflow work needs bounded ingress. Test sustain, equal-pitch overlap, ordering, same-block handoff and lost ports. [Pilot](midi-quantize-pilot.md) |
| **Audio execution and render preparation** · `DeviceRender`, `AudioEngine`, `RenderPlan`, `CompositionPreview`, `ProjectPlayback` | `Player/AudioState` with runtime snapshot and mixer exchange, structural work in callback, `MixEngine` shared with bounce. **Preserve** Keys plans, **reject** callback transplant, **adapt** simple health counters later. | Keep current adapters, allocate and validate replacements on control, publish with bounded ownership. Offline bounce is deferred. Validate prepare/publish/reclaim, epochs, overflow and matched realtime measurements. [Realtime](realtime.md) |
| **Live Arranger scheduling** · `Arranger`, `LiveControls`, `LegacyArrangerMixer`, `ArrangerPartRenderer`, `StylePartsFile` | `MixEngine` loop/locate and `Engine` edit commands offer general transport cases. **Preserve** the current section scheduler. | Keep legacy stems, single section trace and chord, Fill, Ending and count-in rules. Extract only style commands when parity is demonstrable. Require exact event/frame order and real-device acceptance for route promotion. |
| **Mixing and routing** · `RenderPlan`, `AudioEngine`, `TrackEdits`, `LegacyArrangerMixer`, `HostedInstrument` | `mix` strips, sends, buses, latency alignment and signal age. **Preserve** current routing, **adapt** signal age after mixer scope. | Plan validation owns ordering, layout and delays. Future sends/headroom need explicit policy and new feature work. Verify non-clipping assumptions with metered signal, bus routing, impulse/latency and tail fixtures. |
| **Plugin operations** · `PluginRegistry`, `ScannerProcess`, `PluginLifecycle`, `CompositionHosted`, `StyleInstrumentOwner` | Separate CLAP/VST3/AU wrappers and editor/state handles, in-process discovery. **Preserve** JUCE and isolated scan, **adapt** lifecycle test cases, **defer** host extensions. | Extract catalogue/load/editor status DTOs, keep actual owners. Qualify timeout, crash, missing identity and saved state, device epoch, editor detach and vendor buses. |
| **Recording** · `Arranger` take/count-in, `MidiTake`, `TakeCommitter` | `MidiFeed`, loop MIDI takes and `record` ring/writer. **Preserve** style MIDI recording, **adapt** bounded writer when audio capture is approved. | Keep arm, take finalize and apply separate. Project recording and media streams need new authority, durable write and monitor policy. Verify count-in, overflow/gaps, stop, unplug, failed I/O and take recovery. |
| **Automation** · parameter/gain edits and ramps in `TrackEdits`/`AudioEngine`, host state capture | Musical lanes and send evaluation in model/mix, distinct agent/control crate. **Defer** musical lanes and recording. **Adapt** signal-age semantics later. | New versioned lane/timebase and interpolation/latency design only with approved mixer/automation scope. Verify constant/block ramps, equal-time ordering, bypass, compensated tails and save/reopen. |
| **Persistence/media** · `ProjectFile`, `StyleFile`, `StylePartsFile`, `LegacyStyleAdapter`, audio asset placeholders | Session JSON, source pool, staged saves, autosave, whole-source decode, `Peaks`. **Preserve** file contracts, **adapt** save/recovery patterns later, **port** peaks after media, **reject** importing schema. | Keep codecs and native chooser behavior. New worker caches after approved asset/relink/streaming policy. Test compatibility, missing state, partial write, cancellation and exact peak oracle. |
| **Native UI** · fallback JUCE, WebView React/Canvas, `PianoRoll.h` legacy | egui grid/viewport and gesture separation, whole-list piano roll query. **Adapt** projection concepts, **reject** egui and full scan as the long-term basis. | Build new framework and DAW widgets behind platform/render boundaries. Prove numeric projection, large sparse/dense hit tests, input, accessibility, DPI and vendor child-window behavior. [KeysUI](keysui.md) |
| **Interchange and offline production** · existing project/style codecs, detached arrangement playback and fixture render | Craft AAF/SMF import/export and `MixEngine` offline bounce using native workers. **Defer** workflow implementation, **adapt** file failure and exact offline-render fixtures. | Requires media, output/tail, cancellation and interoperability scope. Keep real-time and offline execution resource ownership explicit. Validate export fixtures, missing assets, device independence and failure-safe file writes. |

## Dependency rules and landing order

1. Model, edit and timing code use native IDs/value types. Future extracted public contracts expose standard C++ types, with no JUCE, WebView, GPU handles or vendor headers. Current model internals with JUCE utilities may stay until a dependency warrants extraction.
2. Frontends depend on command/query contracts. Only the bridge knows v1 wire types. Widgets see stable IDs and read projections, never mutable project data or the plugin processor. Framework components and rendering primitives remain domain-blind.
3. Application control coordinates existing owners and platform interfaces. Platform adapters perform OS work. Project and style changes remain native and validated. Snapshot assembly, history and editing never depend on render execution mutability.
4. Prepare depends on domain data/limits and emits runtime inputs. Render execution depends on prepared data, time/MIDI values and explicit host adapters. Audio has no application, UI, persistence or scanner dependency. The shell supplies implementations, and worker results return via tagged completion.
5. Treat proposed names as responsibility labels until an implementation warrants a file or target. First land one typed command through the present adapter. Then add slices with real callers, and introduce a parallel presentation path only with [experiment approval](ui-technology-and-poc.md). The [migration plan](migration.md) defines promotion and rollback. [Application contracts](application-core.md) · [File lookup](../09-FILE-INVENTORY.md)
