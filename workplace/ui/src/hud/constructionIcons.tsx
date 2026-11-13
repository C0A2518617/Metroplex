import type { CompactItem } from "../components/CompactConstructionTray";

// Pictures for the icon-only build menu. Category and item ids come from
// the construction trays; anything not listed falls back to the feature's
// icon so a new item still renders as a recognizable tile.

const atlas = (name: string, size = 24) =>
  <span className="mp-ic" data-ui-icon={name} data-ui-icon-size={String(size)} aria-hidden="true"
    style={{ width: size, height: size }} />;

const svg = (body: string) =>
  <svg className="mp-build-glyph" viewBox="0 0 24 24" aria-hidden="true" dangerouslySetInnerHTML={{ __html: body }} />;

/** Top-down lane drawing used for road categories and items. */
function laneThumb(lanes: number, median = false, oneWay = false, station = false) {
  const W = 64, H = 48, side = 6, med = median ? 5 : 0;
  const roadH = H - side * 2, laneH = (roadH - med) / lanes;
  const pavement = station ? "#a9896f" : "#8e97a2";
  let s = `<rect width="${W}" height="${H}" fill="${pavement}"/><rect y="${side}" width="${W}" height="${roadH}" fill="#3a414e"/>`;
  let y = side;
  for (let i = 0; i < lanes; i++) {
    if (median && i === lanes / 2) { s += `<rect y="${y}" width="${W}" height="${med}" fill="#5f7d54"/>`; y += med; }
    y += laneH;
    if (!station && i < lanes - 1 && !(median && i === lanes / 2 - 1)) {
      const centre = lanes % 2 === 0 && i === lanes / 2 - 1;
      s += centre ? `<rect y="${y - .8}" width="${W}" height="1.6" fill="#f2c94c"/>`
        : `<line x1="0" x2="${W}" y1="${y}" y2="${y}" stroke="#e8edf2" stroke-dasharray="5 4"/>`;
    }
  }
  if (oneWay) s += `<path d="M24 ${H / 2}h14m-4-3 4 3-4 3" stroke="#e8edf2" stroke-width="1.4" fill="none"/>`;
  if (station) s += '<path d="M27 10h10m-10 7h10m-10 7h10m-10 7h10m-10 7h10" stroke="#e8dfce" stroke-width="3"/>';
  return <svg className="mp-build-thumb" viewBox={`0 0 ${W} ${H}`} aria-hidden="true" dangerouslySetInnerHTML={{ __html: s }} />;
}

/** Top-down rail drawing: sleepers and rails for one, two or four tracks. */
function trackThumb(tracks: 1 | 2 | 4) {
  const W = 64, H = 48;
  let s = `<rect width="${W}" height="${H}" fill="#2f3a2c"/>`;
  const centres = tracks === 1 ? [24] : tracks === 2 ? [15, 33] : [6, 18, 30, 42];
  for (const y of centres) {
    s += `<rect y="${y - 6}" width="${W}" height="12" fill="#6d6458"/>`;
    for (let x = 2; x < W; x += 6) s += `<rect x="${x}" y="${y - 6}" width="3" height="12" fill="#4a3a2c"/>`;
    s += `<rect y="${y - 3.5}" width="${W}" height="1.6" fill="#d7dde3"/><rect y="${y + 2}" width="${W}" height="1.6" fill="#d7dde3"/>`;
  }
  return <svg className="mp-build-thumb" viewBox={`0 0 ${W} ${H}`} aria-hidden="true" dangerouslySetInnerHTML={{ __html: s }} />;
}

function stationThumb(layout: "local" | "island" | "central") {
  const W = 64, H = 48, len = layout === "central" ? 58 : layout === "island" ? 50 : 34;
  const x = (W - len) / 2;
  let s = `<rect width="${W}" height="${H}" fill="#2f3a2c"/>`;
  const tracks = layout === "central" ? [9, 19, 29, 39] : [17, 31];
  for (const y of tracks) s += `<rect y="${y - 1.5}" width="${W}" height="3" fill="#8b8f95"/>`;
  const platforms = layout === "central" ? [[12, 4], [32, 4]] :
    layout === "island" ? [[20.5, 7]] : [[10, 4], [34, 4]];
  for (const [y, h] of platforms) s += `<rect x="${x}" y="${y}" width="${len}" height="${h}" rx="1" fill="#e2d6b8"/>`;
  if (layout === "island") {
    s += `<rect x="28" y="7" width="8" height="34" rx="1" fill="#6fb6d9"/>`;
    s += `<path d="M19 8h9M19 40h9" stroke="#adc2c9" stroke-width="4"/>`;
  } else s += `<rect x="26" y="${layout === "central" ? 2 : 5}" width="12" height="4" rx="1" fill="#6fb6d9"/>`;
  return <svg className="mp-build-thumb" viewBox={`0 0 ${W} ${H}`} aria-hidden="true" dangerouslySetInnerHTML={{ __html: s }} />;
}

