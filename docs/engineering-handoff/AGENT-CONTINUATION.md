# Keys Next · Agent continuation

**Snapshot** 2026-12-11, after owner approval of separate isolation and core DAW tracks. KeysUI remains opt-in on macOS. [ADR 0006](adr/0006-isolated-plugin-hosting.md) · [Architecture and measurements](architecture/isolated-plugin-hosting-05f2.md)

**Current checkpoints.** Track B is qualified through owner-accepted 05G.1 at `06e9eb2`. Track A retains the 05F.1 foundation at `8221961` and the separate 05F.2 attachment blocker. 05D.1–05F.1 are human-accepted for the reported integrated workflow. Remaining criteria are tracked in the [owner reconciliation](06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1). Phase 05C is complete and preserved at `checkpoint/keys-05c3` (`6e1b843`), including the owner-accepted reopen correction. 05F.2 remains blocked. The owner declined residual in-process hang risk and authorized isolated feasibility. The working-tree insert candidate and signed diagnostics are preserved. The arm64 fixture passed deterministic Release and ASan/UBSan fault cases. Its short 48 kHz matrix recorded four late route blocks in the grouped 64-frame case. ADR 0006 is owner-approved for disconnected implementation. Production attachment requires separate approval. The disconnected persistent worker runs compatible AU/VST3 effects. Wire v2 validates deadlines and recovers from injected sequence gaps. Nominal deadline and resource qualification still block attachment. Acoustic listening, actual device deadlines and physical timing are open.

## Start here

