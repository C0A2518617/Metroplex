import type { FeatureDefinition } from "../../app/featureRegistry";
import { TransportTray } from "./TransportTray";

const transportFeature: FeatureDefinition = {
  id: "transit",
  Component: TransportTray,
};

export default transportFeature;
