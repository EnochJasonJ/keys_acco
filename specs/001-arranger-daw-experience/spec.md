# Feature Specification: Arranger DAW Experience

**Feature Branch**: Pending checkpoint approval  
**Created**: 2026-11-24  
**Status**: Clarified requirements, pending approval to begin technical planning  
**Input**: Standalone Live Arranger style authoring with DAW-quality editing and performance controls.

## Clarifications

### Session 2026-11-24

- Q: What instrument ownership ships in the first release? → A: Persistent cross-section tracks are foundational. Each track owns one independent slot and preset and can serve clips in multiple sections. No automatic merging by plugin class or name. Ownership and schema designs require technical-plan approval.
- Q: How are clips placed and edited? → A: Independently positioned, non-overlapping clips per track within a section. Support the full clip lifecycle with non-destructive resize where possible, explicit trimming, stopped editing, and explicit recording targets.
- Q: What mixing scope ships? → A: Track gain, pan, mute and global instrument-track solo, stereo post-fader meters, master stereo output, safe live adjustment and correct editor access. Preserve existing section-specific settings during migration. Defer buses, sends, effects and new section-specific automation.
- Q: What are the history, desktop and qualification boundaries? → A: Target at least 100 undoable document transactions within an approved memory budget. Use conventional macOS DAW shortcuts with isolated focus. Embedded desktop is the primary editor. Preserve native-only behavior. Set numerical budgets and workloads during technical planning.

- Q: When a musician opens an existing style with different mixes per section, what should they hear before making any changes? → A: Preserve the original audible section mixes and indicate that legacy section mixing is active. New styles default to track mixing. Existing styles switch only through an explicit, explained or previewed, undoable conversion. Preserve original settings for recovery, independent instruments and presets, MIDI content and section timing.

- Q: What should happen when a recording would overlap an existing clip on the armed track in the target section? → A: Refuse to start, highlight the conflicting clip and explain how to choose a free range. Record only on the armed track in the target section, automatically stop at the selected range boundary, and commit a completed recording as one undoable document transaction. Never silently overwrite or truncate an existing clip. Replace and MIDI Overdub are deferred.

- Q: When you split a MIDI clip through a held note, what should happen when the resulting clips play in sequence? → A: Preserve the original audible passage while the clips remain adjacent on the same instrument track in the same section. Do not retrigger solely at the split. Preserve pitch, velocity, duration and supported channel-event semantics. Both clips remain independently editable, movable and deletable. Split is one undoable transaction. Define detached playback behavior separately.

- Q: When the right-hand clip plays without its matching left-hand clip, should Keys sound the remainder of a note that originally began before the split? → A: Retrigger the carried note once at the right clip boundary with its original pitch, velocity, channel and remaining duration. Play it through the destination instrument after a move. Release a held note at the appropriate boundary when playing the left clip independently. Preserve continuity without retrigger when the matching clips play adjacently on the same track and section. See the separate controller restoration decision below.

- Q: When the right-hand clip plays independently, which controller settings should it restore from before the split? → A: Restore supported MIDI controller values in effect at the split, including sustain, pitch bend, modulation and expression, on the relevant original MIDI channels of the destination instrument before carried-note attacks. Prepare reconstruction outside the audio callback. No redundant restoration for continuous matching clips and no automatic restoration of unsupported messages or SysEx. Preserve deterministic ordering and cleanup, and prevent state leakage.

- Q: Which changes count toward the 100-transaction undo target? → A: Completed note, clip, track and recording edits, completed Keys mixer gestures, explicit instrument or preset changes through Keys, and legacy mix conversion. Arbitrary vendor editor changes are outside the guarantee. Target at least 100 transactions within an approved bounded memory budget.
- Q: Should global solo remain in effect when no soloed track has material in the active section? → A: Yes. Keep non-soloed tracks muted, even when the section is silent. Show active solo states and preserve existing behavior in legacy mix mode.
- Q: Should the stereo master have a fader and stereo meters? → A: Yes. Include an adjustable master fader and bounded real-time-safe stereo post-fader meters. Allow safe changes during playback and save master volume with the style.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Create and edit a playable style (Priority: P1)

A style author creates a MIDI clip directly in an Arranger section, edits it, hears it in the style, and can return to the saved work later.

**Why this priority**: This removes the mandatory round trip through MIDI Project.

