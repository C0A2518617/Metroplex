export const UI_PROTOCOL_VERSION = 1 as const;

export type JsonPrimitive = string | number | boolean | null;
export type JsonValue = JsonPrimitive | JsonValue[] | { [key: string]: JsonValue };

export interface RailLineState {
  active?: boolean;
  type?: "Local" | "Rapid" | string;
  stopCount?: number;
  canFinish?: boolean;
  hasTrack?: boolean;
  hasStations?: boolean;
  hasDepot?: boolean;
  stops?: Array<string | { name?: string; label?: string }>;
  message?: string;
}

export interface RailState {
  snapEnabled?: boolean;
  manualCurve?: boolean;
  line?: RailLineState;
  construction?: {
    active?: boolean;
    valid?: boolean;
    kind?: string;
    phase?: string;
    reason?: string;
    cost?: number;
    distance?: number;
    snapped?: boolean;
  };
}

export interface ConstructionState {
  anarchy?: boolean;
  active?: boolean;
  valid?: boolean;
  reason?: string;
  cost?: number;
  roadMode?: "Straight" | "Curve" | "Freeform" | "Grid" | string;
  roadPhase?: string;
  gridSpacing?: number;
  gridRoads?: number;
  positionSnapEnabled?: boolean;
  angleSnapEnabled?: boolean;
  kind?: string;
  phase?: string;
  distance?: number;
  grade?: number;
  positionSnapped?: boolean;
  angleSnapped?: boolean;
}

export interface TerrainState {
  active?: boolean;
  radius?: number;
  strength?: number;
  falloff?: "Smooth" | "Linear" | "Constant" | string;
  cut?: number;
  fill?: number;
  affected?: number;
  canUndo?: boolean;
  canRedo?: boolean;
  underground?: boolean;
  canInfrastructureUndo?: boolean;
  canInfrastructureRedo?: boolean;
}

export interface DevelopmentState {
  zoneCells?: number;
  frontageCells?: number;
  formedParcels?: number;
  parcels?: number;
  buildings?: number;
  underConstruction?: number;
  population?: number;
  developmentThreshold?: number;
  pressureByUse?: number[];
  vacancyByUse?: number[];
  powerService?: number;
  waterService?: number;
  sewageService?: number;
  rejectionsByUse?: number[][];
}

export interface RoadBuilderAsset {
  key: string;
  name: string;
  revision?: number;
  width?: number;
}

export interface ConstructionCatalogItem {
  id: string;
  feature: string;
  category: string;
  available: boolean;
  price?: string;
  upkeep?: string;
  capacity?: string;
  footprint?: string;
  condition?: string;
}

export interface PlayerSnapshot {
  type: "snapshot";
  protocolVersion?: number;
  snapshotRevision?: number;
  capabilities?: Record<string, boolean>;
  constructionCatalog?: {
    revision: number;
    items: ConstructionCatalogItem[];
  };
  rail?: RailState;
  construction?: ConstructionState;
  roadElevation?: number;
  terrain?: TerrainState;
  development?: DevelopmentState;
  roadBuilder?: { assets?: RoadBuilderAsset[] };
  [key: string]: unknown;
}

export interface UiCommand<TPayload extends Record<string, unknown> = Record<string, unknown>> {
  protocolVersion: typeof UI_PROTOCOL_VERSION;
  requestId: number;
  type: string;
  payload?: TPayload;
  [key: string]: unknown;
}

export function isPlayerSnapshot(value: unknown): value is PlayerSnapshot {
  if (!value || typeof value !== "object") return false;
  const candidate = value as { type?: unknown; protocolVersion?: unknown };
  return candidate.type === "snapshot" &&
    (candidate.protocolVersion === undefined ||
      (typeof candidate.protocolVersion === "number" && candidate.protocolVersion >= 1));
}
