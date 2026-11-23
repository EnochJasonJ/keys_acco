# Stage 6C.2 multitrack rendering

## Architecture

`ProjectPlayback` is a detached `AudioIODeviceCallback` delegate compiled by the new headless test target. Preparation builds the `ProjectTimeline`, the existing `RenderPlan`, a list of caller-owned prepared instruments and a mapping from track IDs to dense mixer slots. The delegate borrows the processors. The caller must detach and quiesce playback before stopping, changing control state, destroying the delegate or releasing an instrument. Device start/stop notifications contain no vendor processing or teardown. The desktop registers the same `DeviceRender` and continues using Stage 6B clip audition and the existing Live Arranger route.

`RenderPlan::prepare` accepts optional `HostedSourceLayout` declarations for mono or stereo plugin tracks, with optional trim. It derives constant-power mono pan or stereo balance using existing mixer coefficients. `AudioBlock::hosted` is an optional dense array of `HostedSourceBlock` views. Blank entries are silent. The engine validates dense count, matching track ID, channel layout and exact block length before reading pointers. Inputs and outputs must be disjoint. Stereo keeps separate channels. Mono is read into both mixer sides before pan. Existing track/bus/master routing, meters and gain apply to built-in and hosted sources. Legacy callers omit the array.

The delegate advances one timeline and splits at frame capacity, loop wrap and natural end. Each audible hosted route receives its own chunk-local note stream and runs at most once per chunk. Hosted output is read directly from scratch for the duration of the mixer call. Built-in events are ordered in a reusable bounded merge buffer, preserving per-track ordering at shared frames. The existing engine can split summing at built-in event frames while reading the same hosted block. Hosted trim is 0.5, consistent with 6B. Unbound routes stay silent and never call a processor. Muted/solo-excluded routes are skipped according to the frozen plan. Ready routes skip work before their first note and continue through tails until stop or exclusion. Stage 6B retains its scratch copy and overflow semantics through the existing hosted instrument entry point.

Timeline cleanup releases owned notes at placement changes, loop seams and natural end. Explicit detached stop drains scheduling state and flushes/resets processors outside the device lock. A route that throws or exceeds scheduler event capacity is quarantined for that run. The scheduler overflow path sends prior-note cleanup before suppressing the affected output. A collective built-in merge overflow emits built-in cleanup and suspends that cohort while hosted tracks can continue. The synchronous render report exposes dense route flags and engine errors for future integration. It is not a UI status channel.

The 6C design proposed extending the existing mixer with hosted audio. This implementation uses read-only dense source views and a separate detached delegate rather than making plugin processors part of the mixer plan. The current plan's static audibility and MIDI-port checks still apply. Projects that require unbound external MIDI routing are outside this delegate's supported configuration. No file format or project ownership changes were needed.

## Plugin playhead

All bound processors share one `AudioPlayHead` for the delegate lifetime. Chunk-start musical sample position and playing state are published together; stopped loop endpoints are published together. PPQ and last-bar position derive from fixed BPM and 4/4. A loop-wrap chunk reports the wrapped musical position, while the scheduler's internal sample clock remains unwrapped. Natural-end cleanup sees a stopped snapshot. Tests query the actual playhead from inside fixture `processBlock` and check sample position, PPQ presence, BPM, signature, loop bounds, wrap and stopped cleanup.

Source verification used the pinned JUCE 8.0.12 wrappers. In `juce_VST3PluginFormatImpl.h`, `associateWith` calls `toProcessContext` and assigns `destination.processContext`. This fills sample position, PPQ, tempo, signature, bar position, cycle bounds and playing/cycle bits. In `juce_AudioUnitPluginFormatImpl.h`, `kAudioUnitProperty_HostCallbacks` registers beat-and-tempo, musical-time-location and transport callbacks. These read the supplied fields from the playhead; the AU musical-time callback currently reports zero for the sample offset to the next beat. AU queries depend on the component asking for the callback, and VST3 instruments may consume only part of the context. Vendor tempo-sync behavior and AUv3 were not exercised in this milestone.

The JUCE AU wrapper can swap the input MIDI buffer with its output buffer when MIDI output is enabled. To keep a bounded host-owned input reserve, 6C.2 rejects bindings for processors that advertise MIDI output. Stage 6B audition is unaffected. This is an explicit binding error so a later owner can disclose the unsupported route instead of dropping it silently.

