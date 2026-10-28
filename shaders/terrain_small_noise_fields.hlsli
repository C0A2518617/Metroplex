#ifndef METROPLEX_TERRAIN_NOISE_FIELDS
#define METROPLEX_TERRAIN_NOISE_FIELDS
uint prefixHashU32(uint v) {
    v^=v>>16;v*=0x7feb352dU;v^=v>>15;v*=0x846ca68bU;v^=v>>16;return v;
}
float prefixHashCorner(int x,int z,uint seed) {
    uint h=prefixHashU32(asuint(x)^seed);h=prefixHashU32(h^asuint(z)*0x9e3779b9U);
    return float(h)*(1.0f/4294967295.0f);
}
float prefixHash01(float2 world,uint seed,float scale) {
    const float2 grid=world/max(scale,1.0f);const int2 cell=int2(floor(grid));
    const float2 f=grid-float2(cell);const float2 u=f*f*(3.0f-2.0f*f);
    return lerp(lerp(prefixHashCorner(cell.x,cell.y,seed),prefixHashCorner(cell.x+1,cell.y,seed),u.x),
        lerp(prefixHashCorner(cell.x,cell.y+1,seed),prefixHashCorner(cell.x+1,cell.y+1,seed),u.x),u.y);
}
void evaluatePrefixFields(float2 world,uint seed,out float4 a,out float4 b) {
    a=float4(prefixHash01(world,seed,160.0f),
        prefixHash01(world+float2(19.0f,-7.0f),seed^0xa5a5a5a5U,12.0f),
        prefixHash01(world+float2(-11.0f,23.0f),seed^0xc3c3c3c3U,320.0f),
        prefixHash01(world+float2(31.0f,-47.0f),seed^0x47454f31U,36.0f));
    b=float4(prefixHash01(world+float2(-93.0f,57.0f),seed^0x47454f32U,78.0f),
        prefixHash01(world+float2(7.0f,19.0f),seed^0x47454f33U,12.0f),
        prefixHash01(world,seed^0x53484f52U,36.0f),
        prefixHash01(world,seed^0x42454143U,9.0f));
}
#endif
