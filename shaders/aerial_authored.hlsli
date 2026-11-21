// Ordinary city overview material. Window frames, recesses and surface grain
// come from the existing mipmapped colour atlases.
float4 shadeAerialAuthored(PixelInput input, bool clearPane) {
    if(leafSpray(input)) clip(leafSprayMask(input));
    const float3 sun=normalize(sunDirection);
    const float3 view=dot(cameraRow3.xyz,cameraRow3.xyz)<1.e-10f?
        -normalize(cameraRow2.xyz):normalize(cameraEyeRelative-input.cameraRelativePosition);
    const bool ground=is_parcel_ground_surface(input.traffic,input.roadProfile,input.assetMaterial);
    const bool authored=input.roadProfile==0U&&(input.traffic==254U||input.traffic==29U)&&
        ((input.roadFlags&0x80000000U)!=0U||ground);
    float3 normal=!authored&&(input.assetMaterial&0x08000000U)!=0U?
        normalize(input.foliageNormal):surfaceNormal(input);
    const uint explicitId=input.authoredTextureId & 0x000fffffU;
    const bool surfaceTexture=is_building_surface_texture(explicitId);
    const bool explicitTexture=authored&&explicitId!=0U&&!surfaceTexture;
    const uint textureId=authored?decode_authored_texture_id(input.roadFlags,
        input.assetMaterial,surfaceTexture?0U:explicitId):0U;
    const bool hedgeFoliage=explicitTexture && !ground &&
        (textureId==1334U || textureId==1335U || textureId==1336U);
    if(hedgeFoliage) normal=normalize(float3(0.0f,.7f,0.0f)+normal*.3f);
    const bool window=!explicitTexture&&textureId>=15U&&textureId<=22U;
    const float roughness=float((input.roadFlags>>8U)&255U)/255.0f;
    const float reflectivity=float(input.roadFlags&255U)/255.0f;
    float emission=authored?float((input.roadFlags>>16U)&255U)/255.0f:0.0f;
    const uint facadeClass=(input.authoredTextureId>>22U)&15U;
    const bool roof=authored&&!ground&&(facadeClass==9U||facadeClass==11U);
    const bool roomAtlas=explicitTexture&&textureId==1451U&&facadeClass==7U;
    const bool analyticPane=authored&&!ground&&(textureId==0U||roomAtlas)&&
        ((buildingGlassEnabled() && (facadeClass==7U||facadeClass==8U))||
            (roughness<.34f&&reflectivity>=.23f&&emission>.05f));
    float3 albedo=input.color.rgb;
    float3 emissionColor=albedo;
    float windowOpening=1.0f;
    if(ground) {
        const uint family=input.assetMaterial&127U;
        const uint slice=family==41U?53U:(family>0U?family-1U:0U);
        const float3 base=family==1U?float3(.22f,.23f,.22f):
            family==3U?float3(.32f,.33f,.31f):family==40U?float3(.43f,.35f,.24f):
            family==41U?float3(.24f,.285f,.15f):family==42U?float3(.43f,.42f,.37f):
            family==43U?float3(.39f,.40f,.37f):albedo;
        albedo=base;
        if(family>=60U && family<=65U && explicitTexture) {
            albedo=sampleAuthoredTextureBindingBias(input.authoredTextureBinding,
                input.worldPosition.xz/3.8f,.72f).rgb;
        } else if(family!=0U&&slice<roadTextureSliceCount) {
            const float scale=family==41U?3.0f:family==1U?4.2f:family==3U?3.4f:2.7f;
            const float3 tex=sampleMaterialTextureBias(
                float3(input.worldPosition.xz/scale,float(slice)),.72f).rgb;
            albedo=base*lerp(1.0f.xxx,.52f+tex*1.18f,family==41U?.84f:.58f);
        }
        const float broad=water_hash01(input.worldPosition.xz,seedLo^seedHi^family,19.0f);
        albedo*=.94f+broad*.12f;
    } else if(!roomAtlas&&textureId>0U&&(explicitTexture||textureId<=roadTextureSliceCount)) {
        const uint dark=window?textureId-((textureId&1U)==0U?1U:0U):textureId;
        float4 tex;
        if(explicitTexture) tex=sampleAuthoredTextureBindingBias(input.authoredTextureBinding,
            input.roadCoordinates,(input.assetMaterial&1U)!=0U?.90f:1.5f);
        else tex=textureId==121U?propImpostorAtlas.Sample(roadTextureSampler,
            float3(input.roadCoordinates,0.0f)):sampleMaterialTextureBias(
            float3(input.roadCoordinates,float(dark-1U)),window?3.0f:1.5f);
        if((input.assetMaterial&1U)!=0U)
            clip(tex.a-float((input.assetMaterial>>8U)&255U)/255.0f);
        albedo*=tex.rgb;
        if(window) {
            const float pane=1-smoothstep(.003f,.022f,dot(tex.rgb,float3(.2126f,.7152f,.0722f)));
            albedo=lerp(albedo,float3(.045f,.054f,.062f),pane*.90f);
            if(nightFactor>.001f)
                windowOpening=lerp(.70f,pane,nightRoomDetail(input.roadCoordinates,input.worldPosition));
        }
    }
    if(authored && !ground && !clearPane && !analyticPane && textureId==0U &&
        emission<.001f && input.color.a>=.999f &&
        ((facadeClass>=1U && facadeClass<=5U) || facadeClass==9U || facadeClass==11U)) {
        if(facadeClass==9U || facadeClass==11U)
            albedo=lerp(float3(.17f,.18f,.19f),albedo,.46f);
        albedo*=buildingPaintMultiplier(facadeClass,input.authoredTextureId>>26U);
    }
    if(authored && !ground && !clearPane && !analyticPane && !window && textureId!=0U &&
        emission<.001f && input.color.a>=.999f &&
        (facadeClass==9U || facadeClass==11U)) {
        const float roofLuma=dot(albedo,float3(.2126f,.7152f,.0722f));
        const float targetLuma=max(roofLuma,.16f);
        albedo*=targetLuma/max(roofLuma,.005f);
        albedo=lerp(float3(.18f,.19f,.20f),albedo,.55f);
        albedo*=buildingPaintMultiplier(facadeClass,input.authoredTextureId>>26U);
    }
    if(analyticPane) albedo=lerp(float3(.042f,.052f,.061f),albedo*.38f,.55f);
    const float3 farWindowLight=!clearPane&&authored&&!ground&&!window&&!analyticPane&&
        hasFarFacadeWindows(input,normal) ? farFacadeWindows(input,normal,albedo) : 0.0f.xxx;
    // Roof normal is the snow-retention mask. Keep regional accumulation
    // and aspect, with one broad breakup field and no relief evaluation.
    if(roof&&!clearPane&&normal.y>.25f) {
        const uint conditionBand=(input.authoredTextureId>>20U)&3U;
        const uint weatherSeed=(input.authoredTextureId>>26U)&63U;
        albedo=buildingRoofWeather(albedo,input.worldPosition.xz,normal,facadeClass,
            buildingWeatherExposure(conditionBand,weatherSeed));
    }
    if(authored&&!clearPane&&!window&&!analyticPane&&normal.y>.44f) {
        const float cover=snowOnSurface(input.worldPosition,normal);
        if(cover>.001f) {
            const float mottling=cinemaNoise(input.worldPosition.xz*.53f+113.0f);
            const float snow=smoothstep(.10f,.73f,cover+(mottling-.5f)*.15f);
            albedo=snowAlbedo(albedo,snow);
        }
    }
    const float facingSun=dot(normal,sun);
    const bool receivesSun=!clearPane && daylight>.001f &&
        (facingSun>0.0f || (normal.y>0.0f && eveningLightWeight()>.001f));
    float sunVisibility=0.0f;
    if(receivesSun) {
        const float rawShadow=directionalShadowFactor(input.worldPosition,normal);
        const float shadow=hedgeFoliage?max(rawShadow,.65f):rawShadow;
        sunVisibility=shadow*cinemaCloudShadow(input.worldPosition,sun,
            waterTuning.w,vegetationTuning.w,weatherWetness());
    }
    if(authored&&!ground&&!clearPane&&!window&&!analyticPane &&
        (roof || (facadeClass>=1U&&facadeClass<=6U))) {
        const float albedoLuma=dot(albedo,float3(.2126f,.7152f,.0722f));
        albedo=saturate(lerp(albedoLuma.xxx,albedo,1.10f));
    }
    // The darkening near the ground belongs to walls. Flat upward faces that are
    // not roofs (paddies, lot slabs at ground level) have no such occlusion in
    // the full shader, and taking .78 there made them drop ~16% in brightness
    // the instant the aerial materials engaged (Max, ~280 m).
    const float wallAo=1.0f-smoothstep(.45f,.80f,normal.y);
    const float heightAo=(authored&&!ground&&!roof&&!clearPane)?
        lerp(1.0f,lerp(.78f,1.04f,saturate(input.worldPosition.y*.045f)),wallAo):1.0f;
    float3 lit=0.0f.xxx;
    if(!clearPane) {
        const float hemi=saturate(normal.y*.5f+.5f);
        const float3 moon=normalize(float3(-sun.x,max(.32f,sun.y),-sun.z));
        const float3 lighting=sceneAmbientColor()*lerp(1.0f,.58f,daylight)*(.65f+hemi*.50f)+
            sceneMoonIrradiance()*saturate(dot(normal,moon))*.36f+
            sunColor*(saturate(facingSun)*1.10f+.30f*saturate(normal.y)*eveningLightWeight())*
                daylight*sunVisibility;
        lit=saturate(albedo*lighting*heightAo);
        // Cinematic presets light the full shader with a different model:
        // HDR ambient plus a Lambert/GGX direct term that is not clamped.
        // The aerial pass kept the display-range model above, so every
        // surface changed brightness when it engaged (~280 m at Max). Use the
        // same diffuse model here; the rest of the aerial work is unchanged.
        [branch] if(cinemaEnabled()) {
            const float wet=weatherWetness();
            const float3 sunDirection3=normalize(sunDirection);
            const float surfaceRoughness=clamp(roughness,.16f,.94f);
            lit=albedo*cinemaAmbient(normal,daylight,nightFactor*nightAmbientScale(),wet)*
                    sceneIndirectScale()*heightAo+
                cinemaDirect(albedo,normal,view,sunDirection3,surfaceRoughness,
                    lerp(.035f,.07f,reflectivity))*sunColor*lerp(4.05f,3.5f,wet)*
                    (1-wet*.68f)*daylight*sunVisibility+
                albedo*sceneMoonIrradiance()*saturate(dot(normal,moon))*.20f+
                albedo*sunColor*(.30f*saturate(normal.y)*eveningLightWeight()*daylight*sunVisibility);
        }
    }
    const float cosine=saturate(abs(dot(normal,view)));
    const float fresnel=.04f+.96f*pow(1-cosine,5);
    const float3 reflected=reflect(-view,normal);
    // The aerial pane uses the integrated sky/horizon colours, without the
    // close-camera cloud, street, room and coating noise evaluations.
    const float sky=smoothstep(-.10f,.45f,reflected.y);
    const float3 environment=lerp(float3(.12f,.13f,.135f),float3(.28f,.39f,.53f),sky)*
        daylight+float3(.008f,.012f,.025f)*nightFactor;
    const float3 glassEnvironment=buildingGlassEnabled() && clearPane ?
        buildingGlassEnvironment(reflected,input.worldPosition,false) : environment;
    const bool legacyFacade=facadeClass==0U && (input.authoredTextureId&0xfff00000U)!=0U &&
        ((textureId>=31U&&textureId<=39U)||textureId==44U||textureId==45U||
            textureId==2U||textureId==3U||textureId==6U||textureId==12U||textureId==13U);
    if(authored&&!ground&&!clearPane&&!window&&!analyticPane &&
        (input.assetMaterial&(1U<<22U))!=0U && !hedgeFoliage &&
        ((facadeClass>=1U&&facadeClass<=6U)||facadeClass==10U||facadeClass==15U||legacyFacade))
        lit+=buildingFacadeBounce(albedo,normal);
    if(clearPane) lit=glassEnvironment;
    else if(window||analyticPane) {
        const float glazingScale=analyticPane ?
            buildingGlassMaterialScale(input.color.rgb,roughness,reflectivity) : 1.0f;
        const float coverage=facadeClass==8U ? .45f : 1.0f;
        float3 reflection=buildingGlassEnabled() ?
            buildingGlassRadiance(reflected,input.worldPosition,cosine,false)*glazingScale*coverage :
            environment*(.30f+.40f*fresnel);
        if (roomAtlas && buildingGlassEnabled())
            reflection=coatedTowerGlass(reflection,reflected,cosine,input.color.rgb,reflectivity,false);
        lit+=reflection;
    }
    else lit+=sunColor*pow(saturate(dot(reflect(-sun,normal),view)),16.0f)*
        reflectivity*.12f*daylight*sunVisibility;
    lit+=farWindowLight;
    [branch] if(!ground&&!clearPane&&nightFactor>.001f) {
        const uint room=windowRoomHash(input,normal);
        const uint use=(input.assetMaterial>>16U)&3U;
        const float density=(input.assetMaterial&(1U<<22U))!=0U?nightNearDensity(use):nightDensity1.y;
        const float occupied=float(room&65535U)/65535.0f;
        if(nightWindowMode()!=0U && (analyticPane || window) && abs(normal.y)<.45f) {
            float selected; float3 tint;
            detailedNightWindow(input,normal,use,selected,tint);
            // Cinematic presets: 2.0 left the aerial windows ~40% brighter than
            // the full shader's across the switch (night luma ratio 1.40); .6
            // brings it to ~1.06. Other presets keep the original gain.
            lit+=tint*selected*windowOpening*(cinemaEnabled()?.6f:2.0f)*nightFactor*disasterTuning.w*nightWindowEmissionScale();
            // The shared averaged palette/occupancy replaces legacy monochrome
            // pane emission, including when the close shader hands off here.
            emission=0.0f;
        }
        const bool aviationLamp=facadeClass==12U && emission>.7f && input.color.r>.55f && input.color.g<.04f && input.color.b<.04f;
        const float phase=dot(floor(input.worldPosition.xz/30.0f),float2(1.71f,2.31f));
        if(aviationLamp) {
            lit+=float3(5.0f,.04f,.01f)*nightFactor*disasterTuning.w*
                (aviationLightsEnabled()?(nightWindowMode()==2U ?
                    1.0f-step(.4f,frac(waterAnimationTime/1.4f)*1.4f) :
                    step(.1f,sin(waterAnimationTime*4.4f+phase))):0.0f);
        }
        const bool steadySignLight=facadeClass==12U && textureId==0U &&
            is_authored_sign_light(input.assetMaterial);
        lit+=emissionColor*emission*nightFactor*disasterTuning.w*(aviationLamp?0.0f:1.0f)*
            (steadySignLight?4.2f:(occupied<saturate(density)?1.0f:0.0f));
        // FarBase retains broad facades instead of individual window quads.
        // Carry their integrated occupied-room light just as the full shader
        // does, so lowering geometric detail does not extinguish a district.
        const bool carrier=!explicitTexture&&(window||textureId==3U||textureId==6U||
            (textureId>=23U&&textureId<=28U)||(textureId>=31U&&textureId<=45U));
        if(authored&&carrier) {
            const float farFacade=1-smoothstep(.48f,.84f,abs(normal.y));
            const float farDensity=(input.assetMaterial&(1U<<22U))!=0U?
                nightFarDensity(use):nightDensity1.z;
            const float farOccupied=water_hash01(floor(input.worldPosition.xz/14.0f)*14.0f+
                floor(input.worldPosition.y/6.0f)*float2(3.1f,-2.7f),seedLo^seedHi^0x6d2b79f5U,14.0f);
            const float shift=(1-farDensity)*.24f;
            const float rooms=smoothstep(.55f+shift,.79f+shift,farOccupied);
            lit+=nightRoomMeanTint(use)*(.024f+rooms*.21f)*farFacade*
                smoothstep(420.0f,1100.0f,cameraWorldHeight)*nightFactor*disasterTuning.w*saturate(farDensity);
        }
    }
    if (buildingFacadeContrastEnabled() && authored && !ground && !clearPane &&
        (input.assetMaterial&(1U<<22U))!=0U &&
        ((facadeClass>=1U&&facadeClass<=8U)||facadeClass==10U||facadeClass==15U))
        lit*=buildingFacadeContrast(albedo,normal)*buildingFacadeAO(facadeClass,normal,input.roadCoordinates);
    const uint fire=(input.assetMaterial>>27U)&7U;
    if(authored&&!ground&&(fire==2U||fire==4U||fire==6U||fire==7U)) {
        const float damage=fire==7U?1.0f:float(fire>>1U)/3.0f;
        lit*=1-damage*.84f;
        if(fire!=7U&&(window||analyticPane))
            lit+=float3(3.0f,.65f,.035f)*damage*(.80f+.20f*sin(waterTuning.w*9.0f+input.worldPosition.y));
    }
#if !METROPLEX_AUTHORED_LIGHT
    const float surfaceTexDist = length(input.cameraRelativePosition - cameraEyeRelative);
    const float surfaceTexFade = (1.0f - smoothstep(140.0f, 380.0f, cameraWorldHeight)) *
        (1.0f - smoothstep(180.0f, 520.0f, surfaceTexDist));
    [branch] if (surfaceTexture && surfaceTexFade > 0.001f)
        lit *= lerp(1.0f, buildingSurfaceTextureMultiplier(input, explicitId), surfaceTexFade);
#endif
    const bool dataOverlay=(input.assetMaterial&0x10000000U)!=0U;
    const float informationStrength=informationViewStrengthValue();
    if(!dataOverlay&&informationStrength>.001f) {
        const float luminance=dot(lit,float3(.299f,.587f,.114f));
        const float3 backdrop=informationStrength>.85f?float3(.20f,.21f,.22f)+luminance*.56f:
            luminance*float3(.52f,.60f,.64f);
        lit=lerp(lit,backdrop,informationBackdropAmount(informationStrength));
    }
    if(informationRegionsEnabled!=0U&&informationDrawMode==1U)
        lit=applyInformationColor(lit,input.worldPosition,normal,sunDirection,ground,false);
    float alpha=1.0f;
    if(clearPane) {
        const float coverage=clamp((.18f+fresnel*.72f)*clamp(lightingResponse.z,.5f,1.5f),.02f,.92f);
        alpha=clamp(1-(1-coverage)*clamp(lightingResponse.w,.5f,1.25f),.02f,.95f);
    } else if(window||analyticPane) alpha=1.0f+.40f;
    return float4(lit,alpha);
}

