# Codex continuation checklist

This checklist prescribes future verification and does not authorize implementation. Start with [Start here](00-START-HERE.md), the [architecture](01-ARCHITECTURE.md), and [risks](07-KNOWN-ISSUES.md).

## Preserve context and source

- [ ] Inspect `AGENTS.md` and applicable parent guidance if present in the new workspace.
- [ ] Run `git status --short --branch`, `git branch -avv`, `git log -8 --oneline`, `git diff --stat`, `git diff --cached --stat`, and `git ls-files --others --exclude-standard`.
- [ ] Confirm that the source/service/test files in [the inventory](09-FILE-INVENTORY.md) are present. A clone of `515fbf8` is not the same snapshot.
- [ ] Preserve the untracked stages, current docs and checkpoint refs. Keep user files and any later edits separate from rollback.
- [ ] Confirm the desired stage and the acceptance matrix with the user before changing implementation.

## Establish build and test baseline

- [ ] Build Release React and native-only macOS variants with [the documented commands](00-START-HERE.md).
- [ ] Confirm React assets are embedded and loaded from the allowed resource-provider origin. Test native-only startup and `--native-ui`.
- [ ] Run all four Release CTest targets and relevant ASan/UBSan suites using [Testing](06-TESTING-AND-BENCHMARKS.md).
- [ ] Distinguish maintained suites from historical workspace-only harnesses. Record the known `check-phase12` baseline mismatch separately from new failures.
- [ ] If another OS is required, establish its toolchain, host UI support and build/test matrix explicitly.

## Desktop workflows

- [ ] Live arranger: select input, test MIDI Learn and shortcuts, chords, tempo repeat, immediate Fill, queued sections, stop and legacy style save/open.
- [ ] Recording: confirm one-bar count-in, epoch at next downbeat, excluded early notes, end-of-range, early stop and empty-take behavior.
- [ ] MIDI Project without MIDI input: create Bass/Drums, create/select a clip, use pencil/marquee/edge/velocity tools, clipboard, undo/redo, linked copy/fork and preview.
- [ ] Exercise actual native Open/Save As sheets with a temporary project, then reopen and verify stable note IDs/revisions. Check successful save, cancellation and bad-file errors.
- [ ] Switch to/from Live Arranger, MIDI Setup and native fallback. Verify preview stops safely and legacy state is preserved.
- [ ] Reproduce dirty project quit, one-shot stop and loop adoption, preview during a device change, and stale edits during project switch.

## Technical audits

- [ ] Compare bridge event/request fields with [the protocol](05-FRONTEND-AND-BRIDGE.md). Verify envelope/version and inactive-view validation, stale epoch/target, native ownership, focus and shortcut isolation.
- [ ] Audit file validation, atomic replacement, undo vs persisted history, revision ID stability, compatibility files and opaque plugin-state round trip.
- [ ] Follow plan/revision handoff ownership end to end. Verify one producer/consumer, callback-safe queues, ordered source replacement, release and reclamation on stop, and destruction after disconnect.
- [ ] Check note identity under same-pitch overlap, transposition, loop edits and port loss. In external paths, verify owned note releases reach the actual device.
- [ ] Benchmark sustained dense UI edits and callbacks on representative hardware. Record configuration, period, p95/p99, peak RAM and deadline misses. Keep headless and physical measurements separate.

## Prioritized blockers for the next stage

1. **Source continuity:** preserve the inspected uncommitted tree and checkpoints before relying on Git-based handoff.
2. **Plugin readiness:** approve target OS/format matrix, scan isolation, known test instruments, processor lifecycle, editor ownership and failure policy. Metadata exists; hosting does not.
3. **Real-time evidence:** preserve existing audio behavior and add device-level testing for latency, callback overruns, overflow and device changes under hosted load.
4. **UI and data safety:** verify actual dialogs and dirty-quit behavior, and retain unresolved plugin state on reopen.
5. **Scope guard:** [Full multitrack MIDI, audio media and final UI](08-ROADMAP.md) are later milestones. Keep them separate from Stage 6 hosting acceptance.
