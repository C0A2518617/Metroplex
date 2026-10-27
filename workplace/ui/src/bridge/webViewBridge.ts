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

// Catalogs are sent on change; all other fields remain full snapshots.
// Explicit empty catalogs replace old contents, while an omitted field keeps
// the authoritative catalog and its object identity for memoized trays.
export function retainSnapshotCatalogs(previous: PlayerSnapshot | null, next: PlayerSnapshot): PlayerSnapshot {
  return {
    ...next,
    constructionCatalog: next.constructionCatalog ?? previous?.constructionCatalog,
    directConstruction: next.directConstruction ?? previous?.directConstruction,
  };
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
