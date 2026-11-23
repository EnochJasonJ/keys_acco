# Task 02 — Stability and real-time audio remediation

| Finding | Status | Result |
| --- | --- | --- |
| H-01 / K01 — Unsaved MIDI Project edits on quit | **RESOLVED** | Both normal exit routes consult native project state. A dirty project can save, discard explicitly, or cancel. A failed or cancelled save leaves the app open. |
| H-02 / K02 — Device rendering synchronization and buffer growth | **PARTIALLY RESOLVED** | Keys registers one renderer for the device lifetime and uses the device output directly. Keys’ tested render path does not allocate or acquire another lock. The pinned JUCE device manager still locks and sizes its own temporary buffer. |

## H-01 — Native project quit

**Root cause.** Window close forwarded to JUCE’s system quit, and application shutdown destroyed the window. Composition checked its dirty flag on New and Open only. The native project could therefore disappear on normal exit, including when the editor was hidden.

**After remediation.** Window close and OS quit use the same application override. A message-thread state machine owns the native dirty flag and permits one confirmation/save at a time. Save uses the existing file path or the native Save As chooser. The async callback approves quit only after a successful write has marked the document clean. Failed writes display the error and preserve the dirty document. Cancellation returns to idle. Explicit Discard permits quit. Quit requests during a project file dialog leave that dialog in place so the user can finish or cancel it. Async callbacks use the existing Composition lifetime guard.

Track creation, new and linked clips, successful native note edits, undo and redo mark the document dirty. Successful save, New and successful Open mark it clean. Undo and redo conservatively mark it dirty even when a visible edit appears to return to the saved state because the serialized document can retain additional revisions and high-water IDs. Selection, clipboard copy and preview are transient. No React state or schema change is required.

## H-02 — Device render ownership and capacity

**Root cause.** Keys added and removed the arranger and preview separately from JUCE’s callback list. JUCE 8.0.12 `juce_AudioDeviceManager.cpp:1039–1123,1150–1186` uses the device callback lock for registration, removal, lifecycle notifications and audio dispatch. The dispatch path calls `tempBuffer.setSize` even when one callback is registered. Before this change, two callbacks also used JUCE’s secondary-callback scratch/mix path during preview.

**After remediation.** A single Keys device callback forwards to the legacy arranger or selected-clip preview. Legacy play and recording take precedence. Style and recording preparation detach the legacy renderer, perform mutable work outside the callback lock, then reattach it. During a detach with no renderer, the path writes silence. Control-thread pointer changes use JUCE’s existing lock to synchronize with both audio and lifecycle notifications. Readiness and the prepared sample rate are published through a lock-free integer so routine UI polling does not take that lock. Preview resources are prepared before attachment and destroyed after detachment returns. The callback does not acquire a Keys lock. The controlled detach and registration at shutdown guarantee callback quiescence before destruction.

The router validates sample rate (8–384 kHz) and positive nominal frame count. The preview plan and fixed MIDI block own their storage before playback. There is no extra Keys router scratch buffer. Device blocks above the prepared 1,024-frame plan capacity are split in place, preserving the player’s sample sequence. Null output channels are skipped. A stopped or invalid device produces silence. Preview stop and legacy takeover release built-in voices through the engine’s existing stop path. A same-rate restart resets the preview clock, begins the clip from its first frame and resumes the engine. A different rate invalidates the current preview and requires a new Play to prepare at the new rate. The arranger continues to use its existing device-start preparation.

The JUCE mutex and scratch sizing remain in the active callback path. A JUCE-side size increase can still allocate if existing capacity is insufficient. Registration churn and the second-callback mix path are removed. A backend replacement or JUCE redesign was outside this remediation.

## Files changed

| File | Change |
| --- | --- |
| `src/ProjectQuit.h` | Native dirty state and quit/save decisions |
| `src/Main.cpp` | Unified application quit and stable device registration |
| `src/Composition.h`, `src/Composition.cpp` | Native confirmation and save completion, dirty state integration, preview attachment |
| `src/DeviceRender.h` | Single device entry point, validated lifecycle and synchronized control-side attachment |
| `src/CompositionPreview.h` | Flush/restart behavior and fixed-capacity render contract |
| `tests/MidiEditTests.cpp` | Quit state, preview lifecycle, capacity, C++ heap and concurrent detach coverage |
| `tests/ProjectTests.cpp` | Route one side of the existing exact legacy trace through the production router, including recording preparation |
| `tests/EngineBenchmark.cpp` | Comparable `legacy-routed` headless benchmark mode |
| `docs/audits/task02-stability-remediation.md` | This report |

## Verification

