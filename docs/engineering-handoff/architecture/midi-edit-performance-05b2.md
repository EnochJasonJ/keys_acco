# Phase 05B.2 · MIDI edit transaction performance

**Scope** Profile and optimize the existing AdjustNotes path on the control thread. The document, history, renderer, preview handoff, React v1 state and persistence format retain their existing contracts. The production macOS workspace remains opt-in. [Phase 05A and 05B.1](keysui-phase-05.md) · [Application ownership](application-core.md)

## What the profile found

`Workspace.mm::finishDraft` builds the captured command on mouse-up. React v1 `adjust` decodes its payload into the same `Composition::execute` overload. On the JUCE message/control thread, Composition checks epoch, busy state and the active revision. `MidiEditService::commit` checks the target again, copies the current MIDI source into a private candidate, resolves IDs, applies signed deltas, appends one immutable revision and records one history entry. `ClipLibrary::appendRevision` validates the candidate and linked instance ranges. The authoritative commit completes there.

If preview is active, `Composition::publishEdit → changed → CompositionPreview::update` reclaims control-owned retired data, prepares a `PreparedMidiClip`, then calls `MidiRevisionPlayer::publish`. Preparation validates note inputs, projects trimmed onsets and releases and sorts them by tick, release before onset, then ID. DeviceRender adopts the already prepared data via the existing loop handoff. The edit path builds no new `RenderPlan`. The plan counter was zero in every timed edit. Plan construction belongs to preview start. Playback publication was around one microsecond or less at the measured percentile, with very small variations caused by reclaiming a superseded pending entry.

After the command, KeysUI takes an immutable workspace snapshot and binds the new revision into `PianoRollView`. Indexing and drawing projection are UI-thread work. React's existing v1 state path constructs complete rows for the current clip on the message thread. The matrix measures that C++ construction independently. WebView delivery and JavaScript painting are outside the timing.

At 262,144 notes and full selection, the baseline median running owner took 34.008 ms. Its largest parts were 16.266 ms in full revision validation, 10.183 ms in selection plus application and 7.371 ms in preview preparation. The MIDI copy took 0.133 ms. History and publication were each below 0.001 ms at median. One-note edits already paid the full-revision validation and preview costs. Increasing selected count primarily increased the two membership scans. Native snapshot time was negligible, whereas native indexing and React state construction scaled separately with the revision size. [Owner and validation](../../../src/Composition.cpp) · [MIDI edit service](../../../src/project/MidiEditService.cpp) · [Preview compilation](../../../src/editing/MidiRevisionPlayer.cpp)

## Changes

- `validatedMidiWatermark` validates note and channel-event values while tracking IDs and the exact maximum. Strictly ascending IDs across both streams require no temporary ID container. For unordered streams, one contiguous sorted ID vector detects all collisions, including note/event collisions and old files with mixed IDs. Validation preserves original vector order, legacy high-water derivation, unsigned bounds and linked instance checks. The same validator is used by file validation and append.
- `adjustNotes` sorts requested IDs once and rejects duplicates. For strictly increasing source IDs it walks the candidate and sorted selection together. For arbitrary source order it uses a single membership-and-mutation scan. A missing ID or invalid result rejects the private candidate. Existing undo, redo and no-op behaviour continue through `MidiEditService`. Quantize, copy, paste and delete retain their existing selection and edit semantics.
- `diagnostics/MidiEditTiming.h` captures control-side stages when the benchmark or opt-in KeysUI telemetry requests it. Disabled captures do not read the clock. The callback does not use the diagnostic. The real desktop replay logs `keysui_note_stages_us` and the separate `keysui_note_refresh_ms`, preserving the original release timer endpoint. No worker, shared mutable document, lock or audio-thread allocation was introduced.
- A Release scratch comparison evaluated stable event sort and split onset/release sort plus merge. In a 262,144-note microbenchmark with the same event order, split/merge was about 3.59 ms versus 6.36 ms for the original on staggered input, but 23.30 versus 23.04 ms on shuffled input and required merge scratch. Stable sort measured 4.54 ms staggered and 24.53 ms shuffled. These are standalone measurements and neither change was promoted. The original preview ordering and resource model remain in the app.