**Independent Test**: Starting from a blank destination in the desktop Arranger, create a clip, enter notes, play, save, quit and reopen without opening MIDI Project.

**Acceptance Scenarios**:

1. **Given** a compatible destination and instrument, **When** the musician creates a clip and selects it, **Then** the timeline, editable piano roll and relevant inspector show the same clip and section. Record arm and active playback section retain visibly distinct contexts.
2. **Given** a clip open in the piano roll, **When** the musician draws, selects, moves, resizes or deletes notes, edits velocity, changes snap, quantizes or auditions a note, **Then** they can verify the resulting edit or audition and undo and redo supported edits.
3. **Given** edited notes and an available instrument, **When** the musician plays the section, then saves, quits and reopens the style, **Then** the same clip, pitches, durations, velocities and instrument settings are available and the edited passage plays.

### User Story 2 - Manage clips in context (Priority: P1)

A style author manages clips from the arrangement timeline and can recover from a mistaken edit.

**Why this priority**: Direct clip management is part of a usable standalone editor.

**Independent Test**: Start with a fixture style containing multiple clips, including same-named clips in different sections. Manage one and verify its neighbors.

**Acceptance Scenarios**:

1. **Given** an editable clip, **When** selected by mouse or keyboard, **Then** its name and actual MIDI preview appear, and context actions reflect the exact selected clip.
2. **Given** a selected clip, **When** the author renames, duplicates, cuts, copies, pastes, moves it to a compatible destination, or deletes it from the timeline, **Then** only the intended targets change. Undo and redo restore the expected content and selection.
3. **Given** a clip with room inside the section and no same-track overlap, **When** the author resizes or splits it, **Then** the result matches the shown edit boundary. Resize preserves hidden notes and channel events unless explicitly trimmed. An incompatible operation preserves the original and explains why.

4. **Given** a clip with held notes, sustain and pitch bend across a split point, **When** the author splits it and plays both adjacent clips in sequence on the same instrument track and section, **Then** the passage sounds as it did before the split, with no extra note attack, incorrect release or controller discontinuity caused by the boundary. One undo rejoins the original clip and one redo restores the split. Each resulting clip can be edited, moved or deleted independently.

5. **Given** a split through a held note, **When** the right-hand clip plays independently or after a move to a compatible track, **Then** the remaining note sounds once at its boundary through the destination instrument with its original pitch, velocity, channel and remaining duration. Playing the left-hand clip independently releases its note at the appropriate clip boundary. Neither path produces duplicate attacks, orphaned note-offs or stuck notes.
6. **Given** controller values on more than one MIDI channel at the split, **When** the right-hand clip plays on its own, **Then** relevant supported values reach the correct destination instrument and channels before carried-note attacks. Adjacent playback adds no duplicate restoration, and subsequent unrelated material inherits no stale state.

### User Story 3 - Organize instruments across sections (Priority: P1)

A style author wants one instrument and preset to serve several sections while retaining independently editable instances when sounds differ.

**Why this priority**: A clear track organization reduces duplicated lanes and unnecessary processor instances.

**Independent Test**: Use an approved multi-section fixture and two deliberately different presets of the same plugin. This story is a first-release dependency for clip authoring and mixing.

**Acceptance Scenarios**:

1. **Given** a persistent instrument track, **When** the musician associates material in Main A, Main B and Fill with the same intended sound, **Then** the named track and preset are identifiable across the sections, and no additional processor is created solely for another section reference.
2. **Given** two independent instances of the same plugin, **When** the author changes one preset or saves and reopens, **Then** all clips on the changed track use its resulting preset and the independent track retains its own settings.
3. **Given** an editable instrument track, **When** the author creates, renames, reorders, recolors, removes or changes its instrument, **Then** the affected clips and sound are visible before a destructive change, and unrelated parts are preserved. Confirm track deletion explicitly, and ensure deleting a clip leaves its track intact.

4. **Given** a stopped style with an explicitly armed track, target section and selected recording range, **When** the musician tries to start recording over an existing clip on that track in that section, **Then** recording does not start. The conflicting clip is highlighted, the reason is explained, and the musician can select a free range.
5. **Given** a free recording range, **When** the musician records through its end boundary, **Then** recording stops automatically at the boundary and a completed recording affects only the explicitly armed track and target section. One undo removes the take and one redo restores it. Existing clips remain intact.

### User Story 4 - Mix and navigate a live style (Priority: P2)

