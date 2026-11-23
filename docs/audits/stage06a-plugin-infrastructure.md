# Stage 6A — Plugin discovery and lifecycle infrastructure

## Architecture and scope

Keys now offers a native-backed Plugin Browser in the embedded arranger. Discovery runs on a registry worker, with separate JUCE helper processes for enumeration and for inspecting each candidate. The main process does not instantiate vendor plugins to build the catalogue. The processor lifetime foundation is compiled and tested with detached fixtures. It has no browser load command and no audio callback owner in this milestone. DeviceRender, Arranger, project preview, the engine render paths and the project/style schemas are unchanged.

## Files added and modified

| Area | Files |
| --- | --- |
| Build | `CMakeLists.txt` |
| Native workspace integration | `src/Main.cpp` |
| Protocol and helper | `src/plugins/ScannerProtocol.h`, `ScannerProcess.h/.cpp`, `ScannerMain.cpp` |
| Catalogue | `src/plugins/PluginIdentity.h`, `PluginRegistry.h/.cpp` |
| Detached processor lifecycle | `src/plugins/PluginLifecycle.h/.cpp` |
| Embedded UI | `frontend/src/main.tsx`, `PluginBrowser.tsx`, `plugins.css` |
| Tests | `tests/PluginScannerTests.cpp`, `tests/PluginLifecycleTests.cpp` |

## JUCE build and formats

`KEYS_PLUGIN_HOSTING` defaults on for macOS. The app links JUCE 8.0.12's GUI processors module with `JUCE_PLUGINHOST_VST3=1` and `JUCE_PLUGINHOST_AU=1`. The native-only app builds with hosting enabled and bundles the scanner, while the Plugin Browser itself requires the embedded UI. The helper uses `juce_audio_processors_headless` and registers formats with `addHeadlessDefaultFormatsToManager`. The app-side foundation uses `addDefaultFormatsToManager` when explicitly asked to load a detached processor. macOS CoreAudioKit supplies the GUI AU wrapper's link symbols in the app. Neither target uses `juce_audio_plugin_client` or builds a plugin product.

VST3 uses JUCE's default installed bundle locations. Audio Units use the registered component catalogue for AUv2-compatible discovery. AUv3 components that need asynchronous scanning are excluded by the current enumeration mode. Windows VST3 is a future build and process-supervision port. Instrument classification comes from JUCE descriptions, with the complementary class displayed as Effect.

