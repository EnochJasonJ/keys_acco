---
name: keys-audio-engineering
description: Plan, implement approved changes to, or review Keys audio callbacks, JUCE plugin ownership, render plans, MIDI timing, device transitions, and real-time performance qualification.
---

Read [AGENTS.md](../../../AGENTS.md), the [constitution](../../../.specify/memory/constitution.md), the [audio handoff](../../../docs/engineering-handoff/03-AUDIO-ENGINE.md) and [test handoff](../../../docs/engineering-handoff/06-TESTING-AND-BENCHMARKS.md). Check the relevant later design and audit against source.

- Trace the actual path from DeviceRender to clock, scheduler, mixer and processor. Identify playback domain, message-thread ownership, device epoch, quiescence and retirement. Check the legacy fallback.
- Review capacity, callback allocations and blocking, note and sustain ownership, sample offsets, event order and cleanup. Exercise stop, seek where applicable, loops, route changes, device restarts, overflow and stale completions with deterministic native fixtures.
- Compare matched runs over the approved sample-rate/buffer matrix. Record run settings, callback percentiles, deadline misses, device underruns, CPU, steady and peak RSS, and instrumented heap operations. Separate simulated and physical evidence and vendor cost where measurable.

Record findings inside the applicable Spec Kit plan, tasks or acceptance evidence. Apply the approved scope and preserve existing work.
