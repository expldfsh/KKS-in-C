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
Texture2D upperMap:register(t11,space2);
SamplerState upperSampler:register(s11,space2);
Texture2D lowerMap:register(t12,space2);
SamplerState lowerSampler:register(s12,space2);
cbuffer Material : register(b0,space3) {
    float4 color,secondary,trim;
    float4 camera,layers,texST,maskST,properties,style;
    float4 channels,normalST,normal2ST,detailST,rampST,shadowTint,irisControl,skinAndView;
    float4 specular,steps,shade1,shade2,finish;
    float4 gradient,glintOffset,upperTint,lowerTint;
    float4 depthOrigin;
    float4 cap,capMasking,capTint,viewAxis,capST,capMaskST,capNormalST;
    float4 knitSkin,knitTint,knitLight,knitRim,knitScale,knitPattern;
};
// Card exports can contain RGB tangent normals or an AG pair with a
// replicated green channel. Only RGB passes through the export gamma curve.
float3 linearColor(float3 encoded){
    return lerp(encoded/12.92,pow((encoded+.055)/1.055,2.4),step(.04045,encoded));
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
    float2 xy=0;
    if(channels.x>0)xy+=slopes(normalMap.Sample(normalSampler,uv*normalST.xy+normalST.zw),channels.x)*style.z;
    if(channels.y>0)xy+=slopes(normal2Map.Sample(normal2Sampler,uv*normal2ST.xy+normal2ST.zw),channels.y)*finish.y;
    float3 t,b;
    if(!tangentFrame(n,tangent,world,uv,t,b))return n;
    return normalize(t*xy.x+b*xy.y+n*sqrt(max(.04,1-dot(xy,xy))));
}
// MatCap is a camera-space sphere lookup. Its mask and optional normal
// use the mesh UVs, independent of the base normal's contribution.
float3 matcapLight(float3 lit,float3 geom,float3 mapped,float4 tangent,float3 world,float2 uv){
    float3 t,b;
    if(viewAxis.w>0 && tangentFrame(geom,tangent,world,uv,t,b)){
        float2 xy=slopes(capNormal.Sample(capNormalSampler,uv*capNormalST.xy+capNormalST.zw),viewAxis.w);
        mapped=normalize(t*xy.x+b*xy.y+geom*sqrt(max(.001,1-dot(xy,xy))));
    }
    float3 n=normalize(lerp(geom,mapped,capMasking.z));
    float3 right=normalize(cross(float3(0,1,0),viewAxis.xyz));
    float3 up=cross(viewAxis.xyz,right);
    float2 st=saturate(.5+.5*float2(dot(n,right),-dot(n,up))/(1-2*cap.z));
    float3 sampleColor=capMap.SampleLevel(capSampler,clamp(st*capST.xy+capST.zw,.001,.999),cap.w).rgb;
    if(knitPattern.z>0)sampleColor=linearColor(sampleColor);
    sampleColor*=capTint.rgb;
    float mask=capMask.Sample(capMaskSampler,uv*capMaskST.xy+capMaskST.zw).r;
    mask=knitPattern.z>0?1:saturate(lerp(mask,1-mask,capMasking.y)+capMasking.x);
    return lerp(lit,lerp(lit*sampleColor,lit+sampleColor,cap.y),mask*cap.x);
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
    if(tangentFrame(n,tangent,world,uv,t,b)){
        float2 st=uv*normalST.xy+normalST.zw;
        if(channels.z>0){
            float height=detailMap.Sample(detailSampler,uv*detailST.xy+detailST.zw).a;
            float2 slope=float2(dot(t,eye),dot(b,eye))/(saturate(dot(n,eye))+.42);
            float2 offset=(height-.5)*depthOrigin.z*slope;
            st+=offset;
            ao=1-detailMap.Sample(detailSampler,uv*texST.xy+texST.zw+offset).g*depthOrigin.w;
        }
        float2 primary=0,fine=0;
        if(channels.x>0)primary=slopes(normalMap.Sample(normalSampler,st),channels.x)*style.z;
        if(channels.y>0)fine=slopes(normal2Map.Sample(normal2Sampler,uv*normal2ST.xy+normal2ST.zw),channels.y)*finish.y;
        float z=sqrt(saturate(1-dot(primary,primary))*saturate(1-dot(fine,fine)));
        float2 slope=primary+fine;
        float3 perturbed=t*slope.x+b*slope.y+n*z;
        if(dot(perturbed,perturbed)>1e-12)n=normalize(perturbed);
    }
    if(skinAndView.w==1)return float4(albedo,alpha);
    if(skinAndView.w==2)return float4(.5+.5*n,alpha);
    if(skinAndView.w==3)return float4(ao.xxx,alpha);
    float3 key=float3(0,.64278761,.76604444);
    float3 h=normalize(key+eye);
    float nl=saturate(dot(n,key)),nh=saturate(dot(n,h));
    float nv=saturate(dot(n,eye)),lh=saturate(dot(key,h));
    float metallic=style.y,smoothness=properties.z;
    float perceptual=1-smoothness;
    float rough=max(.04,perceptual*perceptual);
    float a2=rough*rough;
    float d=nh*nh*(a2-1)+1;
    float distribution=a2/max(.00001,d*d);
    float visibility=.5/max(.001,lerp(2*nl*nv,nl+nv,rough));
    float3 dielectric=displayColor(float3(.04,.04,.04));
    float3 f0=lerp(dielectric,albedo,metallic);
    float3 reflectance=lerp(f0,1,pow(1-lh,5));
    float3 diffuse=albedo*(1-dielectric)*(1-metallic);
    float3 direct=nl*(diffuse+reflectance*sqrt(max(0,distribution*visibility)));
    float sky=saturate(.5+.5*reflect(-eye,n).y);
    float3 indirect=diffuse*.55+f0*lerp(.18,.60,sky)*(1-.28*rough*perceptual);
    float3 lit=direct+ao*indirect;
    if(layers.w>0){
        // Thin dark yarn over skin gets a colored bounce from below.
        // Fade it out at solid trim and along grazing threads.
        float density=saturate(1-max(albedo.r,max(albedo.g,albedo.b)));
        float open=4*alpha*(1-alpha);
        float3 bounce=skinAndView.rgb*float3(1,.31,.52);
        float3 weave=direct+indirect*ao*nl;
        float3 transmitted=bounce*ao*nv*(.08+.32*nl)*open*open;
        lit=lerp(lit,weave*bounce+transmitted,density*alpha);
        // The skin behind a dense weave receives less incident light.
        // Attenuate the destination in the same source-over pass.
        float shade=density*pow(alpha,4)*(1-nl*.5)*(1-open*open*open);
        alpha=lerp(alpha,1,shade);
    }
    lit*=camera.w;
    return float4(saturate(lit),alpha);
}
float4 shadePixel(float3 normal,float2 uv,float3 bind,float3 world,float4 tangent){
    int kind=(int)color.w;
    if(kind==6){
        float s,c;
        sincos(irisControl.z,s,c);
        uv=mul(float2x2(c,-s,s,c),uv-.5)+.5;
    }
    float2 baseUV=uv*texST.xy+texST.zw;
    if(kind==6)baseUV+=irisControl.xy;
    float2 maskUV=uv*maskST.xy+maskST.zw;
    if(kind!=6 && any(texST!=float4(1,1,0,0)))baseUV=frac(baseUV);
    if(any(maskST!=float4(1,1,0,0)))maskUV=frac(maskUV);
    float4 t=baseMap.Sample(tex,baseUV);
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
        density+=(1-mask)*knitTint.a;
        float3 pattern=knitPattern.x*detailMap.Sample(detailSampler,uv*knitScale.x*detailST.xy+detailST.zw).rgb;
        pattern+=knitPattern.y*rampMap.Sample(rampSampler,uv*knitScale.yz*rampST.xy+rampST.zw).rgb;
        float3 cloth=lerp(knitSkin.rgb,knitTint.rgb,saturate(lerp(density,1,pattern)));
        // Exported textile color charts use the same transfer as the
        // garment underneath. Leave density, patterns and alpha linear.
        float3 albedo=cloth*(style.w>0?linearColor(t.rgb):t.rgb)*color.rgb;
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
        if(cap.x>0)lit=matcapLight(lit,geom,normalTex,tangent,world,uv);
        return float4(saturate(lit*camera.w),alpha);
    }
    if(style.x==3){
        float4 overlay=overMap.Sample(overSampler,uv);
        if(layers.y<0)t=overlay;
        else if(layers.y>0)t.rgb=lerp(t.rgb,overlay.rgb,overlay.a);
        return iblSurface(normalize(normal),tangent,world,uv,t,normalize(camera.xyz-world));
    }
    // Replacement color atlases arrive as sRGB PNG. Do not transfer
    // alpha, UV controls, normal channels or the numeric dye masks.
    // A head can use one painted atlas for both liner and skin. Sample
    // both in the same space instead of darkening the liner a second time.
    if(style.w>0 && (kind==2 || kind==3 || kind==8))
        t.rgb=linearColor(t.rgb);
    float4 m=maskMap.Sample(maskSampler,maskUV);
    bool blendAlpha=style.x==2;
    bool opaque=style.x==4;
    float alpha=properties.y;
    if(blendAlpha){
        alpha*=saturate(t.a+capTint.a);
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
    if(kind==2 || kind==3 || kind==8){
        if(layers.x>0)clip(under.r-properties.x);
    }else if(kind!=6)albedo=lerp(albedo,under.rgb,layers.x*under.a);
    float3 n=normalize(normal),eye=normalize(camera.xyz-world);
    float4 detail=0;
    if(channels.z>0)detail=detailMap.Sample(detailSampler,uv*detailST.xy+detailST.zw);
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
    bool strand=kind==2 || style.x==1 || depthOrigin.y>0;
    bool paintedStrand=strand && style.w>0;
    float light=dot(n,key);
    float shade=smoothstep(-.1,.02,light);
    float3 tone=lerp(float3(.72,.65,.83),float3(1,.98,1),shade);
    if(kind==0){
        // Body overlays and skin use the same UVs even without clothing.
        if(trim.w>0)clip((trim.w==2?m.g:m.r)-.5);
    }else if(kind==1 || kind==13){
        if(!style.w)albedo*=lerp(1,t.rgb,.65);
        // Shade the folded lip geometry in bind space. Card linework and
        // user overlays retain priority over the subtle seam.
        float3 normal0=cross(ddx(bind),ddy(bind));
        float crease=1-smoothstep(.35,.88,abs(normal0.z)/max(1e-12,length(normal0)));
        float lips=(1-smoothstep(.011,.016,abs(bind.x)))*
                   (1-smoothstep(.001,.0028,abs(bind.y-.0104)))*step(.083,bind.z);
        if(kind==1 && !style.w && !trim.w)albedo*=lerp(1,float3(.5,.31,.32),crease*lips);
        if(kind==1 && trim.w>0)albedo=lerp(albedo,trim.rgb,m.a);
        tone=lerp(float3(.93,.80,.85),1,smoothstep(-.6,.12,light));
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
        tone=lerp(float3(.66,.59,.78),1,smoothstep(-.05,.22,light));
        float3 axis=normalize(eye+float3(-.18,.62,0));
        float band=pow(saturate(1-abs(dot(n,float3(0,1,0))-axis.y)),14);
        float gloss=band*smoothstep(.2,.9,facing)*smoothstep(.05,.75,light);
        if(!skinAndView.w && !paintedStrand)albedo+=float3(.92,.92,1)*lerp(.19,.048,style.w)*gloss;
    }else if(kind==3 || kind==8 || kind==11){
        if(kind==3 && layers.y<0){
            clip(over.a-properties.x);
            albedo=over.rgb;
        }else{
            if(!blendAlpha && !opaque)clip(t.a-properties.x);
            if(trim.w>0)albedo=lerp(1,color.rgb,m.r)*lerp(1,secondary.rgb,m.g)*lerp(1,trim.rgb,m.b);
            albedo*=t.rgb;
        }
    }else if(kind==10 || kind==12){
        if(kind==10 && !blendAlpha)clip(t.a-properties.x);
        albedo*=t.rgb;
        tone=1;
    }else if(kind==9){
        if(blendAlpha)albedo*=t.rgb;
        else clip(t.a-properties.x);
        tone=1;
    }else if(kind==4 || kind==7){
        if(!blendAlpha)clip(t.a-properties.x);
        albedo*=max(t.rgb,.08);
        tone=1;
    }else if(kind==6){
        float2 q=baseUV-.5;
        clip(.5-max(abs(q.x),abs(q.y)));
        float below=saturate(layers.x)*under.a;
        float above=saturate(layers.y)*over.a;
        float coverage=lerp(lerp(t.a,1,below),1,above);
        clip(coverage-.45);
        float coverageBelow=lerp(t.a,1,below);
        float3 paint=lerp(t.rgb*t.a,under.rgb,below)/max(coverageBelow,.001);
        if(trim.w>0){
            float2 mask=saturate(.5+(q+float2(0,gradient.y))*gradient.z);
            float dye=maskMap.Sample(maskSampler,mask).r;
            albedo=lerp(albedo,secondary.rgb,dye);
        }
        float3 painted=lerp(irisColor(paint,albedo)*coverageBelow,over.rgb,above);
        albedo=painted/max(coverage,.001);
        tone=1;
    }else if(kind==5){
        if(secondary.w>0)albedo=lerp(secondary.rgb,albedo,t.r);
        tone=1;
    }
    if(channels.w>0){
        float2 rampUV=float2(saturate(.5*light+2-channels.w),.5);
        float3 ramp=rampMap.Sample(rampSampler,rampUV*rampST.xy+rampST.zw).rgb;
        tone=lerp(float3(.62,.55,.72),1,ramp);
    }
    if(shade1.a>0 || shade2.a>0){
        float l=saturate(.5+.5*light);
        float3 mid=shade1.a>0?shade1.rgb:1;
        float3 dark=shade2.a>0?shade2.rgb:mid;
        float3 shadow=lerp(dark,mid,smoothstep(steps.z-steps.w,steps.z,l));
        tone=lerp(shadow,1,smoothstep(steps.x-steps.y,steps.x,l));
    }
    // The face shader has a material shadow color. Its white setting is
    // neutral, including on painted eyelids. Do not multiply a second
    // default pink shadow into it, or discard an explicit ramp.
    bool tinted=facePaint(kind) && shadowTint.a>0;
    if(tinted && !channels.w && !shade1.a && !shade2.a)tone=1;
    if(shadowTint.a>0)tone*=lerp(shadowTint.rgb,1,shade);
    // Detail red selects highlights. In skin atlases it marks the bridge of
    // the nose and cheek glints, not a dye or a dark decal.
    float glint=saturate(detail.r*channels.z);
    if(kind!=6)albedo=lerp(albedo,over.rgb,saturate(layers.y)*over.a);
    if(kind==6){
        if(upperTint.a>0){
            float4 h=upperMap.Sample(upperSampler,baseUV+glintOffset.xy);
            albedo=lerp(albedo,h.rgb*upperTint.rgb,h.a*upperTint.a);
        }
        if(lowerTint.a>0){
            float4 h=lowerMap.Sample(lowerSampler,baseUV+glintOffset.zw);
            albedo=lerp(albedo,h.rgb*lowerTint.rgb,h.a*lowerTint.a);
        }
    }
    if(skinAndView.w==1)return float4(saturate(paintedStrand?displayColor(albedo):albedo),alpha);
    if(skinAndView.w==2)return float4(.5+.5*n,alpha);
    if(skinAndView.w==3)return float4(trim.w>0?m.rgb:.2,alpha);
    // A broad key, cool skylight and grazing fill keep unlit folds and
    // dark hair readable. Keep outlines and the painted eye layers separate.
    bool fabric=kind==3 || kind==8;
    float3 rim=0;
    if(paintedStrand){
        // The swapchain and exported PNGs expect display RGB. Convert
        // only painted strand lighting back from linear space. Applying
        // the garment fill to this pass would raise every dark hairline.
        albedo=displayColor(albedo*tone);
        tone=1;
        rim=properties.w*float3(.92,.82,1)*pow(1-facing,finish.x)*(.5+.5*shade);
    }else if(strand || fabric){
        float wrap=saturate(.45+.55*light);
        float3 ambient=lerp(float3(.045,.022,.078),float3(.10,.054,.118),wrap);
        float darkness=smoothstep(.03,.18,max(albedo.r,max(albedo.g,albedo.b)));
        float luma=dot(albedo,float3(.2126,.7152,.0722));
        albedo=lerp(luma.xxx,albedo,1.13);
        // Unpainted stock garments need more shading from the geometry.
        albedo*=style.w?lerp(.93,1.12,wrap):lerp(.73,1.04,wrap);
        albedo+=ambient*(1-saturate(luma))*lerp(.3,1,darkness);
        rim=properties.w*float3(.92,.82,1)*pow(1-facing,finish.x)*(.5+.5*shade);
    }else if(skin){
        if(!style.w)tone*=float3(1.025,.982,1.014);
        rim=properties.w*float3(1,.65,.65)*(1-facing);
    }else if((kind==5 || kind==6) && !tinted){
        tone*=lerp(float3(.76,.66,.74),float3(.99,.965,.98),smoothstep(-.25,.75,light));
    }
    float spec=properties.z*pow(saturate(dot(n,normalize(eye+key))),32)*.22;
    spec+=glint*(skin?.105:.22)*smoothstep(-.15,.45,light)*(.35+.65*facing);
    spec+=specular.w*pow(saturate(dot(n,normalize(eye+key))),24)*.18;
    float3 lit=albedo*tone+rim+spec*specular.rgb;
    if(cap.x>0)lit=matcapLight(lit,normalize(normal),mapped,tangent,world,uv);
    lit*=camera.w;
    if((strand || fabric) && !style.w){
        float3 highlight=max(0,lit-.82);
        lit=min(lit,.82)+highlight/(1+highlight*4.2);
    }
    // Painted item emission follows the dyed albedo, independent of the
    // key light. It never makes transparent texels cover the face.
    lit+=albedo*finish.w;
    return float4(saturate(lit),alpha);
}