const RAIL_ICON: Record<string, string> = {
  track: '<path d="M8 2 6 22M16 2l2 20"/><path d="M5.5 6h13M5.2 10.5h13.6M4.8 15h14.4M4.4 19.5h15.2"/>',
  station: '<path d="M3 9h18M5 9v11M19 9v11M3 20h18"/><path d="M8 13h8v4H8z"/><path d="M6 9l6-5 6 5"/>',
  service: '<circle cx="5" cy="18" r="2.4"/><circle cx="19" cy="6" r="2.4"/><path d="M7 16.5c4-1 3-8 10-9"/><circle cx="12" cy="11.5" r="1.6"/>',
};
const REGIONAL_ICON: Record<string, string> = {
  bus: '<rect x="5" y="3" width="14" height="16" rx="3"/><path d="M5 8h14M8 19v2M16 19v2M8 15h.1M16 15h.1"/>',
  busStop: '<rect x="4" y="5" width="12" height="13" rx="2"/><path d="M4 10h12M7 18v2M13 18v2M7 15h.1M13 15h.1M20 4v17M18 4h4"/>',
  line: '<circle cx="5" cy="18" r="2.3"/><circle cx="19" cy="6" r="2.3"/><path d="M7 17c5 0 2-10 10-10M10 14h4"/>',
  external: '<path d="M2 18c2-1 3-1 5 0s3 1 5 0 3-1 5 0 3 1 5 0M4 12h12l-2 4H6zM8 12V8h4l2 4M18 3l1 4 3 2-3 1-1 4-1-4-3-1 3-2z"/>',
  harbor: '<path d="M3 16h18l-3 4H7zM7 16v-5h7l3 5M10 11V7h3v4M2 22c2-1 3-1 5 0s3 1 5 0 3-1 5 0 3 1 5 0"/>',
  airfield: '<path d="M12 2c1 0 1.5 1 1.5 2v5l7 4v2l-7-2v5l2.5 1.5V21L12 20l-4 1v-1.5L10.5 18v-5l-7 2v-2l7-4V4c0-1 .5-2 1.5-2z"/>',
  cargoPort: '<path d="M4 17V4h15M7 17V8M4 4l3 4 4-4M17 4v6M14 10h6v4h-6zM2 19h20M2 22h6m3 0h5m3 0h3"/>',
  regionalAirport: '<path d="M4 3h6v18H4zM7 5v2m0 3v3m0 3v3M14 7h6l-1 4h-4zM16 11v9m2-9v9m-4 0h6"/>',
};
const ROAD_ICON: Record<string, string> = {
  local: '<path d="M10 3 8.5 21M14 3l1.5 18"/>',
  collector: '<path d="M8 3 5 21M16 3l3 18"/><path d="M12 4v3M12 10.5v3M12 17v3"/>',
  arterial: '<path d="M6 3 2.5 21M18 3l3.5 18"/><path d="M10.5 4v16M13.5 4v16"/>',
  highway: '<path d="M4 12h14M14 7l5 5-5 5"/><path d="M4 7h6M4 17h6"/>',
  custom: '<path d="M8 3 5 21M16 3l3 18"/><circle cx="12" cy="12" r="3.2"/>',
};
const ZONE_COLOR: Record<string, [string, string]> = {
  residential: ["#4fd18b", "R"], commercial: ["#4ea8ff", "C"], industrial: ["#f2b23c", "I"], office: ["#b48cff", "O"],
};
const BUILD_ICON: Record<string, string> = {
  power: "Electricity", water: "Water", telecom: "Route", fire: "Fire", police: "Police",
  healthcare: "Healthcare", education: "Education", parks: "TreesNature", other: "Garbage",
};
const TERRAIN_ICON: Record<string, string> = {
  Raise: '<path d="M2 19l6-8 4 5 3-4 7 7z"/><path d="M12 9V3M9 6l3-3 3 3"/>',
  Lower: '<path d="M2 19l6-8 4 5 3-4 7 7z"/><path d="M12 3v6M9 6l3 3 3-3"/>',
  Level: '<path d="M3 16h18M3 12h18"/><path d="M6 8h12"/>',
  Smooth: '<path d="M3 16c4-8 7 4 11-3s5-3 7-3"/>',
  Slope: '<path d="M3 19 21 7v12z"/>',
};
const COAST_PROP_ICON: Record<string, string> = {
  "prop.Driftwood": '<path d="M3 17 20 8M5 16l2 3M11 13 9 8M15 11l4 2"/>',
  "prop.SandFence": '<path d="M3 20V5M21 20V5M7 19V7M11 19V7M15 19V7M19 19V7M2 10h20M2 16h20"/>',
  "prop.BeachSign": '<path d="M12 20V13M5 4h14v9H5zM8 7h8M8 10h5"/>',
  "prop.Tetrapod": '<circle cx="12" cy="12" r="2.5"/><path d="M12 10V3h3l-1 7M10 13l-6 5 2 3 6-6M14 13l6 5-2 3-6-6"/>',
  "prop.FishingBoat": '<path d="M3 12h18l-3 6H7zM7 12V9h8l3 3M11 9V5h4v4"/>',
  "prop.Boardwalk": '<path d="M3 7h18v10H3zM6 7v10M9 7v10M12 7v10M15 7v10M18 7v10"/>',
};
export const FEATURE_ICON: Record<string, string> = {
  roads: "Roads", zones: "Zoning", build: "Buildings", demolish: "Bulldozer", terrain: "Terrain",
  area: "District", municipality: "District", props: "TreesNature", transit: "Rail", direct: "Buildings",
};

