import { discoverFeatures, FeatureModule } from "./featureRegistry";
import { patchUiSession, uiSessionStore } from "../state/uiSessionStore";
import { useExternalStore } from "../state/externalStore";
import { PlacementHint } from "../components/PlacementHint";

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

export function App() {
  const session = useExternalStore(uiSessionStore);
  if (!session.activeFeature) return <PlacementHint />;
  const feature = features.get(session.activeFeature);
  if (!feature) return <PlacementHint />;
  const close = () => {
    window.MetroplexUI?.closeFeature();
    document.dispatchEvent(new CustomEvent("metroplex:featureclosed", {
      detail: { id: feature.id },
    }));
  };
  return <><PlacementHint /><feature.Component close={close} /></>;
}
