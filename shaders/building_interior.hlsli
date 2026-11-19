#ifndef METROPLEX_BUILDING_INTERIOR_HLSLI
#define METROPLEX_BUILDING_INTERIOR_HLSLI

// Trace a box behind one 0..1 plane. UV derivatives recover a metric facade
// basis, so pitched camera and both orientations use the same room geometry.
float3 buildingInterior(float2 uv, float3 position, float3 eye, float3 normal,
    uint use, uint room, uint band, float daylightAmount, float nightAmount,
    float schedule, float3 lampTint, uint2 roomBinding, bool atlas, out float coverage) {
    float2 ux=ddx(uv), uy=ddy(uv);
    float3 px=ddx(position), py=ddy(position);
    float determinant=ux.x*uy.y-ux.y*uy.x;
    coverage=0.0f;
    if (abs(determinant)<1.e-9f) return 0.0f.xxx;
    float3 du=(px*uy.y-py*ux.y)/determinant;
    float3 dv=(-px*uy.x+py*ux.x)/determinant;
    float width=max(length(du),.01f);
    float aspect=clamp(length(dv)/width,.35f,2.5f);
    float3 right=normalize(du), up=-normalize(dv);
    float3 ray=-normalize(eye);
    float3 direction=float3(dot(ray,right),dot(ray,up),abs(dot(ray,normal)));
    direction.z=max(direction.z,.025f);
    float depth=lerp(atlas ? .32f : .6f,atlas ? .51f : 1.0f,float((room>>8U)&255U)/255.0f);
    float3 start=float3(saturate(uv.x),saturate(1-uv.y)*aspect,0);
    float tx=direction.x>0 ? (1-start.x)/max(direction.x,1.e-5f) : -start.x/min(direction.x,-1.e-5f);
    float ty=direction.y>0 ? (aspect-start.y)/max(direction.y,1.e-5f) : -start.y/min(direction.y,-1.e-5f);
    float tz=depth/direction.z;
    float t=min(tz,min(tx,ty));
    float3 hit=start+direction*t;
    bool rear=tz<=tx && tz<=ty;
    bool horizontal=ty<tx && ty<tz;
    bool floorHit=horizontal && direction.y<0;
    float variation=float((room>>16U)&255U)/255.0f;
    float3 warmWall=lerp(float3(.48f,.43f,.34f),float3(.64f,.58f,.48f),variation);
    float3 coolWall=lerp(float3(.40f,.44f,.45f),float3(.56f,.61f,.62f),variation);
    float3 wall=use==0U ? warmWall : lerp(coolWall,warmWall,.35f);
    float3 interior=rear ? wall : floorHit ? wall*.46f : horizontal ? wall*.94f : wall*.68f;
    if (rear || (!horizontal && !rear)) {
        float skirting=1-smoothstep(.035f,.065f,hit.y);
        interior=lerp(interior,wall*.54f,skirting);
    }
    if (band<2U) {
        [branch] if (rear && atlas) {
            // 1451 has ten populated cells in a 4x4 sheet. Keep the mip
            // footprint within its cell and let the glazing supply reflections.
            const uint cell=(room>>4U)%10U;
            const float2 roomUV=float2(hit.x,1-saturate(hit.y/aspect));
            const float2 sheet=(float2(cell&3U,cell>>2U)+lerp(.045f,.955f,saturate(roomUV)))*.25f;
            const float3 photograph=sampleAuthoredTextureBindingLevel(roomBinding,sheet,3.0f).rgb;
            interior=lerp(wall*.47f,photograph*1.45f,.78f);
        } else if (rear && hit.y<aspect*.52f) {
            float shelves=step(.60f,frac(hit.x*(use==1U?5.0f:3.0f)+variation));
            float form=use==1U ? shelves*(.55f+.45f*step(.48f,frac(hit.y*6.0f))) :
                step(.16f,hit.x)*step(hit.x,.83f)*step(.10f,hit.y);
            interior*=1-.50f*form;
        }
        if (floorHit) {
            // Floor silhouettes distinguish desks, store displays, and factory
            // equipment without additional texture reads.
            float2 cell=frac(hit.xz*float2(use==3U?3.0f:2.0f,use==2U?2.0f:3.0f));
            float furniture=step(.13f,cell.x)*step(cell.x,use==2U?.82f:.68f)*
                step(.18f,cell.y)*step(cell.y,use==1U?.72f:.58f);
            interior*=1.0f-furniture*(use==2U?.55f:use==3U?.40f:.25f);
        }
        if (horizontal && !floorHit) {
            float lightStrip=(1-smoothstep(.015f,.05f,abs(frac(hit.x*(use==3U?3.0f:1.0f))-.5f)))*
                (1-smoothstep(.18f,.25f,abs(hit.z-depth*.5f)));
            interior+=lightStrip*lampTint*schedule*nightAmount*.38f;
        }
    } else interior*=.28f;
    // Curtains, blinds and shoji occupy the front plane, independent of ray hit.
    float style=float(room&3U);
    float curtainEdge=band>=2U ? .19f+.09f*variation : .12f+.10f*variation;
    float curtain=1-smoothstep(curtainEdge,curtainEdge+.035f,min(uv.x,1-uv.x));
    if (style==1.0f) curtain=max(curtain,(1-smoothstep(.015f,.04f,abs(frac(uv.y*13.0f)-.5f)))*.32f);
    if (style==2.0f && use==0U) {
        float grid=min(abs(frac(uv.x*3.0f)-.5f),abs(frac(uv.y*4.0f)-.5f));
        interior=lerp(interior,float3(.67f,.64f,.54f),.48f);
        curtain=max(curtain,(1-smoothstep(.02f,.06f,grid))*.60f);
    }
    interior=lerp(interior,float3(.39f,.38f,.34f),curtain*.72f);
    if (band==3U) {
        // Missing panes remain an opening; surviving panes carry cracks.
        float2 q=uv-float2(.48f,.57f);
        float radial=min(abs(q.y-q.x*.68f),min(abs(q.y+q.x*.92f),abs(q.x+.08f*q.y)));
        float broken=(1-smoothstep(.004f,.015f,radial))*smoothstep(.08f,.22f,length(q));
        interior=lerp(interior,float3(.42f,.46f,.44f),broken*.55f);
    }
    float roomLight=daylightAmount*.45f+nightAmount*(band<2U ? schedule*.90f : .015f);
    interior*=.14f+roomLight;
    interior+=lampTint*nightAmount*(band<2U ? schedule : 0.0f)*.11f;
    float fresnel=.04f+.96f*pow(1-saturate(abs(dot(normal,normalize(eye)))),5.0f);
    float3 sky=lerp(float3(.10f,.12f,.14f),float3(.30f,.40f,.52f),
        saturate(reflect(-normalize(eye),normal).y*.5f+.5f))*daylightAmount;
    interior=lerp(interior,sky,.08f+.45f*fresnel);
    coverage=1.0f;
    return interior;
}
#endif
