# Stage 6B plugin restoration hotfix

## Root cause reproduced

The Stage 6B project persists the instrument slot and opaque state. The local Stage 6A catalogue supplies the installed JUCE description used to instantiate that identity. In baseline `85a010f`, registry construction parsed the versioned envelope and then required every entry to pass metadata validation. One damaged row invalidated the entire catalogue. I reproduced that failure by introducing one incomplete AU row into a copy of the installed catalogue. The baseline registry reported an invalid cache and returned no description for the intact TyrellN6 VST3 record. A successful scan replaces the catalogue in memory and on disk, which explains how a scan can recover from this failure. The catalogue present at the time of the original report was unavailable. The current catalogue, written after a rescan, resolves the instrument under the baseline too.

The registry is constructed synchronously on the first browser or project lookup. Project open runs on the message thread and restores the selected MIDI track after installing the deserialized project. The lookup completes before JUCE's asynchronous instance creation begins. There is no evidence of a race with cache loading. A rescan refreshes the catalogue for a subsequent lookup. It does not automatically retry a failed project restore.

## Changes

- `src/plugins/PluginRegistry.cpp` retains valid rows from a readable cache, deduplicates exact format/identity pairs, and reports skipped rows. Unreadable or incompatible envelopes still produce an empty catalogue with a diagnostic. No automatic scan was added.
- `src/Composition.h` and `src/CompositionHosted.cpp` distinguish unsuccessful lookup from unsuccessful creation or preparation. The cached XML must match the requested format and stable identity. A saved instrument goes through restoring before its prepared processor becomes ready. Its project slot and opaque state survive failures. The readiness check reads a lock-free processor failure flag shared with the audio thread. During playback the existing preview still owns callback attachment and borrowing. Creation, state restore, preparation and processor destruction retain their existing message-thread paths.
- `frontend/src/compositionBridge.ts` and `frontend/src/CompositionView.tsx` show the native restoration state and identify ready instruments, failed loads and built-in preview fallback. The editor action remains gated on a prepared processor.
- `tests/PluginScannerTests.cpp` checks cache-only lookup, identity misses, partial cache recovery and malformed JSON. It also retains the existing controlled scan and reload coverage.

## Regression results

All six Release CTest suites and all six Debug ASan/UBSan CTest suites passed. Embedded and native-only macOS Release builds passed. TypeScript typecheck and Vite production build passed. Existing fixture coverage checks processor creation and preparation failure, MIDI event rendering, and missing instrument identity and opaque state round-tripping. Existing legacy arranger tests passed. The new automated test isolates catalogue restart and corruption behavior. The complete playback probe below uses installed instruments.

## Real instrument verification

Fresh native probe processes linked to the embedded Release implementation opened saved project copies and used the existing catalogue with no scanner helper. They deserialized the projects, resolved the exact identities, supplied saved state to the production loader and rendered the projects' MIDI clips through the existing scheduler and hosted processor at 44.1 kHz with 512-frame blocks.

| Instrument | Saved state bytes | Peak left-channel sample |
| --- | ---: | ---: |
| u-he TyrellN6 VST3 | 7,575 | 0.198639 |
| u-he Diva AU | 8,010 | 0.271225 |

TyrellN6 passed a repeated fresh process open and also rendered using the partial catalogue rejected by the baseline. The production catalogue checksum was unchanged across the repeated open. Diva AU needed execution outside the tool sandbox because the sandboxed process could not resolve the registered Audio Unit. These checks verified PCM output and did not measure physical device playback or compare every saved parameter. TyrellN6 AU was not tested in this hotfix.

## Remaining verification

Desktop automation was denied access to MIDI Arranger. The exact condition of the original failed catalogue remains unknown. A missing or unreadable catalogue still requires rebuilding it before the saved instrument can be resolved. Other plugins, including third-party state acceptance and system registration failures, remain dependent on their installed configuration.

## User desktop follow-up

The user subsequently confirmed that saved instruments restore and play without rescanning. This verifies the desktop restoration workflow that was pending when the audit was first written.
