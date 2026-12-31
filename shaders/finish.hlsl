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
float2 depthAt(float2 uv,float level){
    float2 edge=min(.5,.5*exp2(level)*screen.xy);
    float2 g=guide.SampleLevel(guideSampler,clamp(uv,edge,1-edge),level).rg;
    return float2(depthOrigin.x+g.x/max(g.y,.0001),g.y);
}
// At a discontinuity, ink the nearer side only. Use coverage, not the
// background color, so the edge is identical in straight-alpha exports.
float contour(float z,float2 sampleZ,float2 other,float bias){
    // A plane viewed edge-on has a large first depth derivative, even
    // though it has no outline. Extrapolate its one-sided slope across
    // the center pixel. Require a jump beyond that slope and the depth
    // tolerance. Uncovered samples still outline the true silhouette.
    float slope=other.y*max(0,z-other.x);
    float dz=sampleZ.x-z;
    float tolerance=max(bias,slope);
    return 1-sampleZ.y+sampleZ.y*smoothstep(tolerance,tolerance*3,dz-slope);
}
float contact(float z,float2 sampleZ,float bias){
    float dz=z-sampleZ.x;
    return sampleZ.y*smoothstep(bias,bias*3,dz)*(1-smoothstep(.06,.21,dz));
}
float4 main(float4 position:SV_Position,float2 uv:TEXCOORD0):SV_Target {
    float4 c=scene.Load(int3(position.xy,0));
    if(c.a>0 && screen.w>=0){
        float3 receiver=guide.Load(int3(position.xy,0)).rgb;
        float z=depthOrigin.x+receiver.x/max(receiver.y,.0001);
        float neutral=saturate(receiver.z/max(receiver.y,.0001));
        float unit=z/screen.z;
        // Project the native distance-dependent outline width onto the
        // covered side. Keep fractional coverage for subpixel silhouettes.
        float width=.005*screen.w*(.3+.1*z)/max(unit,.00001);
        float edge=0,shadow=0;
        float radius=clamp(.012/max(unit,.00001),1.5,16);
        float bias=max(.002,unit*2.0);
        float level=clamp(log2(radius*.68),0,3);
        [unroll] for(int axis=0;axis<2;axis++){
            float2 stepUV=screen.xy*max(width,1)*(axis==0?float2(1,0):float2(0,1));
            float2 a=depthAt(uv+stepUV,0),b=depthAt(uv-stepUV,0);
            edge=max(edge,max(contour(z,a,b,bias),contour(z,b,a,bias)));
        }
        [unroll] for(int i=0;i<4;i++){
            float2 dir=float2(i<2?1:0,i<2?0:1)*(i%2?1:-1);
            shadow+=contact(z,depthAt(uv+dir*screen.xy*radius*.55,max(0,level-1)),max(bias,.65*radius*unit));
        }
        // Retain local crevice contact even for unlit face paint. Only
        // the directional term is modulated by the material shadow.
        float ambient=shadow;
        shadow=0;
        // Short upper-hemisphere contacts darken bangs, collars and folds
        // without casting a shadow from distant limbs or the backdrop.
        [unroll] for(int j=-1;j<=1;j++){
            float2 delta=float2(j*.68,-1)*screen.xy*radius;
            shadow+=contact(z,depthAt(uv+delta,level),max(bias,radius*unit));
            shadow+=.6*contact(z,depthAt(uv+delta*1.85,min(3,level+1)),max(bias,1.6*radius*unit));
        }
        float occlusion=saturate((ambient+shadow*(1-neutral))*.14);
        c.rgb*=lerp(1,180.0/255.0,occlusion);
        float lineAlpha=1-depthOrigin.w;
        float3 ink=lineAlpha<=.5?c.rgb*lineAlpha:c.a-(1-lineAlpha)*(2*c.a-c.rgb);
        c.rgb=lerp(c.rgb,ink,saturate(width)*edge);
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
