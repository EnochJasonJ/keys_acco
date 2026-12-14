# Keys engineering guidelines

Keys is a C++20 MIDI arranger and developing DAW. Correctness, real-time safety, predictable latency and resource use take precedence over feature count. Preserve the working arranger and user files throughout Keys Next.

## Start here

For a resumed task or account transfer, read [Agent continuation](docs/engineering-handoff/AGENT-CONTINUATION.md) first. Refresh its current state and exact next action at each handoff using the documented protocol.

1. Read [engineering onboarding](docs/engineering-handoff/00-START-HERE.md), [architecture](docs/engineering-handoff/01-ARCHITECTURE.md) and [project state](docs/engineering-handoff/12-PROJECT-STATE.md).
2. Read [known issues](docs/engineering-handoff/07-KNOWN-ISSUES.md), [roadmap](docs/engineering-handoff/08-ROADMAP.md) and [next steps](docs/engineering-handoff/13-NEXT-STEPS.md). Use the [file inventory](docs/engineering-handoff/09-FILE-INVENTORY.md) to find the relevant subsystem, source and tests. Source and CMake target membership establish current behavior. Report discrepancies with documentation.
3. For feature work, read the [Spec Kit constitution](.specify/memory/constitution.md) and applicable files in `specs/` when present. Feature implementation requires approval of its specification and technical plan. Follow the requested scope and preserve existing acceptance gates.

## Repository and verification

- `src/Main.cpp` owns desktop integration. `src/Arranger.*` owns live section timing. `src/project/` owns the project model, edits and persistence. `src/engine/` and `src/editing/` prepare and render audio and MIDI. `src/session/` houses headless launch scheduling. `src/plugins/` owns discovery and lifecycle infrastructure. `frontend/` is the embedded React client. `tests/` holds native fixtures.
- Use the [build and test commands](docs/engineering-handoff/06-TESTING-AND-BENCHMARKS.md). Build out of tree with CMake and pinned JUCE. Test targets are opt-in. Include relevant CTest suites and `npm --prefix frontend test` when its maintained suite is present. Exercise embedded and native-only builds for shared desktop changes.
- For significant implementation, establish acceptance criteria, document major trade-offs, add focused regression tests, run affected and shared suites, and check failure paths, older files, stop/seek, transport and device transitions as applicable. Use ASan/UBSan where supported. Measure performance-sensitive changes under matched workloads. Report physical-device, simulated, manual and historical evidence with their scope. The old `check-phase12` count-in assertion is a [historical fixture mismatch](docs/engineering-handoff/06-TESTING-AND-BENCHMARKS.md#known-failing-baseline-check-phase12).

## Ownership and compatibility

- Native documents are authoritative. UI state projects native data and sends semantic, versioned commands. Preserve project and style independence, validated revisions and IDs, linked and independent clips, undo/redo, older file reads and safe writes. Approve schema migrations explicitly with a compatibility and recovery strategy.
- Keep timeline and piano-roll changes responsive, keyboard-accessible and consistent with [DESIGN.md](DESIGN.md). Review major UI changes in the rendered app and keep the scope bounded.
- Preserve section semantics, chord-aware accompaniment, Drums/Bass, MIDI input and Learn, recording/count-in and native fallback. Use explicit approval to change architecture, persisted formats, platform policy or experimental capability gates.
- Prepare resources on the owning control thread. Keep Keys-owned render work bounded. Keep allocation, blocking locks, logging, UI, file/network access, waiting, and large-object destruction outside the callback. Review capacity and overflow, sample offsets, ordering, note/sustain cleanup, device epochs and shutdown. Any proposed callback lock needs explicit approval and a demonstrated bounded design.
- Document owners and crossings among audio, MIDI ingress, JUCE message thread, workers, plugin operations and WebView. Detach and quiesce borrowed processors before retirement. Destroy editors before processors. Keep discovery and plugin lifetime work off the callback. Preserve unresolved plugin identity and opaque state. Qualify JUCE and vendor behavior independently of Keys-owned code.

## Git and documentation

- Inspect branch, HEAD, index, tracked changes, untracked files and recent history before substantial work. Preserve user work, history, branches and checkpoint refs. Keep main protected and credentials out of commits. Obtain explicit authorization for commits, pushes or destructive operations. The Stage 1–5 preservation commit is `34016048312eb2b877e3fcba66ce852ff1d1f4ec`.
- Update affected [canonical documentation](docs/engineering-handoff/00-START-HERE.md#source-of-truth-map) in the same change as implementation. Keep project state and next steps current. Record architecture decisions in [ADRs](docs/engineering-handoff/10-DECISIONS.md). Preserve the original scope, configuration and evidence of historical audits.
- For external source, record upstream URL, exact revision and file/symbol lineage. Review original and transitive licenses, notices, attribution and redistribution compatibility before copying or translating code. Obtain explicit port approval and preserve required notices. See the [source research procedure](docs/engineering-handoff/research/soundcraft-phase-01.md).
- Before handoff, verify the actual entry point and end-to-end requirements. Record completed and unfinished work, assumptions, blockers, exact commands and results, performance impact, evidence gaps and the next actionable step. Use the [handoff checklist](docs/engineering-handoff/11-HANDOFF-CHECKLIST.md). Keep continuation context in repository files.
