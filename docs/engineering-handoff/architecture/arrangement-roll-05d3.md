# Phase 05D.3 · Arrangement and piano-roll selection

**Status** HUMAN-ACCEPTED for the workflow reported on the integrated 05F.1 build.

**Owner-verified** Open a timeline clip in the piano roll and edit linked and independent copies.

**Separate checks** Exact React placement handoff, changing selection during preview or a draft, deletion/reordering recovery, and explicit velocity and source-window cases. [Acceptance reconciliation](../06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1)

[Approved plan](../../../specs/002-native-arrangement-workspace/plan.md#05d3--piano-roll-integration) · [Placement contracts](arrangement-placements-05d2.md)

Composition owns one active placement ID and resolves it to the existing track and instance. A timeline click selects an exact placement. **Enter** or double-click opens the shared native piano roll. The native clip menu and React select command accept the placement ID; existing React track/instance requests retain the matching selection or fall back to the first match in document order. Both frontends still use the same note and placement history. Reopening keeps the populated-clip preference and derives the placement without saving workspace focus.

A different track or instance stops the outgoing preview. Same-track time-only moves preserve the roll and preview. An in-place source-window change cancels stale gestures and refreshes the window without rebuilding MIDI note indexes. Shared trims can rebind to a new instance as specified in 05D.2. The editor retains full source content for linked authoring and marks the placed window on the source ruler. Selection of a deleted placement recovers to its same-lane neighbor or an empty roll. Undo restores the previous stable placement where still available. No callback, transport ownership or project schema changes are included.

## Qualification

- Release KeysUI 9/9, embedded fallback 8/8, native-only Release built, frontend 4/4 and focused ASan/UBSan 2/2. Hosted fixtures compare exact selection across older React requests, verify zero roll rebind for time-only movement, require preview interruption for target changes, reject stale trim edits and compare linked and independent velocity through save/reopen.
- The signed build opened a linked placement by keyboard, stopped outgoing preview on target change, edited velocity and drew a note using the existing roll, exercised shared undo/redo from Arrangement, and inspected the other linked copy and the independent copy. After full quit and explicit reopen, React selected the bar-six linked placement without selecting its sibling. Its roll displayed both saved notes. Checksums and direct project comparison confirmed that the independent note and all original IDs, placements, routing and other content survived.
- Matched 4,096- and 65,536-placement navigation and edit replays completed. Owner plus refresh p95 was 0.867 ms and 5.325 ms respectively. Placement draft p95 was 0.348 ms and 0.362 ms to CPU submission. CPU submission does not measure display presentation or physical input latency. Acoustic, accessibility and independent realtime callback/device evidence remain open.

## Human acceptance build

```sh
root="$HOME/Applications/Keys DAW - Phase 05D.3"
open -n -a "$root/Keys DAW - Phase 05D.3.app" \
  --env "CFFIXED_USER_HOME=$root/manual-home" \
  --args --keysui --keysui-arrangement "--keys-project=$root/fixtures/Arrangement roll acceptance.keysproject"
```

1. In the Drums lane, choose the **Linked part** at bar 5 and press **Enter**. Change the note's velocity or draw a new note.
2. Return to Arrangement and select the linked copy at bar 6. It shows the same notes. Select **Independent part** to verify its original note stayed independent.
3. Exercise undo and redo from Arrangement, then save, fully quit and reopen. Choose **React UI → MIDI Project** and verify both linked placements and the independent copy in the Drums track.

Build provenance, disposable projects and raw replay and verification logs are in the same application directory.
