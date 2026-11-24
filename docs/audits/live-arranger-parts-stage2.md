# Live Arranger multitrack parts — Stage 2

`Arranger::renderLegacyBlock` can fill a bounded caller-owned clock trace and Drums, Bass and cue stems. Frame-zero captures the effective state after command application. Step boundaries carry the exact next frame, including the frame immediately after a block when a boundary lands at its end. Points include transport sample, section-pass generation, section and bar position, fractional tick, sampled tempo and recording/count-in flags. Overflow is reported in the trace without altering audio. Fill sampling remains at the original hardware block edge, queued transitions at bar boundaries, and BPM is sampled once per hardware block. MIDI Learn and recording host timestamps retain their original paths.

`LegacyArrangerMixer` prepares two unity-gain dual-mono routes, their fixed audibility mask, stereo master and scratch before rendering. It advances the Arranger once per hardware block, chunks only the AudioEngine mix, and adds cue after mixing. Oversized blocks fall back to direct sum. Production still uses the direct callback and its original summing expression. This stage adds no second device callback, hosted playback, or assignment UI. Dynamic section masks and device qualification remain subsequent work.

## Verification

All eight Release and all eight ASan/UBSan CTest suites passed. Embedded and native-only macOS Release builds, TypeScript and Vite passed. Engine fixtures compared direct and adapted traces field-for-field at 44.1 and 48 kHz with 128, 256 and 512 frames. Intro entry to Main A matched an independent one-frame reference. Fixtures cover the Main sections, re-entry, immediate Fill and return, Break, Ending, tempo changes, count-in, recording, MIDI Learn, dense notes, overflow, and oversized blocks. C++ allocation instrumentation observed zero heap operations around render.

A separate Release harness compared 6,272,000 mono float samples from Stage 1 and the final default direct path. The streams were bit-identical. The opt-in mixer differed from direct sum by at most 5.96046448e-08 across all six configurations due to the order of floating-point summation.

## Matched headless benchmark

`KeysEngineTests --bench-legacy-mixer` used 10,000 unpaced Release blocks after 100 warmups per configuration on arm64 macOS 26.6. Both paths used the same dense-note style, stereo output and repeated Main/Fill commands. Times are microseconds per block, reported as p50 / p95 / p99 / max.

| Rate / frames | Direct | Stems + trace |
| --- | --- | --- |
| 44.1 kHz / 128 | 0.583 / 0.625 / 0.750 / 7.834 | 1.417 / 1.500 / 1.666 / 6.625 |
| 44.1 kHz / 256 | 1.000 / 1.333 / 1.334 / 2.459 | 2.791 / 3.125 / 3.167 / 7.459 |
| 44.1 kHz / 512 | 2.000 / 2.667 / 2.708 / 17.000 | 5.542 / 6.291 / 6.333 / 19.000 |
| 48 kHz / 128 | 0.459 / 0.500 / 0.625 / 2.209 | 1.375 / 1.417 / 1.542 / 13.667 |
| 48 kHz / 256 | 1.000 / 1.042 / 1.334 / 13.625 | 2.791 / 2.834 / 3.125 / 16.167 |
| 48 kHz / 512 | 2.000 / 2.625 / 2.667 / 15.875 | 5.542 / 6.250 / 6.292 / 20.250 |

No measured block exceeded its nominal budget. These fixtures establish no physical-device underrun or plugin performance results. Stage 3 must qualify note cleanup at trace overflow and block-edge transitions, detach before processor retirement, and actual plugin timing.