1. Read this document first, then [AGENTS.md](../../AGENTS.md) for mandatory repository rules. The [onboarding index](00-START-HERE.md) identifies canonical owners.
2. Verify branch, HEAD, index, modified files and untracked files against the [recorded baseline](#working-tree-and-handoff). Use the existing working directory. The checkpoint branches preserve the accepted 05B.4, 05C.1, 05C.2 and 05C.3 trees. A checkout of the active branch's HEAD alone lacks the working-tree implementation.
3. Inspect only the source, CMake membership and tests relevant to the authorised task. Verify the interfaces and assumptions recorded here. Avoid a repository-wide audit and repeating completed historical experiments. Consult linked canonical details when needed and follow the required feature onboarding in AGENTS.md.
4. Proceed directly with the next **approved** task. The user accepted 05C.3 and authorized sequential unattended work. Track human-pending status separately. [Execution ledger](OVERNIGHT-EXECUTION-LOG.md)

## Product and current maturity

Keys 0.7.0 is a C++20 desktop MIDI arranger and developing DAW. The original musician workflow is live accompaniment from incoming chord input, built-in Drums and Bass, immediate/queued section actions (Intro, Main A/B/C, Fill, Break, Ending), playable transitions and chord-aware bass. Users choose MIDI input and learn external controls, assign source-bar ranges to sections, arm a separate recording lane, record with a one-bar count-in and save independent styles. Selection and record arm are separate. Preserve dedicated key controls, fallback, timing and repeat behaviour. Local multitrack Arranger additions support legacy lane overrides and standalone Part IDs, routing and inspector actions. Hosted enhanced live parts remain gated by `--arranger-parts`. [User workflows](../../README.md) · [Stage history](02-STAGE-HISTORY.md)

The longer-term, Logic-inspired DAW direction includes project tracks and clips, a capable piano roll, MIDI/audio recording and editing, Arrangement, scene-based Session performance, instrument/effect hosting, mixing/routing, automation, interchange and bounce. MIDI Project clip editing, preview, persistence and macOS instrument hosting exist today. Arrangement and Session render/scheduling have native fixture coverage and lack full desktop device ownership. Audio asset/insert references are early scaffolding. Streaming, desktop project audio recording, expanded routing/automation and general DAW workflows need later scope. The separate Arranger DAW Experience spec was clarified and still needs technical-plan approval. [Roadmap](08-ROADMAP.md) · [Capability inventory](12-PROJECT-STATE.md#capability-inventory) · [Arranger DAW Experience spec](../../specs/001-arranger-daw-experience/spec.md)

Keys Next extracts application commands and read models into native C++ as needed, builds a portable-in-design KeysUI in increments and keeps the proven audio, plugin and legacy routes while establishing parity. [ADR 0001](adr/0001-keys-next-direction.md) accepts that direction and selective, license-reviewed SoundCraft research. [ADR 0002](adr/0002-keys-next-preservation-boundaries.md) preserves file, clock, plugin and control boundaries. [ADR 0003](adr/0003-keysui-sdl-backend-proposed.md) is **accepted** for the default-off, opt-in **macOS** MIDI Project workspace with SDL3/Metal, CoreText/AppKit and floating JUCE editors. Its historical filename and older proposal references still say “proposed”. WebView/React remains the default and legacy JUCE is available. Windows, Linux, full native parity and installer distribution remain unqualified.

## Ownership and data flow

```mermaid
flowchart LR
    SDL[KeysUI · SDL GPU Metal and AppKit] -->|captured IDs and command| C[Composition · control thread]
    C -->|immutable revision and preview readback| SDL
    React[React · embedded WebView] <-->|v1 requests and snapshots| W[WebTransport / MainView]
    W <--> C
    C <--> D[ProjectDocument / MidiEditService / ProjectFile]
    C -->|prepare or publish| P[CompositionPreview / PreparedMidiClip / RenderPlan]
    Host[PluginRegistry / scanner helper] --> H[Track and Part instrument owners]
    H -->|prepared processor lease| P
    H --> Editor[JUCE floating editors]
    IO[MIDI ingress and live controls] --> A[Arranger · section and count-in clock]
    A --> AP[Optional ArrangerPartRenderer]
    A --> R[DeviceRender · sole registered callback]
    AP --> R
    P --> R
    R --> Out[JUCE AudioDeviceManager · output device]
```

`ArrangerApplication → MainWindow → MainView` is the one desktop composition root. MainView owns the device, MIDI ingress, legacy style and MIDI Project Composition. Composition owns one `ProjectDocument`, `MidiEditService`, native file lifecycle and undo/redo scope. The style and project are distinct documents. An immutable `ClipRevision` is shared by readers; linked placements refer to one content ID and independent instances have distinct content IDs. Use project epoch plus instance/content/revision IDs and stable Note IDs. A UI selection can survive a compatible revision but never authorises an edit on a replacement document. The service validates a whole candidate, then associates one immutable revision and one history item with the gesture.

**KeysEngine** names the direction represented today by `src/engine/`, `src/editing/`, `src/session/` and their existing adapters. `RenderPlan::prepare` validates topology and prepares resources on control. `AudioEngine` processes bounded events against a published plan. `CompositionPreview` uses `PreparedMidiClip` and `MidiRevisionPlayer`, or the existing hosted processor lease, and retains existing safe adoption/readback behaviour. A playing edit follows Composition's existing refresh and loop/revision handoff. Live `Arranger` uses its own section, fill and count-in clock. Optional parts consume the same section trace. `DeviceRender` arbitrates the live endpoint and clip preview. Full desktop Arrangement playback and the headless `MusicalClock`/`LaunchScheduler` Session path remain separate.

**KeysUI** uses the existing JUCE/AppKit event pump and a message-thread timer draining SDL window events via `SDL_PeepEvents`. AppKit handles input, focus, native buttons and the editable Grid field. CoreText shapes title/status/location; the shared atlas handles grid labels. The view attaches to the same Composition and reads actual callback-observed preview position. SDL GPU owns the Metal device, swapchain, buffers, atlas and optional telemetry fence. Stable grid/note batches, selection and dynamic overlays invalidate separately. AppKit supplies native control roles and a named roll/selection summary. VoiceOver navigation and live IME still need direct coverage. React/WebView is created at normal launch or explicit native handoff. Handoff stops preview and reuses the same document. Constructor/runtime renderer failure has a React fallback route; dirty close uses the existing quit handlers.

**Threads and lifetime.** Main message/control owns document transactions, UI, chooser, JUCE processor lifecycle and editors. Scanning runs through the catalogue worker and helper subprocess; scan results are data. Existing per-track and per-Part owners validate slot generation, document identity and device configuration before processor attachment. Vendor DSP/editors run in-process. Hide or destroy editors before retiring processors, detach and quiesce borrowed render endpoints before reclaiming them, and keep opaque state and unresolved identity intact. Audio/MIDI crossings use the existing bounded ingress, handoff and readback contracts. Avoid allocation, blocking locks, waits, logging, UI/file/network calls and large destruction inside Keys-owned callbacks. JUCE SDK callback locks and vendor allocation remain independent risks. [Realtime contracts](architecture/realtime.md) · [Current runtime architecture](01-ARCHITECTURE.md)

## Where to work

Paths below are repository-relative. Inspect the named symbols and feature tests first.

| Need | Path and entry point |
|---|---|
| Startup, fallback, one owner | [src/Main.cpp](../../src/Main.cpp) · `ArrangerApplication::initialise`, `MainWindow`, `requestApplicationQuit`, `returnToReact`, `MainView::setWebTransportEnabled` and `handleWebRequest`. Touch only for a demonstrated shell/lifecycle issue. |
| Native input and ephemeral gestures | [src/keysui/Workspace.mm](../../src/keysui/Workspace.mm) · `Workspace`, `NativeRoll::mouseDown/mouseDragged/mouseUp/scroll/key/cancelDrag/refresh/render`, `KeysRollSurface`. Keep Cocoa types here and reuse AppKit capture/cancellation. [Workspace.h](../../src/keysui/Workspace.h) exposes the shell API. |
| View transforms and hit/selection | [src/keysui/PianoRollView.cpp](../../src/keysui/PianoRollView.cpp) · `PianoRollView::bind/project/click/marquee`; [ViewportModel.h](../../experiments/keysui-viewport/ViewportModel.h) · `Viewport::toMusic/toScreen`, `NoteIndex::project`, `hitTest`, `Selection::identities`. Draw and hit use shared projected geometry. |
| GPU and invalidation | [GpuScene.cpp](../../experiments/keysui-viewport/GpuScene.cpp) · `buildGrid/buildHighlights`; [GpuRenderer.cpp](../../experiments/keysui-viewport/sdl/GpuRenderer.cpp) · `GpuRenderer::initialise/draw` and destruction, acquire/upload/submit. Reuse the dynamic overlay before changing GPU APIs or the pin. |
| Typed projection and commands | [src/application/MidiWorkspace.h](../../src/application/MidiWorkspace.h), [QuantizeSelectedMidiNotes.h](../../src/application/QuantizeSelectedMidiNotes.h), [AdjustSelectedMidiNotes.h](../../src/application/AdjustSelectedMidiNotes.h) and [src/Composition.cpp](../../src/Composition.cpp) · `workspaceVersion/workspaceSnapshot/workspacePlayback`, `request/edit/execute`, `requestError/publishEdit/editReply`. Native shared requests can omit browser state via `includeState=false`. |
| MIDI data and persistence | [MidiEditService.h](../../src/project/MidiEditService.h), [MidiEditService.cpp](../../src/project/MidiEditService.cpp) · `AdjustNotes`, `commit/undo/redo/view`; [ClipIdentity.h](../../src/project/ClipIdentity.h), [ProjectDocument.h](../../src/project/ProjectDocument.h), [ProjectFile.cpp](../../src/project/ProjectFile.cpp) · `loadProject/saveProject` through `Composition::openFrom/saveTo`. Keep the existing codec and service. |
| React parity | [frontend/src/PianoEditor.tsx](../../frontend/src/PianoEditor.tsx) · `pointerDown/pointerMove/finish`; [CompositionView.tsx](../../frontend/src/CompositionView.tsx), [compositionBridge.ts](../../frontend/src/compositionBridge.ts), [src/WebTransport.h](../../src/WebTransport.h) · mirror command/reply and conflict handling. Keep React v1 payloads compatible. |
| Preview, transport, Arranger | [CompositionPreview.h](../../src/CompositionPreview.h), [DeviceRender.h](../../src/DeviceRender.h), [MidiRevisionPlayer.cpp](../../src/editing/MidiRevisionPlayer.cpp); [Arranger.cpp](../../src/Arranger.cpp), [StyleTimeline.h](../../src/StyleTimeline.h), [StylePartsFile.h](../../src/StylePartsFile.h), [ArrangerPartRenderer.cpp](../../src/engine/ArrangerPartRenderer.cpp). Keep these outside the gesture patch. [RenderPlan.h](../../src/engine/RenderPlan.h), [AudioEngine.h](../../src/engine/AudioEngine.h), [ProjectPlayback.cpp](../../src/ProjectPlayback.cpp) and [LaunchScheduler.cpp](../../src/session/LaunchScheduler.cpp) hold engine or detached playback work. |
| Hosting | [PluginRegistry.cpp](../../src/plugins/PluginRegistry.cpp), [ScannerProcess.cpp](../../src/plugins/ScannerProcess.cpp), [ScannerMain.cpp](../../src/plugins/ScannerMain.cpp) and [PluginLifecycle.cpp](../../src/plugins/PluginLifecycle.cpp); [CompositionHosted.cpp](../../src/CompositionHosted.cpp) · `Composition::showInstrumentEditor`; [StyleInstrumentOwner.cpp](../../src/StyleInstrumentOwner.cpp) · Part ownership. Use owner routes and existing scanner/cache policy. |
| Tests and target membership | [HostedProjectTests.cpp](../../tests/HostedProjectTests.cpp) · `workspaceContract`, `viewportFromRevision`, `qualifiedEditor`; [MidiEditTests.cpp](../../tests/MidiEditTests.cpp), [ViewportTests.cpp](../../experiments/keysui-viewport/ViewportTests.cpp), [ProjectPlaybackTests.cpp](../../tests/ProjectPlaybackTests.cpp). [Root CMake](../../CMakeLists.txt), [KeysUI CMake](../../src/keysui/CMakeLists.txt), [SDL pin](../../cmake/KeysSDL.cmake). The opt-in compiles KeysUI into `MidiArranger`; viewport binaries are independently gated. |

## Phase history and evidence

| Phase | Delivered and verified | Boundary or open item |
|---|---|---|
| **00** | Source/CMake audit, preservation snapshot, canonical handoff and reproducible baseline. Embedded Release 8/8 CTest, native-only build, frontend 4/4 and simulated benchmarks. | Historical result from a different dirty snapshot. Physical, installed vendor, platform and distribution gaps remained. [Baseline](06-TESTING-AND-BENCHMARKS.md#phase-00-environment-and-exact-commands) |
| **01** | Pinned upstream SoundCraft `bebeea7bf9a167f884734209b27eb93403320be3` and Craft libraries `8fa4db64a9bb943520259ea95331a303ba788f21`, traced source/tests and selected quantize and viewport ideas. | Upstream test discovery reached installed vendor code and aborted. Research and provenance review confer no approval to copy source. [Research](research/soundcraft-phase-01.md) |
| **02** | Synthesised module ownership, preservation ADR, command/invalidation/realtime, React rollback and viewport POC contracts. Checked documentation and a temporary quantize oracle. | Proposal specifications at this phase. Runtime still Phase 00. [Target map](architecture/target.md) |
| **03A** | Typed `QuantizeSelectedMidiNotes` and `Composition::execute` with unchanged v1 straight path and one revision/history step. Release and ASan/UBSan each 8/8, frontend 4/4, both production build flavours. | The pilot does not generalise to a generic command bus or a new preview owner. [Command](architecture/application-core.md#implemented-quantize-command) |
| **03B** | Selected starts support opt-in 0–100% strength/swing, default straight Q/button retained. Clip-local tick math uses later tie, signed half-away strength displacement and duration-preserving start clamp. Release and ASan/UBSan each 8/8, frontend 4/4, approved timing budgets met. Desktop checked disposable selection, quantize, options, history, preview, save/reopen and Arranger. | Acoustic/physical hardware and vendor scope separate. [Verification](06-TESTING-AND-BENCHMARKS.md#phase-03a-and-03b-verification) · [Desktop](06-TESTING-AND-BENCHMARKS.md#desktop-acceptance) |
| **04A** | `KeysUIViewportBaseline` isolated JUCE CoreGraphics and framework-independent model/oracles. Release, sanitizer, four-fixture replay and production regressions. | Synthetic notes and transport. Hands-on coverage retained within its own record. [JUCE baseline](architecture/viewport-baseline.md) |
| **04B** | `KeysUIViewportSDL` matched audio-free SDL GPU/Metal and JUCE. Owner's fresh Release launched on M5; scroll, zoom, dense selection and visual tempo changes 200 then 50 BPM felt responsive. | Bar 5 returned to bar 1 intentionally in this four-bar synthetic clock. Subjective responsiveness and software clocks have distinct scope. Original sanitizer crash undiagnosed. [SDL profile](architecture/sdl-gpu-viewport.md) |
| **04C** | `KeysUIViewportMetal` AppKit/direct Metal reference. 7,200 matched replay frames and 2,400 Metal drawable presentations. Desktop selection, marquee, visual transport and tempo plus local semantics/marked-text/child-view probes. | Native timestamps apply to this reference. Cross-display, VoiceOver, actual IME and physical latency remain separate. [AppKit reference](architecture/appkit-metal-viewport.md) |
| **04D/04E** | Consolidated trade-offs, SDL platform/editor probe, local VST3 and Apple DLS host trials in Release and ASan/UBSan. Recommended opt-in SDL with floating editors. | Experiment outside-pointer, clipboard, device and vendor gaps classified. Historical recommendation was subsequently approved via ADR 0003. [Qualification](architecture/keysui-backend-qualification.md) |
| **04F** | Real MIDI Project native workspace in the production app, SDL/Metal with native controls, typed quantize, stable selection, marquee, pan/zoom, undo/redo, clipboard, actual preview/playhead, open/save and React handoff. Shared project, audio and editor owners. | Native vendor-button/focus, acoustic, VoiceOver, live IME, scale and presentation need additional coverage. [Implementation and verification](architecture/keysui-phase-04f-implementation.md) |
| **05A** | Rechecked baseline Release preview and desktop workflow. Exercised real Apple DLS and installed MT-PowerDrumKit floating editor entry, focus recovery and shutdown from the existing native Instrument control. | The VST3 reported write access missing in the disposable home. Vendor-internal focus and settings, physical/acoustic, VoiceOver/IME, display scale, callback tail and presentation remain open. [Qualification](architecture/keysui-phase-05.md#phase-05a-baseline) |
| **05B.1** | Native note move and both resize edges use the same typed `AdjustSelectedMidiNotes` operation as React v1. Desktop, Release, sanitizer and state/history fixtures passed. | Keep opt-in. Draft work passed its frame gate. Large-clip release took 32.09–64.52 ms through the shared control path. [Evidence](architecture/keysui-phase-05.md) |

## Working tree and handoff

Branch `handoff/keys-stage5-complete`, HEAD `1503e47062eac429e1483455b34fbda3239378d8`, empty index. The Stage 1–5 preservation commit is `34016048312eb2b877e3fcba66ce852ff1d1f4ec`. The approved local checkpoints are `checkpoint/keys-05b4` at `ba4dbd30f479d151517fa7ca2fa4ddd72fcbf2d7` and its child `checkpoint/keys-05c1` at `e747a4addc13cce116916c2be709db610ff8d1ca`. The isolated 05C.1 checkpoint preserved exactly 12 changed paths. The private project and ignored/generated data remain outside both checkpoints. The approved 05C.3 checkpoint (`6e1b843fbf5bc0d0cadfbf6ac24d81896ffd96f9`) adds 13 paths to `checkpoint/keys-05c2` (`22c8fc7`) using an isolated index. The active tree has **47 modified tracked and 121 untracked paths**, including preserved 05C and uncommitted 05D.1 source, tests and handoff artifacts.

The earlier dirty set contains user instrument picker/assignment, AU MIDI and multibus compatibility, Arranger selection/Restore/Remove fixes and their untracked frontend helper/test. Preserve local skills, Spec Kit assets, drafts, audits, project files and every uncommitted phase. Overlapping files include `src/Main.cpp`, `src/Composition*`, `tests/HostedProjectTests.cpp`, `frontend/src/CompositionView.tsx` and current handoff docs. The untracked `keys-6b-au-final.keysproject` is user data. Verify edits against the working files and use only disposable copies. The phase 03A/03B stage-specific review patches are named `keys-phase-03a.patch` and `keys-phase-03b.patch` in the historical scratch directory `/private/tmp/keys-phase03.8ihwxcnp`, already reflected in this source. Review them against the original dirty baseline only. An authorised worktree transfer must include tracked modifications **and** non-ignored untracked files. Never reset, stash, clean, commit, push or reapply patches as a transfer shortcut.

```sh
git branch --show-current
git rev-parse --verify HEAD
git diff --cached --name-status
git status --porcelain=v1 --untracked-files=all
git diff --check
```

## Build, launch and measure

Use macOS command-line tools, C++20/Objective-C++, CMake at least 3.22, Node/npm and network access for a fresh dependency fetch. The observed matrix used macOS 26.6 (25G72) arm64, Apple Clang 21/macOS 27.0 SDK, CMake/CTest 3.31.10 and Node v24.22.0/npm 11.19.1. JUCE **8.0.12** hash `dec1a8baee5aaec4502b717a421b850e257ab7e9c2efd03766185ec1957cf102`; SDL **3.4.22** hash `60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427`. The CMake declarations fetch and hash-check the archives. Local cache overrides, when still available, are `/private/tmp/keys-phase00.9OPVB8/JUCE-8.0.12`, `/private/tmp/keys-phase04b.95js8w8n/SDL3-3.4.22` and `/private/tmp/keys-phase00.9OPVB8/npm-cache` using `FETCHCONTENT_SOURCE_DIR_JUCE`, `FETCHCONTENT_SOURCE_DIR_KEYS_SDL3` and `KEYS_NPM_CACHE`. The prior CMake tooling was under the Phase 00 `tooling/cmake/data/bin` and Node under `~/.nvm/versions/node/v24.22.0/bin`. Fresh tools and builds can use any authorised local location. SDL is static, video/GPU only for production, with the unmodified zlib notice bundled. [Build details](architecture/keysui-phase-04f-implementation.md#build-and-launch)

From the repository root in Bash or zsh, using a fresh out-of-tree build root:

```sh
b="${KEYS_BUILD_ROOT:-$PWD/../keys-build-continuation}"
tests=(-DKEYS_BUILD_SCHEDULER_TESTS=ON -DKEYS_BUILD_PROJECT_TESTS=ON
       -DKEYS_BUILD_ENGINE_TESTS=ON -DKEYS_BUILD_MIDI_EDIT_TESTS=ON
       -DKEYS_BUILD_PLUGIN_TESTS=ON)
experiments=(-DKEYS_BUILD_UI_VIEWPORT_BASELINE=OFF -DKEYS_BUILD_UI_VIEWPORT_SDL=OFF
             -DKEYS_BUILD_UI_VIEWPORT_METAL=OFF -DKEYS_BUILD_UI_SDL_QUALIFICATION=OFF)
for enabled in ON OFF; do
  cmake -S . -B "$b/release-$enabled" -DCMAKE_BUILD_TYPE=Release \
    -DKEYS_BUILD_APP=ON -DKEYS_WEB_UI=ON -DKEYS_PLUGIN_HOSTING=ON \
    -DKEYS_BUILD_KEYSUI="$enabled" "${tests[@]}" "${experiments[@]}"
  cmake --build "$b/release-$enabled" --parallel 6
  ctest --test-dir "$b/release-$enabled" --output-on-failure
done
cmake -S . -B "$b/native" -DCMAKE_BUILD_TYPE=Release -DKEYS_BUILD_APP=ON \
  -DKEYS_WEB_UI=OFF -DKEYS_PLUGIN_HOSTING=OFF -DKEYS_BUILD_KEYSUI=OFF "${experiments[@]}"
cmake --build "$b/native" --target MidiArranger --parallel 4
npm --prefix frontend test

san='-fsanitize=address,undefined -fno-omit-frame-pointer'
cmake -S . -B "$b/asan" -DCMAKE_BUILD_TYPE=Debug -DKEYS_BUILD_APP=ON \
  -DKEYS_WEB_UI=ON -DKEYS_PLUGIN_HOSTING=ON -DKEYS_BUILD_KEYSUI=ON \
  "-DCMAKE_CXX_FLAGS=$san" "-DCMAKE_OBJCXX_FLAGS=$san" "${tests[@]}" "${experiments[@]}"
cmake --build "$b/asan" --parallel 6 --target MidiArranger KeysHostedProjectTests KeysUIViewportTests
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir "$b/asan" --output-on-failure -R 'KeysHostedProjectTests|KeysUIViewportTests'

app="$b/release-ON/MidiArranger_artefacts/Release/MIDI Arranger.app/Contents/MacOS/MIDI Arranger"
"$app"  # Default React. Quit before launching a different variant.
# In React MIDI Project, create a built-in Bass track and clip, add notes and Save As
# in a disposable directory, or copy a designated fixture there first.
disposable="/absolute/path/to/Disposable Project.keysproject"
"$app" --keysui "--keys-project=$disposable"  # Omit --keys-project for native Open.
# "$app" --native-ui also selects the legacy JUCE UI.
"$app" --keysui --keysui-replay "--keys-project=$disposable" > keysui-replay.log 2>&1
"$b/release-ON/KeysMidiEditTests" --bench-quantize
"$b/release-ON/KeysEngineTests" --bench legacy-routed active
"$b/release-ON/KeysProjectPlaybackTests" --arranger-bench
```

Each launch is a separate invocation after quit. Sign a **disposable** bundle copy if strict local verification is needed. Use `codesign --force --deep --sign - "$copied_bundle"` followed by `codesign --verify --deep --strict "$copied_bundle"`. For instrument checks, build `KeysUIEditorFixture_VST3` in a separate configuration with `KEYS_BUILD_UI_VIEWPORT_SDL=ON` and `KEYS_BUILD_UI_SDL_QUALIFICATION=ON`; run `KeysHostedProjectTests --keysui-vst3 "/absolute/path/KeysUI Editor Fixture.vst3"` and `KeysHostedProjectTests --keysui-apple-au`. AppKit/Metal and isolated SDL builds use their own flags and are reference cases only. For sanitized desktop replay use the Debug bundle and the same ASan/UBSan environment. [Experiment and fixture commands](architecture/keysui-backend-qualification.md)

Matched viewport measurements use 4,096, 65,536 and 262,144 staggered notes and 8,192 dense notes in 15,360 ticks. Seed from a genuine disposable schema-1 built-in Bass project. In its first MIDI content revision, for IDs `i=1…N`, use pitch `36 + (37*i)%60`, channel 1, velocity 68 and duration `60+30*(i%16)`. Standard starts are `(i//8)*120`, with extent the greater of 15,360 and final start plus 7,680. Dense starts are `(i-1)*15360//8192`; shorten any duration crossing the extent. Set the content's note high-water mark and revision and instance lengths accordingly. Run two releases per fixture, 90 frames per action, with actual preview, comparable display/route and no concurrent build. `--keysui-metrics` enables interactive traces; optional `--keysui-capture=/path.bmp` adds a separate diagnostic readback and must be excluded from timings. The raw evidence ZIP, seed and scripts may still exist at `/private/tmp/keys-phase04f.EyVUIaLu/phase-04f-evidence.zip`. The commands and results here stand alone. To generate and replay all four workloads, set `disposable` above to a one-track, one-clip built-in fixture and run:

```sh
mkdir -p "$b/viewport"
python3 - "$disposable" "$b/viewport" <<'PYTHON'
import json, sys
from pathlib import Path

seed = Path(sys.argv[1]).read_text()
out = Path(sys.argv[2])
for tag, count in (("4096", 4096), ("dense", 8192), ("65536", 65536), ("262144", 262144)):
    project = json.loads(seed)
    dense = tag == "dense"
    starts = [(i - 1) * 15360 // count if dense else i // 8 * 120 for i in range(1, count + 1)]
    extent = 15360 if dense else max(15360, starts[-1] + 7680)
    notes = [
        dict(id=i, tick=tick, length=min(60 + 30 * (i % 16), extent - tick),
             channel=1, pitch=36 + 37 * i % 60, velocity=68)
        for i, tick in enumerate(starts, 1)
    ]
    revision = dict(id=1, length=extent, source=dict(kind="midi", notes=notes, events=[]))
    project["contents"][0].update(current=1, midiIdHighWater=count, revisions=[revision])
    project["instances"][0].update(offset=0, length=extent)
    (out / f"{tag}.keysproject").write_text(json.dumps(project))
PYTHON
for fixture in 4096 dense 65536 262144; do
  for run in 1 2; do
    "$app" --keysui --keysui-replay "--keys-project=$b/viewport/$fixture.keysproject" \
      > "$b/viewport/$fixture-$run.log" 2>&1
  done
done
```

A valid completed trace contains `keysui_replay_complete=450 preview_stopped=1` and the final shutdown counters.

## Latest executed verification

**Phase 04F Release:** 9/9 CTest with KeysUI, 8/8 with the embedded fallback configuration and KeysUI disabled, and four Node tests passed. The native-only Release app built with no tests configured for that variant. **ASan/UBSan:** 2/2 focused CTest suites, a 450-step dense preview replay and both real format editor host checks passed. The instrument modules, SDL C/ObjC and system AU were outside host instrumentation. Leak detection was disabled. Separate Release and sanitizer fixtures opened, hid, reopened and retired floating JUCE editors for the local VST3 fixture and Apple DLS AU under production Composition ownership. The AU emitted Apple framework duplicate-class warnings. No installed-vendor scan or user catalogue edit was required.

**Desktop:** Signed local Release on MacBook Air M5 opened a disposable real-format project by chooser and by exact command-line path with spaces. Observed actual notes, single/multiple selection and marquee, a resized-window drag past its left edge, scroll/zoom, Q and editable Grid entry, MIDI copy/paste, undo/redo, saved path reuse and the dirty quit prompt with Cancel/Discard. Preview position advanced and looped on the actual clip clock, and Stop cleared activity. React opened the same Composition via handoff and the disabled build relaunched the default React Arranger and MIDI Project. The instrument button itself was not exercised on this desktop project because it lacked a catalogued instrument. Acoustic playback, raw per-callback timing, underruns, hardware latency, representative vendor focus, VoiceOver, live IME, display transfer and direct editor embedding remain open.

**Production timings on the M5:** eight Release runs completed, each with 450 replay steps and orderly Stop and shutdown, zero deferred submissions. A separate idle trial produced one startup frame through shutdown. Dense app initialization was 93–94 ms and workspace construction to first CPU submit was ~144 ms. These intervals overlap. Stopped dense CPU was 1.16–1.33% of one core and RSS 101.52–101.55 MiB across two six-second windows. Dense scroll/zoom/selection/marquee/playhead CPU-submit p95 were 0.789/0.742/0.477/0.599/0.338 ms. The 262,144-note scroll p95 was 0.541 ms. Dense acquire p95 was 0.118 ms. Dense submit-to-observed-GPU-fence p95 was 20.11 ms with timer polling. The built-in route reported 48 kHz/512 frames. The dense p95 was 0.072% of callback period across 60 readings of JUCE's smoothed load. No raw callback-tail or display-presentation endpoint was measured by that replay. See the [production tables](architecture/keysui-phase-04f-implementation.md#production-performance-screen) for precision, historical comparators and thresholds.

**Known gaps and failures:** The original Phase 04B sanitizer crash is undiagnosed. Later green sanitizer runs are independent. Historical `check-phase12` failed its count-in expectation on both the old and later retained binaries. Maintained CTest is green. JUCE callback lock/buffer behaviour, vendor AU MIDI growth, physical-device transitions and late arranger scheduling require their own qualification. Source and generation membership take priority when an older proposal or known-issues paragraph still lists the SDL decision as pending. [Known issues](07-KNOWN-ISSUES.md) · [Historical failing fixture](06-TESTING-AND-BENCHMARKS.md#known-failing-baseline-check-phase12)

## Phase 05 implementation and verification checkpoints

- **05A baseline and desktop.** The retained 04F Release bundle replayed two dense and two 262,144-note projects, 450 actions each. Preview stopped cleanly and no acquisitions were deferred. Scroll-to-submit p95 was 0.751 ms dense and 0.587 ms large. Desktop Control exercised roll shortcuts, playhead/Stop, minimize/restore and React handoff. Two existing catalogue descriptors were copied to a disposable Foundation-resolved home. Apple DLSMusicDevice AU 1.6.0 and MT-PowerDrumKit VST3 2.1.4.0 opened through Instrument. The original catalogue matched its entry hash. The full desktop and unexecuted evidence is recorded in the [Phase 05A baseline](architecture/keysui-phase-05.md#phase-05a-baseline).
- **05B.1 typed transaction.** `src/application/AdjustSelectedMidiNotes.h` carries the captured epoch/instance/content/revision/IDs and signed deltas. `Composition::execute` is shared by native and v1 `adjust`; it uses `requestError`, `selectedEditError`, one `MidiEditService::commit` and `publishEdit`. Model, format, preview callback and Arranger owners retain their earlier contracts.
- **05B.1 workspace.** In `PianoRollView`, inspect `pressNote/updateNoteDrag/draftNotes/finishNoteDrag/cancelNoteDrag`. `NativeRoll` routes AppKit capture and paints the draft overlay. The Snap checkbox and G default on at 240 ticks using the editable Grid; off means one tick. Body moves both edges plus pitch. Left or right handles move one edge and preserve pitch. Group clamp includes offscreen notes and uses full content bounds. Escape/focus/target/transform changes cancel. Commit occurs once on release. The viewport and owner tests are `noteDragGestures` and `workspaceAdjustContract` in `tests/HostedProjectTests.cpp`; the hosted fixture verified exact loop-adoption samples for the typed move. [Interaction and verification](architecture/keysui-phase-05.md#phase-05b1-interaction-and-transaction)
- **05B.1 measurement.** Build and run with the commands above. `--keysui-replay-edits` applies one move and one resize per 182-step replay, runs actual preview, discards changes and exits. Dense move/resize draft to CPU submit p95 was 0.496/0.520 ms and large was 0.367/0.373 ms. Dense release was 2.10–4.31 ms, large release 32.09–64.52 ms through the control owner. Release excludes the subsequent UI refresh. Frame timings reflect replay receipt through CPU submit. [Measurement details](architecture/keysui-phase-05.md#performance-and-open-gate)

### Phase 05B.2 implementation and verification

- **Diagnosed.** At 262,144 notes and full selection, median release was dominated by full revision validation (16.266 ms), membership/mutation (10.183 ms) and preparation (7.371 ms). File snapshots, React state and native indexing were measured independently. Device publication and history were negligible. The existing edit path does not rebuild the audio render plan.
- **Implemented.** `src/project/ProjectDocument.cpp::validatedMidiWatermark` preserves exact value and ID validation and uses an allocation-free ID pass for ascending order, with contiguous duplicate detection for unordered input. `src/project/MidiEditService.cpp::adjustNotes` combines stable-ID lookup and mutation in the private candidate. `src/diagnostics/MidiEditTiming.h` and `NativeRoll::finishDraft` expose opt-in control-side traces. No audio callback, playback handoff, UI protocol or file format change.
- **Verified.** `KeysHostedProjectTests --bench-adjust 64` covers five sizes and five selection counts, with stopped service, running preview, native binding and React construction reported separately. At 262,144 notes, stopped service p95 improved 19.954 → 0.451 ms for one note and 27.146 → 1.144 ms full. Running owner p95 improved 28.023 → 7.782 ms and 34.763 → 8.555 ms respectively. In the real desktop replay, large remaining work was ~18.2 ms median preview preparation and ~10.0 ms refresh. Release, ASan/UBSan, frontend and disposable replays met their automated acceptance. [Measurements, commands, artifacts](architecture/midi-edit-performance-05b2.md)

### Phase 05B.3 implementation and verification

- **Contracts.** Pointer remains default, V returns to Pointer and P enables Pencil. Click uses the configured grid duration and default velocity 100 on channel 1, including when Snap is off. Drag stays at the original pitch and advances the end using existing snap and bounds. Delete/Backspace and Command+D operate on all stable selected IDs. Native creation/duplicate select their new IDs and React retains its established behavior.
- **Source.** `src/application/EditMidiNotes.h` and `Composition::execute(EditMidiNotes)` dispatch native and React v1 into `InsertNote`, `DeleteNotes` and `MidiEditService::duplicate`. The latter combines selection capture and source end once before the original relative paste transaction. `MidiEditResult::allocatedNotes` carries new IDs transiently. `PianoRollView` handles draft begin, update, cancel and finish. `NativeRoll` wires controls and release/refresh timers. [Current implementation](architecture/midi-note-lifecycle-05b3.md)
- **Verified.** `workspaceNoteLifecycle`, `pencilGesturesAndSelection` and `deletionReleasesLoopNote` add parity, offscreen, project/history and exact release-sample coverage. `KeysHostedProjectTests --bench-note-lifecycle "$disposable"` measures private transaction, running owner, audition preparation, publication and native bind. At 4,096 and 8,192 dense notes, maximum combined p95 across workloads was 0.519 and 0.860 ms respectively. The largest fixture remains dominated by preview sort and index rebuild. [Evidence and rerun](architecture/midi-note-lifecycle-05b3.md)
- **Continuation verification (2026-12-07).** Verified Git baseline (`handoff/keys-stage5-complete`, `1503e47062eac429e1483455b34fbda3239378d8`, empty index, 47 modified tracked, 106 untracked). Reproduced Release KeysUI build in `/tmp/keys-build-continuation/release-ON` with local dependency caches; CTest passed 9/9 (18.21 s) and `npm --prefix frontend test` passed 4/4. Launched native KeysUI against disposable `/tmp/keys-build-continuation/disposable-05b3.keysproject`: `--keysui --keysui-replay` completed (`keysui_replay_complete=450 preview_stopped=1`, `submitted=452 deferred=0`, `rate=48000 frames=512`) and `--keysui --keysui-replay-edits` completed (`keysui_edit_replay_complete=182 preview_stopped=1 discarded=1`, `submitted=184 deferred=0`). Signed disposable bundle `/tmp/keys-build-continuation/desktop/MIDI Arranger.app` passed `codesign --verify --deep --strict`. This takeover run supplied the automated baseline.

- **Interactive acceptance (2026-12-07).** Used the signed Release bundle and disposable project under `/private/tmp/keys-phase05b3.J1mIyu9D`. Verified Pointer/Pencil, snapped click and unsnapped drag, single and Shift-group selection, refusal of an out-of-range duplicate, successful grouped duplication and selection, Backspace during running preview, Stop, undo/redo, save, relaunch, and React handoff. The reopened snapshot contained seven notes, including IDs 4–7. Playback evidence is the advancing playhead and Stop state. Acoustic listening and the separate physical, accessibility and device gates remain open.

### Phase 05B.4 implementation and verification

- **Interaction and authority.** `src/keysui/PianoRollView.{h,cpp}` and `src/keysui/Workspace.mm` implement the shared-time velocity lane, stable-ID selection, absolute 1–127 group drag and snapped paste cursor. Release commits one existing adjustment. `src/application/EditMidiNotes.h` and `src/Composition.cpp` route typed native and v1 clipboard intents through the existing Composition clipboard and edit service. Clipboard cut publishes only after successful delete. Native paste selects fresh IDs. Clip bounds, history, persistence, React response shape and realtime ownership follow the existing paths.
- **Verification.** `tests/HostedProjectTests.cpp` covers stale and invalid targets, cancellation, snap, atomic boundary rejection, ID/selection behavior, running preview, v1 parity, history and persistence. The Release matrix, frontend, focused ASan/UBSan and signed Release replays passed. On the desktop, a disposable project supported single/group velocity, native clipboard shortcuts, undo/redo of cut, visual playback while editing and a paste in React using the native copy. The saved revision reopened in KeysUI with nine notes and the verified values. [Commands, desktop evidence and limitations](architecture/midi-velocity-clipboard-05b4.md)
- **Performance.** `--bench-note-lifecycle` adds velocity, cut and paste at four clip sizes and three affected-note counts. The joint owner-plus-bind p95 was below 4.6 ms through 65,536 notes and peaked at 17.0 ms for a 2,048-note cut at 262,144. Native model bind and preview preparation remain the large-clip tail. Dense Release move/resize draft p95 was 0.734/0.676 ms to CPU submission. The isolated velocity model update was at or below 0.32 µs p95 after pointer-down. [Benchmarks and separate endpoints](architecture/midi-velocity-clipboard-05b4.md#performance)

### Phase 05C.1 implementation and qualification

- **Source.** `src/application/MidiWorkspace.h` exposes track summaries and typed create/select commands. `src/Composition.{h,cpp}` routes native and v1 clients through existing edits and preview stop. `src/keysui/Workspace.mm` adds the collapsible AppKit track list, built-in creation and clip length controls. Track/clip binding stays independent of list changes. `tests/HostedProjectTests.cpp` adds the track contract fixture and switch benchmark.
- **Evidence.** Release 9/9 enabled and 8/8 embedded fallback, native-only Release, frontend 4/4, focused ASan/UBSan 2/2 and signed/sanitized replays passed. Signed desktop input exercised creation, preview stop on track change, 32-track scroll, persistence and both frontend directions. Dense scroll/move/resize candidate p95 was 0.948/0.510/0.515 ms from replay receipt to CPU submission. The original missing-first-frame cause remains unconfirmed. Qualified replay launches used isolated Foundation homes and visible windows. [Measurements, investigation and commands](architecture/native-track-management-05c.md#05c1-qualification)

### Phase 05C.2 implementation and qualification

- `EditMidiTrack` uses stable IDs and a captured workspace version. `Composition.cpp` and `CompositionHosted.cpp` resolve metadata operations, refuse active playback for deletion/history and preserve associations and opaque state. Shared `MidiEditService` history orders structural and note edits. Undo schedules a new hosted instance and leaves the retired editor closed. `Workspace.mm` owns the AppKit rename and confirmation sheets.
- Release 9/9 enabled and 8/8 embedded fallback, native-only Release, frontend 4/4, focused ASan/UBSan 2/2 and all recorded completed replays passed. Signed desktop verified the destructive workflow, React history and reopen. An instrumented startup stall showed AppKit occlusion and zero acquisition deferrals. Replay-only floating windows completed qualification. Candidate scroll/move/resize p95 was 0.897/0.459/0.463 ms to CPU submission. [Exact evidence, commands and limitations](architecture/native-track-management-05c.md#05c2-qualification)

### Phase 05C.3 implementation and qualification

- The accepted 05C.2 baseline is preserved at the owner-approved local `checkpoint/keys-05c2` (`22c8fc734f0867e97666ae62bc7f7828f398ec54`). Fifteen paths were preserved with an isolated index and `checkpoint/keys-05c1` as parent. The active branch and real index stayed in place.
- `Workspace.mm` implements the shared instrument chooser and track status controls. `Main.cpp` supplies the existing registry, and `Composition.cpp` and `CompositionHosted.cpp` implement typed assignment, durable state history and loader generation checks. `HostedProjectTests.cpp` covers independent instances, state and failure recovery. Live MIDI and callback ownership are unchanged. [Technical record](architecture/software-instrument-tracks-05c3.md#implementation-and-qualification)
- Release passed 9/9 KeysUI and 8/8 fallback, legacy native-only built, frontend passed 4/4 and focused ASan/UBSan passed 2/2. Signed desktop tested Apple DLS AU and the local VST3 fixture, React undo/redo and native reopen. Matched 44.1 kHz / 512-frame CPU submission p95 for scroll/move/resize was 0.991/0.526/0.494 ms. [Evidence and persistent build](architecture/software-instrument-tracks-05c3.md#human-acceptance-build)

### Phase 05C.3 reopen correction

- Preserved the reported disposable save byte-for-byte. It held 11, 48 and 8 notes in Clips 5, 6 and 8. Both prior releases opened empty Clip 4. The original fixture masked this by starting with notes already in the default clip.
- `src/Composition.cpp` now derives a populated default on open. `tests/HostedProjectTests.cpp` compares native and React v1 state and checks byte-stable saves across three separate reopen processes, including failed AU and missing VST3 restore.
- KeysUI/fallback Release passed 9/9 and 8/8, the native-only build succeeded, frontend passed 4/4 and focused ASan/UBSan passed 2/2. The corrected signed desktop opened the reported copy at Clip 5 and displayed all three populated clips by track. It also saved four new notes in a separate project across built-in, AU and VST3 tracks, fully quit and reopened the same path. The signed viewport/edit and sanitized edit replays completed. Matched Release CPU submission p95 was 0.923/0.493/0.382 ms for scroll/move/resize. [Details and evidence](architecture/software-instrument-tracks-05c3.md#reopen-selection-correction)

### Phase 05D planning

- [Specification](../../specs/002-native-arrangement-workspace/spec.md) and [technical plan](../../specs/002-native-arrangement-workspace/plan.md) separate read-only timeline, transactional placement edits, roll binding, fixed-tempo Arrangement playback and full qualification. [Proposed ADR 0004](adr/0004-desktop-arrangement-playback.md) records the control and device boundary.
- Composition remains authoritative. ProjectTimeline and ProjectPlayback are already tested, with the latter built in the detached fixture only. Current React clip controls use instance identity; the Arrangement proposal adds exact placement identity and retains compatible React v1 selection.
- Reused the accepted KeysUI Release build to rerun KeysEngineTests, KeysProjectPlaybackTests and KeysHostedProjectTests. All three passed. The standalone Release KeysSchedulerTests build passed 1/1 using `-DKEYS_BUILD_APP=OFF -DKEYS_BUILD_SCHEDULER_TESTS=ON`. This planning pass made no production changes.

### Phase 05D.1 implementation

- Owner approved the Phase 05D specification, plan and playback direction. `Composition::arrangementSnapshot` and `ArrangementView` implement 05D.1-only readback, lane ordering, interval culling, overlap strips, and window-local cursor and selection.
- The SDL GPU workspace adds the **Arrangement** / **Piano Roll** switch. It reuses the shader, atlas and persistent geometry buffers. Timeline navigation has no transaction, roll binding, scheduling or callback side effects. The signed mixed-instrument desktop exercise preserved the file hash, tested focus and selection, and kept the original piano-roll target and preview.
- Release 9/9, embedded fallback 8/8, native-only build, frontend 4/4 and focused ASan/UBSan 2/2 passed. Timeline replays at 512, 4,096 and 65,536 placements, the sanitized timeline replay and matched piano-roll replays completed. Maximum per-action timeline p95 at 65,536 placements was 0.612 ms to CPU submission. Piano-roll edit drafts remained below the 1 ms p95 budget with a reproduced 0.06–0.08 ms increase. [Evidence, limitations and signed build](architecture/arrangement-viewport-05d1.md)

### Phase 05D.2 placement editing

- Composition now admits typed placement mutations, retains stable identities and uses the shared ordered history. Timeline gestures are transient until release. Saved overlaps, clip and plugin data remain compatible. [Contract and evidence](architecture/arrangement-placements-05d2.md)
- Release, fallback, native-only, frontend, focused sanitizers and signed replays passed. Signed desktop saved, quit and reopened moved, trimmed and duplicated clips in native and React. Ordinary owner plus refresh p95 was 0.838 ms. Status is AUTOMATED-QUALIFIED / The owner later accepted the integrated workflow for this milestone.

### Phase 05D.3 Arrangement and piano roll

- Composition owns the exact selected placement. Native and React use the same source binding and history. Same-track time-only movement preserves the note index and preview. [Behavior and signed build](architecture/arrangement-roll-05d3.md)
- Release, fallback, native-only, frontend and focused sanitizer suites passed. Real desktop edits affected linked content only, and process reopen and React verified both linked placements plus the independent copy. The owner later accepted the integrated workflow for this milestone.

### Phase 05D.4 exclusive Arrangement playback

- Opt-in KeysUI attaches the existing ProjectPlayback delegate through DeviceRender's exclusive project slot. Composition validates device generation and bindings, polls atomic readback and detaches before flushing or retiring a processor. Live Arranger retains priority. [Implementation and evidence](architecture/arrangement-playback-05d4.md)
- Release 9/9, fallback 8/8, native-only build, frontend 4/4, ASan/UBSan 3/3 and matched replays passed. Signed desktop verified loop, seek and both preview transitions at 44.1 kHz/512 frames. The owner later accepted the integrated workflow for this milestone.

### Phase 05D.5 integrated Arrangement qualification

- Added optional control-only playback start timings and strengthened separate-process persistence with linked/independent copies, failed/missing hosted restoration and callback readback. Release 9/9, fallback 8/8, native-only, frontend 4/4, ASan/UBSan 3/3, matched replays and signed native/React save–quit–reopen passed. Warm preparation p95 was 0.115 ms. The owner later accepted the integrated workflow for this milestone. [Persistent build and evidence](architecture/arrangement-qualification-05d5.md)

### Phase 05E shared native transport and project files

- Both native views expose Arrangement transport and the Composition project workflow. Release 9/9, fallback 8/8, native-only, frontend 4/4, focused sanitizer 3/3 and matched replays passed. Signed desktop verified Save As, dirty decisions, reopen and cross-view looped playback and seek. The owner later accepted the integrated workflow for this milestone. [Persistent build and evidence](architecture/global-transport-project-05e.md)

### Phase 05F.1 native plugin catalogue

- Existing Add Track and Change Instrument chooser now offers name/vendor/format search, explicit no matches and scanner failure detail. Release 9/9, fallback 8/8, native-only, frontend 4/4, focused sanitizer 3/3 and signed Apple AU/VST3 desktop workflows passed. The owner later accepted the integrated workflow for this milestone. [Persistent build, evidence and effect-chain decision](architecture/native-plugin-catalogue-05f.md)

## Exact next action

1. Stop at the disconnected worker review gate. Review the [scheduling evidence and decision paths](architecture/insert-worker-scheduling-05f2.md) and [conditional attachment plan](architecture/track-insert-worker-attachment-05f2.md). Wire v2 recovered from deterministic single and burst losses, but the unchanged 16-track/64-frame nominal gate still failed. A four-track active-editor mixed AU/VST3 run passed 60 seconds and failed the 120-second repeat with four watchdog failures. Preserve the approved per-track/one-quantum architecture. A different support envelope, latency budget or worker allocation requires separate owner approval. Preserve the working-tree candidate, signed evidence and qualified checkpoint `8221961`. No worker attachment is eligible. The independently approved Track B sequence is governed by its separate worktree ledger.
2. Supplemental owner checks are mapped in the [acceptance reconciliation](06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1). Individual builds remain available in [05D.1](architecture/arrangement-viewport-05d1.md#human-acceptance-build), [05D.2](architecture/arrangement-placements-05d2.md#human-acceptance-build), [05D.3](architecture/arrangement-roll-05d3.md#human-acceptance-build), [05D.4](architecture/arrangement-playback-05d4.md#human-acceptance-build), [05D.5](architecture/arrangement-qualification-05d5.md#human-acceptance-build), [05E](architecture/global-transport-project-05e.md#human-acceptance-build) and [05F.1](architecture/native-plugin-catalogue-05f.md#human-acceptance-build). Human acceptance remains distinct from automated results.
3. Continue marking acoustic, physical input and display latency, accessibility, callback and cross-platform evidence independently. [Execution ledger](OVERNIGHT-EXECUTION-LOG.md)

### Parallel design planning decision

The isolated UI-08 checkpoint `611f4c1` is owner-accepted. WIN-01 is **CROSS-BUILD-PASSED / RUNTIME-DEFERRED**. macOS is first for production development and runtime qualification. Preserve the Windows cross build and qualification package. Keep applicable Windows compile regressions in the test matrix. The owner approved the [production integration direction](architecture/keysui-production-integration.md). ADR 0006 is approved for disconnected implementation. Once 05F.2 qualifies, follow 05G authoritative mixer and real metering, 05H native Live, 05I accepted Studio/Mix/Live integration, integrated production qualification, then 05J readiness. Independent preparatory work must preserve those gates. Resume physical WIN-01 and WIN-02 only when hardware is available.

### Parallel roadmap approved

The owner acknowledged the failed 05F.2 qualification and withheld production attachment. Completed a bounded investigation of workgroup access, watchdog progress and recovery discontinuities. The dry Project mixer, authoritative history and core Live/KeysUI slices have separable dependencies. Review the [proposed parallel roadmap and unavailable-insert policy](architecture/parallel-daw-dependency-review.md). The owner approved the parallel roadmap on 2026-12-11 and directed 05G to begin from 8221961. Track B runs in the separate Keys-Core-DAW worktree. Read its TRACK-B-EXECUTION ledger. The 05G.1 candidate has passed Release, fallback, frontend and focused sanitizer checks. It remains HUMAN-PENDING. The 2026-12-12 signed repeat matrix passed 24/24. A separate hide/restore control paused and resumed both builds. The historical frame-216 timeout remains unclassified. The owner explicitly deferred Windows production MSVC compilation and runtime on 2026-12-12. The owner build and isolated tree `e4ba5f8` are preserved. The next Track B gate is owner acceptance of the separate signed 05G.1 Meter Correction candidate. Following the owner’s 16 passed, one failed and nine pending report, tests confirmed correct deterministic gain scaling and a stale peak reset defect. Use the corrected manual checklist and preserve the original signed build. Preserve the full replay matrix and past failures. Do not begin 05G.2 or 05H before the authorized gate. Use the Track B ledger and separate Qualification directory for the runner, diagnostic builds and raw evidence. Keep the approved Windows deferral, future MSVC procedure and applicable WIN-01 gates. The 05G.2 plan remains gated on 05G.1 acceptance. Resume from those artifacts before starting another increment. This checkout retains Track A research. Keep ADR 0006 and the existing nominal gate for worker attachment. Preserve qualified checkpoint `8221961`, design checkpoint `611f4c1`, and the prior failed runs.

## Engineering rules and future handoffs

Preserve one project and preview owner, separate style/Arranger ownership, project epoch and stable identities, atomic and validated edits, existing history and both older-file read and safe-write behaviour. Keep original Arranger workflows and all user changes. Keep JUCE audio, scanner, hosting and editors until a separately qualified replacement is approved. Keep React until parity, fallback and retirement approval. Move control work off the real-time callback, prove capacity/overflow and shutdown where relevant, keep device epochs scoped and all plugin lifetimes explicit. Record provenance, revision, source/symbol lineage, attribution and licenses before proposing a port. Review significant UI in the desktop application, use the maintained tests, state exact evidence scope and update canonical owner docs.

At task completion or before account transition, update this file in place. Replace stale current-state entries with what shipped, changed files/symbols, decisions, commands, measured results, unanswered checks, blockers and the **exact next action**. Refresh the Git manifest and note whether the next scope is approved. Put detailed runs and historical records in the applicable canonical handoff page. Follow the [handoff checklist](11-HANDOFF-CHECKLIST.md), verify documentation links, branch, HEAD, index and user work, then report concise completion and known gaps.

## Exact Git path manifest

The active index is empty. The manifest includes accepted Phase 05C work and the 05D.1–05F.1 implementation preserved on the provisional checkpoint chain and uncommitted 05F.2 candidate work.

<details>
<summary>Modified tracked files (60)</summary>

```text
AGENTS.md
CMakeLists.txt
README.md
docs/designs/piano-roll-live-arranger-integration.md
docs/designs/stage06c-multitrack-instrument-engine.md
docs/engineering-handoff/00-START-HERE.md
docs/engineering-handoff/01-ARCHITECTURE.md
docs/engineering-handoff/02-STAGE-HISTORY.md
docs/engineering-handoff/03-AUDIO-ENGINE.md
docs/engineering-handoff/04-PROJECT-AND-MIDI.md
docs/engineering-handoff/05-FRONTEND-AND-BRIDGE.md
docs/engineering-handoff/06-TESTING-AND-BENCHMARKS.md
docs/engineering-handoff/07-KNOWN-ISSUES.md
docs/engineering-handoff/08-ROADMAP.md
docs/engineering-handoff/09-FILE-INVENTORY.md
docs/engineering-handoff/10-DECISIONS.md
docs/engineering-handoff/11-HANDOFF-CHECKLIST.md
done.md
frontend/package.json
frontend/src/Arrange.tsx
frontend/src/ArrangerPartInspector.tsx
frontend/src/CompositionView.tsx
frontend/src/PluginBrowser.tsx
frontend/src/bridge.ts
frontend/src/composition.css
frontend/src/compositionBridge.ts
frontend/src/transport.css
src/Composition.cpp
src/Composition.h
src/CompositionHosted.cpp
src/CompositionPreview.h
src/DeviceRender.h
src/Main.cpp
src/ProjectPlayback.cpp
src/ProjectPlayback.h
src/StyleInstrumentOwner.cpp
src/editing/MidiRevisionPlayer.cpp
src/editing/ProjectTimeline.cpp
src/editing/ProjectTimeline.h
src/engine/ArrangerPartRenderer.cpp
src/engine/AudioEngine.cpp
src/engine/AudioEngine.h
src/engine/RenderPlan.cpp
src/engine/RenderPlan.h
src/plugins/HostedInstrument.h
src/plugins/PluginLifecycle.cpp
src/plugins/PluginLifecycle.h
src/plugins/PluginRegistry.cpp
src/plugins/PluginRegistry.h
src/project/ArrangerPartEdits.h
src/project/MidiEditService.cpp
src/project/MidiEditService.h
src/project/ProjectDocument.cpp
src/project/ProjectDocument.h
tests/EngineTests.cpp
tests/HostedProjectTests.cpp
tests/MidiEditTests.cpp
tests/PluginScannerTests.cpp
tests/ProjectPlaybackTests.cpp
tests/ProjectTests.cpp
```

</details>

<details>
<summary>Untracked files (136)</summary>

```text
.agents/skills/keys-audio-engineering/SKILL.md
.agents/skills/keys-daw-ux/SKILL.md
.agents/skills/speckit-analyze/SKILL.md
.agents/skills/speckit-checklist/SKILL.md
.agents/skills/speckit-clarify/SKILL.md
.agents/skills/speckit-constitution/SKILL.md
.agents/skills/speckit-converge/SKILL.md
.agents/skills/speckit-implement/SKILL.md
.agents/skills/speckit-plan/SKILL.md
.agents/skills/speckit-specify/SKILL.md
.agents/skills/speckit-tasks/SKILL.md
.specify/.gitignore
.specify/init-options.json
.specify/integration.json
.specify/integrations/codex.manifest.json
.specify/integrations/speckit.manifest.json
.specify/memory/.constitution-template.json
.specify/memory/constitution.md
.specify/scripts/bash/check-prerequisites.sh
.specify/scripts/bash/common.sh
.specify/scripts/bash/create-new-feature.sh
.specify/scripts/bash/markdown_sections.py
.specify/scripts/bash/resolve-template.sh
.specify/scripts/bash/setup-plan.sh
.specify/scripts/bash/setup-tasks.sh
.specify/templates/checklist-template.md
.specify/templates/constitution-template.md
.specify/templates/plan-template.md
.specify/templates/spec-template.md
.specify/templates/tasks-template.md
.specify/workflows/speckit/workflow.yml
.specify/workflows/workflow-registry.json
KEYS-AUTONOMOUS-DEVELOPMENT.md
cmake/KeysSDL.cmake
docs/audits/arranger-part-selection-baseline.md
docs/audits/stage5-independent-audit.md
docs/designs/live-arranger-multitrack-parts.md
docs/designs/stage06-plugin-hosting-architecture.md
docs/engineering-handoff/12-PROJECT-STATE.md
docs/engineering-handoff/13-NEXT-STEPS.md
docs/engineering-handoff/AGENT-CONTINUATION.md
docs/engineering-handoff/OVERNIGHT-EXECUTION-LOG.md
docs/engineering-handoff/adr/0001-keys-next-direction.md
docs/engineering-handoff/adr/0002-keys-next-preservation-boundaries.md
docs/engineering-handoff/adr/0003-keysui-sdl-backend-proposed.md
docs/engineering-handoff/adr/0004-desktop-arrangement-playback.md
docs/engineering-handoff/adr/0005-prepared-track-inserts.md
docs/engineering-handoff/adr/0006-isolated-plugin-hosting.md
docs/engineering-handoff/architecture/appkit-metal-viewport.md
docs/engineering-handoff/architecture/application-core.md
docs/engineering-handoff/architecture/arrangement-placements-05d2.md
docs/engineering-handoff/architecture/arrangement-playback-05d4.md
docs/engineering-handoff/architecture/arrangement-qualification-05d5.md
docs/engineering-handoff/architecture/arrangement-roll-05d3.md
docs/engineering-handoff/architecture/arrangement-viewport-05d1.md
docs/engineering-handoff/architecture/global-transport-project-05e.md
docs/engineering-handoff/architecture/isolated-plugin-hosting-05f2.md
docs/engineering-handoff/architecture/keysui-backend-qualification.md
docs/engineering-handoff/architecture/keysui-phase-04f-implementation.md
docs/engineering-handoff/architecture/keysui-phase-04f.md
docs/engineering-handoff/architecture/keysui-phase-05.md
docs/engineering-handoff/architecture/keysui.md
docs/engineering-handoff/architecture/midi-edit-performance-05b2.md
docs/engineering-handoff/architecture/midi-note-lifecycle-05b3.md
docs/engineering-handoff/architecture/midi-quantize-pilot.md
docs/engineering-handoff/architecture/midi-velocity-clipboard-05b4.md
docs/engineering-handoff/architecture/migration.md
docs/engineering-handoff/architecture/native-plugin-catalogue-05f.md
docs/engineering-handoff/architecture/native-track-management-05c.md
docs/engineering-handoff/architecture/prepared-track-inserts-05f2.md
docs/engineering-handoff/architecture/realtime.md
docs/engineering-handoff/architecture/sdl-gpu-viewport.md
docs/engineering-handoff/architecture/software-instrument-tracks-05c3.md
docs/engineering-handoff/architecture/target.md
docs/engineering-handoff/architecture/ui-technology-and-poc.md
docs/engineering-handoff/architecture/viewport-baseline.md
docs/engineering-handoff/research/soundcraft-candidates.md
docs/engineering-handoff/research/soundcraft-phase-01.md
docs/engineering-handoff/research/soundcraft-qualification.md
docs/engineering-handoff/research/soundcraft-source.md
docs/handoffs/arranger-daw-experience-clarification.md
docs/sdd-adoption-report.md
docs/sdd-pilot-setup.md
experiments/keysui-viewport/Baseline.cpp
experiments/keysui-viewport/CMakeLists.txt
experiments/keysui-viewport/GpuScene.cpp
experiments/keysui-viewport/GpuScene.h
experiments/keysui-viewport/Replay.cpp
experiments/keysui-viewport/Replay.h
experiments/keysui-viewport/TextAtlas.cpp
experiments/keysui-viewport/ViewportModel.cpp
experiments/keysui-viewport/ViewportModel.h
experiments/keysui-viewport/ViewportTests.cpp
experiments/keysui-viewport/measure.py
experiments/keysui-viewport/metal/CMakeLists.txt
experiments/keysui-viewport/metal/MetalRenderer.h
experiments/keysui-viewport/metal/MetalRenderer.mm
experiments/keysui-viewport/metal/MetalViewport.mm
experiments/keysui-viewport/sdl/CMakeLists.txt
experiments/keysui-viewport/sdl/GpuRenderer.cpp
experiments/keysui-viewport/sdl/GpuRenderer.h
experiments/keysui-viewport/sdl/SdlViewport.cpp
experiments/keysui-viewport/sdl/qualification/CMakeLists.txt
experiments/keysui-viewport/sdl/qualification/EditorFixture.cpp
experiments/keysui-viewport/sdl/qualification/Qualification.mm
experiments/plugin-process/Probe.cpp
experiments/plugin-process/README.md
frontend/src/arrangerSelection.ts
frontend/tests/arranger-selection.test.mjs
keys-6b-au-final.keysproject
piano-roll-live-arranger-integration.md
specs/001-arranger-daw-experience/checklists/requirements.md
specs/001-arranger-daw-experience/spec.md
specs/002-native-arrangement-workspace/plan.md
specs/002-native-arrangement-workspace/spec.md
src/CompositionArrangement.cpp
src/CompositionTransport.cpp
src/application/AdjustSelectedMidiNotes.h
src/application/ArrangementWorkspace.h
src/application/EditMidiNotes.h
src/application/InstrumentCatalogue.h
src/application/MidiWorkspace.h
src/application/QuantizeSelectedMidiNotes.h
src/diagnostics/MidiEditTiming.h
src/keysui/ArrangementView.cpp
src/keysui/ArrangementView.h
src/keysui/CMakeLists.txt
src/keysui/PianoRollView.cpp
src/keysui/PianoRollView.h
src/keysui/Workspace.h
src/keysui/Workspace.mm
src/plugins/HostedEffect.h
src/project/ClipIdentity.h
src/project/MidiQuantize.h
tests/diagnostics/PluginInstantiationProbe.cpp
tests/diagnostics/run_plugin_instantiation_probe.py
```

</details>

## 05G.1 owner closure and 05G.2 authorization

Owner accepted 26/26 checks on the signed Meter Correction build, including listening under the tested playback scenarios. Formal device timing remains open. Verified the exact archived correction against the isolated manifest, signature and binary/fixture hashes. Verified insert descriptor fields, ordering and opaque state round-trip. `checkpoint/keys-05g1` at `06e9eb2` is the latest qualified Track B checkpoint, with parent `8221961`. The previous candidate, correction and old timeout evidence remain preserved. Windows production compile/runtime deferred. The overlapping native diagnostic text belongs to Phase 05I. Continue from the [05G.2 plan and evidence](../../../Keys-Core-DAW/docs/engineering-handoff/architecture/live-mixer-controls-05g2.md). Track A stays disconnected.

05G.2 candidate handoff. The separately signed app and manual fixtures are under `~/Applications/Keys DAW - Phase 05G.2`. Read the Track B design and ledger for exact tests, commands and candidate tree `3c4141b`. Next action is owner acceptance using MANUAL-ACCEPTANCE.md. Preserve both previously signed 05G.1 builds and acceptance checkpoint `06e9eb2`. Keep Windows production qualification deferred and Track A disconnected. Do not create a qualified 05G.2 checkpoint or begin 05H.

## Christmas Live 2026

Owner authorized a temporary CL-01 priority for the December 25 church performance. The separate Keys-Christmas-Live worktree starts at owner-accepted `06e9eb2` (05G.1). 05G.2 remains HUMAN-PENDING in Keys-Core-DAW, and Track A stays disconnected. CL-01 checkpoint `checkpoint/christmas-live-cl01` (`a03484a`) adds managed WAV import, native-speed hybrid Arrangement playback and a signed rehearsal app under `~/Applications/Keys DAW - Christmas Live CL-01`. Rehearse on the actual Mac/Yamaha/mixer setup before using it live. Resume from the [CL-01 design, evidence and CL-02 boundary](../../../Keys-Christmas-Live/docs/engineering-handoff/architecture/christmas-live-cl01.md).

### 2026-12-14 · Christmas Live CL-02 bounded rehearsal handoff

The separate Keys-Christmas-Sync worktree preserves CL-02 at `checkpoint/christmas-live-cl02` (`16aba84c`), parent `a03484a`. Its signed rehearsal package is under `~/Applications/Keys DAW - Christmas Live CL-02`. Follow the package's REHEARSAL.md for disposable copies and device listening. Stretch holds a fixed BPM per run. Live Repitch is available with built-in MIDI. Desktop scene playback and Live Arranger audio sections remain open, and the headless hybrid test is not a desktop substitute. CL-01 and CL-02 remain HUMAN-PENDING. [CL-02 engineering evidence](../../../Keys-Christmas-Sync/docs/engineering-handoff/architecture/christmas-live-cl02.md)
