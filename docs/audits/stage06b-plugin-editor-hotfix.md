# Stage 6B plugin editor hotfix

## Findings and change

The first editor-open request previously failed whenever a clip preview existed. The guard in `Composition::showInstrumentEditor` returned “Stop preview before opening the instrument editor,” forcing the user to interrupt playback to create the window. The editor command did not itself stop playback, detach the renderer, replace the processor or take the device callback lock. JUCE's `createEditorIfNeeded` serializes its editor bookkeeping independently of the Keys device callback.

The host now permits first editor creation on the JUCE message thread while the prepared processor stays attached to the existing preview. Closing the window hides it for reuse. Processor replacement and project teardown still destroy the editor window before releasing the processor, after preview detachment where required. The window owns its editor through a deleter that clears JUCE's active-editor registration before destroying it. A deterministic editor fixture exposed the stale registration when the editor did not clear it itself.

There is no reciprocal guard in `Composition::play`. The reverse-order symptom was not reproduced in the native render probe. The piano-roll Space shortcut belongs to the React window and keyboard presses directed to a vendor editor are outside that shortcut's scope. The desktop focus path could not be tested, so the reported reverse-order cause remains unconfirmed.

## Verification

All six Release CTest suites and all six Debug ASan/UBSan CTest suites passed. Embedded and native-only macOS Release builds, TypeScript typecheck and Vite production build passed.

The deterministic lifecycle regression checks a held note across editor creation, an editor-driven gain change, close and continued rendering, three create/destroy cycles, then editor creation before a fresh note and stop cleanup. It checks the editor registration and processor lifetime. Existing project, clip, catalogue, renderer and arranger suites cover persistence and legacy regressions.

A native probe reconstructed saved projects from the persistent catalogue and exercised the production loader, editor component, clip scheduler and hosted renderer. Both VST3 and AU returned native editor components. At 44.1 kHz with 512-frame blocks the measured left-channel PCM peaks were:

| Instrument | Before editor | While editor exists, after a parameter write | After editor deletion | Open editor, then play |
| --- | ---: | ---: | ---: | ---: |
| u-he TyrellN6 VST3 | 0.198639 | 0.265597 | 0.234759 | 0.290165 |
| u-he Diva AU | 0.271225 | 0.423029 | 0.424798 | 0.424305 |

These are rendered sample peaks from consecutive blocks, rather than a controlled measure of the real plugins' parameter response. The deterministic fixture verifies the parameter-to-output relationship. TyrellN6 was rerun after the registration cleanup. The Diva probe preceded that cleanup, which the deterministic fixture exercises. The real probe exercised editor components off-screen and did not test the foreground window, mouse interaction, hardware output, or dropout timing. Desktop automation timed out on the isolated application. The subsequent bundle-identifier lookup was ambiguous.

## User desktop acceptance

The user confirmed VST playback in both orders. Playback continued when the editor opened after playback began, and playback started successfully while the editor was already open. The user also confirmed restoration without rescanning.
