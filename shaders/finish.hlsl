Texture2D scene:register(t0,space2);
SamplerState sceneSampler:register(s0,space2);
Texture2D guide:register(t1,space2);
SamplerState guideSampler:register(s1,space2);
Texture2D colorStrip:register(t2,space2);
SamplerState colorSampler:register(s2,space2);
Texture2D glow:register(t3,space2);
SamplerState glowSampler:register(s3,space2);
cbuffer Frame : register(b0,space3) {
    float4 screen; // inverse size, focal length in pixels, shadow depth (negative for debug)
    float4 background,depthOrigin;
};
// The LUT stores adjacent blue slices horizontally, with red along
// each row and green along columns. Align endpoints to texel centers.
float3 grade(float3 rgb,float size,float fabric,float dyed){
    float3 p=saturate(rgb)*(size-1);
    float z=floor(p.b);
    float2 uv=(p.rg+.5)/float2(size*size,size);
    float2 stride=float2(1/size,0);
    float3 a=colorStrip.SampleLevel(colorSampler,uv+z*stride,0).rgb;
    float3 b=colorStrip.SampleLevel(colorSampler,uv+min(z+1,size-1)*stride,0).rgb;
    float3 mapped=lerp(a,b,p.b-z);
    // In the stock studio strip several successive shadow stops all
    // map to pure black. Keep at least the incident linear-light value
    // in that toe, adding the missing range in the source hue. This
    // leaves black ink black and the rest of the grade intact.
    float peak=max(rgb.r,max(rgb.g,rgb.b));
    float low=peak<=.04045?peak/12.92:pow((peak+.055)/1.055,2.4);
    float value=max(mapped.r,max(mapped.g,mapped.b));
    // Preserve the material's own two shadow ramps where the display
    // curve compresses them again. Recover only the fraction lost in
    // grading, in the source hue. Black and uncompressed stops stay put.
    float missing=saturate(1-value/max(peak,1e-6));
    float restore=max(0,low-value);
    restore=lerp(restore,low*missing,fabric);
    float3 graded=mapped+rgb*(restore/max(peak,1e-6));
    if(dyed<=0)return graded;
    // Preserve the ordering of dark threads even where the LUT clips
    // just one channel. Bound each channel at the log-light midpoint
    // between the authored display dye and its linear-light floor.
    float3 source=lerp(rgb/12.92,pow((rgb+.055)/1.055,2.4),step(.04045,rgb));
    // If another channel still carries the print's hue, retain its
    // graded contrast in proportion to the surviving signal.
    return lerp(graded,max(graded,sqrt(rgb*source)),dyed*missing);
}
float3 depthAt(float2 uv){
    float2 edge=.5*screen.xy;
    float4 g=guide.SampleLevel(guideSampler,clamp(uv,edge,1-edge),0);
    return float3(depthOrigin.x+g.x/max(g.a,.0001),g.a,saturate(g.g/max(g.a,.0001)));
}
// Filter local occlusion, never the depths of unrelated surfaces. A
// distant skirt and a nearby leg must not average into a new occluder.
// Opposing taps remove the linear slope of the receiving surface.
float contact(float z,float3 nearZ,float3 farZ,float bias,float face){
    float dz=z-nearZ.x;
    float slope=farZ.y*max(0,farZ.x-z);
    return nearZ.y*(1-face*nearZ.z)*smoothstep(bias,bias*3,dz-slope)*(1-smoothstep(.012,.06,dz));
}
float localShadow(float2 uv,float z,float unit,float neutral,float face){
    // Separable binomial weights over a compact 5x5 footprint. Include
    // every texel so a thin caster can't stamp several offset silhouettes.
    float amount=0;
    [unroll] for(int i=1;i<=12;i++){
        int2 p=int2((i+2)%5-2,(i+2)/5);
        float2 delta=screen.xy*p;
        float3 a=depthAt(uv-delta),b=depthAt(uv+delta);
        float bias=max(.002,length(float2(p))*unit);
        float2 tap=abs(p);
        float2 w=1+3*step(tap,1)+2*step(tap,0);
        float up=(1-neutral)*p.y/length(float2(p));
        amount+=w.x*w.y*((1+up)*contact(z,a,b,bias,face)+(1-up)*contact(z,b,a,bias,face));
    }
    return amount/256;
}
float4 main(float4 position:SV_Position,float2 uv:TEXCOORD0):SV_Target {
    float4 c=scene.Load(int3(position.xy,0));
    if(c.a>0 && screen.w>=0){
        float4 receiver=guide.Load(int3(position.xy,0));
        float3 surface=receiver.xyz/max(receiver.a,.0001);
        if(screen.w>0){
            float z=depthOrigin.x+surface.x;
            float occlusion=localShadow(uv,z,z/screen.z,saturate(surface.z),saturate(surface.y));
            c.rgb*=lerp(1,180.0/255.0,occlusion*screen.w);
        }
        // Only add light to the covered image. The background and UI
        // are composited later and retain the user's exact RGB values.
        // A resolved edge may be only partly covered. Grade the material color
        // independently of coverage and multiply by alpha again for composition.
        float3 rgb=c.rgb/c.a;
        float3 spill=depthOrigin.z*glow.SampleLevel(glowSampler,uv,0).rgb;
        // Screen blend operates on bounded display values only.
        rgb=saturate(rgb);
        spill=saturate(spill);
        rgb+=spill*(1-rgb);
        c.rgb=(depthOrigin.y>1?grade(rgb,depthOrigin.y,saturate(-surface.z),saturate(-surface.y)):rgb)*c.a;
    }
    return c+background*(1-c.a);
}
