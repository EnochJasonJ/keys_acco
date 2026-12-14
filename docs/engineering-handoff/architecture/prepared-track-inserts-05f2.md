# Phase 05F.2 · Track-insert implementation and qualification blocker

**Status** BLOCKED · VST3 initialization in the signed desktop build

The owner authorized the architecture and implementation on 2026-12-11. [ADR 0005](../adr/0005-prepared-track-inserts.md)

## Implemented candidate

Composition uses the existing track insert slots, opaque state, stable IDs, asynchronous JUCE creation queue and MIDI Project structural history. KeysUI reuses catalogue search for **Effects → Add Effect** and exposes ordered slots, bypass, reorder, removal, retry and the existing floating editor lifetime. The shared Composition request handles all editing and persistence. Older files and React use the same project schema. A successful structural commit detaches active project playback before applying the change. A failed candidate can leave the old chain running. Live Arranger keeps its independent device priority.

The bounded render path uses one stereo insert chain per eligible track and one processor call per engine chunk, irrespective of MIDI event count inside the chunk. Arrangement uses prepared compensation for fixed effect latency without applying the effect's intrinsic delay a second time. Preview processes the same selected track chain. Limits are four effects per track, sixteen per project run, at most 8,192 samples of aggregate route latency and two seconds of reported tail per effect. Natural end drains the compensated path plus the sum of the declared tails on the longest chain. Stop, seek, live preemption and device changes stop the old delegate and reset effect state on control after detachment. Tempo-aware vendor behavior, runtime latency changes, sidechains, bus/master inserts and tails outside the admitted bounds are outside qualification. No new Keys-owned callback lock or heap operations were observed in the instrumented deterministic tests.

## Evidence and stop condition

- Release KeysUI 9/9, embedded fallback 8/8, native-only build, frontend 4/4 and focused ASan/UBSan 5/5 passed. Deterministic fixtures verify non-commutative signal order, sample latency and bounded end drain, safe plan retirement, one chunk call across timed events, failure isolation, bypass, async insertion during playback, failed load retaining the active run, editor disposal, undo/redo, stable MIDI content, saved state and stale completion after project replacement.
- Signed desktop exposed and corrected an AppKit sheet transition issue. The corrected build successfully opened the effect catalogue and prepared Apple AULowpass on Bass. Selecting the installed FabFilter Micro VST3 then left the application unresponsive. The isolated discovery helper had returned valid metadata for it.
- A two-second process sample records the JUCE message thread inside VST3 `fetchController` during `initialise`, through the vendor binary into a CarbonCore filesystem iterator and `open`. This occurs before Keys receives the processor or can validate or prepare its render plan. The test app stayed unresponsive for over a minute. The sample identifies the blocked stack. The path being opened and the underlying cause of the filesystem wait are unconfirmed.
- Only the disposable test process was terminated. The project's saved bytes matched the original fixture. Full VST3 desktop playback, reopen with live effect instances, acoustic response and physical timing remain open. Existing 05F.1 is the last qualified baseline.

An isolated discovery pass does not prove that a vendor controller can initialize in the host process. A timeout on the same message thread cannot interrupt this call. The next investigation is an isolated **instantiation** probe with a bounded timeout and the same loader configuration, then a compatible real VST3 control case. If the load blocks only in the app, capture the environment differences and choose containment before enabling the feature. A helper probe can screen some failures but cannot guarantee an in-process call returns. Hosting live effects out of process or moving JUCE lifecycle calls to another thread requires a separate ownership decision. Do not resume dependent phases before this gate is resolved.

## Matched performance

All six signed replay traces completed with unchanged files. At 65,536 placements the timeline p95/p99 to CPU submission was 0.581/0.789 ms versus 0.593/0.680 ms in 05F.1, with 130.89 versus 130.86 MiB steady replay RSS. Roll scroll/move/resize p95 was 0.953/0.557/0.582 ms versus 0.935/0.556/0.588 ms. An initial horizontal swapchain acquisition at approximately 8.3 ms recurred. These are CPU submission and process-memory endpoints.

