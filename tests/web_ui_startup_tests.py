"""Run the shipped HUD startup/F2 contract in an isolated headless Chromium page.

Build the UI first, then pass --bundle-dir. This uses no game process, GPU scene,
Node installation, saved city or persistent browser profile.
"""
from __future__ import annotations

import argparse
from html.parser import HTMLParser
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

BOOTSTRAP = r'''<script>
(() => {
  const result = {ready: false, snapshot: false, hud: false, priority: false, toggles: 0, repeats: 0, error: ''};
  const publish = () => document.documentElement.dataset.startupContract = JSON.stringify(result);
  const fail = error => { result.error = String(error); publish(); };
  window.addEventListener('error', event => { if (event.message) fail(event.message); });
  window.addEventListener('unhandledrejection', event => fail(event.reason));
  const listeners = [];
  const emit = data => { for (const listener of listeners) listener({data}); };
  window.chrome ??= {};
  window.chrome.webview = {
    addEventListener(type, listener) { if (type === 'message') listeners.push(listener); },
    postMessage(message) {
      if (message.type === 'ready') {
        if (!window.MetroplexUI || !document.getElementById('metroplexFeatureRoot'))
          return fail('bridge announced before modular controls were installed');
        if (document.querySelector('.mp-hud-cluster')) return fail('HUD exists before native snapshot');
        result.ready = true;
        setTimeout(() => {
          result.snapshot = true;
          emit({type: 'snapshot', protocolVersion: 1, uiScreen: 'City', cityActive: true, population: 100000, demand: {values: [.6, .3, .1, .2]}});
        }, 0);
      } else if (message.type === 'hudReady') {
        if (!result.ready || !result.snapshot) return fail('HUD announced before native snapshot');
        for (const selector of ['.mp-hud-cluster', '.mp-hud-camera', '.mp-hud-bar', '.mp-hud-news'])
          if (!document.querySelector('#metroplexHudRoot ' + selector)) return fail('HUD acknowledgement missing ' + selector);
        result.hud = true;
        setTimeout(cycle, 0);
      } else if (message.type === 'key' && message.key === 113 && message.phase === 'down') {
        ++result.toggles;
        emit({type: 'hudVisibility', hidden: result.toggles % 2 === 1});
      }
      publish();
    }
  };
  function cycle() {
    document.dispatchEvent(new KeyboardEvent('keydown', {key: 'F2', keyCode: 113, repeat: false, bubbles: true}));
    document.dispatchEvent(new KeyboardEvent('keyup', {key: 'F2', keyCode: 113, bubbles: true}));
    const before = result.toggles;
    document.dispatchEvent(new KeyboardEvent('keydown', {key: 'F2', keyCode: 113, repeat: true, bubbles: true}));
    if (result.toggles !== before) return fail('F2 repeat toggled HUD');
    ++result.repeats;
    const hidden = document.documentElement.classList.contains('hud-hidden');
    if (hidden !== (result.toggles % 2 === 1)) return fail('native HUD visibility was not applied');
    publish();
    if (result.toggles < 12 && !result.error) setTimeout(cycle, 10);
    else if (!result.error) {
      emit({type: 'snapshot', protocolVersion: 1, uiScreen: 'City', cityActive: true, population: 100000,
        simulationPriority: true, demand: {values: [.6, .3, .1, .2]}});
      setTimeout(() => {
        const screen = document.getElementById('simulationPriorityScreen');
        const button = screen?.querySelector('button'), rect = button?.getBoundingClientRect();
        const hit = !!button && button.contains(document.elementFromPoint(rect.x + rect.width / 2, rect.y + rect.height / 2));
        const demand = [...document.querySelectorAll('#metroplexHudRoot .mp-hud-demand .mp-demand i')]
          .map(element => parseFloat(element.style.height));
        if (!screen?.classList.contains('active') || !hit || demand.length !== 4 || !demand.some(value => value > 0))
          return fail('simulation priority screen/demand contract: ' + JSON.stringify({hit, demand}));
        result.priority = true;
        publish();
      }, 20);
    }
  }
  publish();
})();
</script>'''


class ResultParser(HTMLParser):
    result: dict | None = None

    def handle_starttag(self, tag, attrs):
        if tag == 'html':
            value = dict(attrs).get('data-startup-contract')
            if value:
                self.result = json.loads(value)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundle-dir', required=True, type=Path)
    parser.add_argument('--browser', type=Path)
    args = parser.parse_args()
    browser = args.browser or next((path for path in [
        Path(os.environ.get('PROGRAMFILES(X86)', 'C:/Program Files (x86)')) / 'Microsoft/Edge/Application/msedge.exe',
        Path(os.environ.get('PROGRAMFILES', 'C:/Program Files')) / 'Google/Chrome/Application/chrome.exe',
        Path(shutil.which('chromium') or shutil.which('google-chrome') or '/nonexistent-browser'),
    ] if path.is_file()), None)
    if browser is None:
        raise RuntimeError('No Chromium browser found; pass --browser')
    bundle = args.bundle_dir.resolve()
    for name in ['metroplex-ui.js', 'metroplex-ui.css']:
        if not (bundle / name).is_file():
            raise RuntimeError(f'Missing built UI: {bundle / name}')
    page = (ROOT / 'workplace/final.html').read_text(encoding='utf-8')
    page = page.replace('<head>', '<head><base href="' + (ROOT / 'workplace').as_uri() + '/">' + BOOTSTRAP)
    page = page.replace('src="app/metroplex-ui.js"', 'src="' + (bundle / 'metroplex-ui.js').as_uri() + '"')
    page = page.replace('href="app/metroplex-ui.css"', 'href="' + (bundle / 'metroplex-ui.css').as_uri() + '"')
    with tempfile.TemporaryDirectory(prefix='metroplex-hud-browser-') as folder:
        temporary = Path(folder)
        fixture = temporary / 'startup.html'
        fixture.write_text(page, encoding='utf-8')
        result = subprocess.run([str(browser), '--headless', '--disable-gpu', '--no-first-run',
            '--allow-file-access-from-files', f'--user-data-dir={temporary / "profile"}',
            '--dump-dom', '--virtual-time-budget=3000', fixture.as_uri() + '?native=1'],
            capture_output=True, timeout=30)
        parsed = ResultParser()
        parsed.feed(result.stdout.decode('utf-8', errors='replace'))
        expected = {'ready': True, 'snapshot': True, 'hud': True, 'priority': True, 'toggles': 12, 'repeats': 12, 'error': ''}
        if result.returncode or parsed.result != expected:
            raise AssertionError(f'Browser exit={result.returncode}, contract={parsed.result}\n' +
                                 result.stderr.decode('utf-8', errors='replace')[-1200:])
        print('PASS: modular bridge installation, first authoritative HUD commit, 12 F2 toggles/repeats and visible priority demand')


if __name__ == '__main__':
    main()
