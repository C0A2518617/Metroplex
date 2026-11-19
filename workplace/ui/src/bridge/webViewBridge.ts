import { createExternalStore } from "../state/externalStore";
import {
  isPlayerSnapshot,
  PlayerSnapshot,
  UI_PROTOCOL_VERSION,
  UiCommand,
} from "./protocol";
import { assertCommandPayload, UI_COMMAND_FIELDS, UiCommandArguments, UiCommandType } from "./commandSchema";

export const authoritativeSnapshotStore = createExternalStore<PlayerSnapshot | null>(null);

let requestId = 0;
let started = false;

// These full-snapshot domains often stay unchanged across many frames. Reuse
// their prior identities only after comparing every value, so memoized panels
// can skip work without weakening the native host's authority.
function sameJsonValue(a: unknown, b: unknown): boolean {
  if (Object.is(a, b)) return true;
  if (a === null || b === null || typeof a !== "object" || typeof b !== "object") return false;
  if (Array.isArray(a) !== Array.isArray(b)) return false;
  const ak = Object.keys(a), bk = Object.keys(b);
  if (ak.length !== bk.length) return false;
  return ak.every(key => Object.prototype.hasOwnProperty.call(b, key) &&
    sameJsonValue((a as Record<string, unknown>)[key], (b as Record<string, unknown>)[key]));
}

// Catalogs, history and feed may be omitted when unchanged. A city change
// never inherits these domains from the preceding city.
export function retainSnapshotCatalogs(previous: PlayerSnapshot | null, next: PlayerSnapshot): PlayerSnapshot {
  const result = { ...next } as PlayerSnapshot;
  if (next.snapshotDelta === true && previous && !Object.hasOwn(next, "snapshotRetainedFields")) {
    result.history = next.history === undefined ? previous.history : next.history;
    result.cityFeed = next.cityFeed === undefined ? previous.cityFeed : next.cityFeed;
    result.constructionCatalog = next.constructionCatalog ?? previous.constructionCatalog;
    result.directConstruction = next.directConstruction ?? previous.directConstruction;
    result.railVehicleCatalog = next.railVehicleCatalog ?? previous.railVehicleCatalog;
    return result;
  }
  if (next.snapshotDelta === true && previous) {
    for (const domain of next.snapshotRetainedFields ?? [])
      Object.assign(result, { [domain]: (previous as unknown as Record<string, unknown>)[domain] });
    result.constructionCatalog = next.constructionCatalog ?? result.constructionCatalog ?? previous.constructionCatalog;
    result.directConstruction = next.directConstruction ?? result.directConstruction ?? previous.directConstruction;
    result.railVehicleCatalog = next.railVehicleCatalog ?? result.railVehicleCatalog ?? previous.railVehicleCatalog;
    return result;
  }
  // Full legacy snapshots have historically omitted unchanged catalogs and
  // feed/history. Preserve that compatibility only on full messages.
  result.constructionCatalog = next.constructionCatalog ?? previous?.constructionCatalog;
  result.directConstruction = next.directConstruction ?? previous?.directConstruction;
  result.railVehicleCatalog = next.railVehicleCatalog ?? previous?.railVehicleCatalog;
  if (previous && previous.cityFeedSession === next.cityFeedSession) {
    for (const domain of ["history", "cityFeed"] as const) {
      if (next[domain] === undefined || sameJsonValue(previous[domain], next[domain]))
        Object.assign(result, { [domain]: previous[domain] });
    }
  }
  return result;
}

