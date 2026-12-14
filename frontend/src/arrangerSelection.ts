import type { Project, Range, Section, TimelinePart, Track } from './bridge';
import type { ArrangerPart } from './compositionBridge';

export type PartSelection = { section: Section; id: number; styleEpoch: number };

export function selectedPartId(selection: PartSelection | undefined, section: Section, styleEpoch: number) {
  return selection?.section === section && selection.styleEpoch === styleEpoch ? selection.id : undefined;
}

export function selectedRow(rows: ArrangerPart[], id: number | undefined) {
  return rows.find(row => row.id === id);
}

export function removalAction(part: ArrangerPart) {
  if (!part.removable) return;
  if (part.legacyLane === undefined) return { command: 'remove', label: 'Remove Part' };
  return { command: 'restore', label: part.legacyLane === 0 ? 'Restore Built-in Drums' : 'Restore Built-in Bass' };
}

export function barSections(count: number, ranges: readonly { section: Section; range: Range }[], selected: Section) {
  return Array.from({ length: count }, (_, index) => {
    const covering = ranges.filter(({ range }) => range[0] <= index + 1 && index + 1 <= range[1]);
    return (covering.find(row => row.section === selected) ?? covering[0])?.section;
  });
}

export function projectParts(style: Project['style']) {
  const overrides = new Map<number, TimelinePart>();
  const added: TimelinePart[] = [];
  for (const part of style.parts) {
    if (style.legacyIds[part.section].includes(part.id)) overrides.set(part.id, part);
    else added.push(part);
  }
  return { overrides, added };
}

export function legacyRegions(style: Project['style'], lane: Track, sectionAtBar: (Section | undefined)[],
  overrides: ReadonlyMap<number, TimelinePart>) {
  const result: { first: number; last: number; recorded: boolean; section?: Section; replacement?: TimelinePart }[] = [];
  for (let bar = 0; bar < style.bars.length; ++bar) {
    const section = sectionAtBar[bar];
    const replacement = section ? overrides.get(style.legacyIds[section][lane]) : undefined;
    const pattern = style.bars[bar];
    const recorded = (pattern.recordedTracks & (1 << lane)) !== 0;
    const hasHits = lane === 0 ? pattern.hat || pattern.snare || pattern.kick : pattern.bass;
    if (!replacement && !recorded && !hasHits) continue;
    const previous = result[result.length - 1];
    if (previous && previous.last === bar - 1 && previous.section === section
      && (replacement ? previous.replacement === replacement : !previous.replacement && recorded && previous.recorded))
      previous.last = bar;
    else result.push({ first: bar, last: bar, recorded, section, replacement });
  }
  return result;
}