struct Shaded {
    float4 color:SV_Target0;
    float4 guide:SV_Target1;
};
Shaded main(float4 position:SV_Position,float3 normal:TEXCOORD0,float2 uv:TEXCOORD1,
            float3 bind:TEXCOORD2,float3 world:TEXCOORD3,float4 tangent:TEXCOORD4,
            bool front:SV_IsFrontFace){
    if(style.x==3 && !front)discard;
    Shaded o;
    o.color=shadePixel(normal,uv,bind,world,tangent);
    // Opaque texels of cutout/blended clothing occlude the character
    // and other layers. Submit the remaining coverage back-to-front.
    if(finish.z>0){
        clip(o.color.a-.999);
        o.color.a=1;
    }else if(finish.z<0 && o.color.a>=.999)discard;
    // Match alpha blending and MSAA coverage of the color attachment.
    // PS position.w is reciprocal clip W, giving view-space distance.
    // Store the signed distance from the focal plane. Absolute camera
    // distances lose millimeters in half floats, producing contour rings
    // on smooth faces when the screen-space sample step is smaller.
    // Carry the receiver's neutral shadow contribution through MSAA and
    // transparent layers. A bang can shade the collar while the painted
    // lash directly underneath it keeps the shadow specified by its author.
    float neutral=facePaint((int)color.w)?shadowTint.a*saturate(min(shadowTint.r,min(shadowTint.g,shadowTint.b))):0;
    o.guide=float4(rcp(position.w)-depthOrigin.x,1,neutral,o.color.a);
    return o;
}