## Matched scaling matrix

MacBook Air M5, arm64 macOS 26.6 (25G72), Release, pinned local toolchain. The enabled `KeysHostedProjectTests --bench-adjust 64` used five sizes and one, eight, 128, half or all selected notes. Each cell has 64 samples after four warmups. IDs are ascending in the file and selected evenly across the clip, with the request reversed. Every gesture moves 17 ticks and one semitone. The same file is reopened every 16 iterations to bound test history. Direct commit uses a private copy of the same one-revision fixture with setup untimed. The running owner uses the built-in preview on a fixture 48 kHz/512-frame device, with block processing outside the timed intervals. The native refresh endpoint is snapshot plus `PianoRollView::bind` on a headless roll. The desktop traces below include actual window refresh and active selection handling.

All durations are milliseconds. p95 and p99 use linearly interpolated sample percentiles. With 64 observations, p99 characterizes the observed tail. The full CSV includes p50/p95/p99/max for every stage, both endpoints and variants. The whole process used 408.89 MiB peak RSS before and 395.08 MiB after (`/usr/bin/time -l`, includes parsing, prepared and retained revisions, both UI projections and test setup). There is no per-edit allocation counter in this run. Ascending validation removes the former per-ID tree allocations; unordered validation uses one contiguous vector.

| Notes | Selected | Stopped service before → after p95 | Running owner before p50/p95/p99/max | Running owner after p50/p95/p99/max | Native refresh p95 after |
|---:|---:|---:|---:|---:|---:|
| 1,024 | 1 | 0.037 → 0.003 | 0.054/0.063/0.071/0.072 | 0.023/0.026/0.036/0.052 | 0.023 |
| 1,024 | 8 | 0.041 → 0.002 | 0.052/0.058/0.067/0.078 | 0.021/0.023/0.028/0.029 | 0.022 |
| 1,024 | 128 | 0.042 → 0.003 | 0.059/0.075/0.083/0.094 | 0.022/0.023/0.035/0.042 | 0.021 |
| 1,024 | 512 | 0.047 → 0.003 | 0.063/0.074/0.086/0.088 | 0.023/0.027/0.037/0.046 | 0.020 |
| 1,024 | 1,024 | 0.053 → 0.005 | 0.066/0.070/0.076/0.080 | 0.024/0.024/0.032/0.033 | 0.020 |
| 4,096 | 1 | 0.134 → 0.006 | 0.207/0.223/0.253/0.287 | 0.088/0.093/0.143/0.145 | 0.058 |
| 4,096 | 8 | 0.139 → 0.007 | 0.213/0.233/0.237/0.238 | 0.088/0.093/0.095/0.095 | 0.060 |
| 4,096 | 128 | 0.162 → 0.008 | 0.240/0.258/0.274/0.274 | 0.090/0.103/0.126/0.127 | 0.060 |
| 4,096 | 2,048 | 0.206 → 0.012 | 0.282/0.330/0.348/0.356 | 0.099/0.134/0.167/0.170 | 0.056 |
| 4,096 | 4,096 | 0.222 → 0.018 | 0.288/0.307/0.325/0.343 | 0.098/0.102/0.114/0.114 | 0.058 |
| 16,384 | 1 | 0.629 → 0.025 | 0.959/1.032/1.077/1.131 | 0.372/0.396/0.430/0.433 | 0.205 |
| 16,384 | 8 | 0.654 → 0.027 | 0.969/1.009/1.017/1.023 | 0.371/0.378/0.404/0.405 | 0.210 |
| 16,384 | 128 | 0.750 → 0.029 | 1.082/1.177/1.267/1.272 | 0.383/0.429/0.519/0.521 | 0.209 |
| 16,384 | 8,192 | 0.983 → 0.048 | 1.419/1.537/1.605/1.690 | 0.472/0.538/0.601/0.603 | 0.211 |
| 16,384 | 16,384 | 3.029 → 0.068 | 1.371/3.357/5.114/6.786 | 0.412/0.435/0.441/0.442 | 0.201 |
| 65,536 | 1 | 3.867 → 0.107 | 5.075/5.680/5.909/5.964 | 1.739/1.822/1.877/1.932 | 0.809 |
| 65,536 | 8 | 3.398 → 0.121 | 4.911/5.203/5.428/5.733 | 1.743/1.791/1.801/1.811 | 0.814 |
| 65,536 | 128 | 3.819 → 0.128 | 5.437/5.704/5.745/5.777 | 1.776/1.816/1.875/1.942 | 0.806 |
| 65,536 | 32,768 | 5.177 → 0.202 | 7.017/7.194/11.338/18.297 | 2.163/2.217/2.304/2.308 | 0.789 |
| 65,536 | 65,536 | 5.376 → 0.294 | 6.943/7.135/7.172/7.204 | 1.913/1.972/2.023/2.023 | 0.815 |
| 262,144 | 1 | 19.954 → 0.451 | 24.474/28.023/28.963/29.208 | 7.622/7.782/7.828/7.830 | 3.175 |
| 262,144 | 8 | 17.841 → 0.500 | 24.611/25.167/25.481/25.500 | 7.655/7.760/7.884/8.035 | 3.152 |
| 262,144 | 128 | 19.250 → 0.512 | 26.142/26.785/27.053/27.244 | 7.723/8.314/8.525/8.725 | 3.068 |
| 262,144 | 131,072 | 26.409 → 0.821 | 33.119/34.372/39.647/47.421 | 8.345/8.658/8.724/8.741 | 3.089 |
| 262,144 | 262,144 | 27.146 → 1.144 | 34.008/34.763/35.188/35.197 | 8.342/8.555/8.807/8.824 | 3.176 |

