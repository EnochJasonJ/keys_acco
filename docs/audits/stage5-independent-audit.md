# Keys Stage 5 independent audit

## 1. Executive summary

**READY AFTER TARGETED FIXES**

The preserved checkout builds on macOS, all four Release native suites passed, and the embedded desktop app reopened a two-track project created without MIDI hardware. The native project model, prepared plans and generation-tagged playback provide a workable base for a scoped hosted-preview milestone. Before adding processors, Keys needs to protect unsaved work and stabilize the production callback and graph lifecycle. Full Arrangement/Session playback belongs to Stage 7.

| Critical | High | Medium | Low |
| ---: | ---: | ---: | ---: |
| 0 | 2 | 6 | 2 |

The five highest-priority findings are dirty quit (K01), device callback locking and scratch storage (K02), silent preview termination (K03), delay discontinuity on graph replacement (K04), and dense edit/save scaling (K05).

## 2. Repository and Git verification

Branch `handoff/keys-stage5-complete`, HEAD `e291ded64b8271909292c79666e1f995bc5d14a2`. Preservation commit `34016048312eb2b877e3fcba66ce852ff1d1f4ec` is the preceding commit. The only tracked difference from the checkpoint is the addition of `AGENTS.md`. The working tree started clean. The audit report is the only repository addition. Builds and the disposable MIDI file used temporary paths.

## 3. Verified implementation inventory

| Scope | Source and observed coverage |
| --- | --- |
| Legacy production arranger | `src/Main.cpp:1219–1254,1838–1886` owns device registration, recording and application lifetime. `src/Arranger.cpp:27–53,307–397` produces section playback, count-in and Drums/Bass from prepared style events. React Arrange and the selected clip editor rendered in the rebuilt application. |
| Hybrid scheduling | `src/session/LaunchScheduler.h:96–130,173` describes two-track sample-domain scheduling and half-open blocks. `src/engine/SessionHandoff.h:15–53,71–80` emits replacement events with fresh activation tokens. The fixture supplies MIDI events separately. |
| Engine and routing | `src/engine/RenderPlan.cpp:76–203` builds ordered bus paths, audibility and latency storage. `src/engine/AudioEngine.cpp:85–145,398–518` adopts plans, renders track and summing buffers, applies gain/pan and meters. Track transactions and identity are exercised by `tests/EngineTests.cpp:166–226`. |
| Composition and editing | `src/Composition.cpp:116–146,244–316,455–513` owns the native document and selected-clip workflow. `src/CompositionPreview.h:18–44,59–99` prepares a one-track graph and drives it with the revision player. `src/WebTransport.h:145–165` and the composition request handler validate versions. React sends edit intent and applies native revisions. |
| Persistence and compatibility | `src/project/ProjectDocument.cpp:163–320` validates and freezes the document. `src/project/ProjectFile.cpp:401–515` bounds input, parses, validates and writes via a sibling temporary file and rename. The legacy adapter and take committer have headless coverage. Native style recording still uses the legacy workflow. |

## 4. Native architecture findings

JUCE owns one window and a message-thread view. Preview teardown removes the device callback before destroying the preview. Style replacement similarly detaches the arranger before mutating its vectors. The preview is a separate callback sharing the device manager with the legacy renderer, and preview/arranger playback are mutually exclusive by policy. Legacy synthesizes from its own step loop, while composition uses prepared note events and an internal render clock. This is deliberate compatibility scaffolding with two timing and instrument paths to maintain.

`TrackEdits` and `SessionHandoff` preserve identities across model transactions and source switches. Production composition uses track creation and its own selected-clip handoff. The two-track Session adapter has no production timeline owner. The physical MIDI consumer, project recording integration, audio assets and full project transport are deferred. Extending preview by adding a device callback per instrument would multiply ownership and synchronization points. A shared render owner is the appropriate boundary.

### K01 — Dirty project can be discarded on application close · High · P0

**Evidence.** `src/Main.cpp:1865–1879` forwards close to quit and destroys the window. `src/Composition.cpp:470–477` guards New/Open only. Source-confirmed close path.

**Reproduce.** Draw a note in a disposable unsaved project, then close the window or quit from the OS. Exercise both routes separately.

