StructuredBuffer<float4> palette : register(t0,space0);
cbuffer Scene : register(b0,space1) {
    column_major float4x4 vp;
    float4 options,face;
};
struct Control {
    float4 p,n,tangent,weights;
    uint4 joints;
    float4 blink,blinkNormal,brow;
};
StructuredBuffer<Control> controls : register(t1,space0);
struct Domain {
    uint4 ids:TEXCOORD0;
    float4 bary:TEXCOORD1;
};
struct Out {
    float4 position:SV_Position;
    float3 normal:TEXCOORD0;
    float2 uv:TEXCOORD1;
    float3 world:TEXCOORD3;
    float4 tangent:TEXCOORD4;
};
Out main(Domain domain) {
    Control v=controls[domain.ids.x];
    // Recess only the upper scalp under an intersecting headpiece. This
    // disappears automatically when the accessory is hidden.
    if(options.x==1)v.p.y-=max(0,v.p.y-.125)*options.y;
    float closed=v.p.x<0?options.z:options.w;
    float3 browNormal=float3(v.blink.w,v.blinkNormal.w,v.brow.w);
    v.p.xyz+=closed*v.blink.xyz+face.x*v.brow.xyz;
    v.n.xyz+=closed*v.blinkNormal.xyz+face.x*browNormal;
    float3 p=0,x=0,y=0,z=0;
    [unroll] for(uint i=0;i<4;i++){
        uint j=4*v.joints[i];
        float3 a=palette[j].xyz,b=palette[j+1].xyz,c=palette[j+2].xyz;
        p+=v.weights[i]*(v.p.x*a+v.p.y*b+v.p.z*c+palette[j+3].xyz);
        x+=v.weights[i]*a;y+=v.weights[i]*b;z+=v.weights[i]*c;
    }
    Out o;
    // Cofactors of the blended skin matrix preserve the normal under
    // nonuniform shape scaling. Do not divide by near-zero determinants.
    float signDet=dot(x,cross(y,z))<0?-1:1;
    float3 n=signDet*(v.n.x*cross(y,z)+v.n.y*cross(z,x)+v.n.z*cross(x,y));
    if(dot(n,n)<1e-18)n=v.n.x*x+v.n.y*y+v.n.z*z;
    o.normal=dot(n,n)>1e-18?normalize(n):float3(0,0,1);
    float3 t=v.tangent.x*x+v.tangent.y*y+v.tangent.z*z;
    o.tangent=float4(t,signDet*v.tangent.w);
    o.position=mul(vp,float4(p,1));
    // Only bias depth under an actual opaque outer layer. Taper each
    // separately so removing the top cannot push bare shoulders backwards.
    if(options.x==0){
        float upper=smoothstep(-.065,.02,v.p.y);
        float covered=lerp(options.w,options.z,upper);
        float cover=covered*(1-smoothstep(.145,.188,abs(v.p.x)))*
                            (1-smoothstep(.218,.26,abs(v.p.y)));
        o.position.z-=cover*.00048/max(.1,o.position.w);
    }
    if(options.x==6 && closed>.97)o.position=float4(2,2,2,1);
    o.uv=float2(v.p.w,v.n.w);
    o.world=p;
    return o;
}
