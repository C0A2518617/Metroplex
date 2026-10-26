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
      location: { search:"?details=1" },
      chrome: { webview: { postMessage } },
    });
    vi.stubGlobal("location", { search:"?details=1" });
  });

  afterEach(() => {
    authoritativeSnapshotStore.set(null);
    vi.unstubAllGlobals();
  });

  it("defaults to keeping endpoint heights and sends the terrain hugging choice", () => {
    authoritativeSnapshotStore.set({ type:"snapshot" } as PlayerSnapshot);
    const buttons = roadButtons();
    expect(button(buttons, "Follow terrain").props["aria-pressed"]).toBe(false);
    button(buttons, "Follow terrain").props.onClick?.();
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type:"roadHeightMode", mode:"FollowTerrain",
    }));
  });

  it("reflects the native terrain mode and can restore the bridge friendly default", () => {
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
