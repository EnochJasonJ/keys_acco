import assert from 'node:assert/strict';
import { test } from 'node:test';
import { barSections, legacyRegions, projectParts, removalAction, selectedPartId, selectedRow }
  from '../src/arrangerSelection.ts';

const replacement = { section: 'MAIN_A', id: 1, name: 'Drums', instrument: 'MT Power Drum Kit · AU', length: 3840, repeat: false };
const addition = { ...replacement, id: 15, name: 'Percussion' };
const bassReplacement = { ...replacement, id: 4, section: 'MAIN_B', name: 'Bass take', instrument: 'Hosted Bass' };
const ranges = [{ section: 'MAIN_A', range: [1, 2] }, { section: 'MAIN_B', range: [2, 3] }];
const bar = { kick: 1, snare: 0, hat: 0, bass: 1, recordedTracks: 0 };
const style = {
  bars: [bar, bar, bar], parts: [replacement, addition, bassReplacement],
  legacyIds: { MAIN_A: [1, 2], MAIN_B: [3, 4] },
};
const drumRow = { id: 1, legacyLane: 0, removable: true };
const bassRow = { id: 2, legacyLane: 1, removable: false };
const addedRow = { id: 15, removable: true };

test('replace occupies its original lane and Add Part retains its own row', () => {
  const { overrides, added } = projectParts(style);
  assert.deepEqual(added, [addition]);
  const sections = barSections(3, ranges, 'MAIN_A');
  assert.deepEqual(legacyRegions(style, 0, sections, overrides).map(r => [r.first, r.last, r.replacement?.id]),
    [[0, 1, 1], [2, 2, undefined]]);
  assert.deepEqual(legacyRegions(style, 1, sections, overrides).map(r => r.replacement?.id), [undefined, undefined, 4]);
});

test('section selection resolves a shared bar without editing its legacy material', () => {
  const { overrides } = projectParts(style);
  const before = structuredClone(style.bars);
  const sections = barSections(3, ranges, 'MAIN_B');
  assert.deepEqual(sections, ['MAIN_A', 'MAIN_B', 'MAIN_B']);
  const drums = legacyRegions(style, 0, sections, overrides);
  const bass = legacyRegions(style, 1, sections, overrides);
  assert.equal(drums[1].replacement, undefined);
  assert.deepEqual([bass[1].first, bass[1].last, bass[1].replacement], [1, 2, bassReplacement]);
  assert.deepEqual(style.bars, before);
});

test('only the exact current selection can resolve a destructive action', () => {
  const selection = { section: 'MAIN_A', id: 2, styleEpoch: 8 };
  const rows = [drumRow, bassRow, addedRow];
  const id = selectedPartId(selection, 'MAIN_A', 8);
  assert.equal(selectedRow(rows, id), bassRow);
  assert.equal(removalAction(bassRow), undefined);
  assert.equal(selectedRow(rows, selectedPartId(selection, 'MAIN_B', 8)), undefined);
  assert.equal(selectedRow(rows, selectedPartId(selection, 'MAIN_A', 9)), undefined);
  assert.equal(selectedRow(rows, 99), undefined);
  assert.equal(removalAction(drumRow).label, 'Restore Built-in Drums');
  assert.equal(removalAction({ ...drumRow, legacyLane: 1 }).label, 'Restore Built-in Bass');
  assert.equal(removalAction(addedRow).command, 'remove');
});

test('restore and undo resolve the same legacy ID; a removed addition stays unresolved until undo', () => {
  const builtIn = { ...drumRow, removable: false };
  const selection = { section: 'MAIN_A', id: 1, styleEpoch: 8 };
  const id = selectedPartId(selection, 'MAIN_A', 8);
  for (const current of [drumRow, builtIn, drumRow, builtIn]) {
    assert.equal(selectedRow([current, bassRow], id), current);
    assert.equal(Boolean(removalAction(current)), current.removable);
  }
  for (const rows of [[builtIn, bassRow], [builtIn, bassRow, addedRow], [builtIn, bassRow]]) {
    assert.equal(selectedRow(rows, addedRow.id), rows.includes(addedRow) ? addedRow : undefined);
  }
});