**Impact.** User-created MIDI can be lost during normal exit.

**Resolution.** Centralize asynchronous Save/Discard/Cancel across quit routes. Keep the document open on cancellation or failed save.

## 5. Real-time safety and concurrency findings

The legacy render loop consumes prepared lists without growing them. Equal-tick Bass releases sort before attacks, and release matches a voice identity. The callback drains all due events, including concentrated imports. It also scans past obsolete events on immediate Fill. The 16,000-note legacy file cap bounds total list size, but there is no smaller per-block burst budget. No Keys-owned callback file I/O, network I/O or logging was observed in these paths. CoreAudio host time establishes the recording downbeat where available. Other targets use a high-resolution clock with estimated device output latency.

The experimental engine publishes a prepared plan through a one-slot mailbox and hands the old plan back for control-thread destruction. Delayed reclamation blocks subsequent swaps. Stop flushes voices, delay state, commands and chord state. Timed input is capped and checked for offsets and ordering. Wire dispatch reserves space for final note-offs and coalesces owners on the same port/channel/pitch. Revision playback tags generations, adopts at loop boundaries and emits replacement events on overflow. Production has no physical wire consumer and no general seek integration. The inspected handoffs depend on their single-producer/single-consumer contracts and quiescent destruction. A race detector and real-device restart stress remain outstanding.

### K02 — Device manager locks around rendering · High · P0

**Evidence.** `src/Main.cpp:1219–1250,1351` and `src/Composition.cpp:267–285` register and remove callbacks. Pinned JUCE 8.0.12 `modules/juce_audio_devices/audio_io/juce_AudioDeviceManager.cpp:1065–1102` takes the same mutex for callback removal and rendering, including temporary buffer sizing. Buffer growth can allocate if prior capacity is insufficient. This is a verified callback dependency. An audible dropout attributable to this path was not isolated.

**Reproduce.** Trace lock contention and scratch allocations while repeatedly switching preview and legacy playback, changing device configuration and increasing frame counts.

**Impact.** Callback deadlines depend on JUCE synchronization and scratch capacity alongside Keys-owned DSP. Headless allocation watchdogs bypass this layer.

**Resolution.** Keep a stable device render entry point and hand off prepared state. Audit the remaining JUCE wrapper behavior, preflight device capacities and measure actual callback deadlines before adding hosted processing.

### K03 — Preview can stop silently under edit pressure or density · Medium · P1

**Evidence.** `src/Composition.cpp:291–316` stops preview when publishing a revision fails and reports the edit through normal changed state. `src/editing/MidiRevisionPlayer.cpp:160–220` stops and marks an overflowing block. `src/CompositionPreview.h:83–99` renders the block but drops its overflow status and the engine result. A device restart at a different rate also clears running at lines 59–65.

**Reproduce.** Play a loop and make edits faster than pending revisions can be adopted. Separately preview a valid clip with more coincident events than the MIDI block can hold.

**Impact.** Playback can end while the edit succeeds. The user receives no diagnosis.

**Resolution.** Coalesce pending revisions on the producer side, retain deterministic cleanup on overflow, and relay a bounded stop reason for overflow, invalid blocks and device reconfiguration.

### K04 — Compensated paths lose delay history at plan swaps · Medium · P1

**Evidence.** `src/engine/RenderPlan.cpp:191–203` allocates fresh delay storage. `src/engine/AudioEngine.cpp:93–144` carries forward eligible voices and gains but switches to the new plan's delay state. Verified state discontinuity. Audible severity remains unmeasured.

**Reproduce.** Feed a signal through a delayed route and publish an otherwise equivalent plan mid-signal. Capture render output across adoption.

**Impact.** Compensation history and pending samples vanish. Hosted inserts would also need an explicit policy for processor tails and latency changes.

**Resolution.** Specify continuity for equivalent routes and a bounded transition or controlled restart for incompatible graph edits. Assert sample behavior on both sides of the swap.

## 6. MIDI and project integrity findings

