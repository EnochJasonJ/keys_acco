# ADR 0002 · Preserve playback and plugin ownership during Keys Next

**Status** Accepted architectural direction

**Decision date** 2026-12-06

**Authority** Phase 02 architectural direction supplied by the project owner. Extends [ADR 0001](0001-keys-next-direction.md).

## Context

Phase 00 traced the existing device callback, Arranger schedule, prepared plans, stable identities and scanner helper. Phase 01 found worthwhile SoundCraft algorithms alongside an audio callback that drains structural work, an ownership ledger with different semantics, and in-process plugin discovery. Upstream qualification encountered an installed vendor exception during discovery. [Keys baseline](../12-PROJECT-STATE.md) · [Source audit](../research/soundcraft-source.md) · [Qualification](../research/soundcraft-qualification.md)

## Decision and consequences

- Preserve Keys' prepared render plans, stable note identities, transport and section timing, and existing render and plugin ownership boundaries as the starting contract.
- Keep plugin discovery isolated in the helper process. Retain JUCE audio and plugin services until any proposed replacements have been independently validated.
- Selectively port or adapt useful SoundCraft algorithms and capabilities through Keys-owned interfaces. Leave SoundCraft's callback architecture out of the migration.
- Use regression traces for unchanged timing, note ownership and file behavior. Require separate physical-device and vendor evidence before promoting experimental paths. [Realtime proposal](../architecture/realtime.md) · [Migration gates](../architecture/migration.md)

A wholesale callback or host substitution would couple research reuse to engine, device and workflow migration. The accepted option keeps those decisions independently reversible. The proposed interfaces, arithmetic and source treatment, implementation sequencing, platform policy, renderer/window dependencies, proof of concept and feature work remain subject to review.
