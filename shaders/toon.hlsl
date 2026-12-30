Texture2D baseMap:register(t0,space2);
SamplerState tex:register(s0,space2);
Texture2D maskMap:register(t1,space2);
SamplerState maskSampler:register(s1,space2);
Texture2D underMap:register(t2,space2);
SamplerState underSampler:register(s2,space2);
Texture2D overMap:register(t3,space2);
SamplerState overSampler:register(s3,space2);
cbuffer Material : register(b0,space3) {
    float4 color,secondary,trim;
    float4 camera,layers,texST,maskST,properties;
};
float4 main(float4 position:SV_Position,float3 normal:TEXCOORD0,float2 uv:TEXCOORD1,
            float3 bind:TEXCOORD2,float3 world:TEXCOORD3):SV_Target {
    int kind=(int)color.w;
    float2 baseUV=uv*texST.xy+texST.zw;
    float2 maskUV=uv*maskST.xy+maskST.zw;
    if(any(texST!=float4(1,1,0,0)))baseUV=frac(baseUV);
    if(any(maskST!=float4(1,1,0,0)))maskUV=frac(maskUV);
    float4 t=baseMap.Sample(tex,baseUV);
    float4 m=maskMap.Sample(maskSampler,maskUV);
    float3 albedo=color.rgb;
    float4 under=underMap.Sample(underSampler,uv);
    float4 over=overMap.Sample(overSampler,uv);
    if(kind==2 || kind==3 || kind==8){
        if(layers.x>0)clip(under.r-properties.x);
    }else albedo=lerp(albedo,under.rgb,layers.x*under.a);
    float3 n=normalize(normal),eye=normalize(camera.xyz-world);
    float facing=saturate(abs(dot(n,eye)));
    if(layers.z>0){
        float edge=pow(1-facing,3);
        float highlight=pow(saturate(dot(n,normalize(float3(-.42,.3,.91)))),32);
        return float4(lerp(float3(.70,.82,.91),saturate(color.rgb),.16)+highlight*.24,
                      .065+edge*.22+highlight*.14);
    }
    float light=dot(n,normalize(float3(-.45,.65,.66)));
    float shade=smoothstep(-.1,.02,light);
    float3 tone=lerp(float3(.79,.73,.81),float3(1,.99,.98),shade);
    if(kind==0){
        // KCOX BodyMask in the dressed state. Keep the neutral lining on
        // uncovered body fragments even when a card has a partial mask.
        if(trim.w>0)clip(m.r-.5);
        if(bind.y>-.243 && bind.y<.235 && abs(bind.x)<.155)albedo=float3(.18,.19,.23);
    }else if(kind==1){
        albedo*=lerp(1,t.rgb,.65);
        // Delicate seam around the neutral lip opening in head bind space.
        if(bind.z>.076){
            float mouth=abs(bind.y-.0102-12*bind.x*bind.x);
            float lip=(1-smoothstep(.00032,.0012,mouth))*(1-smoothstep(.009,.013,abs(bind.x)));
            float nose=1-smoothstep(.00055,.0016,length(float2(bind.x+.001,bind.y-.038)));
            albedo=lerp(albedo,float3(.38,.18,.16),max(lip,nose*.7));
        }
        tone=lerp(float3(.93,.83,.85),1,smoothstep(-.65,-.05,light));
    }else if(kind==2){
        if(trim.w>0)clip(m.a-.38);
        albedo=lerp(color.rgb,secondary.rgb,.46);
        if(secondary.w>0){clip(t.a-properties.x);albedo*=t.rgb;}
        tone=lerp(float3(.69,.64,.72),1,shade);
        albedo+=.12*pow(saturate(dot(n,normalize(float3(0,.36,.93)))),16);
    }else if(kind==3 || kind==8){
        if(kind==3 && layers.y<0){
            clip(over.a-properties.x);
            albedo=over.rgb;
        }else{
            clip(t.a-properties.x);
            if(trim.w>0)albedo=lerp(1,color.rgb,m.r)*lerp(1,secondary.rgb,m.g)*lerp(1,trim.rgb,m.b);
            albedo*=t.rgb;
        }
    }else if(kind==4 || kind==7){
        clip(t.a-.42);
        albedo*=max(t.rgb,.3);
        tone=1;
    }else if(kind==6){
        float2 q=(baseUV-.5)*float2(1.10,1.32);
        float4 iris=baseMap.Sample(tex,q+.5);
        clip(.49-max(abs(q.x),abs(q.y)));
        clip(iris.a-.45);
        albedo*=iris.rgb;
        albedo+=.85*(length(q-float2(-.13,.105))<.057);
        tone=1;
    }else if(kind==5)tone=1;
    if(kind!=0 || bind.y<-.243 || bind.y>.235 || abs(bind.x)>.155)
        albedo=lerp(albedo,over.rgb,saturate(layers.y)*over.a);
    float rim=properties.w*(1-facing)*(kind<=3);
    float spec=properties.z*pow(saturate(dot(n,normalize(eye+float3(-.45,.65,.66)))),32)*.22;
    float3 lit=(albedo*tone+rim+spec)*camera.w;
    if(layers.w>0 && (kind<=3 || kind==8)){
        float edge=1-smoothstep(.015,max(.016,.23*layers.w),facing);
        lit=lerp(lit,float3(.10,.08,.13),.75*edge);
    }
    return float4(saturate(lit),properties.y);
}
