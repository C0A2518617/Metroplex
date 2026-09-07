import { afterEach, describe, expect, it, vi } from "vitest";
import { startRailService, undoLastRailLineStop } from "./TransportTray";

describe("rail line editor commands", () => {
  afterEach(() => vi.unstubAllGlobals());

  it("uses the native back action for Undo stop", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });

    undoLastRailLineStop();

    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: "railLine",
      payload: { action: "back" },
      action: "back",
    }));
  });

  it("starts route editing as an action rather than selecting a service object", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });

    startRailService(false);

    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: "control",
      payload: { name: "RailService" },
      name: "RailService",
    }));
  });
});