For single/eight-note edits the optimized p95 for owner plus native snapshot/index was 0.151/0.152 ms at 4,096 notes and 2.621/2.576 ms at 65,536. At the largest size it was 10.941/10.880 ms, still above the 8 ms goal for the combined work. C++ React state construction on the largest full-selection run was 19.569 ms p95 before and 19.765 ms after, with the same complete v1 payload. The running undo endpoint was 30.186 ms p95 before and 13.481 ms after in that case.

### Largest full-selection stage p50 / p95

| Control-side stage | Before (ms) | After (ms) |
|---|---:|---:|
| Admission | 0.001 / 0.001 | <0.001 / <0.001 |
| Target validation | <0.001 / <0.001 | <0.001 / <0.001 |
| Candidate MIDI copy | 0.133 / 0.147 | 0.146 / 0.159 |
| Selection setup and baseline lookup | 5.174 / 5.228 | 0.378 / 0.388 |
| Mutation and membership scan | 5.009 / 5.113 | 0.399 / 0.422 |
| Revision materialization/append | 16.355 / 16.760 | 0.217 / 0.224 |
| Of which payload validation | 16.266 / 16.670 | 0.217 / 0.224 |
| Undo-history record | <0.001 / <0.001 | <0.001 / <0.001 |
| Audio render-plan rebuild during edit | 0 / 0 | 0 / 0 |
| MIDI audition preparation | 7.371 / 7.822 | 7.193 / 7.400 |
| Of which playback IDs and sort | 0.242 / 0.250 | 0.242 / 0.253 |
| Of which playback event sort | 5.827 / 6.285 | 5.648 / 5.869 |
| Prepared revision publication | <0.001 / 0.001 | <0.001 / <0.001 |
| Native snapshot | 0.002 / 0.002 | 0.001 / 0.001 |
| Native revision index and projection | 3.169 / 3.229 | 3.133 / 3.175 |
| React v1 state construction | 19.068 / 19.569 | 19.263 / 19.765 |

## Production desktop replay

Two matched Release runs per fixture and variant, alternating launch order. AppKit/SDL window, built-in 60 Hz display, production preview on the MacBook Air speakers at 48 kHz/512 frames. Each run applied one move and one resize with 90 draft frames each and discarded the disposable edit. Steady draft metrics exclude each gesture's initial selection upload. Release measures finalization through the owner return. The post-command UI refresh and presentation are separate.