The guarded Arrangement benchmark ran 60 simulated seconds per configuration on eight built-in tracks at 44.1/48 kHz and 64–1,024 frames. With sixteen mock stereo effects it recorded 6.209–101.083 µs p99, including 54.375 µs at 48 kHz/512 frames. The same binary without inserts measured 25.792 µs at 48 kHz/512, compared with 26.708 µs in the prior 05D.5 baseline. Both runs recorded zero simulated deadline misses and zero guarded C++ heap operations during render. The result excludes production vendor DSP and real-device deadlines.

## Diagnostic build

The locally signed candidate is under `~/Applications/Keys DAW - Phase 05F.2`. Its evidence directory contains the scoped patch against 05F.1, run logs and a main-thread stack excerpt. Use the qualified 05F.1 build for routine morning acceptance. The 05F.2 build is retained to inspect the disposable Apple AU workflow and the reported failure.

```sh
root="$HOME/Applications/Keys DAW - Phase 05F.2"
copy="$(mktemp -d)/Track effects acceptance.keysproject"
cp "$root/fixtures/Track effects acceptance.keysproject" "$copy"
open -n -a "$root/Keys DAW - Phase 05F.2.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" \
  --args --keysui "--keys-project=$copy"
```

## Bounded instantiation follow-up

2026-12-11. Used the preserved signed scanner for discovery, then passed the exact selected descriptor to an opt-in probe linked against the desktop's JUCE 8.0.12 AU/VST3 GUI host modules and the same asynchronous `PluginLifecycle` effect loader. The probe ran arm64 Release at 44.1 kHz/512 frames with the same empty-state stereo effect request as Add Effect. Trace markers bracket JUCE instantiation and preparation. The pinned API reports the completed processor/controller together. The preserved desktop sample provides the finer-grained controller stack for the stalled call. The probe also checks the same `HostedEffect` layout and timing rules, processes 32 stereo blocks, and records signal energy and release.

Each scanner and instantiation child had its own 15-second deadline. macOS sandbox restrictions denied filesystem writes, preference writes and network access in both configurations. The parent collected stdout, stderr, wall time, exit and signal, and attempted a PID-specific sample when a child stayed active. A deliberate sleep control was sampled, killed and reaped at 5.004 seconds. A write-control child could not create its target. The first console comparison set only `CFFIXED_USER_HOME`, which did not change the observed JUCE home. The expanded matrix set both `HOME` and `CFFIXED_USER_HOME` for the isolated child and verified the effective JUCE home. Normal-home runs kept the real home, with the same write and network restrictions. Console initialization under this profile is a controlled comparison. App launch context, launch timing and the original filesystem wait remain unverified differences.

| Effect | Discovery | Instantiation and preparation with isolated / normal home | Processing |
|---|---|---|---|
| Keys Effect Probe Fixture VST3 | Both passed | Both prepared, 6.29 / 2.15 ms through shared loader | 32 blocks, exact 0.0625 output/input energy ratio |
| Apple AULowpass AU | Both passed | Both prepared, 27.25 / 25.83 ms | 32 blocks with nonzero changed signal, reported tail 45 samples |
| iZotope Ozone Imager 2 VST3 | Both passed | Both prepared, 49.75 / 45.14 ms | 32 blocks, dry-equivalent output with the tested default/input |
| iZotope Vinyl VST3 | Both passed | Both prepared, 50.60 / 46.74 ms | 32 blocks with nonzero changed signal, reported latency 336 samples |
| FabFilter Micro VST3 | Both passed | Both returned from instantiation and were rejected by the existing effect-I/O gate, 5.38 / 4.94 ms | Processor advertises MIDI input. Preparation and processing were skipped |
| MeldaProduction MEqualizer VST3 | No compatible class returned in either protected run | Skipped | No compatibility conclusion |

