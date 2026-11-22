import { hasSafeSnapshotFields } from "./snapshotValidation";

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
  stops?: Array<string | {
    name?: string;
    label?: string;
    stationName?: string;
    stationId?: number;
    trackIndex?: number;
    stopNodeId?: number;
  }>;
  message?: string;
  trackReady?: boolean;
  stationCount?: number;
  depotReady?: boolean;
  lengthKm?: number;
  invalid?: boolean;
}

// One visit of a service to a station track, in cycle order. A circular line
// lists its origin first and does not repeat it at the end; a station visited
// on the way out and on the way back appears twice.
export interface RailStopPointState {
  stationId: number;
  stationName: string;
  trackIndex: number; // 0-based; the player sees trackIndex + 1 (番線)
  trackCount: number;
  stop: boolean;
}

export interface RailServiceIssue {
  code: string;
  ja: string;
  en: string;
}

// Rolling stock the engine can bind. Data-driven: new vehicles appear here
// without UI changes.
export interface RailVehicleCatalogItem {
  vehicleType: string;
  cars: number;
  label: string;
  labelEn: string;
  capacity: number;
  lengthMetres: number;
}

export interface RailServiceState {
  id?: number;
  lineId?: number;
  name?: string;
  displayName?: string;
  color?: string;
  type?: "Local" | "Rapid" | "Express" | "Freight" | "Custom" | string;
  state?: "Active" | "Suspended" | "Disconnected" | "DepotUnavailable" | string;
  riders?: number;
  fare?: number;
  frequency?: number;
  headwayMinutes?: number;
  trainsets?: number;
  mtpxCars?: number;
  load?: number;
  operatingCost?: number;
  fareRevenue?: number;
  operatingBalance?: number;
  readiness?: string;
  readinessMessage?: string;
  /** Station names in stop order (pre route-sheet snapshots). */
  stops?: string[];
  stoppingPattern?: Array<boolean | number>;
  circular?: boolean;
  stopPoints?: RailStopPointState[];
  vehicleType?: string;
  cars?: number;
  reservationFactor?: number;
  /** null when the service can operate; absent on older snapshots. */
  issue?: RailServiceIssue | null;
}

export interface RailState {
  snapEnabled?: boolean;
  manualCurve?: boolean;
  trackCount?: 1 | 2 | 4 | number;
  platformCars?: number;
  elevationMode?: "Surface" | "Elevated" | "Underground" | string;
  heightOffset?: number;
  smoothGrade?: boolean;
  line?: RailLineState;
  services?: RailServiceState[];
  impact?: {
    candidateTripsPerHour?: number;
    servedTripsPerHour?: number;
    unservedTripsPerHour?: number;
    modeShare?: number;
    transportFeedbackAvailable?: boolean;
    roadMaxVolumeCapacity?: number;
    jobAccessibility?: number;
  };
  construction?: {
    active?: boolean;
    valid?: boolean;
    snapEnabled?: boolean;
    manualCurve?: boolean;
    kind?: string;
    phase?: string;
    reason?: string;
    cost?: number;
    distance?: number;
    snapped?: boolean;
  };
}

// Presentation of one authoritative runtime vehicle. Selection tokens change
// across selection, actions and world replacement; indices alone are not IDs.
export interface SelectedTrainState {
  selectionToken: string;
  serviceId: number;
  trainsetIndex: number;
  lineName: string;
  vehicleName: string;
  serviceType: string;
  speedKmh: number;
  dwelling: boolean;
  signalHeld: boolean;
  canDelete: boolean;
  canCabView: boolean;
  cabViewActive: boolean;
  stops: Array<{
    stationId: number;
    name: string;
    status: "past" | "current" | "next" | "future";
    etaSeconds: number | null;
  }>;
}

export interface ConstructionState {
  subsidy?: number;
  anarchy?: boolean;
  active?: boolean;
  valid?: boolean;
  reason?: string;
  cost?: number;
  roadMode?: "Straight" | "Curve" | "Freeform" | "Grid" | string;
  roadSnapEnabled?: boolean;
  roadSnapNode?: boolean;
  roadSnapSegment?: boolean;
  roadSnapGuideline?: boolean;
  roadSnapOrthogonal?: boolean;
  roadSnapLength?: boolean;
  roadSnapGrid?: boolean;
  roadParallel?: boolean;
  roadPhase?: string;
  gridSpacing?: number;
  gridRoads?: number;
  gridWidth?: number;
  gridDepth?: number;
  gridWidthLines?: number;
  gridDepthLines?: number;
  positionSnapEnabled?: boolean;
  angleSnapEnabled?: boolean;
  kind?: string;
  phase?: string;
  distance?: number;
  grade?: number;
  positionSnapped?: boolean;
  angleSnapped?: boolean;
}

export interface MunicipalityState {
  id: number;
  name: string;
  population?: number;
  isDefault?: boolean;
  cells?: number;
  areaKm2?: number;
  color?: [number, number, number];
  label?: { x: number; y: number; z: number };
}

export interface RegionalNetworkState {
  status?: string;
  municipalities?: MunicipalityState[];
  paint?: {
    active?: boolean;
    erase?: boolean;
    radius?: number;
    target?: number;
    canUndo?: boolean;
    cellSize?: number;
    revision?: number;
  };
}

