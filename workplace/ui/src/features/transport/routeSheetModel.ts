import type { RailServiceState, RailStopPointState, RailVehicleCatalogItem } from "../../bridge/protocol";
import { railReadinessCopy } from "./railReadiness";

// Pure derivation of the route sheet (路線シート) from authoritative services.
// A line is the set of services sharing a lineId; each service is one type
// column. Rows are the stations in order of first visit. The engine stays the
// authority: this only groups what the snapshot says.

export interface RouteVisit {
  stopIndex: number; // index into the service's stopPoints (cycle order)
  trackIndex: number; // 0-based
  trackCount: number; // 0 when unknown
  stop: boolean;
}

export interface RouteSheetRow {
  key: string;
  stationId: number | null;
  name: string;
  origin: boolean;
}

export interface RouteSheetCell {
  stop: boolean;
  origin: boolean;
  /** Outbound visit: the first visit after leaving the origin. */
  down: RouteVisit | null;
  /** Return visit (second visit); null for a station visited once. */
  up: RouteVisit | null;
  /** Every visit to this station in cycle order; later revisits stay editable. */
  visits: RouteVisit[];
  /** "上り/下り" track numbers, a single number, or "" without platform data. */
  label: string;
  /** Older snapshots without stopPoints toggle stops by index (toggleStop). */
  legacyStopIndex: number | null;
}

export interface RouteSheetIssue { code: string; ja: string; en: string }

export interface RouteSheetColumn {
  serviceId: number;
  type: string;
  displayName: string;
  state: string;
  running: boolean;
  trainsets: number;
  fare: number | null;
  factor: number | null;
  vehicleType: string | null;
  cars: number | null;
  mtpxCars: number;
  issue: RouteSheetIssue | null;
  /** True when the snapshot carried stopPoints (platform-level editing). */
  detailed: boolean;
  cells: Record<string, RouteSheetCell>;
}

export interface RouteSheetModel {
  lineId: number;
  lineName: string;
  circular: boolean;
  primaryServiceId: number;
  rows: RouteSheetRow[];
  columns: RouteSheetColumn[];
  detailed: boolean;
}

export const MIN_RESERVATION_FACTOR = 1;
export const MAX_RESERVATION_FACTOR = 10;

const finite = (value: unknown): number | null => {
  const number = typeof value === "number" ? value : Number(value);
  return Number.isFinite(number) ? number : null;
};

/** Same grouping the info view uses: services without a lineId are their own line. */
export function lineIdOf(service: RailServiceState): number {
  return Number(service.lineId) || Number(service.id) || 0;
}

const typeRank = (type: string | undefined) => type === "Local" ? 0 : 1;

import { toUiPair, type UiPairFn } from "../shared/useLocale";

export function railTypeLabel(type: string, displayName: string, index: number, englishOrPair: boolean | UiPairFn): string {
  if (displayName.trim()) return displayName;
  const t = toUiPair(englishOrPair);
  const defaults: Record<string, [string, string]> = {
    Local: ["各駅停車", "Local"], Rapid: ["快速", "Rapid"], Express: ["急行", "Express"],
    Freight: ["貨物", "Freight"],
  };
  const pair = defaults[type];
  if (pair) return t(pair[0], pair[1]);
  return t(`種別${index + 1}`, `Type ${index + 1}`);
}

function serviceIssue(service: RailServiceState): RouteSheetIssue | null {
  if (service.issue === null) return null;
  if (service.issue && typeof service.issue === "object")
    return { code:String(service.issue.code ?? ""), ja:String(service.issue.ja ?? ""), en:String(service.issue.en ?? "") };
  // Older snapshot: derive the warning from the opening readiness.
  const readiness = service.readiness;
  if (!readiness || readiness === "Ready") return null;
  const copy = railReadinessCopy[readiness];
  return {
    code:readiness,
    ja:copy?.[0] ?? service.readinessMessage ?? "運行条件を確認してください。",
    en:copy?.[1] ?? service.readinessMessage ?? "Review the service before starting.",
  };
}

function platformLabel(visits: RouteVisit[]): string {
  if (!visits.length) return "";
  const down = visits[0].trackIndex + 1;
  if (visits.length === 1) return `${down}`;
  return visits.slice(1).map((visit) => visit.trackIndex + 1).join(",") + `/${down}`;
}

