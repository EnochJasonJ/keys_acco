# Keys roadmap

Roadmap direction reflects [ADR 0001](adr/0001-keys-next-direction.md) and [ADR 0002](adr/0002-keys-next-preservation-boundaries.md). [Stage history](02-STAGE-HISTORY.md) records prior milestones and [project state](12-PROJECT-STATE.md) records delivered scope. “Keys Next Phase” names describe research and migration work. Earlier Stage 6C and Arranger milestone names remain valid references to their own work.

## Production tracks

The owner approved macOS-first development and the UI-08 production integration direction. [ADR 0006](adr/0006-isolated-plugin-hosting.md) is approved for disconnected work. Production attachment requires owner review. The owner approved separate Track A and Track B work on 2026-12-11. Steps 2–6 form the Track B sequence and do not await step 1.

1. **05F.2 · Track inserts.** Qualify the approved isolated worker while disconnected. Seek explicit attachment approval before wiring playback.
2. **05G · Authoritative mixer and real audio-derived metering.** Qualify shared edits and measured engine taps.
3. **05H · Native Live Arranger.** Reuse existing style, transport and render owners.
4. **05I · KeysUI production integration.** Adopt the accepted Studio, Mix and Live direction in scoped increments with the existing fallbacks.
5. **Integrated production qualification.** Verify a signed macOS build through combined workspace, persistence, recovery, accessibility, device and performance workflows. Continue applicable Windows cross-build checks and record any physical runtime deferral explicitly.
6. **05J · React retirement readiness.** Assess parity, fallback and platform evidence. Actual retirement stays separately gated.

Independent source audits, fixture/checklist design and portability checks can continue when they neither replace prerequisites nor change production paths or promote unqualified code. [Production integration plan](architecture/keysui-production-integration.md)

## Parallel sequencing · Owner approved

The dependency audit identifies core DAW slices that can be implemented without qualified isolated inserts. The proposed Track A retains ADR 0006 research and qualification. Track B would begin with authoritative dry Project mixer controls and real metering, then proceed through native Live functionality, KeysUI integration and consolidated qualification. Track B starts from 8221961 in the separate Keys-Core-DAW worktree. Track A remains in the existing research checkout and must qualify independently before any worker attachment. [Source audit, ownership and merge plan](architecture/parallel-daw-dependency-review.md)

## Platform and production UI policy

Production development and runtime qualification are macOS-first. Windows remains a portability target with a pinned x64 cross-build regression gate for affected shared targets, SDL GPU code, shaders and platform adapters. The standalone WIN-01 showcase is **CROSS-BUILD-PASSED / RUNTIME-DEFERRED**. Physical Windows qualification, native MSVC runtime qualification and WIN-02 await hardware. The owner-accepted macOS UI-08 reference at `611f4c1` and the WIN-01 qualification package are preserved. [Production integration plan](architecture/keysui-production-integration.md)

