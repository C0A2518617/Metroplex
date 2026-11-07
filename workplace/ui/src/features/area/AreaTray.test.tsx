import { isValidElement, type ReactElement, type ReactNode } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, describe, expect, it, vi } from "vitest";
import type { PlayerSnapshot } from "../../bridge/protocol";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { CompactConstructionTray } from "../../components/CompactConstructionTray";
import { AreaTray } from "./AreaTray";

function buttons(node: ReactNode): ReactElement<Record<string, unknown>>[] {
  if (Array.isArray(node)) return node.flatMap(buttons);
  if (!isValidElement<{ children?: ReactNode }>(node)) return [];
  return [...(node.type === "button" ? [node as ReactElement<Record<string, unknown>>] : []),
    ...buttons(node.props.children)];
}

describe("area construction controls", () => {
  afterEach(() => { authoritativeSnapshotStore.set(null); vi.unstubAllGlobals(); });
  it("shows placement failures and sends finish or point undo to the native tool", () => {
    const sent: Record<string, unknown>[] = [];
    vi.stubGlobal("window", { chrome:{ webview:{ postMessage:(message: Record<string, unknown>) => sent.push(message) } },
      location:{ search:"" }, dispatchEvent() {} });
    vi.stubGlobal("formatYen", (value: unknown) => `¥${value}`);
    authoritativeSnapshotStore.set({ areaTool:{ active:true, mode:"Parking", points:3, cost:100, status:"Water" } } as PlayerSnapshot);
    let tray: ReactElement<Parameters<typeof CompactConstructionTray>[0]> | undefined;
    function Capture() { tray = AreaTray({ close() {} }); return tray; }
    renderToStaticMarkup(<Capture />);
    expect(renderToStaticMarkup(<>{tray?.props.status}</>)).toContain("水域には配置できません");
    const actions = buttons(tray?.props.assist);
    const finish = actions.find(button => button.props.children === "確定");
    expect(finish?.props.disabled).toBe(false);
    (finish?.props.onClick as () => void)();
    expect(sent.at(-1)).toMatchObject({ type:"areaTool", action:"finish" });
    const cancel = actions.find(button => button.props.children === "描画を取消");
    (cancel?.props.onClick as () => void)();
    expect(sent.at(-1)).toMatchObject({ type:"areaTool", action:"cancel" });
  });
});
