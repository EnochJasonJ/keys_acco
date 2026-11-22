# Project persistence and MIDI editing

**VERIFIED (source)** unless otherwise marked. Primary contracts: `src/project/ProjectDocument.h`, `src/project/ProjectDocument.cpp`, `src/project/ProjectFile.cpp`, `src/project/MidiEditService.h`, `src/editing/MidiRevisionPlayer.cpp`.

## Identity model

Typed IDs are unsigned 32-bit values. Zero is an absent reference where allowed. Track order is distinct from identity. An Arrangement placement binds a track to an instance at a position. A Session slot may reference the same instance or a different one. The instance supplies a source region and loop flag and references `ClipContent`, which resolves its current `ClipRevision`. A revision owns length and a shared immutable `ClipData` payload. A runtime preview uses a prepared copy of note events while holding its revision. A document snapshot validates and copies document metadata while sharing immutable revision payloads.

```mermaid
flowchart LR
  A[Arrangement placement] --> T[Track]
  A --> I[Clip instance]
  S[Scene play slot] --> I
  I --> C[ClipContent]
  C --> R[Current ClipRevision]
  C --> H[Other ClipRevisions]
  R --> D["MIDI / audio reference / legacy lane"]
```

Linked copies use a new instance/placement with the same content ID. Editing any linked instance updates that content’s head and is visible through all its instances. Making an instance independent gives it its own content ID, initially shares the immutable payload, and relinks that instance. Other references to the same instance see the relink. Future changes to one content head leave the other unaffected.

## Schema-1 `.keysproject`

JSON object with `format:"keys-project"`, `version:1`, master bus ID, and the sections below. Inspect `encode` and `decode` in `src/project/ProjectFile.cpp` for exact spelling and validators.

| Field | Wire shape or values |
|---|---|
| `trackIdHighWater`, `pluginIdHighWater`, `placementIdHighWater` | Optional on read, numeric counters preserving identity allocation |
| `tracks[]` | `id,name,kind,instrument,chord,output,mixer,midiInput,midiOutput,midiChannel,audioInput,audioChannels,instrumentSlot,inserts,monitoring,armed`. Kind `midi/audio`; instrument `none/drums/bass/plugin/externalMidi`; chord `fixed/legacyBass`; monitoring `off/armed/on`. Null instrument slot when absent. Monitoring/armed have backward-compatible defaults |
| `buses[]`, `master` | Bus `id,name,output,channels,mixer,inserts`. Master output sentinel 0. Mixer `gain,pan,mute,solo` |
| `pluginStates[]` | `id,base64`. Slot descriptor `id,format,identifier,version,state,bypass` references state by ID. This is metadata and opaque bytes; there is no host |
| `assets[]` | `id,media,frames,sampleRate,channels`. Audio source reference only |
| `contents[]` | `id,name,current,midiIdHighWater,revisions`. Revisions contain `id,length,source`. Source variants `{kind:"midi",notes,events}`, `{kind:"audio",asset}`, `{kind:"legacy",lane}`. Legacy lanes `drums/bass`. Watermark optional on read |
| MIDI payload | Notes are objects `{id,tick,length,channel,pitch,velocity}`; separate channel events are `{id,tick,status,data1,data2}`. This is the disk schema, distinct from the WebView tuple |
| `instances[]` | `id,content,offset,length,loop`. MIDI/legacy source values use ticks, audio source values use frames |
| `arrangement[]` | `id,track,instance,start,timebase`. Timebase `ticks/samples` |
| `scenes[]` | `id,name,role,quantization,lengthTicks,parent,legacySection,slots`. Roles `main/intro/fill/break/ending`; quantization `immediate/bar/beat/sceneEnd`; `legacySection` name or null |
| Scene slots | `{track,action,instance?}` using `PLAY_CLIP`, `CONTINUE`, `STOP`, `INHERIT`. Instance required for play. Absence of a track entry is unassigned |
| `legacyPattern` | Null or compatibility payload retaining legacy bars and recorded notes |

