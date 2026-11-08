import { createExternalStore } from "./externalStore";
import type { ConstructionGroup } from "../hud/constructionGroups";

export interface UiSessionState {
  activeFeature: string | null;
  constructionGroup?: ConstructionGroup;
  transportCategory: "track" | "station" | "service" | "bus" | "external";
  transportSelection: string;
  municipalityTarget: number;
  detailsExpanded: boolean;
  /** Line whose route sheet (路線シート) is open; null/absent when closed. */
  routeSheetLineId?: number | null;
}

export const uiSessionStore = createExternalStore<UiSessionState>({
  activeFeature: null,
  transportCategory: "track",
  transportSelection: "rail.track.double",
  municipalityTarget: 0,
  detailsExpanded: false,
});

export function patchUiSession(patch: Partial<UiSessionState>): void {
  uiSessionStore.set((current) => ({ ...current, ...patch }));
}

export function openRouteSheet(lineId: number): void {
  if (Number.isSafeInteger(lineId) && lineId > 0) patchUiSession({ routeSheetLineId: lineId });
}

export function closeRouteSheet(): void {
  patchUiSession({ routeSheetLineId: null });
}