/** Tier 2: one picture per category. */
export function CategoryGlyph({ feature, id, label }: { feature: string; id: string; label: string }) {
  if (feature === "roads" && ROAD_ICON[id]) return svg(ROAD_ICON[id]);
  if (feature === "zones" && id === "smart") return svg('<rect x="3" y="3" width="8" height="8" rx="1.5"/><rect x="13" y="13" width="8" height="8" rx="1.5"/><path d="M17 2.5l1 2.6 2.6 1-2.6 1-1 2.6-1-2.6-2.6-1 2.6-1z"/><path d="M7 13l.9 2.2 2.2.9-2.2.9L7 19.2l-.9-2.2-2.2-.9 2.2-.9z"/>');
  if (feature === "zones" && ZONE_COLOR[id]) {
    const [color, letter] = ZONE_COLOR[id];
    return <span className="mp-build-zone" style={{ background: color }} aria-hidden="true">{letter}</span>;
  }
  if (feature === "build" && BUILD_ICON[id]) return atlas(BUILD_ICON[id]);
  if (feature === "transit" && REGIONAL_ICON[id]) return svg(REGIONAL_ICON[id]);
  if (feature === "transit" && RAIL_ICON[id]) return svg(RAIL_ICON[id]);
  // Direct construction filters by use: the zone colours, or every building.
  if (feature === "direct") {
    const use = ({ "0": "residential", "1": "commercial", "2": "industrial", "4": "office" } as Record<string, string>)[id];
    if (use) return <span className="mp-build-zone" style={{ background: ZONE_COLOR[use][0] }} aria-hidden="true">{ZONE_COLOR[use][1]}</span>;
  }
  if (FEATURE_ICON[feature]) return atlas(FEATURE_ICON[feature]);
  return <span className="mp-build-initial" aria-hidden="true">{label.slice(0, 1)}</span>;
}

const pips = (count: number) => count > 0
  ? <span className="mp-build-pips" aria-hidden="true">{Array.from({ length: Math.min(4, count) }, (_, i) => <i key={i} />)}</span> : null;

