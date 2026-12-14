# Frontend and native bridge protocol

**VERIFIED (source)**. Sources of truth for payloads are `src/WebTransport.h`, `src/Main.cpp`, `src/Composition.cpp`, `frontend/src/bridge.ts` and `frontend/src/compositionBridge.ts`. [Runtime evidence](06-TESTING-AND-BENCHMARKS.md) is separate.

## Runtime and views

CMake embeds `index.html`, `keys.js`, and `keys.css` in generated `KeysWebAssets.h`. `WebTransport` uses a JUCE resource provider, enables native integration and restricts navigation to its document. Vite aliases `@juce-native` to the pinned JUCE frontend module. Both bridge clients use `getNativeFunction("keysRequest")` and call `keysRequest(1, object)`. Native event subscriptions use `window.__JUCE__.backend` and remove tokens on unmount.

`frontend/src/main.tsx` hosts legacy transport and `Arrange`, switches to `CompositionView` via **MIDI Project**, and gates legacy keyboard shortcuts while composing. `Arrange` displays legacy section assignments, recorder controls and the read-only roll with `MidiNoteCanvas`. The embedded view also exposes a Plugin Browser, instrument selection and section part workflows where available. The native header toggles Native UI and MIDI Setup. These native views can run with Web UI compiled out and handle only legacy content. Composition is a separate track/clip sidebar and editor. **Live Arranger** returns, stopping preview.

## Outer request and legacy v1

The first argument is the integer protocol version 1; the second is an object. Invalid envelopes return `{ok:false,error:string}`. Native rejects a request from an inactive WebTransport. The legacy result has `ok:boolean`, optional `state` and `error`, plus `editor` on successful `getArrangement`. Calls return promises.

| `type` | Other fields and handling |
|---|---|
| `getState` | Returns current transport snapshot in `state` |
| `command` | `command`: `INTRO`, `MAIN_A`, `MAIN_B`, `MAIN_C`, `FILL`, `BREAK`, `ENDING`, `START_STOP`, `TEMPO_UP`, `TEMPO_DOWN`. Native availability applies. OK can mean validated or ignored, so observe actual transport state |
| `shortcut` | `keyCode:int,repeat:boolean`. Native normalizes the key, checks saved mappings and capture state. Tempo actions repeat, others do not |
| `getArrangement` | Returns arrangement in `state` and editor metadata in `editor` |
| `selectRange` | `first,last:int`, 1-based inclusive bar bounds |
| `armTrack` | `track:0/1` for Drums/Bass |
| `selectSection` | `section` from the seven section action IDs, optional `showRange:boolean` |
| `assignRange`, `addBar` | Uses canonical selection, checks recording/playback/size rules as applicable |
| `openStyle`, `saveStyle`, `saveStyleAs` | Native chooser; open requires stopped transport, file status arrives via editor event |
| `record` | Start/stop the legacy take. Starting requires an input and stopped transport |

| Native event | Payload |
|---|---|
| `keys.transport.v1` | `{version:1,revision,playing,recording,countingIn,bpm,bar,beat,active,selected,queued,error,shortcuts}`. Section values use IDs or null where inactive. `shortcuts` maps all command IDs to code or zero |
| `keys.arrangement.v1` | `{revision,style}`. The style projection uses a schema-2 base with bars, section ranges and legacy note tuples. The local baseline adds lightweight `parts`, `legacyIds` and `styleEpoch`; native plugin state stays outside the projection |
| `keys.editor.v1` | `{revision,first,last,track,section,dirty,hasMidi,name,recordStatus,fileStatus}` |

Arrangement/editor revisions are independent of transport. Style events send large data on changes, small transport/editor events are compared before publish. Legacy React position follows transport bar/beat notifications; the native views can read the native timeline position.

## Composition v1

Envelope `keysRequest(1,{type:"composition",version:1,action,epoch?,target?,...fields})`. The nested version is required. Epoch equals the last successful project instance in native state and changes on New/Open; `get` and `stop` bypass the epoch check. A native chooser blocks other composition commands except get/stop. Editing actions require `target:{id,content,revision}` matching the selected instance/content/current revision. A conflict reply includes the current state so the view can display it and retry deliberately.

| Action | Fields beyond envelope | Runtime behavior |
|---|---|---|
| `get` | — | Read current state |
| `new`, `open` | Optional `discard:boolean` | Dirty document requires explicit discard. New creates an empty master bus/project. Open uses native chooser |
| `save`, `saveAs` | — | Save existing path if set, otherwise native chooser. Save As always chooser. No arbitrary path in JS request |
| `track` | `instrument:"bass"\|"drums"`, optional `name` | Creates and selects a native MIDI track. The local hosting baseline accepts `instrument:"plugin"`, `format` and `identifier` for catalogue-backed creation |
| `clip` | `bars:1..16`, optional `name` | Creates empty MIDI content/instance/placement on selected MIDI track and selects it |
| `select` | `track`, optional `clip` (instance ID) | Validates that the clip is an editable placement on the track. Missing clip clears current clip |
| `link` | — | Appends and selects a new linked placement/instance preserving trim and loop flag |
| `independent` | `target` | Forks selected instance content via the edit service |
| `insert` | `target,tick,length,pitch,velocity` | Channel 1 |
| `adjust` | `target,ids[],start,end,pitch,velocity?` | Signed start/end and pitch deltas; optional absolute velocity |
| `delete` | `target,ids[]` | Deletes the validated note set |
| `quantize` | `target,ids[],grid,strength?,swing?` | Clip-local tick grid, start only. Optional integer percentages 0–100 default to strength 100 and swing 0 |
| `copy`, `cut` | `target,ids[]` | Native in-process clipboard. Cut commits delete before replacing the clipboard |
| `paste` | `target,tick` | Paste relative notes at tick |
| `duplicate` | `target,ids[],grid?` | Copy selection internally and paste after its latest end rounded up to grid, default 1 tick |
| `undo`, `redo` | — | Canonical history in current document |
| `play`, `stop` | — | Selected-clip preview through a built-in sound or prepared hosted processor. Stop detaches it |