## Verification and real-time findings

All seven Release and all seven Debug ASan/UBSan CTest suites passed. Embedded and native-only macOS Release builds, TypeScript typecheck and Vite production build passed. The new fixture uses independent mono and stereo hosted instruments, a built-in Bass and an unavailable track. It verifies gain/pan, stereo polarity and sum, group routing, different MIDI channels, simultaneous attacks and frame-local release/retrigger, block-size invariance, stop/seek/loop/natural end, route-local failure, source validation and dense workloads at 44.1 and 48 kHz with 128, 256 and 512 frames. Existing arranger, scheduling and 6B audition/lifecycle tests also passed.

The headless test guard observed zero C++ allocations and deallocations during render. Keys uses caller-owned outputs, prepared per-route MIDI/audio storage, fixed mixer views, bounded merge buffers and lock-free playhead scalar reads. Matching vendor configurations and stable bus layouts remain prerequisites. No new Keys lock, file I/O, editor calls, state capture or processor destruction is performed during render. JUCE's outer device synchronization and format-wrapper or vendor allocations and locking are outside this guarantee.

On the arm64 build, the delegate object is 171,520 bytes including the engine and fixed merge arrays. Each scheduled track adds a 49,176-byte event block. Each hosted instrument object is 8,552 bytes including its note ledger. Per-instance scratch reserves 64 KiB of MIDI payload and 1–4 KiB of stereo float samples for 128–512 frames. These are object sizes and buffer payloads, excluding allocator overhead, schedules, bus buffers and vendor memory.

## Scheduler, mixer and fixture performance

Release headless benchmark `KeysProjectPlaybackTests --bench` ran 5,000 unpaced blocks per cell, at 120 BPM, dense four-tick notes and one extra unbound route. The same fixture and per-track pattern ran at 1, 2, 8 and 16 active stereo sources. No processor is bound for the unavailable track. Total includes scheduling, MIDI packaging, fixture processing and mixing. Keys residual subtracts instrumented fixture body time from the corresponding block, so timer and call overhead remain in the residual. The per-fixture metric is the aggregate fixture processing duration divided by active source count for each block. CPU is process time per block including benchmark bookkeeping.

| 48 kHz / 256 frames | Total p50/p95/p99/max µs | Keys residual p50/p95/p99/max µs | Mean per-fixture p50/p95/p99/max µs | CPU µs/block |
| ---: | --- | --- | --- | ---: |
| 1 | 2.17/2.33/2.79/13.25 | 2.12/2.25/2.71/13.17 | 0.08/0.08/0.12/0.29 | 2.23 |
| 2 | 3.25/3.79/3.88/18.54 | 3.12/3.62/3.71/18.38 | 0.08/0.08/0.10/0.17 | 3.38 |
| 8 | 9.04/10.12/10.75/23.54 | 8.42/9.50/10.04/22.87 | 0.07/0.09/0.10/1.01 | 9.23 |
| 16 | 16.62/16.92/21.62/32.88 | 15.42/15.67/20.09/31.75 | 0.07/0.09/0.09/0.72 | 16.59 |

| Rate / frames | Total p99 µs, 1 / 2 / 8 / 16 sources |
| --- | --- |
| 44.1 kHz / 128 | 1.54 / 2.17 / 5.25 / 9.33 |
| 44.1 kHz / 256 | 2.92 / 4.00 / 10.25 / 23.29 |
| 44.1 kHz / 512 | 5.62 / 7.88 / 23.38 / 43.71 |
| 48 kHz / 128 | 1.38 / 1.88 / 5.21 / 9.75 |
| 48 kHz / 256 | 2.79 / 3.88 / 10.75 / 21.62 |
| 48 kHz / 512 | 5.12 / 9.29 / 23.58 / 43.62 |

Small fixture timings approach clock resolution. The 6C.1 engine baseline used a different workload and a paced benchmark, so it is not a speedup comparison. No real vendor DSP, physical callback timing or hardware underrun results are inferred.

## Next dependency

6C.3 needs a track-keyed processor/editor owner, status and load-generation checks, transactional save/restore across slots, and a stopped device-detach fence before replacing resources. It must disclose unresolved or unsupported bindings and pending loads. A downstream device owner also needs a thread-safe status bridge. Live mix edits, desktop transport integration and real-device/plugin qualification remain later milestones.
