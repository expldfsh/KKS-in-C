Texture2D baseMap:register(t0,space2);
SamplerState tex:register(s0,space2);
Texture2D maskMap:register(t1,space2);
SamplerState maskSampler:register(s1,space2);
Texture2D underMap:register(t2,space2);
SamplerState underSampler:register(s2,space2);
Texture2D overMap:register(t3,space2);
SamplerState overSampler:register(s3,space2);
Texture2D normalMap:register(t4,space2);
SamplerState normalSampler:register(s4,space2);
Texture2D normal2Map:register(t5,space2);
SamplerState normal2Sampler:register(s5,space2);
Texture2D detailMap:register(t6,space2);
SamplerState detailSampler:register(s6,space2);
Texture2D rampMap:register(t7,space2);
SamplerState rampSampler:register(s7,space2);
Texture2D capMap:register(t8,space2);
SamplerState capSampler:register(s8,space2);
Texture2D capMask:register(t9,space2);
SamplerState capMaskSampler:register(s9,space2);
Texture2D capNormal:register(t10,space2);
SamplerState capNormalSampler:register(s10,space2);
Texture2D firstMap:register(t11,space2);
SamplerState firstSampler:register(s11,space2);
Texture2D secondMap:register(t12,space2);
SamplerState secondSampler:register(s12,space2);
Texture2D upperMap:register(t13,space2);
SamplerState upperSampler:register(s13,space2);
Texture2D lowerMap:register(t14,space2);
SamplerState lowerSampler:register(s14,space2);
Texture2D sceneRamp:register(t15,space2);
SamplerState sceneSampler:register(s15,space2);
cbuffer Material : register(b0,space3) {
#define MATERIAL_VECTOR float4
#include "material_fields.inc"
#undef MATERIAL_VECTOR
};
float3 linearColor(float3 c){
    return lerp(c/12.92,pow((c+.055)/1.055,2.4),step(.04045,c));
}
float3 displayColor(float3 linearRGB){
    float3 c=max(0,linearRGB);
    return lerp(12.92*c,1.055*pow(c,1/2.4)-.055,step(.0031308,c));
}
float2 slopes(float4 p,float encoding){
    if(encoding==2)return float2(p.a,p.g)*2-1;
    if(encoding==3)return float2(p.a,pow(abs(p.g),2.2))*2-1;
    return p.rg*2-1;
}
bool tangentFrame(float3 n,float4 tangent,float3 world,float2 uv,out float3 t,out float3 b){
    b=0;
    t=tangent.xyz-dot(n,tangent.xyz)*n;
    float handed=tangent.w;
    if(abs(handed)<.5 || dot(t,t)<1e-10){
        float2 ux=ddx(uv),uy=ddy(uv);
        float3 px=ddx(world),py=ddy(world);
        float det=ux.x*uy.y-ux.y*uy.x;
        if(abs(det)<1e-13)return false;
        t=(px*uy.y-py*ux.y)*sign(det);
        t-=n*dot(n,t);
        b=(py*ux.x-px*uy.x)*sign(det);
        handed=dot(cross(n,t),b)<0?-1:1;
    }
    if(dot(t,t)<1e-20)return false;
    t=normalize(t);
    b=cross(n,t)*handed;
    return true;
}
float3 materialNormal(float3 n,float4 tangent,float3 world,float2 uv){
    if(channels.x+channels.y==0)return n;
    if(knitPattern.z>0){
        // The weave scales tangent-space Z, not the XY slopes.
        float3 t,b;
        if(channels.x==0 || !tangentFrame(n,tangent,world,uv,t,b))return n;
        float2 xy=slopes(normalMap.Sample(normalSampler,uv*normalST.xy+normalST.zw),channels.x);
        return normalize(t*xy.x+b*xy.y+n*style.z*sqrt(saturate(1-dot(xy,xy))));
    }
    float2 xy=0;
    if(channels.x>0){
        float2 pos=uv*normalST.xy+normalST.zw;
        float4 sampleNormal;
        if(clothLight.w>0){
            // The compressed cloth atlas has no generated mip chain.
            // Average slopes over the pixel before rebuilding the normal.
            float2 dx=.25*ddx(pos),dy=.25*ddy(pos);
            sampleNormal=.25*(normalMap.SampleLevel(normalSampler,pos+dx+dy,0)
                +normalMap.SampleLevel(normalSampler,pos-dx+dy,0)
                +normalMap.SampleLevel(normalSampler,pos+dx-dy,0)
                +normalMap.SampleLevel(normalSampler,pos-dx-dy,0));
        }else sampleNormal=normalMap.Sample(normalSampler,pos);
        xy+=slopes(sampleNormal,channels.x)*style.z;
    }
    if(channels.y>0)xy+=slopes(normal2Map.Sample(normal2Sampler,uv*normal2ST.xy+normal2ST.zw),channels.y)*finish.y;
    float3 t,b;
    if(!tangentFrame(n,tangent,world,uv,t,b))return n;
    return normalize(t*xy.x+b*xy.y+n*sqrt(max(.04,1-dot(xy,xy))));
}
// MatCap is a camera-space sphere lookup. Its mask and optional normal
// use the mesh UVs, independent of the base normal's contribution.
float2 capRotate(float2 pos,float angle){
    float sn,cs;
    sincos(angle,sn,cs);
    return float2(dot(pos,float2(cs,sn)),dot(pos,float2(-sn,cs)));
}
float3 matcapLight(float3 lit,float3 geom,float3 mapped,float4 tangent,float3 world,float2 uv,float shadow){
    float3 t,b;
    if(viewAxis.w>0 && tangentFrame(geom,tangent,world,uv,t,b)){
        float2 mapUV=.5+capRotate(uv-.5,capProjection.y);
        float2 xy=slopes(capNormal.Sample(capNormalSampler,mapUV*capNormalST.xy+capNormalST.zw),viewAxis.w)*capProjection.z;
        mapped=normalize(t*xy.x+b*xy.y+geom*sqrt(max(.001,1-dot(xy,xy))));
    }
    float3 n=normalize(lerp(geom,mapped,capMasking.z));
    float3 right=normalize(cross(float3(0,1,0),viewAxis.xyz));
    float3 up=cross(viewAxis.xyz,right);
    if(knitPattern.z>0){
        float2 pos=.5*float2(dot(n,right),dot(n,up));
        float2 rotated=.5+capRotate(pos,knitPattern.w);
        float3 reflection=capMap.Sample(capSampler,rotated*capST.xy+capST.zw).rgb;
        // On layered hosiery use the capture as illumination. Its baked
        // environment hue is independent of both the yarn and the cap dye.
        // The forward shader adds the capture in material color space.
        // Only the common component is neutral in the baked environment.
        float energy=min(reflection.r,min(reflection.g,reflection.b));
        return lit+energy*capTint.rgb*cap.x;
    }
    // Center the view-space capture on each pixel's eye ray. The
    // orthographic control blends back to the uncorrected view normal.
    float3 eye=normalize(camera.xyz-world);
    float2 pos=float2(dot(n,right),dot(n,up));
    float2 ray=float2(dot(eye,right),dot(eye,up));
    float factor=(dot(eye,n)-dot(n,viewAxis.xyz))/max(.001,1-dot(eye,viewAxis.xyz));
    pos-=ray*factor*(1-capProjection.w);
    float2 st=.5+capRotate(.5*pos/(1-2*cap.z),capProjection.x);
    float3 sampleColor=capMap.SampleLevel(capSampler,st*capST.xy+capST.zw,cap.w).rgb*capTint.rgb;
    float mask=capMask.Sample(capMaskSampler,uv*capMaskST.xy+capMaskST.zw).g;
    mask=saturate(lerp(mask,1-mask,capMasking.y)+capMasking.x);
    float attenuation=shadow*capShadow.x*(1-capShadow.y);
    sampleColor=lerp(sampleColor,lit*(1-cap.y),attenuation);
    float3 multiplied=lit*lerp(1,sampleColor,mask*(1-attenuation));
    float3 added=lit+sampleColor*mask;
    // Incidence is encoded by the capture coordinates and the separate
    // rim mask. Don't apply another Fresnel term to the whole layer.
    return lerp(lit,lerp(multiplied,added,cap.y),cap.x);
}
// The eye atlas mixes multiply and vivid light. The gradient selects
// between the two dyes independently of the blend slider.
float3 irisColor(float3 paint,float3 tint){
    float3 burn=1-(1-tint)/max(2*paint,.00001);
    float3 dodge=tint/max(2*(1-paint),.00001);
    float3 vivid=saturate(lerp(burn,dodge,step(.5,paint)));
    return lerp(tint*paint,vivid,gradient.x)*saturate(64*paint.r);
}
bool facePaint(int kind){
    return kind==1 || (kind>=4 && kind<=7) || kind==9 || kind==10 || kind==12 || kind==13;
}
// Serialized ambient colors are display values. Convolve irradiance in
// linear space, then convert back for the gamma-space material.
static const float3 skyColor=float3(.318,.340,.389);
static const float3 groundColor=float3(.0705,.0645,.0525);
// The three-band environment is constant + y + abs(y). Project
// abs(y) through SH2 and convolve with the clamped cosine.
float3 irradiance(float y){
    float3 sky=linearColor(skyColor),ground=linearColor(groundColor);
    float3 horizon=linearColor(float3(.171,.188,.199));
    float even=.5+.625*(3*y*y-1)*.5*.25;
    return displayColor(1.5*(horizon+(sky-ground)*y/3+(.5*(sky+ground)-horizon)*even));
}
// Approximation for an unavailable live reflection cube. The daytime
// gradient gives the angular brightness, while the ambient bands give
// the tint of the lower and upper hemispheres.
float3 studioReflection(float y,float perceptual){
    // Cosine-weighted moments of GGX reflection about the mirror ray.
    // For mip i invert 6*p*(1.7-.7*p)=i, alpha=p^2. Integrate P_l(t)
    // against t / (1 + (alpha^2-1)*(1+t)/2)^2 for 0<t<1, normalize
    // by its integral. The sharpest level has unit response in all bands.
    static const float4 moments[7]={
        float4(1,1,1,1),
        float4(0.9985863,0.9959228,0.992246,0.9877617),
        float4(0.9846044,0.9568846,0.9211963,0.8811808),
        float4(0.9439554,0.8492535,0.7394831,0.632228),
        float4(0.8717506,0.6725523,0.4744416,0.320309),
        float4(0.7752857,0.4601451,0.2067311,0.0755593),
        float4(0.6666667,0.25,0,-0.0416667)};
    float mip=perceptual*(1.7-.7*perceptual)*6;
    int level=min((int)mip,5);
    float4 bands=lerp(moments[level],moments[level+1],mip-level);
    // Project the sky material's smoothstep(-.5,1,y) into zonal bands.
    float yy=y*y;
    float4 p=float4(y,(3*yy-1)*.5,(5*yy-3)*y*.5,(35*yy*yy-30*yy+3)*.125);
    float blend=saturate(.375+dot(bands*p,float4(.61875,.1875,-.13828125,-.06591797)));
    float3 sky=lerp(1,float3(.36321,.73926,1),blend);
    float levelY=dot(sky,float3(.299,.587,.114));
    return levelY*lerp(groundColor/groundColor.r,skyColor/skyColor.b,blend);
}
// The single-sided IBL material has its own parameter layout. It reads
// one tint, the main map's continuous coverage, independent primary and
// detail normals, and height/occlusion from A/G. Its standard lighting
// operates on display values. Use a diffuse sky and a broad studio key as
// the environment in this viewer, which has no scene reflection probes.
float4 iblSurface(float3 n,float4 tangent,float3 world,float2 uv,float4 base,float3 eye){
    float alpha=properties.y*base.a;
    clip(alpha-.003);
    float3 albedo=color.rgb*base.rgb;
    float3 t,b;
    float ao=1;
    float variance=0;
    float3 local=float3(0,0,1);
    if(tangentFrame(n,tangent,world,uv,t,b)){
        // Both the primary normal and occlusion share the displaced main UV.
        float2 st=uv*texST.xy+texST.zw;
        if(channels.z>0){
            float height=detailMap.Sample(detailSampler,uv*detailST.xy+detailST.zw).a;
            float2 slope=float2(dot(t,eye),dot(b,eye))/(saturate(dot(n,eye))+.42);
            float2 offset=(height-.5)*depthOrigin.z*slope;
            st+=offset;
            ao=1-detailMap.Sample(detailSampler,st).g*depthOrigin.w;
        }
        float2 primary=0,fine=0;
        if(channels.x>0)primary=slopes(normalMap.Sample(normalSampler,st),channels.x)*style.z;
        if(channels.y>0){
            float4 weave=normal2Map.Sample(normal2Sampler,uv*normal2ST.xy+normal2ST.zw);
            fine=slopes(weave,2)*finish.y;
            // Filtered R/B hold E[x²] and E[y²]. Unresolved threads widen
            // the specular lobe instead of turning into a smooth mirror.
            if(channels.y==4)variance=max(0,(weave.r+weave.b)*finish.y*finish.y-dot(fine,fine));
        }
        float z=sqrt(saturate(1-dot(primary,primary))*saturate(1-dot(fine,fine)));
        float2 slope=primary+fine;
        if(dot(slope,slope)+z*z>1e-12)local=normalize(float3(slope,z));
        float3 perturbed=t*slope.x+b*slope.y+n*z;
        if(dot(perturbed,perturbed)>1e-12)n=normalize(perturbed);
    }
    if(skinAndView.w==1)return float4(albedo,alpha);
    if(skinAndView.w==2)return float4(.5+.5*n,alpha);
    if(skinAndView.w==3)return float4(ao.xxx,alpha);
    float3 key=float3(0,.64278761,.76604444);
    float3 h=normalize(key+eye);
    float nl=saturate(dot(n,key)),nh=saturate(dot(n,h));
    float nv=saturate(abs(dot(n,eye))),lh=saturate(dot(key,h));
    float metallic=style.y,smoothness=properties.z;
    float perceptual=1-smoothness;
    float rough=perceptual*perceptual;
    float a2=min(1,rough*rough+variance);
    rough=sqrt(a2);
    perceptual=sqrt(rough);
    float d=nh*nh*(a2-1)+1;
    float distribution=a2/(d*d+1e-7);
    float visibility=.5/(lerp(2*nl*nv,nl+nv,rough)+.00001);
    // The gamma variant of the standard BRDF evaluates Fresnel for both
    // the light and probe. Grazing reflections are not tinted by the dye.
    float3 f0=lerp(.220916,albedo,metallic);
    float3 reflectance=lerp(f0,1,pow(1-lh,5));
    float diffuseWeight=.779084*(1-metallic);
    float3 diffuse=albedo*diffuseWeight;
    float scatter=2*lh*lh*perceptual-.5;
    float fd=(1+scatter*pow(1-nl,5))*(1+scatter*pow(1-nv,5));
    float3 direct=nl*(diffuse*fd+reflectance*sqrt(max(.0001,distribution*visibility)));
    float grazing=saturate(smoothness+1-diffuseWeight);
    float3 indirectSpec=lerp(f0,grazing,pow(1-nv,5))*(1-.28*rough*perceptual);
    float3 reflection=studioReflection(reflect(-eye,n).y,perceptual)*.7;
    // Diffuse irradiance uses the first two SH orders per pixel.
    float3 ambient=irradiance(n.y);
    float3 lit=direct+ao*(diffuse*ambient+indirectSpec*reflection);
    float edge=finish.x>0?pow(1-saturate(dot(n,eye)),10*finish.x):1;
    lit+=5*properties.w*secondary.rgb*irradiance(local.y)*edge;
    lit*=camera.w;
    return float4(clamp(lit,0,65504),alpha);
}
// The native shadow hue has unit value and half the saturation of
// the tinted surface. Overlay it on the scene's ambient shadow color.
float3 ambientShadow(float3 tinted){
    float peak=max(tinted.x,max(tinted.y,tinted.z));
    float3 hue=peak>0?.45*(1+tinted/peak):.9;
    float ambient=1-rampControl.z*(1-128.0/255.0);
    return lerp(2*ambient*hue,1-2*(1-ambient)*(1-hue),step(.5,hue));
}
float sceneLight(float light){
    return sceneRamp.SampleLevel(sceneSampler,float2(light,.5),0).r;
}
// hair_main_sun uses the lower of the diffuse and view ramps.
// Detail G extends the shadow and excludes the same area from the light.
float3 strandTone(float3 albedo,float nl,float nv,float detail){
    float extend=rampControl.y;
    float diffuse=saturate(nl);
    float clear=1-detail;
    float masked=diffuse*max(max(.0001,clear*clear),1-extend)*(1-.5*detail);
    float light=sceneLight(lerp(diffuse,masked,extend));
    if(channels.w>0)light=min(light,rampMap.SampleLevel(sceneSampler,nv.xx,0).r);
    float3 shadow=shadowTint.a>0?shadowTint.rgb:ambientShadow(albedo);
    return lerp(shadow,1,saturate(light)*clear);
}
// main_opaque uses the scene ramp for diffuse light and AnotherRamp
// for the half vector. The line/detail selector is not an emissive mask.
float3 clothTone(float3 albedo,float light,float nh,float2 lines,float2 detail){
    float select=lerp(lines.r,detail.r,saturate(channels.z));
    float diffuse=sceneLight(light);
    float sheen=channels.w>0?rampMap.SampleLevel(sceneSampler,abs(nh)*rampST.xy+rampST.zw,0).r:1;
    float lit=lerp(diffuse,sheen,select)*(1-1.2*rampControl.y*max(lines.g,detail.g));
    float3 shadow=ambientShadow(albedo*(shadowTint.a>0?shadowTint.rgb:1));
    shadow*=1-min(select,channels.w>0?channels.w-1:0);
    if(clothControl.x>0){
        // ShadowColor supplies a hue above. Applying its RGB again as
        // occlusion would turn a yellow panel brown, or erase it entirely
        // when the prefab stores black. Use one diffuse term for relief.
        float coverage=saturate(lit);
        float3 tone=lerp(shadow,1,coverage);
        // Half-Lambert fill keeps folds readable on the flat part of
        // the ramp. A shader swap can specify its own shadow level.
        float3 fill=clothShadow.a>0?linearColor(clothShadow.rgb):.5;
        float3 irradiance=lerp(fill,1,coverage*saturate(light));
        return displayColor(linearColor(tone)*irradiance);
    }
    return lerp(shadow,1,lit);
}
float2 irisUV(float2 uv,float2 offset){
    float s,c;
    sincos(irisControl.z,s,c);
    float2 centered=uv*texST.xy+texST.zw+irisControl.xy+offset-.5;
    return mul(float2x2(c,s,-s,c),centered)+.5;
}
// main_skin overlays use UV1. The inner disk keeps its texels at
// the original scale while the outer falloff follows the size slider.
float3 bodyOverlay(float3 base,float3 layer){
    float2 st=layer.xy;
    float weight=saturate((length(st-.5)-.06)/.06);
    float2 scaled=.5+(st-.5)*(2-1.4*glintOffset.x);
    float2 coord=lerp(st,scaled,weight)*layer.z;
    float4 paint=upperMap.Sample(upperSampler,saturate(coord));
    float3 dye=paint.r*(upperTint.rgb+.33*paint.g*glintOffset.y);
    return lerp(base,dye,paint.a*upperTint.a);
}
// Pattern alpha selects a printing mode, independently of garment opacity.
// Low alpha is full-color artwork, middle values tint the texel, and an
// opaque grayscale pattern interpolates between the ink and the base dye.
float3 printDye(float3 dye,float4 ink,float4 sampleColor,float coverage){
    if(coverage<=.5)return dye;
    if(sampleColor.a<=.25)return lerp(dye,sampleColor.rgb,ink.a);
    float intensity=dot(sampleColor.rgb,1.0/3.0);
    float3 gray=lerp(ink.rgb,dye,max(1-ink.a,intensity));
    float weight=max(1-ink.a,saturate(3*sampleColor.a-2));
    return lerp(sampleColor.rgb*ink.rgb,gray,weight);
}
float2 printUV(float2 uv,int k){
    float2 q=uv*printST[k].xy+printST[k].zw;
    float s,c;
    sincos(printAngle[k],s,c);
    return .5+float2(c*q.x+s*q.y,c*q.y-s*q.x);
}
// Skin-backed hosiery transmits light through the weave. Project the
// linear-light mix onto the display-space blend segment to derive a
// single coverage for the GPU. The real backdrop still supplies its own
// color, so no skin gets painted into a gap or onto another garment.
float weaveCoverage(float3 dye,float alpha){
    if(alpha>=.999)return alpha;
    float3 base=saturate(skinAndView.rgb);
    float3 diff=dye-base;
    float len2=dot(diff,diff);
    if(len2<1e-6)return alpha;
    float3 mix=displayColor(lerp(linearColor(base),linearColor(dye),alpha));
    return saturate(dot(mix-base,diff)/len2);
}
float4 shadePixel(float3 normal,float2 uv,float3 bodyLayer,float3 world,float4 tangent,float2 centerUV){
    int kind=(int)color.w;
    float2 baseUV=kind==6?irisUV(uv,0):uv*texST.xy+texST.zw;
    float2 maskUV=uv*maskST.xy+maskST.zw;
    if(kind!=6 && any(texST!=float4(1,1,0,0)))baseUV=frac(baseUV);
    if(any(maskST!=float4(1,1,0,0)))maskUV=frac(maskUV);
    if(layerFlags.x>0){
        float2 st=uv;
        if(layerFlags.y>0)st.y=2*st.y-1;
        float2 cover=underMap.Sample(underSampler,st).rg;
        clip((layerFlags.z>0?cover.g:min(cover.r,cover.g))-.5);
    }
    // A centroid can jump between covered MSAA samples. Keep the fetch
    // on the triangle but take the footprint at fixed pixel centers,
    // before any repeat wrap, so a fabric edge does not change mip.
    float4 t;
    if(kind==3 || kind==8)
        t=baseMap.SampleGrad(tex,baseUV,ddx(centerUV)*texST.xy,ddy(centerUV)*texST.xy);
    else t=baseMap.Sample(tex,baseUV);
    if(knitPattern.z>0){
        // The authored pattern and denier tint the yarn, while Maintex.a
        // alone defines the boundary of this additional material pass.
        if(layers.y<0)t=overMap.Sample(overSampler,uv);
        float alpha=t.a*properties.y;
        clip(alpha-.003);
        float3 geom=normalize(normal),eye=normalize(camera.xyz-world);
        float3 normalTex=materialNormal(geom,tangent,world,uv);
        float edge=1-saturate(abs(dot(normalTex,eye)));
        float density=pow(max(edge,.0001),max(knitSkin.a,.001));
        float mask=capMask.Sample(capMaskSampler,uv*capMaskST.xy+capMaskST.zw).r;
        mask*=capMasking.x;
        density+=(1-mask)*knitTint.a;
        float3 pattern=knitPattern.x*detailMap.Sample(detailSampler,uv*knitScale.x*detailST.xy+detailST.zw).rgb;
        pattern+=knitPattern.y*rampMap.Sample(rampSampler,uv*knitScale.yz*rampST.xy+rampST.zw).rgb;
        float3 cloth=lerp(knitSkin.rgb,knitTint.rgb,lerp(density,1,pattern));
        float3 albedo=cloth*t.rgb*color.rgb;
        if(layers.y>0){
            float4 artwork=overMap.Sample(overSampler,uv);
            albedo=lerp(albedo,artwork.rgb,artwork.a);
        }
        if(skinAndView.w==1)return float4(albedo,alpha);
        if(skinAndView.w==2)return float4(.5+.5*normalTex,alpha);
        if(skinAndView.w==3)return float4(mask.xxx,alpha);
        float nl=saturate(dot(normalTex,float3(0,.64278761,.76604444)));
        float3 lit=albedo+knitLight.rgb*knitLight.w*pow(nl,knitScale.w);
        lit+=knitRim.rgb*knitRim.w*pow(edge,finish.x);
        if(cap.x>0)lit=matcapLight(lit,geom,normalTex,tangent,world,uv,0);
        return float4(clamp(lit*camera.w,0,65504),alpha);
    }
    if(style.x==3){
        float4 overlay=overMap.Sample(overSampler,uv);
        if(layers.y<0)t=overlay;
        else if(layers.y>0)t.rgb=lerp(t.rgb,overlay.rgb,overlay.a);
        return iblSurface(normalize(normal),tangent,world,uv,t,normalize(camera.xyz-world));
    }
    // Studio uses display-space RGB for its main map and the card replacement.
    float4 m=maskMap.Sample(maskSampler,maskUV);
    bool blendAlpha=style.x==2;
    bool opaque=style.x==4;
    float alpha=properties.y;
    if(blendAlpha){
        // UTS limits final coverage. Subtracting from every texel instead
        // erodes partially transparent lace and antialiased borders.
        alpha*=capShadow.z>0?saturate(min(t.a,1+capTint.a)):t.a;
        clip(alpha-.003);
    }
    float3 albedo=color.rgb;
    bool skin=kind<=1 || kind==13;
    if(skin && style.w)albedo*=t.rgb;
    // Eye overlays are combined into the eye texture before the material
    // applies gaze, rotation and scale. They can extend its alpha boundary.
    float2 layerUV=kind==6?baseUV:uv;
    float4 under=underMap.Sample(underSampler,layerUV);
    float4 over=overMap.Sample(overSampler,layerUV);
    bool fabric=kind==3 || kind==8;
    if(kind==2 || fabric){
        if(layers.x>0 && !layerFlags.x)clip(under.r-properties.x);
    }else if(kind!=6)albedo=lerp(albedo,under.rgb,layers.x*under.a);
    float3 n=normalize(normal),eye=normalize(camera.xyz-world);
    float4 detail=0;
    if(channels.z>0 || layerFlags.w==2 || rampControl.x==2)detail=detailMap.Sample(detailSampler,uv*detailST.xy+detailST.zw);
    float3 mapped=materialNormal(n,tangent,world,uv);
    n=normalize(lerp(n,mapped,capMasking.w));
    float facing=saturate(abs(dot(n,eye)));
    if(layers.z>0){
        float edge=pow(1-facing,3);
        float highlight=pow(saturate(dot(n,normalize(float3(-.42,.3,.91)))),32);
        return float4(lerp(float3(.70,.82,.91),saturate(color.rgb),.16)+highlight*.24,
                      .065+edge*.22+highlight*.14);
    }
    // Directional Chara at the default scene rotation faces down 40
    // degrees in the source rig's world frame.
    float3 key=float3(0,.64278761,.76604444);
    // UTS mixes two unit directions before half-Lambert shading.
    // The shorter vector at intermediate blends is intentional.
    key=lerp(key,utsLight.xyz,utsLight.w);
    bool strand=kind==2 || style.x==1 || depthOrigin.y>0;
    bool paintedStrand=strand && style.w>0;
    float light=dot(n,key);
    float shade=smoothstep(-.1,.02,light);
    float3 tone=1;
    if(kind==0){
        // Full tops enable both alpha controls. A half top disables
        // only the first control, retaining G over the covered region.
        if(trim.w>0)clip((trim.w==2?m.g:min(m.r,m.g))-.5);
        if(upperTint.a>0 && bodyLayer.z>0)albedo=bodyOverlay(albedo,bodyLayer);
        tone=lerp(ambientShadow(albedo),1,sceneLight(light));
    }else if(kind==1 || kind==13){
        if(!style.w)albedo*=lerp(1,t.rgb,.65);
        // Keep the card's lip atlas and actual mouth opening. Using
        // triangle derivatives here paints a faceted band over both.
        if(kind==1 && trim.w>0)albedo=lerp(albedo,trim.rgb,m.a);
        tone=lerp(ambientShadow(albedo),1,sceneLight(light));
    }else if(strand){
        if(trim.w>0){
            if(!blendAlpha && !opaque)clip(m.a-.38);
            // Hair masks put the root in G and the ends in B. R is often
            // 1 across the entire strand and is not an additional dye.
            if(!style.w){
                albedo=lerp(albedo,secondary.rgb,m.g);
                albedo=lerp(albedo,trim.rgb,m.b);
            }
        }
        if(secondary.w>0){
            if(!blendAlpha && !opaque)clip(t.a-properties.x);
            albedo*=t.rgb;
        }
        tone=strandTone(albedo,light,dot(n,eye),detail.g);
        float3 axis=normalize(eye+float3(-.18,.62,0));
        float band=pow(saturate(1-abs(dot(n,float3(0,1,0))-axis.y)),14);
        float gloss=band*smoothstep(.2,.9,facing)*smoothstep(.05,.75,light);
        if(!skinAndView.w && !paintedStrand)albedo+=float3(.92,.92,1)*lerp(.19,.048,style.w)*gloss;
    }else if(fabric || kind==11){
        if(kind==3 && layers.y<0){
            clip(over.a-properties.x);
            albedo=over.rgb;
        }else{
            // The native opaque pass still cuts out MainTex alpha at .5.
            // Unrelated opaque shaders may use alpha for other data.
            if(rampControl.x>0 && !blendAlpha)clip(t.a-.5);
            else if(!blendAlpha && !opaque)clip(t.a-properties.x);
            if(layerFlags.w>0){
                float3 dye=lerp(lerp(lerp(1,color.rgb,m.r),secondary.rgb,m.g),trim.rgb,m.b);
                float pattern=capMask.Sample(capMaskSampler,uv*capMaskST.xy+capMaskST.zw).r;
                float level=max(min(pattern,detail.r),.5*(1-detail.r));
                albedo=lerp(2*dye*level,1-2*(1-dye)*(1-level),step(.5,dye));
            }else if(capShadow.z>0 || (kind==3 && trim.w>0)){
                // Garment masks encode ordered layers. Yellow selects the
                // second dye over the first, even on a solid panel.
                float3 a=color.rgb,b=secondary.rgb,c=trim.rgb;
                if(printInk[0].a>0)a=printDye(a,printInk[0],upperMap.Sample(upperSampler,printUV(uv,0)),m.a);
                if(printInk[1].a>0)b=printDye(b,printInk[1],lowerMap.Sample(lowerSampler,printUV(uv,1)),m.a);
                if(printInk[2].a>0)c=printDye(c,printInk[2],firstMap.Sample(firstSampler,printUV(uv,2)),m.a);
                albedo=trim.w>0?lerp(lerp(lerp(1,a,m.r),b,m.g),c,m.b):1;
            }else if(trim.w>0)albedo=lerp(1,color.rgb,m.r)*lerp(1,secondary.rgb,m.g)*lerp(1,trim.rgb,m.b);
            albedo*=t.rgb;
        }
        // Clothes derive a shadow hue from tinted albedo. The scene
        // ambient term controls its intensity, even for a black tint.
        float3 tint=shadowTint.a>0?shadowTint.rgb:1;
        tone=lerp(ambientShadow(fabric?albedo*tint:albedo),1,sceneLight(light));
    }else if(kind==10 || kind==12){
        if(kind==10 && !blendAlpha)clip(t.a-properties.x);
        albedo*=t.rgb;
        tone=1;
    }else if(kind==9){
        if(blendAlpha)albedo*=t.rgb;
        else clip(t.a-properties.x);
        tone=1;
    }else if(kind==4 || kind==7){
        if(!blendAlpha){alpha*=t.a;clip(alpha-.003);}
        albedo*=max(t.rgb,.08);
        tone=1;
    }else if(kind==6){
        float2 q=baseUV-.5;
        clip(.5-max(abs(q.x),abs(q.y)));
        float below=saturate(layers.x)*under.a;
        float above=saturate(layers.y)*over.a;
        // The overlay blit stores straight color and the maximum alpha
        // of the two layers. It does not unpremultiply the iris twice.
        alpha*=max(t.a,max(below,above));
        // Mode 2 carries coverage-weighted RGB through the mip chain.
        float3 paint=layers.x>1?t.rgb*(1-below)+under.rgb:lerp(t.rgb,under.rgb,below);
        if(trim.w>0){
            float2 mask=saturate(.5+(q+float2(0,gradient.y))*gradient.z);
            float dye=maskMap.Sample(maskSampler,mask).r;
            albedo=lerp(albedo,secondary.rgb,dye);
        }
        float3 iris=irisColor(paint,albedo);
        albedo=layers.y>1?iris*(1-above)+over.rgb:lerp(iris,over.rgb,above);
        tone=1;
    }else if(kind==5){
        alpha*=t.a;
        if(secondary.w>0)albedo=lerp(secondary.rgb,albedo,t.r);
        tone=1;
    }
    if(channels.w>0 && !rampControl.x && !strand){
        float2 rampUV=float2(saturate(.5*light+2-channels.w),.5);
        float3 ramp=rampMap.Sample(rampSampler,rampUV*rampST.xy+rampST.zw).rgb;
        float3 tint=fabric && shadowTint.a>0?shadowTint.rgb:1;
        tone=lerp(ambientShadow(albedo*tint),1,ramp);
    }
    if(!capShadow.z && (shade1.a>0 || shade2.a>0)){
        float l=saturate(.5+.5*light);
        float3 mid=shade1.a>0?shade1.rgb:1;
        float3 dark=shade2.a>0?shade2.rgb:mid;
        float3 shadow=lerp(dark,mid,smoothstep(steps.z-steps.w,steps.z,l));
        tone=lerp(shadow,1,smoothstep(steps.x-steps.y,steps.x,l));
    }
    // The face shader has a material shadow color. Its white setting is
    // neutral, including on painted eyelids. Do not multiply a second
    // default pink shadow into it, or discard an explicit ramp.
    if(!strand && !fabric && shadowTint.a>0){
        if(!channels.w && !shade1.a && !shade2.a)tone=1;
        tone*=lerp(shadowTint.rgb,1,facePaint(kind)?sceneLight(light):shade);
    }
    float2 lines=0;
    float nh=dot(n,normalize(key+eye));
    if(rampControl.w>0)lines=capMask.Sample(capMaskSampler,uv*capMaskST.xy+capMaskST.zw).rg;
    if(rampControl.x>0)tone=clothTone(albedo,light,nh,lines,detail.rg);
    if(clothShadow.a>0 && !clothControl.x)
        tone*=lerp(clothShadow.rgb,1,sceneLight(light));
    // Detail red selects highlights. In skin atlases it marks the bridge of
    // the nose and cheek glints, not a dye or a dark decal.
    float glint=strand || layerFlags.w>0 || rampControl.x>0?0:saturate(detail.r*channels.z);
    if(kind!=6)albedo=lerp(albedo,over.rgb,saturate(layers.y)*over.a);
    if(kind==6){
        // The two highlight layers share a single maximum-coverage pass.
        // Mask each source's intensity before taking the RGB maximum.
        // Otherwise a transparent pixel from one atlas can tint the other.
        float4 top=0,bottom=0;
        if(upperTint.a>0){
            float2 p=irisUV(uv,glintOffset.xy);
            float4 h=upperMap.Sample(upperSampler,saturate(p));
            top=float4(h.a*h.r*upperTint.rgb,h.a*upperTint.a);
        }
        if(lowerTint.a>0){
            float2 p=irisUV(uv,glintOffset.zw);
            float4 h=lowerMap.Sample(lowerSampler,saturate(p));
            bottom=float4(h.a*h.r*lowerTint.rgb,h.a*lowerTint.a);
        }
        float4 highlight=max(top,bottom);
        albedo=lerp(albedo,highlight.rgb,highlight.a);
        alpha=max(alpha,highlight.a*properties.y);
        clip(alpha-.003);
    }
    if(skinAndView.w==1)return float4(saturate(albedo),alpha);
    if(skinAndView.w==2)return float4(.5+.5*n,alpha);
    if(skinAndView.w==3)return float4(trim.w>0?m.rgb:.2,alpha);
    // Keep authored dyes in the same color space through the light pass.
    // The camera applies its color response once, after transparency.
    float3 rim=0;
    if(capShadow.z>0){
        // Rim strength belongs to this pass, independent of the MatCap
        // normal and the ordinary fabric highlight.
        float3 geom=normalize(normal);
        float incidence=saturate(dot(lerp(geom,mapped,utsEdge.z),eye));
        float signal=pow(1-incidence,exp2(3*(1-utsEdge.x)));
        float mask=(signal-utsEdge.y)/max(1-utsEdge.y,.0001);
        mask=saturate(lerp(mask,step(utsEdge.y,signal),utsEdge.w));
        float directional=saturate(mask+.5*dot(geom,key)-.5-utsDirection.y);
        rim=utsRim.rgb*utsRim.w*lerp(mask,directional,utsDirection.x);
    }else if(strand || fabric){
        rim=properties.w*float3(.92,.82,1)*pow(1-facing,finish.x)*(.5+.5*shade);
    }else if(skin){
        rim=properties.w*specular.rgb*(1-facing);
    }
    float spec=properties.z*pow(saturate(dot(n,normalize(eye+key))),32)*.22;
    spec+=glint*(skin?.105:.22)*smoothstep(-.15,.45,light)*(.35+.65*facing);
    spec+=specular.w*pow(saturate(dot(n,normalize(eye+key))),24)*.18;
    if(clothControl.x>0){
        // On generated clothes the red channel is a relief mask. Offset
        // its highlight in tangent space without shifting the printed dye.
        float relief=detail.r;
        float3 axis,bitangent;
        if(rampControl.x==2 && clothControl.w<1 && tangentFrame(normalize(normal),tangent,world,uv,axis,bitangent)){
            float2 offset=float2(dot(eye,axis),dot(eye,bitangent))*(clothControl.w-1)*.8;
            relief=detailMap.Sample(detailSampler,(uv+offset)*detailST.xy+detailST.zw).r;
        }
        float power=specular.w;
        float highlight=power*clothControl.z*pow(saturate(nh),max(1,256*power));
        spec=highlight*(1-detail.r)+(1-clothLight.x)*min(power,relief*relief);
        float edge=min(.6,pow(1-facing,1+9*finish.x))*properties.w;
        rim=specular.rgb*edge*(1-detail.g)*saturate(1-detail.b/.36);
    }
    float3 lit=albedo*tone;
    if(capShadow.z>0){
        // Map reuse is continuous and happens before tint. Missing shade
        // maps default to white. The two feather intervals are nested.
        float3 first=firstMap.Sample(firstSampler,uv*firstST.xy+firstST.zw).rgb;
        float3 second=secondMap.Sample(secondSampler,uv*secondST.xy+secondST.zw).rgb;
        first=lerp(first,t.rgb,utsDirection.z);
        second=lerp(second,first,utsDirection.w);
        float halfLambert=saturate(.5+.5*light);
        float2 amount=saturate((steps.xz-halfLambert)/max(steps.yw,.001));
        float3 mid=first*shade1.rgb;
        lit=lerp(lerp(albedo,mid,amount.x),lerp(mid,second*shade2.rgb,amount.y),amount.x);
    }
    lit+=spec*specular.rgb;
    if(cap.x>0){
        float shadow=saturate((steps.x-(.5+.5*light))/max(.001,steps.y));
        lit=matcapLight(lit,normalize(normal),mapped,tangent,world,uv,shadow);
    }
    // Both UTS blend branches preserve the rim outside the multiply.
    lit=capShadow.z>0?saturate(lit+rim):lit+rim;
    // Seam coverage is distinct from the selector for the second ramp.
    // Keep the ink in the garment's hue, including on pale fabrics.
    if(clothControl.x>0){
        float seam=lerp(lines.g,detail.b,clothControl.y);
        lit=lerp(.5*albedo,lit,pow(clothControl.x,seam));
    }
    lit*=camera.w;
    // main_item_emission gates both stages by the saved power.
    // R selects the lit area and G excludes it, including neutral decals.
    float emission=finish.w;
    if(layerFlags.w>0)emission=3*emission*emission*detail.r*(1-detail.g);
    lit+=albedo*emission;
    if(clothLight.z>0)alpha=weaveCoverage(saturate(lit),alpha);
    return float4(clamp(lit,0,65504),alpha);
}

