// The road pages mix pavement, structures, markings and roadside furniture.
// At overview scale their close photographic wear is smaller than a pixel, so
// keep their averaged colours and the visible, road-aligned features instead.
float3 overviewRoadTraffic(float3 color, uint traffic) {
    if (traffic == 255U) return lerp(color,float3(.15f,.85f,1.0f),.78f);
    if (traffic == 1U) return lerp(color,float3(.10f,.78f,.42f),.78f);
    if (traffic == 2U) return lerp(color,float3(.65f,.82f,.18f),.80f);
    if (traffic == 3U) return lerp(color,float3(.98f,.68f,.10f),.84f);
    if (traffic == 4U) return lerp(color,float3(.96f,.28f,.10f),.88f);
    if (traffic == 5U) return lerp(color,float3(.72f,.04f,.12f),.92f);
    return color;
}

float3 overviewRoadMaterial(PixelInput input) {
    if (junctionSignalLamp(input)) {
        if (!junctionSignalActive(input)) return float3(.018f,.025f,.025f);
        const uint kind=input.assetMaterial & 255U;
        return kind==2U || kind==4U ? float3(.025f,.86f,.28f) :
            kind==1U ? float3(.98f,.49f,.03f) : float3(.94f,.055f,.025f);
    }
    const uint flags=input.roadFlags;
    const uint appearance=roadAppearance(flags);
    const float3 asphalt=roadAsphaltColor(appearance,input.roadProfile);
    const uint element=(flags>>8U)&255U;
    const uint surface=(flags>>16U)&31U;
    if ((flags&2U)==0U) {
        // Older unbanded road meshes draw paint analytically rather than as
        // bands. Preserve its original distance and footprint fade.
        const float footprint=max(length(ddx(input.worldPosition.xz)),length(ddy(input.worldPosition.xz)));
        const float distance=length(input.worldPosition.xz-cameraOriginXZ);
        const float detail=materialTuning.w<=1.0f ?
            (1.0f-smoothstep(.18f,1.4f,footprint/decalTuning.x))*decalTuning.y*
            (1.0f-smoothstep(90.0f*decalTuning.x,280.0f*decalTuning.x,distance)) : 0.0f;
        const float lateral=input.roadCoordinates.x;
        const float along=input.roadCoordinates.y;
        const bool junction=(flags&1U)!=0U;
        const float edge=junction ? 0.0f : antialiasedBand(abs(lateral),.94f,input.roadProfile==1U ? .07f : .045f);
        float3 color=lerp(asphalt,input.roadProfile==1U ? float3(.40f,.41f,.40f) :
            float3(.72f,.72f,.68f),edge*detail);
        if (!junction && detail>0.0f) {
            float yellow=0.0f,white=0.0f;
            if (input.roadProfile==2U)
                yellow=antialiasedBand(lateral,0.0f,.025f)*dashMask(along,2.2f,2.0f);
            else if (input.roadProfile==3U) {
                yellow=max(antialiasedBand(lateral,-.065f,.018f),antialiasedBand(lateral,.065f,.018f));
                white=max(antialiasedBand(lateral,-.52f,.018f),antialiasedBand(lateral,.52f,.018f))*
                    dashMask(along,2.8f,2.2f);
            } else if (input.roadProfile==4U) {
                color=lerp(color,float3(.055f,.06f,.07f),antialiasedBand(lateral,0.0f,.10f)*detail);
                white=max(antialiasedBand(lateral,-.43f,.016f),antialiasedBand(lateral,.43f,.016f))*
                    dashMask(along,3.5f,2.2f);
                white=max(white,max(antialiasedBand(lateral,-.82f,.014f),antialiasedBand(lateral,.82f,.014f)));
            }
            color=lerp(color,float3(.92f,.76f,.18f),saturate(yellow*detail));
            color=lerp(color,float3(.88f,.89f,.86f),saturate(white*detail));
        }
        return overviewRoadTraffic(color,input.traffic);
    }
    float3 color=surface==1U ? roadConcreteColor(appearance) :
        surface==2U ? float3(.43f,.44f,.42f) :
        surface==3U ? float3(.30f,.27f,.24f) : asphalt;
    const bool concreteShoulder=(element==4U || element==22U) && surface==1U;
    const bool pavedShoulder=(element==4U || element==22U) && surface==2U;
    if (element==1U || concreteShoulder || pavedShoulder)
        color=concreteShoulder ? float3(.414f,.424f,.399f) :
            roadWalkBaseColor(roadWalkFinish(surface,appearance),appearance);
    else if (element==2U) color=float3(.30f,.305f,.295f);
    else if (element==3U) color=float3(.16f,.17f,.17f);
    else if (element==4U && surface==0U) color=asphalt*.76f;
    else if (element==5U) color=float3(.15f,.16f,.17f);
    else if (element==6U) color=float3(.24f,.31f,.20f);
    else if (element==7U) color=float3(.142f,.286f,.383f);
    else if (element==8U || element==9U) color=float3(.20f,.19f,.19f);
    else if (element==10U) color=float3(.325f,.335f,.32f);
    else if (element==11U) color=float3(.39f,.40f,.38f);
    else if (element==12U) color=float3(.31f,.235f,.15f);
    else if (element==13U) color=lerp(float3(.205f,.215f,.205f),float3(.12f,.135f,.13f),.45f);
    else if (element==15U) color=float3(.34f,.35f,.33f);
    else if (maintenance_cover_element(element)) color=float3(.17f,.185f,.18f);
    else if (element==17U) color=float3(.145f,.16f,.17f);
    if ((flags&(1U<<24U))!=0U) color=float3(.80f,.65f,.10f);
    if ((flags&(1U<<23U))!=0U) color=float3(.29f,.305f,.285f);
    if ((flags&((1U<<26U)|(1U<<27U)))!=0U)
        color=roadBarrierColor(appearance,(flags&(1U<<26U))!=0U,surface);
    if ((flags&(1U<<28U))!=0U) color=float3(.22f,.24f,.25f);
    if ((flags&(1U<<29U))!=0U) color=float3(1.0f,.88f,.56f);
    if ((flags&(1U<<31U))!=0U)
        color=element==10U ? float3(.78f,.06f,.045f) :
            element==6U ? float3(.82f,.10f,.045f) :
            element==5U ? float3(.91f,.91f,.86f) :
            element==7U ? float3(.06f,.16f,.34f) :
            element==14U ? input.materialTint.rgb : float3(.16f,.18f,.18f);
    if ((flags&(1U<<30U))!=0U)
        color=element==7U ? float3(1.0f,.04f,.025f) :
            element==6U ? float3(1.0f,.56f,.025f) :
            element==10U ? float3(.04f,.92f,.22f) : float3(.10f,.12f,.115f);
    if ((flags&8U)!=0U) color=float3(.085f,.09f,.095f);
    if ((flags&4U)!=0U) {
        const bool dashed=(flags&16U)!=0U;
        const bool crosswalk=(flags&128U)!=0U;
        const float dashLength=input.roadProfile>=4U ? 6.0f : input.roadProfile>=3U ? 5.0f : 3.0f;
        const float gapLength=input.roadProfile>=4U ? 9.0f : input.roadProfile>=3U ? 5.0f : 3.0f;
        float mask=dashed ? dashMask(input.roadCoordinates.y,dashLength,gapLength) : 1.0f;
        if (crosswalk) {
            const float duty=saturate(input.roadCoordinates.y);
            const float distance=abs(frac(input.roadCoordinates.x)-.5f);
            const float aa=max(fwidth(input.roadCoordinates.x)*.70f,.001f);
            mask*=1.0f-smoothstep(max(0.0f,duty*.5f-aa),duty*.5f+aa,distance);
            mask*=1.0f-smoothstep(110.0f,190.0f,cameraWorldHeight);
        }
        const float3 marking=(flags&32U)!=0U ? float3(.92f,.76f,.18f) :
            crosswalk ? roadCrosswalkColor(appearance) :
            (flags&64U)!=0U ? float3(.76f,.77f,.74f) : float3(.82f,.83f,.80f);
        float visibility=1.0f-smoothstep(240.0f,700.0f,cameraWorldHeight);
        if (dashed) visibility*=1.0f-smoothstep(120.0f,210.0f,cameraWorldHeight);
        color=lerp(surface==1U ? roadConcreteColor(appearance) : asphalt,marking,mask*visibility);
    }
    if (input.traffic==255U) return overviewRoadTraffic(color,input.traffic);
    return element==0U && (flags&(4U|8U))==0U ?
        overviewRoadTraffic(color,input.traffic) : color;
}

