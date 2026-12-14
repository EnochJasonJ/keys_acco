import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type { CSSProperties, PointerEvent as ReactPointerEvent } from 'react';
import { createPortal } from 'react-dom';
import { MidiNoteCanvas } from './MidiNoteCanvas';
import { Icon } from './Icon';
import { ArrangerPartInspector } from './ArrangerPartInspector';
import { barSections, legacyRegions, projectParts, selectedPartId } from './arrangerSelection';
import type { PartSelection } from './arrangerSelection';
import type { PartDestination } from './CompositionView';
import { editArrangement, initialArrangement, sectionLabels, sections, subscribeArrangement } from './bridge';
import type { Edit, Editor, Note, Project, Range, Section, TimelinePart, Track, Transport } from './bridge';

const ticksPerBar = 3840;
const pitchRowHeight = 9;
const trackNames = ['Drums', 'Bass'] as const;
const tracks = [0, 1] as const;
const pitchNames = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];

type Marker = { section: Section; range: Range; row: number };

function arrangeMarkers(style: Project['style']): Marker[] {
  const rows: number[] = [];
  return sections.map(section => ({ section, range: style.sections[sectionLabels[section]] }))
    .sort((a, b) => a.range[0] - b.range[0])
    .map(marker => {
      let row = rows.findIndex(last => last < marker.range[0]);
      if (row < 0) row = rows.length;
      rows[row] = marker.range[1];
      return { ...marker, row };
    });
}

function noteName(pitch: number) {
  return pitchNames[pitch % 12] + (Math.floor(pitch / 12) - 1);
}

