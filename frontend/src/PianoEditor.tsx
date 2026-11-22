import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import type { PointerEvent as ReactPointerEvent } from 'react';
import type { Action, ClipTarget, MidiClip, MidiNote } from './compositionBridge';
import { subscribePlayhead } from './compositionBridge';

const row = 14, ruler = 25, keys = 50, lane = 81, bar = 3840;
const names = ['C', 'C♯', 'D', 'D♯', 'E', 'F', 'F♯', 'G', 'G♯', 'A', 'A♯', 'B'];
const darkKeys = [1, 3, 6, 8, 10];
const clamp = (n: number, min: number, max: number) => Math.min(max, Math.max(min, n));

type Mode = 'move' | 'left' | 'right' | 'pencil' | 'marquee' | 'velocity';
type Gesture = {
  mode: Mode; x: number; y: number; tick: number; pitch: number; anchor: number; ids: Set<number>;
  expected: ClipTarget; base: Set<number>; dx: number; dp: number; velocity: number; end: number; changed: boolean;
};

export function PianoEditor({ clip, pixels, grid, snap, tool, selected, setSelected, setCursor, submit, setPlaying }: {
  clip: MidiClip; pixels: number; grid: number; snap: boolean; tool: 'pointer' | 'pencil';
  selected: Set<number>; setSelected: (ids: Set<number>) => void;
  setCursor: (tick: number) => void; submit: (action: Action, target: ClipTarget) => void;
  setPlaying: (playing: boolean) => void;
}) {
  const scroll = useRef<HTMLDivElement>(null);
  const canvas = useRef<HTMLCanvasElement>(null);
  const head = useRef<HTMLDivElement>(null);
  const cursor = useRef(0);
  const gesture = useRef<Gesture | null>(null);
  const animation = useRef(0);
  const [viewport, setViewport] = useState({ x: 0, y: 0, w: 0, h: 0 });
  const bounds = useRef(viewport);
  bounds.current = viewport;
  const previousScale = useRef(pixels);
  const playPosition = useRef<number | null>(null);
  const width = Math.max(clip.length * pixels + keys, viewport.w);
  const pitchBottom = viewport.h - lane;
  const step = snap ? grid : 1;
  const round = (n: number) => Math.round(n / step) * step;

  const readScroll = () => {
    const element = scroll.current;
    if (element) setViewport({ x: element.scrollLeft, y: element.scrollTop, w: element.clientWidth, h: element.clientHeight });
  };
  useLayoutEffect(() => {
    const element = scroll.current;
    if (!element) return;
    const observer = new ResizeObserver(readScroll);
    observer.observe(element);
    const pitches = clip.notes.map(note => note[4]);
    const centre = pitches.length ? Math.round(pitches.reduce((sum, pitch) => sum + pitch, 0) / pitches.length) : 60;
    element.scrollTop = (127 - centre) * row - Math.max(100, (element.clientHeight - ruler - lane) / 2);
    readScroll();
    return () => observer.disconnect();
  }, [clip.id]);
  useLayoutEffect(() => {
    const element = scroll.current;
    if (element && previousScale.current !== pixels) {
      element.scrollLeft = element.scrollLeft / previousScale.current * pixels;
      previousScale.current = pixels;
      readScroll();
    }
  }, [pixels]);

  function moveHead() {
    const element = head.current;
    if (!element) return;
    const x = playPosition.current === null ? -1 : keys + playPosition.current * pixels - bounds.current.x;
    element.hidden = x < keys || x > bounds.current.w;
    element.style.transform = `translateX(${Math.round(x)}px)`;
  }

  useEffect(() => subscribePlayhead((playing, tick) => {
    playPosition.current = playing ? tick : null;
    setPlaying(playing);
    moveHead();
  }), [pixels, setPlaying]);

  const noteX = (tick: number) => keys + tick * pixels - viewport.x;
  const noteY = (pitch: number) => ruler + (127 - pitch) * row - viewport.y;
  const ticksAt = (x: number) => (x - keys + viewport.x) / pixels;
  const pitchAt = (y: number) => clamp(127 - Math.floor((y - ruler + viewport.y) / row), 0, 127);

  function draw() {
    const context = canvas.current?.getContext('2d');
    if (!context || viewport.w === 0) return;
    const ratio = Math.min(window.devicePixelRatio || 1, 2);
    const { w, h } = viewport;
    context.setTransform(ratio, 0, 0, ratio, 0, 0);
    context.fillStyle = '#252526'; context.fillRect(0, 0, w, h);
    context.font = '11px -apple-system, system-ui, sans-serif';
    context.textBaseline = 'middle';

    for (let pitch = 0; pitch <= 127; ++pitch) {
      const y = noteY(pitch);
      if (y + row < ruler || y >= pitchBottom) continue;
      const dark = darkKeys.includes(pitch % 12);
      context.fillStyle = dark ? '#202021' : '#29292a'; context.fillRect(keys, y, w - keys, row);
      context.fillStyle = dark ? '#323237' : '#bdbdc2'; context.fillRect(0, y, keys - 1, row - 1);
      if (pitch % 12 === 0 || pitch === pitchAt(cursor.current)) {
        context.fillStyle = dark ? '#ebebf0' : '#222227';
        context.fillText(`${names[pitch % 12]}${Math.floor(pitch / 12) - 1}`, 8, y + row / 2);
      }
      context.fillStyle = pitch % 12 === 0 ? '#55555a' : '#353537';
      context.fillRect(keys, y, w - keys, 1);
    }
    context.fillStyle = '#363637'; context.fillRect(0, 0, w, ruler);
    context.fillStyle = '#29292d'; context.fillRect(0, pitchBottom, w, lane);
    context.fillStyle = '#b2b2be'; context.fillText('Velocity', 4, pitchBottom + 13);
    context.fillStyle = '#92929e'; context.fillText('64', 8, pitchBottom + lane / 2);
    context.fillText('0', 8, h - 7);
    context.fillStyle = '#55555b'; context.fillRect(0, pitchBottom, w, 1);
    context.fillRect(keys - 1, 0, 1, h);

    const leftTick = Math.max(0, ticksAt(keys));
    const rightTick = ticksAt(w);
    const gridStep = grid * Math.max(1, Math.ceil(8 / (grid * pixels)));
    for (let tick = Math.floor(leftTick / gridStep) * gridStep; tick <= rightTick; tick += gridStep) {
      const x = Math.round(noteX(tick));
      if (x < keys) continue;
      context.fillStyle = tick % 960 === 0 ? '#4d4d51' : '#37373a';
      context.fillRect(x, ruler, 1, h - ruler);
    }
    for (let tick = Math.floor(leftTick / bar) * bar; tick < Math.min(rightTick, clip.length); tick += bar) {
      const x = Math.round(noteX(tick));
      if (x < keys) continue;
      context.fillStyle = '#646467'; context.fillRect(x, 0, 1, h);
      context.fillStyle = '#dedee5'; context.fillText(String(tick / bar + 1), x + 7, 12);
      if (pixels * 960 > 64) {
        context.fillStyle = '#a9a9b4';
        for (let beat = 1; beat < 4; ++beat) {
          const at = x + beat * 960 * pixels;
          if (at < w && tick + beat * 960 < clip.length) context.fillText(String(beat + 1), at + 4, 12);
        }
      }
    }
    context.fillStyle = '#9696a1'; context.fillText('Pitch', 8, 12);

    const g = gesture.current;
    context.save();
    context.beginPath(); context.rect(keys, ruler, w - keys, pitchBottom - ruler); context.clip();
    const visible: { x: number; velocity: number; chosen: boolean }[] = [];
    for (const note of clip.notes) {
      const [id, tick, length, , pitch, velocity] = note;
      const chosen = selected.has(id);
      const moving = g?.changed && g.ids.has(id);
      const start = tick + (moving && (g.mode === 'move' || g.mode === 'left') ? g.dx : 0);
      const len = length + (moving && g.mode === 'right' ? g.dx : moving && g.mode === 'left' ? -g.dx : 0);
      const ypos = pitch + (moving && g.mode === 'move' ? g.dp : 0);
      if (start + len < leftTick || start > rightTick) continue;
      const x = noteX(start), y = noteY(ypos) + 2;
      const v = moving && g.mode === 'velocity' ? g.velocity : velocity;
      visible.push({ x, velocity: v, chosen });
      if (y + row < ruler || y > pitchBottom) continue;
      const span = Math.max(2, len * pixels - 1);
      context.fillStyle = chosen ? '#a7bbf2' : v > 96 ? '#8981b8' : '#746d9e';
      context.fillRect(x, y, span, row - 4);
      context.fillStyle = chosen ? '#e0e9ff' : '#9c96c2';
      context.fillRect(x, y, span, 1);
      if (span >= 42) {
        context.fillStyle = chosen ? '#212940' : '#fffaff';
        context.font = '9px -apple-system, system-ui, sans-serif';
        context.fillText(`${names[ypos % 12]}${Math.floor(ypos / 12) - 1}`, x + 5, y + 5);
        context.font = '11px -apple-system, system-ui, sans-serif';
      }
      if (chosen && span >= 12) {
        context.fillStyle = '#465680';
        context.fillRect(x + 2, y + 3, 1, row - 10);
        context.fillRect(x + span - 3, y + 3, 1, row - 10);
      }
    }
    if (g?.mode === 'pencil') {
      context.fillStyle = '#a7bbf2a8';
      context.fillRect(noteX(g.tick), noteY(g.pitch) + 2, Math.max(2, (g.end - g.tick) * pixels), row - 4);
    }
    if (g?.mode === 'marquee' && g.changed) {
      const x = Math.min(g.x, noteX(g.end)), y = Math.min(g.y, noteY(g.dp));
      const mw = Math.abs(noteX(g.end) - g.x), mh = Math.abs(noteY(g.dp) - g.y) + row;
      context.fillStyle = '#8faaf332'; context.fillRect(x, y, mw, mh);
      context.strokeStyle = '#91acf0'; context.strokeRect(x, y, mw, mh);
    }
    context.restore();

    context.save();
    context.beginPath(); context.rect(keys, pitchBottom + 1, w - keys, lane - 1); context.clip();
    for (const note of visible) {
      const y = h - 6 - note.velocity * (lane - 14) / 127;
      context.fillStyle = note.chosen ? '#a7bbf2' : '#9690b8';
      context.fillRect(note.x, y, note.chosen ? 4 : 3, h - 5 - y);
    }
    context.restore();
    moveHead();
  }

  function redraw() {
    if (!animation.current) animation.current = requestAnimationFrame(() => { animation.current = 0; draw(); });
  }

  useLayoutEffect(() => {
    if (animation.current) cancelAnimationFrame(animation.current);
    animation.current = 0;
    draw();
  });
  useEffect(() => () => { if (animation.current) cancelAnimationFrame(animation.current); }, []);

  function local(event: ReactPointerEvent<HTMLCanvasElement>) {
    const rect = event.currentTarget.getBoundingClientRect();
    return { x: event.clientX - rect.left, y: event.clientY - rect.top };
  }

  function pointerDown(event: ReactPointerEvent<HTMLCanvasElement>) {
    if (event.button !== 0) return;
    const { x, y } = local(event);
    cursor.current = y;
    if (x < keys || y < ruler) return;
    const pitch = pitchAt(y), tick = clamp(round(ticksAt(x)), 0, clip.length - 1);
    setCursor(tick);
    event.currentTarget.focus();
    if (event.isTrusted) event.currentTarget.setPointerCapture(event.pointerId);
    const multiple = event.shiftKey || event.metaKey || event.ctrlKey;
    let hit: MidiNote | undefined;
    for (let i = clip.notes.length - 1; i >= 0; --i) {
      const note = clip.notes[i], left = noteX(note[1]);
      if (y >= pitchBottom ? Math.abs(x - left) <= 5 :
        note[4] === pitch && x >= left && x <= left + Math.max(3, note[2] * pixels)) {
        hit = note;
        break;
      }
    }
    const ids = new Set(selected);
    let mode: Mode = 'marquee';
    if (hit) {
      if (multiple && ids.has(hit[0])) {
        ids.delete(hit[0]); setSelected(ids); return;
      }
      if (!ids.has(hit[0]) && !multiple) ids.clear();
      ids.add(hit[0]);
      setSelected(ids);
      const towards = x - noteX(hit[1]), edge = Math.min(6, hit[2] * pixels / 3);
      mode = y >= pitchBottom ? 'velocity' : towards <= edge ? 'left' : hit[2] * pixels - towards <= edge ? 'right' : 'move';
    } else if (y >= pitchBottom) {
      return;
    } else if (tool === 'pencil') {
      ids.clear(); setSelected(ids); mode = 'pencil';
    } else if (!multiple) {
      ids.clear(); setSelected(ids);
    }
    gesture.current = { mode, x, y, tick, pitch, anchor: hit ? hit[1] + (mode === 'right' ? hit[2] : 0) : tick,
      ids, base: new Set(ids), expected: { id: clip.id, content: clip.content, revision: clip.revision }, dx: 0,
      dp: 0, velocity: 100, end: Math.min(clip.length, tick + grid), changed: false };
    redraw();
  }

  function pointerMove(event: ReactPointerEvent<HTMLCanvasElement>) {
    const g = gesture.current;
    const { x, y } = local(event);
    if (!g) {
      const note = x >= keys && y >= ruler && y < pitchBottom
        ? clip.notes.find(note => note[4] === pitchAt(y) && x >= noteX(note[1]) && x <= noteX(note[1] + note[2]))
        : undefined;
      const span = note ? note[2] * pixels : 0;
      const edge = note ? Math.min(x - noteX(note[1]), noteX(note[1]) + span - x) : 0;
      event.currentTarget.style.cursor = note ? (edge <= Math.min(6, span / 3) ? 'ew-resize' : 'grab')
        : y >= pitchBottom ? 'ns-resize' : tool === 'pencil' ? 'crosshair' : 'default';
      return;
    }
    if (!g.changed && Math.abs(x - g.x) + Math.abs(y - g.y) < 3) return;
    g.changed = true;
    if (g.mode === 'pencil') g.end = clamp(round(ticksAt(x)), g.tick + 1, clip.length);
    else if (g.mode === 'velocity') g.velocity = clamp(Math.round((viewport.h - 6 - y) / (lane - 14) * 127), 1, 127);
    else if (g.mode === 'marquee') {
      g.end = clamp(ticksAt(x), 0, clip.length); g.dp = pitchAt(y);
      const low = Math.min(g.pitch, g.dp), high = Math.max(g.pitch, g.dp);
      const from = Math.min(ticksAt(g.x), g.end), to = Math.max(ticksAt(g.x), g.end);
      const picks = new Set(g.base);
      for (const note of clip.notes)
        if (note[4] >= low && note[4] <= high && note[1] < to && note[1] + note[2] > from) picks.add(note[0]);
      setSelected(picks);
    } else {
      let minX = -clip.length, maxX = clip.length, minP = -127, maxP = 127;
      for (const note of clip.notes) if (g.ids.has(note[0])) {
        if (g.mode === 'move' || g.mode === 'left') minX = Math.max(minX, -note[1]);
        if (g.mode === 'move' || g.mode === 'right') maxX = Math.min(maxX, clip.length - note[1] - note[2]);
        if (g.mode === 'left') maxX = Math.min(maxX, note[2] - 1);
        if (g.mode === 'right') minX = Math.max(minX, 1 - note[2]);
        minP = Math.max(minP, -note[4]); maxP = Math.min(maxP, 127 - note[4]);
      }
      g.dx = clamp(round(g.anchor + (x - g.x) / pixels) - g.anchor, minX, maxX);
      g.dp = clamp(Math.round((g.y - y) / row), minP, maxP);
    }
    redraw();
  }

  function finish(commit: boolean) {
    const g = gesture.current;
    gesture.current = null;
    redraw();
    if (!g || !commit) return;
    const ids = [...g.ids];
    if (g.mode === 'pencil') submit({ action: 'insert', tick: g.tick, length: g.end - g.tick, pitch: g.pitch, velocity: 100 }, g.expected);
    else if (g.changed && g.mode === 'velocity') submit({ action: 'adjust', ids, start: 0, end: 0, pitch: 0, velocity: g.velocity }, g.expected);
    else if (g.changed && g.mode !== 'marquee') submit({ action: 'adjust', ids,
      start: g.mode === 'right' ? 0 : g.dx, end: g.mode === 'left' ? 0 : g.dx, pitch: g.mode === 'move' ? g.dp : 0 }, g.expected);
  }

  const ratio = Math.min(window.devicePixelRatio || 1, 2);
  return <div className="comp-grid">
    <div className="comp-scroll" ref={scroll} onScroll={readScroll}>
      <div style={{ width, height: 128 * row + ruler + lane }} />
    </div>
    <canvas tabIndex={0} aria-label="MIDI piano roll grid" ref={canvas} width={Math.round(viewport.w * ratio)}
      height={Math.round(viewport.h * ratio)} style={{ width: viewport.w, height: viewport.h }}
      onPointerDown={pointerDown} onPointerMove={pointerMove} onPointerUp={() => finish(true)} onPointerCancel={() => finish(false)}
      onWheel={event => {
        if (!scroll.current) return;
        scroll.current.scrollLeft += event.deltaX + (event.shiftKey ? event.deltaY : 0);
        if (!event.shiftKey) scroll.current.scrollTop += event.deltaY;
      }} />
    <div ref={head} hidden className="comp-playhead" />
  </div>;
}
