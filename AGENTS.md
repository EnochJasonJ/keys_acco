# AGENTS.md — Keys Engineering Guidelines

## 1. Project Overview

Keys is a cross-platform MIDI arranger and digital audio workstation (DAW), developed using:

- C++20
- JUCE 8
- CMake
- React
- TypeScript
- Vite

The native C++ engine is responsible for audio processing, MIDI scheduling, project state, and other performance-critical operations.

The React frontend provides the user interface and communicates with the native application through a versioned bridge.

Keys combines Yamaha-style arranger functionality with a developing multitrack MIDI production workflow.

The long-term goal is a professional, responsive, reliable DAW supporting MIDI composition, virtual instruments, audio recording, mixing, and hybrid Arrangement/Session workflows.

## 2. Required Onboarding

Before making significant changes:

1. Read this file completely.
2. Read `docs/engineering-handoff/00-START-HERE.md`.
3. Read `docs/engineering-handoff/01-ARCHITECTURE.md`.
4. Consult the relevant subsystem documentation.
5. Read `docs/engineering-handoff/07-KNOWN-ISSUES.md`.
6. Read `docs/engineering-handoff/08-ROADMAP.md`.
7. Inspect the actual source code and relevant tests.

The repository implementation is the primary source of truth.

Documentation may be outdated. Report discrepancies instead of assuming the documentation is correct.

Do not read every source file unnecessarily for a small, isolated task.

## 3. Engineering Priorities

In descending order:

1. Correctness and audio reliability
2. Real-time audio safety
3. Low latency and predictable performance
4. Low CPU and memory consumption
5. Maintainable architecture
6. Professional user experience
7. Cross-platform compatibility
8. Feature completeness

Do not sacrifice audio reliability to improve visual appearance or accelerate feature delivery.

Avoid unnecessary dependencies, abstraction layers, background services, and resource-intensive frameworks.

Prefer simple, measurable solutions.

## 4. Real-Time Audio Rules

The audio callback is a real-time execution environment.

In Keys-owned real-time processing code, avoid:

- Dynamic memory allocation
- Blocking mutexes
- Filesystem access
- Network operations
- Logging or console output
- UI operations
- Waiting on other threads
- Potentially blocking system calls
- Unbounded algorithms
- Destruction of large objects

Prepare resources outside the audio callback.

Use bounded, predictable processing wherever possible.

Maintain correct sample-offset scheduling.

Ensure MIDI note-on and note-off ownership remains correct during playback, stopping, seeking, clip switching, and graph changes.

Avoid hanging notes.

Do not claim that third-party plugins are real-time safe merely because Keys-owned code follows these rules.

Any unavoidable real-time trade-off must be documented and justified.

## 5. Threading and Ownership

Clearly distinguish:

- Audio thread
- JUCE message thread
- Background worker threads
- React/WebView execution
- Plugin-related operations

Do not access mutable shared state across threads without an established synchronization strategy.

Prefer immutable snapshots, prepared render plans, and safe publication mechanisms where appropriate.

Document ownership and lifetime expectations for objects shared between threads.

Do not introduce locks into audio callbacks without explicit approval and a demonstrated bounded real-time design.

Review graph swaps, object destruction, queue overflow, and shutdown behavior.

## 6. Architecture Boundaries

Maintain clear separation between:

- Audio and MIDI engine
- Project model
- MIDI editing services
- Plugin hosting
- Persistence
- Native application integration
- React frontend
- Native/React bridge

The native project model is the canonical source of project data.

React must not become an independent authoritative project database.

Do not move MIDI scheduling or real-time audio processing into JavaScript.

UI interactions should produce semantic commands handled by native services.

Preserve versioned bridge contracts and explicit error handling.

Do not duplicate business logic across C++ and React unnecessarily.

## 7. MIDI and Project Integrity

Preserve:

- Stable track, clip, and note identities
- Correct MIDI event timing
- Clip revision semantics
- Linked and independent clip behavior
- Undo/redo correctness
- Project serialization compatibility
- Legacy `.keysstyle` compatibility

Avoid destructive edits to existing project data.

Validate inputs and reject stale or invalid revisions safely.

Ensure save/reopen preserves supported project state.

Any project schema migration must have an explicit compatibility and testing strategy.

## 8. Legacy Compatibility

Keys already contains working arranger functionality.

Do not break existing:

- Intro, Main, Fill, Break, and Ending sections
- Chord-aware accompaniment
- Drums and Bass playback
- MIDI input handling
- MIDI Learn
- Recording and count-in
- Existing project/style formats
- Native fallback interface

Do not remove legacy functionality simply because a newer engine exists.

Any migration must be deliberate, tested, and approved.

## 9. Frontend and UX Standards

Keys should feel like a professional music-production application.

Prioritize:

- Clear information hierarchy
- Consistent visual language
- Responsive interactions
- Accurate piano-roll editing
- Predictable keyboard shortcuts
- Smooth zooming and scrolling
- Efficient rendering of dense MIDI clips
- Discoverable controls
- Accessible interaction patterns
- Consistent transport and playback feedback

Avoid unnecessary animations, heavy visual effects, and excessive React rerenders.

