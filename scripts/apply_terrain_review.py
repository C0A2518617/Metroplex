#!/usr/bin/env python3
"""One-shot hash-checked patch for the reviewed 96ff2af source snapshot."""
from pathlib import Path
import hashlib
import re

ROOT = Path(__file__).resolve().parents[1]
EXPECTED = {
    'shaders/terrain.hlsl': '3b2ff6f0bbf82d0cf8541a1d3d17a2e4c0b63b42',
    'shaders/terrain_material_field.hlsli': '897a14988ccc6dc18672f35f653a77c4f25a15af',
    'shaders/cinematic.hlsli': '2d341e8d6397c5e37d24294793dd3b64b98e3d46',
    'shaders/basic.hlsl': 'c5095d679552e37f9b44ff1a2d86f872c0b7c095',
    'engine/graphics/broadleaf_tree.h': 'eac534643e59df2ac044e99a5d6f906db1cb5c41',
    'cmake/MetroplexCpuContracts.cmake': 'e498d6d93fd92f2a15782bcb72e92a3b0047e3af',
    'cmake/MetroplexShaders.cmake': 'b9c8b2531cfffa064dfe240402699a69a1bea69b',
    'CMakeLists.txt': '04ee80511d29d8692495a6848bce8846f91adc3e',
}
texts = {}
for path, expected in EXPECTED.items():
    data = (ROOT/path).read_bytes()
    actual = hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()
    if actual != expected:
        raise SystemExit(f'{path}: source changed ({actual}); refusing to overwrite.')
    texts[path] = data.decode('utf-8')

def replace(path: str, old: str, new: str, count: int = 1) -> None:
    if texts[path].count(old) != count:
        raise SystemExit(f'{path}: expected {count} matches for {old[:100]!r}; no files written')
    texts[path] = texts[path].replace(old, new)

def between(path: str, start: str, end: str, replacement: str) -> None:
    text = texts[path]
    if text.count(start)!=1 or text.count(end)!=1:
        raise SystemExit(f'{path}: ambiguous range; no files written')
    a=text.index(start); b=text.index(end,a)
    texts[path]=text[:a]+replacement+text[b:]

field='shaders/terrain_material_field.hlsli'
replace(field, 'ByteAddressBuffer terrainMaterialField : register(t6);', '''#include "terrain_surface_contract.h"
ByteAddressBuffer terrainMaterialField : register(t6);

float4 terrainSurfaceWaterWeights(uint kind) {
    return float4(kind==0U ? 1.0f : 0.0f, kind==1U ? 1.0f : 0.0f,
        kind==2U ? 1.0f : 0.0f, kind==3U ? 1.0f : 0.0f);
}
uint terrainSurfaceWaterKind(float4 weights) {
    return terrain_surface_water_kind(weights.x,weights.y,weights.z,weights.w);
}''')
replace(field, 'float bank=0.0f, curvature=0.0f, validWeight=0.0f;',
'''float bank=0.0f, curvature=0.0f, validWeight=0.0f;
    float4 waterKinds=0.0f.xxxx;''')
replace(field, 'material+=m*coverWeight;', '''material+=m*coverWeight;
        waterKinds+=terrainSurfaceWaterWeights((data.x>>6U)&3U)*coverWeight;''')
replace(field, 'const float inverseValid=1.0f/validWeight;', '''const float inverseValid=1.0f/validWeight;
        // Continuous membership, discrete winner: Ocean + River never makes Lake.
        input.waterKindWeights=lerp(input.waterKindWeights,
            waterKinds*inverseValid,coverBlend);''')

terrain='shaders/terrain.hlsl'
replace(terrain, 'float3 woodlandWeights : TEXCOORD5;', '''float3 woodlandWeights : TEXCOORD5;
    // x/y/z/w = dry/ocean/lake/river membership. VirtualBakeVS also calls
    // main(), so native and cached paths carry the same semantics.
    float4 waterKindWeights : TEXCOORD6;''')
replace(terrain, 'const uint type_bits = (input.visual >> 6) & 3;', '''const uint type_bits = (input.visual >> 6) & 3;
    output.waterKindWeights = terrainSurfaceWaterWeights(type_bits);''')
replace(terrain, 'const uint water_type=input.materialAux.z>0.0f ? uint(input.materialAux.z+.5f):0U;',
    'const uint water_type=terrainSurfaceWaterKind(input.waterKindWeights);')
