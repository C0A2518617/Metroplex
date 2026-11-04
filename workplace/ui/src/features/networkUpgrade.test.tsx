import { isValidElement, type ReactElement, type ReactNode } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { FeatureProps } from "../app/featureRegistry";
import type { PlayerSnapshot } from "../bridge/protocol";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import { CompactConstructionTray } from "../components/CompactConstructionTray";
import { formatPlacementHint, PlacementHint } from "../components/PlacementHint";
import { patchUiSession } from "../state/uiSessionStore";
import { ConstructionOption } from "../hud/ConstructionOption";
import { RoadsTray } from "./roads/RoadsTray";
import { TransportTray } from "./transport/TransportTray";

type ButtonElement = ReactElement<{
  children?: ReactNode;
  onClick?: () => void;
  "aria-pressed"?: boolean;
}>;

// SSR runs the real hooks/stores. Retaining the returned element also lets us
// exercise its bridge callbacks without introducing a second browser runtime.
function trayTree(Component: (props: FeatureProps) => ReactElement): ReactNode {
  let captured: ReactNode;
  function Capture() {
    captured = Component({ close: () => {} });
    return captured;
  }
  renderToStaticMarkup(<Capture />);
  const element = captured as ReactElement<Parameters<typeof CompactConstructionTray>[0]>;
  return element.type === CompactConstructionTray ? CompactConstructionTray(element.props) : captured;
}

function textContent(node: ReactNode): string {
  if (typeof node === "string" || typeof node === "number") return String(node);
  if (Array.isArray(node)) return node.map(textContent).join("");
  return isValidElement<{ children?: ReactNode }>(node) ? textContent(node.props.children) : "";
}

function buttons(node: ReactNode): ButtonElement[] {
  if (Array.isArray(node)) return node.flatMap(buttons);
  if (!isValidElement<{ children?: ReactNode }>(node)) return [];
  if (node.type === ConstructionOption) return buttons(ConstructionOption(node.props as Parameters<typeof ConstructionOption>[0]));
  return [...(node.type === "button" ? [node as ButtonElement] : []), ...buttons(node.props.children)];
}

function button(tree: ReactNode, name: string): ButtonElement {
  const found = buttons(tree).find((entry) => (String((entry.props as { "aria-label"?: string })["aria-label"] ?? "") + textContent(entry.props.children)).includes(name));
  expect(found, `button ${name}`).toBeDefined();
  return found!;
}

