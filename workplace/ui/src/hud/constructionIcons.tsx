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
function laneThumb(lanes: number, median = false, oneWay = false) {
  const W = 64, H = 48, side = 6, med = median ? 5 : 0;
  const roadH = H - side * 2, laneH = (roadH - med) / lanes;
  let s = `<rect width="${W}" height="${H}" fill="#24382a"/><rect width="${W}" height="${side}" fill="#8e97a2"/><rect y="${H - side}" width="${W}" height="${side}" fill="#8e97a2"/><rect y="${side}" width="${W}" height="${roadH}" fill="#3a414e"/>`;
  let y = side;
  for (let i = 0; i < lanes; i++) {
    if (median && i === lanes / 2) { s += `<rect y="${y}" width="${W}" height="${med}" fill="#5f7d54"/>`; y += med; }
    y += laneH;
    if (i < lanes - 1 && !(median && i === lanes / 2 - 1)) {
      const centre = lanes % 2 === 0 && i === lanes / 2 - 1;
      s += centre ? `<rect y="${y - .8}" width="${W}" height="1.6" fill="#f2c94c"/>`
        : `<line x1="0" x2="${W}" y1="${y}" y2="${y}" stroke="#e8edf2" stroke-dasharray="5 4"/>`;
    }
  }
  if (oneWay) s += `<path d="M24 ${H / 2}h14m-4-3 4 3-4 3" stroke="#e8edf2" stroke-width="1.4" fill="none"/>`;
  return <svg className="mp-build-thumb" viewBox={`0 0 ${W} ${H}`} aria-hidden="true" dangerouslySetInnerHTML={{ __html: s }} />;
}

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
export const FEATURE_ICON: Record<string, string> = {
  roads: "Roads", zones: "Zoning", build: "Buildings", demolish: "Bulldozer", terrain: "Terrain",
  municipality: "District", props: "TreesNature", transit: "Rail", direct: "Buildings",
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
  if (FEATURE_ICON[feature]) return atlas(FEATURE_ICON[feature]);
  return <span className="mp-build-initial" aria-hidden="true">{label.slice(0, 1)}</span>;
}

const pips = (count: number) => count > 0
  ? <span className="mp-build-pips" aria-hidden="true">{Array.from({ length: Math.min(4, count) }, (_, i) => <i key={i} />)}</span> : null;

/** Tier 3: thumbnail when the tray has one, otherwise a drawing chosen from the item id. */
export function ItemGlyph({ feature, item }: { feature: string; item: CompactItem }) {
  if (item.thumbnail) return <img className="mp-build-thumb" src={item.thumbnail} alt="" loading="lazy" />;
  const id = item.id;
  const road: Record<string, [number, boolean, boolean]> = {
    "road.local": [2, false, false], "road.narrow": [1, false, true], "road.collector": [4, false, false],
    "road.arterial": [6, true, false], "road.highway": [4, true, false],
  };
  if (road[id]) return laneThumb(...road[id]);
  if (id === "road.builder") return svg(ROAD_ICON.custom);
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
  if (item.accent) return <span className="mp-build-swatch" style={{ background: item.accent }} aria-hidden="true" />;
  return <>{atlas(FEATURE_ICON[feature] ?? "Buildings", 22)}<span className="mp-build-initial is-corner" aria-hidden="true">{item.label.slice(0, 1)}</span></>;
}
