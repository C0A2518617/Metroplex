import { createRoot } from "react-dom/client";
import { App, installFeatureController } from "./app/App";
import { startWebViewBridge } from "./bridge/webViewBridge";
import { patchUiSession } from "./state/uiSessionStore";
import { transportCatalog, type TransportCategory } from "./features/transport/catalog";
import "./styles/tokens.css";
import "./styles/transport.css";
import "./styles/construction.css";
import "./styles/train-selection.css";
import "./styles/hud.css";
import { BottomHud } from "./hud/BottomHud";
import { InfoViewPanel } from "./hud/InfoViewPanel";
import { installNewsWorkspace } from "./hud/newsWorkspace";
import { installHudLayout } from "./hud/hudLayout";

const host = document.getElementById("metroplexFeatureRoot");
if (!host) throw new Error("Metroplex feature host is missing");

startWebViewBridge();
installNewsWorkspace();
installHudLayout();
installFeatureController();
createRoot(host).render(<App />);
// HUD: time controls, department advisers, news, city figures and info views.
const hudHost = document.getElementById("metroplexHudRoot");
if (hudHost) createRoot(hudHost).render(<><BottomHud /><InfoViewPanel /></>);

// The isolated probe and screenshot tooling can open one feature without a
// native command. Production navigation has no `feature` query parameter.
const previewParams = new URLSearchParams(window.location.search);
const previewFeature = previewParams.get("feature");
const previewCategory = previewParams.get("category");
if (["track", "station", "service"].includes(previewCategory ?? "")) {
  const category = previewCategory as TransportCategory;
  patchUiSession({
    transportCategory: category,
    transportSelection: transportCatalog.find((item) => item.category === category)?.id ??
      "rail.track.double",
    detailsExpanded: previewParams.get("details") === "1",
  });
}
if (previewFeature) window.MetroplexUI?.openFeature(previewFeature);