A performer can see playback state, adjust sound and return to editing without losing context.

**Why this priority**: Mixing and workspace navigation must support a musician during rehearsal and performance.

**Independent Test**: With a multi-instrument fixture loaded, mix a passage and change the workspace layout while keeping the selected clip identifiable.

**Acceptance Scenarios**:

1. **Given** two playable sounds and a stereo output, **When** the performer adjusts a fader, pan, mute, solo or master control, **Then** the track controls work during playback, stereo meters follow post-fader signal, the master stays stereo, and a track’s solo membership applies across sections. In track mix mode, if the active section has no soloed material, non-soloed tracks stay muted and the interface shows which tracks are soloed. The master fader works during playback, the master meters reflect its output, and Save/Reopen restores its level.
2. **Given** a ready hosted instrument, **When** the performer opens and closes its editor, **Then** the correct instance opens and playback continues where supported. For unavailable instruments, status and recovery remain discoverable.
3. **Given** a tightly zoomed section and a selected clip, **When** the musician zooms horizontally or vertically, resizes or collapses a panel, or uses a timeline shortcut, **Then** selection is preserved, keyboard focus remains usable, and text entry never triggers editing commands.

4. **Given** an existing style with different mixes in Main and Fill, **When** the musician opens it, **Then** original section mixes remain audible and legacy mixing is indicated. Before an explicit conversion, show or explain the affected settings. Undo restores the original audible mix.

### Edge Cases

- Empty sections, clips with no notes, very short visible regions, dense clips, overlapping section ranges, clips longer than the section, and note ends crossing a clip or section boundary. Preserve material hidden by the current view or playback window unless the approved operation explicitly trims it.
- Same names across clips or tracks, stale state after undo or a section switch, selected clip deletion, and selection with the inspector collapsed. A stale action cannot silently edit the newly selected item.
- Replacing or deleting an override over a legacy lane must make clear whether the legacy pattern is revealed. Shared bar edits must never silently affect an unrelated section. An incompatible paste, split or move leaves the style intact.
- Missing, incompatible, loading and failed instruments, interrupted saves, and device changes. Keep the saved identity and opaque preset, communicate recovery, and avoid accidental substitution. Selections and meter states must not imply a missing route is audible.
- An occupied recording range on the explicitly armed track and target section prevents recording. Overlap on a different track or section does not by itself block the take. Existing clips are never silently overwritten or truncated.
- Held notes and sustain during stop, route changes, device interruption and section transitions. Preserve immediate Fill and Ending behavior. Existing direct-sum and Project audition paths remain covered.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001** — Create, select and edit a MIDI clip on a compatible destination in Live Arranger without creating or opening a MIDI Project.
- **FR-002** — Apply draw, select, move, resize, delete, velocity, quantize, snap and audition operations to the intended note or selection. Offer undo/redo for supported edits, with visible state.
- **FR-003** — Keep timeline selection, inspector and editable piano roll synchronized to the same section and clip. Clearly label deliberate differences among edit selection, active playback and record arm.
- **FR-004** — Show actual note previews aligned to the visible clip and timeline. Clearly indicate playback truncation or repetition where applicable.
- **FR-005** — Provide select, create, delete, rename, duplicate, cut, copy, paste and move. Validate cross-section and cross-track destinations. A moved clip uses the destination track’s instrument. Deleting a clip retains its track and unrelated clips.
- **FR-006** — Position clips independently within section boundaries, allowing multiple non-overlapping clips on each track in a section. Support resize and split. Prefer non-destructive resize and preserve hidden notes and channel events unless explicitly trimmed. Reject incompatible edits without changing the document.
- **FR-007** — Provide discoverable context menus and conventional macOS DAW shortcuts. Keep text entry and control focus isolated from editing commands. Provide accessible controls and explicit loading, disabled, error and recovery states.
- **FR-008** — Provide persistent instrument-track creation, removal, renaming, ordering, color and instrument selection. Confirm track deletion with the affected clips and instrument state identified. Record only against an explicitly armed track and target section.
- **FR-009** — Each track owns one independent instrument slot and preset. Across sections, clips may reference that track without creating extra processor instances. Changing the track’s instrument or preset affects all its clips. Independent same-plugin presets remain possible. Existing section-local instruments must never be merged automatically by plugin class or name.
- **FR-010** — Provide track volume, pan, mute, global instrument-track solo, stereo post-fader meters, correct plugin editor access and a stereo master with an adjustable fader and stereo post-fader meters. Persist master volume with the style. Support safe live mixer changes, including master gain, and keep metering bounded and real-time safe. In track mix mode, show active solo states and keep non-soloed tracks muted in every section, including when the active section has no soloed material. Preserve legacy mix behavior until explicit conversion. New styles default to track-level mixing.
- **FR-011** — Support horizontal and vertical zoom and resizable, collapsible panels with coherent selection, focus and visual hierarchy.
- **FR-012** — Save/reopen standalone styles with their editing and playback data intact. Preserve legacy style loading and independent presets, including unresolved identities. A failed save leaves the prior saved style usable. MIDI Project and its audition/edit/save workflow remain independently functional.
- **FR-013** — Preserve authoritative native validation, real-time safety, legacy rendering and existing section timing. Keep the enhanced capability gate. Preserve event offsets, ordering, and owned-note and sustain cleanup. Require explicit approval for architecture, format, or gate changes.
- **FR-014** — Reuse existing editing, rendering and UI infrastructure where suitable. Qualify the intended workflow end-to-end through the desktop app before claiming completion.

