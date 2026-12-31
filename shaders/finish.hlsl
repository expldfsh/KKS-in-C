Texture2D scene:register(t0,space2);
SamplerState sceneSampler:register(s0,space2);
Texture2D guide:register(t1,space2);
SamplerState guideSampler:register(s1,space2);
Texture2D colorStrip:register(t2,space2);
SamplerState colorSampler:register(s2,space2);
Texture2D glow:register(t3,space2);
SamplerState glowSampler:register(s3,space2);
cbuffer Frame : register(b0,space3) {
    float4 screen; // inverse size, focal length in pixels, line width (negative for debug)
    float4 background,depthOrigin;
};
// The LUT stores adjacent blue slices horizontally, with red along
// each row and green along columns. Align endpoints to texel centers.
float3 grade(float3 rgb,float size){
    float3 p=saturate(rgb)*(size-1);
    float z=floor(p.b);
    float2 uv=(p.rg+.5)/float2(size*size,size);
    float2 stride=float2(1/size,0);
    float3 a=colorStrip.SampleLevel(colorSampler,uv+z*stride,0).rgb;
    float3 b=colorStrip.SampleLevel(colorSampler,uv+min(z+1,size-1)*stride,0).rgb;
    return lerp(a,b,p.b-z);
}
float3 depthAt(float2 uv){
    float2 edge=.5*screen.xy;
    float4 g=guide.SampleLevel(guideSampler,clamp(uv,edge,1-edge),0);
    return float3(depthOrigin.x+g.x/max(g.a,.0001),g.a,saturate(g.g/max(g.a,.0001)));
}
// At a discontinuity, ink the nearer side only. Use coverage, not the
// background color, so the edge is identical in straight-alpha exports.
float contour(float z,float3 sampleZ,float3 other,float3 beyond,float bias,float face){
    // A plane viewed edge-on has a large first depth derivative, even
    // though it has no outline. Extrapolate its one-sided slope across
    // the center pixel. Require a jump beyond that slope and the depth
    // tolerance. Uncovered samples still outline the true silhouette.
    float slope=other.y*max(0,z-other.x);
    float dz=sampleZ.x-z;
    float tolerance=max(bias,slope);
    // A subpixel gap at a mesh join can resolve one sample of the
    // background surface. Don't dilate this isolated depth spike into
    // four marks a full stroke width away from the gap.
    float support=1-beyond.y+beyond.y*(1-face*beyond.z)*smoothstep(bias,bias*3,beyond.x-z);
    return 1-sampleZ.y+sampleZ.y*(1-face*sampleZ.z)*support*smoothstep(tolerance,tolerance*3,dz-slope);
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
        float z=depthOrigin.x+receiver.x/max(receiver.a,.0001);
        float response=receiver.z/max(receiver.a,.0001);
        float neutral=saturate(response);
        float inkWeight=1-saturate(-response);
        // Avoid stamping a second outline between adjoining eyelid, lip
        // and skin surfaces. Hair, accessories and true silhouettes still ink.
        float face=saturate(receiver.g/max(receiver.a,.0001));
        float unit=z/screen.z;
        // Project the native distance-dependent outline width onto the
        // covered side. Keep fractional coverage for subpixel silhouettes.
        float width=.005*screen.w*(.3+.1*z)/max(unit,.00001);
        float edge=0;
        float bias=max(.002,unit*2.0);
        [unroll] for(int axis=0;axis<2;axis++){
            float2 pixel=screen.xy*(axis==0?float2(1,0):float2(0,1));
            float2 stepUV=pixel*max(width,1);
            float3 a=depthAt(uv+stepUV),b=depthAt(uv-stepUV);
            // The corroborating texel must lie outside the bilinear pair.
            float2 nextUV=pixel*(ceil(max(width,1))+1);
            float pos=contour(z,a,b,depthAt(uv+nextUV),bias,face);
            float neg=contour(z,b,a,depthAt(uv-nextUV),bias,face);
            edge=max(edge,max(pos,neg));
        }
        float occlusion=localShadow(uv,z,unit,neutral,face);
        c.rgb*=lerp(1,180.0/255.0,occlusion);
        float lineAlpha=1-depthOrigin.w;
        float3 ink=lineAlpha<=.5?c.rgb*lineAlpha:c.a-(1-lineAlpha)*(2*c.a-c.rgb);
        c.rgb=lerp(c.rgb,ink,saturate(width)*edge*inkWeight);
        // Only add light to the covered image. The background and UI
        // are composited later and retain the user's exact RGB values.
        float3 rgb=c.rgb/c.a;
        float3 spill=depthOrigin.z*glow.SampleLevel(glowSampler,uv,0).rgb;
        // Screen blend operates on bounded display values only.
        rgb=saturate(rgb);
        spill=saturate(spill);
        rgb+=spill*(1-rgb);
        c.rgb=(depthOrigin.y>1?grade(rgb,depthOrigin.y):saturate(rgb))*c.a;
    }
    return c+background*(1-c.a);
}
