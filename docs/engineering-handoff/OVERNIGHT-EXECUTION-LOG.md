# Keys unattended execution log

Owner authorization received 2026-12-11. Follow [master runbook](../../KEYS-AUTONOMOUS-DEVELOPMENT.md). Human acceptance is recorded only when supplied by the owner.

## Starting repository

- Active branch `handoff/keys-stage5-complete`, HEAD `1503e47062eac429e1483455b34fbda3239378d8`, real index empty.
- Starting status 47 modified tracked and 118 untracked paths including the owner runbook. All were present at entry.
- Accepted baseline `checkpoint/keys-05c3` at `6e1b843fbf5bc0d0cadfbf6ac24d81896ffd96f9`, parent `22c8fc734f0867e97666ae62bc7f7828f398ec54`.
- The 05D specification and ADR 0004 were previously approved. The unattended authorization supersedes the routine stop for intermediate human review. The freeze and approval restrictions in the runbook apply.

## 05D.1 · AUTOMATED-QUALIFIED / HUMAN-PENDING

- 2026-12-11. Reconciled existing read-only viewport and qualified artifact. Release KeysUI 9/9, embedded fallback 8/8, native-only build, frontend 4/4, focused ASan/UBSan 2/2 and sanitized 360-step timeline replay passed. Signed desktop tested overlaps, keyboard, empty projects, editors and preview. File hashes remained identical.
- At 65,536 placements, worst action p95 was 0.612 ms to CPU submission and projection/index p95 was 0.827 ms. Matched piano-roll edits stayed below 1 ms p95 with a repeated roughly 0.06–0.08 ms increase. That remains inside the timing budget. Prolonged switching and memory plateau, physical device and other human evidence remain open.
- Existing signed local build `~/Applications/Keys DAW - Phase 05D.1` verified against its executable SHA-256 and source provenance. Use its disposable project. [Commands, exact build and logs](architecture/arrangement-viewport-05d1.md).
- The approved 05D.1 implementation and its qualification are preserved in the local provisional chain beginning at the accepted 05C.3 checkpoint. This is automated evidence, with no owner acceptance of 05D.1.

## 05D.2 · PLANNED

