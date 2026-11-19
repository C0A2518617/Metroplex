import { useEffect, useState } from "react";

export function useLocale(): string {
  const read = () => window.MetroplexI18n?.locale || "ja-JP";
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

export function useUiPair(): (ja: string, en: string) => string {
  const locale = useLocale();
  return (ja: string, en: string) => {
    if (window.MetroplexI18n?.pair) return window.MetroplexI18n.pair(ja, en);
    return locale.toLowerCase().startsWith("ja") ? ja : en;
  };
}