| Fixture | Move / resize draft p95 before | Move / resize draft p95 after | Release range before | Release range after |
|---|---:|---:|---:|---:|
| 8,192 dense notes | 0.570 / 0.591 ms | 0.613 / 0.600 ms | 2.016–2.212 ms | 0.722–2.149 ms |
| 262,144 notes | 0.463 / 0.478 ms | 0.440 / 0.429 ms | 43.413–63.983 ms | 20.317–23.356 ms |

All eight runs committed both edits, stopped real preview, discarded in-memory changes and shut down with zero deferred acquisitions. The optimized large desktop release includes a median 18.214 ms of preview preparation, of which 13.224 ms was event sorting. Actual post-release refresh took 8.930–11.154 ms, with a 9.309 ms median in view binding/index/projection under selection. The live workspace and headless matrix differ in their workloads and setup. The matrix's ~8 ms owner result does not substitute for the measured desktop release. No raw callback deadline, acoustic or hardware input-to-presentation result was collected. Keep the opt-in gate and the existing physical and assistive qualification limits.

## Reproduce and verify

Use the Release matrix from [Agent continuation](../AGENT-CONTINUATION.md#build-launch-and-measure). With KeysUI and hosted tests enabled, run the baseline and optimized Release copies serially on the same machine:

```sh
/path/to/baseline/KeysHostedProjectTests --bench-adjust 64 > baseline64.csv
/path/to/optimized/KeysHostedProjectTests --bench-adjust 64 > optimized64.csv
ctest --test-dir "$build" --output-on-failure
npm --prefix frontend test
```

Use an isolated copy of the working source plus the enclosed `baseline-only.patch` to recreate the instrumented baseline. The patch reverses only the two optimizations and keeps instrumentation and workload fixed. The evidence archive at `/private/tmp/keys-phase05b2.IbjfISEG/phase-05b2-evidence.zip` retains both CSVs, aggregate statistics, verification logs and the desktop runner. With the Phase 05 fixture generator, run the paired GUI measurement using `--keysui --keysui-replay-edits "--keys-project=$disposable"`. It makes no on-disk project changes.

Release CTest passed 9/9 with KeysUI and 8/8 in the disabled embedded build. The disabled native-only app built and Node passed 4/4. Debug ASan/UBSan passed 4/4 focused core suites, 2/2 workspace suites and the 182-step dense desktop edit replay, using `ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1`. ASan/UBSan covers the host C++/ObjC++ paths and excludes external SDL C/ObjC and commercial instruments. No new callback guard failure was reported.

The focused unordered-ID test verifies linked snapshots, duplicate/missing IDs, note/event collisions, group rejection after an earlier candidate note was altered, stable source order, exact undo/redo payloads and preservation of the ID allocator high-water mark. The existing hosted and viewport contracts cover typed/v1 parity, note move and both resize edges, Snap, selection, stale and busy outcomes, saves, and sample-exact loop adoption. The native matrix also exercises the existing Arranger and allocation guards within their automated scope.

## Phase 05B.3 proposal for approval

Add native note creation, deletion and duplication through the existing application owner. Reuse `InsertNote`, `DeleteNotes`, and the v1 `duplicate` operation's earliest-relative clipboard and next-grid placement. Route native and v1 through shared typed operations as needed. Preserve the v1 field defaults, duplicate placement and undo/redo. Duplicate should retain the current clipboard contents. No schema change, new transport, audio-thread work, or new project owner is needed.

Propose an explicit native pencil tool for click/drag creation, and roll-focused Delete and Command+D for selected notes. Capture epoch and target on gesture start and commit once. Specify selection after creation and duplication in the plan, including how new stable IDs are returned by the owner. Validate clip bounds and cancelled drafts, gate edit shortcuts when a text field has focus, and keep linked and independent revisions coherent. Add v1 parity, stale/atomicity, history, clipboard, Save/Reopen and preview tests. Desktop-check the tool and shortcuts, measure matched ordinary and large clips, and retain the current React/default-off rollback. Obtain approval before implementation.