The probe did not reproduce Micro's desktop hang. Micro's MIDI input is a separate, repeatable compatibility issue under ADR 0005. Both installed iZotope effects exercised the shared VST3 effect loading path and Vinyl changed the signal, so the evidence rules out a universal failure of that path. It does not establish whether the earlier stall depends on a vendor code path, filesystem state, the desktop host context, or their interaction. The sampled CarbonCore filesystem open remains the last observed blocking frame. The exact path and cause are still unconfirmed.

### Containment decision required

A narrow preflight could report Micro's unsupported MIDI input before a subsequent live load, and surface explicit errors for helper timeout, crash or unsupported layout. A versioned record should identify the format, class, installed binary and probe configuration. A passing preflight neither transfers an initialized processor into the host nor bounds the second invocation. A message-thread timer cannot interrupt an in-process call blocked in vendor code. No plug-in exclusion or runtime loading policy changed.

To continue, choose whether to accept the residual risk of explicitly gated in-process hosting with preflight, or authorize design work for containing live initialization in an independently terminable process. The second option needs an architecture decision covering processor and editor ownership before implementation. Keep 05F.2 blocked in either case until the chosen policy and signed workflow are qualified. The detached probes do not close the desktop hang or qualify production latency, tails, callbacks or acoustic behavior. 05G–05J remain outside the current work.

### Reproduce the diagnostic

The probe, deterministic VST3 bundle, matrix transcripts, and provenance are in `~/Applications/Keys DAW - Phase 05F.2/instantiation-diagnostics`. The preserved signed app and its original evidence are in the parent directory.

```sh
root="$HOME/Applications/Keys DAW - Phase 05F.2"
diag="$root/instantiation-diagnostics"
scratch="$(mktemp -d)"
mkdir "$scratch/home"
python3 "$diag/run_plugin_instantiation_probe.py" \
  --scanner "$root/Keys DAW - Phase 05F.2.app/Contents/Helpers/KeysPluginScanner" \
  --probe "$diag/KeysPluginInstantiationProbe" --output "$scratch/micro" \
  --format VST3 --candidate "/Library/Audio/Plug-Ins/VST3/FabFilter Micro.vst3" \
  --isolated-home "$scratch/home" --override-home
```

The selected plug-in is loaded only inside the supervised child. Read its `report.json` and stage logs to distinguish a host rejection from a timeout, crash or successful release.


### Signed desktop restore comparison

2026-12-11. Ran the exact preserved 05F.2 executable as a bounded direct child with an isolated home per case. The sandbox allowed writes only to the disposable home and denied preference writes and network access. A no-insert control and a project with a persisted Micro insert opened, rendered the first frame, completed all 360 Arrangement input steps and exited normally in 7.390 and 7.212 seconds respectively. The sample includes the Micro binary in the desktop process. This checks project restore, not the original foreground Add Effect gesture, and is consistent with the loader rejecting Micro after initialization in the earlier probe.

With a persisted Vinyl insert the read-only Arrangement replay completed twice, but its unattended quit did not finish within 18 seconds. A sample collected after replay completion found the main thread servicing the AppKit event loop without a vendor release or initialization stack. The automatic quit can request a save decision when capture supplies a default plug-in state for the seeded slot. The timeout alone does not prove which dialog or condition kept the process open. To exercise release separately, the existing placement replay explicitly discarded the disposable project before quit. The Vinyl run completed 130 edit steps, discarded the project and exited normally in 2.967 seconds. The tested files retained their input hashes. These were bounded navigation and lifecycle diagnostics. They add no playback, listening or owner acceptance claim.

The comparison narrows the original failure to a condition absent from these runs. A repeatable plug-in-specific MIDI-input rejection remains distinct from the unrecovered desktop controller stall. No safe scoped correction or basis for accepting the remaining in-process risk emerged. The containment decision and signed manual qualification remain open. Logs and the replay inputs are under `instantiation-diagnostics/signed-restore-replay` in the preserved applications directory.