export interface TerrainState {
  active?: boolean;
  mode?: "Raise" | "Lower" | "Level" | "Smooth" | "Slope" | "None" | string;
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

export interface ZoningState {
  autoPreset?: "RCIO" | "RCO" | "RC" | string;
  roadside?: boolean;
  active?: boolean;
  category?: "residential" | "commercial" | "industrial" | "office" | "mixed" | string;
  density?: number;
  depth?: number;
  paintMode?: "Brush" | "Marquee" | "Fill" | string;
  erasing?: boolean;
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

export interface UnlockState {
  collector?: boolean;
  arterial?: boolean;
  industrial?: boolean;
  industrialReason?: string;
  civic?: boolean;
  rail?: boolean;
  highway?: boolean;
  rapidRail?: boolean;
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

// Costs, lengths and validity are authoritative engine results. The UI only
// chooses a preset and echoes the revision of the preview explicitly approved.
export interface StationExtensionState {
  available: boolean;
  canExtend?: boolean;
  id: number;
  currentLength: number;
  currentCars: number;
  active: boolean;
  cars: number;
  targetLength: number;
  valid: boolean;
  reason: string;
  reasonCode?: string;
  topologyCode?: string;
  anarchy?: boolean;
  overlapWarning?: string | boolean; // Native warning text; boolean in legacy transition fixtures.
  affectedServices?: Array<{ id: number; name: string; state: string; trainsets: number }>;
  cost: number;
  previewRevision: number;
  presets: Array<{ cars: number; length: number }>;
}

// Native definitions own slot eligibility, uniqueness, price and removal safety.
// Empty slots are choices only; they do not reserve land or scale with length.
export interface StationModuleState {
  available: boolean;
  id: number;
  active: boolean;
  operation: "place" | "remove";
  kind: 0 | 1; // Shop / ElevatorSet
  slotId: number;
  moduleId: number;
  valid: boolean;
  reason: string;
  reasonCode?: string;
  cost: number;
  previewRevision: number;
  anarchy: boolean;
  overlapWarning?: string;
  canRemove: boolean;
  slots: Array<{ id: number; kind: 0 | 1; occupied: boolean; moduleId?: number; cost?: number }>;
  installed: Array<{ id: number; kind: 0 | 1; slotId: number }>;
}

export interface DirectBuildingItem {
  id: string; name: string; use: number; price: number; width: number; depth: number;
  thumbnail?: string;
}

export interface PlayerSnapshot {
  directConstruction?: { selectedId: string; items: DirectBuildingItem[] };
  type: "snapshot";
  stationExtension?: StationExtensionState;
  stationModules?: StationModuleState;
  upgrade?: {
    active: boolean;
    kind: "Road" | "Track";
    valid: boolean;
    reason: string;
    cost: number;
    distance: number;
  };
  protocolVersion?: number;
  snapshotRevision?: number;
  snapshotBaseRevision?: number;
  snapshotDelta?: boolean;
  snapshotRetainedFields?: string[];
  cityFeedSession?: number;
  capabilities?: Record<string, boolean>;
  constructionCatalog?: {
    revision: number;
    items: ConstructionCatalogItem[];
  };
  waste?: { generated?: number; capacity?: number; serviceRatio?: number };
  rail?: RailState;
  /** May be omitted when unchanged; the bridge keeps the last received list. */
  railVehicleCatalog?: RailVehicleCatalogItem[];
  selectedTrain?: SelectedTrainState | null;
  construction?: ConstructionState;
  unlocks?: UnlockState;
  difficulty?: "Easy" | "Normal" | "Hard" | string;
  constructionCostMultiplier?: number;
  maintenanceCostMultiplier?: number;
  roadElevation?: number;
  roadHeightMode?: "KeepEndpoints" | "FollowTerrain";
  terrain?: TerrainState;
  areaTool?: { active?:boolean; mode?:"Parking" | "Waste" | "Remove"; points?:number;
    count?:number; snapEnabled?:boolean; snapped?:boolean; cost?:number; status?:string };
  regionalNetwork?: RegionalNetworkState;
  regionalTransport?: {
    tool: number; selected: number; status: string; journeys: number; arrivals: number;
    costs?: { busStop?:number; harbor?:number; airfield?:number; cargoPort?:number; regionalAirport?:number };
    pendingStops: number[];
    connections: { id:number; kind:number; name:string; x:number; z:number; connected:boolean }[];
    facilities: { id:number; kind:number; name:string; x:number; z:number; connected:boolean; passengersPerHour?:number; monthlyRevenue?:number; monthlyCost?:number }[];
    lines: { id:number; name:string; buses:number; enabled:boolean; passengers:number; stops:number[]; connected:boolean; passengersPerHour?:number; monthlyRevenue?:number; monthlyCost?:number }[];
  };
  zoning?: ZoningState;
  development?: DevelopmentState;
  roadBuilder?: { assets?: RoadBuilderAsset[] };
  inspection?: {
    visible?: boolean;
    id?: number;
    kind?: "building" | "parcel" | "road" | "rail-track" | "station" |
      "depot" | "service" | "utility" | "civic" | "municipality" | "none" | string;
    title?: string;
    subtitle?: string;
    displayName?: string;
    address?: string;
    infoView?: string;
    rows?: Array<{ label?: string; value?: string }>;
    advancedRows?: Array<{ label?: string; value?: string }>;
    reasons?: Array<{
      problem?: string;
      cause?: string;
      action?: string;
      severity?: "info" | "warning" | "critical" | string;
    }>;
  };
  [key: string]: unknown;
}

export type { UiCommand, UiCommandType, UiCommandPayload } from "./commandSchema";

export function isPlayerSnapshot(value: unknown): value is PlayerSnapshot {
  if (!value || typeof value !== "object" || Array.isArray(value)) return false;
  const candidate = value as { type?: unknown; protocolVersion?: unknown };
  return candidate.type === "snapshot" &&
    // Native emits v1. Missing version is the intentional legacy transition
    // shape; explicit v0/future versions have no defined compatibility policy.
    (candidate.protocolVersion === undefined || candidate.protocolVersion === UI_PROTOCOL_VERSION) &&
    hasSafeSnapshotFields(value);
}
