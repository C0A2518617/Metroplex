// Multi-surface scene-only backdrop: one shared quarter-resolution blur, bounded scissored composites.
struct FullscreenOutput { float4 position:SV_POSITION;float2 uv:TEXCOORD0; };
Texture2D<float4> toneImage:register(t0);
Texture2D<float4> blurredImage:register(t1);
SamplerState linearClamp:register(s0);
cbuffer NativeGlassConstants:register(b0) {
 float4 rectPx; float4 clipPx;
 float2 resolution;float radiusPx;float hover;
 float pressed;float opaqueFallback;float opacity;float highContrast;
};
// The UI uses opaque light primary/muted text. Compress the FINAL backdrop,
// including optical highlights, in linear sRGB so bright scenery stays readable.
// Smooth scene-colored dimming preserves hue ratios and luminance ordering;
// opacity zero is least tinted Glass, not an unprotected bright clear sheet.
float3 NativeGlassDisplayToLinear(float3 display) {
 float3 c=saturate(display);
 return lerp(pow((c+.055)/1.055,2.4),c/12.92,step(c,float3(.04045,.04045,.04045)));
}
float3 NativeGlassLinearToDisplay(float3 linearColor) {
 float3 c=max(linearColor,0);
 return lerp(1.055*pow(c,1.0/2.4)-.055,c*12.92,step(c,float3(.0031308,.0031308,.0031308)));
}
float3 NativeGlassReadableBackdrop(float3 display) {
 float3 linearColor=NativeGlassDisplayToLinear(display);
 float luminance=dot(linearColor,float3(.2126,.7152,.0722));
 // Yout=Y/(1+Y/.09), monotonically increasing and strictly below .09.
 // After the existing rim/highlight, not before it. Full-coverage pixels only;
 // the one-pixel rounded AA boundary necessarily blends the outside world.
 linearColor*=.09/(.09+luminance);
 return NativeGlassLinearToDisplay(linearColor);
}
float4 NativeGlassBlurPS(FullscreenOutput input):SV_TARGET {
 float2 d=8.0/resolution;
 float4 sum=0;
 [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x){
  float w=(x==0?2.0:1.0)*(y==0?2.0:1.0);
  sum+=toneImage.SampleLevel(linearClamp,input.uv+float2(x,y)*d,0)*w;
 }
 return sum/16.0;
}
float4 NativeGlassCompositePS(FullscreenOutput input):SV_TARGET {
 float4 original=toneImage.Load(int3(int2(input.position.xy),0));
 if(opaqueFallback<-.5)return float4(original.rgb,1); // Initialize destination once.
 float2 p=input.position.xy,halfSize=rectPx.zw*.5;
 float2 centered=p-(rectPx.xy+halfSize);
 float2 q=abs(centered)-(halfSize-radiusPx);
 float distanceToEdge=length(max(q,0))+min(max(q.x,q.y),0)-radiusPx;
 float coverage=saturate(.5-distanceToEdge);
 coverage*=step(clipPx.x,p.x)*step(clipPx.y,p.y)*(1-step(clipPx.z,p.x))*(1-step(clipPx.w,p.y));
 // Smooth rounded-rect distance gradient; edge bend does not shift the UI itself.
 float2 outer=max(q,0);
 float2 normal=dot(outer,outer)>1e-8 ? normalize(outer)*sign(centered) :
     (q.x>q.y ? float2(sign(centered.x),0):float2(0,sign(centered.y)));
 if(coverage<=0)return float4(0,0,0,0);
 // Neutral equal-luminance watchdog plate: no fixed blue tint or dependency on JS/blur.
 // Interior opacity is one; only the exact rounded-rect one-pixel AA boundary blends.
 if(opaqueFallback>.5) {
  float rim=exp(-abs(distanceToEdge)/1.4);
  float3 safePlate=float3(.139710708,.139710708,.139710708)+rim*(highContrast>.5?.20:.025);
  return float4(NativeGlassReadableBackdrop(safePlate),coverage);
 }
 float edge=exp(-abs(distanceToEdge)/3.0);
 float2 offset=normal*edge*(1.5+hover*.6-pressed*.25)/resolution;
 float3 diffuse=blurredImage.SampleLevel(linearClamp,input.uv+offset,0).rgb;
 float3 refracted=toneImage.SampleLevel(linearClamp,input.uv+offset,0).rgb;
 float3 glass=lerp(diffuse,refracted,.075*edge);
 // Achromatic tint matches the previous tint luminance; scene hue comes from the real backdrop.
 glass=lerp(glass,float3(.115371866,.115371866,.115371866),saturate(opacity));
 glass*=1-exp(-abs(distanceToEdge+.3)/.75)*.28;
 float topLight=saturate(dot(normal,normalize(float2(-.4,-1))));
 glass+=edge*(.018+topLight*.12)*(1-pressed*.25);
 return float4(NativeGlassReadableBackdrop(glass),coverage);
}
