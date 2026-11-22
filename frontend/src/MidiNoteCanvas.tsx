import { memo, useLayoutEffect, useRef } from 'react';
import type { Note, Track } from './bridge';

const ticksPerBar = 3840;

export const MidiNoteCanvas = memo(function MidiNoteCanvas({ notes, track, barWidth, scrollX, viewportWidth,
  height, topPitch, pitches }: {
  notes: readonly Note[]; track: Track; barWidth: number; scrollX: number; viewportWidth: number;
  height: number; topPitch?: number; pitches?: number;
}) {
  const ref = useRef<HTMLCanvasElement>(null);

  useLayoutEffect(() => {
    const canvas = ref.current;
    if (!canvas || viewportWidth <= 0) return;
    const context = canvas.getContext('2d');
    if (!context) return;

    const ratio = Math.min(window.devicePixelRatio || 1, 2);
    canvas.width = Math.ceil(viewportWidth * ratio);
    canvas.height = Math.ceil(height * ratio);
    context.scale(ratio, ratio);
    context.fillStyle = track === 0 ? '#b9dfef' : '#e0d2f2';
    const pixelsPerTick = barWidth / ticksPerBar;
    const isRoll = topPitch !== undefined && pitches !== undefined;
    for (const note of notes) {
      const left = note[1] * pixelsPerTick - scrollX;
      const width = Math.max(1, note[2] * pixelsPerTick);
      if (left + width < 0 || left >= viewportWidth) continue;
      if (isRoll && (note[3] > topPitch || note[3] <= topPitch - pitches)) continue;
      const y = isRoll ? (topPitch - note[3]) * (height / pitches) + 1
        : Math.round(19 + (127 - note[3]) * (height - 24) / 128);
      context.globalAlpha = 0.54 + note[4] / 280;
      context.fillRect(Math.round(left), y, width, isRoll ? Math.max(2, height / pitches - 2) : 2);
    }
  }, [notes, track, barWidth, scrollX, viewportWidth, height, topPitch, pitches]);

  return <canvas ref={ref} className="midi-note-layer" style={{ left: scrollX, width: viewportWidth, height }}
    role="img" aria-label={topPitch === undefined ? 'Recorded MIDI region notes' : 'Recorded MIDI pitches and timing'} />;
});