- **FR-015** — Require stopped playback for structural and note edits, including undo/redo of those changes. Keep the explicit recording workflow distinct from direct editing. Distinguish deleting material from restoring the underlying legacy pattern.
- **FR-016** — Target at least 100 undoable document-edit transactions within an approved bounded memory budget. Include note, clip, track and recording edits, Keys mixer changes, explicit instrument and preset changes made through Keys, and legacy mix conversion. Count each completed mixer gesture as one transaction. Exclude arbitrary vendor plugin editor changes from the undo guarantee. Provide redo and preserve unrelated clips and instrument state.
- **FR-017** — Use the embedded React desktop application as the primary editing surface. Preserve existing native-only functionality without requiring editing parity.

- **FR-018** — Open existing styles with original audible section-specific mixing and visibly indicate legacy mix mode. Before switching to track-level mixing, show or explain the settings affected and require an explicit conversion action. Conversion is undoable, preserves original settings for recovery, and leaves MIDI content, section timing and independent plugin instances and presets intact.

- **FR-019** — Validate the selected recording range against clips on the armed track within the target section before recording starts. If it overlaps, refuse to start, highlight the conflicting clip, explain why and let the musician select an available range. Automatically stop at the selected range boundary. Keep the take isolated to its explicit target and count a completed recording as one undoable document transaction. Never silently overwrite or truncate existing clips.

- **FR-020** — Splitting is one undoable document transaction and produces two independently editable, movable and deletable clips. While the resulting clips remain adjacent on the same instrument track in the same section and play in sequence, preserve the original audible passage, including note pitch, velocity, duration, sustain, pitch bend and other supported channel-event semantics. Prevent split-induced retriggers, stuck notes, duplicate attacks and orphaned note-offs. For independent right-hand playback, retrigger a carried note once at the clip boundary with its original pitch, velocity, channel and remaining duration, using the destination track instrument after a move. For independent left-hand playback, release its crossing note at the clip boundary. These standalone rules apply when the matching counterpart is moved or deleted and continuity no longer applies. Preserve section transitions and immediate Fill behavior.

- **FR-021** — For independent right-hand playback, restore supported channel state in effect at the split, including sustain, pitch bend, modulation and expression, before retriggering carried notes. Preserve channel identity and scope restoration to the destination instrument and relevant channels. Matching adjacent playback adds no redundant restoration. Preserve deterministic controller ordering and note/sustain cleanup, prevent stale state from reaching unrelated clips, tracks or sections, and prepare reconstruction outside the audio callback. Exclude unsupported messages and SysEx from automatic restoration.

### Key Entities