export function Arrange({ transport, recordSlot, replace }: { transport: Transport | undefined; recordSlot: HTMLDivElement | null; replace: (destination: PartDestination) => void }) {
  const [project, setProject] = useState<Project>();
  const [editor, setEditor] = useState<Editor>();
  const [issue, setIssue] = useState('');
  const [activePart, setActivePart] = useState<PartSelection>();
  const [inspector, setInspector] = useState(true);
  const [piano, setPiano] = useState(true);
  const [zoom, setZoom] = useState(90);
  const [pitchOffset, setPitchOffset] = useState(0);
  const [preview, setPreview] = useState<Range>();
  const [viewport, setViewport] = useState({ x: 0, width: 720 });
  const scroll = useRef<HTMLDivElement>(null);
  const drag = useRef<{ anchor: number; range: Range; lane?: Track } | undefined>(undefined);

  useEffect(() => {
    let disposed = false;
    const updateProject = (next: Project) => {
      if (!disposed) setProject(previous => !previous || next.revision > previous.revision ? next : previous);
    };
    const updateEditor = (next: Editor) => {
      if (!disposed) setEditor(previous => !previous || next.revision > previous.revision ? next : previous);
    };
    const fail = (reason: unknown) => { if (!disposed) setIssue(String(reason)); };
    let dispose = () => {};
    try {
      dispose = subscribeArrangement(updateProject, updateEditor);
      void initialArrangement().then(({ project: p, editor: e }) => {
        updateProject(p);
        updateEditor(e);
      }, fail);
    } catch (reason) {
      fail(reason);
    }
    return () => { disposed = true; dispose(); };
  }, []);

  const ready = !!project && !!editor;
  const inspectorSection = editor?.section;
  const styleEpoch = project?.style.styleEpoch;
  const selectInspectedPart = useCallback((id: number | undefined) => {
    setActivePart(id !== undefined && inspectorSection && styleEpoch !== undefined
      ? { section: inspectorSection, id, styleEpoch } : undefined);
  }, [inspectorSection, styleEpoch]);

  useEffect(() => {
    const element = scroll.current;
    if (!ready || !element) return;
    const observe = () => setViewport({ x: element.scrollLeft, width: element.clientWidth });
    const observer = new ResizeObserver(observe);
    observer.observe(element);
    observe();
    return () => observer.disconnect();
  }, [ready]);

  const markers = useMemo(() => project ? arrangeMarkers(project.style) : [], [project]);
  const projection = useMemo(() => {
    if (!project || !editor?.section) return;
    const { style } = project;
    const { overrides, added } = projectParts(style);
    const sectionAtBar = barSections(style.bars.length, markers, editor.section);
    return { overrides, added, sectionAtBar, regions: tracks.map(lane => legacyRegions(style, lane, sectionAtBar, overrides)) };
  }, [project, editor?.section, markers]);
  const notes = useMemo(() => {
    const lanes: [Note[], Note[]] = [[], []];
    for (const note of project?.style.notes ?? []) lanes[note[0]].push(note);
    return lanes;
  }, [project]);

  const track = editor?.track ?? 0;
  const selected = preview ?? ([editor?.first ?? 1, editor?.last ?? 1] as const);
  const pitchWindow = useMemo(() => {
    const start = (selected[0] - 1) * ticksPerBar;
    const end = selected[1] * ticksPerBar;
    let low = 128, high = -1;
    for (const note of notes[track])
      if (note[1] < end && note[1] + note[2] > start) {
        low = Math.min(low, note[3]);
        high = Math.max(high, note[3]);
      }
    const centre = high < 0 ? (track === 0 ? 42 : 48) : Math.floor((low + high) / 2);
    const top = Math.max(23, Math.min(127, centre + 11));
    return { top: Math.max(23, Math.min(127, top + pitchOffset)), count: 24 };
  }, [notes, track, selected[0], selected[1], pitchOffset]);

  useEffect(() => setPitchOffset(0), [track, editor?.first, editor?.last]);

  function edit(action: Edit) {
    setIssue('');
    void editArrangement(action).catch(reason => setIssue(reason instanceof Error ? reason.message : String(reason)));
  }

  if (!project || !editor || !projection) return <section className="arrange-loading" aria-label="Arrange">
    {issue || 'Loading arrangement…'}
  </section>;

  const { style } = project;
  const { overrides, added, sectionAtBar, regions } = projection;
  const partId = selectedPartId(activePart, editor.section, style.styleEpoch);
  const count = style.bars.length;
  const width = Math.max(zoom, viewport.width / count);
  const recording = transport?.recording ?? false;
  const playing = transport?.playing ?? false;
  const markerRows = Math.max(1, ...markers.map(marker => marker.row + 1));
  const rulerHeight = 22 + markerRows * 16;
  const playhead = transport?.bar && transport.beat ? (transport.bar - 1 + (transport.beat - 1) / 4) * width : null;
  const assigned = style.sections[sectionLabels[editor.section]];
  const vars = {
    '--bar-width': width + 'px', '--ruler-height': rulerHeight + 'px', '--pitch-height': pitchRowHeight + 'px',
  } as CSSProperties;

  function inspectPart(id: number, section: Section, showRange = false) {
    setInspector(true);
    setActivePart({ id, section, styleEpoch: style.styleEpoch });
    if (showRange || section !== editor?.section) edit({ type: 'selectSection', section, showRange });
  }

  function barAt(event: ReactPointerEvent<HTMLElement>) {
    return Math.max(1, Math.min(count, Math.floor((event.clientX - event.currentTarget.getBoundingClientRect().left) / width) + 1));
  }

  function pointerDown(event: ReactPointerEvent<HTMLElement>) {
    if (recording || event.button !== 0) return;
    const button = event.target instanceof Element ? event.target.closest('button') : null;
    const legacy = button?.dataset.legacyLane;
    if (button && legacy === undefined) return;
    const bar = barAt(event);
    drag.current = { anchor: bar, range: [bar, bar], lane: legacy === '0' ? 0 : legacy === '1' ? 1 : undefined };
    setPreview([bar, bar]);
    event.currentTarget.setPointerCapture(event.pointerId);
  }

  function pointerMove(event: ReactPointerEvent<HTMLElement>) {
    if (!drag.current) return;
    const bar = barAt(event);
    const range: Range = [Math.min(drag.current.anchor, bar), Math.max(drag.current.anchor, bar)];
    drag.current.range = range;
    setPreview(range);
  }

  function finishRange(commit: boolean) {
    const gesture = drag.current;
    drag.current = undefined;
    setPreview(undefined);
    if (!commit || !gesture) return;
    const [first, last] = gesture.range;
    const section = sectionAtBar[first - 1];
    if (first === last && gesture.lane !== undefined) {
      if (section) inspectPart(style.legacyIds[section][gesture.lane], section);
      else setActivePart(undefined);
    }
    edit({ type: 'selectRange', first, last });
  }

  function hitMasks(bar: number, lane: Track) {
    const pattern = style.bars[bar];
    return lane === 0 ? [pattern.hat, pattern.snare, pattern.kick] : [pattern.bass];
  }

  function assignedRegion(part: TimelinePart, first: number, last: number, origin = 0) {
    const [start, end] = style.sections[sectionLabels[part.section]];
    const finish = part.repeat ? end : Math.min(end, start - 1 + part.length / ticksPerBar);
    const from = Math.max(first, start - 1);
    const to = Math.min(last, finish);
    if (to <= from) return null;
    return <button className="region assigned-region" disabled={recording}
      data-selected={part.section === editor?.section && partId === part.id}
      aria-pressed={part.section === editor?.section && partId === part.id}
      aria-label={part.name + ' · ' + part.instrument + ' in ' + sectionLabels[part.section]}
      title={part.name + ' · ' + part.instrument}
      style={{ left: (from - origin) * width + 1, width: Math.max(4, (to - from) * width - 2) }}
      onClick={() => inspectPart(part.id, part.section, true)}>
      <span>{overrides.has(part.id) ? part.instrument : part.name}</span>
    </button>;
  }

  const controls = <>
    <div className="field-pair">
      <label>From<select aria-label="First bar" value={editor.first} disabled={recording}
        onChange={event => edit({ type: 'selectRange', first: +event.target.value, last: Math.max(+event.target.value, editor.last) })}>
        {style.bars.map((_, index) => <option key={index}>{index + 1}</option>)}
      </select></label>
      <label>To<select aria-label="Last bar" value={editor.last} disabled={recording}
        onChange={event => edit({ type: 'selectRange', first: Math.min(editor.first, +event.target.value), last: +event.target.value })}>
        {style.bars.map((_, index) => <option key={index}>{index + 1}</option>)}
      </select></label>
    </div>
    <label>Section<select aria-label="Arranger section" value={editor.section} disabled={recording}
      onChange={event => edit({ type: 'selectSection', section: event.target.value as Section })}>
      {sections.map(section => <option key={section} value={section}>{sectionLabels[section]}</option>)}
    </select></label>
    <span className="assigned">Assigned {assigned[0]}–{assigned[1]}</span>
    <button disabled={recording} onClick={() => edit({ type: 'assignRange' })}>Assign bars</button>
  </>;

  const trackHeight = 48;
  const ruler = <div className="bar-numbers">{style.bars.map((_, i) =>
    <span style={{ width }} key={i}>{i + 1}</span>)}</div>;

  return <section className="arrangement" aria-label="Arrange workspace" style={{ ...vars, "--track-height": trackHeight + "px" } as CSSProperties}>
    {recordSlot && createPortal(
      <button className="record icon-button" data-recording={recording} disabled={!transport || (!recording && (playing || !editor.hasMidi))}
        aria-label={recording ? 'Stop Recording' : 'Record MIDI'}
        title={recording ? 'Stop Recording' : !editor.hasMidi ? 'Select a MIDI input to record' : 'Record MIDI'}
        onClick={() => edit({ type: 'record' })}><Icon name={recording ? 'stop' : 'record'} /></button>, recordSlot)}
    <div className="arrange-tools">
      <div>
        <button aria-pressed={inspector} onClick={() => setInspector(!inspector)}><Icon name="inspector" /> Inspector</button>
        <button aria-pressed={piano} onClick={() => setPiano(!piano)}><Icon name="piano" /> Piano Roll</button>
      </div>
      <h2>{editor.name}{editor.dirty && ' *'}</h2>
      <div>
        <button disabled={playing || recording} onClick={() => edit({ type: 'openStyle' })}><Icon name="folder" /> Open Style</button>
        <button disabled={recording} onClick={() => edit({ type: 'saveStyle' })}><Icon name="save" /> Save Style</button>
        <button disabled={recording} onClick={() => edit({ type: 'saveStyleAs' })}>Save Style As</button>
        <button disabled={playing || recording || count >= 64} onClick={() => edit({ type: 'addBar' })}><Icon name="plus" /> Bar</button>
        <button aria-label="Zoom out" disabled={zoom <= 68} onClick={() => setZoom(Math.max(68, zoom - 24))}><Icon name="zoomOut" /></button>
        <button aria-label="Zoom in" disabled={zoom >= 256} onClick={() => setZoom(Math.min(256, zoom + 24))}><Icon name="zoomIn" /></button>
      </div>
    </div>

    <div className="arrange-workspace">
      {inspector && <aside className="inspector">
        <h3>Recording lane</h3>
        <p>{trackNames[track]}</p>
        <div className="inspector-section">
          <h3>Section assignment</h3>
          {controls}
        </div>
        <ArrangerPartInspector key={editor.section} section={['MAIN_A', 'MAIN_B', 'INTRO', 'FILL', 'ENDING', 'MAIN_C', 'BREAK'].indexOf(editor.section)} label={sectionLabels[editor.section]}
          playing={playing} recording={recording} styleRevision={project.revision} styleEpoch={style.styleEpoch}
          replace={replace} selected={partId} onSelect={selectInspectedPart} />
      </aside>}
      <div className="track-column">
        <div className="track-heading">Tracks</div>
        {tracks.map(lane => <div key={lane} className="track-head" data-track={lane} data-armed={track === lane}>
          <button className="track-name" aria-pressed={partId === style.legacyIds[editor.section][lane]}
            disabled={recording} onClick={() => inspectPart(style.legacyIds[editor.section][lane], editor.section)}>
            <Icon name={lane === 0 ? 'drums' : 'bass'} /><span>{trackNames[lane]}</span>
          </button>
          <button aria-label={'Arm ' + trackNames[lane]} aria-pressed={track === lane}
            disabled={recording} onClick={() => edit({ type: 'armTrack', track: lane })}>R</button>
        </div>)}
        {added.map(part => <div key={part.id} className="track-head" data-assigned-part>
          <button className="track-name" aria-pressed={editor.section === part.section && partId === part.id}
            title={part.name + ' · ' + sectionLabels[part.section]} disabled={recording}
            onClick={() => inspectPart(part.id, part.section, true)}>
            <Icon name="piano" /><span>{part.name}</span>
          </button>
        </div>)}
        <div className="track-spacer" />
        {piano && <div className="pitch-keys">
          <div className="roll-title">Piano Roll
            <button aria-label="Show higher pitches" disabled={pitchWindow.top >= 127}
              onClick={() => setPitchOffset(pitchOffset + 12)}><Icon name="up" /></button>
            <button aria-label="Show lower pitches" disabled={pitchWindow.top <= 23}
              onClick={() => setPitchOffset(pitchOffset - 12)}><Icon name="down" /></button>
          </div><div className="pitch-ruler-space" />
          {Array.from({ length: pitchWindow.count }, (_, row) => {
            const pitch = pitchWindow.top - row;
            return <div key={pitch} data-black={[1, 3, 6, 8, 10].includes(pitch % 12)}>{pitch % 12 === 0 ? noteName(pitch) : ''}</div>;
          })}
        </div>}
      </div>

      <div className="arrange-scroll" ref={scroll} onScroll={event =>
        setViewport({ x: event.currentTarget.scrollLeft, width: event.currentTarget.clientWidth })}>
        <div className="timeline-content" style={{ width: count * width, minWidth: "100%" }}>
          <div className="lanes" onPointerDown={pointerDown} onPointerMove={pointerMove}
            onPointerUp={() => finishRange(true)} onPointerCancel={() => finishRange(false)}>
            <div className="range-overlay" style={{ left: (selected[0] - 1) * width, width: (selected[1] - selected[0] + 1) * width }} />
            <div className="ruler">{ruler}
              {markers.map(({ section, range, row }) => <button className="marker" key={section}
                data-selected={section === editor.section} disabled={recording}
                style={{ left: (range[0] - 1) * width + 2, top: 22 + row * 16, width: (range[1] - range[0] + 1) * width - 4 }}
                onClick={() => edit({ type: 'selectSection', section, showRange: true })}>{sectionLabels[section]}</button>)}
            </div>
            {tracks.map(lane => <div key={lane} className="track-lane" data-track={lane}>
              {regions[lane].filter(region => !region.replacement).map(region => <button className="region legacy-region"
                data-legacy-lane={lane} data-recorded={region.recorded} disabled={recording}
                data-selected={region.section === editor.section && partId === style.legacyIds[editor.section][lane]}
                aria-pressed={region.section === editor.section && partId === style.legacyIds[editor.section][lane]}
                aria-label={trackNames[lane] + ' · Bars ' + (region.first + 1) + '–' + (region.last + 1)}
                onClick={event => {
                  // Pointer gestures are handled by the range drag on the timeline.
                  if (event.detail !== 0) return;
                  const section = region.section;
                  if (section) inspectPart(style.legacyIds[section][lane], section);
                  else setActivePart(undefined);
                  edit({ type: 'selectRange', first: region.first + 1, last: region.last + 1 });
                }}
                key={region.first} style={{ left: region.first * width + 1, width: (region.last - region.first + 1) * width - 2 }}>
                <span>{trackNames[lane]}{region.recorded && ' MIDI'}</span>
                {!region.recorded && hitMasks(region.first, lane).flatMap((mask, row) =>
                  Array.from({ length: 8 }, (_, step) => (mask & (1 << step)) !== 0
                    ? <i key={row + ':' + step} style={{ left: step * width / 8 + 3, top: 20 + 7 * row }} /> : null))}
              </button>)}
              {notes[lane].length > 0 && <MidiNoteCanvas notes={notes[lane]} track={lane} barWidth={width}
                scrollX={viewport.x} viewportWidth={viewport.width} height={trackHeight} />}
              {regions[lane].map(region => region.replacement && <div className="legacy-override" key={region.first}
                style={{ left: region.first * width, width: (region.last - region.first + 1) * width }}>
                {assignedRegion(region.replacement, region.first, region.last + 1, region.first)}
              </div>)}
            </div>)}
            {added.map(part => {
              const [first, last] = style.sections[sectionLabels[part.section]];
              return <div className="track-lane" data-assigned-part key={part.id}>
                {assignedRegion(part, first - 1, last)}
              </div>;
            })}
            <div className="lane-spacer" />
            {playhead !== null && <i className="playhead" style={{ left: playhead }} />}
          </div>

          {piano && <div className="piano-roll" data-track={track}>
            <div className="roll-title">{trackNames[track]} · Bars {selected[0]}–{selected[1]} · Read-only</div>
            <div className="roll-ruler">{ruler}</div>
            <div className="pitch-grid" style={{ height: pitchRowHeight * pitchWindow.count }}>
              {notes[track].length > 0 && <MidiNoteCanvas notes={notes[track]} track={track} barWidth={width}
                scrollX={viewport.x} viewportWidth={viewport.width} height={pitchRowHeight * pitchWindow.count}
                topPitch={pitchWindow.top} pitches={pitchWindow.count} />}
              {playhead !== null && <i className="playhead" style={{ left: playhead }} />}
            </div>
          </div>}
        </div>
      </div>
    </div>

    {!inspector && <div className="collapsed-inspector">{controls}</div>}
    <div className="record-strip">
      <span>{recording ? (transport?.countingIn ? `Count-in ${transport.beat || ''} / 4` : 'Recording with metronome')
        : editor.recordStatus || (!editor.hasMidi ? 'Select a MIDI input to record' : '')}</span>
      {track === 0 && <span>Kick 35/36 · Snare 38/40 · Hi-hat 42 or other notes</span>}
    </div>

    {(issue || editor.fileStatus) && <div className="error" role="alert">{issue || editor.fileStatus}</div>}
  </section>;
}