| Horizon | Objective | Evidence required before promotion |
|---|---|---|
| Keys Next Phase 00 | Establish a source-checked baseline and living documentation | Dated baseline and explicit verification limitations. [Project state](12-PROJECT-STATE.md) |
| Keys Next Phase 01 | Source research completed at pinned SoundCraft and Craft libraries revisions | Comparison, migration candidates, qualification limits, licensing and provenance. [Phase 01 research](research/soundcraft-phase-01.md) |
| Keys Next Phase 02 | Architecture synthesis completed. Target modules, preservation boundaries, migration gates and implementation proposals are documented | [Phase 02 architecture](architecture/target.md) · [React migration and rollback](architecture/migration.md) |
| Keys Next Phase 03A/03B | Implemented typed quantize command and opt-in swing/strength | Release, sanitizer, wire/preview fixtures and matched benchmarks passed. See the [verification record](06-TESTING-AND-BENCHMARKS.md#phase-03a-and-03b-verification) for desktop and device coverage |
| Keys Next Phase 04A | Isolated, audio-free JUCE viewport baseline | Native replay measurements, viewport and hit-test oracle, and standalone target isolation. [Viewport baseline](architecture/viewport-baseline.md) |
| Keys Next Phase 04B | Isolated SDL3 + SDL GPU profile and matched JUCE replay | Shared workload and model, separate render completion endpoints, and audio-free target isolation. [Comparison](architecture/sdl-gpu-viewport.md) |
| Keys Next Phase 04C | Isolated AppKit + Metal reference | Matched replay, timestamped native dispatch and presentation, logical/backing resize, and narrow local accessibility, text and child-view probes. Live device and platform qualification retain separate gates. [Reference and evidence](architecture/appkit-metal-viewport.md) |
| Keys Next Phases 04D/04E | Consolidated backend qualification and SDL proposal | Mac SDL platform and editor evidence, classified gaps and proposed decision. [Qualification](architecture/keysui-backend-qualification.md) · [ADR 0003](adr/0003-keysui-sdl-backend-proposed.md) |
| Keys Next Phase 04F | First opt-in macOS MIDI Project piano-roll workspace implemented | Shared project edits and existing preview/editor ownership. Local desktop and automated tests passed within the recorded scope. Acoustic, external platform, vendor and presentation acceptance remains open. [Implementation and verification](architecture/keysui-phase-04f-implementation.md) |
| Keys Next Phase 05A / 05B.1 | Qualify the opt-in workspace and deliver native note move/resize | Implemented and exercised locally. Physical/device and accessibility checks and large-clip transaction profiling remain open. [Phase 05](architecture/keysui-phase-05.md) |
| Keys Next Phase 05B.2 | Profile and optimize the shared MIDI edit transaction | Matched control and desktop workloads passed. Large preview and view-refresh tail remains. [Results](architecture/midi-edit-performance-05b2.md) |
| Keys Next Phase 05B.3 | Implemented native note creation, deletion and duplication | Transaction parity, sanitizer and scaling verified. Interactive macOS editing passed. Acoustic listening remains open. [Results](architecture/midi-note-lifecycle-05b3.md) |
| Keys Next Phase 05B.4 | Implemented native velocity and MIDI clipboard through shared transactions | Release, sanitizer, replay and signed desktop workflow verified. Acoustic and other physical gates remain open. [Results](architecture/midi-velocity-clipboard-05b4.md) |
| Keys Next Phase 05C.1 | Implemented native track list, built-in track creation and track-specific clips | Owner accepted Release, sanitizer, matched replay and signed desktop evidence. [Results](architecture/native-track-management-05c.md#05c1-qualification) |
| Keys Next Phase 05C.2 | Implemented native rename, reorder and confirmed deletion with shared undo/redo | Owner accepted. [Implementation and safety](architecture/native-track-management-05c.md#05c2-implementation-and-history) |
| Keys Next Phase 05C.3 | Implemented native software instrument tracks and shared assignment history | Signed desktop and automated qualification include the reopen selection correction. The owner accepted the corrected build on 2026-12-11. [Evidence and build](architecture/software-instrument-tracks-05c3.md#human-acceptance-build) |
| Keys Next Phase 05D.1 | Implemented read-only native Arrangement viewport | HUMAN-ACCEPTED for the reported integrated workflow. [Viewport](architecture/arrangement-viewport-05d1.md) |
| Keys Next Phase 05D.2 | Transactional native Arrangement placement editing | HUMAN-ACCEPTED for the reported integrated workflow. [Evidence](architecture/arrangement-placements-05d2.md) |
| Keys Next Phase 05D.3 | Shared exact placement and piano-roll selection | HUMAN-ACCEPTED for the reported integrated workflow. [Evidence](architecture/arrangement-roll-05d3.md) |
| Keys Next Phase 05D.4 | Exclusive desktop Arrangement playback | HUMAN-ACCEPTED for the reported integrated workflow. [Evidence](architecture/arrangement-playback-05d4.md) |
| Keys Next Phase 05D.5 | Integrated correctness, persistence and playback qualification | HUMAN-ACCEPTED for the reported integrated workflow. [Evidence](architecture/arrangement-qualification-05d5.md) |
| Keys Next Phase 05E | Shared native Arrangement transport and project workflow | HUMAN-ACCEPTED for the reported integrated workflow. [Evidence](architecture/global-transport-project-05e.md) |
| Keys Next Phase 05F.1 | Search and diagnostics in the native plugin catalogue | HUMAN-ACCEPTED for the reported integrated workflow. [Evidence](architecture/native-plugin-catalogue-05f.md) |
| Keys Next Phase 05F.2 | Prepared effect processing | Candidate preserved. VST3 desktop initialization blocked qualification. The disconnected worker and supervisor have functional evidence but missed the nominal deadline gate. Production attachment awaits qualified evidence and separate approval. [Candidate evidence](architecture/prepared-track-inserts-05f2.md) · [ADR 0006](adr/0006-isolated-plugin-hosting.md) |
| Keys Next Phase 05G | Native Project mixer and real audio-derived metering | Independent of isolated inserts. Qualify authoritative edits, bounded publication, numerical DSP behavior and physical callback impact. [Proposed production sequence](architecture/keysui-production-integration.md#integration-sequence-and-exit-criteria) |
| Keys Next Phase 05H | Native Live Arranger migration | Follows the independent 05G gates. Preserve legacy timing, exclusive transport priority, independent style ownership, MIDI and qualified part paths. [Proposed production sequence](architecture/keysui-production-integration.md#integration-sequence-and-exit-criteria) |
| Keys Next Phase 05I | Visual exploration, design system, resizable docking, interaction polish and performance/usability qualification | Visual direction and production integration direction accepted. Disconnected qualification, attachment approval and downstream functional gates are outstanding. [05I.1–05I.5](../../KEYS-AUTONOMOUS-DEVELOPMENT.md#05i--unified-workspace-and-docking) |
| Arranger preservation and development | Keep legacy timing, styles, recording, chord response and native fallback reliable. Continue the separately scoped Arranger DAW Experience when its technical planning is approved | End-to-end musician workflows and matched physical-device evidence before promoting hosted Arranger parts. [Arranger DAW Experience spec](../../specs/001-arranger-daw-experience/spec.md) |
| Native UI evolution | Evaluate approved alternatives with matched viewport workloads. Retire React/TypeScript/WebView after equivalent native workflows and fallback are verified | Keyboard, accessibility, dialogs, input, fonts, DPI, render/dense MIDI performance and vendor editor integration on the declared platform matrix |
| Selective JUCE decoupling | Assess core utilities, device adapters and plugin/UI boundaries individually. Retain mature adapters while replacements are evaluated | Measurable improvement or needed portability, with compatibility, real-time performance and recovery parity |
| Expanded MIDI production | Extend the qualified fixed-tempo desktop Arrangement with separately approved project recording/routing and Session workflows | Canonical clock and ownership, stable identities, note/sustain cleanup, safe device transitions, validated save/reopen and production UX |
| Audio production | Add approved audio import/playback/recording, mixing/routing, automation and effects in compatible increments | Bounded streaming and capture, timing accuracy, disk failure/relink, undo, load and cross-platform qualification |

Additional native UI backend experiments, platform policy and later sequencing need approval. Keep acceptance gates and current blockers in [Known issues](07-KNOWN-ISSUES.md) and [Next steps](13-NEXT-STEPS.md).

### Phase 05G.1 Windows disposition

On 2026-12-12 the owner approved deferring the production Windows MSVC build gate for macOS-first 05G.1. Windows production compilation and runtime qualification are **DEFERRED**. Retain platform-neutral tests, applicable WIN-01 cross-builds and the shared portability requirements. [Future MSVC commands](../../../Keys-Core-DAW/docs/engineering-handoff/architecture/windows-mixer-05g1.md)

05G.1 remains **HUMAN-PENDING** on the original signed candidate. The matched signed matrix passed 24/24 on 2026-12-12. The historical frame-216 timeout remains unclassified. Phase 05G.2 remains planning only.

05G.1 meter retest. Owner reported 16 passed, one failed and nine pending. The signed Meter Correction candidate fixes Clear Meter Hold and remains HUMAN-PENDING. Retest the failed gain comparison and the nine open checks before 05G.2.

### Phase 05G.1 accepted

The owner passed all 26 manual checks on the separately signed Meter Correction build. Qualified checkpoint `checkpoint/keys-05g1` is `06e9eb2` (parent `8221961`). Close the earlier HUMAN-PENDING record. Keep the old frame-216 timeout unclassified and the overlapping native diagnostic text on the 05I layout list. Successful manual listening is specific to the tested sessions. Formal device timing and Windows production compile and runtime remain open or deferred. 05G.2 is authorized in Track B. 05H and isolated worker attachment remain gated.

05G.2 is implemented in Track B and delivered as a signed HUMAN-PENDING candidate. Close its manual and listening acceptance before proceeding. 05I remains the professional native workspace milestone and owns the diagnostic caption layout defect.

## Christmas Live 2026

Owner authorized a temporary CL-01 priority for the December 25 church performance. The separate Keys-Christmas-Live worktree starts at owner-accepted `06e9eb2` (05G.1). 05G.2 remains HUMAN-PENDING in Keys-Core-DAW, and Track A stays disconnected. CL-01 adds managed WAV import, native-speed hybrid Arrangement playback and a signed rehearsal app under `~/Applications/Keys DAW - Christmas Live CL-01`. Rehearse on the actual Mac/Yamaha/mixer setup before using it live. Resume from the [CL-01 design, evidence and CL-02 boundary](../../../Keys-Christmas-Live/docs/engineering-handoff/architecture/christmas-live-cl01.md).

CL-02 has a signed bounded rehearsal path at `16aba84c`. Qualify the actual performance rig and loops first. Streaming pitch-preserving tempo changes and desktop hybrid scene/Live Arranger playback remain open and separate from the qualified headless scheduler evidence. [CL-02 scope and qualification](../../../Keys-Christmas-Sync/docs/engineering-handoff/architecture/christmas-live-cl02.md)
