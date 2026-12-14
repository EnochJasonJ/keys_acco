# Proposed application-core contracts

**Status** The quantize command is implemented. The other contracts guide later extractions. [Target map](target.md) · [Exact v1 protocol](../05-FRONTEND-AND-BRIDGE.md)

## Authority and interfaces

The composition root owns one serialized application/control context. Initially it runs on the JUCE message thread alongside the native UI and bridge dispatcher. `Composition` continues owning `ProjectDocument` and `MidiEditService`. `MainView` continues owning the independent style and legacy lifecycle. Operations call the relevant owner directly as the surface is extracted. Neither frontend gets a writable document pointer. There is no second project model, generic command bus, or general ABI commitment.

| Interface | Values and authority | Lifetime and synchronization |
|---|---|---|
| Command entry points | Typed payload with explicit target and options. Control serializes validation, transactions and publishing. Separate methods or a small variant at the used boundary | A caller owns its payload through dispatch, copied/moved as needed across threads. Window/bridge adapter posts to control as required. Single synchronous commit result per accepted synchronous request |
| Editing and scoped history | Service accepts complete gesture, validates whole candidate and appends at most one immutable revision/history item. Project MIDI and style assignment preserve their own histories and conflict rules | Control owns mutators and history. Cancelled, stale, invalid and no-op requests create no history or dirty state. Undo/redo validates history lineage, restores recorded values and republishes via same path |
| Read models and queries | Split document/clip, editor/selection, catalogue and slow transport status. Separate latest playhead/meter channels have domain and device epochs | Controller builds immutable values or handles to const revision data. Each UI holds the snapshot for draw and interaction. Publish on control for UI-thread readers, which drop older epochs/sequences. Unsubscribe before adapter teardown |
| Selection | Native control owns active document, track/clip target, style section/range and record arm as distinct concepts. Each view owns focus, scroll, hover, gesture preview and its Note ID set until dispatch | Commands carry owned stable IDs and the captured target, with no reliance on mutable positional selection. Reconcile live IDs on compatible revision updates and clear on document/clip change. Preserve independent inspector and arm/error handling. Cross-view synced note selection would need explicit approval |
| Project/style lifecycle | Owner tracks path, dirty state and generation independently. Request native chooser/close workflow and publish busy/error/cancel. Validate complete loaded candidate before replacing document and resetting scoped edit/selection state | Dialogs on message thread. Scoped immutable save input if moved to worker later. Save completion clears dirty only if it matches the saved generation. Late results after close, cancel or replacement are discarded on control. Keep current readers/writers and state-blob behavior |
| Transport | Scoped request for preview or Live Arranger, command receipt separate from audio-observed state. Present queued section and active section independently. Detached Project and Session modes need later integration | Control hands intent to the current owner, which owns timing. Readbacks carry transport domain/run and device epoch. UI interpolation is paint only. Keep emergency preview stop semantics and priority |
| Plugin catalogue, slot, editor | Resolve format + identifier, expose catalogue status, load/retry/bypass for typed owner/slot and request editor actions through the active platform parent | Registry caches and scan ownership stay native. Worker/helper returns data, messages complete on control. Existing per-track/per-part owners control prepared processors and editor closure. Editor handles are transient and scoped to their parent generation |

## IDs, transaction and conflict rules

- Carry the project epoch alongside existing `InstanceId`, `ContentId` and `RevisionId`. `NoteId` belongs to the targeted content. `PlacementId` is for placement edits. Equal numeric IDs across documents or entity types confer no authority. Preserve `TrackId` and `PartId` semantics. Scope style mutations by style epoch when newly exposed and the checked style generation, section and part/action. A hosted slot completion also needs its owner slot generation and device epoch.
- Distinguish semantic revision from snapshot sequence and from the playhead counter. Keep expected values in the request. A stale command yields a typed conflict with latest relevant sequence/target, no automatic reapplication of a destructive edit. Requery and let the user retry. Reconcile a timed-out reply against the authoritative snapshot or operation status.
- A gesture captures its target and original values, draws speculative local state while pointer moves, then commits once on release or explicit action. Bound input at the adapter and validate again in the service. Build and validate candidate before changing owner state. For assignment, recheck source project epoch/clip revision and destination style generation, copy the part and optional hosted state under current detach rules. Keep existing independent history scopes and redo behavior.
- Publish command outcome and at most one commit-driven invalidation per affected read model. Old subscriber results cannot resurrect a closed view. Native code may retain an immutable snapshot using shared ownership away from the audio callback. Preserve existing prepared-audition fallback if update fails.

## Implemented quantize command

[`application::QuantizeSelectedMidiNotes`](../../../src/application/QuantizeSelectedMidiNotes.h) is standard C++ data. It carries `ProjectEpoch`, the existing `MidiEditTarget` and Note IDs from [ClipIdentity](../../../src/project/ClipIdentity.h), a grid in ticks, and strength and swing percentages with defaults 100 and 0. Empty numeric optionals represent missing required grid or malformed wire values. One direct native entry point, `Composition::execute(QuantizeSelectedMidiNotes)`, returns the existing `MidiEditResult` with stale-project and busy outcomes added for control admission.