- **Style and section** — A saved style and its Intro, Main, Fill, Break and Ending playback contexts. The section's existing timing governs playback boundaries.
- **Clip and notes** — Editable MIDI material and its section/track context. A clip preview represents actual notes. Each positioned clip refers to one track and belongs to one section.
- **Instrument and preset** — A persistent instrument track owns one slot and preset that clips can reference across sections. Plugin class/name equality does not establish shared identity.
- **Selection and mix** — The edit target, playback section and recording context, plus track levels, pan, mute/solo and a stereo master with saved gain and post-fader metering. Existing styles retain audible legacy section mixing until explicitly converted.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001** — Complete one desktop create → edit → play → save → quit → reopen → play flow entirely from Arranger. Verify every note and its velocity, the chosen sound and the expected audible passage.
- **SC-002** — All approved lifecycle actions in Story 2 pass on a multi-section fixture using their advertised input methods. Repeated delete/undo/redo and section switching produce zero wrong-target operations in the fixture.
- **SC-003** — Run the built-in, VST3 and AU desktop matrix on available supported configurations. Verify two independent same-class presets survive edit and reopen. Verify a single track referenced from multiple sections uses one intended instrument instance.
- **SC-004** — Legacy and enhanced style fixtures reopen and play the expected section transitions. Verify Project edit/audition/save, legacy playback and cleanup regressions separately. In the declared matched real-device qualification runs, require zero new deadline misses and underruns relative to baseline and meet the latency, CPU and memory budgets agreed before implementation. Measure latency, CPU and steady/peak memory against matched workloads. Record synthetic results separately from device results.
- **SC-005** — On the supported desktop viewport and zoom range, every P1 action has an identifiable path. The acceptance script verifies focused controls, text shortcut isolation, actionable error states and correct preview/selection after a section change and panel resize.

- **SC-006** — On the representative document approved in planning, exercise at least 100 document-edit transactions across the approved edit categories. Undo and redo them and compare document, mix and preset identities within the approved history memory limit. Verify a continuous Keys mixer gesture undoes and redoes in one step. Arbitrary vendor-editor changes are outside this test guarantee.
- **SC-007** — Record against a chosen armed track and section, move a clip to a different compatible track, and verify destination instrument playback. Verify independent deletion and explicit track deletion confirmation. Confirm global solo across two sections, including silence and visible solo indication where no soloed track has material. Measure track and master stereo post-fader response to a known signal and live level change. Save and reopen to verify master gain. Verify the original solo behavior in legacy mix mode.

- **SC-008** — Open a legacy fixture with different gain, pan, mute and solo across sections. Verify the original audible behavior and visible mix mode. Convert after reviewing what changes, verify track mixing, undo and recover the original settings, including after saving and reopening a converted style. Compare MIDI content, section timing and independent presets before and after conversion. Verify that a new style starts in track mix mode.

- **SC-009** — Try to record over an existing clip and verify refusal, conflict highlight, and no document edit. Select a free range, record through its boundary, and verify automatic stop, correct track and section, and one-step undo/redo of the completed recording. Compare pre-existing clips before and after.

- **SC-010** — Compare playback before and after splitting a fixture with held notes, sustain, pitch bend and supported channel events over the boundary. Verify timing and audible continuity without extra attacks or orphaned releases while the clips remain adjacent. Verify one-step undo/redo, independent clip operations, and cleanup during an immediate Fill. In automated regressions and desktop audible acceptance, verify a single right-hand attack and release for the remaining duration with matching pitch, velocity and channel, including after a destination-track move. Verify left-hand release at the boundary and absence of extra attacks, orphaned note-offs and stuck notes.

- **SC-011** — In automated regressions, verify controller values, ordering before carried-note attacks, channel and destination isolation, no redundant restoration in adjacent playback, no automatic restoration of unsupported messages or SysEx, and cleanup before unrelated material or an immediate Fill. In the desktop app, listen for restored pedal, bend and expression on a compatible test instrument, compare adjacent playback with the unsplit passage, and check for audible carryover into unrelated material. Include modulation on a preset with an audible modulation response.

## Assumptions