describe("network upgrade controls", () => {
  const postMessage = vi.fn();
  const snapshot = (patch: Partial<PlayerSnapshot> = {}): PlayerSnapshot => ({
    type: "snapshot",
    unlocks: { rail: true, collector: true },
    rail: { trackCount: 2, elevationMode: "Elevated" },
    ...patch,
  });
  const upgrade = (kind: "Road" | "Track", active = true) => ({
    active, kind, valid: true, reason: "UpgradeReady", cost: 440, distance: 24,
  });

  beforeEach(() => {
    postMessage.mockReset();
    const location = { search: "" };
    vi.stubGlobal("location", location);
    vi.stubGlobal("window", {
      location, MetroplexI18n: { locale: "en" },
      chrome: { webview: { postMessage } },
    });
    patchUiSession({ transportCategory: "track", transportSelection: "rail.track.double", detailsExpanded: false });
    authoritativeSnapshotStore.set(snapshot());
  });

  afterEach(() => {
    authoritativeSnapshotStore.set(null);
    vi.unstubAllGlobals();
  });

  it("selects island platform length and hides it for other stations", () => {
    patchUiSession({ transportCategory:"station", transportSelection:"rail.station.island" });
    let tree = trayTree(TransportTray);
    expect(button(tree, "Platform length: 3 cars").props["aria-pressed"]).toBe(true);
    button(tree, "Platform length: 15 cars").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type:"railStationPlatformCars", cars:15,
    }));
    authoritativeSnapshotStore.set(snapshot({ rail:{ platformCars:15 } }));
    tree = trayTree(TransportTray);
    expect(button(tree, "Platform length: 15 cars").props["aria-pressed"]).toBe(true);
    expect(button(tree, "Platform length: 3 cars").props["aria-pressed"]).toBe(false);
    vi.stubGlobal("window", { location:{ search:"" }, MetroplexI18n:{ locale:"ja" },
      chrome:{ webview:{ postMessage } } });
    expect(button(trayTree(TransportTray), "ホーム長: 15両").props["aria-pressed"]).toBe(true);
    vi.stubGlobal("window", { location:{ search:"" }, MetroplexI18n:{ locale:"en" },
      chrome:{ webview:{ postMessage } } });
    patchUiSession({ transportSelection:"rail.station.local" });
    expect(buttons(trayTree(TransportTray)).some(entry =>
      String((entry.props as { "aria-label"?: string })["aria-label"]).includes("Platform length:"))).toBe(false);
    patchUiSession({ transportSelection:"rail.station.island" });
    expect(button(trayTree(TransportTray), "Platform length: 15 cars").props["aria-pressed"]).toBe(true);
  });

  it("toggles road upgrade using authoritative state and hides geometry controls", () => {
    let tree = trayTree(RoadsTray);
    expect(button(tree, "Upgrade").props["aria-pressed"]).toBe(false);
    button(tree, "Upgrade").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "networkUpgrade", kind: "Road", enabled: true,
    }));

    authoritativeSnapshotStore.set(snapshot({ upgrade: upgrade("Road") }));
    tree = trayTree(RoadsTray);
    expect(button(tree, "Upgrade").props["aria-pressed"]).toBe(true);
    expect(textContent(tree)).not.toContain("Height");
    expect(buttons(tree).some((entry) => textContent(entry.props.children).includes("Straight"))).toBe(false);
    button(tree, "Upgrade").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "networkUpgrade", kind: "Road", enabled: false,
    }));
  });

  it("selects a replacement road type without sending an upgrade cancellation", () => {
    authoritativeSnapshotStore.set(snapshot({ upgrade: upgrade("Road") }));
    button(trayTree(RoadsTray), "Collector").props.onClick?.();
    expect(postMessage).toHaveBeenCalledTimes(1);
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "control", name: "RoadCollector",
    }));
    expect(button(trayTree(RoadsTray), "Upgrade").props["aria-pressed"]).toBe(true);
  });

  it("offers spacious road-grid presets and reports the pending layout", () => {
    authoritativeSnapshotStore.set(snapshot({
      construction: {
        roadMode: "Grid", gridSpacing: 48, gridRoads: 12,
        gridWidth: 144, gridDepth: 96,
      },
    }));
    const tree = trayTree(RoadsTray);
    expect(button(tree, "48m").props["aria-pressed"]).toBe(true);
    expect(textContent(tree)).toContain("12 roads · 144 × 96 m");
    button(tree, "96m").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "roadGridSpacing", spacing: 96,
    }));
  });

  it("keeps rail upgrade active while choosing track count and suppresses structure controls", () => {
    authoritativeSnapshotStore.set(snapshot({ upgrade: upgrade("Track") }));
    const tree = trayTree(TransportTray);
    expect(button(tree, "Upgrade").props["aria-pressed"]).toBe(true);
    expect(textContent(tree)).not.toContain("Structure");
    expect(buttons(tree).some((entry) => textContent(entry.props.children) === "Elevated")).toBe(false);
    button(tree, "Single track").props.onClick?.();
    expect(postMessage).toHaveBeenCalledTimes(1);
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "railTrackConfig", tracks: 1, elevation: "Elevated",
    }));
    expect(button(trayTree(TransportTray), "Upgrade").props["aria-pressed"]).toBe(true);
    button(tree, "Upgrade").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "networkUpgrade", kind: "Track", enabled: false,
    }));
  });

  it("ends track upgrade before selecting four tracks and hides its entry for four tracks", () => {
    authoritativeSnapshotStore.set(snapshot({ upgrade: upgrade("Track"), rail: { trackCount:2, elevationMode:"Underground", heightOffset:-8 } }));
    button(trayTree(TransportTray), "Quadruple track").props.onClick?.();
    expect(postMessage).toHaveBeenNthCalledWith(1, expect.objectContaining({ type:"networkUpgrade", kind:"Track", enabled:false }));
    expect(postMessage).toHaveBeenNthCalledWith(2, expect.objectContaining({ type:"railTrackConfig", tracks:4, elevation:"Underground", height:-8 }));
    authoritativeSnapshotStore.set(snapshot({ rail: { trackCount:4, elevationMode:"Underground", heightOffset:-8 } }));
    expect(buttons(trayTree(TransportTray)).some((entry) => textContent(entry.props.children).includes("Upgrade"))).toBe(false);
  });

  it("adjusts signed rail height while underground and offers zero-height recovery", () => {
    authoritativeSnapshotStore.set(snapshot({ rail: { trackCount: 1, elevationMode: "Underground", heightOffset: -6 } }));
    const tree = trayTree(TransportTray);
    expect(textContent(tree)).toContain("Track height");
    expect(textContent(tree)).toContain("-6 m");
    button(tree, "−1 m").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({ type:"railTrackConfig", height:-7 }));
    button(tree, "＋1 m").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({ type:"railTrackConfig", height:-5 }));
    button(tree, "Ground 0 m").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({ type:"railTrackConfig", height:0 }));
    button(tree, "Double track").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({ type:"railTrackConfig", tracks:2, height:-6 }));
  });

  it("enables the current network kind even if another kind was active", () => {
    authoritativeSnapshotStore.set(snapshot({ upgrade: upgrade("Road") }));
    const tree = trayTree(TransportTray);
    expect(button(tree, "Upgrade").props["aria-pressed"]).toBe(false);
    button(tree, "Upgrade").props.onClick?.();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "networkUpgrade", kind: "Track", enabled: true,
    }));
  });

  it("ends track replacement when switching to station construction", () => {
    authoritativeSnapshotStore.set(snapshot({ upgrade: upgrade("Track") }));
    button(trayTree(TransportTray), "Stations & Depot").props.onClick?.();
    expect(postMessage).toHaveBeenNthCalledWith(postMessage.mock.calls.length - 1,
      expect.objectContaining({
      type: "networkUpgrade", kind: "Track", enabled: false,
    }));
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "control", name: "RailStationLocal",
    }));
    authoritativeSnapshotStore.set(snapshot({ upgrade: upgrade("Track", false) }));
    const tree = trayTree(TransportTray);
    expect(textContent(tree)).toContain("Local Station");
    expect(buttons(tree).some((entry) => textContent(entry.props.children).includes("Upgrade"))).toBe(false);
  });

  it("explains occupied infrastructure and service-dependent rail blocks in Japanese", () => {
    expect(formatPlacementHint({ active:true, valid:false, kind:"Track", reason:"The other track is used by a rail service" }, false)?.reason)
      .toBe("撤去する側の線路が路線に使われています");
    expect(formatPlacementHint({ active:true, valid:false, reason:"Occupied" }, false)?.reason)
      .toBe("既存の建物・設備と重なっています");
  });

  it("prioritizes upgrade diagnostics over stale road and rail placement previews", () => {
    authoritativeSnapshotStore.set(snapshot({
      upgrade: { ...upgrade("Road"), valid: false, reason: "InsufficientFunds", cost: 1250 },
      construction: { active: true, valid: true, kind: "Road", reason: "SelectEnd", cost: 10 },
      rail: { construction: { active: true, valid: true, kind: "Station", reason: "Ready", cost: 20 } },
    }));
    const markup = renderToStaticMarkup(<PlacementHint />);
    expect(markup).toContain("BLOCKED");
    expect(markup).toContain("Insufficient funds");
    expect(markup).toContain("3.75億円");
    expect(markup).not.toContain("Station");
    expect(markup).not.toContain("Select end");
  });

  it("labels an upgrade as replacement and restores normal hints after disabling it", () => {
    authoritativeSnapshotStore.set(snapshot({ upgrade: upgrade("Track") }));
    let markup = renderToStaticMarkup(<PlacementHint />);
    expect(markup).toContain("UPGRADE");
    expect(markup).toContain("alignment and height stay fixed");
    expect(markup).toContain("24.0m");

    authoritativeSnapshotStore.set(snapshot({
      upgrade: upgrade("Track", false),
      construction: { active: true, valid: true, kind: "Road", reason: "Ready", cost: 11 },
    }));
    markup = renderToStaticMarkup(<PlacementHint />);
    expect(markup).toContain("PLACE");
    expect(markup).not.toContain("UPGRADE");
    expect(markup).toContain("330万円");
  });
});