replace(terrain, '''const uint water_type = input.materialAux.z > 0.0f ?
        uint(input.materialAux.z + 0.5f) : 0U;''',
    'const uint water_type = terrainSurfaceWaterKind(input.waterKindWeights);')
replace(terrain, 'const float3 riparianFloor = float3(.064f, .100f, .046f);',
    'const float3 riparianFloor = float3(.090f, .125f, .065f);')
replace(terrain, 'const float3 denseForestFloor = float3(.055f, .078f, .034f);',
    'const float3 denseForestFloor = float3(.085f, .110f, .060f);')
replace(terrain, 'const float3 sparseForestFloor = float3(.112f, .151f, .068f);',
    'const float3 sparseForestFloor = float3(.125f, .160f, .080f);')
replace(terrain, '''const float terrainAmbientVisibility=(1.0f-.30f*slopeRelief*sheltered*daylight)*
        (1.0f-.24f*valleyHollow*slopeRelief)*(1.0f-.48f*forestFloorShelter);''',
'''const float forestVisibility = METROPLEX_FOREST_SHELTER != 0 ?
        terrain_surface_forest_visibility(forestFloorShelter) : 1.0f;
    const float terrainAmbientVisibility=(1.0f-.30f*slopeRelief*sheltered*daylight)*
        (1.0f-.24f*valleyHollow*slopeRelief)*forestVisibility;''')
replace(terrain, 'float surface_roughness = 0.90f;', '''float surface_roughness = 0.90f;
    // Provisional, weak albedo-correlated relief, not an authored height map.
    // Evaluate derivatives after both branches to avoid divergent gradients.
    float shoreRelief = 0.0f;''')
between(terrain, '        // One dominant generated material owns the three texture taps.',
    '        const float3 macroMeadow=', '''        // A 50% dominant-class switch abruptly changed visible detail.
        // Only smoothly vanishing contributions may skip texture samples.
        const float meadowPhotoWeight=terrain_surface_photo_weight(grass_f);
        const float alluviumPhotoWeight=terrain_surface_photo_weight(shore_f);
        const float mineralPhotoWeight=terrain_surface_photo_weight(soil_f+rock_f);
        const bool sampleMeadowPhoto = fineFade > 0.0f &&
            roadTextureSliceCount >= 13U && meadowPhotoWeight > 0.0f;
        const bool sampleAlluviumPhoto = fineFade > 0.0f &&
            roadTextureSliceCount >= 13U && alluviumPhotoWeight > 0.0f;
''')
replace(terrain, '0.58f * fineFade);', '0.58f * fineFade * meadowPhotoWeight);')
between(terrain, '        [branch] if (fineFade > .001f && dominantMineral &&',
    '            const float screeAmount = saturate((1.0f - mineralRock) *',
'''        [branch] if (fineFade > 0.0f && mineralPhotoWeight > 0.0f &&
            roadTextureSliceCount>=13U) {
            const float rockPhotoWeight=terrain_surface_photo_weight(mineralRock);
            const float soilPhotoWeight=terrain_surface_photo_weight(1.0f-mineralRock);
            float3 rockRelative=1.0f.xxx, soilRelative=1.0f.xxx;
            [branch] if (rockPhotoWeight > 0.0f) {
                const float3 photo=sampleTerrainTriplanar(input.worldPosition,
                    dpdx,dpdy,normal,1.8f,11.0f,seed^0x524f434bU);
                rockRelative=lerp(1.0f.xxx,clamp(photo/
                    float3(.2166f,.1816f,.1447f),.65f.xxx,1.35f.xxx),rockPhotoWeight);
            }
            [branch] if (soilPhotoWeight > 0.0f) {
                const float3 photo=sampleTerrainInteriorPatches(input.worldPosition.xz,
                    dpdx.xz,dpdy.xz,.90f,10.0f,seed^0x534f494cU).rgb;
                soilRelative=lerp(1.0f.xxx,clamp(photo/
                    float3(.1881f,.1495f,.1141f),.65f.xxx,1.35f.xxx),soilPhotoWeight);
            }
            mineral *= lerp(1.0f.xxx,lerp(soilRelative,rockRelative,mineralRock),
                .64f*fineFade*mineralPhotoWeight);
''')
replace(terrain, 'input.worldPosition.xz, dpdx.xz, dpdy.xz, 5.0f, 12.0f,',
    'input.worldPosition.xz, dpdx.xz, dpdy.xz, terrain_surface_shore_patch_metres, 12.0f,')
