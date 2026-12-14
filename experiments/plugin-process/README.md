# Persistent plug-in isolation feasibility fixture

This standalone macOS arm64 fixture uses deterministic stereo DSP in spawned processes without linking the production application or loading a vendor plug-in. It exercises a persistent worker, bounded shared work slots, one-block transport, a control acknowledgement and independent process termination. It does not use an audio device or native editor. Worker isolation is a lifecycle and scheduling experiment. The shared mapping is appropriate for cooperating test workers only.

Run from the repository root:

```sh
work="$(mktemp -d)"
clang++ -O3 -DNDEBUG -std=c++20 -Wall -Wextra -Werror \
  experiments/plugin-process/Probe.cpp -o "$work/probe"
"$work/probe" --failures
"$work/probe" > "$work/matrix.csv"
clang++ -O1 -g -std=c++20 -Wall -Wextra -Werror \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  experiments/plugin-process/Probe.cpp -o "$work/probe-sanitized"
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 "$work/probe-sanitized" --failures
```

The matrix uses 48 kHz at 64, 128, 256 and 512 frames and 1, 4 or 8 tracks. One track runs one fixture effect. Four and eight tracks each run two serial effects. It compares direct local processing, a worker per track, and groups of up to four tracks per worker. Samples are paced for approximately two seconds per configuration after 32 warm-up blocks. No elevated scheduling policy or device clock is used. Use an absolute executable path as shown, so the child can spawn the same named binary.

A route block is late when the expected previous sequence is missing at consumption. A dropped input means all work could not be published without overwriting an owned slot. Callback time excludes harness sleep and measurements recorded after callback return. The two measurement clocks inside the callback record submission and observed consumption. Worker time covers submission to worker publication on the same system monotonic clock. Delivery time covers submission to consumption at the next simulated callback. Pipeline time is the intended sample-domain delay. Physical input-to-output latency requires a device measurement. Process CPU is normalized to one core; worker CPU includes setup and warm-up. RSS adds process resident sizes and may count shared pages several times. The physical-footprint column sums per-process macOS accounting. Neither is a vendor or production memory budget.

The failure mode simulates a candidate initialization hang, failed replacement while the old route renders, stale output, stale and current editor-control acknowledgements, processing overruns, processor abort, forced worker kill, new-generation restart and grouped collateral. The editor test models ownership/acknowledgement only. The prototype does not establish real-time behavior under full MIDI buffers, actual vendor state/editor calls, actual device deadlines, scheduling after system sleep, or platform portability. [Architecture and results](../../docs/engineering-handoff/architecture/isolated-plugin-hosting-05f2.md)

## ADR 0006 disconnected JUCE experiment

The `KeysInsertWorker` and `KeysInsertSupervisor` targets are separate from the original deterministic `Probe.cpp` and never link to the production app. Build them out of tree against the pinned desktop JUCE version. The supervisor uses the retained scanner XML and runs vendor code in macOS child processes with preference, filesystem writes and network denied. Run only with disposable or retained diagnostic fixtures.

```sh
evidence="$HOME/Applications/Keys DAW - Phase 05F.2"
build="$(mktemp -d)"
cmake -S experiments/plugin-process -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel 6
python3 experiments/plugin-process/qualify-worker.py \
  --build "$build" --diagnostics "$evidence/instantiation-diagnostics" \
  --output "$evidence/disconnected-worker/evidence/release-repeat" --matrix
```

Configure a separate build with `-DKEYS_INSERT_SANITIZERS=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo` for focused ASan/UBSan. Run the Python command without `--matrix` for the eight smoke and fault cases. Keep benchmark runs serialized and separate from builds. The default 2-second rows screen performance and cannot clear the 60-second nominal gate. Use `--seconds 60` or pass explicit matrix values to the supervisor for a longer run.

```sh
"$build/KeysInsertSupervisor" "$build/KeysInsertWorker" matrix 48000 64 16 60 \
  "$evidence/disconnected-worker/evidence/release-repeat/fixture-description.xml"
```

The supported worker configuration is one through four same-format or mixed AU/VST3 stereo effects on a route, 44.1/48 kHz and 64/128/256/512 fixed frames. The supervisor rejects more than sixteen total effects. Vendor instruments, MIDI I/O, auxiliary buses, actual audio devices and production graph access are outside this harness. Each route has a private shared mapping with three audio slots and one request/reply slot. A paused worker supports up to 256 KiB of state per exchange. Editor open/close is exercised while paused. The matrix reports host CPU work, worker DSP time, deadline/drop counts, delivery at the next paced callback, and sampled/reaped resource usage. The worker also supports experimental cadence-derived idle polling through `KEYS_INSERT_CADENCE_POLL=1`. This mode is for matched investigation.

The protected child uses the same JUCE loader and logs factory completion, layout and preparation. Shared-layout and invalid-message tests exercise process separation and conservative rejection. Windows runtime remains deferred. [Current evidence and limitations](../../docs/engineering-handoff/architecture/disconnected-insert-worker-05f2.md)

### Sequence recovery and matched scheduling

The current worker requires shared wire v2. Previous v1 binaries and source are retained under the diagnostic evidence directory described in the [scheduling report](../../docs/engineering-handoff/architecture/insert-worker-scheduling-05f2.md). The v2 protocol consumes only the expected prior quantum, expires missed work without reusing worker-owned storage, and resets skipped plugin history on the child message thread. This does not reproduce missing samples or tails. The bounded late output policy remains silence.

After running the Release smoke tests above, run serialized comparisons with the preserved descriptor generated by `qualify-worker.py`.

```sh
python3 experiments/plugin-process/run-worker-scheduling.py \
  --build "$build" --fixture "$evidence/disconnected-worker/evidence/release-repeat/fixture-description.xml" \
  --diagnostics "$evidence/instantiation-diagnostics" --output "$(mktemp -d)"
```

The default compares fixed and cadence polling, bounded adaptive spin, Mach time constraints, and an experimental pipe notification sent outside the measured host endpoint. It includes targeted 60-second cases and reports failures separately from process exit. Use `--full` for the 96-row sustained fixed-policy sweep. Keep benchmarks serialized. The active editor case repaints a worker-owned floating editor at 30 Hz. This is GUI pressure in the disconnected worker, not a full Keys UI workload. The competing-CPU case uses two disposable processes. Logs retain bounded sequence/timestamp traces, delivery gates, per-worker CPU/RSS, and idle samples. Kernel wake eligibility and physical-device timing are outside the harness.