The model separates content, instances and placements. Revisions share immutable payloads and changes to shared content are checked against linked instance bounds. Native edit tests cover stale targets, grouped edits, linked/fork behavior, undo/redo, ID persistence and recorded take conversion. The React client attaches epoch and expected clip revision. Clipboard operations use a project editor clipboard and native operations, including cut, duplicate, paste, quantize and velocity adjustment. Preview emits note events. Preserved controller data and physical MIDI interchange remain separate integration work. File tests cover malformed input and legacy conversion. Save/reopen on macOS was exercised through both file choosers. Power-loss durability, cross-platform overwrite and near-cap user workflows remain unverified.

### K05 — Dense edits and large saves impose synchronous full-payload work · Medium · P1

**Evidence.** `src/Composition.cpp:127–144,310–347` performs file operations and reconstructs every selected note tuple on the message thread for each changed state. `src/project/ProjectFile.cpp:447–515` does bounded file parsing and serialization. History retention and the file size limit constrain long edit sessions. `frontend/src/CompositionView.tsx:30–39` also rebuilds the note ID set on revisions.

**Reproduce.** Repeatedly edit a small selection in a dense clip, then save a project with many retained revisions near the file limit. Record message-thread duration, WebView frame times, file size and RSS.

**Impact.** Edit and file operations scale with total data and can stall interaction. Near the size cap, an otherwise valid editing session can become difficult to save. No desktop near-cap timing was measured.

**Resolution.** Measure first, then make persistence use immutable snapshots and bounded worker operations. Define history retention, and reduce bridge payload size where profiles show significant cost.

## 7. UI/UX findings

**Rendered desktop evidence.** Both workspaces use coherent graphite tones, compact system typography and distinct selection and transport states. Arrange aligns ruler, section markers and colored track regions. MIDI Project keeps the piano roll dominant with a visible pointer/pencil switch, grid, undo/redo, scrollbars and fixed velocity lane. The projects list clips only for the selected track. Returning to an existing track required selecting its clip again in the smoke test. Two Bass tracks displayed identical names. A focused clip can be previewed, with the control changing to Stop preview. Audio was not captured or listened to. The native open chooser worked on retry after Escape and switching workspace. The earlier apparent lack of response was insufficient to isolate a product defect.

### K06 — Command-A can select the entire WebView · Medium · P1

**Evidence.** In the running embedded app after selecting Clip 1, Command-A highlighted page content and the editor still reported zero selected notes. `frontend/src/CompositionView.tsx:81–107` handles the shortcut on a window listener. Native/WebKit key routing or focus ownership needs isolation.

**Reproduce.** In a populated MIDI Project click its clip row, press Command-A, then check the note counter and WebView text selection. Repeat with explicit canvas focus.

**Impact.** A normal DAW edit sequence such as select all then quantize can be interrupted.

**Resolution.** Define shortcut routing per editing scope across JUCE/WKWebView and test both clip-row and editor focus, including editable fields.

### K07 — Note grid lacks semantic keyboard editing · Medium · P1

**Evidence.** `frontend/src/PianoEditor.tsx:209–249,304–317` exposes one focusable, labeled canvas with pointer handlers. The desktop accessibility tree reported a single image for the note grid. `frontend/src/CompositionView.tsx:87–101` provides bulk shortcuts, with no per-note focus, pitch navigation or keyboard creation.

**Reproduce.** Tab to the editor and attempt to select, create or resize one specific note without a pointer.

**Impact.** Core composition tasks require pointer interaction.

**Resolution.** Provide a keyboard-navigable note selection and edit mode with announced position, duration and velocity.

### K08 — Piano roll scans off-screen notes during editing · Medium · P2

**Evidence.** `frontend/src/PianoEditor.tsx:140–153,194–200,219–223,252–285` uses viewport-sized Canvas and frame-scheduled redraw but scans all notes for drawing, hit testing and marquee. Hover scans are per pointer event.

**Reproduce.** Load 4k and larger clips, vary viewport coverage, and profile idle hover, marquee, drag and scroll on 60/120 Hz outputs.

**Impact.** Work increases with total notes at high zoom when few are visible. No dense WKWebView frame regression was measured here.

**Resolution.** Use time/pitch candidate indexing if representative frame profiles justify it. Keep drag updates local and one commit per gesture.

### K09 — Same-instrument tracks are visually indistinguishable · Low · P2

