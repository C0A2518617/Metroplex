import { createExternalStore } from "./externalStore";

export interface UiDraftState {
  owner: string | null;
  revision: number;
  dirty: boolean;
  values: Readonly<Record<string, unknown>>;
}

export const uiDraftStore = createExternalStore<UiDraftState>({
  owner: null,
  revision: 0,
  dirty: false,
  values: {},
});

export function beginDraft(owner: string, values: Record<string, unknown> = {}): void {
  uiDraftStore.set((current) => ({
    owner,
    revision: current.revision + 1,
    dirty: false,
    values: { ...values },
  }));
}

export function patchDraft(owner: string, values: Record<string, unknown>): void {
  uiDraftStore.set((current) => current.owner !== owner ? current : ({
    ...current,
    revision: current.revision + 1,
    dirty: true,
    values: { ...current.values, ...values },
  }));
}

export function clearDraft(owner: string): void {
  uiDraftStore.set((current) => current.owner !== owner ? current : ({
    owner: null,
    revision: current.revision + 1,
    dirty: false,
    values: {},
  }));
}
