import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
import {describe,expect,it} from 'vitest';

const source=readFileSync(new URL('../../../legacy/adviser-portraits.js',import.meta.url),'utf8');
const start=source.indexOf('// BEGIN ADVISER STATE MODEL');
const end=source.indexOf('// END ADVISER STATE MODEL');
const model=runInNewContext(`${source.slice(start,end)};adviserState`);

describe('department adviser expressions',()=>{
  it('keeps neutral updates distinct from warnings and emergencies',()=>{
    expect(model({id:'news-1',tier:'daily',sourceKey:'journal.city'})).toBe('calm');
    expect(model({id:'advisor-1',tier:'important',sourceKey:'housing.shortage'})).toBe('concern');
    expect(model({id:'advisor-1',tier:'crucial',sourceKey:'housing.shortage'})).toBe('urgent');
  });
  it('celebrates explicit milestones even when their publication tier is important',()=>{
    expect(model({id:'news-2',tier:'important',sourceKey:'milestone.game.3'})).toBe('pleased');
    expect(model({id:'news-2',tier:'crucial',sourceKey:'milestone.game.3'})).toBe('urgent');
    expect(model({id:'news-3',tier:'daily',sourceKey:'housing.blocked',title:'Good news?'})).toBe('calm');
  });
  it('uses the worst unresolved issue in a grouped department',()=>{
    const relatedItems=[{id:'advisor-1',tier:'daily'},{id:'advisor-2',tier:'crucial'}];
    expect(model({tier:'daily',relatedItems})).toBe('urgent');
    expect(relatedItems[0].tier).toBe('daily');
  });
  it('celebrates a confirmed healthcare recovery without treating neutral medical news as success',()=>{
    expect(model({id:'news-9',sourceKey:'civic.healthcare.capacity',tone:0,tier:'daily'})).toBe('pleased');
    expect(model({id:'news-9',sourceKey:'civic.healthcare.capacity',tone:3,tier:'crucial'})).toBe('urgent');
    expect(model({id:'advisor-9',sourceKey:'civic.healthcare.capacity',tone:0,tier:'daily'})).toBe('calm');
  });
});