export function canApplySnapshotDelta(previous: PlayerSnapshot | null, next: PlayerSnapshot): boolean {
  if (next.snapshotDelta !== true) return true;
  if (!previous || next.cityFeedSession === undefined || previous.cityFeedSession !== next.cityFeedSession)
    return false;
  if (!Object.hasOwn(next, "snapshotRetainedFields"))
    return ["history", "cityFeed"].every(domain =>
      Object.hasOwn(next, domain) || Object.hasOwn(previous, domain));
  if (next.protocolVersion !== UI_PROTOCOL_VERSION || !Array.isArray(next.snapshotRetainedFields) ||
      !Number.isSafeInteger(next.snapshotRevision) || !Number.isSafeInteger(next.snapshotBaseRevision) ||
      next.snapshotBaseRevision! < 1 || next.snapshotRevision !== next.snapshotBaseRevision! + 1 ||
      previous.snapshotRevision !== next.snapshotBaseRevision) return false;
  const reserved = new Set(["__proto__", "constructor", "prototype", "type", "protocolVersion",
    "cityFeedSession", "snapshotRevision", "snapshotBaseRevision", "snapshotDelta", "snapshotRetainedFields"]);
  const seen = new Set<string>();
  return next.snapshotRetainedFields.every(field => {
    if (typeof field !== "string" || reserved.has(field) || seen.has(field) ||
        Object.hasOwn(next, field) || !Object.hasOwn(previous, field)) return false;
    seen.add(field);
    return true;
  });
}

export function startWebViewBridge(): void {
  if (started) return;
  started = true;
  (window as unknown as { __metroplexSendCommand?: (message: unknown) => void }).__metroplexSendCommand = sendRawCommand;
  window.chrome?.webview?.addEventListener("message", (event) => {
    if (!isPlayerSnapshot(event.data)) {
      if (event.data && typeof event.data === "object" && event.data.type === "snapshot" && event.data.snapshotDelta === true)
        sendCommand("ready");
      return;
    }
    {
      const next = event.data;
      if (!canApplySnapshotDelta(authoritativeSnapshotStore.getSnapshot(), next)) {
        // Ask the host to start a new full-snapshot generation. Until then,
        // retain the last complete authoritative state.
        sendCommand("ready");
        return;
      }
      authoritativeSnapshotStore.set(previous => retainSnapshotCatalogs(previous, next));
    }
  });
}

export function sendCommand<K extends UiCommandType>(
  type: K,
  ...args: UiCommandArguments<K>
): void {
  const payload = args[0] ?? {};
  assertCommandPayload(type,payload);
  const command: UiCommand = {
    protocolVersion: UI_PROTOCOL_VERSION,
    requestId: ++requestId,
    type,
    // Native commands intentionally stay flat. This keeps the host-side parser
    // small and makes the exact accepted surface auditable.
    ...payload,
  } as UiCommand;
  window.chrome?.webview?.postMessage(command);
  if (!window.chrome?.webview)
    window.dispatchEvent(new CustomEvent("metroplex:mock-command", { detail: command }));
}

export function sendRawCommand(rawMessage: unknown): void {
  if (!rawMessage || typeof rawMessage !== "object" || Array.isArray(rawMessage))
    throw new TypeError("UI command must be a flat object");
  const { type, protocolVersion: _pv, requestId: rawRequestId, ...payload } = rawMessage as Record<string, unknown>;
  if (typeof type !== "string" || !type) throw new TypeError("UI command must have a string type");
  if (Object.hasOwn(UI_COMMAND_FIELDS, type)) {
    assertCommandPayload(type, payload);
  }
  let resolvedRequestId: number | string;
  if (typeof rawRequestId === "string" && rawRequestId.length > 0) {
    resolvedRequestId = rawRequestId;
  } else if (typeof rawRequestId === "number" && Number.isInteger(rawRequestId) && rawRequestId > 0) {
    resolvedRequestId = rawRequestId;
    if (rawRequestId > requestId) requestId = rawRequestId;
  } else {
    resolvedRequestId = ++requestId;
  }
  const command = {
    protocolVersion: UI_PROTOCOL_VERSION,
    requestId: resolvedRequestId,
    type,
    ...payload,
  };
  window.chrome?.webview?.postMessage(command);
  if (!window.chrome?.webview)
    window.dispatchEvent(new CustomEvent("metroplex:mock-command", { detail: command }));
}

export function sendControl(name: string): void {
  sendCommand("control", { name });
}
