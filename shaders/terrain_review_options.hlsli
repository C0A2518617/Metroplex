#ifndef METROPLEX_TERRAIN_REVIEW_OPTIONS_HLSLI
#define METROPLEX_TERRAIN_REVIEW_OPTIONS_HLSLI
// Development-only compile switches. Keep defaults for ordinary play.
// scripts/terrain_review_diagnostics.py changes these values, then rebuild.
// 0: production; 1: flat water; 2: water depth; 3: no reflections;
// 4: flat water normals; 5: flat normals without reflected clouds;
// 6: flat normals without direct sun. These three bypass sky cache/SSR.
// 7: foam only disabled; cache, reflections and all other water paths remain.
#ifndef METROPLEX_WATER_DIAGNOSTIC
#define METROPLEX_WATER_DIAGNOSTIC 0
#endif
#ifndef METROPLEX_FOREST_SHELTER
#define METROPLEX_FOREST_SHELTER 1
#endif
#if METROPLEX_WATER_DIAGNOSTIC < 0 || METROPLEX_WATER_DIAGNOSTIC > 7
#error Invalid METROPLEX_WATER_DIAGNOSTIC
#endif
#endif