float4 overviewRoadPS(PixelInput input) : SV_TARGET {
    if ((input.roadFlags&(1U<<31U))!=0U) clipSmallOptionalProp(input,cameraOriginXZ);
    if ((clipEnabled&1U)!=0U && input.worldPosition.x>=clipMinX && input.worldPosition.x<=clipMaxX &&
        input.worldPosition.z>=clipMinZ && input.worldPosition.z<=clipMaxZ) discard;
    const uint element=(input.roadFlags>>8U)&255U;
    // Signs and paint glyphs carry authored silhouettes; keep their exact art.
    if (input.roadProfile!=0U && roadTextureSliceCount>=19U && element==19U) {
        const float4 paint=sampleMaterialTextureBias(float3(input.roadCoordinates,17.0f),.3f);
        clip(paint.a-.18f);
        return float4(paint.rgb*lerp(.19f,.82f,daylight),1.0f);
    }
    if (japaneseRoadSign(input)) {
        const float4 art=japaneseRoadSignArt(input);
        clip(art.a-.20f);
        const float3 face=(input.assetMaterial&4U)!=0U ? float3(.38f,.40f,.39f) : art.rgb;
        return float4(face*lerp(.18f,.88f,daylight),1.0f);
    }
    if (input.roadProfile!=0U && roadTextureSliceCount>=19U &&
        (((input.roadFlags&(1U<<31U))!=0U && element==18U) ||
         ((input.roadFlags&4U)!=0U && element==20U))) {
        const uint digit=min(input.assetMaterial,9U);
        const float2 uv=float2((float(digit%5U)+input.roadCoordinates.x)/5.0f,
            (float(digit/5U)+input.roadCoordinates.y)/2.0f);
        const float4 ink=sampleMaterialTextureBias(float3(uv,18.0f),.2f);
        clip(ink.a-.18f);
        clip(1.0f-dot(ink.rgb,float3(.2126f,.7152f,.0722f))-.18f);
        return element==18U ? float4(.018f,.020f,.023f,1.0f) :
            float4(float3(.76f,.78f,.77f)*lerp(.24f,1.0f,daylight),1.0f);
    }
    float3 normal=surfaceNormal(input);
    float3 albedo=input.roadProfile!=0U ? overviewRoadMaterial(input) :
        input.traffic==40U ? float3(.25f,.27f,.29f) :
        input.traffic==41U ? float3(.16f,.17f,.18f) : input.color.rgb;
    float roadSnow=0.0f;
    float winterSlush=0.0f;
    if (input.traffic!=41U && input.traffic!=255U && !(input.traffic>=1U && input.traffic<=5U)) {
        const float cover=snowOnSurface(input.worldPosition,normal);
        [branch] if (cover>.001f) {
            const bool carriageway=input.roadProfile!=0U && element==0U;
            const bool junction=(input.roadFlags&1U)!=0U;
            const float wear=input.roadSnowWear;
            const float laneWidth=input.materialTint.g;
            const bool lane=carriageway && !junction && input.materialTint.b>=1.0f;
            const float across=abs(input.materialTint.r);
            const float aa=max(.035f,fwidth(input.materialTint.r)*.65f);
            const float tyreDistance=abs(across-min(.76f,laneWidth*.27f));
            const float rut=(1.0f-smoothstep(.07f-aa,.25f+aa,tyreDistance))*
                (1.0f-smoothstep(.21f,.9f,aa));
            const float priority=input.roadProfile>=4U ? .95f : input.roadProfile==3U ? .82f :
                input.roadProfile==2U ? .40f : 0.0f;
            const float clearing=carriageway ? max(smoothstep(.30f,.90f,wear)*lerp(.99f,.87f,snowTuning.y),
                priority*lerp(.97f,.77f,snowTuning.y)) : 0.0f;
            const float shoulders=lane ? smoothstep(.80f,1.0f,across*2.0f/max(.5f,laneWidth))*
                smoothstep(.36f,.76f,abs(input.roadCoordinates.x)) : 0.0f;
            const float cut=max(clearing*(1.0f-shoulders*.31f),saturate(wear*1.38f)*(lane ? rut : .25f));
            // One filtered breakup field replaces the close snow's three noise
            // fields and bump normal; lane direction and plough priority stay.
            const float2 uv=input.worldPosition.xz/(carriageway ? 1.75f : 1.6f);
            const float footprint=max(length(ddx(uv)),length(ddy(uv)));
            const float detail=lerp(.5f,cinemaNoise(uv+113.0f),1.0f-smoothstep(.28f,.92f,footprint));
            const float retained=cover*(carriageway ? (junction ? .79f : .95f) : 1.08f);
            const float threshold=lerp(.19f,.68f,detail);
            const float snow=smoothstep(threshold-.21f,threshold+.21f,retained)*smoothstep(0.0f,.18f,retained);
            roadSnow=snow*(1.0f-cut);
            winterSlush=carriageway ? snow*cut : 0.0f;
            const float grit=(carriageway ? .14f*wear : .035f)*(1.0f-snowTuning.y*.46f);
            albedo=lerp(albedo,lerp(float3(.79f,.84f,.89f),float3(.46f,.43f,.39f),grit),roadSnow);
        }
    }
    const float3 sun=normalize(sunDirection);
    const float3 moon=normalize(float3(-sunDirection.x,max(.32f,sunDirection.y),-sunDirection.z));
    const float3 moonColor=sceneMoonIrradiance();
    const float hemi=saturate(normal.y*.5f+.5f);
    const float shadow=directionalShadowFactor(input.worldPosition,normal);
    const float wetness=weatherWetness();
    const float cloudSun=cinemaCloudShadow(input.worldPosition,sun,
        waterTuning.w,vegetationTuning.w,wetness);
    const float3 ambient=lerp(float3(.13f,.145f,.17f)*nightAmbientScale(),sceneAmbientColor(),daylight);
    float3 lit=albedo*(ambient*(.86f+hemi*.34f)+moonColor*saturate(dot(normal,moon))*.16f+
        sunColor*(saturate(dot(normal,sun))*.58f+.30f*saturate(normal.y)*eveningLightWeight())*
            shadow*cloudSun*daylight);
    const float roadWetness=max(wetness*(1.0f-roadSnow*.92f),winterSlush*.72f);
    float roughness=element==0U ? .82f : element==1U ? .90f : element==2U ? .88f : .92f;
    roughness=lerp(roughness,.83f,roadSnow);
    roughness=clamp(lerp(roughness,max(.24f,roughness*.44f),roadWetness)*materialTuning.x,.12f,.96f);
    const float3 view=normalize(cameraEyeRelative-input.cameraRelativePosition);
    const float spec=cinemaSpecularLobe(normal,view,sun,roughness,.04f);
    const float moonSpec=cinemaSpecularLobe(normal,view,moon,roughness,.04f);
    lit=saturate(lit*(1.0f-roadWetness*(element<=2U ? .18f : .08f))+
        spec*lerp(1.0f,1.8f,roadWetness)*sunColor*shadow*cloudSun*daylight+moonSpec*.36f*moonColor);
    const bool signal=junctionSignalLamp(input) ? junctionSignalActive(input) :
        ((input.roadFlags&(1U<<30U))!=0U && (element==6U || element==7U || element==10U));
    if (signal) lit=max(lit,overviewRoadMaterial(input)*(.72f+nightFactor*.55f));
    if ((input.roadFlags&(1U<<29U))!=0U) lit+=saturate(input.materialTint.rgb)*nightFactor*2.40f;
    const uint furniture=(1U<<26U)|(1U<<27U)|(1U<<28U)|(1U<<29U)|(1U<<30U)|(1U<<31U);
    if ((input.roadFlags&furniture)==0U && (input.roadFlags&1U)==0U &&
        (element<=1U || maintenance_cover_element(element) || element==17U) &&
        (input.assetMaterial&0x80000000U)!=0U && nightFactor>.01f) {
        const float pool=streetLampPool(input,input.roadProfile);
        lit+=streetLampDiffuse(albedo,normal,pool,input.roadProfile)*1.15f;
        lit+=streetLampColour(input.roadProfile)*pool*smoothstep(360.0f,1200.0f,cameraWorldHeight)*nightFactor*.22f;
    }
    const bool dataOverlay=(input.assetMaterial&0x10000000U)!=0U;
    const bool trafficOverlay=input.roadProfile!=0U && input.traffic>=1U && input.traffic<=5U;
    if (dataOverlay) lit*=.42f+hemi*.25f+saturate(dot(normal,sun))*.40f;
    const float information=informationViewStrengthValue();
    if (!dataOverlay && !trafficOverlay && information>.001f) {
        const float luminance=dot(lit,float3(.299f,.587f,.114f));
        const float3 backdrop=information>.85f ? float3(.20f,.21f,.22f)+luminance*.56f :
            luminance*float3(.52f,.60f,.64f);
        lit=lerp(lit,backdrop,informationBackdropAmount(information));
    }
    const float flash=disasterExplosionLight(input.worldPosition.xz,input.worldPosition.y);
    lit+=float3(1.0f,.63f,.28f)*flash*2.2f;
    if (input.worldPosition.y<waterLevel+2.0f) {
        const float spray=disasterWaveCrest(input.worldPosition.xz)*
            (1.0f-smoothstep(waterLevel-.5f,waterLevel+2.0f,input.worldPosition.y));
        lit=lerp(lit,float3(.34f,.48f,.51f),saturate(spray*.42f));
    }
    return float4(lit,input.color.a);
}
