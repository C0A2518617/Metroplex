import { createExternalStore } from "./externalStore";

export interface UiSessionState {
  activeFeature: string | null;
  transportCategory: "track" | "station" | "service";
  transportSelection: string;
  detailsExpanded: boolean;
}

export const uiSessionStore = createExternalStore<UiSessionState>({
  activeFeature: null,
  transportCategory: "track",
  transportSelection: "rail.track.double",
  detailsExpanded: false,
});

export function patchUiSession(patch: Partial<UiSessionState>): void {
  uiSessionStore.set((current) => ({ ...current, ...patch }));
}
