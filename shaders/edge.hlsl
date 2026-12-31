Texture2D image:register(t0,space2);
SamplerState linearSampler:register(s0,space2);
cbuffer Frame : register(b0,space3) {
    float4 stepUV,background;
};
float4 tap(float2 uv){
    return image.SampleLevel(linearSampler,uv,0);
}
// MSAA resolves triangle edges before contouring and grading. Reconstruct
// high-contrast stair steps introduced there or by texture cutouts. Work
// along the edge, in premultiplied RGBA, before adding the background.
float4 smoothEdge(float2 uv,float4 c){
    float2 x=float2(stepUV.x,0),y=float2(0,stepUV.y);
    float4 n=tap(uv-y),s=tap(uv+y),w=tap(uv-x),e=tap(uv+x);
    float4 dark=min(c,min(min(n,s),min(w,e)));
    float4 bright=max(c,max(max(n,s),max(w,e)));
    // Grading must not change coverage. Only let luma set the
    // weights where every source in the blend is fully opaque.
    float4 metric=dark.a<1?float4(0,0,0,1):float4(.299,.587,.114,0);
    float range=dot(bright-dark,metric);
    // Keep the response continuous across a moving edge. In particular
    // do not select a different axis or stencil at each threshold.
    float contrast=smoothstep(1./8,1./2,range);
    if(!contrast)return c;

    float nw=dot(tap(uv-x-y),metric),ne=dot(tap(uv+x-y),metric);
    float sw=dot(tap(uv-x+y),metric),se=dot(tap(uv+x+y),metric);
    float center=dot(c,metric),left=dot(w,metric),right=dot(e,metric);
    float top=dot(n,metric),bottom=dot(s,metric);
    float horizontal=abs(nw+sw-2*left)+2*abs(top+bottom-2*center)+abs(ne+se-2*right);
    float vertical=abs(nw+ne-2*top)+2*abs(left+right-2*center)+abs(sw+se-2*bottom);

    // A straight line is constant along its tangent, even at one pixel.
    // Keep the same kernel when the center moves between its neighbors.
    // Gating on its second differences drops the filter halfway across
    // a stair step and brings it back on the very next frame.
    float h=horizontal/(horizontal+vertical+1e-5);
    float4 tangent=lerp(n+s,w+e,h);
    return lerp(c,.5*tangent,contrast*.5);
}
float4 main(float4 position:SV_Position,float2 uv:TEXCOORD0):SV_Target {
    float4 c=smoothEdge(uv,image.Load(int3(position.xy,0)));
    return c+background*(1-c.a);
}
