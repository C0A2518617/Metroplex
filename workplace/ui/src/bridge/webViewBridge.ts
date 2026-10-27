import { createExternalStore } from "../state/externalStore";
import {
  isPlayerSnapshot,
  PlayerSnapshot,
  UI_PROTOCOL_VERSION,
  UiCommand,
} from "./protocol";
import { assertCommandPayload, UiCommandArguments, UiCommandType } from "./commandSchema";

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

// Catalogs are sent on change; all other fields remain full snapshots.
// Explicit empty catalogs replace old contents, while an omitted field keeps
// the authoritative catalog and its object identity for memoized trays.
export function retainSnapshotCatalogs(previous: PlayerSnapshot | null, next: PlayerSnapshot): PlayerSnapshot {
  const result = {
    ...next,
    constructionCatalog: next.constructionCatalog ?? previous?.constructionCatalog,
    directConstruction: next.directConstruction ?? previous?.directConstruction,
  };
  if (previous) {
    for (const domain of ["history", "cityFeed"] as const) {
      if (next[domain] !== undefined && sameJsonValue(previous[domain], next[domain]))
        Object.assign(result, { [domain]: previous[domain] });
    }
  }
  return result;
}

export function startWebViewBridge(): void {
  if (started) return;
  started = true;
  window.chrome?.webview?.addEventListener("message", (event) => {
    if (isPlayerSnapshot(event.data)) {
      const next = event.data;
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

export function sendControl(name: string): void {
  sendCommand("control", { name });
}