The pinned JUCE distribution contains its dual-license terms and the bundled Steinberg VST3 SDK MIT notice. Confirm the intended JUCE licensing basis and preserve required notices when packaging. Sign the nested helper and qualify Hardened Runtime/library validation, notarization and vendor module loading against the distributed package. This milestone verified local arm64 development builds. [JUCE 8.0.12 license](https://github.com/juce-framework/JUCE/blob/8.0.12/LICENSE.md) · [Apple library validation](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.security.cs.disable-library-validation).

## Isolated process and protocol

The bundled `Contents/Helpers/KeysPluginScanner` receives a protocol version, verb (`enumerate` or `inspect`), and `VST3` or `AU` as positional arguments. Inspect takes one candidate. VST3 requires an existing absolute `.vst3` path; AU requires a registered component-style identifier. The launcher uses `posix_spawn` with argument vectors and a dedicated reply pipe. The helper redirects its ordinary stdout away from the reply descriptor so vendor logging does not corrupt framing. No shell or network service participates.

One UTF-8 JSON envelope is delimited by EOF and checked against successful child exit. The envelope contains integer `version`, boolean `ok`, array `items`, and string `error`. Limits include 4,096 candidate/response items, 4,096 UTF-8 bytes per candidate, 2 MiB per reply, and depth eight before the recursive JSON parser. Inspect metadata includes format, identity, name, manufacturer, instrument flag, location and native JUCE description XML. XML remains native. The parent consumes nonblocking output, gives format enumeration 15 seconds and each candidate 12 seconds, kills and reaps a hung or cancelled child, and records errors independently. Vendor execution is confined to the helper process for discovery, with the user's local privileges. This is fault isolation for the scanning app. It provides no security sandbox, vendor side-effect containment or future rendering isolation.

## Registry and cache

Default cache lives under JUCE's per-user application-data folder in `Keys/PluginCatalog-v1.json`. Opening the browser reads a bounded cached snapshot. Launch and restart do no automatic full scan. Scan and Rescan both perform explicit full discovery, deduplicate candidate paths and replace the successful catalogue snapshot after completion. Format-level enumeration failures retain the old results for that format. Cached failure entries remain visible after restart. Candidate failures are skipped for the rest of the current pass, and a later explicit rescan retries them.

AU IDs derive from the registered type/subtype/manufacturer identifier. VST3 IDs use the normalized vendor and JUCE's exposed 32-bit class UID with a legacy/name fallback where necessary. A duplicate identity keeps the first candidate in deterministic path order. Full VST3 class IDs, collision handling across vendor metadata changes, per-candidate fingerprints and richer alternative-install selection remain future work.

## Native bridge and Plugin Browser

The existing native bridge accepts an additive `type: "plugins", version: 1` request with `status` or `scan`. Status contains progress, current candidate, cache state/error, metadata and failures. The React screen polls during a scan and filters the existing catalogue independently by name/vendor, format and type. It reports zero matches, scan progress and failure details. Scan continues under the native owner when the browser is closed. The workspace avoids forwarding arranger shortcuts while the browser has focus.

## Lifecycle foundation

`PluginLoadRequest` contains native identity, an optional installed descriptor and actual device configuration. Missing descriptors and mismatched identities produce a Missing result. The future caller determines transport eligibility and owns request-generation and cancellation checks. JUCE's asynchronous callback returns a detached result on the message thread. The RAII lease calls prepare with the supplied rate and maximum frames, owns both the processor and any format-manager lifetime reference, and releases before destruction. Preparation failure releases the partial instance. Fixture tests exercise transfer through a move-only pointer and prove that the test processor never receives a process call.

A future plan may borrow a prepared instance only until the control owner receives audio quiescence acknowledgment. That owner must defer release/destruction until all render references retire. No render lease transfer or editor is wired in Stage 6A. Bus negotiation, live instance-generation policy and vendor method affinity beyond the initial message-thread contract are Stage 6B work.

## Automated verification

Release passed all six CTest suites after moving the cache fixture into the writable build directory. The fixture suite covers valid metadata, invalid and missing paths, unsupported formats, empty enumeration, duplicate identity, malformed and oversized replies, nonzero exit, intentional signal crash, timeout, continued scanning after a failed candidate, incompatible cache version, cache reload and explicit rescan. The detached lifecycle suite covers success, ownership transfer, preparation failure, reported creation failure, Missing, release order and VST3 identity stability across path changes. The four existing regression suites were retained. Embedded TypeScript/Vite and macOS Release linking passed. Native-only Release linking and helper bundling were verified.

Debug ASan/UBSan passed all six CTest suites. The initial cache-fixture failure was caused by the sandbox blocking JUCE's system temp directory. The fixture still asserts cache writes and now uses its CTest build directory.

## Desktop verification

An isolated build used a separate bundle ID, application name and cache folder to preserve the user's live Keys session. Opening Plugin Browser and starting an actual scan exposed progress for 141 candidates. The search field accepted input while scanning. The completed scan found **132 installed entries** (58 VST3 and 74 AU), and searching for Kontakt showed results in both formats. Of nine failures, five returned no compatible plugin classes, three reached the deadline and one child ended unexpectedly. The app stayed responsive and completing the scan produced a usable catalogue. After quitting and relaunching the isolated build, the browser immediately showed the same cached count and failure status without a new scan. The arranger then entered Playing and Stopped through its existing transport controls. This UI check did not capture audio.

## Audio baseline and limits

The pre-change Apple M5 headless benchmark used 48 kHz and 256-frame blocks for routed legacy audio. Active mean/p95/p99/max were 8.16/9.92/13.75/105.38 µs, with 0.408% process CPU, 8.72 MiB peak RSS, zero render overruns and two scheduled misses. The headless engine-plus-clip-player benchmark measured 1.458 µs p95, 1.584 µs maximum and 15.42 MiB peak RSS after the dense edit/freeze workload. Release regression tests cover 44.1/48 kHz across 64/128/256/512 frames and existing allocation guards exercise bounded Keys-owned paths. In the post-build run at the same settings, routed legacy mean/p95/p99/max were 7.13/9.79/14.12/112.12 µs with 0.391% CPU, 8.72 MiB peak RSS and zero overruns or scheduled misses. Engine-plus-player p95 was 1.417 µs with the same 15.42 MiB peak RSS after editing. These short runs do not isolate scheduler noise and bypass actual JUCE device dispatch.

Actual macOS playback callback p50/p95/p99/max, allocations within JUCE device dispatch, underflows, loopback, device switching, reconnects and the physical 128/256/512 matrix were not measured. Stage 6A adds no audio processing. The real-device baseline is still an explicit gate before relying on hosted processing. Scanner failures, library validation in signed builds, vendor auth dialogs and future in-process plugin faults require separate qualification.

## Stage 6B readiness

The discovery and detached lease foundations are available. Before wiring audio, qualify the signed helper/host packaging and obtain the device baseline. Then validate one real VST3 and one AUv2 instrument with bus negotiation, device epochs, stopped-only changes, note cleanup and retirement before adding editor and state restore. No plugin rendering, effects, editor windows, project schema migration or Stage 6B code is included.
