StructuredBuffer<float4> palette : register(t0,space0);
cbuffer Scene : register(b0,space1) {
    column_major float4x4 vp;
    float4 options;
};
struct Vertex {
    float3 p:TEXCOORD0;
    float3 n:TEXCOORD1;
    float2 uv:TEXCOORD2;
    float4 weights:TEXCOORD3;
    uint4 joints:TEXCOORD4;
    float3 blink:TEXCOORD5;
};
struct Out {
    float4 position:SV_Position;
    float3 normal:TEXCOORD0;
    float2 uv:TEXCOORD1;
    float3 bind:TEXCOORD2;
    float3 world:TEXCOORD3;
};
Out main(Vertex v) {
    // Recess only the upper scalp under an intersecting headpiece. This
    // disappears automatically when the accessory is hidden.
    if(options.x==1)v.p.y-=max(0,v.p.y-.125)*options.y;
    float closed=v.p.x<0?options.z:options.w;
    v.p+=closed*v.blink;
    float3 p=0,n=0;
    [unroll] for(uint i=0;i<4;i++){
        uint j=4*v.joints[i];
        float3 a=palette[j].xyz,b=palette[j+1].xyz,c=palette[j+2].xyz;
        p+=v.weights[i]*(v.p.x*a+v.p.y*b+v.p.z*c+palette[j+3].xyz);
        n+=v.weights[i]*(v.n.x*a+v.n.y*b+v.n.z*c);
    }
    Out o;
    o.normal=normalize(n);
    o.position=mul(vp,float4(p,1));
    // Only bias depth under an actual opaque outer layer. Taper each
    // separately so removing the top cannot push bare shoulders backwards.
    if(options.x==0){
        float upper=smoothstep(-.065,.02,v.p.y);
        float covered=lerp(options.w,options.z,upper);
        float cover=covered*(1-smoothstep(.145,.188,abs(v.p.x)))*
                            (1-smoothstep(.218,.26,abs(v.p.y)));
        o.position.z+=cover*.00048/max(.1,o.position.w);
    }
    if(options.x==6 && closed>.97)o.position=float4(2,2,2,1);
    o.uv=v.uv;
    o.bind=v.p;
    o.world=p;
    return o;
}
