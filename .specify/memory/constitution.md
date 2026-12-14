<!--
Sync Impact Report
Version: 1.0.0 -> 1.1.0 (new governing requirements)
Modified: Governance (versioning and compliance review)
Added: VI. Functional completeness and reuse
Removed: none
Templates and skills: reviewed for impact; consume constitution at runtime
Deferred: none
-->
# Keys Engineering Constitution

## I. Native authority and clocks

Native C++ owns audio processing, MIDI scheduling, document validation and persistence. React presents canonical state and sends versioned commands. Maintain one authoritative clock per playback domain and one registered device callback. Preserve Live Arranger timing and the original legacy renderer. Lift the Arranger parts capability gate only after documented physical-device qualification and desktop acceptance, with explicit user approval.

## II. Real-time safety and performance

Keys-owned callbacks use bounded, prepared resources. They must perform no heap allocation, blocking locks, filesystem or network access, logging, UI work, large-object destruction, or plugin creation, preparation, state capture or destruction. Keep plugin lifecycle and reconfiguration, including resource release, on the designated non-audio thread after quiescence where applicable. Document ownership, backpressure, capacity and fallback. Preserve sample offsets and deterministic ordering. Release owned notes and sustain on stop, seek, loop, route and device changes.

Plan for the lowest practical latency, CPU and memory. Agree numerical budgets and representative workloads before implementation. Qualify against matched baselines using callback p50/p95/p99/max, deadlines and underruns, CPU, steady and peak RSS, and allocation instrumentation. Record hardware, rates, blocks, duration, build, and plugins/presets. Separate simulation from real-device evidence and Keys from JUCE/vendor behavior where measurable.

## III. Plugin ownership and durable documents

Independently editable instances own independent processors and editor lifetimes. Reject stale requests and async completions. Detach and quiesce before processor retirement, and destroy editors before processors. Preserve unresolved identities and opaque state. Keep project and style saves independent and atomic. Preserve backward reading and require an explicitly approved migration and recovery strategy for schema changes.

## IV. Musician-centered interaction

Specify selection-follow rules across the timeline, clip editor, mixer and inspector. Label independent contexts clearly. Support keyboard focus, accessible names, undo/redo and explicit loading, disabled, error and recovery states. Visible actions must perform their stated function or explain their unavailability. Use the existing design system and native validation.

## V. Approval, evidence and checkpoints

Spec Kit is the primary process. Obtain explicit user approval for the specification and technical plan before implementing. Record a constitution check in the technical plan. Reconfirm changes to architecture, schemas, capability gates or approved scope. Trace requirements to automated regression and manual acceptance, with evidence and limitations recorded separately. Preserve existing uncommitted work and create small reversible checkpoints only when authorized.

## VI. Functional completeness and reuse

A feature is complete only when the intended musician workflow works end-to-end through the actual desktop application. Record the workflow and results as acceptance evidence alongside automated tests.

Prefer shared editing, rendering and UI infrastructure across MIDI Project and Live Arranger. Preserve each workspace's document, timing and interaction contracts. Explain necessary duplication in the technical plan.

## Governance

AGENTS.md remains the repository instruction entry point. Apply these principles in specifications, plans, reviews and acceptance. Historical designs and audits remain supporting records. Escalate genuine conflicts for resolution. Amend this constitution through a reviewed change with explicit user approval. Use a major version for incompatible changes, a minor version for new or materially expanded principles, and a patch for non-semantic corrections. Review compliance at the technical plan and desktop acceptance checkpoints.

**Version** 1.1.0 | **Ratified** 2026-11-24 | **Last amended** 2026-11-24