Read the [approved implementation plan](../../specs/002-native-arrangement-workspace/plan.md#05d2--authoritative-placement-edits) before adding typed placement mutations and shared history.

Starting status manifest retained at `/private/tmp/keys-overnight.cvaprjbW/start-status.txt`.

05D.1 checkpoint `checkpoint/overnight-05d1` (`a51aacc635c9ac9601f899c6e878dfcf5e9b78b4`), parent `6e1b843fbf5bc0d0cadfbf6ac24d81896ffd96f9`, tree `ce9e00b22b648e544f5aee5b12f8d75ee609ff24`.

### 05D.2 · IMPLEMENTING

Plan, 2026-12-11. Add typed control-thread placement edits behind Composition, shared ordered history, and one transaction per completed gesture. Command admission checks project epoch, stable placement/source/window, target lane, tick limits and half-open overlap. Imported overlaps remain readable and can be moved away or deleted. Shared trims fork only the instance; independent copies share the immutable payload initially and get an independent content identity. Keep legacy append entry points and clip-preview ownership. Use existing snap/grid and viewport GPU buffers. Qualify command rejection, both trim edges, linked/independent copies, process persistence, native/React history, focused sanitizers and signed desktop gestures. Retain the 8 ms ordinary owner-plus-refresh budget and the 05D.1 navigation budget. Defer roll binding and Arrangement playback.


### 05D.2 · AUTOMATED-QUALIFIED / HUMAN-PENDING

2026-12-11. Release 9/9, fallback 8/8, native-only built, frontend 4/4, focused ASan/UBSan 2/2 and sanitized placement replay passed. Signed desktop exercised snapped creation, both trims, cross-lane drag, linked and independent duplicate, keyboard move/delete/undo, save, full process quit and reopen. React read the three saved clips. The file hash was unchanged on reopen and all prior note fields and track assignments were unchanged. At 4,096 and 65,536 placements combined owner-plus-refresh p95 was 0.838 and 5.236 ms. Matched roll drafts stayed below 1 ms p95. [Exact build, replay command and morning checklist](architecture/arrangement-placements-05d2.md). Raw evidence is under `~/Applications/Keys DAW - Phase 05D.2/evidence`. Next eligible work is 05D.3.

05D.2 checkpoint `checkpoint/overnight-05d2` (`4e69c520caa8e0a35d6f0bb52e18952d795af9eb`), parent `a51aacc635c9ac9601f899c6e878dfcf5e9b78b4`, tree `dfed0167c96798f2355334c1d70d1f5281a522d9`.

## 05D.3 · IMPLEMENTING

Plan, 2026-12-11. Preserve one active placement ID in Composition and derive track/instance binding. Keep React v1 selection compatible, using the exact matching placement where one is already active. Add timeline selection and Enter/double-click to open the existing roll, and reconcile selection through undo/redo, deletion and reorder. Reuse clip preview; interrupt it only when actual binding or source window changes. Keep the full editable content visible with an explicit placement source window. Avoid indexing on unchanged same-track time moves. Verify linked/independent notes and velocity, empty clips, stale gestures, shared history and persisted project contents across fresh processes. No docking, schema change, Arrangement playback or render-owner changes.


### 05D.3 · AUTOMATED-QUALIFIED / HUMAN-PENDING

2026-12-11. Release 9/9, fallback 8/8, native-only build, frontend 4/4, ASan/UBSan 2/2 and sanitized placement replay. Signed desktop edited linked note pitch/velocity data through the bound roll, used cross-view undo and redo, reopened from a fresh process and selected the exact linked placement in React. Existing note identity and independent content were unchanged. Owner-plus-refresh p95 was 0.867 ms at 4,096 placements and 5.325 ms at 65,536. [Persistent build and manual steps](architecture/arrangement-roll-05d3.md). Next eligible slice is 05D.4.

05D.3 checkpoint `checkpoint/overnight-05d3` (`69e2a246541331bbf554ff8dd34e6bc19a50190d`), parent `4e69c520caa8e0a35d6f0bb52e18952d795af9eb`, tree `bf828cb97920e75d39f0f7c4d52dd628facc53bb`.

## 05D.4 · IMPLEMENTING

Plan, 2026-12-11. Use the existing ProjectTimeline, ProjectPlayback and RenderPlan with one Composition-owned delegate occupying DeviceRender's existing exclusive project slot. Compare device configuration and live priority under the existing control-side attach lock. Callback reports compact atomic position and terminal status; control stops, detaches, flushes and releases borrowers. Source mutations stop Arrangement before admission; view selection alone does not. For a pending or unqualified instrument, use an explicit silent-route status for that run. Ensure completion cannot retire a borrowed processor. Use fixed project tempo, half-open loops and no-chase seek. Validate live priority, overlap, missing/failed hosting, restart, natural end, bounded overflow and callback allocations with fixtures. Signed desktop exercises built-in/AU/VST3 routing and stop/seek/loop. Carry forward acoustic and physical timing evidence gaps. No Session, new callback lock, routing or format change.


### 05D.4 · AUTOMATED-QUALIFIED / HUMAN-PENDING

2026-12-11. Implemented exclusive device admission, prepared delegate, atomic readback and deterministic detachment. Initial hosted fallback assertion assumed the old generation survived a device restart. The corrected test uses the surviving built-in route while hosted generations reprepare. Release 9/9, fallback 8/8, native-only built, frontend 4/4 and focused ASan/UBSan 3/3. Signed desktop tested mixed AU/VST3 and built-ins with missing AU labelled, loop, ruler seek, preview switching and refusing to play legacy overlaps with unchanged file hashes. Allocator-guarded built-in fixture 60 simulated seconds per rate/buffer configuration reported zero deadline misses and p99 3.042–49.542 µs. Hosted 48 kHz/512 matched fixture p99 20.04 → 19.92 µs. [Persistent build and human checks](architecture/arrangement-playback-05d4.md). Next eligible slice is 05D.5.

05D.4 checkpoint `checkpoint/overnight-05d4` (`672c1b492192b07edb483d99378857ccdfaf2e25`), parent `69e2a246541331bbf554ff8dd34e6bc19a50190d`, tree `e4d0a68fc5520065f596e3172f49e09784fbbf58`.

## 05D.5 · IMPLEMENTING

Plan, 2026-12-11. Strengthen the existing separate-process persistence fixture to exercise both placement copy modes, shared history, played callback readback before save and after failed/missing hosted restore, with exact project-byte comparisons across reopen cycles. Measure desktop Arrangement preparation and attachment on control with the approved warm 16-track/4,096-note fixture. Perform a signed desktop round trip including Arrangement playback, linked and independent editing and React/native save–quit–reopen. Re-run matched timeline, piano-roll, callback and frontend/native gates. Preserve the 05D.4 implementation and leave acoustic and device claims separate.

### 05D.5 · AUTOMATED-QUALIFIED / HUMAN-PENDING

2026-12-11. Release 9/9, embedded fallback 8/8, native-only build, frontend 4/4, focused ASan/UBSan 3/3 and matched replays passed. Signed desktop verified native linked edit, React independent edit, both saves, full process quit and reopened playback with exact saved note-field checks. Warm start preparation p95 was 0.115 ms. Dense timeline p95/p99 was 0.598/0.692 ms across the trace. The 8.3 ms initial acquisition also reproduces at 05D.4 and is separately documented. Built-in guard observed no allocations or simulated deadline misses. [Evidence and persistent signed build](architecture/arrangement-qualification-05d5.md). Next eligible work is 05E.

05D.5 checkpoint `checkpoint/overnight-05d5` (`7b2e0a63e2a925ce722e217aa1e8569b3a115632`), parent `672c1b492192b07edb483d99378857ccdfaf2e25`, tree `1f9b911f4e1ef0b1e55eaa78ada38750ee54a424`.

## 05E · IMPLEMENTING

Plan, 2026-12-11. Reuse Composition's existing save/discard/cancel state machine and atomic writer for native New, Open, Save and Save As. Keep the React v1 contract and file format. The existing dialog must serialize decisions and prevent project replacement after cancellation or failed save. Expose Arrangement transport controls, callback-observed position and explicit tick seek from both native views. Preserve Space for clip preview in the roll and Arrangement play/stop on the timeline. Keep fixed tempo, loop and cue session-local. Preserve exclusive DeviceRender ownership and the Live Arranger priority contract. Reuse the 05D.5 replay budgets and compare the matched timeline and roll workloads. Exercise clean/dirty file lifecycle, validation, failed save/open, project epoch, keep-alive cancellation, transport cross-view continuity and isolated signed desktop save/reopen. Defer workspace restoration, tempo maps, schema changes and React retirement.

### 05E · AUTOMATED-QUALIFIED / HUMAN-PENDING

2026-12-11. Native project file flow and shared Arrangement transport qualified. Corrected two distinct qualification issues. The initial added fixture used the wrong instrument type and unsupported identity operators. The first desktop layout covered the note count. Existing type contracts and the corrected layout build passed Release 9/9, fallback 8/8, native-only, frontend 4/4, focused ASan/UBSan 3/3 and six matched replays. Signed desktop verified Save As, dirty New and Open decisions, dirty quit, view switching with Arrangement active and tick seek. Reopen recovered the intended edited copy and the original hash remained unchanged. Dense timeline p95/p99 was 0.616/0.744 ms. [Evidence and persistent signed build](architecture/global-transport-project-05e.md). Proceed to the 05F catalogue assessment.

05E checkpoint `checkpoint/overnight-05e` (`97c7b0db59a99a53d2dfc91f44e63547f32aa9ef`), parent `7b2e0a63e2a925ce722e217aa1e8569b3a115632`, tree `ac498b8b6560e7555d7931722ba00cf4b9517111`.

## 05F.1 · IMPLEMENTING

Plan, 2026-12-11. Extend the existing native Add Track and Change Instrument chooser with keyboard search across instrument name, vendor and format, an explicit no-match state, visible result counts, and bounded scan failure details. Preserve stable catalogue identity, existing plugin readiness, rescan, retries and editor lifetime. Queries use the cached catalogue revision only on the message thread. Require no project/roll rebuild, no callback touch and no schema change. Verify filtering, failure/timeout isolation, unchanged assignments, editor lifetime, Release/fallback/native-only, focused sanitizers and signed desktop regressions against 05E. Effect-chain rendering has no prepared lifecycle contract today. Audit it separately before deciding if that part of 05F is eligible.

### 05F.1 · AUTOMATED-QUALIFIED / HUMAN-PENDING

2026-12-11. Release 9/9, embedded fallback 8/8, native-only, frontend 4/4, ASan/UBSan 3/3 and matched signed replays passed. Signed desktop verified no-match disabling, an Apple AU search and assignment, VST3 format search and replacement, editor opening and a seeded scanner failure detail. The project hash remained unchanged. Thirteen chooser samples ranged from 0.078 to 0.391 ms for menu rebuild on control. Dense timeline p95/p99 was 0.593/0.680 ms. [Build and evidence](architecture/native-plugin-catalogue-05f.md).

## 05F.2 · BLOCKED

2026-12-11. The project model and codec retain effect insert descriptors. The current instrument binding and prepared render plan cannot execute insert chains. No prepared lifetime, placement relative to gain/summing, bypass/tails, channel policy or real plugin latency contract exists for that path. The runbook prohibits choosing this architecture unattended. Stop implementation here. Next action is owner approval for a detached track-insert plan or an explicit deferral and progression to 05G with supported mixer paths. 05G–05J have no implementation in this run. [Decision and proposed qualification](architecture/native-plugin-catalogue-05f.md#05f2--effect-processing-decision).

05F.1 checkpoint `checkpoint/overnight-05f1` (`82219615f71888860d89036496c73dc5d8841241`), parent `97c7b0db59a99a53d2dfc91f44e63547f32aa9ef`, tree `2b1fa270e81bb2aa51b64abea1ea32fca6b8db89`.

## 05F.2 · IMPLEMENTING

2026-12-11. Owner authorized detached track-insert architecture, implementation and unattended progression subject to qualification. Verified 05F.1 checkpoint `8221961`, active `handoff/keys-stage5-complete` at `1503e47` and empty real index. Audit traced stored insert IDs/state, isolated catalogue, JUCE queue, engine source segmentation and delay plan, preview/Arrangement slot and Live Arranger priority. [ADR 0005 and staged gates](adr/0005-prepared-track-inserts.md). Begin the detached render path and deterministic fixture before Composition or desktop integration.

05F.2 engineering checkpoint, 2026-12-11. The detached render path and initial Release fixtures passed. The owner now binds ordered stereo JUCE effects by existing slot IDs, writes states through the current schema, and uses the existing structural history and stopped detach fence. Added fixtures for actual insert latency, non-commutative order, bounded natural end, active-playback load failure and commit, retired editors, reopen and stale completion. Initial signed desktop showed that the effect chooser was requested before its preceding AppKit sheet detached. The chooser transition now defers to the next message-loop turn. Rerun signed desktop and callback/performance qualification before provisional checkpoint.

### 05F.2 · BLOCKED

2026-12-11. Release 9/9, fallback 8/8, native-only, frontend 4/4 and ASan/UBSan 5/5 passed. Corrected the signed build's Add Effect sheet and verified Apple AULowpass prepared. FabFilter Micro was discovered in the isolated scanner, then stalled during in-process VST3 controller initialization. Sampled the main-thread stack through JUCE into the vendor binary and a filesystem open. Terminated only the stalled disposable process after confirming its project file still matched the fixture. Saved the signed candidate, scoped patch and logs. No milestone commit and no 05G–05J work. [Blocker and continuation](architecture/prepared-track-inserts-05f2.md).

### 05F.2 · BOUNDED INVESTIGATION COMPLETE / QUALIFICATION BLOCKED

2026-12-11. Verified preserved 05F.2 build, project and patch hashes, code signature and qualified parent `8221961`. The new opt-in arm64 probe ran the exact JUCE effect loader in separately bounded, write-protected children. Apple AULowpass, the deterministic VST3, iZotope Ozone Imager 2 and iZotope Vinyl passed discovery, preparation and 32-block processing in both verified homes. Micro returned from instantiation and was rejected because it advertises MIDI input. The earlier desktop controller hang remains unexplained and cannot be contained by an in-process timeout. A hung-child control was sampled and reaped in 5.004 seconds. No production admission change, milestone commit or dependent phase. Await owner direction on residual-risk preflight versus live initialization containment. [Matrix and evidence](architecture/prepared-track-inserts-05f2.md#bounded-instantiation-follow-up).

## 05D.1–05F.1 · HUMAN-ACCEPTED FOR REPORTED INTEGRATED WORKFLOW

2026-12-11. Owner reported all 15 manual checks passed on the qualified 05F.1 integrated build. Verified the existing provisional checkpoint objects and parent chain from `6e1b843`: 05D.1 `a51aacc`, 05D.2 `4e69c52`, 05D.3 `69e2a24`, 05D.4 `672c1b4`, 05D.5 `7b2e0a6`, 05E `97c7b0d`, 05F.1 `8221961`. Acceptance is recorded in documentation without modifying any checkpoint refs or commits. [Criterion-by-criterion reconciliation](06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1). The 05F.2 qualification block is separate.


### 05F.2 · SIGNED RESTORE COMPARISON / QUALIFICATION BLOCKED

2026-12-11. Protected signed desktop runs with no inserts and with a seeded Micro insert completed 360 Arrangement replay steps and quit normally. A Vinyl control completed navigation twice and stayed in the AppKit event loop after automatic quit. With explicit discard in the existing placement replay, Vinyl completed 130 steps and exited normally. Every disposable project hash was unchanged. The original Micro Add Effect stall is still unexplained. No production policy, milestone checkpoint or dependent phase changed. [Signed restore comparison](architecture/prepared-track-inserts-05f2.md#signed-desktop-restore-comparison).

### 05F.2 · ISOLATION FEASIBILITY COMPLETE / ARCHITECTURE APPROVAL PENDING

2026-12-11. Owner rejected gated in-process loading as the final architecture and authorized isolated research. Audited the JUCE loader/scanner, Composition owner, detached insert candidate, prepared plans, compensation and DeviceRender. Proposed persistent per-track JUCE insert workers. The standalone arm64 fixture completed 32 matched 48 kHz configurations at 64–512 frames. One crossing added one logical quantum (1.333–10.667 ms). Across 22,496 timed iterations there were four late route blocks in the grouped four-track/64-frame case, zero input drops and zero callback execution overruns. The eight-track/16-effect case measured 11.04–13.67 µs p99 host work with per-track workers and 2.08–4.17 µs grouped. Per-track worker CPU was 36.37–40.91% of a core including startup. Grouped CPU was 6.92–7.39%, with a larger observed failure radius.

Optimized and ASan/UBSan fixtures passed controlled initialization timeout, incumbent survival on failed replacement, stale responses, synthetic editor close, deadline overrun, crash, forced termination and new-generation restart. The simulated unaffected route continued. Persistent JUCE vendor processing, AU/VST3 editor lifecycle, device deadlines and physical latency remain open. Raw evidence and binaries are in `~/Applications/Keys DAW - Phase 05F.2/hosting-isolation-research/`. Reverified the original signed diagnostic app, fixture and patch. The active branch, index and checkpoint refs were preserved. Production paths remain unchanged and `8221961` remains latest qualified. Stop at the ADR approval gate. [Proposed ADR](adr/0006-isolated-plugin-hosting.md) · [Full comparison, measurements and plan](architecture/isolated-plugin-hosting-05f2.md)

## UI-08 production integration · PLANNED / APPROVAL PENDING

2026-12-11. The owner selected macOS-first production development and runtime qualification while retaining Windows portability. UI-08 remains owner-accepted at `611f4c1`. WIN-01 is **CROSS-BUILD-PASSED / RUNTIME-DEFERRED**. The portable package checksum was verified again. Preserve WIN-01 source, shaders, adapters and evidence. Run applicable Windows x64 cross-build regressions and defer physical testing and WIN-02 until hardware is available. Completed source and target-membership audit and proposed staged plan. No production implementation or new qualification occurred. 05F.2 and ADR 0006 remain open. 05G–05J have not advanced. [Production integration](architecture/keysui-production-integration.md)

## 05F.2 · ADR 0006 decision proposal expanded / APPROVAL PENDING

2026-12-11. Owner approved macOS-first development and the approved UI-08 design's production integration direction. Reviewed the original signed desktop stack, protected instantiation and restore diagnostics, pinned JUCE lifecycle source and raw paced IPC matrix. Phase 05F.2 remains blocked. The proposal recommends one persistent JUCE worker per track insert chain, a fixed one-quantum budget and staged insert-only opt-in rollout. No hosting or production UI code changed. Preserve `8221961`, UI-08 `611f4c1`, the diagnostic artifacts, and applicable Windows cross-build gates. After 05F.2 qualification, the sequence is 05G → 05H → 05I → integrated production qualification → 05J readiness. [Decision and evidence](adr/0006-isolated-plugin-hosting.md)

## 05F.2 · ADR 0006 APPROVED / DISCONNECTED IMPLEMENTATION

2026-12-11. Owner approved one persistent JUCE worker per eligible track insert chain, at most one additional device quantum and an insert-only opt-in scope. Start a standalone target under `experiments/plugin-process`, reusing the pinned loader and prepared stereo chain. No production target links this experiment. The retained signed candidate and qualified checkpoint `8221961` remain preserved. Stop for review of disconnected evidence and the exact attachment plan. 05G remains gated on full 05F.2 qualification and acceptance.

Release implementation checkpoint. The standalone supervisor successfully created protected persistent JUCE children with the retained deterministic VST3, AULowpass and Vinyl. The children prepared, processed blocks, captured/restored state, opened/closed floating editor windows and exited. Micro returned from load and was rejected by the no-MIDI-I/O contract. The fault harness passed incumbent continuity, malformed/stale work, crashes, timeouts and restart. The shared wire header cross-compiled as Windows x64 PE. This is compile evidence only. Final matrix and sanitizer evidence are tracked separately.

### 05F.2 · DISCONNECTED FUNCTIONAL EVIDENCE / ATTACHMENT BLOCKED

Release and focused ASan/UBSan probes passed real AU/VST3, ordered chains, state, editor lifecycle and injected worker fault cases. The 60-row short performance screen recorded 12 rows with missing route output and 549 input drops in total. The fixed-poll 60-second 16-track 48 kHz/64-frame fixture also missed and dropped blocks. No production callback or saved project changed. Persisted the diagnostic build and raw logs and prepared a conditional attachment plan. The one-quantum/resource gate remains open. [Worker evidence](architecture/disconnected-insert-worker-05f2.md) · [Attachment proposal](architecture/track-insert-worker-attachment-05f2.md)

Follow-up checkpoint. Both fixed and cadence polling failed the matched 60-second 48 kHz/64-frame 16-track nominal run. Lifecycle-inclusive worker CPU was 352.5% and 70.3% of a core respectively, with missed output and input drops in both. The corrected instrumented rerun separated worker pickup from DSP and identified hundreds of still-pending outputs plus downstream sequence rejection after input gaps. Release and focused ASan/UBSan reruns each passed 8/8 functional cases. The architecture and documentation are ready for disconnected review. Do not seek production attachment until the one-quantum gate, steady resource policy and safe sequence recovery qualify.

### 05F.2 · DISCONNECTED SCHEDULING AND RECOVERY INVESTIGATION

Preserved the exact pre-recovery experiment source alongside existing fixed/cadence binaries and raw failed runs. ADR 0006 and the existing nominal delivery gate govern this comparison. The experiment stays disconnected from all production paths.

Recovery implementation checkpoint. The wire v2 host publishes its consumption watermark without reclaiming worker-owned slots. The worker discards expired jobs, resets chain history on missing input and accepts a later valid sequence at its original deadline. Release and focused ASan/UBSan passed the new single-gap and three-block recovery checks. JUCE source review then identified VST3 reset deactivation/reactivation, so the follow-up variant moves reset to the child message thread with DSP quiescent. Keep early scheduling measurements separate from the follow-up variant.

Sustained target checkpoint. The final 48 kHz/64-frame/16-route fixture missed/dropped 335/33 under fixed polling, 2,369/905 under Mach time constraint, and 2,030/498 under post-endpoint event notification. Zero rejected-at-read blocks and every observed loss episode recovered in all three. Release and focused ASan/UBSan each passed 8/8 final command cases. The unchanged nominal gate is still blocked. [Scheduling and decisions](architecture/insert-worker-scheduling-05f2.md)

### 05F.2 · GAP RECOVERY EXERCISED / NOMINAL DELIVERY FAILED / ATTACHMENT BLOCKED

The 60-row short screen yielded 53 clean rows. The 16-track/64-frame CPU-contention row failed with 1,591 missing outputs and 546 dropped inputs, and all 233 episodes recovered. The four-track/512-frame AU→VST3 editor workload passed 60 seconds, then missed 4,542 outputs and dropped 620 inputs in its 120-second repeat. The watchdog suppressed all four routes. All four children still had resident memory at the end-of-run sample. The trigger below the watchdog boundary remains unresolved. The full sustained sweep was not attempted after the unchanged mandatory target failed. Retained the matched build and all logs, kept 05G blocked, and stopped at the attachment gate. [Readiness decision and evidence](architecture/insert-worker-scheduling-05f2.md)

### 05F.2 · BOUNDED DEPENDENCY REVIEW / OWNER DECISION PENDING

Preserved previous workers, failed sustained evidence and both checkpoint refs. Wire v3 added disconnected watchdog stage and oldest-job telemetry and separated the legacy predicate from confirmed pending age. Release and focused ASan/UBSan exercised a simultaneous processing/reset hang with incumbent continuity. Two disposable processes independently retrieved and joined the same default device's Core Audio workgroup. Neither exercised device rendering or a worker-transported capability. The source audit and proposed parallel branch strategy are ready for owner review. No downstream production or worker attachment started. [Investigation](architecture/insert-worker-dependency-investigation-05f2.md) · [Proposed roadmap](architecture/parallel-daw-dependency-review.md)

### Parallel development · OWNER APPROVED

2026-12-11. Track B started in the separate Keys-Core-DAW worktree from 8221961. Track A retains the existing research checkout and disconnected ADR 0006 qualification. Approved policy preserves descriptors and blocks affected playback when active inserts cannot run. Any explicit temporary dry audition must qualify separately. Checkpoints and real research index preserved.

### 05G.1 · macOS CANDIDATE / HUMAN-PENDING

Track B implemented stopped mixer edits, shared undo and persistence, Project render metering and conservative unavailable-insert admission in the separate Keys-Core-DAW worktree. Release 9/9, fallback 4/4, frontend 4/4, focused sanitizer 3/3 and native-only build passed. Prepared an isolated checkpoint tree and persisted the signed build, evidence and manual instructions under `~/Applications/Keys DAW - Phase 05G.1`. Windows MSVC, physical device timing/listening and owner acceptance remain open. No worker attachment or 05H work began.

Track A independently requalified the existing v3 fault cases and repeated the 60-second fixed-polling target. It still failed nominal delivery with 302 missing outputs and 22 dropped inputs. [Track A ledger](TRACK-A-EXECUTION.md)

Signed desktop follow-up. Initial baseline and candidate replays completed. The quiet baseline repeat completed, and the candidate timed out on direct and LaunchServices repeats. The latter stopped progressing at frame 216 while the sampled AppKit message loop and timer remained active. Root cause and desktop repeatability remain open. 05G.1 is a signed candidate and remains HUMAN-PENDING. The uncommitted isolated tree preserves the scope for review.

### 05G.1 · Qualification follow-up

Preserved the signed owner build and tree `e4ba5f8`. Track B repeated Release 9/9, fallback 4/4, frontend 4/4, focused ASan/UBSan 4/4 and native-only successfully. The WIN-01 isolated showcase cross-build passed again. Separately signed instrumentation and a bounded runner retain progress, window state and GPU-acquisition diagnostics for matched repeats without changing the owner build. See the Track B ledger, MSVC decision proposal and 05G.2 design plan. 05G.1 remains HUMAN-PENDING.

### 05G.1 · Windows gate deferred

On 2026-12-12 the owner approved deferring the production Windows MSVC build gate for macOS-first 05G.1. Windows production compilation and runtime qualification are **DEFERRED**. Retain platform-neutral tests, applicable WIN-01 cross-builds and the shared portability requirements. Signed replay investigation remains active. Tree `e4ba5f8` and baseline `8221961` remain preserved.

### 05G.1 · Matched signed replay complete / HUMAN-PENDING

2026-12-12. Both separately signed diagnostic builds and both exact Release builds passed 6/6 each across direct and LaunchServices runs. All 24 matched replays completed with zero deferred submissions and unchanged fixtures. Both deliberate visibility controls paused on a pending zoom with live timers and resumed after activation. The historical frame-216 failure remains unclassified. Production source, owner-test candidate and both worktree heads are unchanged. Windows production compile and runtime are deferred by owner decision. Stop for 05G.1 acceptance. [Track B investigation](../../../Keys-Core-DAW/docs/engineering-handoff/architecture/arrangement-signed-replay-05g1.md)

### 05G.1 · Owner meter follow-up / HUMAN-PENDING

Owner reported 16 passed, one failed gain comparison and nine pending. Confirmed correct deterministic gain scaling and fixed stale peak reinstatement after clear. The original app and tree remain preserved. Use the separate 05G.1 Meter Correction build and disposable checklist for the retest. [Meter investigation](../../../Keys-Core-DAW/docs/engineering-handoff/architecture/mixer-meter-correction-05g1.md)

### 05G.1 · OWNER ACCEPTED

The corrected signed candidate passed 26/26 human checks. The descriptor preservation probe passed on track and bus chains, with exact order and binary opaque payloads. Isolated-index checkpoint `checkpoint/keys-05g1` at `06e9eb2` preserves the accepted app source. Windows production compile/runtime remain deferred. The overlapping native diagnostic caption is open for 05I. Keep the old frame-216 replay timeout as an unclassified observation. 05G.2 authorized in Track B.

### 05G.2 · macOS candidate / HUMAN-PENDING

Prepared live coefficients with bounded publication, audio-block adoption, 5 ms ramps, shared gestures and live mixer undo/redo. The signed candidate passed the matched Arrangement and dense editing replays. Tests and synthetic performance evidence reside under `~/Applications/Keys DAW - Phase 05G.2`. No worker attachment, 05H, or 05G.2 acceptance checkpoint. [Track B design and results](../../../Keys-Core-DAW/docs/engineering-handoff/architecture/live-mixer-controls-05g2.md)

### Christmas Live CL-01 · rehearsal candidate / HUMAN-PENDING

Preserved at `a03484a` from accepted `06e9eb2` in the separate Keys-Christmas-Live worktree. Signed macOS Release passed WAV import, desktop transport/save smoke and three replay runs, including a relocated project without its source file. Release 9/9, embedded fallback 4/4, frontend 4/4, UBSan 3/3 and native-only build passed. ASan startup deadlocked before test code. Owner listening, church rig rehearsal and physical timing remain open. Track B 05G.2 remains HUMAN-PENDING separately. Track A remains disconnected.

### Christmas Live CL-02 · bounded rehearsal candidate / HUMAN-PENDING

2026-12-14. Isolated-index checkpoint `16aba84c` (parent `a03484a`), separate Keys-Christmas-Sync worktree. Signed Arrangement fixture replays 2/2, desktop tempo controls exercised on disposable fixtures, Release 9/9, fallback 4/4, frontend 4/4, focused UBSan 3/3 and native-only build passed. ASan runtime still times out on its trivial startup reproducer. Desktop scene integration and live Stretch remain unqualified, with physical timing, acoustic quality and owner rehearsal pending. [CL-02 report](../../../Keys-Christmas-Sync/docs/engineering-handoff/architecture/christmas-live-cl02.md)
