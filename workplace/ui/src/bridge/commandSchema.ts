// The React sender's flat wire shape. Native validate_web_message remains the
// authority for ranges, action-specific fields, enums and gameplay admission.
// A parity test checks these field names against the native allowlist.
type Field = "string" | "number" | "boolean" | "string?" | "number?" | "boolean?" | "string|number?";
export const UI_COMMAND_FIELDS = {
  ready: {}, hudReady: {},
  control: { name:"string" }, assist: { name:"string" }, speed: { value:"number" },
  roadElevation: { height:"number" }, roadGridSpacing: { spacing:"number" },
  roadHeightMode: { mode:"string" }, infoOverlayOpacity: { value:"number", commit:"boolean" },
  networkUpgrade: { kind:"string", enabled:"boolean" },
  roadBuilder: { action:"string", preset:"string?", assetKey:"string?", elementId:"number?",
    value:"string|number?", direction:"number?", mode:"number?", enabled:"boolean?", elementType:"string?" },
  railStationPlatformCars: { cars:"number" },
  railTrackConfig: { tracks:"number?", elevation:"string?", height:"number?" },
  railLine: { action:"string" },
  regionalTransport: { action:"string", id:"number?", name:"string?", buses:"number?", enabled:"boolean?" },
  // Route sheet: setStopPlatform {stopIndex, delta}, setStationStop {stationId, stop},
  // setVehicle {vehicleType, cars}, setReservationFactor {factor}, duplicateType.
  railService: { action:"string", serviceId:"number", name:"string?", fare:"number?", stopIndex:"number?",
    serviceType:"string?", red:"number?", green:"number?", blue:"number?", trainsets:"number?", cars:"number?",
    stationId:"number?", stop:"boolean?", delta:"number?", vehicleType:"string?", factor:"number?" },
  trainSelection: { action:"string", selectionToken:"string" },
  terrainTool: { mode:"string" }, terrainSettings: { radius:"number", strength:"number", falloff:"string" },
  terrainHistory: { action:"string" }, infrastructureHistory: { action:"string" },
  undergroundView: { enabled:"boolean" },
  municipalityBrush: { active:"boolean", mode:"string?", radius:"number?", target:"number?" },
  areaTool: { action:"string", mode:"string?", enabled:"boolean?" },
  municipalityHistory: { action:"string" },
  municipalLand: { action:"string", id:"number", generation:"number" },
  zoneAuto: { preset:"string", roadside:"boolean", activate:"boolean?" },
  zoneStyle: { density:"number" }, zoningDepth: { depth:"number" },
  utilityFacility: { kind:"string" }, directConstruction: { id:"string", price:"number" },
  propTool: { kind:"string" }, propSettings: { mode:"string", spacing:"number", align:"boolean" },
} as const satisfies Record<string, Record<string, Field>>;

export type UiCommandType = keyof typeof UI_COMMAND_FIELDS;
type Shape<K extends UiCommandType> = typeof UI_COMMAND_FIELDS[K];
type Value<T> = T extends "string" | "string?" ? string : T extends "number" | "number?" ? number :
  T extends "string|number?" ? (string | number) : boolean;
type RequiredKeys<S> = { [P in keyof S]: S[P] extends `${string}?` ? never : P }[keyof S];
export type UiCommandPayload<K extends UiCommandType> = keyof Shape<K> extends never ? Record<string, never> :
  K extends "railTrackConfig" ? { tracks?: 1 | 2 | 4; elevation?: string; height?: number } :
  { [P in RequiredKeys<Shape<K>>]: Value<Shape<K>[P]> } &
  { [P in Exclude<keyof Shape<K>, RequiredKeys<Shape<K>>>]?: Value<Shape<K>[P]> };
export type UiCommandArguments<K extends UiCommandType> = keyof Shape<K> extends never ?
  [payload?: UiCommandPayload<K>] : [payload: UiCommandPayload<K>];
export type UiCommand = { [K in UiCommandType]: {
  protocolVersion: 1; requestId: number; type: K;
} & (keyof Shape<K> extends never ? object : UiCommandPayload<K>) }[UiCommandType];

export function assertCommandPayload(type: string, payload: unknown): void {
  if (!Object.hasOwn(UI_COMMAND_FIELDS,type)) throw new TypeError(`Unknown UI command: ${type}`);
  if (!payload || typeof payload !== "object" || Array.isArray(payload))
    throw new TypeError("UI command payload must be a flat object");
  const fields: Readonly<Record<string, Field>> = UI_COMMAND_FIELDS[type as UiCommandType];
  for (const [key,value] of Object.entries(payload)) {
    if (!Object.hasOwn(fields,key)) throw new TypeError(`Unexpected ${type} field: ${key}`);
    const allowed = fields[key].replace("?", "").split("|");
    if (!allowed.includes(typeof value) || typeof value === "number" && !Number.isFinite(value))
      throw new TypeError(`Invalid ${type} field: ${key}`);
  }
  for (const [key,kind] of Object.entries(fields))
    if (!kind.endsWith("?") && !Object.hasOwn(payload,key)) throw new TypeError(`Missing ${type} field: ${key}`);
}