Prefer interaction patterns familiar to users of professional DAWs while maintaining Keys' own identity.

Use the installed Impeccable design skill when appropriate and available.

Do not redesign unrelated screens during isolated engineering tasks.

For major UI changes, inspect the current application visually where possible.

## 10. Plugin Hosting

Future plugin support includes VST3 and macOS Audio Units.

Plugin discovery, loading, state restoration, editor creation, and destruction must respect thread ownership and real-time constraints.

Do not scan plugins inside the audio callback.

Validate plugin bus layouts and supported formats.

Handle missing plugins and invalid plugin state gracefully.

Preserve project data even when a plugin cannot be loaded.

Do not assume in-process plugins are crash-isolated.

Do not introduce plugin hosting changes before the relevant implementation stage is approved.

## 11. Testing Requirements

For every significant implementation:

1. Identify existing relevant tests.
2. Add focused tests for new behavior.
3. Run affected test suites.
4. Run regression tests when modifying shared components.
5. Check error paths and boundary conditions.
6. Evaluate performance-sensitive changes.
7. Report what was and was not verified.

Where appropriate, test:

- Multiple sample rates
- Different audio block sizes
- Transport changes
- Clip boundaries
- Note ownership
- Project save/reopen
- Undo/redo
- Thread safety
- Memory usage
- Sustained playback

Use ASan and UBSan where supported.

Never modify or remove a failing test merely to obtain a passing result.

The documented `check-phase12` recording-clock assertion is a known historical baseline failure associated with count-in expectations. Do not classify it as a new regression without investigating.

Do not fabricate benchmark results.

## 12. Performance Standards

Keys must remain responsive under realistic musical workloads.

Consider:

- Audio callback duration
- Callback deadline misses
- End-to-end latency
- CPU usage
- Peak and sustained memory usage
- MIDI scheduling accuracy
- UI frame responsiveness
- Dense piano-roll performance
- Plugin processing overhead

Use representative workloads.

Measure before and after performance-sensitive changes where practical.

Distinguish synthetic benchmarks from real-device measurements.

Do not describe a feature as production-ready based only on headless tests.

## 13. Change Management

Before implementing substantial changes:

1. Understand the existing design.
2. Identify the smallest appropriate change.
3. Explain significant architectural trade-offs.
4. Preserve compatibility.
5. Establish acceptance criteria.

Avoid:

- Unnecessary rewrites
- Broad unrelated refactoring
- Introducing dependencies without justification
- Changing public interfaces without reviewing callers
- Silent data-format changes
- Hiding failures with fallback behavior
- Replacing working implementations without evidence

When an architectural decision is ambiguous, explain the alternatives and ask for direction rather than making a major irreversible choice.

For small, reversible implementation details, exercise engineering judgment without unnecessary interruptions.

## 14. Git Safety

Before substantial work, inspect the current branch and working tree.

Do not:

- Discard uncommitted changes
- Force-push
- Rewrite history
- Delete branches
- Perform destructive cleanup
- Merge into `main`
- Commit credentials or secrets

Unless explicitly requested, do not create commits or push changes.

Use descriptive commit messages when commits are authorized.

Preserve existing checkpoints.

The Stage 1–5 preservation checkpoint is:

Branch: `handoff/keys-stage5-complete`

Commit: `34016048312eb2b877e3fcba66ce852ff1d1f4ec`

Do not assume this remains the active branch in future sessions.

## 15. Agent Communication

Be precise, transparent, and evidence-driven.

For implementation tasks, report:

- What changed
- Why it changed
- Files modified
- Tests executed
- Results
- Performance impact
- Remaining limitations

For audits, provide exact file references and supporting evidence.

Distinguish:

- Verified behavior
- Source-code inference
- Historical reports
- Unverified assumptions
- Planned features

Do not claim tests passed unless they were actually executed or explicitly label the results as historical.

Do not claim to have visually tested the UI unless it was actually rendered and inspected.

Avoid excessively long status updates. Focus on actionable findings and important decisions.

## 16. Scope Discipline

Follow the user's requested stage and task boundaries.

Do not implement future roadmap stages without authorization.

Do not perform unrelated redesigns, migrations, or architectural rewrites.

When asked to audit, do not silently fix issues.

When asked to document, do not silently modify application behavior.

When asked to implement, deliver a complete, tested solution within the agreed scope.

## 17. Current Development State

Stages 1–5 have been implemented at their documented scopes.

The current architecture includes a legacy production arranger and newer MIDI composition components.

The hybrid Session scheduler is not yet fully integrated into the live production workflow.

The MIDI Project interface supports editable piano-roll composition and native single-clip preview.

Stage 6 is planned for VST3 and macOS Audio Unit hosting.

Before Stage 6, perform an independent engineering and UI/UX audit and resolve any confirmed blocking issues.

Refer to the engineering handoff for detailed implementation status.

**Important:** This section is a historical handoff snapshot, not a guarantee of the repository's future state.

## 18. Final Principle

Build Keys as a real musical instrument, not merely as a feature demonstration.

A feature is successful when it is correct, reliable, performant, maintainable, and genuinely usable by musicians.

Preserve working functionality, verify claims, and prioritize engineering quality over implementation speed.
