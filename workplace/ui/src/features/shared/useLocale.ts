import { useEffect, useState } from "react";

export function useEnglishUi(): boolean {
  const read = () => window.MetroplexI18n?.locale?.toLowerCase().startsWith("en") ?? false;
  const [english, setEnglish] = useState(read);
  useEffect(() => {
    const update = () => setEnglish(read());
    document.addEventListener("metroplex:localechange", update);
    return () => document.removeEventListener("metroplex:localechange", update);
  }, []);
  return english;
}