// Share the aerial path's own coverage contract; it intentionally differs from
// the full material path. An unused return strips colour work in the prepass.
float4 evaluateAerialAuthoredOpaqueCoverage(PixelInput input) {
    prepareBakedLod(input,true);
    clipRetailOperation(input);
    clipSmallOptionalProp(input,cameraOriginXZ);
    clip(is_authored_clear_glazing(input.traffic,input.roadProfile,input.assetMaterial)?-1.0f:1.0f);
    clip(is_vehicle_clear_glazing(input.traffic,input.roadFlags)?-1.0f:1.0f);
    return shadeAerialAuthored(input,false);
}
float4 aerialBuildingDetailPS(PixelInput input) : SV_TARGET {
    clip(trueOverlayTransparency(input)?-1.0f:1.0f);
    return evaluateAerialAuthoredOpaqueCoverage(input);
}
float4 aerialAuthoredOpaquePS(PixelInput input) : SV_TARGET {
    return evaluateAerialAuthoredOpaqueCoverage(input);
}
float4 aerialAuthoredOpaqueLightPS(PixelInput input) : SV_TARGET {
    return evaluateAerialAuthoredOpaqueCoverage(input);
}
float4 aerialAuthoredGlazingPS(PixelInput input) : SV_TARGET {
    clip(is_authored_clear_glazing(input.traffic,input.roadProfile,input.assetMaterial)||
        is_vehicle_clear_glazing(input.traffic,input.roadFlags)?1.0f:-1.0f);
    return shadeAerialAuthored(input,true);
}