`ProjectDocument::validate` rejects duplicate/invalid identities, dangling master/bus/plugin/asset/track/instance references, incompatible source/track types, bad MIDI ranges/lengths/bytes, revision watermark violations, missing current revisions, bus and scene cycles, and unresolved inheritance where required. The file API parses a bounded JSON envelope, handles malformed/version/type errors, checks extension and accepts files up to 32 MiB. Save validates before writing, flushes a sibling temporary output and uses filesystem rename. Portable replacement behavior, interrupted save recovery and directory durability have not been established on all platforms.

### Concrete commands in C++

With an existing valid project/master bus, adapt IDs from that document:

```cpp
using namespace keys::project;
MidiEditService editor(document);
if (const auto view = editor.view(InstanceId{15}))
{
    const MidiEdit gesture[] { InsertNote{240, 240, 1, 60, 100} };
    const auto result = editor.commit(view->target, gesture);
    // Check result.status and result.target before building another gesture.
}
const auto saved = saveProject(projectFile, document);
```

`view` returns `{instance,content,revision}` and the current immutable revision. An obsolete target is rejected. `AdjustNotes` changes start/end by signed deltas, pitch by delta and velocity by optional absolute value. Moving uses identical time deltas; resizing changes one edge. Commit validates the entire gesture and creates one canonical revision and undo step. `copy` encodes relative offsets from the earliest selected note; paste rebases and assigns fresh IDs. Quantization snaps start and optionally duration through the native API (grid, strength, duration flag). Desktop bridge uses default strength and start quantization only. Non-note events survive note edits.

Undo/redo publishes fresh canonical revision IDs and shares unchanged historical payloads where possible. Undo is limited to 128 session transactions. Save/reopen retains note IDs, watermark and revisions, but not the session undo/redo stack, clipboard or selection. On open, composition picks a MIDI track and editable placement if found. Older files without a watermark derive it from history. Revisions retain full payloads on disk and can increase size.

## Schema-1/2 `.keysstyle` and conversion

`src/StyleFile.h` reads version 1 or 2 and writes 2. Both require bar data and all seven 1-based inclusive section assignments (Intro, Main A/B/C, Fill, Break, Ending). Schema 2 adds notes as `[track,tick,length,pitch,velocity]`, where track is legacy lane 0/1. Missing bar `recordedTracks` defaults to zero. The model supports up to 64 bars, two lanes, and 16,000 recorded notes. A silent assigned range is valid. A missing assignment is rejected. The desktop style loader in `MainView::useStyleFile` has a separate 2 MiB read cap.

`LegacyStyleAdapter::decode` initializes fixed Drums/Bass track/content identities, shared legacy patterns and range-based instances, reusing instances for matching content and bounds. Seven legacy-tagged scenes map to the original sections. Fill is marked immediate, others bar-quantized. `timeline` verifies compatible lane types, roles, tags, quantization and paired ranges before reconstructing. `importLegacyStyle` is a native API tested with real temporary files; the desktop handles `.keysstyle` directly and exposes no conversion command.

`MidiTake::capture/apply` remains the user-facing legacy recording path. `TakeCommitter::importRecordedRange` is an explicit API after take finalization: extract selected recorded notes, clip to range and rebase, assign new IDs and channel 1 (legacy has no channel), then create a revision/instance/placement. `TakeCommitter::commit` accepts an already finalized `MidiSource` and preserves supplied channel data. Empty sources leave the document unchanged. These methods are exercised in `tests/MidiEditTests.cpp`; no desktop workflow calls them.

## Playback preparation and persistence boundaries

`PreparedMidiClip::prepare` compiles trimmed note-on/off events outside the device callback. Notes crossing the trim start are clamped to it and the terminal boundary releases the source. At equal ticks note-offs precede note-ons, then IDs order events. The player uses fixed rate/tempo and rational sample offsets. A looping clip adopts on its next boundary, a stopped clip on start, and a playing one-shot on relaunch. Each activation receives a fresh token. Stale note-offs cannot terminate a new generation. Retired prepared data returns to its control owner. MIDI channel messages are persisted but the prepared clip preview emits notes only.

See [Bridge payloads](05-FRONTEND-AND-BRIDGE.md) and [Audio ownership](03-AUDIO-ENGINE.md).
