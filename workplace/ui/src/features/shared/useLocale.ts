import { useEffect, useState } from "react";

export type UiPairFn = (ja: string, en: string) => string;

export function toUiPair(englishOrPair: boolean | UiPairFn): UiPairFn {
  if (typeof englishOrPair === "function") return englishOrPair;
  return (ja, en) => (englishOrPair ? en : ja);
}

export function resolveUiPair(locale?: string): UiPairFn {
  const active = locale ?? (typeof window !== "undefined" ? window.MetroplexI18n?.locale : undefined) ?? "ja-JP";
  return (ja: string, en: string) => {
    if (typeof window !== "undefined" && typeof window.MetroplexI18n?.pair === "function") {
      return window.MetroplexI18n.pair(ja, en);
    }
    return active.toLowerCase().startsWith("ja") ? ja : en;
  };
}

export function useLocale(): string {
  const read = () => (typeof window !== "undefined" ? window.MetroplexI18n?.locale : undefined) || "ja-JP";
  const [locale, setLocale] = useState(read);
  useEffect(() => {
    const update = () => setLocale(read());
    document.addEventListener("metroplex:localechange", update);
    return () => document.removeEventListener("metroplex:localechange", update);
  }, []);
  return locale;
}

export function useEnglishUi(): boolean {
  const locale = useLocale();
  return !locale.toLowerCase().startsWith("ja");
}

export function useUiPair(): UiPairFn {
  const locale = useLocale();
  return resolveUiPair(locale);
}