- **Release CTest, 4/4 passed.** `KeysSchedulerTests`, `KeysProjectTests`, `KeysEngineTests`, `KeysMidiEditTests`. The legacy trace checks sample-for-sample audio, section/beat/tick parity, count-in, capture and stop.
- **Debug ASan/UBSan CTest, 4/4 passed.** Same suites. No ThreadSanitizer run.
- **New native quit coverage.** Clean and dirty close, duplicate request suppression, Cancel, Discard, successful save, failed write, cancelled Save As, still-dirty save results, edit-after-save and conservative undo/redo. Save outcomes are simulated at the quit-state boundary. Existing native file tests separately cover project persistence and invalid writes.
- **New deterministic device coverage.** Invalid initialization, shutdown, repeated restart, rate change, legacy recording priority, blocks below/at/above capacity, channel guards, live preview detachment and destruction while a simulated callback thread is active. Allocation instrumentation saw zero C++ heap operations across the sampled Keys render calls. Existing engine and revision suites cover note release, stale releases and bounded retirement.
- **macOS Release builds.** Embedded and native-only builds succeeded. On the embedded build, the legacy transport entered Playing and the edited clip entered Stop preview state. The dirty window close presented all three choices. Cancel preserved the note. Command-Q used the same prompt. Cancelling Save As preserved the dirty project, and completing Save As wrote a temporary project with the authored note before the app exited. The native-only build was compiled.
- **Historical fixture.** Both retained `check-phase12` binaries again returned 1 with `FAIL: record clock and playhead start`. The historical 1,024-frame expectation remains unchanged. The current count-in-aware CTest passed.

## Performance

MacBook Air, Apple M5, 16 GB, macOS 26.6 arm64, AppleClang 21, CMake 3.22.1, Release. The paced engine benchmark uses 600 measured blocks at 48 kHz and 256 frames after 20 warm-up blocks, a synthetic Drums/Bass workload, steady-clock render timing, process CPU and peak RSS. Scheduled misses are affected by host wake-up jitter. It does not include JUCE device dispatch, physical I/O or lock contention. The routing benchmark holds the workload and driver constant and changes the entry point.

| Legacy renderer | Active mean / p95 µs | Idle mean / p95 µs | Peak RSS MiB |
| --- | ---: | ---: | ---: |
| Task 01 direct baseline | 7.22 / 9.25 | 0.55 / 0.88 | 8.70 |
| Task 02 direct, final build | 7.39 / 9.33 | 0.77 / 1.33 | 8.72 |
| Task 02 via Keys router, final build | 7.45 / 9.88 | 1.00 / 1.54 | 8.72 |

The final paired run measured a 0.55 µs active p95 increase and no RSS increase for the router. Three earlier pairs on the same render path measured active p95 of 9.46–9.88 µs direct and 9.71–10.12 µs routed. All direct/routed pairs recorded zero render overruns and zero scheduled misses. The separate 0/2/8/32-track regression sweep also recorded no overruns or scheduled misses in that run. The 32-track active p95 was 158.12 µs and peak RSS was 8.75 MiB, versus 67.54 µs and 8.73 MiB in Task 01, whose run had one overrun and five scheduled misses. That headless route bypasses the new device router. The timing difference cannot be attributed to the router.

The final 4,096-note MIDI edit benchmark measured engine-plus-player p95 of 1.50 µs versus 1.25 µs in Task 01, and peak RSS of 15.34 MiB in both runs. Three-note gesture p95 rose from 141.29 to 364.71 µs in the final run, while an earlier Task 02 run measured 162.92 µs. Snapshot preparation p95 was 97.83 µs in the final run versus 40.83 µs in Task 01 and 47.46 µs in the earlier Task 02 run. These slower results are recorded as benchmark observations. The timed edit and snapshot-preparation code is unchanged, and the runs do not isolate a cause. They do not measure embedded editing latency or establish whether the change persists under controlled conditions.

## Remaining risks and verification limits

- Real-device callback allocation tracing, contention and deadline measurements, device-loss/reconnect during recording, sustained MIDI I/O and Windows/Linux were not measured. The desktop smoke verified transport state and application behavior. It did not capture or listen to device audio.
- Discard and a failed quit save are covered in native decision tests. A GUI run did not force a filesystem write error or exercise Discard. Force Quit and process crashes cannot be intercepted by normal quit handling.
- H-02 needs device-level verification before making stronger real-time claims or adding hosted processors. The focused Keys changes are in place. If tracing identifies missed deadlines or scratch growth in production, evaluate the device integration separately before approving a broader change.
- Stage 6 and the remaining audit findings are outside Task 02. Source history and the Task 01 report were preserved. No commit or push was made.