// A distant car is only a few pixels wide. Preserve its pigment, glass,
// silhouette, sun shadow and lamps without integrating five clouded sky lobes
// per paint fragment. Near/Photo actors keep the full material shader.
float4 shadeAerialActor(PixelInput input) {
    if(authoredPedestrian(input)) clipAuthoredPedestrianFade(input);
    const float3 normal=surfaceNormal(input);
    const float3 sun=normalize(sunDirection);
    const float3 view=normalize(cameraEyeRelative-input.cameraRelativePosition);
    const float ndotl=saturate(dot(normal,sun));
    const float shadow=(ndotl*daylight>.001f)?directionalShadowFactorFast(input.worldPosition,normal):0.0f;
    const uint material=vehicle_material_from(input.roadFlags);
    const bool vehicle=input.traffic==50U&&(input.roadFlags&(1U<<8U))!=0U;
    const bool glass=vehicle&&material==vehicle_material_glass;
    const bool metal=vehicle&&material==vehicle_material_metal;
    const float hemi=saturate(normal.y*.5f+.5f);
    float3 lit=input.color.rgb*(sceneAmbientColor()*(.65f+hemi*.50f)+
        sunColor*saturate(dot(normal,sun))*daylight*shadow);
    if(vehicle) {
        const float3 reflected=reflect(-view,normal);
        const float sky=smoothstep(-.10f,.45f,reflected.y);
        const float3 environment=lerp(float3(.08f,.085f,.08f),float3(.28f,.39f,.53f),sky)*
            daylight+float3(.008f,.012f,.025f)*nightFactor;
        if(glass) lit=environment*.65f+input.color.rgb*nightFactor*.08f;
        else if(metal) lit=environment*input.color.rgb*1.4f;
        else if(material==vehicle_material_paint)
            lit+=environment*(.04f+.16f*pow(1-saturate(abs(dot(normal,view))),5));
    }
    if(input.traffic==51U||input.traffic==52U)
        lit+=input.color.rgb*lerp(.45f,1.55f,nightFactor);
    const float strength=informationViewStrengthValue();
    if(strength>.001f) {
        const float luma=dot(lit,float3(.299f,.587f,.114f));
        lit=lerp(lit,strength>.85f?float3(.20f,.21f,.22f)+luma*.56f:
            luma*float3(.52f,.60f,.64f),informationBackdropAmount(strength));
    }
    return float4(lit,input.color.a);
}
float4 aerialActorOpaquePS(PixelInput input) : SV_TARGET {
    clip(trueOverlayTransparency(input)?-1.0f:1.0f);
    float4 result=shadeAerialActor(input);
    result.a=1.0f;
    return result;
}
float4 aerialVehicleCoveragePS(PixelInput input) : SV_TARGET {
    const float coverage = saturate(input.color.a);
    if (coverage < .999f) {
        const float threshold = frac(52.9829189f *
            frac(dot(floor(input.position.xy), float2(.06711056f, .00583715f))));
        clip(coverage - threshold - .00001f);
    }
    return float4(shadeAerialActor(input).rgb, 1.0f);
}
float4 aerialActorTransparentPS(PixelInput input) : SV_TARGET {
    clip(trueOverlayTransparency(input)?1.0f:-1.0f);
    if(is_vehicle_clear_glazing(input.traffic,input.roadFlags)) {
        float4 pane=shadeAerialAuthored(input,true);
        pane.a*=saturate(input.color.a);
        return pane;
    }
    return shadeAerialActor(input);
}
