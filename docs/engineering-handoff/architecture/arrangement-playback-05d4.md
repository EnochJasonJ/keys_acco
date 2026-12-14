# Phase 05D.4 · Exclusive desktop Arrangement playback

**Status** HUMAN-ACCEPTED for the workflow reported on the integrated 05F.1 build.

**Owner-verified** Three-track playback, bar seek, looping and stop without stuck notes during the reported run.

**Separate checks** Preview/Arrangement/Live Arranger priority transitions, device changes, no-chase and loop boundary cases, missing routes and legacy-overlap playback refusal. [Acceptance reconciliation](../06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1)

[Approved ownership](../adr/0004-desktop-arrangement-playback.md) · [Phase plan](../../../specs/002-native-arrangement-workspace/plan.md#05d4--desktop-multitrack-midi-transport)

## Ownership and controls

`CompositionTransport.cpp` prepares the existing ProjectTimeline and ProjectPlayback on control, with the latest fixed-tempo MIDI project and eligible prepared instrument bindings. DeviceRender uses its existing control-side lock to validate device epoch and Live Arranger state, then attaches the delegate to its existing exclusive project slot. Selected-clip preview and Arrangement replace one another. Live playback and recording retain priority. No second device callback is registered.

ProjectPlayback publishes bounded atomic position, terminal state and route errors. The owner observes completion, interruption or fault, detaches, flushes and releases the delegate before retiring borrowed plug-ins. Outside the supported configured block size the device delegate outputs silence and reports a fault. Plug-in failures and MIDI overflow have bounded route cleanup. Source mutations stop Arrangement before committing, while view selection and navigation preserve it. Instrument replacement is blocked during playback; async completion cannot replace a borrowed processor. Hosted identity and state remain in the project. No plugin scanning, preparation, destruction, locks or allocation were added to the Keys-owned callback.

**Play Arrangement** starts from the timeline cursor, with independent **Arrangement tempo BPM** and optional loop ticks. Clicking the ruler while playing performs a stopped seek and restart. Seek processes later onsets with no note chase. Loop points use half-open bounds and a 1,024-sample minimum. The project form does not persist transport settings. Missing or unsupported instruments are identified as silent for the run. Unsupported media, MIDI controller data and overlap limitations are shown without modifying the saved project.

## Qualification

- KeysUI Release 9/9, embedded fallback 8/8, frontend 4/4 and native-only build succeeded. Focused ASan/UBSan 3/3 includes the detached timeline/render tests, desktop owner fixture and viewport tests. The owner fixture exercises slot exclusivity, simultaneous external Live Arranger start, same-rate device epoch restart, natural end, invalid seek/loop, oversize block, both preview transitions and processor-playhead clearing after detach.
- Signed desktop ran the mixed built-in/Apple DLS AU/two VST3 instruments fixture with an unresolved silent AU. Callback position advanced and wrapped within the loop; ruler seek and both directions of preview/Arrangement switching worked. The separate overlap fixture showed the exact refused track and placement. Both project hashes were verified unchanged. Desktop observed audio callback readback only; acoustic listening, physical input/display latency and measured device underruns are open.
- The built-in benchmark rendered 60 simulated seconds per configuration at 44.1 and 48 kHz with 64, 128, 256, 512 and 1,024-frame buffers. Eight-route p99 ranged from 3.042 to 49.542 µs with zero simulated deadline misses and zero C++ allocator/deallocator operations in the guarded render fixture. At 48 kHz/512, p99 was 25.333 µs. The matched hosted fixture uses controlled local C++ DSP and a pinned Release baseline. At 48 kHz / 512 with eight hosted fixtures and one unavailable route, total p99 was 20.04 µs at the 05D.3 baseline and 19.92 µs in 05D.4. All matched timeline and piano-roll replays completed. This is separate from clocks, allocations and buffering inside production vendor wrappers and the actual device.
- Reproducible benchmarks use `KeysProjectPlaybackTests --arrangement-built-in-bench` and `KeysProjectPlaybackTests --bench`. Signed desktop logs include the observed 44.1 kHz/512-frame configuration and periodic JUCE device CPU readback. Individual desktop preparation and attachment timings remain open for the integrated run. See the persistent artifact’s evidence directory for raw benchmarks and regressions.

## Human acceptance build

```sh
root="$HOME/Applications/Keys DAW - Phase 05D.4"
open -n -a "$root/Keys DAW - Phase 05D.4.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" \
  --args --keysui --keysui-arrangement "--keys-project=$root/fixtures/Arrangement playback acceptance.keysproject"
```

1. Play the six-lane disposable project. Verify the playhead advances and the unavailable AU is listed as silent.
2. Stop, enable **Loop**, and use 0 and 3840 ticks as the bounds. Restart and click the ruler inside that range. Verify seek and wrap.
3. Use **Preview** and **Play Arrangement** to switch owners. Stop and, where appropriate, check actual instrument sound and note release with your audio device.
4. Use the sibling **Legacy overlaps.keysproject** fixture to check playback refusal and unchanged placement visibility.

Build provenance, fixture hashes and raw logs are in the same application directory.
