import { getNativeFunction } from '@juce-native';

const version = 1;
const stateEvent = 'keys.transport.v1';
export const sections = ['INTRO', 'MAIN_A', 'MAIN_B', 'MAIN_C', 'FILL', 'BREAK', 'ENDING'] as const;
const commands = [...sections, 'START_STOP', 'TEMPO_UP', 'TEMPO_DOWN'] as const;
export type Section = typeof sections[number];
export type Command = typeof commands[number];

export interface Transport {
  version: 1;
  revision: number;
  playing: boolean;
  recording: boolean;
  countingIn: boolean;
  bpm: number;
  bar: number;
  beat: number;
  active: Section | null;
  selected: Section;
  queued: Section | null;
  error: string;
  shortcuts: Record<Command, number>;
}

type Request =
  | { type: 'getState' }
  | { type: 'command'; command: Command }
  | { type: 'shortcut'; keyCode: number; repeat: boolean }
  | { type: 'getArrangement' }
  | Edit;

function record(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null;
}

function isSection(value: unknown): value is Section {
  return sections.some(section => section === value);
}

function isTransport(value: unknown): value is Transport {
  if (!record(value)) return false;
  const shortcuts = value.shortcuts;
  return value.version === version && Number.isInteger(value.revision)
    && typeof value.playing === 'boolean' && typeof value.recording === 'boolean'
    && typeof value.countingIn === 'boolean' && Number.isInteger(value.bpm)
    && Number.isInteger(value.bar) && Number.isInteger(value.beat)
    && (value.active === null || isSection(value.active)) && isSection(value.selected)
    && (value.queued === null || isSection(value.queued)) && typeof value.error === 'string'
    && record(shortcuts) && commands.every(command => Number.isInteger(shortcuts[command]));
}

const requestNative = getNativeFunction('keysRequest');

async function request(payload: Request) {
  const result = await requestNative(version, payload);
  if (!record(result) || result.ok !== true)
    throw new Error(record(result) && typeof result.error === 'string' ? result.error : 'Invalid reply from Keys');
  return result;
}

export async function initialState(): Promise<Transport> {
  const reply = await request({ type: 'getState' });
  if (!isTransport(reply.state)) throw new Error('Unsupported transport state');
  return reply.state;
}

export function subscribe(listener: (state: Transport) => void) {
  const backend = window.__JUCE__?.backend;
  if (!backend) throw new Error('Open this view from Keys');
  const token = backend.addEventListener(stateEvent, payload => {
    if (isTransport(payload)) listener(payload);
  });
  return () => backend.removeEventListener(token);
}

export const sendCommand = (command: Command) => request({ type: 'command', command });
export const sendShortcut = (keyCode: number, repeat: boolean) => request({ type: 'shortcut', keyCode, repeat });

export type Track = 0 | 1;
export type Range = readonly [number, number];
export type Note = readonly [Track, number, number, number, number];
export interface StyleBar {
  kick: number;
  snare: number;
  hat: number;
  bass: number;
  recordedTracks: number;
}
export type TimelinePart = { id: number; section: Section; name: string; instrument: string; length: number; repeat: boolean };

export interface Project {
  revision: number;
  style: {
    version: 2;
    bars: StyleBar[];
    notes: Note[];
    parts: TimelinePart[];
    legacyIds: Record<Section, readonly [number, number]>;
    styleEpoch: number;
    sections: Record<SectionLabel, Range>;
  };
}
export const sectionLabels = {
  INTRO: 'Intro', MAIN_A: 'Main A', MAIN_B: 'Main B', MAIN_C: 'Main C',
  FILL: 'Fill', BREAK: 'Break', ENDING: 'Ending',
} as const;
type SectionLabel = typeof sectionLabels[Section];
export interface Editor {
  revision: number;
  first: number;
  last: number;
  track: Track;
  section: Section;
  dirty: boolean;
  hasMidi: boolean;
  name: string;
  recordStatus: string;
  fileStatus: string;
}

export type Edit =
  | { type: 'selectRange'; first: number; last: number }
  | { type: 'armTrack'; track: Track }
  | { type: 'selectSection'; section: Section; showRange?: boolean }
  | { type: 'assignRange' | 'addBar' | 'openStyle' | 'saveStyle' | 'saveStyleAs' | 'record' };

function isProject(value: unknown): value is Project {
  if (!record(value) || !Number.isInteger(value.revision) || !record(value.style)) return false;
  const { version: schema, bars, notes, parts, legacyIds, styleEpoch, sections: ranges } = value.style;
  return schema === 2 && Array.isArray(bars) && bars.length >= 1 && bars.length <= 64
    && bars.every(bar => record(bar) && ['kick', 'snare', 'hat', 'bass', 'recordedTracks']
      .every(key => Number.isInteger(bar[key])))
    && Array.isArray(notes) && notes.every(note => Array.isArray(note) && note.length === 5 && note.every(Number.isInteger))
    && Number.isSafeInteger(styleEpoch) && record(legacyIds) && sections.every(section => {
      const ids = legacyIds[section];
      return Array.isArray(ids) && ids.length === 2 && ids.every(Number.isSafeInteger);
    })
    && Array.isArray(parts) && parts.every(part => record(part)
      && Number.isInteger(part.id) && isSection(part.section) && typeof part.name === 'string'
      && typeof part.instrument === 'string'
      && typeof part.length === 'number' && Number.isInteger(part.length) && part.length > 0
      && typeof part.repeat === 'boolean')
    && record(ranges) && Object.values(sectionLabels).every(label => {
      const range = ranges[label];
      return Array.isArray(range) && range.length === 2 && range.every(Number.isInteger);
    });
}

function isEditor(value: unknown): value is Editor {
  return record(value) && Number.isInteger(value.revision) && Number.isInteger(value.first)
    && Number.isInteger(value.last) && (value.track === 0 || value.track === 1) && isSection(value.section)
    && typeof value.dirty === 'boolean' && typeof value.hasMidi === 'boolean' && typeof value.name === 'string'
    && typeof value.recordStatus === 'string' && typeof value.fileStatus === 'string';
}

export async function initialArrangement() {
  const reply = await request({ type: 'getArrangement' });
  if (!isProject(reply.state) || !isEditor(reply.editor)) throw new Error('Unsupported arrangement state');
  return { project: reply.state, editor: reply.editor };
}

export function subscribeArrangement(project: (state: Project) => void, editor: (state: Editor) => void) {
  const backend = window.__JUCE__?.backend;
  if (!backend) throw new Error('Open this view from Keys');
  const subscriptions = [
    backend.addEventListener('keys.arrangement.v1', value => { if (isProject(value)) project(value); }),
    backend.addEventListener('keys.editor.v1', value => { if (isEditor(value)) editor(value); }),
  ];
  return () => subscriptions.forEach(token => backend.removeEventListener(token));
}

export const editArrangement = (edit: Edit) => request(edit);
