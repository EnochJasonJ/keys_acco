# 05F.2 · Disconnected scheduling and sequence recovery

**Scope.** ADR 0006 stays approved for one independently terminable persistent worker per eligible track chain. The device callback and production playback remain disconnected. Keep the nominal one-quantum gate and qualified checkpoint `8221961`. [ADR](../adr/0006-isolated-plugin-hosting.md) · [Prior qualification](disconnected-insert-worker-05f2.md) · [Conditional attachment plan](track-insert-worker-attachment-05f2.md)

## Preserve and reproduce

The previous source and exact executable checksums were verified first. The prior raw fixed/cadence 60-second failed runs remain in `~/Applications/Keys DAW - Phase 05F.2/disconnected-worker/evidence/cadence/`. Exact pre-recovery source is archived with the new evidence under `disconnected-worker/sequence-recovery/baseline-source/`. The first recovery build and its measurements are retained separately from the message-thread reset build. Both are experiments. The previous Release and focused ASan/UBSan functional records, vendor probe logs, signed diagnostic and design checkpoint were preserved.

## Recovery and bounded diagnostics

Each worker has the same three shared audio slots, owned in order by host, worker and host. The wire v2 host publishes an atomic consumption watermark after each deadline without reclaiming any slot still owned by the worker. A worker discards expired work and returns slot ownership. The host accepts only exact expected sequence, generation, frame count and absolute sample interval. It emits silence at the original compensated deadline on missing output. It does not wait for an answer or change alignment. A response from before the deadline or with a wrong generation cannot become future audio. Bounded stale slot draining leaves no growth in queue capacity.

A late output can already have evolved plugin state. In that case the worker discards the samples and preserves the contiguous state history. When input was skipped, the worker must reset history before using later valid input. The final experiment performs reset on the child JUCE message thread with DSP quiescent. The pinned JUCE VST3 wrapper may deactivate and reactivate during reset, so it is a lifecycle call. The DSP thread parks until the child's message thread acknowledges reset. The host never waits. If reset misses a deadline, that block expires and the next candidate can use the clean state. If the worker hangs, the existing watchdog can terminate it to contain the failure. This explicitly cuts tails/state across a discontinuity. The output is not acoustically transparent. Test reset semantics per plugin before any production use. Generation remains immutable over one mapping, and device/worker restart uses a new mapping. No automatic live dry substitution was added.

Diagnostics keep a fixed sample of up to 12 notable observations per route and collect percentile arrays preallocated outside the paced endpoint. Each trace carries expected and observed sequence, input publication, wake observation/input pickup, DSP start and finish, worker publication, host consumption and queue occupancy. The wake timestamp is user-space observation of input pickup. It cannot establish the kernel's runnable time or separate OS wake from polling delay. An unfinished job's worker timestamps are read only after worker ownership returns. The harness reports late, expired, stale, rejected, missing, dropped, reset and recovered counts. A recovery episode begins with a missing output and ends on the first later exact valid result. Timing percentiles for DSP and delivery cover successful results. The raw counts remain authoritative for gate decisions.

The disconnected deterministic test injects stale output, delayed worker progress and consecutive misses, then checks exact recovery. A three-block burst recovered after **8.000 ms** at 48 kHz/128 frames. A single intentionally missing input resumed at the next valid deadline. Each recovery case verified the reset count, and stale output did not pass the host check. This test synchronizes from its control thread. It establishes state-machine behavior independently of OS scheduling. Existing child crash, malformed metadata, initialization timeout, failed replacement, editor timeout and restart cases still run.

## Scheduling options and boundaries

| Option | Evaluation |
|---|---|
| Fixed 25 µs polling | Preserved baseline. No host kernel wake path. Frequent waits/wakeups consume significant CPU across 16 children. |
| Cadence-aware polling | Predict next input from the prior publication. Sleeps until a guard interval and polls nearby. Prior stalled runs and new measurements are retained. An arbitrary delay or burst can exceed that guard. |
| Bounded adaptive spin-then-wait | Maximum 20 µs spin per predicted arrival. Sleeps when idle and after the window. No host wake syscall. Only a test policy. |
| Mach time constraint | Uses SDK `thread_policy_set` on the worker's own DSP thread with computation 10% and preemptible constraint 75% of the device-equivalent period. No admin privileges were needed in the measured environment. The harness records return status and deadlines separately. Budget is experimental and fixed. Successful admission proves neither deadlines nor sustained scheduling priority. |
| JUCE real-time thread | The pinned JUCE `Thread::startRealtimeThread` macOS backend uses the same Mach time-constraint facility. JUCE is a candidate wrapper, not a different scheduler. This experiment measured the equivalent kernel path directly so the return code and parameters were visible. GUI and lifecycle remain on the child message loop. |
| Event notification | Protected per-worker nonblocking pipe. The measured host endpoint publishes to shared memory. The diagnostic sends the wake byte **after the measured endpoint**, reports the extra syscall time, and has a bounded 5 ms worker poll timeout. This variant compares delivery and CPU. It is not evidence that a pipe write is suitable inside a production callback. Under load a later wake is acceptable only if the unchanged one-quantum gate still passes. |
| Core Audio Audio Workgroups | The SDK exposes macOS 11+ device workgroups, cross-process send-right copy/import and real-time-only join on the joining thread. JUCE's CoreAudio wrapper already exposes a device workgroup. A future experiment must obtain it from the actual device or construct a supported asynchronous work interval, supervise port inheritance without treating port names as transferable integers, and qualify membership, deadline association, permissions and teardown. No workgroup was joined in this disconnected run. A custom interval experiment on a paced host would not prove device-group behavior. |

