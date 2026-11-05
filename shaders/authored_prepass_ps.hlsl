#include "basic.hlsl"

// No colour outputs, SV_Depth override, or earlydepthstencil attribute: cutouts
// must run before a surviving fragment can write its rasterized biased depth.
// Only clip/discard and their dependencies survive DXC dead-code elimination.
void authoredPrepassPS(PixelInput input) {
    evaluateAuthoredOpaqueCoverage(input);
}

void aerialAuthoredPrepassPS(PixelInput input) {
    evaluateAerialAuthoredOpaqueCoverage(input);
}
