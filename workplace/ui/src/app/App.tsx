import { discoverFeatures, FeatureModule } from "./featureRegistry";
import { patchUiSession, uiSessionStore } from "../state/uiSessionStore";
import { useExternalStore } from "../state/externalStore";
import { PlacementHint } from "../components/PlacementHint";
import { SelectedTrain } from "../components/SelectedTrain";
import { sendControl } from "../bridge/webViewBridge";
import { trayUiStore } from "../hud/trayUi";
import { TrayOverlays } from "../hud/TrayOverlays";
import { constructionGroup } from "../hud/constructionGroups";

const featureModules = import.meta.glob<FeatureModule>("../features/*/index.tsx", {
  eager: true,
});
const features = discoverFeatures(featureModules);

function setConstructionMode(open: boolean): void {
  document.body.classList.toggle("modular-construction-open", open);
  document.body.dataset.constructionGroup = open ? uiSessionStore.getSnapshot().constructionGroup ?? "roads" : "";
  document.querySelectorAll<HTMLElement>("[data-construction-group]").forEach(button =>
    button.classList.toggle("selected", open && button.dataset.constructionGroup === document.body.dataset.constructionGroup));
}

function animateConstructionExit(): void {
  const tray = document.querySelector?.("#metroplexFeatureRoot .mp-feature-tray:not(.mp-tray-exit)");
  const reduced = document.body.dataset?.materialMotion === "reduce" || window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
  if (!tray || reduced || typeof tray.animate !== "function") return;
  // Release the live tool immediately, retaining only an inert visual for the
  // brief exit. Detached React controls cannot send stale construction input.
  const ghost = tray.cloneNode(true) as HTMLElement;
  ghost.classList.add("mp-tray-exit");
  ghost.setAttribute("aria-hidden", "true"); ghost.inert = true;
  ghost.style.pointerEvents = "none";
  ghost.querySelectorAll("[id]").forEach(node => node.removeAttribute("id"));
  ghost.querySelectorAll(".mp-asset-hover").forEach(node => node.remove());
  tray.parentElement?.append(ghost);
  const animation = ghost.animate([{ opacity:1, translate:"0 0" }, { opacity:0, translate:"0 6px" }], { duration:120, easing:"ease-in", fill:"forwards" });
  animation.onfinish = animation.oncancel = () => ghost.remove();
}

export function installFeatureController(): void {
  window.MetroplexUI = {
    openFeature(id) {
      if (!features.has(id)) {
        patchUiSession({ activeFeature: null, municipalityTarget: 0 });
        setConstructionMode(false);
        return false;
      }
      patchUiSession({ activeFeature: id, constructionGroup: constructionGroup(id, window.MetroplexBuildCategory),
        ...(id === "municipality" ? {} : { municipalityTarget: 0 }) });
      window.dispatchEvent(new Event("metroplex:news-close-report"));
      document.getElementById("articleLayer")?.classList.remove("open", "is-expanded");
      document.getElementById("feedPanel")?.classList.remove("open");
      setConstructionMode(true);
      return true;
    },
    openTransport(category) {
      // Retained construction opens the exact management page without sending
      // a toolbar control that would replace an in-progress placement tool.
      patchUiSession({ transportCategory: category });
      return window.MetroplexUI?.openFeature("transit") ?? false;
    },
    closeFeature() {
      animateConstructionExit();
      patchUiSession({ activeFeature: null, municipalityTarget: 0 });
      setConstructionMode(false);
    },
    activeFeature() {
      return uiSessionStore.getSnapshot().activeFeature;
    },
    setMunicipalityTarget(id) {
      patchUiSession({ municipalityTarget: Number.isSafeInteger(id) && id > 0 ? id : 0 });
    },
  };
}

export function cancelAndCloseConstructionFeature(): void {
  // A player's tray close is also a gameplay cancel. Keep this separate from
  // programmatic UI closes: toolbar navigation already sends its destination
  // control during the capture phase and must not be overwritten here.
  sendControl("CloseContext");
  window.MetroplexUI?.closeFeature();
}

export function App() {
  const session = useExternalStore(uiSessionStore);
  // Trays read the fold/pin state while rendering.
  useExternalStore(trayUiStore);
  if (!session.activeFeature) return <><PlacementHint /><SelectedTrain /></>;
  const feature = features.get(session.activeFeature);
  if (!feature) return <><PlacementHint /><SelectedTrain /></>;
  const close = () => {
    cancelAndCloseConstructionFeature();
    document.dispatchEvent(new CustomEvent("metroplex:featureclosed", {
      detail: { id: feature.id },
    }));
  };
  return <><PlacementHint /><feature.Component key={`${feature.id}:${session.constructionGroup}`} close={close} /><TrayOverlays feature={feature.id} /></>;
}
