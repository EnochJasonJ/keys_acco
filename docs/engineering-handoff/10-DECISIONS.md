# Architecture decisions

## Decision records

| Record | Status | Scope |
|---|---|---|
| [ADR 0001](adr/0001-keys-next-direction.md) | Accepted direction | C++ ownership, SoundCraft research, KeysUI, Web UI retirement and selective JUCE replacement |
| [ADR 0002](adr/0002-keys-next-preservation-boundaries.md) | Accepted direction | Preserve prepared render plans, note IDs, transport and Arranger scheduling, scan isolation and transitional JUCE audio/plugin ownership |
| [ADR 0003](adr/0003-keysui-sdl-backend-proposed.md) | Accepted for opt-in macOS | SDL3 + SDL GPU for the first opt-in macOS KeysUI workspace, with existing JUCE floating plugin editors. [Qualification](architecture/keysui-backend-qualification.md) |
| [ADR 0004](adr/0004-desktop-arrangement-playback.md) | Approved direction for Phase 05D.4 | Exclusive desktop project playback through the existing DeviceRender slot, with Live Arranger priority and quiescent hosted ownership |
| [ADR 0005](adr/0005-prepared-track-inserts.md) | Architecture direction authorized for Phase 05F.2 | Detached ordered track inserts, prepared DSP and quiescent plugin lifetime |
| [ADR 0006](adr/0006-isolated-plugin-hosting.md) | Approved for disconnected implementation. Production attachment requires owner approval | One independently terminable persistent JUCE worker per eligible track insert chain, a one-quantum budget and insert-only opt-in rollout |
| Broader KeysUI platform matrix | Proposed for evaluation | Windows/Linux graphics, windowing, text/input/accessibility and vendor support need independent evidence. [Evaluation and POC](architecture/ui-technology-and-poc.md) |
| Domain and transport integration | Proposed for evaluation | Arrangement device ownership, Session integration, physical MIDI and UI migration sequencing. [Target contracts](architecture/target.md) |
| First shared command and SoundCraft MIDI pilot | Approved and implemented | Typed command, independent C++ arithmetic, optional controls and measured control-thread gates. [Pilot](architecture/midi-quantize-pilot.md) · [Verification](06-TESTING-AND-BENCHMARKS.md#phase-03a-and-03b-verification) |

## Established code contracts

- Native documents and semantic bridge commands are authoritative. Project and style files retain independent identities and explicit conversions. Stable MIDI IDs and immutable revisions protect audio readers and reject stale targets. [Project and MIDI](04-PROJECT-AND-MIDI.md)
- Device and processor lifetimes have explicit owners. Preparing and retiring render plans and processor state occur on the control side. The legacy and prepared paths coexist during qualification. [Audio engine](03-AUDIO-ENGINE.md)
- Plugin discovery uses an isolated helper. Loaded instruments and editors are managed in process by their document owners. Missing plugin identity and opaque state are preserved. [Architecture](01-ARCHITECTURE.md)
- Bridge v1 uses separate document, transport and playhead snapshots. Embedded assets build with the checkout. [Frontend and bridge](05-FRONTEND-AND-BRIDGE.md)

## Maintenance

Write an ADR for changes to ownership, shared clocks or rendering contracts, public/persisted formats, plugin/process isolation, platform policy, dependency choices and migration gates. Use a sequential filename, decision date, status, context, options and trade-offs, decision, consequences, acceptance evidence, and supersession links when relevant. Record proposals as proposed and link their approval when accepted. Preserve superseded records and mark the successor. Link the ADR from the relevant subsystem guide and update state, roadmap or risks when its decision affects them.
