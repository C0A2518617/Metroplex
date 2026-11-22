import { toUiPair, type UiPairFn } from "./useLocale";

export function trayText(englishOrPair: boolean | UiPairFn) {
  const t = toUiPair(englishOrPair);
  return {
    detailsLabel: t("詳細", "Details"),
    lessLabel: t("閉じる", "Less"),
    emptyText: t("このカテゴリで利用できる項目はありません。", "No available item in this category."),
    detailLabels: [
      t("建設費", "Construction"),
      t("維持費", "Maintenance"),
      t("能力", "Capacity"),
      t("敷地", "Footprint"),
    ] as [string, string, string, string],
  };
}

export function previewCategory(allowed: readonly string[], fallback: string): string {
  const requested = new URLSearchParams(window.location.search).get("category");
  return requested && allowed.includes(requested) ? requested : fallback;
}