/** Tier 3: thumbnail when the tray has one, otherwise a drawing chosen from the item id. */
export function ItemGlyph({ feature, item }: { feature: string; item: CompactItem }) {
  if (item.thumbnail) {
    const icon = item.id.includes("fire") ? "Fire" : item.id.includes("police") ? "Police" :
      item.id.includes("hospital") ? "Healthcare" : item.id.includes("school") ? "Education" : FEATURE_ICON[feature] ?? "Buildings";
    return <span className="mp-build-picture-fallback">{atlas(icon, 26)}
      <img className="mp-build-thumb" src={item.thumbnail} alt="" loading="lazy"
        onError={event => { event.currentTarget.hidden = true; }} />
    </span>;
  }
  const id = item.id;
  if (feature === "transit" && REGIONAL_ICON[id]) return svg(REGIONAL_ICON[id]);
  if (COAST_PROP_ICON[id]) return svg(COAST_PROP_ICON[id]);
  const road: Record<string, [number, boolean, boolean]> = {
    "road.local": [2, false, false], "road.narrow": [1, false, true], "road.collector": [4, false, false],
    "road.arterial": [6, true, false], "road.highway": [4, true, false],
  };
  if (road[id]) return laneThumb(...road[id]);
  if (id === "road.station") return laneThumb(2, false, false, true);
  if (id === "road.builder") return svg(ROAD_ICON.custom);
  if (id === "rail.track.single" || id === "rail.track.double" || id === "rail.track.quad") return trackThumb(id === "rail.track.single" ? 1 : id === "rail.track.quad" ? 4 : 2);
  if (id === "rail.station.local") return stationThumb("local");
  if (id === "rail.station.island") return stationThumb("island");
  if (id === "rail.station.central") return stationThumb("central");
  if (id === "rail.depot") return svg('<path d="M3 21V10l9-6 9 6v11"/><path d="M7 21v-7h10v7"/><path d="M9 17h6"/>');
  if (id.startsWith("asset:")) return <>{laneThumb(2)}<span className="mp-build-star" aria-hidden="true">★</span></>;
  // Smart zoning presets: one colour band per use the preset allows.
  const preset = /^auto\.([RCIO]+)$/.exec(id);
  if (preset) {
    const use = { R: "residential", C: "commercial", I: "industrial", O: "office" } as const;
    return <span className="mp-build-bands" aria-hidden="true">{[...preset[1]].map(letter =>
      <i key={letter} style={{ background: ZONE_COLOR[use[letter as keyof typeof use]][0] }}>{letter}</i>)}</span>;
  }
  const zone = /^zone\.(\w+)\.(\d+)$/.exec(id);
  if (zone) {
    const index = Number(zone[2]);
    if (index === 0) return <span className="mp-build-clear" aria-hidden="true">{atlas("Bulldozer", 22)}</span>;
    return <span className="mp-build-swatch" style={{ background: item.accent ?? ZONE_COLOR[zone[1]]?.[0] }} aria-hidden="true">
      {ZONE_COLOR[zone[1]]?.[1]}{pips(index)}</span>;
  }
  const terrain = /^terrain\.(\w+)$/.exec(id);
  if (terrain && TERRAIN_ICON[terrain[1]]) return svg(TERRAIN_ICON[terrain[1]]);
  if (id === "municipality.paint") return svg('<path d="M14 4l6 6-8 8-6-6z"/><path d="M6 12c-2 2-3 5-3 8 3 0 6-1 8-3"/>');
  if (id === "municipality.erase") return svg('<path d="M4 15 13 6l6 6-9 9H6z"/><path d="M9 21h12"/>');
  if (id === "area.Parking") return svg('<rect x="4" y="3" width="16" height="18" rx="2"/><path d="M9 18V6h4a3 3 0 0 1 0 6H9"/>');
  if (id === "area.Waste") return svg('<path d="M5 7h14M8 7V5h8v2M7 7l1 13h8l1-13M10 10v7M14 10v7"/>');
  if (id === "area.Remove") return svg('<path d="M4 15 13 6l6 6-9 9H6z"/><path d="M9 21h12"/>');
  if (item.accent) return <span className="mp-build-swatch" style={{ background: item.accent }} aria-hidden="true" />;
  return <>{atlas(FEATURE_ICON[feature] ?? "Buildings", 22)}<span className="mp-build-initial is-corner" aria-hidden="true">{item.label.slice(0, 1)}</span></>;
}