`Composition::request` decodes v1 data on the message thread and converts the typed result to the same `{ok,error,conflict,state}` reply. Execution checks epoch, pending dialog and active clip target before forwarding the command to the existing service. The service revalidates its own model preconditions and commits one gesture. `publishEdit` marks dirty, updates audition and publishes only after an applied edit. Callers pass command data by value so the bridge can move the selected IDs into the edit operation. The project owner, history and preview handoff stay in their current locations. [Composition implementation](../../../src/Composition.cpp) · [Protocol](../05-FRONTEND-AND-BRIDGE.md#composition-v1)

## Implemented adjust command

`application::AdjustSelectedMidiNotes` carries epoch, target, IDs and adjustment values for the existing `project::AdjustNotes` operation. Composition's overload handles epoch/busy and selected target validation, commits the candidate via the existing service, and publishes only on application. v1 `adjust` preserves its signed fields, optional velocity, validation precedence and reply. KeysUI captures one original target at gesture start and dispatches on release. [Gesture sequence and evidence](keysui-phase-05.md)

The Phase 05B.2 shared service validates ordered IDs without per-ID allocations and resolves note membership in the private adjustment candidate. [Transaction performance](midi-edit-performance-05b2.md)

## Implemented note-lifecycle commands

`application::EditMidiNotes` routes insert, delete and duplicate from KeysUI and React v1 through a shared Composition entry. Duplicate captures relative notes and latest end together, then invokes the existing paste transaction at the established grid position. An applied insert/duplicate returns an internal allocated-ID span for native selection. Error responses and the v1 wire state stay compatible. [Note lifecycle](midi-note-lifecycle-05b3.md)

Phase 05B.4 uses the existing optional absolute velocity in `AdjustNotes`. Both clients dispatch the typed copy, cut and paste operations through Composition's in-memory clipboard. Copy stays outside history, cut replaces the clipboard after a successful delete and paste returns the allocated-ID span after a successful transaction. [Velocity and clipboard](midi-velocity-clipboard-05b4.md)

## Implemented track and clip commands

Phase 05C.1 uses `CreateMidiTrack`, `CreateMidiClip` and `SelectMidiTrackClip` for the native track list and React v1 project requests. Composition owns epoch checks, stable selection, preview stop and persistence. Phase 05C.2 adds `EditMidiTrack` for versioned rename, reorder and confirmed deletion. The same history orders structural and MIDI edits. Deletion preserves clip-library identities and restores durable hosted state through the existing loader on undo. The sidebar leaves unchanged roll bindings in place. [Phase 05C](native-track-management-05c.md)

Phase 05C.3 adds `AssignMidiInstrument` for KeysUI and React v1. A now-ready replacement commits instrument metadata and opaque state in the same history as note and track edits. Undo recreates hosted resources in the existing owner with a new generation. [Software instrument tracks](software-instrument-tracks-05c3.md)

## Operations mapped from the existing bridge

| Existing route | Proposed application API | Adapter responsibility |
|---|---|---|
| `composition:get/select`, `getState`, `getArrangement` | `QueryMidiProject`, `SelectEditableClip`, `QueryLiveTransport`, `QueryStyleEditor` | Retain v1 document, editor and position events. Authorize active frontend before forwarding |
| `composition:insert/adjust/delete/quantize/copy/cut/paste/duplicate/independent/undo/redo` | Typed edit intents plus scoped `UndoMidiEdit/RedoMidiEdit` and control-owned clipboard | Decode numeric fields/target and preserve reply, including existing Copy side effects and Cut commit order. Quantize is first |
| `composition:track/deleteTrack/clip/link` | `CreateMidiTrack`, `DeleteProjectTrack`, `CreateMidiClip`, `LinkClipInstance` | Resolve existing selection-derived defaults at control. Preserve track-reader and slot lifetime checks |
| `composition:new/open/save/saveAs`, `openStyle/saveStyle/saveStyleAs` | `RequestNewProject`, `RequestOpenProject`, `RequestSaveProject` and distinct style intents | Preserve native chooser and discard semantics. Path APIs stay behind typed native file adapter |
| `composition:play/stop`, legacy `command/shortcut` | `StartClipPreview`, `StopClipPreview`, `RequestLiveAction` | Resolve key maps and repeat eligibility at platform/control boundary. Keep stopped/queued/ignored outcomes and existing unscoped safe stop |
| `selectRange/armTrack/selectSection/assignRange/addBar/record` | `SelectStyleRange`, `ArmStyleLane`, `SelectStyleSection`, `AssignStyleRange`, `AddStyleBar`, `ToggleStyleRecording` | Preserve bar and section indices at wire boundary. Style document stays native |
| `plugins:status/scan`, composition hosted actions | `QueryPluginCatalogue`, `StartPluginScan`, `AssignTrackInstrument`, `RetryTrackInstrument`, `SetInstrumentBypass`, `OpenTrackInstrumentEditor` | Feature and format gates, catalogue identity parsing, completion/status and error mapping |
| `styleAssignmentStatus/Inspect/Commit/Undo/Redo`, `arrangerParts` | `InspectAssignment/CommitAssignment`, scoped style history, `QuerySectionParts`, mixer/play policy, Restore, Remove, retry/editor and route intents | Validate captured source and destination scope, preserve stopped-only structural changes and distinct legacy-override/added-Part semantics |

## Asynchronous work and shutdown

Use a scoped operation ID plus expected document/slot/device generation for any asynchronous operation. Initial result is accepted, rejected or busy. A terminal completion is succeeded, cancelled, failed or superseded, with typed reason and actionable display context. A retry has a new operation token and must revalidate its target. Current wire request/state patterns remain compatible. Queries expose a status when an event can be missed, and duplicate acknowledgements remain harmless.

Workers receive immutable input and access only their assigned platform handle. They return data, never callbacks into the authoritative document. Control owns cancellation and timeout policy. Before shutdown, stop accepting new work, cancel subscriptions/dialogs, prevent late completion commit, close editors, quiesce rendering and release processor/device owners in the [realtime order](realtime.md). Then destroy UI/shell state. Verify reentrant chooser/modal notifications, asynchronous close during scan or load, stale results after same-rate restart, and frontend disappearance during pending work.
