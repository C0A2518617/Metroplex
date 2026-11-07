export type ConstructionGroup = "roads" | "zoning" | "supply" | "emergency" | "landValue" | "terrain" | "area" | "demolish";

export const GROUP_LABELS: Record<ConstructionGroup, [string, string]> = {
  roads: ["道路", "Roads"], zoning: ["ゾーニング", "Zoning"], supply: ["供給", "Supply"],
  emergency: ["緊急", "Emergency"], landValue: ["地価", "Land value"], terrain: ["地形", "Terrain"],
  area: ["エリア", "Areas"], demolish: ["ブルドーザー", "Bulldozer"],
};

export const BUILD_GROUPS: Record<string, readonly string[]> = {
  supply: ["power", "water", "telecom", "waste"],
  emergency: ["fire", "police", "healthcare"],
  landValue: ["parks", "education"],
};

export function constructionGroup(feature: string, category = "power"): ConstructionGroup {
  if (feature === "build") return category === "other" ? "supply" :
    (Object.keys(BUILD_GROUPS).find(group => BUILD_GROUPS[group].includes(category)) as ConstructionGroup) ?? "supply";
  return ({ roads: "roads", transit: "roads", zones: "zoning", direct: "zoning", props: "landValue",
    terrain: "terrain", area: "area", municipality: "area", demolish: "demolish" } as Record<string, ConstructionGroup>)[feature] ?? "roads";
}

export function openConstructionFeature(feature: string, category?: string): void {
  const selector = category ? `.tool[data-tool="build"][data-build-category="${category}"]` : `.tool[data-tool="${feature}"]`;
  const button = document.querySelector<HTMLButtonElement>(selector);
  if (button && !button.disabled) button.click();
}
