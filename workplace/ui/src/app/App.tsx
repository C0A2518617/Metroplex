import { discoverFeatures, FeatureModule } from "./featureRegistry";
import { patchUiSession, uiSessionStore } from "../state/uiSessionStore";
import { useExternalStore } from "../state/externalStore";
import { PlacementHint } from "../components/PlacementHint";
import { SelectedTrain } from "../components/SelectedTrain";
import { sendControl } from "../bridge/webViewBridge";

const featureModules = import.meta.glob<FeatureModule>("../features/*/index.tsx", {
  eager: true,
});
const features = discoverFeatures(featureModules);

function setConstructionMode(open: boolean): void {
  document.body.classList.toggle("modular-construction-open", open);
}

export function installFeatureController(): void {
  window.MetroplexUI = {
    openFeature(id) {
      if (!features.has(id)) {
        patchUiSession({ activeFeature: null });
        setConstructionMode(false);
        return false;
      }
      patchUiSession({ activeFeature: id });
      setConstructionMode(true);
      return true;
    },
    closeFeature() {
      patchUiSession({ activeFeature: null });
      setConstructionMode(false);
    },
    activeFeature() {
      return uiSessionStore.getSnapshot().activeFeature;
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
  if (!session.activeFeature) return <><PlacementHint /><SelectedTrain /></>;
  const feature = features.get(session.activeFeature);
  if (!feature) return <><PlacementHint /><SelectedTrain /></>;
  const close = () => {
    cancelAndCloseConstructionFeature();
    document.dispatchEvent(new CustomEvent("metroplex:featureclosed", {
      detail: { id: feature.id },
    }));
  };
  return <><PlacementHint /><feature.Component close={close} /></>;
}
