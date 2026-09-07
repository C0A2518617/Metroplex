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

  it("sends a versioned flat command", () => {
    sendControl("RailTrackDouble");
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      protocolVersion: 1,
      type: "control",
      name: "RailTrackDouble",
    }));
  });

  it("keeps non-control fields available to the native parser", () => {
    sendCommand("roadElevation", { height:6 });
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: "roadElevation",
      height: 6,
    }));
  });
});
