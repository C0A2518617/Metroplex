import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { runInNewContext } from 'node:vm';
import { expect, it } from 'vitest';

it('keeps dragging and pending values until the native snapshot acknowledges them', () => {
  const source = readFileSync(resolve(import.meta.dirname, '../../../legacy/app.js'), 'utf8');
  const start = source.indexOf('function preserveFinanceSlider(');
  const end = source.indexOf("document.querySelectorAll('.tax-row input')", start);
  const edits = new WeakMap();
  const input = {};
  const row = { querySelector: () => input };
  const preserve = runInNewContext(source.slice(start, end) + '\npreserveFinanceSlider', {
    financeSliderEdits: edits, performance: { now: () => 100 },
  });
  edits.set(input, { active: true });
  expect(preserve(row, 1)).toBe(true);
  edits.set(input, { value: 2.4, until: 3000 });
  expect(preserve(row, 1)).toBe(true);
  expect(preserve(row, 2.4)).toBe(false);
  expect(edits.has(input)).toBe(false);
  edits.set(input, { value: 2.4, until: 99 });
  expect(preserve(row, 1)).toBe(false);
});
