import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { cancelAndCloseConstructionFeature, installFeatureController } from "./App";
import { uiSessionStore } from "../state/uiSessionStore";

describe("feature controller", () => {
  const postMessage = vi.fn();
  const toggleClass = vi.fn();

  beforeEach(() => {
    postMessage.mockReset();
    toggleClass.mockReset();
    vi.stubGlobal("window", {
      chrome: { webview: { postMessage } }, dispatchEvent: vi.fn(),
    });
    vi.stubGlobal("document", {
      body: { classList: { toggle: toggleClass }, dataset: {} },
      querySelectorAll: () => [], getElementById: () => null,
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
      name: "CloseContext",
    }));
    expect(toggleClass).toHaveBeenLastCalledWith("modular-construction-open", false);
    expect(window.MetroplexUI?.activeFeature()).toBeNull();
  });

  it("supports direct catalog close, reopen and tool switching", () => {
    installFeatureController();
    expect(window.MetroplexUI?.openFeature("direct")).toBe(true);
    cancelAndCloseConstructionFeature();
    expect(window.MetroplexUI?.activeFeature()).toBeNull();
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({ name:"CloseContext" }));
    expect(window.MetroplexUI?.openFeature("direct")).toBe(true);
    expect(window.MetroplexUI?.openFeature("demolish")).toBe(true);
    expect(window.MetroplexUI?.activeFeature()).toBe("demolish");
    expect(window.MetroplexUI?.openFeature("roads")).toBe(true);
    expect(window.MetroplexUI?.activeFeature()).toBe("roads");
  });

  it("keeps programmatic closes local so navigation controls retain ownership", () => {
    installFeatureController();
    expect(window.MetroplexUI?.openFeature("roads")).toBe(true);

    window.MetroplexUI?.closeFeature();

    expect(postMessage).not.toHaveBeenCalled();
    expect(window.MetroplexUI?.activeFeature()).toBeNull();
  });

  it.each(["bus", "external", "service"] as const)(
    "opens retained %s management without replacing the native tool", category => {
      installFeatureController();
      expect(window.MetroplexUI?.openTransport(category)).toBe(true);
      expect(uiSessionStore.getSnapshot().transportCategory).toBe(category);
      expect(window.MetroplexUI?.activeFeature()).toBe("transit");
      expect(postMessage).not.toHaveBeenCalled();
    },
  );

  it("preserves a requested municipality while opening its brush, then resets it on close", () => {
    installFeatureController();
    window.MetroplexUI?.setMunicipalityTarget(2);
    window.MetroplexUI?.openFeature("municipality");
    expect(uiSessionStore.getSnapshot().municipalityTarget).toBe(2);
    window.MetroplexUI?.closeFeature();
    expect(uiSessionStore.getSnapshot().municipalityTarget).toBe(0);
  });
});
