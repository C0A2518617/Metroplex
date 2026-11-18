export {};

declare global {
  function formatYen(units: unknown): string;
  interface Window {
    chrome?: {
      webview?: {
        postMessage(message: unknown): void;
        addEventListener(type: "message", listener: (event: MessageEvent) => void): void;
      };
    };
    MetroplexI18n?: {
      locale?: string;
      text?(value: string): string;
      source?(value: unknown): string;
      pair?(ja: string, en: string): string;
    };
    MetroplexUI?: {
      openFeature(id: string): boolean;
      openTransport(category: "service" | "bus" | "external"): boolean;
      closeFeature(): void;
      activeFeature(): string | null;
      setMunicipalityTarget(id: number): void;
    };
    MetroplexBuildCategory?: string;
    MetroplexMunicipalLand?: { update(state?: import("./hud/cityReportPanels").MunicipalLandState): void };
    MetroplexIndustryReport?: {
      nameFor(name: string): string;
      update(state?: import("./hud/cityReportPanels").IndustryEconomyState): void;
    };
    /** Legacy panels opened from the HUD (legacy/app.js). */
    MetroplexPanels?: {
      toggleCityFeed(): void;
      openStatsChart(key: string): void;
      openServiceBudget(): void;
    };
  }
}
