StructuredBuffer<float4> palette : register(t0,space0);
cbuffer Scene : register(b0,space1) {
    column_major float4x4 vp;
    float4 options,face,patchEye,tess;
    float4 legs[8];
};
struct Control {
    float4 p,n,tangent,weights;
    uint4 joints;
    float4 blink,blinkNormal,brow,plane;
};
StructuredBuffer<Control> controls : register(t1,space0);
struct Domain {
    uint4 ids:TEXCOORD0;
    float4 bary:TEXCOORD1;
    float coarse:TEXCOORD2;
};
struct Out {
    float4 position:SV_Position;
    float3 normal:TEXCOORD0;
    centroid float2 uv:TEXCOORD1;
    float3 bodyLayer:TEXCOORD2;
    float3 world:TEXCOORD3;
    float4 tangent:TEXCOORD4;
    float2 centerUV:TEXCOORD5;
};
struct Posed {
    float3 p,n,plane;
    float4 tangent;
    float2 uv;
    float3 bind;
};
Posed skin(Control v) {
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
    Posed o;
    // Cofactors of the blended skin matrix preserve the normal under
    // nonuniform shape scaling. Do not divide by near-zero determinants.
    float signDet=dot(x,cross(y,z))<0?-1:1;
    float3 n=signDet*(v.n.x*cross(y,z)+v.n.y*cross(z,x)+v.n.z*cross(x,y));
    if(dot(n,n)<1e-18)n=v.n.x*x+v.n.y*y+v.n.z*z;
    o.n=dot(n,n)>1e-18?normalize(n):float3(0,0,1);
    o.plane=o.n;
    if(v.plane.w>0){
        float3 g=v.plane.xyz;
        float3 plane=signDet*(g.x*cross(y,z)+g.y*cross(z,x)+g.z*cross(x,y));
        if(dot(plane,plane)>1e-18)o.plane=normalize(plane);
    }
    // Negative plane.w is the fitted clearance of a non-patch garment.
    // Resolve the skinned control in world space before either draw pass.
    if(v.plane.w<0){
        [unroll] for(uint k=0;k<8;k+=2){
            float4 origin=legs[k],axis=legs[k+1];
            float3 d=p-origin.xyz;
            d-=axis.xyz*saturate(dot(d,axis.xyz)*axis.w);
            float r=origin.w-v.plane.w;
            float d2=dot(d,d);
            if(origin.w>0 && d2<r*r && d2>1e-12)p+=d*(r*rsqrt(d2)-1);
        }
    }
    float3 t=v.tangent.x*x+v.tangent.y*y+v.tangent.z*z;
    o.tangent=float4(t,signDet*v.tangent.w);
    o.p=p;
    o.bind=v.p.xyz;
    o.uv=float2(v.p.w,v.n.w);
    return o;
}
float3 projectPlane(float3 p,Posed vertex){
    return dot(p-vertex.p,vertex.plane)*vertex.plane;
}
// Main (not outline or shadow) PlusTess hull pass. This depends only
// on the two posed endpoints, including when a UV edge is reversed.
float edgeLevel(float3 a,float3 b,uint mask){
    float3 delta=patchEye.xyz-.5*(a+b);
    float factor=3*tess.x*length(a-b)/max(dot(delta,delta),1e-10);
    return max(tess.y,min(tess.z,factor)*(mask/1023.0));
}
// SDL GPU has no fractional-odd partitioner. Retain the bounded lattice
// and morph from the corner plane to the sampled domain. A quadratic
// patch's chord error scales as 1/n^2. At one segment it is flat, at the
// lattice limit it retains all sampled detail. Each boundary depends on
// exactly one factor, while the centroid uses the three-edge mean.
float refinement(Domain d,float3 a,float3 b,float3 c){
    if(tess.w<2)return 1;
    uint masks=d.ids.w;
    float3 factors=float3(edgeLevel(b,c,masks&1023),edgeLevel(a,c,(masks>>10)&1023),
                          edgeLevel(a,b,masks>>20));
    float3 weight=d.bary.yzx*d.bary.zxy;
    float n=max(1,dot(weight,factors)/max(dot(weight,float3(1,1,1)),1e-10));
    return saturate((1-1/(n*n))/(1-1/(tess.w*tess.w)));
}
Posed evaluate(Domain d){
    Posed a=skin(controls[d.ids.x]);
    if(!face.y)return a;
    // Skin all three corners before interpolation. Merging the original
    // influences into four weights here would shear fitted cloth at bends.
    Posed b=skin(controls[d.ids.y]),c=skin(controls[d.ids.z]),r;
    float3 w=d.bary.xyz;
    r.bind=a.bind*w.x+b.bind*w.y+c.bind*w.z;
    r.uv=a.uv*w.x+b.uv*w.y+c.uv*w.z;
    r.tangent=a.tangent*w.x+b.tangent*w.y+c.tangent*w.z;
    r.n=a.n*w.x+b.n*w.y+c.n*w.z;
    r.plane=a.plane*w.x+b.plane*w.y+c.plane*w.z;
    float3 p=a.p*w.x+b.p*w.y+c.p*w.z;
    float3 correction=projectPlane(p,a)*w.x+projectPlane(p,b)*w.y+projectPlane(p,c)*w.z;
    // A fitted shell can touch the skin at the original triangle.
    // Round convex edges but don't pull a concave arc under that plane.
    // Explicit artist smoothing and signed displacement keep both signs.
    if(face.w){
        float inward=max(0,dot(correction,r.plane));
        correction-=r.plane*(inward/max(dot(r.plane,r.plane),1e-8));
    }
    float detail=refinement(d,a.p,b.p,c.p);
    // A shared fitted shell remains coincident with its non-tessellated
    // overlays. Only authored smoothing and height detail change with LOD.
    float bend=face.w?face.z:face.z*detail;
    r.p=p-bend*correction+lerp(d.coarse,d.bary.w,detail)*r.plane;
    return r;
}
Out main(Domain domain) {
    Posed v=evaluate(domain);
    Out o;
    // Expand in posed space. Only the extruded back faces that survive
    // the original depth test contribute a visible silhouette.
    if(patchEye.w>0){
        float width=saturate(.005*patchEye.w*(.3+.1*distance(patchEye.xyz,v.p)));
        v.p+=normalize(v.n)*width;
        // Keep the silhouette at the same projected position, but
        // behind its unexpanded surface even on split or bent normals.
        v.p+=normalize(v.p-patchEye.xyz)*width;
    }
    o.position=mul(vp,float4(v.p,1));
    // Only bias depth under an actual opaque outer layer. Taper each
    // separately so removing the top cannot push bare shoulders backwards.
    if(options.x==0){
        float upper=smoothstep(-.065,.02,v.bind.y);
        float covered=lerp(options.w,options.z,upper);
        float cover=covered*(1-smoothstep(.145,.188,abs(v.bind.x)))*
                            (1-smoothstep(.218,.26,abs(v.bind.y)));
        o.position.z-=cover*.00048/max(.1,o.position.w);
    }
    if(options.x==6 && (v.bind.x<0?options.z:options.w)>.97)o.position=float4(2,2,2,1);
    o.uv=o.centerUV=v.uv;
    o.bodyLayer=options.x==0?controls[domain.ids.x].plane.xyz:0;
    o.world=v.p;
    o.normal=v.n;
    o.tangent=v.tangent;
    return o;
}