export function buildRouteSheet(services: readonly RailServiceState[] | undefined, lineId: number): RouteSheetModel | null {
  if (!Array.isArray(services) || !(lineId > 0)) return null;
  const members = services
    .map((service, order) => ({ service, order }))
    .filter(({ service }) => (finite(service.id) ?? 0) > 0 && lineIdOf(service) === lineId)
    .sort((a, b) => typeRank(a.service.type) - typeRank(b.service.type) || a.order - b.order)
    .map(({ service }) => service);
  if (!members.length) return null;

  const rows = new Map<string, RouteSheetRow>();
  const keyByName = new Map<string, string>();
  const addRow = (key: string, stationId: number | null, name: string) => {
    if (!rows.has(key)) rows.set(key, { key, stationId, name, origin:false });
    if (name && !keyByName.has(name)) keyByName.set(name, key);
  };

  const columns: RouteSheetColumn[] = members.map((service) => {
    const serviceId = finite(service.id) ?? 0;
    const visits = new Map<string, { visits: RouteVisit[]; legacy: number | null; stop: boolean }>();
    const points: RailStopPointState[] = Array.isArray(service.stopPoints) ? service.stopPoints : [];
    const valid = points.every((point) => point && finite(point.stationId) !== null && finite(point.trackIndex) !== null);
    const detailed = points.length > 0 && valid;
    let originKey: string | null = null;
    if (detailed) {
      points.forEach((point, stopIndex) => {
        const stationId = finite(point.stationId)!;
        const key = `s${stationId}`;
        addRow(key, stationId, typeof point.stationName === "string" && point.stationName ? point.stationName : `#${stationId}`);
        originKey ??= key;
        const entry = visits.get(key) ?? { visits:[], legacy:null, stop:false };
        entry.visits.push({
          stopIndex,
          trackIndex:Math.max(0, Math.trunc(finite(point.trackIndex)!)),
          trackCount:Math.max(0, Math.trunc(finite(point.trackCount) ?? 0)),
          stop:point.stop !== false,
        });
        entry.stop ||= point.stop !== false;
        visits.set(key, entry);
      });
    } else {
      const names: unknown[] = Array.isArray(service.stops) ? service.stops : [];
      const pattern: unknown[] = Array.isArray(service.stoppingPattern) ? service.stoppingPattern : [];
      names.forEach((raw, index) => {
        const name = typeof raw === "string" && raw ? raw : `#${index + 1}`;
        const key = keyByName.get(name) ?? `n:${name}`;
        addRow(key, null, name);
        originKey ??= key;
        const stop = pattern[index] === undefined ? true : Boolean(pattern[index]);
        const entry = visits.get(key) ?? { visits:[], legacy:index, stop:false };
        entry.stop ||= stop;
        visits.set(key, entry);
      });
    }
    const cells: Record<string, RouteSheetCell> = {};
    for (const [key, entry] of visits) {
      const down = entry.visits[0] ?? null;
      const up = entry.visits[1] ?? null;
      cells[key] = {
        stop:entry.stop || key === originKey,
        origin:key === originKey,
        down, up,
        visits:entry.visits,
        label:platformLabel(entry.visits),
        legacyStopIndex:detailed ? null : entry.legacy,
      };
    }
    const factor = finite(service.reservationFactor);
    const cars = finite(service.cars);
    return {
      serviceId,
      type:String(service.type ?? "Local"),
      displayName:String(service.displayName ?? ""),
      state:String(service.state ?? ""),
      running:service.state === "Active",
      trainsets:Math.max(0, Math.trunc(finite(service.trainsets) ?? 0)),
      fare:finite(service.fare),
      factor:factor === null ? null : Math.min(MAX_RESERVATION_FACTOR, Math.max(MIN_RESERVATION_FACTOR, Math.round(factor))),
      vehicleType:typeof service.vehicleType === "string" && service.vehicleType ? service.vehicleType : null,
      cars:cars !== null && cars > 0 ? Math.trunc(cars) : null,
      mtpxCars:Math.max(0, Math.trunc(finite(service.mtpxCars) ?? 0)),
      issue:serviceIssue(service),
      detailed,
      cells,
    };
  });

  const primary = members[0];
  const primaryColumn = columns[0];
  const originKey = Object.entries(primaryColumn.cells).find(([, cell]) => cell.origin)?.[0];
  const orderedRows = Array.from(rows.values()).map((row) => ({ ...row, origin:row.key === originKey }));
  return {
    lineId,
    lineName:String(primary.name ?? ""),
    circular:members.some((service) => service.circular === true),
    primaryServiceId:primaryColumn.serviceId,
    rows:orderedRows,
    columns,
    detailed:columns.some((column) => column.detailed),
  };
}

/** Catalog entries usable in the vehicle dropdown, plus the current binding if the catalog lacks it. */
export function vehicleOptions(catalog: readonly RailVehicleCatalogItem[] | undefined,
  column: Pick<RouteSheetColumn, "vehicleType" | "cars">): RailVehicleCatalogItem[] {
  const items = (Array.isArray(catalog) ? catalog : []).filter((item) =>
    item && typeof item.vehicleType === "string" && item.vehicleType && (finite(item.cars) ?? 0) > 0);
  if (column.vehicleType && column.cars && !items.some((item) =>
    item.vehicleType === column.vehicleType && item.cars === column.cars)) {
    const label = `${column.vehicleType}-${column.cars}`;
    items.push({ vehicleType:column.vehicleType, cars:column.cars, label, labelEn:label, capacity:0, lengthMetres:0 });
  }
  return items;
}

export function vehicleLabel(catalog: readonly RailVehicleCatalogItem[] | undefined,
  column: Pick<RouteSheetColumn, "vehicleType" | "cars" | "mtpxCars">, englishOrPair: boolean | UiPairFn): string {
  const t = toUiPair(englishOrPair);
  const item = (Array.isArray(catalog) ? catalog : []).find((entry) =>
    entry?.vehicleType === column.vehicleType && entry?.cars === column.cars);
  if (item) {
    const ja = item.label || item.labelEn;
    const en = item.labelEn || item.label;
    return (ja || en ? t(ja, en) : "") || `${item.vehicleType}-${item.cars}`;
  }
  if (column.vehicleType && column.cars) return `${column.vehicleType}-${column.cars}`;
  if (column.mtpxCars > 0) return `MTPX1326-${column.mtpxCars}`;
  return t("標準", "Standard");
}

/** Fare is stored in money units; the player reads and types yen per ride (×100, as the legacy sheet showed). */
export const fareToYen = (fare: number) => Math.round(fare * 100);
export const yenToFare = (yen: number) => Math.min(50, Math.max(0, Math.round(yen) / 100));
