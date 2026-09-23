import { isValidElement, type ReactElement, type ReactNode } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { FeatureProps } from "../../app/featureRegistry";
import type { PlayerSnapshot } from "../../bridge/protocol";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { CompactConstructionTray } from "../../components/CompactConstructionTray";
import { activateDemolition, DemolishTray } from "./DemolishTray";

type ButtonElement = ReactElement<{
  children?: ReactNode;
  disabled?: boolean;
  onClick?: () => void;
}>;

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
  return [...(node.type === "button" ? [node as ButtonElement] : []), ...buttons(node.props.children)];
}

function button(tree: ReactNode, label: string): ButtonElement {
  const found = buttons(tree).find((entry) => textContent(entry.props.children).includes(label));
  expect(found, `button ${label}`).toBeDefined();
  return found!;
}

describe("demolition refund and Undo contract", () => {
  const postMessage = vi.fn();
  const snapshot = (canUndo: boolean): PlayerSnapshot => ({
    type:"snapshot", terrain:{ canInfrastructureUndo:canUndo },
  });

  beforeEach(() => {
    postMessage.mockReset();
    vi.stubGlobal("window", {
      MetroplexI18n:{ locale:"en-US" },
      chrome:{ webview:{ postMessage } },
    });
  });

  afterEach(() => {
    authoritativeSnapshotStore.set(null);
    vi.unstubAllGlobals();
  });

  it("states that demolition has no refund and sends the shared native Undo command", () => {
    authoritativeSnapshotStore.set(snapshot(true));
    const tree = trayTree(DemolishTray);
    expect(textContent(tree)).toContain("No refund. After demolition, use Undo to restore it.");
    const undo = button(tree, "Undo last construction action");
    expect(undo.props.disabled).toBe(false);

    undo.props.onClick?.();

    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type:"infrastructureHistory", action:"undo",
    }));
  });

  it("activates native demolition when the tray opens", () => {
    activateDemolition();
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type:"control", name:"Demolition",
    }));
  });

  it("shows the Japanese notice and disables Undo when native history is empty", () => {
    window.MetroplexI18n = { locale:"ja-JP" };
    authoritativeSnapshotStore.set(snapshot(false));
    const tree = trayTree(DemolishTray);
    expect(textContent(tree)).toContain("返金なし。撤去後の取り消しはUndoで復元できます。");
    expect(button(tree, "直前の建設操作をUndo").props.disabled).toBe(true);
  });
});
