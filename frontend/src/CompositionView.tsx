import { useEffect, useRef, useState } from 'react';
import { arrangerAssignment, compositionRequest, subscribeComposition, subscribePlayhead } from './compositionBridge';
import type { AssignmentStatus, Action, ClipTarget, CompositionState } from './compositionBridge';
import { PianoEditor } from './PianoEditor';
import { Icon } from './Icon';
import { PluginBrowser } from './PluginBrowser';
import './composition.css';

const arrangerSections = ['Main A', 'Main B', 'Intro', 'Fill', 'Ending', 'Main C', 'Break'];
const sectionOrder = [0, 1, 5, 2, 3, 6, 4];
const grids = [960, 480, 240, 120, 60];
const clipBars = [1, 2, 4, 8, 16];
const shortcut = (target: EventTarget | null) => target instanceof Element && target.closest('input, select, textarea, [contenteditable]');

export type PartDestination = { section: number; id: number; generation: number };

export function CompositionView({ close, destination }: { close: () => void; destination?: PartDestination }) {
  const [state, setState] = useState<CompositionState>();
  const [error, setError] = useState('');
  const [tool, setTool] = useState<'pointer' | 'pencil'>('pencil');
  const [snap, setSnap] = useState(true);
  const [grid, setGrid] = useState(240);
  const [zoom, setZoom] = useState(0.12);
  const [selected, setSelected] = useState(new Set<number>());
  const [bars, setBars] = useState(2);
  const [pickingInstrument, setPickingInstrument] = useState<'create' | 'replace' | null>(null);
  const [playing, setPlaying] = useState(false);
  const [discard, setDiscard] = useState<'new' | 'open'>();
  const [submitting, setSubmitting] = useState(false);
  const sent = useRef(false);
  const cursor = useRef(0);
  const current = useRef<CompositionState | undefined>(undefined);
  const live = useRef(true);
  const quantizeDialog = useRef<HTMLDialogElement>(null);
  const quantizeSelection = useRef<{ target: ClipTarget; ids: number[]; grid: number }>(null);

  const [assignment, setAssignment] = useState<AssignmentStatus>();
  const [assignmentPending, setAssignmentPending] = useState(false);
  const [offered, setOffered] = useState<{ status: AssignmentStatus; epoch: number; target: ClipTarget; section: number }>();
  const [section, setSection] = useState(destination?.section ?? 0);
  const [replace, setReplace] = useState(destination !== undefined);
  const [replacePart, setReplacePart] = useState(destination?.id);
  const [sound, setSound] = useState('');
  const [configuring, setConfiguring] = useState(false);
  const [reviewError, setReviewError] = useState('');
  const assignmentDialog = useRef<HTMLDialogElement>(null);
  const assignButton = useRef<HTMLButtonElement>(null);
  const assignmentBusy = useRef(false);
  const restoreAssignmentFocus = useRef(false);

  useEffect(() => {
    if (state?.epoch === undefined) return;
    let active = true;
    void arrangerAssignment('Status', state.epoch).then(status => {
      if (active) setAssignment(status);
    }).catch(() => {});
    return () => { active = false; };
  }, [state?.epoch]);

  useEffect(() => {
    if (configuring && !assignmentDialog.current?.open) assignmentDialog.current?.showModal();
  }, [configuring]);

  useEffect(() => {
    if (!configuring && !assignmentPending && restoreAssignmentFocus.current) {
      restoreAssignmentFocus.current = false;
      assignButton.current?.focus();
    }
  }, [configuring, assignmentPending]);

  function closeAssignment() {
    restoreAssignmentFocus.current = true;
    setOffered(undefined);
    setConfiguring(false);
    setReviewError('');
  }

  async function changeAssignment(action: 'Inspect' | 'Commit' | 'Undo' | 'Redo') {
    const project = current.current;
    if (!project || assignmentBusy.current || sent.current) return;
    const source = action === 'Commit' ? offered?.target : project.clip;
    if ((action === 'Inspect' || action === 'Commit') && !source) return;
    const target = source ? { id: source.id, content: source.content, revision: source.revision } : undefined;
    assignmentBusy.current = true;
    setAssignmentPending(true);
    setError('');
    setReviewError('');
    try {
      const status = await arrangerAssignment(action, offered?.epoch ?? project.epoch, target,
        section, offered?.status.generation ?? assignment?.generation, project.track, sound || undefined,
        replace ? replacePart : undefined, offered?.status.sourceRevision);
      if (!live.current) return;
      setAssignment(status);
      if (action === 'Inspect' && target) {
        if (destination && status.generation !== destination.generation) setReplacePart(undefined);
        setOffered({ status, epoch: project.epoch, target, section });
      }
      if (action === 'Commit') closeAssignment();
    } catch (reason) {
      if (live.current) {
        if (configuring) {
          setOffered(undefined);
          setReviewError(String((reason as Error).message ?? reason));
        } else setError(String((reason as Error).message ?? reason));
      }
    } finally {
      assignmentBusy.current = false;
      if (live.current) setAssignmentPending(false);
    }
  }

  function receive(next: CompositionState) {
    if (!live.current || (current.current && next.revision <= current.current.revision)) return;
    const switched = next.epoch !== current.current?.epoch || next.clip?.id !== current.current?.clip?.id;
    current.current = next;
    setState(next);
    setPlaying(next.playing);
    if (switched) {
      quantizeDialog.current?.close();
      setSelected(new Set());
      cursor.current = 0;
    }
    else {
      const existing = new Set(next.clip?.notes.map(note => note[0]));
      setSelected(previous => new Set([...previous].filter(id => existing.has(id))));
    }
  }

  useEffect(() => {
    live.current = true;
    const unsubscribe = subscribeComposition(receive);
    const stopWatching = subscribePlayhead(setPlaying);
    void compositionRequest({ action: 'get' }).then(result => receive(result.state))
      .catch(reason => { if (live.current) setError(String(reason.message ?? reason)); });
    return () => { live.current = false; unsubscribe(); stopWatching(); };
  }, []);

  async function send(action: Action, expected?: ClipTarget) {
    if (sent.current && action.action !== 'stop') return;
    const project = current.current;
    if (!project) return;
    const clip = expected ?? project.clip;
    const target = clip ? { id: clip.id, content: clip.content, revision: clip.revision } : undefined;
    sent.current = true;
    setSubmitting(true);
    setError('');
    try {
      const result = await compositionRequest(action, project.epoch, target);
      if (!live.current) return;
      receive(result.state);
      if (!result.ok) setError(result.error || 'Keys could not apply the change');
    } catch (reason) {
      if (live.current) setError(String((reason as Error).message ?? reason));
    } finally {
      sent.current = false;
      if (live.current) setSubmitting(false);
    }
  }

  const clip = state?.clip;
  const ids = [...selected];
  const disabled = !state || state.busy || submitting || assignmentPending;
  const noteDisabled = disabled || !clip || ids.length === 0;
  const launch = () => void send({ action: playing ? 'stop' : 'play' });
  const ask = (action: 'new' | 'open') => state?.dirty ? setDiscard(action) : void send({ action });

  useEffect(() => {
    function onKey(event: KeyboardEvent) {
      if (pickingInstrument || offered || quantizeDialog.current?.open
        || event.defaultPrevented || event.isComposing || shortcut(event.target)) return;
      const meta = event.metaKey || event.ctrlKey;
      const key = event.key.toLowerCase();
      let action: Action | undefined;
      if (meta && key === 's') action = { action: event.shiftKey ? 'saveAs' : 'save' };
      else if (meta && key === 'z') action = { action: event.shiftKey ? 'redo' : 'undo' };
      else if (meta && key === 'y') action = { action: 'redo' };
      else if (clip && meta && key === 'a') setSelected(new Set(clip.notes.map(note => note[0])));
      else if (clip && meta && key === 'v') action = { action: 'paste', tick: cursor.current };
      else if (clip && ids.length && meta && key === 'c') action = { action: 'copy', ids };
      else if (clip && ids.length && meta && key === 'x') action = { action: 'cut', ids };
      else if (clip && ids.length && meta && key === 'd') action = { action: 'duplicate', ids, grid: snap ? grid : 1 };
      else if (clip && ids.length && !meta && (key === 'delete' || key === 'backspace')) action = { action: 'delete', ids };
      else if (clip && ids.length && !meta && key === 'q') action = { action: 'quantize', ids, grid };
      else if (!meta && key === 'v') setTool('pointer');
      else if (!meta && key === 'p') setTool('pencil');
      else if (!meta && key === 'g') setSnap(!snap);
      else if (!meta && key === 'escape') setSelected(new Set());
      else if (clip && key === ' ' && !event.repeat) action = { action: playing ? 'stop' : 'play' };
      else return;
      event.preventDefault();
      if (action) void send(action);
    }
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  });

  const hosted = state?.hostedInstrument;
  if (pickingInstrument && state) return <PluginBrowser close={() => setPickingInstrument(null)}
    selectBuiltIn={pickingInstrument === 'create' ? instrument => {
      setPickingInstrument(null);
      void send({ action: 'track', instrument });
    } : undefined}
    selectInstrument={plugin => {
      setPickingInstrument(null);
      if (pickingInstrument === 'create')
        void send({ action: 'track', instrument: 'plugin', format: plugin.format, identifier: plugin.id });
      else
        void send({ action: 'loadInstrument', track: state.track, generation: hosted?.generation ?? 0, format: plugin.format, identifier: plugin.id });
    }} />;

  return <main className="composition">
    <header className="comp-top">
      <button onClick={() => { void send({ action: 'stop' }); close(); }}>Live Arranger</button>
      <div className="comp-group">
        <button onClick={() => ask('new')} disabled={disabled}>New</button>
        <button onClick={() => ask('open')} disabled={disabled}><Icon name="folder" /> Open</button>
        <button onClick={() => void send({ action: 'save' })} disabled={disabled} title="Save (⌘S)"><Icon name="save" /> Save</button>
        <button onClick={() => void send({ action: 'saveAs' })} disabled={disabled}>Save As</button>
      </div>
      <h2>{state?.title ?? 'MIDI project'}{state?.dirty && <span title="Unsaved changes"> *</span>}</h2>
      <button className="comp-playing" aria-pressed={playing} disabled={!clip || (disabled && !playing)} onClick={launch}>
        <Icon name={playing ? 'stop' : 'play'} /> {playing ? 'Stop preview' : 'Play clip'}
      </button>
    </header>
    {discard && <div className="comp-notice" role="alert">
      <span>This project has unsaved changes.</span>
      <button onClick={() => setDiscard(undefined)}>Keep editing</button>
      <button onClick={() => { const action = discard; setDiscard(undefined); void send({ action, discard: true }); }}>Discard changes</button>
    </div>}
    {(error || state?.fileError) && <p className="comp-notice" role="alert">{error || state?.fileError}</p>}
    {destination && !assignment?.message && <p className="comp-notice">Select a clip to replace a part in {arrangerSections[destination.section]}.</p>}
    {assignment?.message && <p className="comp-notice" role="status">{assignment.message}</p>}
    {configuring && <dialog ref={assignmentDialog} className="comp-assignment-dialog"
      aria-labelledby="assignment-title" onCancel={event => { event.preventDefault(); if (!assignmentPending) closeAssignment(); }}>
      <h3 id="assignment-title">Assign to Arranger</h3>
      <label>Section
        <select autoFocus value={section} disabled={assignmentPending} onChange={event => {
          setSection(Number(event.target.value)); setReplacePart(undefined); setOffered(undefined);
        }}>
          {sectionOrder.map(index => <option key={index} value={index}>{arrangerSections[index]}</option>)}
        </select>
      </label>
      <label>Instrument
        <select value={sound} disabled={assignmentPending} onChange={event => {
          setSound(event.target.value); setOffered(undefined);
        }}>
          <option value="">Use track instrument</option>
          <option value="drums">Built-in Drums</option>
          <option value="bass">Built-in Bass</option>
        </select>
      </label>
      <label>Operation
        <select disabled={assignmentPending} value={replace ? 'replace' : 'add'}
          onChange={event => { setReplace(event.target.value === 'replace'); setReplacePart(undefined); }}>
          <option value="add">Add Part</option><option value="replace">Replace Part</option>
        </select>
      </label>
      {offered && <>
        <p>{offered.status.style} · {offered.status.instrument}</p>
        <p>{(offered.status.clipTicks ?? 0) / 3840} bars of MIDI · {(offered.status.sectionTicks ?? 0) / 3840} bars in {arrangerSections[section]}.</p>
        {(offered.status.clipTicks ?? 0) > (offered.status.sectionTicks ?? 0) &&
          <p role="status">Playback truncates at the section boundary. The style retains the full clip.</p>}
        <p>{offered.status.compatibility} Plays once per section pass at the written pitches.</p>
        {replace && <label>Part to replace
          <select value={replacePart ?? ''} disabled={assignmentPending} onChange={event => setReplacePart(Number(event.target.value) || undefined)}>
            <option value="">Choose a destination part</option>
            {offered.status.parts?.map(part => <option key={part.id} value={part.id}>{part.name} · {part.instrument}</option>)}
          </select>
        </label>}
      </>}
      {reviewError && <p role="alert">{reviewError}</p>}
      <div className="comp-group">
        <button disabled={assignmentPending} onClick={closeAssignment}>Cancel</button>
        {!offered ? <button disabled={assignmentPending} onClick={() => void changeAssignment('Inspect')}>Review assignment</button>
          : <button disabled={assignmentPending || (replace && !offered.status.parts?.some(part => part.id === replacePart))}
            onClick={() => void changeAssignment('Commit')}>{replace ? 'Confirm replacement' : 'Add Part'}</button>}
      </div>
    </dialog>}
    <dialog ref={quantizeDialog} className="comp-quantize-dialog" aria-labelledby="quantize-title">
      <form key={state?.epoch} onSubmit={event => {
        event.preventDefault();
        const selection = quantizeSelection.current;
        if (!selection || noteDisabled) return;
        const values = new FormData(event.currentTarget);
        quantizeDialog.current?.close();
        void send({
          action: 'quantize', ids: selection.ids, grid: selection.grid,
          strength: Number(values.get('strength')), swing: Number(values.get('swing'))
        }, selection.target);
      }}>
        <h3 id="quantize-title">Quantize selected notes</h3>
        <label>Strength (%) <input name="strength" type="number" min="0" max="100" step="1" defaultValue="100" required /></label>
        <label>Swing (%) <input name="swing" type="number" min="0" max="100" step="1" defaultValue="0" required /></label>
        <div className="comp-group">
          <button type="button" onClick={() => quantizeDialog.current?.close()}>Cancel</button>
          <button type="submit" disabled={noteDisabled}>Apply</button>
        </div>
      </form>
    </dialog>
    <div className="comp-workspace">
      <aside className="comp-sidebar">
        <h3>Tracks</h3>
        <div className="comp-add">
          <button disabled={disabled} onClick={() => setPickingInstrument('create')}>
            <Icon name="plus" /> Instrument Track
          </button>
        </div>
        <div className="comp-list">
          {state?.tracks.map(track => <button key={track.id} aria-pressed={track.id === state.track} disabled={disabled}
            onClick={() => void send({ action: 'select', track: track.id })}>
            <Icon name={track.instrument === 'Drums' ? 'drums' : 'bass'} /> <span>{track.name}</span>
          </button>)}
        </div>
        {Boolean(state?.pendingInstruments) && <p role="status">Pending instrument loads: {state?.pendingInstruments}</p>}
        {hosted && !!state?.track && <div className="comp-clip-links">
          <button disabled={disabled || playing || hosted.loading} onClick={() => setPickingInstrument('replace')}>Instrument</button>
          {hosted.loading && <span role="status">{hosted.status === 'restoring' ? 'Restoring instrument…' : 'Loading instrument…'}</span>}
          {hosted.name && <span>{hosted.name} · {hosted.format}{hosted.status === 'ready' && !hosted.bypass ? ' · Ready' : ''}</span>}
          {hosted.error && <span role="alert">
            {hosted.status === 'failed' ? 'Instrument failed to load. ' : ''}{hosted.error}
          </span>}
          {hosted.ready && <button disabled={disabled || hosted.loading}
            onClick={() => void send({ action: 'instrumentEditor', track: state.track, generation: hosted.generation })}>Open editor</button>}
          {hosted.name && !hosted.loading && <button disabled={disabled || playing}
            onClick={() => void send({ action: 'instrumentBypass', track: state.track, generation: hosted.generation, bypass: !hosted.bypass })}>
            {hosted.bypass ? 'Use hosted instrument' : `Use built-in ${hosted.fallback}`}
          </button>}
          {hosted.name && !hosted.bypass && !hosted.loading && !hosted.ready &&
            <button disabled={disabled || playing} onClick={() => void send({
              action: 'retryInstrument', track: state.track, generation: hosted.generation
            })}>Retry instrument</button>}
          {hosted.name && !hosted.loading && (!hosted.ready || hosted.bypass) && <span role="status">
            Preview uses built-in {hosted.fallback}
          </span>}
        </div>}
        <h3>Clips</h3>
        <div className="comp-add">
          <select aria-label="Clip length" value={bars} onChange={event => setBars(Number(event.target.value))}>
            {clipBars.map(value => <option key={value} value={value}>{value} {value === 1 ? 'bar' : 'bars'}</option>)}
          </select>
          <button disabled={disabled || !state?.track} onClick={() => void send({ action: 'clip', bars })}><Icon name="plus" /> Clip</button>
        </div>
        <div className="comp-list">
          {state?.clips.map(entry => <button key={entry.placement} aria-pressed={state.placement ? entry.placement === state.placement : entry.id === clip?.id} disabled={disabled}
            onClick={() => void send({ action: 'select', track: state.track, clip: entry.id, placement: entry.placement })}>
            <span>{entry.name}</span><small>{entry.linked ? 'Linked · ' : ''}Bar {Math.floor(entry.start / 3840) + 1}</small>
          </button>)}
        </div>
        {clip && <div className="comp-clip-links">
          <button onClick={() => void send({ action: 'link' })} disabled={disabled}>Add linked copy</button>
          {state?.clips.some(item => item.id === clip.id && item.linked) &&
            <button onClick={() => void send({ action: 'independent' })} disabled={disabled}>Make independent</button>}
          <button ref={assignButton} disabled={disabled} onClick={() => {
            setReplace(destination !== undefined); setReplacePart(destination?.id);
            setSection(destination?.section ?? 0); setSound(''); setConfiguring(true);
          }}>Assign to Arranger</button>
        </div>}
        {(assignment?.canUndo || assignment?.canRedo) && <div className="comp-clip-links">
          <button disabled={disabled || !assignment.canUndo} onClick={() => void changeAssignment('Undo')}>Undo assignment</button>
          <button disabled={disabled || !assignment.canRedo} onClick={() => void changeAssignment('Redo')}>Redo assignment</button>
        </div>}
      </aside>
      <section className="comp-editor" aria-label="Editable piano roll">
        <div className="comp-tools">
          <div className="comp-group">
            <button aria-pressed={tool === 'pointer'} onClick={() => setTool('pointer')} title="Pointer (V)"><Icon name="pointer" /> Pointer</button>
            <button aria-pressed={tool === 'pencil'} onClick={() => setTool('pencil')} title="Pencil (P)"><Icon name="pencil" /> Pencil</button>
          </div>
          <div className="comp-group">
            <button disabled={disabled || !state?.canUndo} onClick={() => void send({ action: 'undo' })}>Undo</button>
            <button disabled={disabled || !state?.canRedo} onClick={() => void send({ action: 'redo' })}>Redo</button>
          </div>
          <div className="comp-group">
            {(['copy', 'cut', 'paste', 'duplicate', 'delete'] as const).map(action => <button key={action}
              disabled={action === 'paste' ? disabled || !clip || !state?.clipboard : noteDisabled}
              onClick={() => void send(action === 'paste' ? { action, tick: cursor.current } : { action, ids, grid: snap ? grid : 1 })}>
              {action[0].toUpperCase() + action.slice(1)}
            </button>)}
          </div>
          <div className="comp-group">
            <button aria-pressed={snap} onClick={() => setSnap(!snap)} title="Snap to grid (G)">Snap</button>
            <select aria-label="Grid resolution" value={grid} onChange={event => setGrid(Number(event.target.value))}>
              {grids.map(value => <option key={value} value={value}>1/{3840 / value}</option>)}
            </select>
            <button disabled={noteDisabled} title="Quantize (Q)" onClick={() => void send({ action: 'quantize', ids, grid })}>Quantize</button>
            <button disabled={noteDisabled} aria-haspopup="dialog" onClick={() => {
              if (!clip) return;
              quantizeSelection.current = { target: { id: clip.id, content: clip.content, revision: clip.revision }, ids, grid };
              quantizeDialog.current?.showModal();
            }}>Quantize options</button>
          </div>
          <label className="comp-zoom"><Icon name="zoomIn" /> <input aria-label="Horizontal zoom" type="range" min=".025" max=".4"
            step=".005" value={zoom} onChange={event => setZoom(Number(event.target.value))} /></label>
        </div>
        {clip ? <PianoEditor key={`${state?.epoch}:${clip.id}`} clip={clip} pixels={zoom} grid={grid} snap={snap} tool={tool}
          selected={selected} setSelected={setSelected} setCursor={tick => { cursor.current = tick; }}
          submit={(action, target) => void send(action, target)} setPlaying={setPlaying} />
          : <div className="comp-empty">{!state ? 'Opening the MIDI workspace…' :
            state.track ? 'Create or select a MIDI clip to start composing.' : 'Add a MIDI instrument track to start composing.'}</div>}
        <footer className="comp-footer">
          <span>{clip ? `${clip.notes.length} notes · ${ids.length} selected` : 'Piano roll'}</span>
          {clip && <span>{tool === 'pencil' ? 'Click or drag to draw a note' : 'Drag empty space to select notes'}</span>}
        </footer>
      </section>
    </div>
  </main>;
}
