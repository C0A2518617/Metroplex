// Minimal zero-dependency CDP client matching the Playwright subset used by ui_*_probe.cjs.
const fs = require('node:fs');

const KEY_CODES = {
  Escape: { key: 'Escape', code: 'Escape', vk: 27 },
  Enter: { key: 'Enter', code: 'Enter', vk: 13 },
  Tab: { key: 'Tab', code: 'Tab', vk: 9 },
};

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

async function connectOverCDP(endpoint) {
  const base = String(endpoint).replace(/\/$/, '');
  let targets = [];
  for (let attempt = 0; attempt < 20; attempt++) {
    try {
      const res = await fetch(`${base}/json`);
      if (res.ok) {
        targets = await res.json();
        if (Array.isArray(targets) && targets.some(t => t.type === 'page' && t.webSocketDebuggerUrl)) break;
      }
    } catch { /* wait for target */ }
    await sleep(250);
  }
  const pageTarget =
    targets.find(t => t.type === 'page' && t.webSocketDebuggerUrl && /final\.html|metroplex/i.test(t.url || '')) ||
    targets.find(t => t.type === 'page' && t.webSocketDebuggerUrl);
  if (!pageTarget) throw new Error(`No inspectable WebView2 page target at ${base}/json`);

  const ws = new WebSocket(pageTarget.webSocketDebuggerUrl);
  let nextId = 1;
  const pending = new Map();

  ws.addEventListener('message', event => {
    const msg = JSON.parse(typeof event.data === 'string' ? event.data : event.data.toString());
    if (msg.id && pending.has(msg.id)) {
      const { resolve, reject } = pending.get(msg.id);
      pending.delete(msg.id);
      if (msg.error) reject(new Error(msg.error.message || JSON.stringify(msg.error)));
      else resolve(msg.result);
    }
  });
  ws.addEventListener('close', () => {
    for (const { reject } of pending.values()) reject(new Error('CDP WebSocket closed'));
    pending.clear();
  });

  await new Promise((resolve, reject) => {
    ws.addEventListener('open', resolve, { once: true });
    ws.addEventListener('error', () => reject(new Error('CDP WebSocket connection error')), { once: true });
  });

  const send = (method, params = {}) => new Promise((resolve, reject) => {
    const id = nextId++;
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });

  await send('Page.enable');
  await send('Runtime.enable');

  const evaluate = async (fn, arg) => {
    const src = typeof fn === 'function' ? `(${fn.toString()})(${arg === undefined ? '' : JSON.stringify(arg)})` : String(fn);
    const res = await send('Runtime.evaluate', {
      expression: src,
      returnByValue: true,
      awaitPromise: true,
    });
    if (res.exceptionDetails) {
      const desc = res.exceptionDetails.exception?.description || res.exceptionDetails.text || 'Evaluation failed';
      throw new Error(desc);
    }
    return res.result ? res.result.value : undefined;
  };

  const makeLocator = (selector, opts = {}, firstOnly = false) => {
    const spec = {
      selector,
      hasTextSource: opts.hasText instanceof RegExp ? opts.hasText.source : (opts.hasText != null ? String(opts.hasText) : null),
      hasTextFlags: opts.hasText instanceof RegExp ? opts.hasText.flags : null,
      isRegex: opts.hasText instanceof RegExp,
      firstOnly,
    };
    return {
      first: () => makeLocator(selector, opts, true),
      count: () => evaluate(s => {
        const matcher = s.hasTextSource == null
          ? null
          : s.isRegex ? new RegExp(s.hasTextSource, s.hasTextFlags || '') : s.hasTextSource;
        const nodes = [...document.querySelectorAll(s.selector)].filter(el => {
          if (!matcher) return true;
          const text = el.textContent || '';
          return matcher instanceof RegExp ? matcher.test(text) : text.includes(matcher);
        });
        return s.firstOnly ? Math.min(nodes.length, 1) : nodes.length;
      }, spec),
      click: async ({ timeout = 3000 } = {}) => {
        const deadline = Date.now() + timeout;
        let lastErr = `Timeout waiting for clickable locator: ${selector}`;
        while (Date.now() < deadline) {
          const target = await evaluate(s => {
            const matcher = s.hasTextSource == null
              ? null
              : s.isRegex ? new RegExp(s.hasTextSource, s.hasTextFlags || '') : s.hasTextSource;
            const nodes = [...document.querySelectorAll(s.selector)].filter(el => {
              const cs = getComputedStyle(el);
              if (el.hidden || cs.display === 'none' || cs.visibility === 'hidden') return false;
              const r = el.getBoundingClientRect();
              if (r.width <= 0 || r.height <= 0) return false;
              if (!matcher) return true;
              const text = el.textContent || '';
              return matcher instanceof RegExp ? matcher.test(text) : text.includes(matcher);
            });
            const el = nodes[0];
            if (!el) return null;
            el.scrollIntoView({ block: 'nearest', inline: 'nearest' });
            const r = el.getBoundingClientRect();
            const x = r.left + r.width / 2;
            const y = r.top + r.height / 2;
            const hit = document.elementFromPoint(x, y);
            if (!hit || (!el.contains(hit) && !hit.contains(el))) {
              el.click();
              return { clickedDom: true, x, y };
            }
            return { clickedDom: false, x, y };
          }, spec).catch(e => { lastErr = e.message; return null; });

          if (target) {
            if (!target.clickedDom) {
              await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: target.x, y: target.y });
              await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: target.x, y: target.y, button: 'left', clickCount: 1 });
              await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: target.x, y: target.y, button: 'left', clickCount: 1 });
            }
            return;
          }
          await sleep(100);
        }
        throw new Error(lastErr);
      },
    };
  };

  const page = {
    evaluate,
    waitForTimeout: sleep,
    waitForFunction: async (fn, arg, { timeout = 30000 } = {}) => {
      const expr = typeof fn === 'function'
        ? `Boolean(await (${fn.toString()})(${arg === undefined ? '' : JSON.stringify(arg)}))`
        : `Boolean(${String(fn)})`;
      const wrapped = `(async () => ${expr})()`;
      const deadline = Date.now() + timeout;
      while (Date.now() < deadline) {
        try {
          if (await evaluate(wrapped)) return;
        } catch { /* retry until ready */ }
        await sleep(150);
      }
      throw new Error(`waitForFunction timed out after ${timeout}ms`);
    },
    waitForSelector: async (selector, { timeout = 30000 } = {}) => {
      await page.waitForFunction(sel => {
        const el = document.querySelector(sel);
        if (!el || el.hidden) return false;
        const cs = getComputedStyle(el);
        return cs.display !== 'none' && cs.visibility !== 'hidden';
      }, selector, { timeout });
    },
    addStyleTag: async ({ content }) => {
      await evaluate(css => {
        const style = document.createElement('style');
        style.textContent = css;
        document.head.appendChild(style);
      }, content);
    },
    screenshot: async ({ path: outPath }) => {
      const { data } = await send('Page.captureScreenshot', { format: 'png' });
      fs.writeFileSync(outPath, Buffer.from(data, 'base64'));
    },
    mouse: {
      move: async (x, y) => {
        await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y });
      },
    },
    keyboard: {
      press: async keyName => {
        const k = KEY_CODES[keyName] || { key: keyName, code: keyName, vk: 0 };
        await send('Input.dispatchKeyEvent', {
          type: 'keyDown',
          key: k.key,
          code: k.code,
          windowsVirtualKeyCode: k.vk,
          nativeVirtualKeyCode: k.vk,
        });
        await send('Input.dispatchKeyEvent', {
          type: 'keyUp',
          key: k.key,
          code: k.code,
          windowsVirtualKeyCode: k.vk,
          nativeVirtualKeyCode: k.vk,
        });
      },
    },
    locator: (selector, opts) => makeLocator(selector, opts, false),
  };

  return {
    contexts: () => [{ pages: () => [page] }],
    close: async () => {
      try { ws.close(); } catch { /* ignore */ }
    },
  };
}

module.exports = { chromium: { connectOverCDP } };
