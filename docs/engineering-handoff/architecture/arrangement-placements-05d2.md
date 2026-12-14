# Phase 05D.2 · Transactional Arrangement placement editing

**Status** HUMAN-ACCEPTED for the workflow reported on the integrated 05F.1 build.

**Owner-verified** Create, move, resize and duplicate placements. Linked and independent copies, undo/redo and reopening.

**Separate checks** Both trim edges individually, cross-lane moves, snapping and tie behavior, keyboard actions, deletion/recovery, rejected overlaps and stale or cancelled gestures. [Acceptance reconciliation](../06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1)

[Approved scope](../../../specs/002-native-arrangement-workspace/plan.md#05d2--authoritative-placement-edits) · [Viewport baseline](arrangement-viewport-05d1.md)

## Transaction contract

`CompositionArrangement.cpp` admits typed create, move, trim, duplicate and delete commands on the existing control-thread Composition owner. The placement ID, track, instance, content revision and exact source window validate stale captures. Placement bounds use widened ticks and half-open spans. Snap rounds to the nearest grid with later ties; duplicates snap forward from the end. New overlaps on the same lane are rejected. Saved overlaps stay loadable and undo can restore them. The playback limitation has no effect on file schema validation.

A move retains placement and instance identities. Trimming a window with other placement or scene references forks the instance only; left trim advances the source offset alongside the arrangement start, keeping retained notes at the same musical position. Linked copies share content. Independent copies get a fresh content ID and start with the same immutable payload. Deleting a placement retains its source records and high-water identity. History stores the affected records alongside MIDI edits in the shared undo/redo service. Timeline selection recovery uses adjacent editable placements without binding the note editor in this slice. Existing React and track-panel append actions share the same owner transaction and keep their end-of-lane position policy.

Pointer drags build a transient GPU overlay and commit once on release. Escape, focus loss, scroll and view changes cancel the draft. This slice reuses current clip preview and never attaches an Arrangement playback delegate.

## Qualification and performance

KeysUI Release 9/9, embedded fallback Release 8/8, native-only Release build, frontend 4/4 and focused ASan/UBSan 2/2. The shared hosted suite covers stale and rejected requests, source windows, overlap recovery, linked and independent IDs, scene references, repeated history and stable note fields. Its separate writer and reopen processes also execute placement edits across a mixed-instrument MIDI project and compare the complete serialized file across repeated saves.

Signed desktop created a snapped clip, trimmed both edges, dragged across tracks, duplicated both ways, used keyboard move/delete/undo, and saved and fully quit. Native reopen and the React MIDI Project handoff showed the same three resulting placements. The saved file retained all pre-existing contents and track assignments exactly, and reopen preserved its hash. The signed and sanitized placement replays cover 90 draft submissions and 40 commands. Native/React desktop coverage used a disposable fixture and did not provide acoustic, VoiceOver, physical input, display or independent callback evidence.

| Workload | Owner p95 | Refresh p95 | Combined p95 | Draft input to CPU submission p95 |
|---|---:|---:|---:|---:|
| 4,096 placements | 0.021 ms | 0.817 ms | 0.838 ms | 0.345 ms |
| 65,536 placements | 0.207 ms | 5.084 ms | 5.236 ms | 0.360 ms |

Matched 05D.1 arrangement worst action p95 at 4,096 and 65,536 placements was 0.657 and 0.612 ms. This slice measured 0.594 and 0.671 ms on the same navigation traces. The matched 8,192-note piano-roll scroll/move/resize p95 was 0.979/0.586/0.502 ms to CPU submission. The ordinary 8 ms release budget passed. Raw logs retain all sample percentiles and the separate CPU/GPU endpoints. The fixture replay uses `--keysui-replay-placement` with the included 4,096 or 65,536 dense timeline.

## Human acceptance build

```sh
root="$HOME/Applications/Keys DAW - Phase 05D.2"
open -n -a "$root/Keys DAW - Phase 05D.2.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" \
  --args --keysui --keysui-arrangement "--keys-project=$root/fixtures/Placement acceptance.keysproject"
```

1. Click a gap on a MIDI lane, then choose **New Clip** or press **C**. **Snap** and the placement grid control time rounding. The side rail supplies clip length.
2. Drag the center to move and either edge to trim. Try a same-lane conflicting move and check that it leaves the document intact. Try **Option–Arrow** for keyboard movement.
3. Use **Duplicate Linked** and **Duplicate Independent**, or **Command-D** and **Shift-Command-D**. Delete a disposable placement and exercise undo and redo.
4. Save, quit fully and relaunch the same project. Inspect the edits in Arrangement and use **React UI → MIDI Project** to verify the matching clip list.

The build directory includes the SHA-256 provenance, replay fixtures and evidence.
