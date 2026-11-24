# Live Arranger multitrack parts · Stage 3

## Implementation

Stage 3 enables experimental schema-3 style playback in the embedded macOS build when launched with `--arranger-parts`. Default launches and native-only builds continue to use the legacy direct sum. Existing MIDI Project clip audition uses its own owner and retains first call on the existing DeviceRender preview slot when Live Arranger is idle. There is one registered audio-device callback and one Live Arranger clock.

- `Arranger.h/.cpp` expose optional frame-level section phase and detected root alongside the Stage 2 section/pass trace. Tempo and launch commands are sampled by the original renderer. Immediate Fill keeps its inherited phase and skips earlier attacks. The original recording, count-in and MIDI Learn paths remain in charge of their respective states.
- `engine/ArrangerPartRenderer.h/.cpp` prepare per-section AudioEngine plans, stable part-to-dense-track bindings, legacy stems, event lists and scratch. Additional built-ins use the mixer's existing voices. Mono and stereo hosted sources use the same track gain, pan and master sum as the stems. Cue is added separately. Route gain, pan, mute and solo come from the saved style when the plan is prepared. A route disabled by mute/solo or missing its processor does no vendor processing.
- `StyleInstrumentOwner.h/.cpp` own distinct processors and editor windows by Part ID on the message thread. Project and Style owners share the serialized JUCE instantiation queue in `plugins/PluginLifecycle.cpp`. A weak lifetime token, style generation and device configuration reject obsolete completions. The renderer borrows instruments only while DeviceRender owns the callback slot. Teardown detaches and waits for quiescence before destroying the plan, editors and processors. Processor creation, preparation, teardown and state calls stay outside the callback and its control-side lock.
- `Main.cpp` reports readiness in the existing status field and provides gated `arrangerParts` bridge actions for status, explicit legacy-only playback, enable/retry, and editor opening by Part ID and style generation. Initial pending loads inhibit Play and Intro, including MIDI Learn triggers for those commands. Unavailable and failed routes are reported. A schema-3 style can play with those routes silent. The original direct sum is available through the explicit legacy mode or a normal launch. Stage 4 assignment and mixer controls are outside this checkpoint.
- `plugins/HostedInstrument.h` reuses the existing mono/stereo processing buffer for prepared Arranger MIDI. Each eligible processor receives one block per musical chunk. A departing route can receive a separate one-frame cleanup block. Repeated passes coalesce cleanup and retrigger into the incoming processing block. No FX or vendor MIDI-output routing is included.

## MIDI and state

Each route owns note IDs, mapped pitch, channel/pitch reference counts and touched-channel state. Notes use authored pitches unless chord following is enabled. An attack uses the detected root relative to the saved source root, keeps the authored pitch if no root is detected and drops mappings outside MIDI range. A release uses the pitch recorded by the attack. Repeat, stop and section departure clear sustain, notes, controllers and pitch bend before subsequent attacks. MIDI capacity or a recoverable processing failure isolates the affected route. Built-in voices consume note events and use the existing AudioEngine synth behavior.

The JUCE playhead provides coherent sample/seconds position, section-relative PPQ, last-bar position, BPM, 4/4 meter and playing state. The section scheduler advances independently of a plugin's response to the playhead. A section launch resets section-relative PPQ, including when repeating a Main section; immediate Fill uses the inherited phase. Wrapper-specific tempo synchronization has not been measured with these presets.

Schema 3 is unchanged. Restore uses the cached format and stable identity without rescanning or opening the source project. Save quiesces the renderer, captures states into a candidate style, checks the per-state limits and uses the existing validated atomic writer. A missing or failed part retains its stored opaque state bytes. Where possible, device reprepare carries the current in-memory preset forward into the new processor. Editors are independent of selection and have no device detach on open or close. Vendor parameter/state notifications are tracked for quit protection. A vendor that changes opaque state without notification after a save may still require an explicit Save Style.

## Verification

- Configuration under test was macOS 26.6 arm64 and JUCE 8.0.12. The embedded and native-only Release configurations, Debug ASan/UBSan configuration, TypeScript and Vite production build were exercised. All eight Release suites and all eight ASan/UBSan suites passed. Both macOS Release builds, TypeScript and Vite passed.
- `KeysProjectPlaybackTests` covers the addition of two independent hosted fixtures beside Drums/Bass at 44.1 and 48 kHz with 128, 256 and 512 frames. Checks include channel separation, mono/stereo output, frame-zero attacks, root transposition and release after chord change, immediate Fill release and return, sustain reset, copied playhead values, stop cleanup, a route-local fixture failure, and zero render-time C++ heap operations in the instrumented fixtures. Existing arrangement, audition, clock transition, recording and legacy equivalence tests remain applicable.
- A standalone harness linked against the embedded app objects restored TyrellN6 VST3 and Diva AU together from the existing catalogue at 48 kHz with 512-frame simulated blocks. With both legacy lanes muted and the notes staggered, the output windows peaked at 0.29637 and 0.28867. After atomic save and reopen in a fresh owner, without a MIDI Project or rescan, the windows peaked at 0.29637 and 0.28801. The ordinary sandbox could load the VST3 but could not resolve the AU. The separately authorized macOS run resolved both. This is measured output, not an audible hardware or native-editor acceptance test.

## Headless performance

The focused Release harness rendered 512 simulated callback blocks at 48 kHz / 256 frames per row. It timed each fixture processor and subtracted their aggregate time from wall-clock time as an estimate of host overhead. The legacy stems ran throughout. Eight total parts is the schema limit in this workload with both legacy lanes retained.

| Hosted fixtures | Total parts | Total p50 / p95 / p99 / max (µs) | Mean fixture / host residual (µs) |
|---:|---:|---:|---:|
| 1 | 3 | 4.71 / 4.79 / 4.88 / 7.21 | 0.02 / 4.69 |
| 2 | 4 | 5.58 / 6.38 / 7.50 / 14.92 | 0.05 / 5.68 |
| 4 | 6 | 9.29 / 10.50 / 10.67 / 10.92 | 0.11 / 9.36 |
| 6 | 8 | 11.08 / 11.96 / 13.38 / 17.79 | 0.15 / 10.85 |

Zero simulated deadline misses against 5,333 µs. The separate legacy benchmark at 48 kHz / 256 frames measured a 2.17 µs p50 direct sum and 4.75 µs p50 for stems and trace. Its workload differs from the hosted fixture, so these are reference measurements rather than normalized overhead.

Each hosted route reserves 128 KiB of MIDI storage in the Arranger plan plus 64 KiB in the reusable HostedInstrument, and up to 8 KiB of PCM scratch per stereo route at the 1,024-frame engine cap. These are configured capacities and exclude plans, event lists, JUCE and vendor allocations. Physical-device deadlines, CPU/RSS under vendor load, native editor interaction, same-model vendor presets, dense controller bursts and vendor sync accuracy remain unqualified. In-process vendor crashes can still terminate Keys. Device reconfiguration falls back to the legacy renderer until the stopped control path can detach and rebuild. Existing JUCE device synchronization remains in place.
