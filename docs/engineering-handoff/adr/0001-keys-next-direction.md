# ADR 0001 · Keys Next direction

Date 2026-12-06
Status **Accepted direction** by the Keys Next Phase 00 brief

## Context

Keys already runs a live MIDI arranger, project editing and macOS instrument hosting with C++20, JUCE and an embedded React interface. The project seeks professional DAW capabilities while retaining the arranger's musical behavior, working formats, low resource use and real-time reliability. Its existing architecture and tests provide the migration baseline. [Architecture](../01-ARCHITECTURE.md), [Project state](../12-PROJECT-STATE.md)

## Decision

- Keep C++ as the primary implementation language. Keep document, scheduling, audio and persistence authority native.
- Use SoundCraft as an engineering reference and a candidate for selective, license-reviewed source translation into C++. Research source and tests at a pinned commit and record provenance for each candidate.
- Develop KeysUI as Keys' custom native C++ UI framework. Retire embedded React, TypeScript and WebView incrementally once native workflow parity and an accepted transition are verified.
- Evaluate JUCE dependencies by boundary and replace selected dependencies only when correctness, portability, maintenance and measured performance justify it.
- Preserve live arranger timing, styles, chord response, recording, MIDI Learn and fallback behavior throughout. Cross-platform support and real-time audio performance are primary constraints.

## Alternatives and consequences

Keeping the embedded frontend indefinitely would preserve its proven workflows and mature build path, while retaining the WebView bridge and a second UI technology stack. Wholesale replacement would concentrate regression and portability risk and delay usable improvements. Incremental slices allow comparison against existing desktop workflows and a rollback path. Keeping JUCE adapters while evaluating replacements preserves mature device and plugin handling while the portable boundaries are clarified.

KeysUI graphics, windowing, GPU/render backend, text, accessibility and cross-platform integration approaches remain proposals for later evaluation. The same applies to JUCE replacement targets, plugin isolation and individual porting candidates. Each choice needs source evidence, an acceptance plan and a subsequent decision record. Phase 00 establishes direction and documentation. [Roadmap](../08-ROADMAP.md)
