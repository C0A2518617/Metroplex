export function trayText(english: boolean) {
  return english ? {
    detailsLabel:"Details", lessLabel:"Less", emptyText:"No available item in this category.",
    detailLabels:["Construction", "Maintenance", "Capacity", "Footprint"] as [string,string,string,string],
  } : {
    detailsLabel:"詳細", lessLabel:"閉じる", emptyText:"このカテゴリで利用できる項目はありません。",
    detailLabels:["建設費", "維持費", "能力", "敷地"] as [string,string,string,string],
  };
}

export function previewCategory(allowed: readonly string[], fallback: string): string {
  const requested = new URLSearchParams(window.location.search).get("category");
  return requested && allowed.includes(requested) ? requested : fallback;
}
