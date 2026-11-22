# Keys engineering handoff

Snapshot date: 2026-11-22. Application version: **0.7.0**. This folder describes the inspected working tree, including local work beyond the Git branch tip.

## How to read evidence

- **VERIFIED (source)** means the identified code or configuration exists in this working tree. It makes no claim about a runtime check.
- **VERIFIED (execution)** means a command or test was run during this documentation task. Results and scope are in [Testing and benchmarks](06-TESTING-AND-BENCHMARKS.md).
- **HISTORICAL** means a previous stage report, retained log, or benchmark supplied the evidence.
- **PLANNED** means the feature or integration is proposed.
- **UNKNOWN** means evidence is insufficient. Treat it as a verification task.

## What Keys does today

| Workspace | VERIFIED (source) capability | Entry point |
|---|---|---|
| Live Arranger | Select a MIDI input, learn controls, map laptop shortcuts, detect chords, play Drums/Bass accompaniment, select Main A/B/C or sections, record a MIDI take after a one-bar count-in, assign ranges, open/save styles | `src/Main.cpp`, `src/Arranger.cpp` |
| React Arrange | Legacy transport and style timeline, track arming, record, range/section controls, read-only pitch view | `frontend/src/main.tsx`, `frontend/src/Arrange.tsx` |
| MIDI Project | Compose with a mouse. Create Bass/Drums tracks and clips, edit notes, link/fork clips, save/open `.keysproject`, preview one clip through an internal instrument | `frontend/src/CompositionView.tsx`, `src/Composition.cpp` |
| Native fallback | Native Arrange and MIDI Setup, with a read-only legacy piano roll | `src/Main.cpp`, `src/PianoRoll.h` |

**VERIFIED (source)** There are two documents in a Web-enabled process: a legacy `StyleTimeline` and a separate composition `ProjectDocument`. The latter is wired to a single-clip desktop preview using `AudioEngine` and `MidiRevisionPlayer`. The hybrid `LaunchScheduler` is exercised in tests. The project does not expose a production Session launcher or multitrack project playback.

**VERIFIED (source)** C++20, CMake ≥3.22, pinned JUCE 8.0.12, React 19.2.3, TypeScript 5.9.3, and Vite 7.3.1. Product/window name and CMake target are respectively **MIDI Arranger** and `MidiArranger`. macOS is the exercised desktop target. Windows/Linux build or runtime support is **UNKNOWN**.

## Where to work

| Path | Contents |
|---|---|
| `src/Main.cpp`, `src/Arranger.*`, legacy headers | Desktop lifecycle, style workspace, callbacks, native UI |
| `src/project/` | Project schema and validation, file I/O, adapter, edit service and take conversion |
| `src/session/` | Sample-domain hybrid launch fixture |
| `src/engine/`, `src/editing/` | Render plans, route/voice engine, track transactions, prepared revision playback |
| `src/Composition*.*` | Production integration of MIDI Project and selected-clip preview |
| `frontend/` | Embedded React views, bridge clients and build pipeline |
| `tests/` | Four CTest executables and benchmark entry points |
| `README.md`, `done.md`, `DESIGN.md` | Legacy usage, historical capabilities, graphite UI design context |

**VERIFIED (Git)** The inspected version is a dirty `main` at `515fbf8`, also the tip of the locally known `origin/main`. The WebView, later stage sources and tests include untracked files. A clean checkout of that commit alone will lack them. Preserve the working tree and all local checkpoints. See [Stage history](02-STAGE-HISTORY.md).

## Build and run on macOS

Install Apple Command Line Tools or Xcode, CMake and, for React, Node/npm. The repository README gives Node 20.19+ or 22.12+. The pinned JUCE tarball is fetched by CMake unless provided locally. Run from repository root.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DKEYS_WEB_UI=ON
cmake --build build --parallel
open "build/MidiArranger_artefacts/Release/MIDI Arranger.app"
```

Use `open "build/MidiArranger_artefacts/Release/MIDI Arranger.app" --args --native-ui` to start the native fallback in that build. For a native-only binary:

```sh
cmake -S . -B build-native -DCMAKE_BUILD_TYPE=Release -DKEYS_WEB_UI=OFF
cmake --build build-native --parallel
```

For an offline JUCE build add `-DFETCHCONTENT_SOURCE_DIR_JUCE="$JUCE_SRC"` to configure with an extracted JUCE 8.0.12 source tree. The React build still needs npm packages available through its install cache or network.

## Build or develop React

**VERIFIED (source)** CMake normally builds and embeds React. There is no runtime web server. For frontend-only type checking and asset compilation:

```sh
cd frontend
npm ci --ignore-scripts --no-audit --no-fund
KEYS_JUCE_FRONTEND="$JUCE_SRC/modules/juce_gui_extra/native/javascript/index.js" npm run build
```

The result is in `frontend/dist`. The JUCE runtime supplies the native backend, so a plain browser loading these assets cannot complete project or transport operations. For functional review, launch the embedded app and choose **MIDI Project**. Create a track and clip, draw notes, preview, then save and reopen. Use **Live Arranger** to leave the editor.

## Read and verify in this order

1. [Architecture](01-ARCHITECTURE.md) and [Known issues](07-KNOWN-ISSUES.md) for the boundaries.
2. [Stage history](02-STAGE-HISTORY.md) and [File inventory](09-FILE-INVENTORY.md) to find implementation and checkpoints.
3. [Testing and benchmarks](06-TESTING-AND-BENCHMARKS.md) for exact CTest, build and benchmark commands.
4. [Audio engine](03-AUDIO-ENGINE.md), [Project and MIDI](04-PROJECT-AND-MIDI.md), and [Frontend and bridge](05-FRONTEND-AND-BRIDGE.md) for the relevant subsystem.
5. [Decisions](10-DECISIONS.md), [Roadmap](08-ROADMAP.md), and [Handoff checklist](11-HANDOFF-CHECKLIST.md) before changing code.

**PLANNED** The next authorized development milestone would be Stage 6, VST3 and macOS Audio Unit hosting. This handoff performs documentation only.
