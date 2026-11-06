import { isValidElement, type ReactElement, type ReactNode } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { FeatureProps } from "../../app/featureRegistry";
import type { PlayerSnapshot } from "../../bridge/protocol";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { CompactConstructionTray } from "../../components/CompactConstructionTray";
import { ConstructionOption } from "../../hud/ConstructionOption";
import { brushRadii, MunicipalityTray, nextBrushRadius } from "./MunicipalityTray";
import { patchUiSession } from "../../state/uiSessionStore";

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
  return isValidElement<{ children?: ReactNode }>(node) ? String((node.props as { "aria-label"?: string; label?: string })["aria-label"] ?? (node.props as { label?: string }).label ?? "") + textContent(node.props.children) : "";
}

function elements(node: ReactNode, type: string): ReactElement<Record<string, unknown>>[] {
  if (Array.isArray(node)) return node.flatMap(child => elements(child, type));
  if (!isValidElement<{ children?: ReactNode }>(node)) return [];
  if (node.type === ConstructionOption) return elements(ConstructionOption(node.props as Parameters<typeof ConstructionOption>[0]), type);
  return [...(node.type === type ? [node as ReactElement<Record<string, unknown>>] : []),
    ...elements(node.props.children, type)];
}

describe("municipal territory brush tray", () => {
  const posted: Record<string, unknown>[] = [];
  beforeEach(() => {
    posted.length = 0;
    vi.stubGlobal("window", { chrome:{ webview:{ postMessage:(message: Record<string, unknown>) => posted.push(message) } },
      addEventListener() {}, dispatchEvent() {}, location:{ search:"" } });
  });
  afterEach(() => {
    vi.unstubAllGlobals();
    authoritativeSnapshotStore.set(null);
    patchUiSession({ municipalityTarget:0 });
  });

  it("steps the brush through bounded radii", () => {
    expect(nextBrushRadius(48, 1)).toBe(64);
    expect(nextBrushRadius(48, -1)).toBe(32);
    expect(nextBrushRadius(brushRadii[0], -1)).toBe(brushRadii[0]);
    expect(nextBrushRadius(256, 1)).toBe(256);
    expect(nextBrushRadius(500, 1)).toBe(256);
  });

  it("offers paint and erase, lists only painted towns as targets and reports area", () => {
    authoritativeSnapshotStore.set({ regionalNetwork:{
      municipalities:[
        { id:1, name:"蘇我", isDefault:true },
        { id:2, name:"港市", areaKm2:1.25, cells:1221 },
        { id:3, name:"川沿", areaKm2:.5, cells:488 },
      ],
      paint:{ canUndo:true },
    } } as PlayerSnapshot);
    const tree = trayTree(MunicipalityTray);
    const text = textContent(tree);
    expect(text).toContain("区域を塗る");
    expect(text).toContain("区域を消す");
    expect(text).toContain("2 自治体 · 区域 1.75 km²");
    const options = elements(tree, "option").map(option => textContent(option.props.children as ReactNode));
    expect(options).toEqual(["自動（塗り始めた場所）", "港市", "川沿"]);
    const undo = elements(tree, "button").find(button => button.props["aria-label"] === "区域を元に戻す");
    expect(undo?.props.disabled).toBe(false);
    (undo?.props.onClick as () => void)();
    expect(posted.at(-1)).toMatchObject({ type:"municipalityHistory", action:"undo" });
  });

  it("keeps the municipality requested by the detail panel as the paint target", () => {
    authoritativeSnapshotStore.set({ regionalNetwork:{ municipalities:[
      { id:1, name:"Metroplex", isDefault:true }, { id:2, name:"港市", areaKm2:0 },
    ] } } as PlayerSnapshot);
    patchUiSession({ municipalityTarget:2 });
    const tree = trayTree(MunicipalityTray);
    const select = elements(tree, "select")[0];
    expect(select.props.value).toBe(2);
    expect(elements(select, "option").map(option => option.props.value)).toEqual([0, 2]);
    expect(textContent(tree)).toContain("選択した自治体の区域を塗ります。");
  });
});
