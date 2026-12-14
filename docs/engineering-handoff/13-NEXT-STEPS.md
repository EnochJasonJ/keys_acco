# Next steps · Close the remaining opt-in KeysUI gates

Phase 05C.3 adds native software instrument tracks and shared instrument assignment history. KeysUI remains opt-in. [Implementation and qualification](architecture/software-instrument-tracks-05c3.md)

## Next action

1. Review the [ADR 0006 disconnected evidence](architecture/disconnected-insert-worker-05f2.md). The worker and supervisor passed functional/fault qualification, while the nominal one-quantum deadline gate failed. Review the [scheduling decision proposal](architecture/insert-worker-scheduling-05f2.md). The recovery protocol is exercised, while nominal worker delivery and resource limits still need qualification before the attachment decision. [Approved ADR](adr/0006-isolated-plugin-hosting.md) · [Attachment proposal](architecture/track-insert-worker-attachment-05f2.md) · [Original blocker](architecture/prepared-track-inserts-05f2.md)
2. Track the remaining [Phase 05A checks](architecture/keysui-phase-05.md#phase-05a-baseline) independently. Capture acoustic listening, physical input and display presentation timing, callback tails and underruns, vendor focus and persistence, VoiceOver, live IME and display-scale transfer as the appropriate environment becomes available.
3. Keep preview event sorting and revision indexing as separate performance tasks. Use the Phase 05B.4 matched fixture and independent timing endpoints when qualifying that work. [Scaling evidence](architecture/midi-velocity-clipboard-05b4.md#performance)

## Approved integration direction

The owner approved the [macOS-first production integration direction](architecture/keysui-production-integration.md). The next action is [disconnected qualification under ADR 0006](adr/0006-isolated-plugin-hosting.md#approved-decision-and-implementation-gates), followed by separate owner review for attachment. After qualified 05F.2, follow 05G → 05H → 05I → integrated production qualification → 05J. Preserve the Windows package and applicable cross-build regression gate. Resume physical WIN-01 and WIN-02 when suitable hardware is available.

## Approved parallel roadmap

Review the [source-level dependency proposal](architecture/parallel-daw-dependency-review.md) and decide the Track B boundary, including how playback should respond to enabled unavailable insert descriptors. Track A remains disconnected. Track B starts the independent 05G mixer increment in Keys-Core-DAW from 8221961. Enabled unavailable inserts block affected playback while saved descriptors remain intact.

## Separate approvals

| Approval | Decision and trigger |
|---|---|
| Alternative native UI experiments | Approve each additional audio-free profile, its dependencies and telemetry. Approve any production stack or supported platform after measured evidence |
| Production KeysUI adoption and bridge retirement | Approve coexistence/switch behavior and the parity, accessibility, performance, packaging and rollback evidence. Authorize removal separately. [Migration](architecture/migration.md) |
| Arranger DAW Experience | Authorize the clarified [spec](../../specs/001-arranger-daw-experience/spec.md) technical plan. Complete local part-selection desktop and physical acceptance before promoting hosted Arranger parts |
| Playback/platform/format changes | Require separate scope for Arrangement/Session device ownership, tempo map and persisted schema, media/routing/automation, hosted format expansion and JUCE audio/plugin replacement. [Realtime risks](architecture/realtime.md#open-exposures-and-evidence-gates) |
| Git preservation checkpoint if needed | Authorize a checkpoint before moving work or relying on untracked specs, frontend selection files or Phase 00–03 artifacts in a clean checkout. [Git baseline](12-PROJECT-STATE.md#git-baseline) |

The [local selection audit](../audits/arranger-part-selection-baseline.md#desktop-acceptance) and [Stage 4 audit](../audits/live-arranger-parts-stage4.md#build-and-manual-acceptance) retain the separate Arranger backlog. JUCE callback locking and buffers, scheduled misses, AU MIDI and auxiliary headroom still need independent device evidence.

### 05G.1 qualification gate

The matched signed replay completed 24/24 and did not reproduce the original timeout. Review the [Track B replay evidence](../../../Keys-Core-DAW/docs/engineering-handoff/architecture/arrangement-signed-replay-05g1.md) and retain the prior failure. Keep 05G.1 HUMAN-PENDING until owner acceptance. The owner approved deferring the Windows production MSVC compile and runtime for this macOS milestone. Retain WIN-01 cross-build and platform-neutral checks. Wait for 05G.1 acceptance before implementing 05G.2.

### 05G.1 corrected meter retest

Use the separately signed 05G.1 Meter Correction app to repeat the Preview gain comparison and clear behavior, then run the nine pending owner checks in its manual checklist. The original candidate remains available for comparison. Keep 05G.1 HUMAN-PENDING and wait before 05G.2, 05H or a qualified checkpoint.

### 05G.2 handoff

05G.1 owner accepted and preserved at `06e9eb2`. Complete the 05G.2 signed desktop and owner qualification using the Track B artifacts. Keep 05H and worker attachment gated.

## Christmas Live 2026

Owner authorized a temporary CL-01 priority for the December 25 church performance. The separate Keys-Christmas-Live worktree starts at owner-accepted `06e9eb2` (05G.1). 05G.2 remains HUMAN-PENDING in Keys-Core-DAW, and Track A stays disconnected. CL-01 adds managed WAV import, native-speed hybrid Arrangement playback and a signed rehearsal app under `~/Applications/Keys DAW - Christmas Live CL-01`. Rehearse on the actual Mac/Yamaha/mixer setup before using it live. Resume from the [CL-01 design, evidence and CL-02 boundary](../../../Keys-Christmas-Live/docs/engineering-handoff/architecture/christmas-live-cl01.md).
