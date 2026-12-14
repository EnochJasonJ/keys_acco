# Arranger part selection and legacy override baseline

The timeline now projects a section-local Drums or Bass override on its legacy row and displays the assigned instrument. Independently added parts retain separate rows. When sections share bars, the selected section takes precedence over those bars. Selecting the other section shows its own projection. The projection leaves shared bar and recorded MIDI data intact.

Timeline clicks and the inspector address the same section and Part ID. A style-load epoch prevents an ID selected in one style from resolving in another. The inspector waits for current rows and exposes no part actions until the explicit ID resolves. The **R** buttons still arm the legacy recording lane independently. The lower read-only roll follows that recording lane.

The inspector sends **Restore Built-in Drums** or **Restore Built-in Bass** for a legacy override and **Remove Part** for an independent addition. Native checks the style generation, section, ID, action kind, and exact stored part before applying the existing stopped edit transaction. Restoring an override reveals the previous built-in material under the same ID. An independent addition retains its selection ID across removal so Undo can resolve it again. Redo leaves it unresolved. Selecting a different part explicitly changes the selection.

The correction covers the React timeline, inspector, bridge and styles, native web projection and part commands, and focused C++ and frontend regressions. It uses the existing style history, document format, prepared playback, plugin owner, Arranger clock and capability gate.

## Automated verification

Verified on macOS 26.6 arm64 using JUCE 8.0.12 and Node 24.22.0.

- Release CTest passed **8/8**. The native project fixture now checks incorrect section, non-removable Bass, mismatched action, unchanged shared bar data, and restore, remove, undo and redo.
- ASan/UBSan CTest passed **8/8** with Apple Command Line Tools clang 21 and the macOS 27.0 SDK. The first sanitizer build, using the selected Xcode toolchain, timed out before the scheduler fixture produced output. The Command Line Tools rerun used the full suite and the same source.
- Frontend tests passed **4/4**. They cover override and added lane projection, overlap selection, unresolved and stale IDs, action labels, and selection across restoration and history. TypeScript, Vite and both embedded and native-only Release builds passed.
- The generated app and scanner helper passed strict ad hoc signature verification. Git whitespace checks passed for the correction. The build and test logs are in `/private/tmp/keys-part-selection-build.edKWsMeW/`.

The correction touches `frontend/package.json`, `frontend/src/Arrange.tsx`, `ArrangerPartInspector.tsx`, `arrangerSelection.ts`, `bridge.ts`, `compositionBridge.ts`, `transport.css`, `frontend/tests/arranger-selection.test.mjs`, `src/Main.cpp`, `src/project/ArrangerPartEdits.h`, and `tests/ProjectTests.cpp`.

## Desktop acceptance

Quit any open Keys instance and launch the gated embedded Release build.

```sh
open "/private/tmp/keys-part-selection-build.edKWsMeW/embedded-release/MidiArranger_artefacts/Release/MIDI Arranger.app" --args --arranger-parts
```

1. Open a disposable style. In MIDI Project, draw a one-bar drum pattern using MT Power Drum Kit AU. Open the plugin editor and complete any startup prompt. Verify audition, then use **Assign to Arranger → Main A → Replace Part → Drums** and confirm.
2. Return to Live Arranger. Confirm that Main A shows the AU region on the original Drums row with no additional replacement row. Click the region, then the Drums header. Both should show the same part and **Restore Built-in Drums** in the inspector.
3. Click the Bass header and an existing Bass region. Confirm Bass is selected and the Drums restore action disappears. Click the Drums **R** button and confirm only the recording arm changes. Use Tab and Enter to select a region and verify the same inspector behavior.
4. Switch to Main B and back. For a disposable overlap test, give Main A and Main B the same bar range. Select each section marker and confirm Main B still displays and plays its original pattern. Stop, restore Main A Drums, then Undo and Redo. Confirm the selected Drums slot follows the restored or built-in material.
5. Assign the same clip through **Add Part**. Confirm it gets a separate lane and **Remove Part**. Remove it, verify no other part is selected automatically, then Undo and Redo. Undo should reselect the same ID. Repeat replacement and restoration on Bass with a suitable clip.
6. Play and stop the enhanced style. Verify that the hosted override and built-in Drums are mutually exclusive, and that **Play built-ins only** still plays the legacy pattern. Exercise Fill and its return to Main. Save a copy and reopen it to verify projection and selection on a fresh style load.

## Evidence boundary

The previous desktop session established user-confirmed MT Power Drum Kit AU audio in MIDI Project and Arranger and track-local instrument changes. The updated desktop interaction checks above are pending. The earlier simulated routing probe verified override suppression, independent layering, unrelated shared-bar playback, legacy fallback and restoration across 44.1 and 48 kHz at 128, 256 and 512 frames.

Physical-device timing, deadline misses, underruns and vendor allocation remain unqualified. The previous MIDI-output buffer reserve, JUCE AU locking and buffer growth, and unity-gain auxiliary-output fold-down headroom risks remain open. This correction adds no processing to the audio callback.
