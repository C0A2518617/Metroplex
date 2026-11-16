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

it('renders only the newest authoritative citizen policy preview while sliders change', () => {
  const source = readFileSync(resolve(import.meta.dirname, '../../../legacy/app.js'), 'utf8');
  const start = source.indexOf('let citizenPreviewSequence =');
  const end = source.indexOf('function renderVBar(', start);
  const sent: Record<string, number>[] = [];
  const nodes = new Map<string, { textContent: string; innerHTML: string; style: Record<string, string>; replaceChildren?: () => void }>();
  const document = {querySelectorAll: () => [], getElementById: (id: string) => {
    if (!nodes.has(id)) nodes.set(id, {textContent:'', innerHTML:'', style:{}, replaceChildren() { this.innerHTML = ''; }});
    return nodes.get(id);
  }};
  const window = {chrome:{webview:{postMessage:(value: Record<string, number>) => sent.push(value)}}} as any;
  const render = runInNewContext(source.slice(start, end) + '\nrenderCitizenPolicy', {
    window, document, uiString:(ja: string) => ja, money:(value: number) => `$${value}`,
    postMetroplexMessage: (value: Record<string, number>) => window.chrome.webview.postMessage(value),
    citizenPolicyDraft:() => ({fees:[.5,1,1.5],support:[0,0,0]}),
  });
  render({}, {fees:[.5,1,1.5],support:[1,0,0]});
  render({}, {fees:[.5,1,1.5],support:[2,0,0]});
  expect(sent.map(value => value.support0)).toEqual([1,2]);
  window.applyCitizenPolicyPreview({requestId:sent[0].requestId,supportExpense:100});
  expect(nodes.get('citizenSupportExpense')?.textContent).toBe('—');
  window.applyCitizenPolicyPreview({requestId:sent[1].requestId,supportExpense:200,
    population:[100,0,0],healthcareAccess:[1,1,1],netRevenue:-200,targetBalance:-150});
  expect(nodes.get('citizenSupportExpense')?.textContent).toBe('$200');
  expect(nodes.get('citizenPolicyWarning')?.textContent).toContain('$-150');
});

it('maps all eight revenue categories in their serialized order in both languages', () => {
  const source = readFileSync(resolve(import.meta.dirname, '../../../legacy/app.js'), 'utf8');
  const start = source.indexOf('function budgetCategoryNames()');
  const end = source.indexOf('function renderMonthlyCashFlow', start);
  for (const language of [0, 1]) {
    const names = runInNewContext(source.slice(start, end) + '\nbudgetCategoryNames()', {
      uiString: (ja: string, en: string) => language === 0 ? ja : en,
    });
    expect(Array.from(names.revenue)).toEqual(language === 0 ?
      ['住宅税', '商業税', '工業税', '所得税', '売上税', 'その他収入', 'オフィス税', '地方交付金'] :
      ['Residential Tax', 'Commercial Tax', 'Industrial Tax', 'Income Tax', 'Sales Tax', 'Other Revenue', 'Office Tax', 'Local allocation grant']);
  }
});
