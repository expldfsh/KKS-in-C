Texture2D image:register(t0,space2);
SamplerState linearSampler:register(s0,space2);
cbuffer Frame : register(b0,space3) {
    float4 stepUV,background;
};
float4 tap(float2 uv){
    if(!stepUV.z)return image.SampleLevel(linearSampler,uv,0);
    // A fractional output pixel overlaps at most three graded texels
    // per axis. Integrate their areas to avoid repeating sharp/soft
    // stripes. Merge the first two taps with the bilinear sampler.
    float2 size=stepUV.zw,span=stepUV.xy*size;
    float2 start=round(uv/stepUV.xy-.5)*span;
    float2 base=floor(start);
    float2 first=1-(start-base),second=min(1,span-first);
    float2 a=(base+.5+second/(first+second))/size;
    float2 weight=max(0,span-first-second)/span;
    float4 c=image.SampleLevel(linearSampler,a,0);
    if(!any(weight))return c;
    float2 b=(base+2.5)/size;
    float4 right=image.SampleLevel(linearSampler,float2(b.x,a.y),0);
    float4 bottom=image.SampleLevel(linearSampler,float2(a.x,b.y),0);
    float4 corner=image.SampleLevel(linearSampler,b,0);
    return lerp(lerp(c,right,weight.x),lerp(bottom,corner,weight.x),weight.y);
}
float2 signal(float4 c){
    return float2(dot(c.rgb,float3(.299,.587,.114)),c.a);
}
// MSAA resolves triangle edges before contouring and grading. Reconstruct
// high-contrast stair steps introduced there or by texture cutouts. Work
// along the edge, in premultiplied RGBA, before adding the background.
float4 smoothEdge(float2 uv,float4 c){
    float2 x=float2(stepUV.x,0),y=float2(0,stepUV.y);
    float4 n=tap(uv-y),s=tap(uv+y),w=tap(uv-x),e=tap(uv+x);
    float4 dark=min(c,min(min(n,s),min(w,e)));
    float4 bright=max(c,max(max(n,s),max(w,e)));
    // A single covered subsample must not flip the whole kernel from
    // luminance to alpha. Compute the two responses independently.
    float2 contrast=smoothstep(1./8,1./2,signal(bright-dark));
    if(!any(contrast))return c;
    float2 nw=signal(tap(uv-x-y)),ne=signal(tap(uv+x-y));
    float2 sw=signal(tap(uv-x+y)),se=signal(tap(uv+x+y));
    float2 center=signal(c),left=signal(w),right=signal(e);
    float2 top=signal(n),bottom=signal(s);
    float2 horizontal=abs(nw+sw-2*left)+2*abs(top+bottom-2*center)+abs(ne+se-2*right);
    float2 vertical=abs(nw+ne-2*top)+2*abs(left+right-2*center)+abs(sw+se-2*bottom);
    float2 h=horizontal/(horizontal+vertical+1e-5);
    float4 result=lerp(c,.5*lerp(n+s,w+e,h.y),contrast.y*.5);
    // Filter color on the common covered area only. Preserve alpha
    // exactly, even when a LUT changes the luminance response.
    if(dark.a>0 && contrast.x>0){
        float4 filtered=lerp(c,.5*lerp(n+s,w+e,h.x),contrast.x*.5);
        result.rgb=lerp(result.rgb,filtered.rgb*(result.a/filtered.a),dark.a);
    }
    return result;
}
float4 main(float4 position:SV_Position,float2 uv:TEXCOORD0):SV_Target {
    // At twice the output dimensions the pixel center lies exactly
    // between four graded samples. Bilinear filtering integrates their
    // premultiplied color and coverage before the native-size edge pass.
    uv=position.xy*stepUV.xy;
    float4 c=smoothEdge(uv,tap(uv));
    return c+background*(1-c.a);
}