**Evidence.** Two Bass rows rendered with the same label. `frontend/src/CompositionView.tsx:134–142` presents track name as the identifier and `src/Composition.cpp:180–198` defaults it from the instrument.

**Reproduce.** Add two Bass tracks, give them distinct clips and navigate by track.

**Impact.** Track identification relies on list position.

**Resolution.** Generate distinguishable default names and expose name editing through the native model.

**Subjective recommendations.** Keep last clip context per track, use clear bar/beat distinction in the project ruler, and consider a visible cursor-centered zoom affordance. Treat these as workflow design choices. Contrast, min-size layout and screen reader interaction need separate desktop verification. Impeccable context launcher failed with permission denied, so this review used the checked-in design context, source and native screenshots. **Deferred scope.** Session launcher, full project mixer, cross-track transport and plug-in editors belong to later stages.

## 8. Build and test results

MacBook Air, Apple M5, 16 GB, arm64 macOS 26.6, AppleClang 21, CMake 3.22.1, pinned JUCE 8.0.12 with verified archive SHA-256. Release scheduler-only CTest passed. Full Release CTest passed 4/4 in 2.45 s.

| Suite | Result | Coverage inspected |
| --- | --- | --- |
| KeysSchedulerTests | Pass | Timing matrix, half-open cutoff, launch/override, queue pressure and callback heap watch |
| KeysProjectTests | Pass | Validation, legacy conversion/trace parity, recording and recorded voice cleanup |
| KeysEngineTests | Pass | Routes, mixer latency, saturation, ownership, swaps and retirement |
| KeysMidiEditTests | Pass | Gestures, validation, linked and independent clips, take conversion and revision playback |

Native-only and embedded Release applications built successfully. The embedded build included TypeScript and Vite. Debug ASan/UBSan CTest passed 3/3 (scheduler, engine and MIDI editing) in 4.33 s. The native-only build was not launched. Initial npm DNS failure was resolved by caching the locked dependencies and building offline. With MIDI input Off, created a new project, added two Bass tracks and one clip on each, drew two notes, switched tracks/clips, invoked marquee, Quantize, velocity drag, Undo and Redo, and saw native preview enter its playing state. Note creation, selection state, saved title, both tracks and two reopened notes were observed. Individual velocity and quantization deltas were not isolated during the desktop sequence. The native suites exercised those model operations. No measurement of audible preview, measured device timing, physical MIDI input, MIDI Learn or real-device legacy recording was made.

**Historical fixture independently rerun.** Both retained `check-phase12` binaries printed `FAIL: record clock and playhead start` and exited 1. The fixture source at lines 239–240 expects a positive epoch and bar zero after 1,024 frames. `src/Arranger.cpp:80–99,383–389` publishes the epoch at the downbeat following count-in. The retained baseline Arranger source and header hashes match the files at `checkpoint/stage1-pre-scheduler`. This rerun establishes a shared historical assertion failure. It used the retained binaries and did not freshly compile that external fixture.

## 9. Performance findings

Release, same M5 machine, headless workloads only. The paced driver runs 600 × 256-frame blocks at 48 kHz per mode (5.333 ms period). It clocks the render call with a steady clock and measures process CPU and peak RSS. Scheduled misses include host wake-up jitter. No CPU isolation was performed, and the embedded build could overlap these runs.

| Active configuration | Mean µs | p95 µs | p99 µs | Worst µs | Overruns / scheduled misses |
| --- | ---: | ---: | ---: | ---: | ---: |
| Legacy | 7.22 | 9.25 | 12.29 | 71.71 | 0 / 0 |
| Engine 0 | 1.52 | 2.46 | 5.25 | 11.46 | 0 / 0 |
| Engine 2 | 9.84 | 15.08 | 18.29 | 28.12 | 0 / 0 |
| Engine 8 | 18.51 | 39.62 | 42.08 | 59.04 | 0 / 1 |
| Engine 32 | 71.87 | 67.54 | 162.50 | 9,084.17 | 1 / 5 |

