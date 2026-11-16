import { isValidElement, type ReactElement, type ReactNode } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { PlayerSnapshot } from "../../bridge/protocol";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { CompactConstructionTray } from "../../components/CompactConstructionTray";
import { ConstructionOption } from "../../hud/ConstructionOption";
import { RoadsTray } from "./RoadsTray";

type Button = ReactElement<{ children?: ReactNode; onClick?: () => void; "aria-pressed"?: boolean }>;

function roadButtons(): Button[] {
  let captured: ReactNode;
  function Capture() {
    const tray = RoadsTray({ close: () => {} }) as ReactElement<Parameters<typeof CompactConstructionTray>[0]>;
    captured = tray.type === CompactConstructionTray ? CompactConstructionTray(tray.props) : tray;
    return captured;
  }
  renderToStaticMarkup(<Capture />);
  const tray = captured as ReactElement<Parameters<typeof CompactConstructionTray>[0]>;
  const root = tray;
  const collect = (node: ReactNode): Button[] => {
    if (Array.isArray(node)) return node.flatMap(collect);
    if (!isValidElement<{ children?: ReactNode }>(node)) return [];
    if (node.type === ConstructionOption) return collect(ConstructionOption(node.props as Parameters<typeof ConstructionOption>[0]));
    return [...(node.type === "button" ? [node as Button] : []), ...collect(node.props.children)];
  };
  return collect(root);
}

function button(buttons: Button[], label: string): Button {
  const found = buttons.find((entry) => (entry.props as { "aria-label"?: string })["aria-label"] === label || entry.props.children === label);
  expect(found, `button ${label}`).toBeDefined();
  return found!;
}

describe("road height profile controls", () => {
  const postMessage = vi.fn();

  beforeEach(() => {
    postMessage.mockReset();
    vi.stubGlobal("window", {
      MetroplexI18n: { locale:"en-US" },
      location: { search:"" },
      chrome: { webview: { postMessage } },
    });
    vi.stubGlobal("location", { search:"" });
  });

  afterEach(() => {
    authoritativeSnapshotStore.set(null);
    vi.unstubAllGlobals();
  });

  it("defaults to following terrain and can switch to keeping endpoint heights", () => {
    authoritativeSnapshotStore.set({ type:"snapshot" } as PlayerSnapshot);
    const buttons = roadButtons();
    expect(button(buttons, "Follow terrain").props["aria-pressed"]).toBe(true);
    button(buttons, "Follow terrain").props.onClick?.();
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type:"roadHeightMode", mode:"KeepEndpoints",
    }));
  });

  it("hides advanced snap and anarchy controls behind the Advanced toggle", () => {
    authoritativeSnapshotStore.set({ type:"snapshot" } as PlayerSnapshot);
    const buttons = roadButtons();
    expect(button(buttons, "Advanced").props["aria-pressed"]).toBe(false);
    expect(buttons.some((entry) => entry.props.children === "90°")).toBe(false);
    expect(buttons.some((entry) => String(entry.props.children).includes("Anarchy"))).toBe(false);
  });

  it("selects station street through the road builder", () => {
    authoritativeSnapshotStore.set({ type:"snapshot" } as PlayerSnapshot);
    button(roadButtons(), "Station street").props.onClick?.();
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type:"roadBuilder", action:"selectStationStreet",
    }));
  });

  it("reflects the native terrain mode and can switch to the bridge friendly mode", () => {
    authoritativeSnapshotStore.set({
      type:"snapshot", roadHeightMode:"FollowTerrain",
    } as PlayerSnapshot);
    const buttons = roadButtons();
    expect(button(buttons, "Follow terrain").props["aria-pressed"]).toBe(true);
    button(buttons, "Follow terrain").props.onClick?.();
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type:"roadHeightMode", mode:"KeepEndpoints",
    }));
  });
});