The Quantize button and Q shortcut send the default fields. **Quantize options** captures the selection, clip revision and grid and sends explicit percentages when Apply is pressed. Native `Composition::request` decodes those fields, `Composition::execute` checks project epoch, dialog state and selected clip, and `MidiEditService` validates the gesture. A valid no-op returns success with the current state and no new history. Selection and revision conflicts keep their v1 messages and flags. [Implemented command](architecture/application-core.md#implemented-quantize-command)

`Composition::reply` returns `{ok,error,conflict,state}`. File chooser acceptance is an initial response, not final I/O success. Use state busy/fileError/dirty/title to observe completion. The separate play event delivers preview stop and position.

```ts
type ClipTarget = { id: number; content: number; revision: number };
type MidiNote = [id: number, tick: number, length: number, channel: number, pitch: number, velocity: number];
// Core fields. See Composition::state and compositionBridge.ts for host/part extensions.
type CompositionState = {
  version: 1; epoch: number; revision: number; title: string;
  dirty: boolean; busy: boolean; fileError: string;
  tracks: { id: number; name: string; instrument: string }[];
  clips: { id: number; placement: number; start: number; name: string; linked: boolean }[];
  track: number;
  clip: (ClipTarget & { length: number; offset: number; playLength: number; notes: MidiNote[] }) | null;
  clipboard: boolean; canUndo: boolean; canRedo: boolean; playing: boolean;
};
```

- `keys.composition.v1`: changed composition snapshot; the editor drops duplicate/older revisions.
- `keys.composition.play.v1`: `{version:1,playing:boolean,tick:number}`. The playhead uses native ticks (including trim offset) and a DOM line separate from the note canvas. Preview snapshots do not slice notes into each timer event.

Example gesture payload using current view values:

```js
await keysRequest(1, {
  type: 'composition', version: 1, epoch: state.epoch,
  action: 'adjust', target: { id: clip.id, content: clip.content, revision: clip.revision },
  ids: [noteId], start: 120, end: 120, pitch: 0
});
```

## Plugins and Arranger parts

- `{type:"plugins",version:1,action:"status"|"scan"}` returns the native catalogue projection and scan/cache status. [PluginBrowser](../../frontend/src/PluginBrowser.tsx) polls on the control side. [PluginRegistry](../../src/plugins/PluginRegistry.cpp) owns cache data and exact identity resolution.
- Hosted Composition actions include `loadInstrument`, `retryInstrument`, `instrumentBypass`, `instrumentEditor` and the native `deleteTrack` command. Most instrument actions carry Track ID and slot generation. Native decides readiness and returns per-track and aggregate pending status. [Composition request](../../src/Composition.cpp#L631)
- Composition's `styleAssignmentStatus/Inspect/Commit/Undo/Redo` routes into MainView. Commit checks project and destination context and copies the part. `{type:"arrangerParts", action, section, styleGeneration, id, ...}` handles inspector status, play-mode or retry/editor actions, mix and part edits. Exact action names and fields live in [Main.cpp](../../src/Main.cpp) and [compositionBridge.ts](../../frontend/src/compositionBridge.ts). Structural changes require stopped transport.
- In the dirty-tree correction, React derives override rows from the selected section and bar range, and checks style epoch, arrangement revision and Part ID against inspector status. Recording arm is independent. Native rechecks current generation, membership and action kind for Restore Built-in or Remove Part. [Arrange](../../frontend/src/Arrange.tsx), [ArrangerPartInspector](../../frontend/src/ArrangerPartInspector.tsx), [selection helpers](../../frontend/src/arrangerSelection.ts)

## UI workflow and limits

- Track sidebar chooses Bass/Drums or an installed instrument on a hosted build, adds/selects a track, creates clips of 1/2/4/8/16 bars, selects clips, adds linked copies and makes linked instances independent. File buttons handle project New/Open/Save/Save As with in-view discard confirmation on New/Open.
- Pencil click/drag inserts. Pointer selects or marquee-selects; Shift/Cmd/Ctrl extends/toggles. Drag note body to move, edges to resize, velocity marker to adjust. Pointer capture plus local preview sends a single native edit on gesture completion. Snap resolution and zoom are view state. Wheel scrolls pitches, Shift-wheel or horizontal wheel scrolls time.
- In MIDI Project: `V/P` Pointer/Pencil, `G` snap, `Q` quantize, Delete/Backspace delete, Escape clear selection, Space preview. Cmd/Ctrl+A/C/X/V/D for select all/copy/cut/paste/duplicate, Z/Shift-Z or Y for history, S/Shift-S for Save/Save As. Text fields/selects are excluded. Legacy shortcuts are mapped separately in MainView.
- `PianoEditor` draws viewport-sized Canvas 2D at up to 2× pixel density. Drag redraws are coalesced through animation frames. Native transport and preview updates are separate from gesture commits.
- Native fallback exposes legacy Arrange and MIDI Setup. The Arranger roll is read-only and follows its armed legacy lane. The editable canvas is in MIDI Project. See the [capability inventory](12-PROJECT-STATE.md#capability-inventory) for shipped, gated and planned workflows.