struct Shaded {
    float4 color:SV_Target0;
    float4 guide:SV_Target1;
};
// Thin, nearly edge-on triangles can cover an MSAA sample without
// covering its pixel center. Extrapolating there corrupts the depth
// guide and can sample beyond either side of a narrow material seam.
Shaded main(float4 position:SV_Position,centroid float3 normal:TEXCOORD0,centroid float2 uv:TEXCOORD1,
            centroid float3 bodyLayer:TEXCOORD2,centroid float3 world:TEXCOORD3,centroid float4 tangent:TEXCOORD4,
            float2 centerUV:TEXCOORD5,bool front:SV_IsFrontFace){
    Shaded o;
    if(color.w<0){
        if(!front)discard;
        o.color=o.guide=0;
        return o;
    }
    // Apply material culling in both halves of the split alpha pass.
    // Zero leaves ordinary two-sided cloth and accessories unchanged.
    if(capShadow.w==(front?1:2))discard;
    bool eyePaint=(color.w>=4 && color.w<=7) || color.w==10;
    if((knitPattern.z>0 || style.x==3 || eyePaint) && !front)discard;
    if(layers.w>0 && front)discard;
    o.color=shadePixel(normal,uv,bodyLayer,world,tangent,centerUV);
    if(layers.w>0){
        float alpha=layers.w-1;
        float3 paint=saturate(o.color.rgb);
        o.color.rgb=alpha<=.5?paint*alpha:1-(1-alpha)*(2-paint);
    }
    // Opaque texels of cutout/blended clothing occlude the character
    // and other layers. Submit the remaining coverage back-to-front.
    if(finish.z>0){
        clip(o.color.a-.999);
        o.color.a=1;
    }else if(finish.z<0 && o.color.a>=.999)discard;
    // Match alpha blending and MSAA coverage of the color attachment.
    // Reconstruct eye-space depth from the same world and camera vectors
    // on both backends. SV_Position.w can carry a different reciprocal
    // convention, which changes both contour width and contact offsets.
    // Store the signed distance from the focal plane. Absolute camera
    // distances lose millimeters in half floats, producing contour rings
    // on smooth faces when the screen-space sample step is smaller.
    // Carry the receiver's neutral shadow contribution through MSAA and
    // transparent layers. A bang can shade the collar while the painted
    // lash directly underneath it keeps the shadow specified by its author.
    float neutral=facePaint((int)color.w)?shadowTint.a*saturate(min(shadowTint.r,min(shadowTint.g,shadowTint.b))):0;
    float z=dot(world-camera.xyz,viewAxis.xyz);
    // The face and its painted parts already carry their own crease lines.
    // Keep their resolved fraction separate from total coverage in alpha.
    float facial=facePaint((int)color.w) || color.w==11;
    // Reserve the negative half for single-layer hosiery. A translucent
    // overlay attenuates it along with the underlying material.
    // finish.hlsl reads this alongside the color target. Relative depth
    // keeps precision near the actor in a half-float buffer. The third
    // channel selects fabric grading for negative values and otherwise
    // controls the directionality of the contact shadow.
    // Negative G carries the coverage of generated clothing. A separate
    // texture or a screen-space color key would lose translucent hems.
    o.guide=float4(z-depthOrigin.x,facial-clothLight.y,knitPattern.z<0?-1:neutral,o.color.a);
    return o;
}
