# ADR 0004 · Desktop Arrangement playback ownership

**Status** Approved direction on 2026-12-11. Implementation remains deferred to Phase 05D.4.

**Date** 2026-12-11

**Related** [Preservation boundaries](0002-keys-next-preservation-boundaries.md) · [Specification](../../../specs/002-native-arrangement-workspace/spec.md) · [Plan](../../../specs/002-native-arrangement-workspace/plan.md)

## Context

DeviceRender is the single registered JUCE callback. It currently switches between the Live Arranger endpoint and selected-clip preview. Detached ProjectPlayback already implements prepared multitrack MIDI and borrows hosted processors. Simultaneous delegates would require shared processor and playhead arbitration and a new note ownership contract.

## Decision

Use the existing exclusive project delegate slot for either Preview or Arrangement. Composition is the control owner. It settles the outgoing delegate after quiescent detachment, checks the device epoch and route generations, and attaches the prepared replacement. Live Arranger owns the device while playing or recording, including external transitions. Session stays headless and Live Arranger retains its clock.

| Transition | Control and callback contract |
|---|---|
| Idle to project playback | Verify live is idle, validate device epoch and bindings, prepare on control, and attach one project delegate. If live starts before attach completes, the existing live priority rule interrupts the project delegate before subsequent project rendering. |
| Preview ↔ Arrangement | Detach and quiesce, release notes/sustain and playhead ownership on control, then prepare/attach the requested mode. Publish truthful stopped, pending or playing state. |
| Live play or record arrives | DeviceRender gives the live endpoint priority at the callback boundary, latches project interruption and stops project audio. Its callback-safe notification performs no vendor cleanup. Control observes interruption, detaches, flushes owned notes and retires the borrowed delegate. No automatic resume. |
| Device epoch change, quit or route retirement | Detach and quiesce. Flush on control, clear the delegate's playhead, release editor/processor in the existing ownership order as needed. Restart requires a new valid device configuration. |
| Seek, loop edits, document/routing/instrument mutation | Execute on control while detached, with explicit stopped state and no hidden plan mutation. Play-from-seek uses the existing no-chase timeline. |

Do not add locks to the Keys-owned callback or change legacy clock behavior. Report device/wrapper and vendor effects separately. Desktop admission and borrowed-processor cleanup need tests beyond the current detached fixture.

## Alternatives and consequences

A separate registered Arrangement callback would compete for device and hosted processor ownership and complicate deterministic handoffs. A unified mixed-domain arrangement/live clock would change accepted live semantics and require a new Session/render contract. The exclusive slot supports incremental rollout and bounded lifetime, with intentional stops before Arrangement document edits and no concurrent audition. Before promotion, demonstrate live timing and record/count-in parity, deterministic cleanup, device restart, layout/epoch validation and callback bounds.