- Desktop musicians and style authors are the primary audience. Existing graphite styling, section language and control conventions are the visual starting point. Use selected-clip note editing, velocity and audition as interaction references from [Ableton Live’s MIDI editor](https://www.ableton.com/en/manual/editing-midi/). Use explicit section and channel context as a reference from [Yamaha Genos2 Style Creator](https://data.yamaha.com/files/download/other_assets/5/2179945/Genos2_reference_manual_En_B0.pdf). Retain Keys’ own interface and timing semantics.
- Acceptance uses stopped structural and note edits, explicitly targeted recording, and live mixer changes during normal performance playback.
- Initial qualification retains existing style admission limits. Keep note and channel event data intact, including events outside the immediate viewport. Exercise supported device settings at 44.1/48 kHz with 128/256/512 frames where available.
- Native-only regression and embedded desktop verification, representative style fixtures, and access to supported audio devices and plugins are dependencies. Offline output and browser fixtures are useful supporting evidence. The real built-in, plugin and audible paths need separate desktop evidence.

### Current Baseline and Scope

- The current working-tree timeline fix shows a named lane and duration rectangle per assigned Part ID. Its projection lacks assigned notes. Timeline part inspection updates the selected section and inspector, while the lower piano roll still shows the read-only armed Drums/Bass lane. Selection and playback context are distinct today. See [Arrange](../../frontend/src/Arrange.tsx) and [MainView](../../src/Main.cpp).
- The existing inspector provides removal, replacement, gain, pan, mute, solo, policy, retry and editor access. Replacement currently opens MIDI Project. Removal and bounded style-edit undo exist. Direct timeline editing and deletion are missing. MIDI Project already has editable piano-roll gestures. See [part inspector](../../frontend/src/ArrangerPartInspector.tsx), [piano editor](../../frontend/src/PianoEditor.tsx), and [Stage 4 audit](../../docs/audits/live-arranger-parts-stage4.md).
- Style schema 3 stores ordered section-local snapshots and independent presets; schemas 1/2 remain readable. The existing data proves note availability, not a persistent cross-section track or arbitrary arrangement placement model. The uncommitted MT Power Drum Kit compatibility change belongs to a separate qualification. See [style parts format](../../src/StylePartsFile.h) and [plugin lifecycle](../../src/plugins/PluginLifecycle.h).
- This specification covers Arranger style authoring and performance UX. Audio clips, plugin effects hosting, Stage 6C.4, advanced buses, sends, effects, new section-specific automation, Replace and MIDI Overdub recording modes, engine replacement, importing projects as styles and changing the capability gate are outside the authorized scope. Schema migration, processor ownership changes, and compatibility design require technical-plan approval. This draft does not authorize application changes.

### Decisions Deferred to Technical Planning

- **Technical-plan decisions.** Set numerical performance and history memory budgets, representative fixtures and device workloads. Define bounded history and gesture boundaries, safe live mixer updates and meter delivery, and the approved persistence and recovery design for persistent tracks, clips, master gain and legacy mix conversion. Document compatibility and failure handling for each.
- **Architecture and schema approval.** Today the style stores section-local Part IDs, presets and mix, and the renderer prepares routes from those parts. Persistent track ownership and independently positioned multiple clips require a reviewed identity, ownership and persistence proposal. Preserve existing schema reads, legacy shared-bar and override behavior, and independent presets. Verify migration and recovery separately.
- **Real-time compatibility.** Keep existing Arranger clock, device callback and section transition behavior. Changing a preset or structural route must not retire active processors, misroute notes or leave sustain held. Require technical-plan review of scheduling, note and controller ownership, and persistence for split continuity and detached playback. Qualify safe live mixer changes, stop/restart and device changes without Keys-owned callback allocation, blocking, filesystem access or plugin lifecycle work.

### Manual Desktop Acceptance

- In the bundled macOS app with the existing gate enabled, create a style and edit notes directly in Arranger. Exercise clip preview, direct removal, undo/redo, keyboard/context menu and panel changes with MIDI Project closed. Verify a conflicting take is blocked and a free-range take stops at the boundary, targets the armed track and section, and supports one-step undo and redo. Compare the split passage to the original, verify one-step split undo/redo, independent clip operations, detached right-hand retrigger and controller restoration, and left-hand release, and test an immediate Fill while a note crosses the split. Reject note and structural edits during playback. Reopen the saved style after quitting and listen to the edited clip.
- Repeat across built-in sounds and available VST3/AU instruments. Verify one persistent instrument across several sections, the correct native editor, two different presets of the same plugin, a missing/unavailable instrument, and the actual audible result. If a plugin needs vendor startup, record that condition.
- Exercise Intro, Main A/B/C, immediate Fill and its return, Break, Ending and stop/restart. Check no stuck notes, independent Project audition, legacy playback and native-only regressions. Verify global solo across sections, including an empty soloed section, and adjust master volume safely during playback. Confirm the stereo post-fader response and saved master gain. Verify legacy mix playback, explicit conversion, undo and recovery against SC-008. Record hardware and qualification inputs, actual timing/underrun results and any unverified settings. A build, UI smoke test or simulated render alone does not complete acceptance.
