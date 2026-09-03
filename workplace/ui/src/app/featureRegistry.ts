import type { ComponentType } from "react";

export interface FeatureProps {
  close(): void;
}

export interface FeatureDefinition {
  id: string;
  Component: ComponentType<FeatureProps>;
}

export interface FeatureModule {
  default: FeatureDefinition;
}

export function discoverFeatures(
  modules: Record<string, FeatureModule>,
): ReadonlyMap<string, FeatureDefinition> {
  const features = new Map<string, FeatureDefinition>();
  Object.entries(modules).forEach(([path, module]) => {
    const feature = module.default;
    if (!feature?.id || !feature.Component)
      throw new Error(`Invalid Metroplex UI feature module: ${path}`);
    if (features.has(feature.id))
      throw new Error(`Duplicate Metroplex UI feature: ${feature.id}`);
    features.set(feature.id, feature);
  });
  return features;
}
