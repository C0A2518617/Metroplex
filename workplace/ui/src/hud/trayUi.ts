import { createExternalStore } from "../state/externalStore";
import type { CompactItem } from "../components/CompactConstructionTray";

// Presentation state of the construction flyout, kept outside the tray so the
// tray itself stays a plain view function. App re-renders on trayUiStore;
// only the tooltip overlay listens to the high-frequency tipStore.

export interface TrayUiState {
  folded: boolean;
  pinned: boolean;
}

export interface TrayTip {
  item?: CompactItem;
  text?: string;
  /** Viewport pixels. */
  x: number;
  y: number;
}

const PIN_KEY = "metroplex.hud.buildPinned";
const readPinned = () => { try { return localStorage.getItem(PIN_KEY) === "1"; } catch { return false; } };

export const trayUiStore = createExternalStore<TrayUiState>({ folded: false, pinned: readPinned() });
export const tipStore = createExternalStore<TrayTip | null>(null);

export const setFolded = (folded: boolean) =>
  trayUiStore.set(state => state.folded === folded ? state : { ...state, folded });

export function togglePinned(): void {
  const pinned = !trayUiStore.getSnapshot().pinned;
  try { localStorage.setItem(PIN_KEY, pinned ? "1" : "0"); } catch { /* session-only preference */ }
  trayUiStore.set(state => ({ ...state, pinned, folded: pinned ? false : state.folded }));
}

export const showTip = (tip: TrayTip) => tipStore.set(tip);
export const hideTip = () => tipStore.set(null);