replace(terrain, 'input.worldPosition.xz, dpdx.xz, dpdy.xz, 1.2f, 12.0f,',
    'input.worldPosition.xz, dpdx.xz, dpdy.xz, terrain_surface_shore_patch_metres, 12.0f,',2)
replace(terrain, '''            bank *= lerp(1.0f.xxx,alluviumRelative,
                lerp(.26f,.64f,dryBank));''', '''            bank *= lerp(1.0f.xxx,alluviumRelative,
                lerp(.26f,.64f,dryBank)*fineFade*alluviumPhotoWeight);
            shoreRelief=dot(alluviumRelative-1.0f.xxx,float3(.2126f,.7152f,.0722f))*
                fineFade*alluviumPhotoWeight;''')
replace(terrain, 'color*=1.0f-shore_f*wetBank*.12f;',
    '// Wet reflectance is in bank; one shared damp multiplier follows.')
replace(terrain, '    color*=1-dampShore*.35f;\n', '')
replace(terrain, 'color = lerp(color, bank * (1.0f - wetBank * .12f), shore_f);',
    'color = lerp(color, bank, shore_f);')
replace(terrain, '    const float midFootprint = max(length(dpdx), length(dpdy));',
'''    // Apply once, after ordinary/cinematic material replacements.
    color*=terrain_surface_shore_darkening(dampShore);
    normal=cinemaBump(normal,input.worldPosition,shoreRelief,
        terrain_surface_shore_relief_metres*shore_f);
    const float midFootprint = max(length(dpdx), length(dpdy));''')
replace(terrain, '''                bank *= lerp(1.0f.xxx, clamp(gravelPhoto /
                    float3(.1782f, .1544f, .1264f), .52f.xxx, 1.58f.xxx), gravelFade * .65f);''',
'''                const float3 relativeGravel=clamp(gravelPhoto /
                    float3(.1782f,.1544f,.1264f),.52f.xxx,1.58f.xxx);
                const float shoreDetailWeight=terrain_surface_photo_weight(shore_f);
                bank *= lerp(1.0f.xxx,relativeGravel,gravelFade*.65f*shoreDetailWeight);
                shoreRelief=dot(relativeGravel-1.0f.xxx,float3(.2126f,.7152f,.0722f))*
                    gravelFade*shoreDetailWeight;''')
replace(terrain, 'if(water_type==1U) bank=lerp(float3(.19f,.17f,.13f),',
    'if(water_type==1U) bank=lerp(float3(.25f,.225f,.175f),',2)

cinema='shaders/cinematic.hlsli'
replace(cinema, '// Raster-only helpers. World-space distances are metres.',
'''#include "terrain_review_options.hlsli"
// Raster-only helpers. World-space distances are metres.''')
replace(cinema, '''    const float w=dot(row3.xyz,reflectedRay);
    if(enabled<=0.0f || w<=.001f)''',
'''#if METROPLEX_WATER_DIAGNOSTIC != 0
    return 0.0f.xxx;
#endif
    const float w=dot(row3.xyz,reflectedRay);
    if(enabled<=0.0f || w<=.001f)''')
replace(cinema, '    depth=depth<0 ? 4.0f : max(depth,0);', '''#if METROPLEX_WATER_DIAGNOSTIC == 1
    return float4(.08f,.18f,.25f,0.0f);
#elif METROPLEX_WATER_DIAGNOSTIC == 2
    const float diagnosticDepth=saturate(max(depth,0.0f)/8.0f);
    return float4(diagnosticDepth,1.0f-diagnosticDepth,.15f,0.0f);
#endif
    depth=depth<0 ? 4.0f : max(depth,0);''')
replace(cinema, '    const float footprint=max(length(ddx(xz)),length(ddy(xz)));\n    const float variance=',
'''#if METROPLEX_WATER_DIAGNOSTIC == 4
    n=float3(0,1,0);
#endif
    const float footprint=max(length(ddx(xz)),length(ddy(xz)));
    const float variance=''')
replace(cinema, '    float3 water=lerp(body,reflected*(1.0f-saturate(cachedSkyWeight)),',
'''#if METROPLEX_WATER_DIAGNOSTIC == 3
    fresnel=0.0f; solar=0.0f; cachedSkyWeight=0.0f;
#endif
    float3 water=lerp(body,reflected*(1.0f-saturate(cachedSkyWeight)),''')
