# ADR 0005 · Detached prepared track inserts

**Date** 2026-12-11

**Status** Architecture direction authorized. Qualification in progress.

**Related** [Preservation boundaries](0002-keys-next-preservation-boundaries.md) · [Exclusive desktop playback](0004-desktop-arrangement-playback.md) · [Realtime contracts](../architecture/realtime.md)

## Context and source audit

- Schema 1 already reads and writes ordered `Track::inserts` and `Bus::inserts` with stable plugin IDs, bypass and opaque state. The document validator checks unique slot IDs and state references. `TrackEdits` reserves ID high water for instruments and inserts. Track removal records insert descriptors and referenced state in shared structural history.
- PluginRegistry already discovers effects and instruments through its isolated helper. The existing description lookup filters to instruments. The async JUCE creation queue and PreparedPlugin lease are reusable with explicit effect-type and bus-layout validation. The current hosted MIDI wrapper has instrument-specific note and output handling.
- AudioEngine renders source segments at MIDI event offsets. A hosted insert called within each segment could run a vendor block for every event. The existing delay planner simulates intrinsic latency by adding delay to test routes. Real inserts already introduce intrinsic delay and require compensation only.
- ProjectPlayback borrows instruments from Composition. CompositionPreview uses the same DeviceRender slot and processes hosted instruments directly. DeviceRender serializes transitions through JUCE's existing control-side detach fence. Live Arranger preempts project playback and gives callback-safe stop notifications. Its clock, enhanced routing gate and Session are separate.

## Decision

1. Preparing a RenderPlan may bind a detached, borrowed ordered insert chain to an eligible MIDI instrument track. Normalize the track source into stereo scratch, run the prepared chain once per complete engine chunk, then apply normal track gain/pan, meter, delay compensation and summing. The no-insert path retains its existing rendering flow. All scratch, route validation and processor preparation occur on control. No new lock or allocated storage is required during rendering.
2. Use existing instrument-level ownership patterns at the slot level. Composition retains live leases and editors by stable track and plugin IDs and validates async job identity, project epoch and device epoch before adoption. Validate a new candidate before transaction commit. Reorder and bypass are one shared history change. Undo may restore a descriptor and schedule a fresh instance. Removed or failed pending candidates leave working content unchanged. Capture state and close retired editors only after borrowers detach. Existing file schema and React's project persistence remain intact.
3. Preserve the established file, clock and note-ownership policies for Preview, Arrangement and Live Arranger. A structural chain commit during project playback takes the existing explicit stopped transition, detaches and releases the previous delegate, then uses the new prepared plan on the next Play. No hot-swap, gapless claim or automatic note chase. Loading a candidate alone leaves the old delegate and chain active. Live playback and recording remain independent and retain priority.
4. Initially admit effects with symmetric stereo main I/O, auxiliary buses disabled, no MIDI I/O, initialized fixed latency and bounded processing. Enforce a small per-track and aggregate chain cap. Keep current sample/block limits and the 8,192-sample delay budget. Apply only compensation to the real intrinsic path. Bypassed, missing or not-ready effects are explicitly dry at the next preparation. A processor fault silences the affected route until safe re-preparation. Vendor parameter changes that invalidate timing require a stopped reprepare; continuously changing latency is outside the qualified contract.
5. Within a run, effects process silence in gaps and persist across musical loop wraps. Natural end must drain the compensated sample path and any supported finite effect tail for a bounded duration. Stop, seek, device interruption and plan replacement cut tails deterministically with reset on control after detach. Preview and Arrangement report any unsupported tail behaviour explicitly. Master/bus effects, sends, sidechains, new routing and automation remain deferred.

This reuses the existing source, engine, document and device paths. Per-event vendor calls would multiply DSP work under dense MIDI. A parallel effect engine or independent device endpoint would duplicate routing and complicate lifetime. Keeping the chain detached during structural changes makes the established quiescence guarantee apply to all published borrowers.

## Implementation and gates

- **Detached DSP.** Test non-commutative ordering, sample offsets and bounded block calls, bypass, failure isolation, true-latency impulse alignment, no-insert numerical parity and guarded allocation, retirement and backpressure. Check 44.1/48 kHz at 64–1,024 frames against the existing 70% buffer p99 budget, and no nominal deadline misses in measured fixtures. Record vendor DSP, device timing and display evidence separately.
- **Composition and desktop.** Add typed versioned chain edits using shared history and ownership. Test stable placement/MIDI/track IDs and opaque state across process restart, stale requests, failed replacement, missing restore, editor removal and undo/redo. Qualify explicit stopped changes during playback, Live Arranger priority and actual disposable AU/VST3 signed desktop workflow.
- Compare the same 05F.1/05D.5 viewport, editing and callback fixtures. Keep vendor acoustic and real-device deadline gaps open unless directly verified. Stop the dependent stage if safe ownership or processor behaviour cannot be established.

## Follow-up on desktop qualification

The bounded probe reached the same JUCE loader and processed Apple AULowpass and two installed iZotope VST3 effects. FabFilter Micro returned from instantiation, then failed the existing no-MIDI-input contract. The original signed desktop hang occurred earlier during controller initialization and did not reproduce in the protected console comparison. A passing helper cannot guarantee a later in-process call returns. No runtime admission change was made. Select a containment policy before desktop promotion. [Probe evidence and decision](../architecture/prepared-track-inserts-05f2.md#bounded-instantiation-follow-up)
