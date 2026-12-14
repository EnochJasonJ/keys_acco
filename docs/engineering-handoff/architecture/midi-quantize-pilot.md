# Proposed pilot · selected-note swing and strength

**Status** Implemented in Phases 03A and 03B in the existing MIDI Project editor, device and file path. The project owner approved the arithmetic and performance gates before Phase 03B. Keep legacy Arranger edits, style timing, and project-wide or track-wide quantization outside this slice. [Verification](../06-TESTING-AND-BENCHMARKS.md#phase-03a-and-03b-verification)

## Reference and source treatment

SoundCraft v0.21.0 at `bebeea7bf9a167f884734209b27eb93403320be3`. `crates/midi/src/ops.rs` defines `QuantizeOptions` (line 22), `nearest_line` (61), and `quantize_with_seed` (83). The reviewed implementation delays odd grid lines by rounded swing × grid ÷ 3, returns the first equally near candidate in ascending grid order, and rounds the signed strength displacement. It includes optional randomization, filters and end handling beyond this scope. No additional Rust crate or foreign module is required. [Pinned algorithm](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/midi/src/ops.rs#L22) · [Pinned tests](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/midi/tests/it/ops.rs)

Keys implements the equations independently in [`quantizeMidiTick`](../../../src/project/MidiQuantize.h) using the pinned behavior as a reference. The C++ uses integer percentages and Keys' existing signed displacement arithmetic, tests floor-based neighbors, chooses the later equal-distance line and leaves clip bounds enforcement to the edit service. No Rust expression, fixtures, assets or runtime dependencies were copied. The link and source comment record the pin and symbol lineage. The upstream workspace declares MIT OR Apache-2.0 and retains its license texts and notices. Any future direct reuse needs its own license/notice entry. [Phase 01 license and provenance](../research/soundcraft-qualification.md#license-and-provenance)

## Request, controls and constraints

- Introduce `QuantizeSelectedMidiNotes` at the application command boundary. Target comprises active project epoch, selected `InstanceId`, `ContentId`, expected `RevisionId` and unique nonempty `NoteId` set. The v1 adapter uses the same existing selection and epoch checks, including the existing 32,000-ID wire limit. Require finite integral grid and options, reject malformed numerics, duplicates, empty/foreign IDs, a non-MIDI or deselected target, and stale versions before mutation. IDs refer to clip content, independent of display order, offset or zoom.
- Grid `g` is a positive unsigned 32-bit tick interval, taken from the MIDI Project grid selector (960/480/240/120/60 ticks). Current Quantize uses that selector even when drag snapping is off. Keys note time uses 960 PPQ, giving quarter/eighth/sixteenth grids 960/480/240. Origin is stored clip content tick 0, even when the editable instance is trimmed, placed at a nonzero Arrangement position or played in a loop. This action moves starts across the whole selected content range with the current note bounds, preserving instance trims, offset, loop and placement. Visually cropped notes use the current editor’s selection eligibility. No floating timing or sample-rounding changes.
- Control percentages are integral `swing` and `strength` in [0,100]. On the current v1 request, omitted fields default to 0 swing and 100 strength. The Quantize options dialog exposes labelled controls and a separate Apply action. Existing Quantize button and Q shortcut continue to submit the exact legacy action with current grid and default settings, even after using the popup. Options are local transient UI state, with initial 0/100 and cleared on document replacement. Disable Apply without editable selection or while an edit/dialog blocks action. Protect typing/IME and use current error/status surface. `quantizeLength` remains an existing native straight-grid mode for internal callers. The pilot action exposes start-only quantization.
- Place value math in `MidiEditService`'s current quantize operation. Use native validation, stable IDs and one revision per gesture. Select no new notes, change only selected starts, and retain duration, channel, pitch, velocity and non-note events byte-for-byte. Preserve unselected notes and high-water IDs. Reuse the service and prepared-playback ordering rules. Repaint selection by stable identity even if display order changes.

## Exact arithmetic

Let `t` be the current start, `D` the duration, and `L` the authoritative content length, with `0 ≤ t ≤ L-D` and `1 ≤ D ≤ L`. Work in signed 64-bit integers for all intermediates before converting checked results back. Current 32-bit grid/tick/length and bounded percentage products fit, including a line past the content. Validate these width assumptions if widened later.

1. For `swing = 0`, use the existing Keys nearest line exactly, `nearest = floor((t + floor(g/2)) / g) * g`. It selects the later line at an exact half-grid tie. Preserve the entire old branch and duration behavior for existing native callers.
2. For `swing > 0`, let `offset = floor((g * swing + 150) / 300)`. Let grid line `p(j) = j*g + offset` when index `j` is odd and `j*g` otherwise. Use mathematical parity for negative `j`. With `k = floor(t / g)`, consider `j ∈ {k-1,k,k+1}`. Since odd lines shift right by at most a third of a step before integer rounding, the nearest line is one of these neighbors. Choose the minimum `abs(p(j)-t)`, breaking a tie toward the **later** line, a Keys-specific choice that also gives straight behavior for a rounded zero offset. With 100% swing on 240 ticks the first pair is 0, 320, 480 (320:160 spacing).
3. Let `q = (nearest - t) * strength`. Set `move = sign(q) * floor((abs(q) + 50) / 100)`, with zero moving zero. This rounds half-away-from-zero on the signed displacement and matches current Keys strength math. Set `start = clamp(t + move, 0, L - D)`. Compute nearest before clamping the result, including when the closest line is outside the legal start range. Duration remains `D`. At strength 0 the command succeeds as a no-op for a valid target and selection.

| Input tick, grid, swing, strength | Expected start | Coverage |
|---|---|---|
| 120, 240, 0, 100 | 240 | Legacy exact tie. Upstream earlier line would be 0 |
| 159, 240, 100, 100 | 0 | Pair's first half |
| 160, 240, 100, 100 | 320 | Swung tie picks later |
| 399, 240, 100, 100 | 320 | Second half neighborhood |
| 400, 240, 100, 100 | 480 | Tie at next even line |
| 119, 240, 0, 50 | 59 | Negative half away from zero |
| 121, 240, 0, 50 | 181 | Positive half away from zero |
| 252, 240, 50, 50 | 266 | Pair offset 40, half displacement |
| 6, 5, 50, 100 | 6 | Rounded odd-grid offset of 1 |
| 1, 1, 100, 100 | 1 | Degenerate valid grid, rounded offset 0 |
| 399, 240, 100, 0 | 399 | Valid no-op |
| 319, 240, 100, 100 with L=420, D=100 | 320 | Snap to the last legal start |
| 405, 240, 100, 100 with L=540, D=100 | 440 | Nearest 480, clamped while preserving duration |
| 0, 240, 100, 100 with L=D | 0 | Full-length note |

Add boundary vectors at `UINT32_MAX`, candidate comparison against a wider brute-force nearest-line oracle, clamped upper edge, invalid grid 0 and bad numeric wire cases. Check all accepted straight cases against the original oracle including odd grids, strengths 0/50/100 and both signed directions. Optional filters, random seed behavior, note-end snap and cross-clip edits stay out of scope.

## Transaction and audition

Review expected project/clip revisions in control, resolve IDs against one immutable base, compute one candidate with existing service, validate, then commit or return stale/invalid/noChange. Only an applied edit marks dirty, invalidates redo and triggers a new snapshot. Empty or duplicate IDs, range/type errors and stale targets get the current v1 error/conflict contract. Rapid conflicting requests do not reapply relative moves. Undo/redo restores recorded revisions or values. Linked instances follow the same immutable content revisions. Independent forks keep their own content. Explicitly verify selection by ID through reorder, history, independent fork and document replacement.

For a stopped clip, next Play starts the edited revision. While preview is playing, `Composition::changed(true)` triggers existing control-side `CompositionPreview::update` preparation and `MidiRevisionPlayer` handoff. The current player adopts a prepared revision on start or at a loop boundary, with a new source generation and release-before-replacement. A running one-shot completes its active revision. Preserve this contract and its backpressure behavior. If publication fails, follow existing preview stop and allow explicit replay. A successful edit stays applied. Require the existing Play request to start a stopped preview and preserve the Arranger/recording priority. Test built-in and fixture-hosted audition, no spurious repeats of existing voices, stop/restart and loss of legacy idle eligibility. [Composition](../../../src/Composition.cpp) · [Preview](../../../src/CompositionPreview.h) · [MIDI revision player](../../../src/editing/MidiRevisionPlayer.cpp)

Save persists only normal native note fields in schema 1. Reopen reconstructs the same note data (IDs, starts, lengths, events, linked sharing, trims and overlaps) regardless of dialog control settings, retains existing unknown/missing plugin-state behavior, and follows existing history lifetime across reopen. Tests compare decoded unchanged content as well as canonical serialization where deterministic. Styles remain independent.

## Acceptance and performance budget

- First prove typed adapter parity alone across default inputs, stale epoch/revision, rejected selection, no-op, history and preview update. Add fixtures around both command and bridge shape at the normal entry. Then add opt-in arithmetic/options in an independently reviewable change. Confirm no callback/source-path changes and report tests, scope and reference provenance.
- Exercise table/oracle cases, large selections, invalid request atomicity, selection by ID through duration, trim and display changes, controller preservation, linked/independent content, undo, redo and save/reopen. Desktop native project chooser from the embedded editor, Q vs the options workflow, selection, conflict feedback, keyboard/IME/focus and saved/reloaded audition need live desktop acceptance. Compare existing default note velocities/ticks and prepared event offsets.
- Run `KeysMidiEditTests`, `KeysHostedProjectTests`, affected Project/Engine/Playback/Scheduler suites, full current CTest and ASan/UBSan, frontend type/build/tests and both desktop build modes. Match Phase 00 bar/Fill/Ending, tempo phase, count-in and part restore traces. Keep existing vendor/plugin and physical-device qualification distinct.
- Warmed Release matched machine/compiler, 64 three-note gestures on 4,096-note clip and same snapshot-preparation fixture, at least five repetitions. Phase 00 p95 was 140.708 µs edit and 38.334 µs preparation. Approved thresholds are straight p95 ≤1.2× the matched rerun, swung p95 ≤1.3× matched straight, preparation p95 ≤1.2× matched rerun and dense all-4,096 selected p95 ≤4 ms for control validation/commit excluding UI projection. Wire projection and desktop frame/input timing are outside these service measurements. Report allocations, p95/worst, machine config and selection distribution. Arithmetic is constant work per matching note and adds no render callback allocations or locks. Any missed budget requires diagnosis/review before promotion. [Phase 00 benchmark methods](../06-TESTING-AND-BENCHMARKS.md)

The pilot proves useful application extraction with one existing caller plus a direct native/test entry. It also tests the reusable port process of pin, provenance, independent or licensed implementation, Keys-specific invariants, oracle, regression, and reversible opt-in.