replace(cinema, 'return float4(lerp(lerp(bed,sceneBed,sceneWeight),water,edge),',
'''// bed already contains sceneBed at sceneWeight; do not blend twice.
    return float4(lerp(bed,water,edge),''')
# Bypass later reflections and reflection-eligibility alpha in both near and
# terrain-owned overview water. Atmosphere/tone mapping intentionally remain.
for path in (terrain,'shaders/basic.hlsl'):
    pattern=r'(const float4 waterResult=cinemaWaterAndCache\(.*?;)'
    text,count=re.subn(pattern, r'\1\n#if METROPLEX_WATER_DIAGNOSTIC != 0\n        return float4(waterResult.rgb,1.0f);\n#endif', texts[path], flags=re.S)
    if count != 1:
        raise SystemExit(f'{path}: expected one shared water call, found {count}')
    texts[path]=text

tree='engine/graphics/broadleaf_tree.h'
replace(tree, '''const double tier=branch_height[species][terminal]+(random(20+scaffold)-.5)*
            (species==0 ? .020 : species==3 ? .17 : .075)+(terminal==3 ? (1-maturity)*.04 : 0);''',
'''// Pine tiers remain, but irregular scaffold heights and thicker sprays
        // break forest-wide horizontal shelves without adding leaf cards.
        const double scaffold_lift=species==0 ? (random(1500+scaffold)-.5)*.10 : 0.0;
        const double tier=std::clamp(branch_height[species][terminal]+(random(20+scaffold)-.5)*
            (species==0 ? .10 : species==3 ? .17 : .075)+scaffold_lift+
            (terminal==3 ? (1-maturity)*.04 : 0),.36,.94);''')
replace(tree, 'const double inward=species==0 ? 0 : spray<2 ? .38 : spray<5 ? .20 : 0;',
    'const double inward=species==0 ? (spray<2 ? .18 : spray<5 ? .08 : 0) : spray<2 ? .38 : spray<5 ? .20 : 0;')
replace(tree, 'const double vertical_spread=species==0 ? .024 : species==2 ? .075 : .14;',
    'const double vertical_spread=species==0 ? .085 : species==2 ? .075 : .14;')
replace(tree, '(species==0 ? .30 : 2.5);', '(species==0 ? 1.05 : 2.5);')
replace(tree, 'const double roll=species==0 ? (spray%4==0 ? tau*.25 : (random(salt+3)-.5)*.30) : random(salt+3)*tau;',
    'const double roll=species==0 ? (spray%4==0 ? tau*.25 : (random(salt+3)-.5)*.90) : random(salt+3)*tau;')
replace(tree, 'const double card_aspect=species==0 ? .34 : .68;',
    'const double card_aspect=species==0 ? .48 : .68;')
replace(tree, 'const float occlusion=static_cast<float>(terminal==0 ? .72 : .83+random(salt+6)*.13);',
'''const float occlusion=static_cast<float>(species==0 ? .88+random(salt+6)*.12 :
                    terminal==0 ? .72 : .83+random(salt+6)*.13);''')
replace(tree, 'color[0]*=.70F;color[1]*=.80F;color[2]*=.90F;',
    'color[0]*=.86F;color[1]*=.93F;color[2]*=.96F;')

# Include dependencies must rebuild CSOs when diagnostics/material rules change.
for path in ('CMakeLists.txt','cmake/MetroplexShaders.cmake'):
    token='"${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli"'
    count=texts[path].count(token)
    if not count:
        raise SystemExit(f'{path}: no cinematic include dependencies found')
    texts[path]=texts[path].replace(token,token+
        ' "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_surface_contract.h"'+
        ' "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_review_options.hlsli"')
    print(path, 'updated dependency references:', count)
texts['cmake/MetroplexCpuContracts.cmake']+='\n# Actual shared material rules and fixed-budget foliage generator.\nmetroplex_add_cpu_test(metroplex_terrain_review_tests tests/terrain_review_tests.cpp)\n'

# Only publish edits after every hash and anchor passes.
for path,text in texts.items():
    (ROOT/path).write_text(text,encoding='utf-8',newline='\n')
print('Applied terrain visual review to',len(texts),'existing files.')
