import { execFileSync } from 'node:child_process';
import { resolve } from 'node:path';
import { expect, it } from 'vitest';

it('keeps new-world navigation, validated atomic creation and duplicate protection safe', () => {
  const root = resolve(import.meta.dirname, '../../../..');
  const output = execFileSync(process.execPath,
    [resolve(root, 'tests/startup_ui_tests.cjs'), root], { encoding:'utf8' });
  const result = JSON.parse(output) as { checks:Array<{name:string; pass:boolean}> };
  expect(result.checks.length).toBeGreaterThan(0);
  expect(result.checks.filter(check => !check.pass)).toEqual([]);
});
