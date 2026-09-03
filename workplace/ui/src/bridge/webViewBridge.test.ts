import { beforeEach, describe, expect, it, vi } from "vitest";
import { sendCommand, sendControl } from "./webViewBridge";

describe("WebView command bridge", () => {
  const postMessage = vi.fn();

  beforeEach(() => {
    postMessage.mockReset();
    vi.stubGlobal("window", {
      chrome: { webview: { postMessage } },
      dispatchEvent: vi.fn(),
    });
  });

  it("sends a versioned envelope with transition-compatible fields", () => {
    sendControl("RailTrackDouble");
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      protocolVersion: 1,
      type: "control",
      payload: { name:"RailTrackDouble" },
      name: "RailTrackDouble",
    }));
  });

  it("keeps non-control payloads available to the native parser", () => {
    sendCommand("roadElevation", { height:6 });
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: "roadElevation",
      payload: { height:6 },
      height: 6,
    }));
  });
});
