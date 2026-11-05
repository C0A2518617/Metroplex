// Low material quality, aerial city cameras only. Keep geometry and
// mipmapped albedo; avoid room parallax, procedural relief and multi-lobe sky
// integration once their features occupy less than a pixel.
float4 shadeAerialAuthored(PixelInput input, bool clearPane) {
    if(leafSpray(input)) clip(leafSprayMask(input));
    const float3 sun=normalize(sunDirection);
    const float3 view=dot(cameraRow3.xyz,cameraRow3.xyz)<1.e-10f?
        -normalize(cameraRow2.xyz):normalize(cameraEyeRelative-input.cameraRelativePosition);
    const bool ground=is_parcel_ground_surface(input.traffic,input.roadProfile,input.assetMaterial);
    const bool authored=input.roadProfile==0U&&(input.traffic==254U||input.traffic==29U)&&
        ((input.roadFlags&0x80000000U)!=0U||ground);
    const float3 normal=!authored&&(input.assetMaterial&0x08000000U)!=0U?
        normalize(input.foliageNormal):surfaceNormal(input);
    const bool explicitTexture=authored&&input.authoredTextureId!=0U;
    const uint textureId=authored?decode_authored_texture_id(input.roadFlags,
        input.assetMaterial,input.authoredTextureId):0U;
    const bool window=!explicitTexture&&textureId>=15U&&textureId<=22U;
    const float roughness=float((input.roadFlags>>8U)&255U)/255.0f;
    const float reflectivity=float(input.roadFlags&255U)/255.0f;
    const float emission=authored?float((input.roadFlags>>16U)&255U)/255.0f:0.0f;
    const bool analyticPane=authored&&!ground&&textureId==0U&&roughness<.34f&&reflectivity>=.23f&&emission>.05f;
    float3 albedo=input.color.rgb;
    float3 emissionColor=albedo;
    if(ground) {
        const uint family=input.assetMaterial&127U;
        const uint slice=family==41U?53U:(family>0U?family-1U:0U);
        const float3 base=family==1U?float3(.22f,.23f,.22f):
            family==3U?float3(.32f,.33f,.31f):family==40U?float3(.43f,.35f,.24f):
            family==41U?float3(.24f,.285f,.15f):family==42U?float3(.43f,.42f,.37f):
            family==43U?float3(.39f,.40f,.37f):albedo;
        albedo=base;
        if(family!=0U&&slice<roadTextureSliceCount) {
            const float scale=family==41U?3.0f:family==1U?4.2f:family==3U?3.4f:2.7f;
            const float3 tex=sampleMaterialTextureBias(
                float3(input.worldPosition.xz/scale,float(slice)),.72f).rgb;
            albedo=base*lerp(1.0f.xxx,.52f+tex*1.18f,family==41U?.84f:.58f);
        }
        const float broad=water_hash01(input.worldPosition.xz,seedLo^seedHi^family,19.0f);
        albedo*=.94f+broad*.12f;
    } else if(textureId>0U&&(explicitTexture||textureId<=roadTextureSliceCount)) {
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
        }
        // Night sources remain independent from their dark daytime atlas.
        if(window&&nightFactor>.001f&&dark<roadTextureSliceCount)
            emissionColor=sampleMaterialTextureBias(
                float3(input.roadCoordinates,float(dark)),3.0f).rgb*3.0f;
    }
    if(analyticPane) albedo=lerp(float3(.042f,.052f,.061f),albedo*.38f,.55f);
    const float shadow=directionalShadowFactor(input.worldPosition,normal);
    const float hemi=saturate(normal.y*.5f+.5f);
    const float3 moon=normalize(float3(-sun.x,max(.32f,sun.y),-sun.z));
    const float3 lighting=sceneAmbientColor()*lerp(1.0f,.58f,daylight)*(.65f+hemi*.50f)+
        float3(.15f,.20f,.34f)*nightFactor*saturate(dot(normal,moon))*.36f+
        sunColor*saturate(dot(normal,sun))*1.10f*daylight*shadow;
    float3 lit=saturate(albedo*lighting);
    const float cosine=saturate(abs(dot(normal,view)));
    const float fresnel=.04f+.96f*pow(1-cosine,5);
    const float3 reflected=reflect(-view,normal);
    // The aerial pane uses the integrated sky/horizon colours, without the
    // close-camera cloud, street, room and coating noise evaluations.
    const float sky=smoothstep(-.10f,.45f,reflected.y);
    const float3 environment=lerp(float3(.12f,.13f,.135f),float3(.28f,.39f,.53f),sky)*
        daylight+float3(.008f,.012f,.025f)*nightFactor;
    if(clearPane) lit=environment;
    else if(window||analyticPane) lit+=environment*(.30f+.40f*fresnel);
    else lit+=sunColor*pow(saturate(dot(reflect(-sun,normal),view)),16.0f)*
        reflectivity*.12f*daylight*shadow;
    [branch] if(!ground&&!clearPane&&nightFactor>.001f) {
        const uint room=windowRoomHash(input,normal);
        const uint use=(input.assetMaterial>>16U)&3U;
        const float density=(input.assetMaterial&(1U<<22U))!=0U?nightNearDensity(use):nightDensity1.y;
        const float occupied=float(room&65535U)/65535.0f;
        lit+=emissionColor*emission*nightFactor*disasterTuning.w*
            (occupied<saturate(density)?1.0f:0.0f);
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
            lit+=float3(1.0f,.73f,.45f)*(.024f+rooms*.21f)*farFacade*
                smoothstep(420.0f,1100.0f,cameraWorldHeight)*nightFactor*disasterTuning.w*saturate(farDensity);
        }
    }
    const uint fire=(input.assetMaterial>>27U)&7U;
    if(authored&&!ground&&(fire==2U||fire==4U||fire==6U||fire==7U)) {
        const float damage=fire==7U?1.0f:float(fire>>1U)/3.0f;
        lit*=1-damage*.84f;
        if(fire!=7U&&(window||analyticPane))
            lit+=float3(3.0f,.65f,.035f)*damage*(.80f+.20f*sin(waterTuning.w*9.0f+input.worldPosition.y));
    }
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
    clip(is_authored_clear_glazing(input.traffic,input.roadProfile,input.assetMaterial)?-1.0f:1.0f);
    clip(is_vehicle_clear_glazing(input.traffic,input.roadFlags)?-1.0f:1.0f);
    return shadeAerialAuthored(input,false);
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
    const float shadow=directionalShadowFactor(input.worldPosition,normal);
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
float4 aerialActorTransparentPS(PixelInput input) : SV_TARGET {
    clip(trueOverlayTransparency(input)?1.0f:-1.0f);
    if(is_vehicle_clear_glazing(input.traffic,input.roadFlags)) {
        float4 pane=shadeAerialAuthored(input,true);
        pane.a*=saturate(input.color.a);
        return pane;
    }
    return shadeAerialActor(input);
}
