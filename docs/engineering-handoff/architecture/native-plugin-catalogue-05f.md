# Phase 05F · Native plugin catalogue and effect-chain decision

## 05F.1 · Catalogue search

**Status** HUMAN-ACCEPTED for the workflow reported on the integrated 05F.1 build.

**Owner-verified** AU/VST3 instrument search, replacement preserving MIDI, undo/redo and restored instrument selection.

**Separate checks** No-match and keyboard details, explicit rescan progress/failure, independent same-instrument instances, floating editor and retry/cancel workflows. [Acceptance reconciliation](../06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1)

Add Track and Change Instrument share the existing chooser. Search matches all entered words across the name, vendor and AU/VST3 format, ignoring case. A search with no matches disables confirmation. The chooser keeps a visible selection by exact catalogue format and identity when refreshing. It displays scan progress, the failure count and the first failure's candidate and reason. Hosted availability, rescan, retry, cancellation, asynchronous assignment and floating editors keep their existing owner. Search rebuilds only the chooser menu, with no document edits, note-index work, persistence or callback changes.

KeysUI Release 9/9, embedded fallback 8/8, native-only build, frontend 4/4 and focused ASan/UBSan 3/3 passed. Tests cover case and multiword matching, isolated scanner crashes, timeouts, malformed replies, bounded output, cached results and existing assignment and editor lifetimes. Signed desktop exercised an empty match, finding and assigning an Apple AU by name, replacing it with the fixture VST3 using a format query and opening the VST3 editor. A disposable seeded scanner failure appeared with its detail. The production scanner's live full vendor-library rescan remains open. The disposable project hash was unchanged. Across 13 small-catalogue samples, the rebuild was 0.078–0.391 ms on the message thread, excluding vendor load and display presentation.

Six matched signed replays finished with unchanged project hashes. On the 65,536-placement timeline, CPU submission p95/p99 was 0.593/0.680 ms compared with 0.616/0.744 ms on 05E, with steady replay RSS of 130.86 versus 130.89 MiB. At 4,096 placements, synchronous placement owner plus refresh was 0.929 ms p95. Matched 8,192-note roll scroll/move/resize p95 was 0.935/0.556/0.588 ms versus 0.974/0.558/0.587 ms. These endpoints exclude display presentation and physical input. Raw counters and traces accompany the build.

## 05F.2 · Effect processing decision

**Historical status** The owner has since authorized the architecture. The [05F.2 implementation report](prepared-track-inserts-05f2.md) records the current desktop qualification blocker.

The project codec already preserves stable track and bus insert descriptors and opaque state. PluginRegistry can discover effects through its existing scanner, but assignment resolves software instruments. Composition owns one prepared instrument and editor lifecycle per track. ProjectPlayback binds prepared instrument sources, while RenderPlan and AudioEngine expose source lanes, gain and summation, and test latency declarations. They do not prepare or execute ordered track/bus insert processors, real plugin latency or tails. A UI that offers active effect insertion would silently skip audible processing with the current path. [Document model](../../../src/project/ProjectDocument.h) · [Render plan](../../../src/engine/RenderPlan.h) · [Project playback](../../../src/ProjectPlayback.cpp)

The decision is whether to approve a dedicated effect-processing design or defer inserts and explicitly advance to 05G using the existing mixer paths. For dedicated design, qualify detached, bounded track insert processing first. Specify channel policy, placement relative to gain and sends, latency compensation and change reporting, bypass and tails, availability and fault behavior, state capture, and prepared binding retirement. Then qualify desktop integration with existing DeviceRender ownership. Bus inserts and wider routing require their own design. Initial acceptance should require impulse-aligned dry/wet paths, deterministic bypass and loop/seek cleanup, safe editor retirement and failed restore, unchanged link and MIDI data, allocation/overrun tests, and signed AU/VST3 verification. Until approved, preserve stored insert metadata and the existing callback.

## Human acceptance build

```sh
root="$HOME/Applications/Keys DAW - Phase 05F.1"
copy="$(mktemp -d)/Catalogue acceptance.keysproject"
cp "$root/fixtures/Integrated Arrangement acceptance.keysproject" "$copy"
open -n -a "$root/Keys DAW - Phase 05F.1.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" --args --keysui "--keys-project=$copy"
```

1. Open **Add Track**, Tab into **Search instruments**, enter a missing name and confirm that Add Track is disabled.
2. Search for **DLS** and add the Apple AU. Use **Change Instrument** and search for **VST3** to choose the fixture. Open and close its editor.
3. Compare another track using the same instrument, use Undo/Redo on the replacement, then save and reopen your disposable copy. Review your own acoustic and device behavior separately.
