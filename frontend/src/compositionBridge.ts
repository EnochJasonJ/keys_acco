import { getNativeFunction } from '@juce-native';

export type MidiNote = readonly [id: number, tick: number, length: number, channel: number, pitch: number, velocity: number];
export type ClipTarget = { id: number; content: number; revision: number };
export type MidiClip = ClipTarget & { length: number; offset: number; playLength: number; notes: MidiNote[] };
export type CompositionState = {
  version: 1; epoch: number; revision: number; title: string; dirty: boolean; busy: boolean; fileError: string;
  tracks: { id: number; name: string; instrument: string }[];
  clips: { id: number; placement: number; start: number; name: string; linked: boolean }[];
  pendingInstruments?: number;
  hostedInstrument?: { loading: boolean; ready: boolean; generation: number;
    status?: 'restoring' | 'loading' | 'missing' | 'failed' | 'ready' | 'bypassed' | 'pending' | 'none'; error: string; name: string; vendor: string;
    format: string; bypass: boolean; fallback: string };
  track: number; placement?: number; clip: MidiClip | null; clipboard: boolean; canUndo: boolean; canRedo: boolean; playing: boolean;
};
export type Action =
  | { action: 'get' | 'save' | 'saveAs' | 'link' | 'undo' | 'redo' | 'play' | 'stop' }
  | { action: 'new' | 'open'; discard?: boolean }
  | { action: 'track'; instrument: 'bass' | 'drums'; name?: string }
  | { action: 'track'; instrument: 'plugin'; format: string; identifier: string }
  | { action: 'clip'; bars: number; name?: string }
  | { action: 'select'; track: number; clip?: number; placement?: number }
  | { action: 'insert'; tick: number; length: number; pitch: number; velocity: number }
  | { action: 'adjust'; ids: number[]; start: number; end: number; pitch: number; velocity?: number }
  | { action: 'copy' | 'cut' | 'delete' | 'duplicate'; ids: number[]; grid?: number }
  | { action: 'quantize'; ids: number[]; grid: number; strength?: number; swing?: number }
  | { action: 'paste'; tick: number }
  | { action: 'independent' }
  | { action: 'instrumentEditor' | 'retryInstrument'; track: number; generation: number }
  | { action: 'loadInstrument'; track: number; generation: number; format: string; identifier: string }
  | { action: 'instrumentBypass'; track: number; generation: number; bypass: boolean };

const native = getNativeFunction('keysRequest');
const stateEvent = 'keys.composition.v1';
const playerEvent = 'keys.composition.play.v1';

function isState(value: unknown): value is CompositionState {
  if (typeof value !== 'object' || value === null) return false;
  const state = value as Partial<CompositionState>;
  return state.version === 1 && Number.isInteger(state.epoch) && Number.isInteger(state.revision)
    && typeof state.title === 'string' && Array.isArray(state.tracks) && Array.isArray(state.clips)
    && (state.clip == null || (Number.isInteger(state.clip.revision) && Array.isArray(state.clip.notes)));
}

export async function compositionRequest(action: Action, epoch?: number, target?: ClipTarget) {
  const result = await native(1, { type: 'composition', version: 1, ...action, epoch, target }) as
    { ok: boolean; error: string; conflict: boolean; state: unknown } | undefined;
  if (!result || !isState(result.state)) throw new Error('Keys returned an invalid project state');
  return { ...result, state: result.state as CompositionState };
}

export function subscribeComposition(listener: (state: CompositionState) => void) {
  const backend = window.__JUCE__?.backend;
  if (!backend) return () => {};
  const token = backend.addEventListener(stateEvent, value => { if (isState(value)) listener(value); });
  return () => backend.removeEventListener(token);
}

export function subscribePlayhead(listener: (playing: boolean, tick: number) => void) {
  const backend = window.__JUCE__?.backend;
  if (!backend) return () => {};
  const token = backend.addEventListener(playerEvent, value => {
    const event = value as { version?: number; playing?: boolean; tick?: number } | null;
    if (event?.version === 1 && typeof event.playing === 'boolean' && typeof event.tick === 'number')
      listener(event.playing, event.tick);
  });
  return () => backend.removeEventListener(token);
}

export type AssignmentStatus = {
  generation: number; style: string; canUndo: boolean; canRedo: boolean; message: string;
  first?: number; last?: number; clipTicks?: number; sectionTicks?: number;
  instrument?: string; compatibility?: string; parts?: ArrangerPart[]; sourceRevision?: number;
};

export async function arrangerAssignment(
  action: 'Status' | 'Inspect' | 'Commit' | 'Undo' | 'Redo', epoch: number, target?: ClipTarget,
  section = 0, generation?: number, sourceTrack?: number, sound?: string, replacePart?: number, sourceRevision?: number,
) {
  const result = await native(1, { type: 'composition', version: 1, action: `styleAssignment${action}`,
    epoch, target, section, generation, sourceTrack, sound, replacePart, sourceRevision, confirmed: action === 'Commit' }) as
    ({ok: boolean; error?: string} & Partial<AssignmentStatus>) | undefined;
  if (!result?.ok) throw new Error(result?.error || 'Keys could not change the arranger assignment');
  if (typeof result.generation !== 'number') throw new Error('Keys returned invalid assignment status');
  return result as AssignmentStatus;
}

export type ArrangerPart = {
  id: number; name: string; instrument: string; hosted: boolean; removable: boolean;
  legacyLane?: 0 | 1;
  gain: number; pan: number; mute: boolean; solo: boolean; repeat: boolean;
  chordFollow: boolean; sourceRoot: number;
};
export type ArrangerPartState = {
  capable?: boolean; enabled?: boolean; attached?: boolean; pending?: number;
  styleGeneration: number; styleEpoch: number; rows: ArrangerPart[]; canUndo: boolean; canRedo: boolean;
  parts?: { id: number; state: string; error: string }[];
};
export async function arrangerParts(section: number, action = 'status', styleGeneration?: number,
  id?: number, field?: string, value?: number | boolean) {
  const result = await native(1, { type: 'arrangerParts', action, section, styleGeneration, id, field, value }) as
    { ok: boolean; error?: string; state?: ArrangerPartState } | undefined;
  if (!result?.ok || !result.state || !Array.isArray(result.state.rows))
    throw new Error(result?.error || 'Keys could not update arranger parts');
  return result.state;
}
