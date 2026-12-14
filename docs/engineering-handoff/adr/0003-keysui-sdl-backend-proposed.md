# ADR 0003 · SDL3 and SDL GPU for the first KeysUI workspace

**Status** Accepted for the opt-in macOS Phase 04F workspace

**Decision date** 2026-12-07

**Scope** Rendering and windowing for the first opt-in, macOS-only KeysUI workspace. Extends [ADR 0001](0001-keys-next-direction.md) under [ADR 0002](0002-keys-next-preservation-boundaries.md).

## Context

Three isolated profiles share the viewport and replay. JUCE CoreGraphics establishes paint and view behavior. AppKit + Metal measures the native drawable path. SDL3 + SDL GPU provides the portable window and GPU interface with measured Metal throughput and a viable Cocoa window/child integration path. SDL's submission and fence markers leave display timing open. The controlled VST3 and Apple DLS AU trials support coexistence with the existing JUCE host. The [qualification record](../architecture/keysui-backend-qualification.md) retains these measurement and scope boundaries.

## Decision

- Start Phase 04F with pinned SDL 3.4.22 windowing and SDL GPU using Metal on macOS. Keep drawing, component, layout and event vocabulary in KeysUI and isolate the platform/GPU adapters. Include the upstream zlib notice in the app bundle.
- Use CoreText for shaped labels, Cocoa/AppKit native text entry where practical and AppKit providers for the first semantic tree. Native menus, clipboard and dialogs are platform services. Assess Windows/Linux providers before an OS support decision.
- Carry forward the existing JUCE audio, plugin scanner and format manager. Open current JUCE floating editors through the native owner. Direct embedding remains an opt-in qualification path. Preserve React/WebView and the JUCE native fallback during the migration.
- Maintain AppKit + Metal as the native presentation reference and JUCE CoreGraphics as the known baseline/fallback. Track SDL acquisition tail and compare matched presentation endpoints before performance promotion.

## Alternatives

- **JUCE CoreGraphics for new KeysUI** offers the least initial UI integration work and keeps mature text and accessibility hooks. It carries the largest experiment footprint and observed JUCE invalidation-to-paint waits. It remains valuable for fallback, device ownership and editor support.
- **AppKit + Metal as the primary KeysUI stack** offers the strongest current macOS integration and earliest access to native presentation timestamps, with the smallest experiment distribution. Its window, platform events and graphics would require parallel platform-specific implementations to reach Windows or Linux.
- **SDL3 + SDL GPU** shares the surface and pipeline abstraction across supported OS targets. It adds an explicit text and semantics layer, SDL release/pin and packaging maintenance and GPU driver/backend qualification. The same high-level stack spans targets, while portability requires shader, platform services and plugin qualification work.

## Consequences and approval gates

The approved scope selects the **opt-in macOS Phase 04F workspace** and retained floating-editor transition. A requirement to ship on Windows or Linux in the first slice needs new platform evidence and decision review. Qualify voice, real IME, pointer capture, DPI transitions, presentation behavior and representative existing AU/VST3 editors before promoting native work beyond the approved opt-in workspace. Retain the original device path, formats and fallback so the UI can be withheld independently. [Issue classifications](../architecture/keysui-backend-qualification.md#open-qualification-and-decision-matrix) · [Approved Phase 04F plan](../architecture/keysui-phase-04f.md) · [Implementation and results](../architecture/keysui-phase-04f-implementation.md)
