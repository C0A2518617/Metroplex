import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { cancelAndCloseConstructionFeature, installFeatureController } from "./App";

describe("feature controller", () => {
  const postMessage = vi.fn();
  const toggleClass = vi.fn();

  beforeEach(() => {
    postMessage.mockReset();
    toggleClass.mockReset();
    vi.stubGlobal("window", {
      chrome: { webview: { postMessage } },
    });
    vi.stubGlobal("document", {
      body: { classList: { toggle: toggleClass } },
    });
  });

  afterEach(() => vi.unstubAllGlobals());

  it("cancels the authoritative native tool when the player closes construction", () => {
    installFeatureController();
    expect(window.MetroplexUI?.openFeature("roads")).toBe(true);

    cancelAndCloseConstructionFeature();

    expect(postMessage).toHaveBeenCalledTimes(1);
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: "control",
      payload: { name: "CloseContext" },
      name: "CloseContext",
    }));
    expect(toggleClass).toHaveBeenLastCalledWith("modular-construction-open", false);
    expect(window.MetroplexUI?.activeFeature()).toBeNull();
  });

  it("keeps programmatic closes local so navigation controls retain ownership", () => {
    installFeatureController();
    expect(window.MetroplexUI?.openFeature("roads")).toBe(true);

    window.MetroplexUI?.closeFeature();

    expect(postMessage).not.toHaveBeenCalled();
    expect(window.MetroplexUI?.activeFeature()).toBeNull();
  });
});
