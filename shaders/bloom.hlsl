Texture2D source:register(t0,space2);
SamplerState bilinear:register(s0,space2);
cbuffer Blur : register(b0,space3) {
    float4 settings; // sample offset, reduction flag, threshold
};
float3 tap(float2 uv){
    return source.SampleLevel(bilinear,uv,0).rgb;
}
float4 main(float4 position:SV_Position,float2 uv:TEXCOORD0):SV_Target {
    float2 d=settings.xy;
    if(settings.z>0){
        float2 other=float2(d.x,-d.y);
        float3 mean=.25*(tap(uv+d)+tap(uv-d)+tap(uv+other)+tap(uv-other));
        return float4(max(0,mean-settings.w),1);
    }
    // Normalized nine-tap separable filter used by the Studio camera.
    float3 v=.225*tap(uv);
    v+=.15*(tap(uv-d)+tap(uv+d));
    v+=.11*(tap(uv-2*d)+tap(uv+2*d));
    v+=.075*(tap(uv-3*d)+tap(uv+3*d));
    v+=.0525*(tap(uv-4*d)+tap(uv+4*d));
    return float4(v,1);
}