Active process CPU ranged from 0.275% to 1.186%, with 8.70–8.73 MiB peak RSS. Idle CPU ranged from 0.108% to 0.347%, with 8.70–8.75 MiB peak RSS. Idle 8-track recorded two scheduled misses and no render overruns. The 32-track outlier exceeded its buffer period. The benchmark does not distinguish OS preemption from DSP cost and does not include hosted processors, actual I/O or graph adoption timing. The median/tail shape and worst case should be reproduced on an idle machine with instrumentation before assigning cause.

Project small (4 tracks, 16,384 notes, 512 placements) and large (32 tracks, 131,072 notes, 4,096 placements) validation/freeze took 0.43 ms and 3.07 ms. RSS at document/snapshot was 9.031/9.109 MiB and 12.125/12.406 MiB. These are in-memory operations. The 4,096-note edit benchmark measured three-note gesture mean/p95 of 133.142/141.291 µs, preparation 34.080/40.834 µs and steady-state render p95 1.250 µs with and without the revision player. Peak RSS rose from 8.62 to 15.34 MiB with retained edits and freeze. No desktop load/save timing, dense UI frame distribution, sustained audio-device playback, end-to-end latency or live graph-change profile was obtained. The allocation guards observe instrumented C++ heap calls in exercised paths and cannot establish desktop callback safety.

## 10. Documentation discrepancies

### K10 — Handoff Git status describes the pre-preservation workspace · Low · P2

**Evidence.** `docs/engineering-handoff/00-START-HERE.md:39` and `07-KNOWN-ISSUES.md:7` describe a dirty `main`. Current clean handoff HEAD contains the application, frontend, tests and handoff. README still emphasizes legacy use and omits the editable project path.

**Reproduce.** Compare `git status --short -b` and `git diff --name-status 3401604 HEAD` with the handoff.

**Impact.** Incoming engineers can mistake tracked sources for at-risk untracked work or overlook the current editor entry point.

**Resolution.** Label the earlier Git statements as historical and publish the checkout/build path from the current handoff ref.

The handoff correctly distinguishes single-clip preview from full project playback and historical harness reports from portable CTest. Its historical performance and sanitizer observations refer to different runs and cannot substitute for this audit's measurements.

## 11. Stage 6 readiness

| Capability | Existing foundation | Required before shipping hosted preview |
| --- | --- | --- |
| VST3 and macOS AU | JUCE integration and pinned build | Declare supported platforms/formats, configure host builds and validate representative instruments and effects for each |
| Scanning | No production scanner | Keep discovery outside the audio callback, persist scan results, quarantine failing candidates and choose how scan crashes are contained |
| Independent instruments and inserts | Track paths, ordered buses, instrument and insert metadata | Establish processor ownership, per-track MIDI buffers, bus/sidechain validation, block-size negotiation, ordered chains and bounded failure behavior |
| State and missing plugins | Opaque state round-trips through project format | Preserve unavailable slots and serialized state, handle incompatible or invalid state, define mutation and reload ownership and test save/reopen |
| Editor windows | JUCE message thread and window lifecycle | Own editors on the message thread, close before processor retirement, dispatch parameter changes safely and test repeated open/close |
| Latency and graph swaps | Fixed test-delay planning and retirement mailbox | Feed measured/reported latency into a bounded graph policy, define dynamic latency and tail continuity, and test stop, restart and reconfiguration |

The existing graph is suitable as a starting point for a scoped prototype once the P0 gates are addressed. Independent hosted processors and inserts have no established production contract today. Stage 6 should validate the hosted path with known instruments and effects while Session transport remains separately staged.

## 12. Prioritized remediation plan

1. **P0 — K01, K02.** Protect dirty exit and define the stable device callback, quiescence and teardown contract. Verify dirty quit, cancellation, failed save, variable device blocks, restart and contention on hardware.
2. **P1 — K03, K04, K05.** Specify playback failure reporting and graph continuity. Add dense edit, large save and graph-adoption evidence before setting capacity and latency policies.
3. **P1 — K06, K07.** Verify shortcut focus in WKWebView and provide individual note operations through the keyboard before broadening the editor's supported audience.
4. **P2 — K08, K09, K10.** Profile dense interaction, address repeated track names and refresh onboarding descriptions.
5. Reassess against the Stage 6 gates after the approved remediation pass. Keep full Arrange/Session integration, audio assets and external routing in their approved stages.
