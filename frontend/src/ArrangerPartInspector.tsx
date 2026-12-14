import { memo, useEffect, useRef, useState } from 'react';
import { arrangerParts } from './compositionBridge';
import type { ArrangerPartState } from './compositionBridge';
import type { PartDestination } from './CompositionView';
import { removalAction, selectedRow } from './arrangerSelection';

const roots = ['C', 'C♯', 'D', 'E♭', 'E', 'F', 'F♯', 'G', 'A♭', 'A', 'B♭', 'B'];
const readiness: Record<string, string> = {
  pending: 'Loading', ready: 'Ready', unavailable: 'Missing', incompatible: 'Incompatible',
  failed: 'Failed', bypassed: 'Bypassed',
};

export const ArrangerPartInspector = memo(function ArrangerPartInspector({ section, label, playing, recording, styleRevision, styleEpoch, replace, selected, onSelect }: {
  section: number; label: string; playing: boolean; recording: boolean; styleRevision: number; styleEpoch: number;
  replace: (destination: PartDestination) => void;
  selected?: number; onSelect: (id: number | undefined) => void;
}) {
  const [snapshot, setSnapshot] = useState<{ revision: number; state: ArrangerPartState }>();
  const state = snapshot?.revision === styleRevision && snapshot.state.styleEpoch === styleEpoch ? snapshot.state : undefined;
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const request = useRef(0);
  const structural = playing || recording || busy;
  useEffect(() => {
    const update = () => {
      const sequence = ++request.current;
      void arrangerParts(section).then(next => {
        if (request.current === sequence) setSnapshot(old =>
          old?.revision === styleRevision && JSON.stringify(next) === JSON.stringify(old.state)
            ? old : { revision: styleRevision, state: next });
      }).catch(reason => {
        if (request.current !== sequence) return;
        setSnapshot(undefined);
        setError(String(reason.message ?? reason));
      });
    };
    if (!busy) update();
    const timer = !busy && (Boolean(state?.pending) || playing)
      ? window.setInterval(update, 900) : undefined;
    return () => { ++request.current; window.clearInterval(timer); };
  }, [section, styleRevision, styleEpoch, playing, busy, Boolean(state?.pending)]);

  async function change(action: string, id?: number, field?: string, value?: number | boolean) {
    if (!state || busy) return;
    ++request.current;
    setBusy(true);
    setError('');
    try {
      const next = await arrangerParts(section, action, state.styleGeneration, id, field, value);
      setSnapshot({ revision: styleRevision, state: next });
    } catch (reason) {
      setSnapshot(undefined);
      setError(String((reason as Error).message ?? reason));
    } finally {
      setBusy(false);
    }
  }

  if (!state) return error ? <p role="alert">{error}</p> : <p role="status">Refreshing section parts…</p>;
  const part = selectedRow(state.rows, selected);
  const removal = part && removalAction(part);
  const slot = state.parts?.find(item => item.id === part?.id);
  const ready = slot ? readiness[slot.state] ?? slot.state : 'Legacy playback';
  return <section className="inspector-section part-inspector" aria-label={label + ' parts'}>
    <h3>{label} Parts</h3>
    {!state.capable && <p>Launch with <code>--arranger-parts</code> to hear added parts.</p>}
    {state.capable && <button disabled={structural} onClick={() => void change(state.enabled ? 'legacy' : 'enable')}>
      {state.enabled ? 'Play built-ins only' : 'Enable enhanced playback'}
    </button>}
    {state.pending ? <p role="status">Loading {state.pending} instrument{state.pending === 1 ? '' : 's'}. Wait or play built-ins only.</p> : null}
    <label>Part
      <select value={part?.id ?? ''} onChange={event => onSelect(event.target.value ? Number(event.target.value) : undefined)}>
        <option value="">Select a part</option>
        {state.rows.map(row => <option key={row.id} value={row.id}>{row.name}
          {row.removable && row.legacyLane !== undefined ? ' · ' + (row.legacyLane === 0 ? 'Drums lane' : 'Bass lane') : ''}
        </option>)}
      </select>
    </label>
    {part && <div key={part.id} className="part-controls">
      <p>{part.instrument}{part.hosted ? ' · ' + ready : ''}</p>
      {slot?.error && <p>{slot.error}</p>}
      <div className="part-mix">
        <label>Gain
          <input key={'gain' + part.gain} type="number" min={0} max={16} step={0.05} defaultValue={part.gain}
            disabled={recording || busy} onBlur={event => {
              const value = event.target.valueAsNumber;
              if (Number.isFinite(value) && value !== part.gain) void change('mix', part.id, 'gain', value);
            }} onKeyDown={event => { if (event.key === 'Enter') event.currentTarget.blur(); }} />
        </label>
        <label>Pan
          <input key={'pan' + part.pan} type="number" min={-1} max={1} step={0.05} defaultValue={part.pan}
            disabled={recording || busy} onBlur={event => {
              const value = event.target.valueAsNumber;
              if (Number.isFinite(value) && value !== part.pan) void change('mix', part.id, 'pan', value);
            }} onKeyDown={event => { if (event.key === 'Enter') event.currentTarget.blur(); }} />
        </label>
        <button disabled={recording || busy} aria-pressed={part.mute} onClick={() => void change('mix', part.id, 'mute', !part.mute)}>Mute</button>
        <button disabled={recording || busy} aria-pressed={part.solo} onClick={() => void change('mix', part.id, 'solo', !part.solo)}>Solo</button>
      </div>
      {part.removable && <>
        <label>Playback
          <select disabled={structural} value={part.repeat ? 'repeat' : 'once'}
            onChange={event => void change('policy', part.id, 'repeat', event.target.value === 'repeat')}>
            <option value="once">One-shot</option><option value="repeat">Repeat within section</option>
          </select>
        </label>
        <label className="part-check"><input type="checkbox" checked={part.chordFollow} disabled={structural}
          onChange={event => void change('policy', part.id, 'chordFollow', event.target.checked)} /> Follow chord root</label>
        {part.chordFollow && <label>Source root
          <select value={part.sourceRoot} disabled={structural}
            onChange={event => void change('policy', part.id, 'sourceRoot', Number(event.target.value))}>
            {roots.map((root, index) => <option key={root} value={index}>{root}</option>)}
          </select>
        </label>}
      </>}
      {part.hosted && slot?.state === 'ready' &&
        <button disabled={busy} onClick={() => void change('editor', part.id)}>Open Plugin Editor</button>}
      {part.hosted && slot && ['unavailable', 'failed', 'incompatible'].includes(slot.state) &&
        <button disabled={structural} onClick={() => void change('retry', part.id)}>Retry Instrument</button>}
      <button disabled={structural} onClick={() => replace({ section, id: part.id, generation: state.styleGeneration })}>Replace Part</button>
      {removal && <button disabled={structural} onClick={() => void change(removal.command, part.id)}>{removal.label}</button>}
    </div>}
    <div className="part-mix">
      <button disabled={structural || !state.canUndo} onClick={() => void change('undo')}>Undo</button>
      <button disabled={structural || !state.canRedo} onClick={() => void change('redo')}>Redo</button>
    </div>
    {error && <p role="alert">{error}</p>}
  </section>;
});
