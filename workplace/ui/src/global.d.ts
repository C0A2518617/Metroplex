export {};

declare global {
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
    };
    MetroplexUI?: {
      openFeature(id: string): boolean;
      closeFeature(): void;
      activeFeature(): string | null;
    };
    MetroplexBuildCategory?: string;
    /** Legacy panels opened from the HUD (legacy/app.js). */
    MetroplexPanels?: {
      toggleCityFeed(): void;
      openStatsChart(key: string): void;
      openServiceBudget(): void;
    };
  }
}
