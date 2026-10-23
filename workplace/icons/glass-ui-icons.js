/* Metroplex original glass icon artwork. No external images, fonts or filters.
 * Decorates icon children only; existing buttons, labels and commands stay owned
 * by the product. Modern retains its original atlas and material-icon children.
 */
(() => {
  'use strict';
  if (typeof window === 'undefined' || window.MetroplexGlassIcons) return;

  // Each motif is a filled, small-size silhouette with independently colored
  // planes. Bare glyphs share the surrounding Glass surface.
  const motifs = Object.freeze({
    Roads: ['#328be2', '#214c95', '<path d="M18 49 27 15h10l9 34Z" fill="#18314e"/><path d="m27 15-9 34m19-34 9 34" stroke="#d9f3ff" stroke-width="2.2"/><path d="M32 18v7m0 7v6m0 7v4" stroke="#ffe8a4" stroke-width="2.8" stroke-linecap="round"/>'],
    Zoning: ['#279e91', '#267b83', '<path d="m15 24 16-9 17 9-16 10Z" fill="#c6f598"/><path d="m15 28 14 8v14l-14-8Z" fill="#58bdff"/><path d="m33 36 15-9v15l-15 9Z" fill="#ffcd76"/><path d="m17 24 14-8 14 8-14 8Z" fill="none" stroke="#efffdb" stroke-width="1.6"/>'],
    Electricity: ['#bd721b', '#ee7d32', '<path d="M35 12 18 35h12l-2 17 20-26H35l4-14Z" fill="@white" stroke="#fff5bd" stroke-width="1.3"/><path d="m34 19-9 13h9l-1 10 10-13H32Z" fill="#ffb33d" opacity=".48"/>'],
    Water: ['#168dc1', '#1873c9', '<path d="M32 12C27 20 18 29 18 37a14 14 0 0 0 28 0c0-8-9-17-14-25Z" fill="@white"/><path d="M25 30c-4 6-3 12 3 15" fill="none" stroke="#54cde9" stroke-width="4" stroke-linecap="round"/><ellipse cx="36" cy="30" rx="3" ry="6" fill="white" opacity=".8" transform="rotate(-30 36 30)"/>'],
    Education: ['#8656cf', '#7150c7', '<path d="m12 26 20-11 20 11-20 10Z" fill="@white"/><path d="M20 33v10q12 9 24 0V33l-12 7Z" fill="#e2dbff"/><path d="M49 28v16" stroke="#ffda80" stroke-width="2.6"/><circle cx="49" cy="46" r="3" fill="#ffda80"/>'],
    Healthcare: ['#159b92', '#148c98', '<path d="M24 20v-3q8-7 16 0v3" fill="none" stroke="#defcf7" stroke-width="3"/><rect x="15" y="21" width="34" height="29" rx="8" fill="@white"/><path d="M29 27h6v6h6v6h-6v6h-6v-6h-6v-6h6Z" fill="#139c92"/><path d="M19 24h26" stroke="white" stroke-opacity=".9" stroke-width="2"/>'],
    Fire: ['#dc6638', '#e54c4d', '<path d="M35 12c5 13-6 14 0 22 3-2 5-5 6-9 12 12 10 26-7 28-18 1-23-17-14-26 0 5 2 7 4 8-2-9 3-15 11-23Z" fill="@white"/><path d="M32 31c-2 9-8 8-7 15 1 8 14 8 15 0 0-4-4-7-5-10 0 4-2 5-3 5Z" fill="#ffb33f"/>'],
    Police: ['#4777d5', '#3755bd', '<path d="M32 13q9 6 18 7v13q-2 13-18 20Q16 46 14 33V20q9-1 18-7Z" fill="@white"/><path d="M32 19v26q11-6 12-14v-7Z" fill="#bdd7ff"/><path d="m24 31 6 6 12-13" fill="none" stroke="#4268b9" stroke-width="3.4" stroke-linecap="round" stroke-linejoin="round"/>'],
    Transport: ['#c8597d', '#bf466e', '<rect x="18" y="13" width="28" height="35" rx="9" fill="@white"/><rect x="22" y="20" width="20" height="13" rx="3" fill="#38587e"/><path d="M32 20v13" stroke="#b9e9ff" stroke-width="1.8"/><circle cx="25" cy="39" r="2.5" fill="#ffc965"/><circle cx="39" cy="39" r="2.5" fill="#ffc965"/><path d="m24 47-5 6m21-6 5 6M23 50h18" stroke="#ffe4e7" stroke-width="2.6" stroke-linecap="round"/>'],
    TreesNature: ['#479b4c', '#34936b', '<path d="M29 35h6v18h-6Z" fill="#9a633a"/><path d="M32 12 17 31h7l-11 13h38L40 31h7Z" fill="@white"/><path d="m32 18-8 12h8l-7 10h16l-9-12h7Z" fill="#98e5b4"/><path d="M21 51h23" stroke="#d2f3a5" stroke-width="3" stroke-linecap="round"/>'],
    Bulldozer: ['#af791d', '#c88a2d', '<path d="M15 32h28v13H15Z" fill="#f9a539"/><path d="M22 20h16l5 14H22Z" fill="@white"/><path d="M26 24h9l3 8H26Z" fill="#547b96"/><rect x="12" y="42" width="33" height="10" rx="5" fill="#3f5261"/><path d="M17 47h23" stroke="#afc4cf" stroke-width="2.2" stroke-dasharray="3 3"/><path d="M45 31h7v21h-7Z" fill="#ffebac"/><path d="m39 39 9 5" stroke="#f8d279" stroke-width="3"/>'],
    ProCamera: ['#647d9e', '#394462', '<path d="m22 19 4-6h13l4 6h7v29H14V19Z" fill="@white"/><rect x="12" y="20" width="40" height="29" rx="8" fill="#d8e2ef"/><circle cx="32" cy="34" r="13" fill="#25304e" stroke="#8a9bbb" stroke-width="2"/><circle cx="32" cy="34" r="9" fill="#3b7aaf"/><circle cx="32" cy="34" r="6" fill="#253858"/><ellipse cx="29" cy="29" rx="4" ry="2.8" fill="#c8f7ff"/><path d="M27 40q7 4 11-2" stroke="#73beef" stroke-width="2" fill="none"/><circle cx="46" cy="25" r="2" fill="#fcdf84"/>'],
    Settings: ['#6d839c', '#65758f', '<g fill="@white"><path d="m28 11 8 0 2 8 7-3 6 6-4 7 7 3-2 8-8 0-1 8-8 3-5-6-7 4-6-6 3-7-7-4 2-8 8 1Z"/><circle cx="32" cy="32" r="16"/></g><circle cx="32" cy="32" r="10" fill="#57728c"/><circle cx="32" cy="32" r="5" fill="#93dce9"/><path d="M23 23a13 13 0 0 1 18 0" stroke="white" stroke-width="1.7" fill="none" opacity=".8"/>'],
    Population: ['#a461bb', '#9160b5', '<circle cx="21" cy="26" r="6" fill="#ffd891"/><circle cx="43" cy="26" r="6" fill="#d4e8ff"/><path d="M11 45v-5q1-9 10-9t10 9v5Z" fill="#f9dca9"/><path d="M33 45v-5q1-9 10-9t10 9v5Z" fill="#c4dbfc"/><circle cx="32" cy="22" r="7" fill="@white"/><path d="M20 50v-8q1-11 12-11t12 11v8Z" fill="@white"/>'],
    Budget: ['#3a956b', '#359882', '<ellipse cx="32" cy="35" rx="20" ry="18" fill="#397e65"/><ellipse cx="32" cy="31" rx="20" ry="18" fill="#fbdc86" stroke="#fff1bf" stroke-width="2"/><ellipse cx="32" cy="31" rx="15" ry="13" fill="#f6c65c"/><path d="m25 23 7 9 7-9m-7 9v10m-9-9h18m-18 5h18" fill="none" stroke="#8b6028" stroke-width="2.6" stroke-linecap="round"/>'],
    BuildingsPlus: ['#288fb6', '#3d7cbd', '<path d="M15 25h13v24H15Zm14-11h18v35H29Z" fill="@white"/><path d="M19 29h5m-5 7h5m9-16h10m-10 7h10m-10 7h10" stroke="#70a9ce" stroke-width="3"/><path d="M11 49h36" stroke="#d0f5ff" stroke-width="3" stroke-linecap="round"/><circle cx="45" cy="45" r="12" fill="#1bbfa4" stroke="#cefff5" stroke-width="1.4"/><path d="M45 38v14m-7-7h14" stroke="white" stroke-width="3.2" stroke-linecap="round"/>'],
    Statistics: ['#815bcc', '#6553b3', '<path d="M15 46V34h8v12Zm13 0V25h8v21Zm13 0V15h8v31Z" fill="@white"/><path d="m16 28 14-9 9 2 10-10" stroke="#ffe28d" stroke-width="2.6" fill="none" stroke-linecap="round"/><path d="M13 50h39" stroke="#d9d0ff" stroke-width="2"/>'],
    Overview: ['#2c929e', '#4777aa', '<path d="M14 30h10v20H14Zm13-14h14v34H27Zm17 9h8v25h-8Z" fill="@white"/><path d="M30 22h8m-8 7h8m-8 7h8m-21 0h4m26-5h3" stroke="#87b9c8" stroke-width="2.5"/><path d="M11 51h43" stroke="#dbffed" stroke-width="2.6"/>'],
    Save: ['#367fd0', '#426db5', '<path d="M15 14h29l7 7v30H15Z" fill="@white"/><path d="M23 14h18v14H23Z" fill="#7494bf"/><path d="M35 16v9" stroke="#d5eeff" stroke-width="3"/><rect x="22" y="35" width="23" height="16" rx="3" fill="#bad6f7"/><path d="M27 40h13m-13 5h13" stroke="white" stroke-width="2"/>'],
    Advisor: ['#b57b24', '#d99a37', '<path d="M22 32a14 14 0 1 1 20 0q-5 5-5 11H27q0-6-5-11Z" fill="@white"/><path d="M28 47h8m-7 5h6" stroke="#d4e7f6" stroke-width="3" stroke-linecap="round"/><path d="m26 28 6 5 6-5m-6 5v9" stroke="#e3a340" stroke-width="2.4" fill="none"/><path d="M19 12 15 8m30 4 4-4M11 24H7m46 0h4" stroke="#fff3c5" stroke-width="2.2" stroke-linecap="round"/>'],
    Terrain: ['#718a40', '#648e71', '<path d="m9 46 16-26 10 14 8-12 13 24Z" fill="#baded9"/><path d="m9 46 16-26 10 14 8-12 13 24Z" fill="none" stroke="#e9fff1" stroke-width="2" stroke-linejoin="round"/><path d="m25 20-6 10 6-2 5 3Zm18 2-5 8 5-2 5 3Z" fill="white"/><path d="M10 48h45" stroke="#e6efa5" stroke-width="3"/>'],
    Route: ['#597dd4', '#626abb', '<path d="M21 18v18q0 10 10 10t10-10V23" stroke="#dcf6ff" stroke-width="7" stroke-linecap="round" fill="none"/><circle cx="21" cy="18" r="7" fill="#9affd2" stroke="white" stroke-width="2"/><circle cx="41" cy="22" r="7" fill="#ffcf84" stroke="white" stroke-width="2"/>'],
    Search: ['#4589ba', '#4f7cad', '<circle cx="28" cy="27" r="13" fill="#86c4dd" stroke="#f5fcff" stroke-width="5"/><path d="m38 37 12 12" stroke="#e3efff" stroke-width="7" stroke-linecap="round"/><path d="M22 22q5-4 10-1" stroke="white" stroke-width="2" fill="none" stroke-linecap="round"/>'],
    Load: ['#b77f2b', '#ca934c', '<path d="M12 21h16l5 5h19v25H12Z" fill="#e3a44e"/><path d="M12 28h43l-5 23H12Z" fill="@white"/><path d="M32 18v18m-6-6 6 6 6-6" stroke="#a17a43" stroke-width="3.2" fill="none" stroke-linecap="round" stroke-linejoin="round"/>'],
    Information: ['#3388d5', '#4b83c8', '<circle cx="32" cy="21" r="4" fill="white"/><path d="M28 29h7v18h-7m-2 0h13" stroke="#f7fcff" stroke-width="3.5" stroke-linecap="round" fill="none"/>'],
    Pause: ['#5b8fa9', '#5f86a8', '<rect x="20" y="18" width="8" height="30" rx="3" fill="@white"/><rect x="36" y="18" width="8" height="30" rx="3" fill="@white"/>'],
    Play: ['#36977d', '#389885', '<path d="M24 16q-3-2-3 3v28q0 5 4 3l23-15q3-2 0-5Z" fill="@white"/>'],
    FastForward: ['#438f89', '#438e9b', '<path d="m17 20 17 12-17 12Zm18 0 17 12-17 12Z" fill="@white" stroke="#f6fffa" stroke-width="1.3" stroke-linejoin="round"/>'],
    Close: ['#946c9d', '#826c9c', '<path d="m22 22 20 20m0-20L22 42" stroke="#fff9ff" stroke-width="6" stroke-linecap="round"/>'],
    Back: ['#5b83bd', '#6282b9', '<path d="M45 32H18m12-12L18 32l12 12" stroke="#f7fbff" stroke-width="5" stroke-linecap="round" stroke-linejoin="round" fill="none"/>'],
    Confirm: ['#429169', '#429970', '<path d="m18 32 10 11 20-23" stroke="#f8ffef" stroke-width="6" stroke-linecap="round" stroke-linejoin="round" fill="none"/>'],
    Warning: ['#b77a27', '#d28c48', '<path d="m32 13 22 37H10Z" fill="@white" stroke="#fff3cc" stroke-width="1.6" stroke-linejoin="round"/><path d="M32 25v11" stroke="#aa7843" stroke-width="3.5" stroke-linecap="round"/><circle cx="32" cy="43" r="2.3" fill="#aa7843"/>'],
    Time: ['#6381b8', '#5d719f', '<circle cx="32" cy="32" r="19" fill="@white"/><path d="M32 19v14l10 6" stroke="#547aab" stroke-width="3.4" stroke-linecap="round" fill="none"/><path d="M19 19h1m24 0h1M19 45h1m24 0h1" stroke="#a1b8cf" stroke-width="2"/>'],
    Weather: ['#268ded', '#4a87cf', '<circle cx="41" cy="22" r="11" fill="#ffe59a"/><path d="M20 46a10 10 0 0 1-1-20 12 12 0 0 1 23 0 10 10 0 0 1 0 20Z" fill="@white"/><path d="M21 45h21" stroke="#d5eafa" stroke-width="2"/>'],
    Garbage: ['#568b68', '#648a82', '<path d="M20 23h24l-2 28H22Z" fill="@white"/><path d="M18 20h28m-19-5h10" stroke="#f2fff5" stroke-width="4" stroke-linecap="round"/><path d="M28 29v16m8-16v16" stroke="#8ebaaa" stroke-width="2.5" stroke-linecap="round"/>'],
    WaterSewage: ['#3f8b84', '#4d6f7c', '<path d="M10 22h20v12H10Z" fill="@white"/><path d="M30 18h6v20h-6Z" fill="#cfe3e6"/><path d="M36 26h12q6 0 6 6v8h-10v-4q0-2-2-2h-6Z" fill="@white"/><path d="M10 26h20m6 4h12" stroke="#7aa9ad" stroke-width="2"/><path d="M49 44c-2 4-5 6-5 9a5 5 0 0 0 10 0c0-3-3-5-5-9Z" fill="#9b8a5c" stroke="#efe3bd" stroke-width="1.4"/>'],
    District: ['#4d8f6a', '#3d7a8e', '<path d="m10 18 14-6 16 6 14-6v34l-14 6-16-6-14 6Z" fill="@white"/><path d="M24 12v34m16-28v34" stroke="#b9d3cc" stroke-width="2"/><path d="m15 30 9-6 10 5 6 10-9 4-11-3Z" fill="#7fd0a6" fill-opacity=".55" stroke="#2f7d62" stroke-width="2.4" stroke-dasharray="4 2.5" stroke-linejoin="round"/><circle cx="27" cy="33" r="3" fill="#ffcf6e"/>'],
    Pollution: ['#7c7a5e', '#6b6f62', '<path d="M18 50V28h8v22Zm12 0V20h8v30Z" fill="#cfd4cc"/><path d="M12 50h40" stroke="#e8ecd8" stroke-width="3" stroke-linecap="round"/><path d="M22 22a6 6 0 0 1 7-9 8 8 0 0 1 14 2 6 6 0 0 1 2 11H24a5 5 0 0 1-2-4Z" fill="@white"/><circle cx="30" cy="18" r="2" fill="#9a9a7c"/><circle cx="38" cy="21" r="2" fill="#9a9a7c"/>'],
    Noise: ['#9a5fa8', '#7e5a9c', '<path d="M12 26h9l12-10v32L21 38h-9Z" fill="@white"/><path d="M39 24q5 8 0 16m6-22q9 14 0 28" stroke="#f3dcff" stroke-width="3.4" fill="none" stroke-linecap="round"/>'],
    CityCenter: ['#3d8fb0', '#3f6fa6', '<circle cx="32" cy="32" r="18" fill="none" stroke="@white" stroke-width="5"/><path d="M32 8v10m0 28v10M8 32h10m28 0h10" stroke="@white" stroke-width="4.5" stroke-linecap="round"/><circle cx="32" cy="32" r="6" fill="#ffd37a" stroke="#fff5d6" stroke-width="1.6"/>'],
    Employment: ['#a37754', '#aa7968', '<path d="M24 22v-6h16v6" stroke="#fff0df" stroke-width="3" fill="none"/><rect x="13" y="23" width="38" height="27" rx="6" fill="@white"/><path d="M14 33q18 9 36 0" stroke="#ccab8d" stroke-width="2" fill="none"/><rect x="29" y="32" width="6" height="8" rx="1.5" fill="#c39a74"/>'],
  });
  const aliases = Object.freeze({
    Buildings: 'Overview', BuildingsPlus: 'BuildingsPlus', direct_building: 'BuildingsPlus',
    'direct-building': 'BuildingsPlus', DirectBuilding: 'BuildingsPlus',
    Money: 'Budget', Coins: 'Budget', People: 'Population', Trend: 'Statistics',
    Tax: 'Budget', Debt: 'Budget',
    Rail: 'Transport', Train: 'Transport', Metro: 'Transport', Bus: 'Transport', Station: 'Transport',
    Depot: 'Transport', Stop: 'Transport', TransitRouteMap: 'Route',
    Passenger: 'Population', Capacity: 'Population', InfoViewPopulation: 'Population',
    InfoViewEmployment: 'Employment', InfoViewPollution: 'Pollution', InfoViewNoise: 'Noise', Residential: 'Overview',
    Commercial: 'Overview', Office: 'Overview', Industrial: 'Overview', Tiles: 'Zoning',
    StatusInfoViews: 'Information', Help: 'Information',
    CivicServices: 'Overview', InfoViewServices: 'Overview', InfoViewTransit: 'Route',
    InfoViewTraffic: 'Roads', InfoViewLandValue: 'Budget', InfoViewDemand: 'Statistics',
    Demand: 'Statistics', Temperature: 'Weather', Speed: 'Time',
  });
  // Color-only construction prototype; other contexts keep adopted B exactly.
  const constructionPaint = Object.freeze({"Roads":{"#18314e":"#7199b4","#d9f3ff":"#b6c8d2","#ffe8a4":"#e0e5e9"},"Zoning":{"#c6f598":"#88c9a0","#58bdff":"#76a6be","#ffcd76":"#cbb986","#efffdb":"#c1d7c4"},"Transport":{"@white":"#d590a5","#38587e":"#405266","#b9e9ff":"#9cb4c6","#ffc965":"#d9c18a","#ffe4e7":"#d1b5bf"},"Electricity":{"@white":"#f1c45f","#fff5bd":"#d9b663","#ffb33d":"#c59642"},"Water":{"@white":"#66c0df","#54cde9":"#3187af","white":"#b7dbe7"},"Fire":{"@white":"#e58c69","#ffb33f":"#edc68a"},"Police":{"@white":"#7898d6","#bdd7ff":"#4e70b2","#4268b9":"#dce5f1"},"Healthcare":{"@white":"#f7fafc","#defcf7":"#edf3f7","#139c92":"#df4652","white":"#ffffff"},"Education":{"@white":"#b09ad8","#e2dbff":"#8876ad","#ffda80":"#c7b7df"},"TreesNature":{"@white":"#7bbd88","#98e5b4":"#4f906b","#9a633a":"#987350","#d2f3a5":"#a5b88e"},"Terrain":{"#baded9":"#819dad","#e9fff1":"#45596b","white":"#e6edf1","#e6efa5":"#718b9b"},"Bulldozer":{"#f9a539":"#dcb36c","@white":"#d3b57f","#547b96":"#425a69","#3f5261":"#344650","#afc4cf":"#8c9ca5","#ffebac":"#c49a55","#f8d279":"#b39767"},"BuildingsPlus":{"@white":"#92b5cf","#70a9ce":"#4c6a80","#d0f5ff":"#b5c9d3","#1bbfa4":"#429f91","#cefff5":"#a2cbbf","white":"#e1efeb"}});
  // A small chroma lift in vector paint only. Whites and low-chroma neutrals
  // retain their bytes; no page/image filter changes the underlying scene.
  function vividPaint(color) {
    const rgb = [1, 3, 5].map(i => parseInt(color.slice(i, i + 2), 16));
    if (Math.max(...rgb) - Math.min(...rgb) < 24) return color;
    const gray = rgb[0] * .2126 + rgb[1] * .7152 + rgb[2] * .0722;
    return '#' + rgb.map(c => Math.max(0, Math.min(255,
      Math.round(gray + (c - gray) * 1.12))).toString(16).padStart(2, '0')).join('');
  }
  let serial = 0;
  function canonical(name) {
    return Object.hasOwn(motifs, name) ? name : Object.hasOwn(aliases, name) ? aliases[name] : null;
  }
  function markup(name, prefix, bare = false) {
    const key = canonical(name);
    if (!key) return null;
    const id = prefix || 'mp-glass-icon-' + (++serial);
    if (!/^[A-Za-z][A-Za-z0-9_-]*$/.test(id)) throw new TypeError('Invalid SVG ID prefix');
    const [light, dark, shape] = motifs[key];
    // Preserve motif coordinates and viewport. A quiet outline separates the
    // bare filled silhouettes from Glass in every supported icon context.
    let ink = bare ? shape.replace(/stroke-width="([0-9.]+)"/g,
      (_, width) => `stroke-width="${Math.max(Number(width), 2.5)}"`) : shape;
    if (bare && constructionPaint[key]) {
      const colors = constructionPaint[key];
      ink = ink.replace(/(fill|stroke)="([^"]+)"/g,
        (attribute, kind, color) => Object.hasOwn(colors, color) ? `${kind}="${colors[color]}"` : attribute);
    }
    if (bare) ink = ink.replace(/(fill|stroke)="(#[0-9a-fA-F]{6})"/g,
      (_, kind, color) => `${kind}="${vividPaint(color)}"`);
    // All Glass contexts use bare artwork; the surrounding bar owns its glass.
    // Opaque colored tile separates the glyph from moving world/refraction.
    // One quiet edge replaces the old concentric lens and hairline glints.
    return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" width="64" height="64" aria-hidden="true" focusable="false" class="glass-polish-icon" data-glass-artwork="${key}">
<defs><linearGradient id="${id}-base" x1=".18" y1="0" x2=".7" y2="1"><stop stop-color="${light}"/><stop offset="1" stop-color="${dark}"/></linearGradient><linearGradient id="${id}-white" x1="0" y1="0" x2=".4" y2="1"><stop stop-color="#ffffff"/><stop offset="1" stop-color="#e9f1fa"/></linearGradient></defs>
${bare ? '' : `<rect x="3" y="5" width="58" height="58" rx="14" fill="#07192d" opacity=".28"/><rect x="3" y="2" width="58" height="58" rx="14" fill="url(#${id}-base)" stroke="#142c48" stroke-opacity=".55" stroke-width="1.2"/>
<path d="M17 3h30" fill="none" stroke="white" stroke-opacity=".22" stroke-width="1.2" stroke-linecap="round"/>`}
<g stroke-linejoin="round"${bare ? ' stroke="#14243b" stroke-width="2.5" paint-order="stroke fill"' : ''}>${ink.replaceAll('@white', `url(#${id}-white)`)}</g></svg>`;
  }

  // Isolate the exact original vector artwork from the page's global style and
  // localization walks. Each canonical image document owns its fixed gradient
  // IDs; repeated instances share a cached data URI, never a page paint server.
  const imageCache = new Map();
  function imageMarkup(name, bare = false) {
    const key = canonical(name);
    if (!key) return null;
    const cacheKey = key + (bare ? ':bare' : ':tile');
    let uri = imageCache.get(cacheKey);
    if (!uri) {
      uri = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(markup(key, 'mp-glass-cached-' + key + (bare ? '-bare' : ''), bare));
      imageCache.set(cacheKey, uri);
    }
    return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" width="64" height="64" aria-hidden="true" focusable="false" class="glass-polish-icon" data-glass-artwork="${key}"><image x="0" y="0" width="64" height="64" preserveAspectRatio="xMidYMid meet" href="${uri}"/></svg>`;
  }

  let observer, style, started = false;
  const selector = '[data-ui-icon]';
  const live = () => ['glass', 'glass-low'].includes(document.body?.dataset.materialTheme);
  function clear(element) {
    // Remove only this module's children and its marker. Never touch existing
    // material-icon nodes, atlas classes/styles, labels or event listeners.
    for (const child of [...element.children]) {
      if (child.matches('svg.glass-polish-icon[data-glass-artwork]')) child.remove();
    }
    element.removeAttribute('data-glass-polish-icon');
  }
  function decorate(element) {
    const name = element.dataset.uiIcon;
    const key = name === 'Buildings' && element.closest('.tool-direct-construction')
      ? 'BuildingsPlus' : canonical(name);
    if (!live() || !key) {
      if (element.hasAttribute('data-glass-polish-icon')) clear(element);
      return;
    }
    const existing = [...element.children].find(child => child.matches('svg.glass-polish-icon'));
    if (element.getAttribute('data-glass-polish-icon') === name && existing?.dataset.glassArtwork === key) return;
    clear(element);
    const parsed = new DOMParser().parseFromString(imageMarkup(key, true), 'image/svg+xml');
    if (parsed.querySelector('parsererror')) return; // Original atlas stays visible on failure.
    element.appendChild(document.importNode(parsed.documentElement, true));
    element.setAttribute('data-glass-polish-icon', name);
  }
  function refresh(root = document) {
    if (root instanceof Element && root.matches(selector)) decorate(root);
    root.querySelectorAll?.(selector).forEach(decorate);
  }
  function start() {
    if (started || !document.body) return;
    started = true;
    style = document.createElement('style');
    style.dataset.glassPolishIcons = 'true';
    style.textContent = `
      .glass-polish-icon { display:none; pointer-events:none; }
      body:is([data-material-theme="glass"],[data-material-theme="glass-low"]) [data-ui-icon][data-glass-polish-icon] {
        position:relative; background-color:transparent; mask-image:none; -webkit-mask-image:none;
        filter:none;
      }
      body:is([data-material-theme="glass"],[data-material-theme="glass-low"]) [data-ui-icon][data-glass-polish-icon] > .material-icon { display:none; }
      body:is([data-material-theme="glass"],[data-material-theme="glass-low"]) [data-ui-icon][data-glass-polish-icon] > .glass-polish-icon {
        display:block; position:absolute; inset:0; width:100%; height:100%; overflow:visible; pointer-events:none;
      }
      @media (forced-colors:active) {
        body:is([data-material-theme="glass"],[data-material-theme="glass-low"]) [data-ui-icon][data-glass-polish-icon] > .glass-polish-icon { display:none; }
        body:is([data-material-theme="glass"],[data-material-theme="glass-low"]) [data-ui-icon][data-glass-polish-icon] {
          background-color:CanvasText; mask-image:var(--ui-icon-image); -webkit-mask-image:var(--ui-icon-image);
        }
      }`;
    document.head.appendChild(style);
    refresh();
    document.addEventListener('metroplex:themechange', () => refresh());
    observer = new MutationObserver(records => {
      for (const record of records) {
        if (record.type === 'attributes') {
          if (record.target === document.body) refresh();
          else decorate(record.target);
        } else {
          if (record.target instanceof Element && record.target.matches(selector)) decorate(record.target);
          for (const node of record.addedNodes) if (node instanceof Element) refresh(node);
        }
      }
    });
    observer.observe(document.body, {subtree:true, childList:true, attributes:true,
                                     attributeFilter:['data-ui-icon', 'data-material-theme']});
  }
  window.MetroplexGlassIcons = Object.freeze({version:1, names:Object.freeze(Object.keys(motifs)),
    aliases, canonical, markup, refresh});
  if (typeof document !== 'undefined') {
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start, {once:true});
    else start();
  }
})();
