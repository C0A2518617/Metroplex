import { createRoot } from "react-dom/client";
import { flushSync } from "react-dom";
import { App, installFeatureController } from "./app/App";
import { sendCommand, startWebViewBridge } from "./bridge/webViewBridge";
import { patchUiSession } from "./state/uiSessionStore";
import { transportCatalog, type TransportCategory } from "./features/transport/catalog";
import "./styles/tokens.css";
import "./styles/transport.css";
import "./styles/construction.css";
import "./styles/train-selection.css";
import "./styles/hud.css";
import { BottomHud } from "./hud/BottomHud";
import { InfoViewPanel } from "./hud/InfoViewPanel";
import { RouteSheetHost } from "./features/transport/RouteSheet";
import "./styles/route-sheet.css";
import { installNewsWorkspace } from "./hud/newsWorkspace";
import { installHudLayout } from "./hud/hudLayout";
import { installCityReportPanels } from "./hud/cityReportPanels";

const host = document.getElementById("metroplexFeatureRoot");
if (!host) throw new Error("Metroplex feature host is missing");

startWebViewBridge();
installNewsWorkspace();
installHudLayout();
installFeatureController();
installCityReportPanels();
// A bridge-ready document must already own its shipped controls. The native
// host may send its first snapshot immediately in response to this handshake.
const hudHost = document.getElementById("metroplexHudRoot");
if (!hudHost) throw new Error("Metroplex HUD host is missing");
flushSync(() => {
  createRoot(host).render(<App />);
  createRoot(hudHost).render(<><BottomHud /><InfoViewPanel /><RouteSheetHost /></>);
});
sendCommand("ready");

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
