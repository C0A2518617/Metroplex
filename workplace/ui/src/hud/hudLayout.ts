import { createExternalStore } from "../state/externalStore";

// The v3 HUD ships next to the classic one so players and testers can compare
// them in real play. The choice is a per-machine preference.
export type HudLayout = "classic" | "v3";

const KEY = "metroplex.hudLayout";

function initialLayout(): HudLayout {
  const query = new URLSearchParams(window.location.search).get("hud");
  if (query === "v3" || query === "classic") return query;
  try {
    return localStorage.getItem(KEY) === "v3" ? "v3" : "classic";
  } catch {
    return "classic";
  }
}

export const hudLayoutStore = createExternalStore<HudLayout>("classic");

export function setHudLayout(layout: HudLayout, persist = true): void {
  hudLayoutStore.set(layout);
  document.body.dataset.hudLayout = layout;
  document.querySelectorAll<HTMLButtonElement>("[data-hud-layout-choice]").forEach(button =>
    button.setAttribute("aria-pressed", String(button.dataset.hudLayoutChoice === layout)));
  if (persist) try { localStorage.setItem(KEY, layout); } catch { /* session-only preference */ }
  // Docked panels read --hud-height; tell layout-dependent scripts it changed.
  document.dispatchEvent(new CustomEvent("metroplex:hudlayoutchange", { detail: { layout } }));
}

export function installHudLayout(): void {
  setHudLayout(initialLayout(), false);
  document.addEventListener("click", event => {
    const button = (event.target as Element | null)?.closest?.<HTMLButtonElement>("[data-hud-layout-choice]");
    if (button) setHudLayout(button.dataset.hudLayoutChoice === "v3" ? "v3" : "classic");
  });
}