Mach policies and POSIX pipes stay in the macOS experiment. The Windows wire compile gate continues independently. Future Windows process scheduling must have its own platform service and physical qualification. [Apple Audio Workgroups](https://developer.apple.com/documentation/audiotoolbox/workgroup-management) · [Apple Mach scheduling](https://developer.apple.com/library/archive/documentation/Darwin/Conceptual/KernelProgramming/scheduler/scheduler.html)

## Matched evidence

All times in this report come from the paced standalone host. It never registered a real device callback. The reference machine was macOS arm64 on AC power. The initial power/thermal query reported no recorded warning. The experiment does not measure energy draw or infer thermal throttling from timing alone.

The pre-recovery fixed-poll reference at 48 kHz, 64 frames and 16 deterministic routes recorded 676,131 missing outputs and 8,812 dropped inputs in 60 seconds. Early wire v2 with reset on the disconnected processing thread recorded 10,435 misses and 3,314 drops. All 3,855 loss episodes recovered. The final message-thread reset build recorded 335 misses and 33 drops in the matched fixed-poll row. All 112 loss episodes recovered, with a maximum of 9 blocks (12.0 ms). The size of the improvement cannot be attributed to reset placement or any specific scheduler change because these were independent paced runs with different wake behavior. All three failed the same delivery gate.

In the final fixed row, 302 misses still had the expected input owned by the worker at read. The other 33 corresponded to dropped input. There were zero rejected-at-read blocks. This separates deadline and capacity failures from the old indefinite rejection cascade. Queue occupancy never exceeded the three-slot capacity. Host p50/p95/p99/p99.9/max was 5.625/15.459/23.375/37.125/2,468.500 µs. Worker pickup p99/p99.9/max was 71.333/160.334/2,103.959 µs, against a 1.333 ms nominal quantum. Worker DSP p99 was 15.208 µs. Successful delivery p99 was 1.644 ms on this simulated clock. Steady worker CPU summed to 280.44% of one core and sampled worker RSS summed to 214.6 MiB. Summed RSS can count shared pages more than once.

| Final policy, five-second 48 kHz/64-frame/16-fixture comparison | Missing / dropped | Worker CPU active | Worker CPU started with empty queues |
|---|---:|---:|---:|
| Fixed | 5,738 / 2,822 | 381.04% | 475.97% |
| Cadence | 0 / 0 | 78.72% | 539.07% |
| Adaptive | 149 / 14 | 81.16% | 374.91% |
| Mach | 370 / 2 | 418.05% | 421.47% |
| Event | 1,683 / 889 | 63.63% | 50.02% |

Empty-queue CPU was measured for two seconds while workers were started with no audio, not while paused. Percentages are totals measured against one core. A five-second cadence row did pass, but the retained 60-second pre-recovery cadence row failed. The final 128-frame/16-Vinyl short row passed with Mach and event policies. It failed with fixed, cadence and adaptive policies. Real vendor cases and fixture results are independent. A pipe notification cost up to 4.806 ms outside the paced endpoint in the 64-frame short row, versus 177.125 µs in the Vinyl row. It cannot be used to claim a callback-safe wake path.

The final sustained target failed under each measured policy. The event policy lowered steady worker CPU considerably and still missed more output than fixed polling in these runs.

| Final 60-second target policy | Missing / dropped | Rejected at read | Recovered episodes | Longest recovery | Worker steady CPU |
|---|---:|---:|---:|---:|---:|
| Fixed | 335 / 33 | 0 | 112/112 | 9 blocks / 12.0 ms | 280.44% |
| Mach | 2,369 / 905 | 0 | 508/508 | 37 blocks / 49.3 ms | 313.34% |
| Event | 2,030 / 498 | 0 | 502/502 | 22 blocks / 29.3 ms | 59.13% |

The Mach policy was accepted on all sixteen worker threads. The result supports isolating pickup, host wake and subscriber load in subsequent scheduling work instead of assuming priority fixes all deadlines.

The fixed target under two competing CPU processes missed 1,591 outputs and dropped 546 inputs. All 233 episodes recovered. The longest was 31 blocks (41.33 ms). The four-track, 512-frame mixed AULowpass→Vinyl run with one worker editor repainted at 30 Hz delivered all 5,625 host blocks in its 60-second run. Host p99 was 8.458 µs, worker DSP p99 121.875 µs, successful delivery p99 13.171 ms, summed steady worker CPU 38.84% of one core, and summed sampled worker RSS 207.8 MiB. The nominal quantum was 10.667 ms and actual Vinyl latency was reported separately. These are candidates for qualification, not supported production configurations. Active editor repaint exercised a real floating child window with synthetic UI traffic, not the full Studio or Live workspace.

The final 60-row **two-second screen** covered 1, 4, 8 and 16 tracks at 48 kHz with 64, 128, 256 and 512 frames, plus 44.1 kHz at 64 and 512 frames for 1 and 16 tracks. The deterministic fixture passed 19/20 clean rows, AULowpass 18/20 and Vinyl 16/20. The seven failed rows totalled 832 missing outputs and 175 dropped inputs. All 264 observed loss episodes recovered, and none of the failed rows recorded rejection at read. All 512-frame rows in this short screen were clean. The short screen and targeted sustained runs do not certify a supported device envelope. The full 96-row 60-second sweep was left open when the required target failed, with the exact command preserved in the experiment README.

The same active-editor mixed configuration failed its **120-second repeat**. It recorded 4,542 missing outputs, 620 dropped inputs, and 22 late paced-host wakes. The supervisor marked all four routes failed. All four children still reported positive resident memory at the final sample, which is consistent with the watchdog's pending-work/no-progress path rather than a reaped crash. The aggregate watchdog telemetry does not establish why progress stalled. Of 186 observed loss episodes, 182 recovered before the routes were suppressed. Host and worker p99 alone would have hidden this failure. Record per-route watchdog reasons, heartbeat age and bounded terminal trace samples if this workload is investigated further. No smaller operating envelope earned support in this run.

Raw results, exact binaries, source and binary hashes, and baseline archives are under `~/Applications/Keys DAW - Phase 05F.2/disconnected-worker/sequence-recovery/`. The final build passed Release and focused ASan/UBSan functional cases at 8/8 each. Windows x64 built the shared wire header to PE. The worker and scheduler did not run on Windows. No physical audio device, full desktop UI load, acoustic output, or measured electrical power was qualified. [Reproduction commands](../../../experiments/plugin-process/README.md)

## Decision paths if the unchanged gate remains blocked

| Option for owner review | Studio and Live implications |
|---|---|
| Continue measuring per-track workers with the current target | Keeps isolation and quantum count. Investigate supported device workgroups, wake servicing under contention, and a per-plugin reset/admission contract. Requires matched deterministic and actual AU/VST3 device-backed evidence before attachment. |
| Approve an explicit smaller envelope such as higher device buffers or fewer active inserts | Candidates must have repeated clean nominal runs, steady resource admission and separate real device/listening evidence. A clean short row is not a support decision. Studio must disclose when inserts are unavailable. Higher hardware buffers affect monitoring even with no inserts. Live stays on its existing priority path, and responsiveness with dormant or preparing Studio workers remains a separate regression gate. |
| Approve more than one quantum in a later ADR | Two quanta add 2.67 ms at 64 frames or 21.33 ms at 512 frames at 48 kHz before plugin/device delay. Extra time may absorb bounded pickup variance. It cannot repair worker crashes or all scheduler stalls. Studio playback alignment can be compensated. Live/monitoring delay cannot be removed by adjusting alignment. |
| Reconsider worker allocation in a later ADR | Shared worker groups can reduce RSS and wakeups. Prior feasibility showed sibling loss and grouped misses. Per-plugin workers increase process and serial-crossing costs. Either changes fault scope or latency and needs an owner decision plus renewed qualification. |

Recommend holding attachment under ADR 0006. If the owner wants to continue qualification, prioritize a supported device-workgroup and wake study under the current per-track contract. An explicitly scoped larger-buffer/fewer-track pilot is a separate option for owner review after clean sustained and device-backed evidence. Production attachment and 05G remain blocked. [Attachment plan](track-insert-worker-attachment-05f2.md)
