# Keys engineering handoff

This directory is the living engineering reference. Keys is a C++20/JUCE MIDI arranger and developing DAW. The current app version is defined in [CMakeLists.txt](../../CMakeLists.txt). The dated [project state](12-PROJECT-STATE.md) identifies the inspected checkout and capability evidence. [ADR 0001](adr/0001-keys-next-direction.md) records the long-term direction and [ADR 0002](adr/0002-keys-next-preservation-boundaries.md) records the playback and plugin preservation boundaries.

## Reading order

For a resumed task or account transfer, start with [Agent continuation](AGENT-CONTINUATION.md) and follow its [maintenance protocol](AGENT-CONTINUATION.md#engineering-rules-and-future-handoffs) when transferring work.

1. Read [AGENTS.md](../../AGENTS.md), [Architecture](01-ARCHITECTURE.md) and [Project state](12-PROJECT-STATE.md).
2. Read [Known issues](07-KNOWN-ISSUES.md), [Roadmap](08-ROADMAP.md) and [Next steps](13-NEXT-STEPS.md) before choosing work.
3. Use the [File inventory](09-FILE-INVENTORY.md) to locate code and the relevant subsystem contract. Read the actual implementation, CMake membership and tests.
4. Use [Testing and benchmarks](06-TESTING-AND-BENCHMARKS.md) for commands and evidence. Read [Decisions](10-DECISIONS.md) before changing a boundary or format and use the [Handoff checklist](11-HANDOFF-CHECKLIST.md) before stopping.
5. For a feature, use its `specs/` artifacts and the [Spec Kit constitution](../../.specify/memory/constitution.md) when present. At the Phase 00 baseline those files were local working-tree material. Check their Git availability before handing off to a clean checkout.

## Source-of-truth map

| Question | Primary reference |
|---|---|
| What runs, and how is it coupled? | Source and CMake membership, explained in [01 Architecture](01-ARCHITECTURE.md) |
| Audio, thread ownership and callback contracts | [03 Audio engine](03-AUDIO-ENGINE.md) |
| Project and style formats, revision and MIDI edit semantics | [04 Project and MIDI](04-PROJECT-AND-MIDI.md) |
| UI integration and bridge payloads | [05 Frontend and bridge](05-FRONTEND-AND-BRIDGE.md) |
| Reproduction commands, measurements and run environment | [06 Testing and benchmarks](06-TESTING-AND-BENCHMARKS.md) |
| Known defects, exposures and qualification gaps | [07 Known issues](07-KNOWN-ISSUES.md) |
| Product direction and sequencing | [08 Roadmap](08-ROADMAP.md) |
| Path and target lookup | [09 File inventory](09-FILE-INVENTORY.md) |
| Accepted decisions, proposed choices and ADR process | [10 Decisions](10-DECISIONS.md) |
| Git baseline, capability status and acceptance evidence | [12 Project state](12-PROJECT-STATE.md) |
| SoundCraft pinned research, candidate rankings and provenance | [Phase 01 research](research/soundcraft-phase-01.md) |
| Keys Next proposed target, module map and Phase 02 contracts | [Phase 02 architecture](architecture/target.md) |
| Phase 04F production KeysUI, build and acceptance | [Opt-in macOS workspace](architecture/keysui-phase-04f-implementation.md) |
| Native UI evaluation and migration gates | [Technology and POC](architecture/ui-technology-and-poc.md) · [Backend qualification](architecture/keysui-backend-qualification.md) · [Migration](architecture/migration.md) |
| macOS-first UI-08 integration and Windows portability gate | [Production integration plan](architecture/keysui-production-integration.md) |
| Recommended next work and pending approvals | [13 Next steps](13-NEXT-STEPS.md) |
| Requirements for a specific feature | That feature's approved spec and plan, within repository engineering constraints |
| Legacy usage and visual language | [README](../../README.md) and [DESIGN.md](../../DESIGN.md) |

Source inspection establishes presence and wiring. Dated test runs establish the exercised behavior. Record simulated, physical-device and manual evidence explicitly. Assess proposed designs and historical claims against their original revisions and configurations.

## Historical and overlapping material

[02 Stage history](02-STAGE-HISTORY.md) indexes the checkpoints. The records in [docs/audits](../audits/) preserve evidence at each stage, including the independent Stage 5 audit, stability fixes, plugin milestones, Live Arranger Stages 1–4 and the local part-selection correction. [Known issues](07-KNOWN-ISSUES.md) records the current disposition of relevant findings.

- [Piano roll to Live Arranger](../designs/piano-roll-live-arranger-integration.md) is the in-repository historical design. The [root copy](../../piano-roll-live-arranger-integration.md) duplicates its content with root-relative links. It is retained in the local tree. The [Task 03 audit](../audits/task03-arranger-integration.md) records the first shipped workflow. The [multitrack design](../designs/live-arranger-multitrack-parts.md) and implementation audits supersede it for schema 3 and part controls.
- The [Stage 6 hosting design](../designs/stage06-plugin-hosting-architecture.md) and [Stage 6C design](../designs/stage06c-multitrack-instrument-engine.md) retain design intent and acceptance criteria. Use source and the dated implementation audits for current target membership, layout and processor ownership. Proposed and undelivered items remain proposals.
- [done.md](../../done.md) preserves the early legacy milestone. [SDD adoption](../sdd-adoption-report.md), [pilot setup](../sdd-pilot-setup.md) and the [Arranger DAW Experience handoff](../handoffs/arranger-daw-experience-clarification.md) preserve local process and feature history. Use the [feature spec](../../specs/001-arranger-daw-experience/spec.md) for requirements and the current state/next-step files for status.
- Preserve original audit text and measurement context. Add current interpretation to the canonical pages. When a design is superseded, link the successor here or in the originating document where appropriate.

## Build and run

[Testing and benchmarks](06-TESTING-AND-BENCHMARKS.md) contains the exact desktop, test, frontend and benchmark commands. The normal macOS bundle is `MidiArranger_artefacts/Release/MIDI Arranger.app` under the build directory. Use `--native-ui` for fallback inside the embedded build and `--arranger-parts` for approved experimental qualification. Quit any other Keys instance before launching a different build. The embedded build serves generated assets through JUCE and runs without a Vite development server.
