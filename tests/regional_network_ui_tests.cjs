// Exercise the real municipality detail panel and native brush command with a
// minimal DOM, without painting or modifying a saved city.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const source = fs.readFileSync(path.join(__dirname, '../workplace/legacy/regional-network.js'), 'utf8');
const nodes = new Map(), messages = [], requestedTargets = [];
let document;

class Element {
  constructor(tag) {
    this.tagName = tag; this.children = []; this.listeners = {}; this.attributes = {};
    this.dataset = {}; this.style = {}; this.hidden = false; this.disabled = false;
    this._text = ''; this._value = ''; this.className = '';
    const classes = new Set();
    this.classList = {
      add: (...items) => items.forEach(item => classes.add(item)),
      remove: (...items) => items.forEach(item => classes.delete(item)),
      toggle: (item, force) => { const enabled = force === undefined ? !classes.has(item) : force;
        if (enabled) classes.add(item); else classes.delete(item); return enabled; },
      contains: item => classes.has(item),
    };
  }
  set id(value) { this._id = value; nodes.set(value, this); }
  get id() { return this._id; }
  set textContent(value) { this._text = String(value); }
  get textContent() { return this._text; }
  set value(value) { this._value = String(value); }
  get value() { return this._value || (this.tagName === 'select' ? this.children[0]?.value : '') || ''; }
  append(...children) { for (const child of children) { child.parentElement = this; this.children.push(child); } }
  appendChild(child) { this.append(child); return child; }
  replaceChildren(...children) { this.children = []; this._value = ''; this.append(...children); }
  setAttribute(name, value) { this.attributes[name] = String(value); }
  getAttribute(name) { return this.attributes[name]; }
  addEventListener(type, callback) { (this.listeners[type] ||= []).push(callback); }
  click() { if (!this.disabled) for (const callback of this.listeners.click || []) callback({target:this}); }
  focus() { document.activeElement = this; }
  reportValidity() { return true; }
  setCustomValidity() {}
  closest(selector) { return selector === 'label' ? this.parentElement : null; }
  querySelector() { return null; }
  querySelectorAll(selector) {
    const matches = [];
    const walk = node => { for (const child of node.children) {
      if (selector === '.regional-row' && child.className.split(' ').includes('regional-row')) matches.push(child);
      walk(child);
    }};
    walk(this); return matches;
  }
}

const frame = new Element('div'); frame.id = 'frame';
const hudButton = new Element('button'); hudButton.id = 'municipalitiesBtn';
const launcher = new Element('button');
let launcherClicks = 0;
launcher.addEventListener('click', () => { ++launcherClicks; });
document = {
  body:new Element('body'), head:new Element('head'), activeElement:null,
  createElement:tag => new Element(tag), getElementById:id => nodes.get(id),
  querySelector:selector => selector === '.tool[data-tool="municipality"]' ? launcher : null,
  addEventListener() {},
};
const window = {
  MetroplexI18n:{locale:'ja-JP'},
  MetroplexUI:{setMunicipalityTarget:target => requestedTargets.push(target)},
  chrome:{webview:{postMessage:message => messages.push(message),addEventListener() {}}},
  matchMedia:() => ({matches:true}), dispatchEvent() {},
};
vm.runInNewContext(source, {document,window,TextEncoder,Event,setTimeout,clearTimeout,formatYen:String});
window.MetroplexRegionalNetwork.update({municipalities:[
  {id:1,name:'Metroplex',isDefault:true}, {id:2,name:'港市',areaKm2:0},
],agreements:[],transfers:[]});
window.MetroplexRegional.open(2);
const all = node => [node, ...node.children.flatMap(all)];
const paint = all(frame).find(node => node.tagName === 'button' && node.textContent === '地図で区域を塗る');
assert.ok(paint, 'municipality detail exposes its paint action');
paint.click();
assert.equal(launcherClicks, 1);
assert.deepEqual(requestedTargets, [2]);
assert.deepEqual(JSON.parse(JSON.stringify(messages)), [
  {type:'municipalityBrush',active:true,mode:'paint',target:2},
]);
window.MetroplexRegional.open(1);
assert.equal(paint.disabled, true, 'the original city owns unpainted land and cannot be painted as a town');
paint.click();
assert.deepEqual(requestedTargets, [2]);
assert.equal(messages.length, 1);
window.MetroplexUI = undefined;
window.MetroplexRegional.open(2);
assert.equal(paint.disabled, false);
paint.click();
assert.equal(messages.at(-1).target, 2, 'the native command retains the target without React');

// The list reuses the news title rows and ends with the add row.
const list = nodes.get('regionalList');
const rows = list.querySelectorAll('.regional-row');
assert.deepEqual(rows.map(row => row.dataset.municipalityId), ['1', '2']);
assert.equal(rows[1].getAttribute('aria-pressed'), 'true', 'the open municipality is marked in the list');
const addRow = list.children.at(-1);
assert.equal(addRow.textContent, '＋ 自治体を追加', 'adding a municipality is the last list row');

// An agreement added from a municipality's detail names it as the first party.
const link = all(frame).find(node => node.tagName === 'button' && node.textContent === '連携する');
link.click();
assert.deepEqual(JSON.parse(JSON.stringify(messages.at(-1))),
  {type:'regionalNetwork',action:'agreement',first:2,second:1,service:0,costShareFirst:.5});

// Create mode shows only the name form in the detail window.
const sectionTitled = heading => all(frame).find(node => node.tagName === 'section' && node.children[0]?.textContent === heading);
addRow.click();
assert.equal(sectionTitled('新しい自治体').hidden, false);
for (const heading of ['区域', '名称と税率', '広域連携']) assert.equal(sectionTitled(heading).hidden, true, heading);
console.log('Municipality detail starts the native brush for the selected municipality, including the fallback.');
