#include "editor.h"
#include <SDL3/SDL.h>
Value map_index(Value m,int index){
    if(m.kind==LIST)return item(m,index);
    if(m.kind==MAP)for(size_t i=0;i<m.count;i++){
        Value key=unpack(&m.raw),value=unpack(&m.raw);
        if(integer(key,-1)==index)return value;
    }
    return (Value){0};
}
Value embedded(Value v){
    return v.kind==BIN?unpack(&v.raw):v;
}
Editor editor_read(Value plugins,int outfit){
    Value editor=member(plugins,"com.deathweasel.bepinex.materialeditor");
    Value hair=member(plugins,"com.deathweasel.bepinex.hairaccessorycustomizer");
    Value fields=item(editor,1);
    Editor e={.standalone=outfit<0};
    int version=integer(item(editor,0),-1);
    if(version==0 || version==1){
        e.images=embedded(member(fields,"TextureDictionary"));
        e.shaders=embedded(member(fields,"MaterialShaderList"));
        e.copies=embedded(member(fields,"MaterialCopyList"));
        e.textures=embedded(member(fields,"MaterialTexturePropertyList"));
        e.floats=embedded(member(fields,"MaterialFloatPropertyList"));
        e.colors=embedded(member(fields,"MaterialColorPropertyList"));
        e.renderers=embedded(member(fields,"RendererPropertyList"));
    }
    Value physics=member(plugins,"com.deathweasel.bepinex.dynamicboneeditor");
    if(integer(item(physics,0),-1)==0)
        e.dynamics=embedded(member(item(physics,1),"AccessoryDynamicBoneData"));
    if(integer(item(hair,0),-1)==0)
        e.hair=e.standalone?embedded(member(item(hair,1),"CoordinateHairAccessories")):
            map_index(embedded(member(item(hair,1),"HairAccessories")),outfit);
    return e;
}
static bool targets_outfit(Value record,int type,int outfit){
    int coord=integer(member(record,"CoordinateIndex"),-1);
    return coord==outfit || (coord==0 && (type==4 || type==3));
}
// A standalone file contains just one outfit. Its rows may still carry
// the saved coordinate index of the character that exported it.
static bool matches(const Editor *e,Value record,int type,int slot,int outfit) {
    return integer(member(record,"ObjectType"),-1)==type &&
           integer(member(record,"Slot"),-1)==slot && (e->standalone || targets_outfit(record,type,outfit));
}
// The row budget belongs to one outfit. A busy card can store thousands
// of properties for other outfits before the current one's first row.
// Compact large lists once, retaining order and coordinate-zero globals.
// Only edit records move. Image data stays in the original dictionary.
void *editor_select(Editor *e,int outfit){
    Value *tables[]={&e->shaders,&e->copies,&e->textures,&e->floats,&e->colors,&e->renderers};
    size_t bytes=0;
    if(outfit<0)return NULL;
    for(int i=0;i<SDL_arraysize(tables);i++){
        Value list=*tables[i];
        if(list.kind==LIST && list.count>96)
            bytes+=SDL_min(list.raw.n,(16u<<20)-bytes);
    }
    uint8_t *storage=bytes?malloc(bytes):NULL;
    if(!storage)return NULL;
    size_t used=0;
    for(int i=0;i<SDL_arraysize(tables);i++){
        Value list=*tables[i];
        if(list.kind!=LIST || list.count<=96)continue;
        size_t start=used,count=0;
        bool complete=true;
        for(size_t row=0;row<list.count && count<4096 && list.raw.n;row++){
            Bytes before=list.raw;
            Value entry=unpack(&list.raw);
            int type=integer(member(entry,"ObjectType"),-1);
            if(!targets_outfit(entry,type,outfit))continue;
            size_t size=before.n-list.raw.n;
            if(size>bytes-used){complete=false;break;}
            memcpy(storage+used,before.p,size);
            used+=size;count++;
        }
        if(complete)*tables[i]=(Value){.kind=LIST,.count=count,.raw={storage+start,used-start}};
        else used=start;
    }
    return storage;
}
static bool same(Bytes a,Bytes b){
    return a.p && b.p && a.n && a.n==b.n && !memcmp(a.p,b.p,a.n);
}
int material_copies(const Editor *e,Bytes material,int type,int slot,int outfit,Bytes *copies,int capacity){
    Value list=e->copies;
    if(list.kind!=LIST)return 0;
    int count=0;
    for(size_t i=0;i<list.count && i<4096 && list.raw.n && count<capacity;i++){
        Value row=unpack(&list.raw);
        if(!matches(e,row,type,slot,outfit) ||
           !same(member(row,"MaterialName").raw,material))continue;
        Value copy=member(row,"MaterialCopyName");
        if(copy.kind!=TEXT || !copy.raw.n || same(copy.raw,material))continue;
        int j=0;
        while(j<count && !same(copy.raw,copies[j]))j++;
        if(j==count)copies[count++]=copy.raw;
    }
    return count;
}
static bool pair(Value v,float *x,float *y){
    if(v.kind!=LIST || v.count!=2)return false;
    Value a=unpack(&v.raw),b=unpack(&v.raw);
    if(a.kind!=NUMBER || b.kind!=NUMBER || fabs(a.number)>256 || fabs(b.number)>256)return false;
    *x=(float)a.number;*y=(float)b.number;
    return true;
}
static bool item_alpha_shader(Bytes name){
    return eq(name,"xukmi/MainItemAlphaPlus") || eq(name,"xukmi/MainItemAlphaPlusTess");
}
ShaderKind shader_kind(Bytes name){
    if(!name.p || !name.n)return SHADER_BASE;
    if(eq(name,"IBL_Shader_alpha"))return SHADER_IBL_ALPHA;
    // Map surface behavior only. Tessellation and vendor lighting models
    // are not reproduced by selecting their underlying blend family.
    if(eq(name,"Shader Forge/main_alpha") || eq(name,"Shader Forge/main_item_studio_alpha") ||
       eq(name,"xukmi/MainAlphaPlus") || eq(name,"xukmi/MainAlphaPlusTess") ||
       item_alpha_shader(name) ||
       eq(name,"xukmi/MainItemStudioAlphaPlus") || eq(name,"Koikano/main_clothes_alpha") ||
       eq(name,"Koikano/low_clothes_alpha") || eq(name,"KKUSSalpha") ||
       eq(name,"KKUTSalpha") || eq(name,"Rinfu/StockingShader"))return SHADER_ALPHA;
    if(eq(name,"Shader Forge/main_item_emission") || eq(name,"Shader Forge/main_opaque") || eq(name,"Shader Forge/main_opaque2") ||
       eq(name,"xukmi/MainOpaquePlus") || eq(name,"xukmi/MainOpaquePlusTess") ||
       eq(name,"Koikano/main_clothes_opaque") || eq(name,"IBL_Shader"))return SHADER_OPAQUE;
    if(eq(name,"Koikano/hair_main_sun") || eq(name,"Koikano/hair_main_sun_front") ||
       eq(name,"Shader Forge/main_hair_front") || eq(name,"Shader Forge/main_hair") ||
       eq(name,"xukmi/HairFrontPlus") || eq(name,"xukmi/HairFrontPlusReflect") ||
       eq(name,"xukmi/HairPlus") || eq(name,"KKUTShair"))return SHADER_HAIR;
    if(eq(name,"Koikano/main_eyew") || eq(name,"xukmi/EyeWPlus"))return SHADER_BASE;
    if(eq(name,"Shader Forge/main_item") || eq(name,"Shader Forge/main_item_studio") ||
       eq(name,"xukmi/MainItemPlus") ||
       eq(name,"xukmi/MainItemPlusTess") || eq(name,"Koikano/main_clothes_item") ||
       eq(name,"KKUTSitem") || eq(name,"KKUTSclothes") || eq(name,"KKUTS") ||
       eq(name,"KKUSSitem") || eq(name,"KKUSS"))return SHADER_BASE;
    return SHADER_OTHER;
}
// This family uses different property names, including the case of
// Maintex. Old properties often survive a shader change on a copy.
static bool stocking_property(Surface *s,Bytes key,float x){
    Stocking *k=&s->knit;
    if(eq(key,"Denier"))k->denier=clampf(x,-.8f,1);
    else if(eq(key,"DenierMaskPower"))k->mask=clampf(x,0,1);
    else if(eq(key,"Pattern1Power"))k->pattern=clampf(x,-2,2);
    else if(eq(key,"Pattern1Scale"))k->scale=clampf(x,0,64);
    else if(eq(key,"Pattern2Power"))k->pattern2=clampf(x,-1,1);
    else if(eq(key,"Pattern2X"))k->repeat_x=clampf(x,0,64);
    else if(eq(key,"Patter2Y"))k->repeat_y=clampf(x,0,64);
    else if(eq(key,"HighlightPower"))k->exponent=clampf(x,.01f,64);
    else if(eq(key,"HighlightIntensity"))k->highlight=clampf(x,0,2);
    else if(eq(key,"MatcapIntensity"))s->cap.amount=clampf(x,0,10);
    else if(eq(key,"NormalIntensity"))s->normal_scale=clampf(x,.01f,64);
    else if(eq(key,"RotateMatcapUV"))k->rotation=x;
    else if(eq(key,"RimPower"))s->rim_power=clampf(x,.01f,64);
    else if(eq(key,"RimV"))k->rim=clampf(x,0,1);
    else if(eq(key,"OutlineWidth"))k->outline=fmaxf(x,0);
    else if(eq(key,"Alpha"))s->opacity=clampf(x,0,1);
    else return false;
    return true;
}
static bool cap_property(Surface *s,Bytes key,float x){
    MatCap *m=&s->cap;
    if(eq(key,"MatCap"))m->amount=clampf(x,0,1);
    else if(eq(key,"CullMode"))m->cull=(uint8_t)clampf(x+.5f,0,2);
    else if(eq(key,"Is_BLD"))m->light_mix=clampf(x,0,1);
    else if(eq(key,"Offset_X_Axis_BLD"))m->light_axis.x=10*clampf(x,-1,1);
    else if(eq(key,"Offset_Y_Axis_BLD"))m->light_axis.y=10*clampf(x,-1,1);
    else if(eq(key,"Inverse_Z_Axis_BLD"))m->light_axis.z=1-2*clampf(x,0,1);
    else if(eq(key,"Use_BaseAs1st"))m->base_as_first=clampf(x,0,1);
    else if(eq(key,"Use_1stAs2nd"))m->first_as_second=clampf(x,0,1);
    else if(eq(key,"RimLight"))m->rim=clampf(x,0,1);
    else if(eq(key,"RimLight_Power"))m->rim_power=clampf(x,0,1);
    else if(eq(key,"RimLight_InsideMask"))m->rim_inside=clampf(x,0,1);
    else if(eq(key,"Is_NormalMapToRimLight"))m->rim_normal=clampf(x,0,1);
    else if(eq(key,"RimLight_FeatherOff"))m->rim_hard=clampf(x,0,1);
    else if(eq(key,"LightDirection_MaskOn"))m->rim_direction=clampf(x,0,1);
    else if(eq(key,"Tweak_LightDirection_MaskLevel"))m->rim_bias=clampf(x,-1,1);
    else if(eq(key,"Is_BlendAddToMatCap"))m->add=clampf(x,0,1);
    else if(eq(key,"Tweak_MatCapUV"))m->zoom=clampf(x,-.5f,.49f);
    else if(eq(key,"Rotate_MatCapUV"))m->rotation=PI*clampf(x,-1,1);
    else if(eq(key,"Rotate_NormalMapForMatCapUV"))m->normal_rotation=PI*clampf(x,-1,1);
    else if(eq(key,"BumpScaleMatcap"))m->bump=clampf(x,0,1);
    else if(eq(key,"Is_Ortho"))m->ortho=clampf(x,0,1);
    else if(eq(key,"Is_UseTweakMatCapOnShadow"))m->shadow_mix=clampf(x,0,1);
    else if(eq(key,"TweakMatCapOnShadow"))m->shadow_level=clampf(x,0,1);
    else if(eq(key,"BlurLevelMatcap"))m->blur=clampf(x,0,12);
    else if(eq(key,"Tweak_MatcapMaskLevel"))m->mask_bias=clampf(x,-1,1);
    else if(eq(key,"Inverse_MatcapMask"))m->inverse=clampf(x,0,1);
    else if(eq(key,"Is_NormalMapForMatCap"))m->normal=clampf(x,0,1);
    else if(eq(key,"Is_NormalMapToBase"))m->base_normal=clampf(x,0,1);
    else if(eq(key,"Tweak_transparency"))m->alpha_bias=clampf(x,-1,1);
    else if(eq(key,"DetailNormalMapScale"))s->normal_scale2=clampf(x,0,4);
    else if(eq(key,"DetailMaskScale"))s->detail_strength=clampf(x,0,2);
    else return false;
    return true;
}
static bool property_number(Value value,float *out){
    float x;
    if(value.kind==NUMBER)x=(float)value.number;
    else{
        char buf[48],*end;
        if(value.kind!=TEXT || !copy_text(buf,sizeof(buf),value.raw))return false;
        x=strtof(buf,&end);
        if(end==buf || *end)return false;
    }
    if(!isfinite(x))return false;
    *out=x;
    return true;
}
static bool property(Surface *s,Bytes key,Value value){
    float x;
    if(!property_number(value,&x))return false;
    if(s->displacement.enabled){
        if(eq(key,"TessMax")){s->displacement.maximum=clampf(x,1,5);return true;}
        if(eq(key,"TessMin")){s->displacement.minimum=clampf(x,1,5);return true;}
        if(eq(key,"TessBias")){s->displacement.bias=fmaxf(0,x);return true;}
        if(eq(key,"TessSmooth")){
            s->displacement.smooth=clampf(x,0,1);
            s->displacement.smooth_set=true;
            return true;
        }
        if(eq(key,"DisplaceMultiplier")){s->displacement.multiplier=clampf(x,-1,1);return true;}
        if(eq(key,"DisplaceFull")){s->displacement.full=clampf(x,-1,1);return true;}
    }
    if(s->knit.enabled)return stocking_property(s,key,x);
    if(s->cap.uts && cap_property(s,key,x))return true;
    if(eq(key,"LineWidthS"))s->line_width=clampf(x,0,1);
    else if(eq(key,"Glossiness"))s->gloss=clampf(x,0,1);
    else if(eq(key,"EmissionPower"))s->emission=clampf(x,0,4);
    else if(eq(key,"Metallic"))s->metallic=clampf(x,0,1);
    else if(eq(key,"DetailRLineR"))s->detail_strength=clampf(x,0,2);
    else if(s->native_cloth && eq(key,"DetailBLineG"))s->detail_line=clampf(x,0,1);
    else if(s->native_cloth && eq(key,"SpeclarHeight"))s->spec_height=clampf(x,0,1);
    else if(s->native_cloth && eq(key,"notusetexspecular"))s->spec_clear=clampf(x,0,1);
    else if(eq(key,"ShadowExtend"))s->shadow_extend=clampf(x,0,1);
    else if(eq(key,"ShadowExtendAnother"))s->shadow_edge=clampf(x,0,1);
    else if(s->shader==SHADER_IBL_ALPHA && eq(key,"Parallax"))s->parallax=clampf(x,0,.01f);
    else if(s->shader==SHADER_IBL_ALPHA && eq(key,"Occlusion"))s->occlusion=clampf(x,0,1);
    else if(eq(key,"NormalScale"))s->normal_scale=clampf(x,0,4);
    else if(eq(key,"NormalScale2"))s->normal_scale2=clampf(x,0,4);
    else if(eq(key,"1st_ShadeColor_Step"))s->shade.x=clampf(x,0,1);
    else if(eq(key,"1st_ShadeColor_Feather"))s->shade.y=clampf(x,.001f,1);
    else if(eq(key,"2nd_ShadeColor_Step"))s->shade.z=clampf(x,0,1);
    else if(eq(key,"2nd_ShadeColor_Feather"))s->shade.w=clampf(x,.001f,1);
    else if(eq(key,"SpecularPower"))s->specular_power=clampf(x,0,1);
    else if((s->shader==SHADER_IBL_ALPHA || s->native_cloth) && eq(key,"rimV"))s->rim=clampf(x,0,1);
    else if((s->shader==SHADER_IBL_ALPHA || s->native_cloth) && eq(key,"rimpower"))s->rim_power=clampf(x,0,1);
    else if(eq(key,"rimpower"))s->rim_power=clampf(x,.25f,16);
    else if(eq(key,"rimV"))s->rim=clampf(x*.07f,0,.24f);
    else if(eq(key,"Cutoff"))s->cutoff=clampf(x,0,1);
    // A saved property can outlive a shader change. In particular the
    // opaque skin shader has no alpha slider, even on cloned materials.
    else if(eq(key,"alpha") && (((s->kind==FACE_DETAIL || face_line(s->kind)) && blended(s)) ||
            s->kind==ACCESSORY || s->kind==HAIR || s->kind==CLOTH))
        s->opacity=clampf(x,0,1);
    else return false;
    return true;
}
// A card and a trial outfit can have unrelated images with identical TexIDs.
// The immutable encoded ranges live through assembly. Keep their identities
// only for equality tests, never dereference them after assembly.
void release_map(Actor *a,Image *map){
    if(!map->ref || --map->ref->users==0){
        a->texture_bytes-=map->size;
        free(map->pixels);
        free(map->ref);
    }
    *map=(Image){0};
}
static bool install_layer(Actor *a,Image *dst,Bytes data,bool mask,bool use_reserve){
    for(int i=0;i<a->ns;i++)for(int k=0;k<MAP_COUNT;k++){
        Image *prior=surface_map(a->surfaces+i,k);
        ImageRef *ref=prior->ref;
        if(!ref || ref->key!=(uintptr_t)data.p || ref->bytes!=data.n || ref->mask!=mask)continue;
        if(prior!=dst){
            ref->users++;
            release_map(a,dst);
            *dst=*prior;
            a->reused++;
        }
        return true;
    }
    // Leave space for skin and eye overlays, which arrive after the outfit.
    size_t limit=a->texture_limit;
    if(!use_reserve)limit-=limit/8;
    size_t replaced=dst->ref && dst->ref->users>1?0:dst->size;
    if(replaced>a->texture_bytes)return false;
    size_t used=a->texture_bytes-replaced;
    if(used>=limit)return false;
    Image img={0};
    if(!image_png(&img,data,true))return false;
    size_t original=img.size,budget=limit-used;
    if(original>budget && budget<(64u<<10)){free(img.pixels);return false;}
    if(!use_reserve && budget<limit/4)budget=SDL_min(budget,16u<<20);
    if(!use_reserve && limit-used<limit/16)budget=SDL_min(budget,4u<<20);
    int w=img.w,h=img.h;
    if(!fit_rgba(&img,budget,mask) || !(img.ref=malloc(sizeof(*img.ref)))){
        free(img.pixels);return false;
    }
    *img.ref=(ImageRef){(uintptr_t)data.p,data.n,w,h,1,mask};
    if(img.size<original)a->reduced++;
    release_map(a,dst);
    a->texture_bytes+=img.size;
    *dst=img;return true;
}
bool install_map(Actor *a,Image *dst,Bytes data,bool mask){
    return install_layer(a,dst,data,mask,false);
}
bool renderer_visible(const Editor *e,Actor *a,const char *name,int type,int slot,bool shadow_only){
    // A shadow caster can share the entire silhouette of a visible mesh.
    // Casting off (0) still draws the mesh. ShadowsOnly (3) never does.
    bool enabled=true;
    Value list=e->renderers;
    for(int i=0;list.raw.n && i<4096;i++){
        Value row=unpack(&list.raw);
        if(!matches(e,row,type,slot,a->slot) || !eq(member(row,"RendererName").raw,name))continue;
        int prop=integer(member(row,"Property"),-1);
        Value saved=member(row,"Value");
        int mode=integer(saved,-1);
        if(saved.kind==TEXT && saved.raw.n==1)mode=saved.raw.p[0]-'0';
        if(prop==0 && (mode==0 || mode==1))enabled=mode!=0;
        else if(prop==1 && mode>=0 && mode<=3)shadow_only=mode==3;
        else continue;
        a->edited++;
    }
    return enabled && !shadow_only;
}
bool cloth_shader(Bytes name){
    return eq(name,"Shader Forge/main_opaque") || eq(name,"Shader Forge/main_alpha") ||
        eq(name,"Koikano/main_clothes_opaque") || eq(name,"Koikano/main_clothes_alpha") ||
        eq(name,"Koikano/low_clothes_alpha");
}
// Only import properties consumed by this shader family. Unity saves
// inactive fields too, including Standard's gloss and emission defaults.
static void cloth_defaults(Surface *s,Field saved){
    s->native_cloth=true;
    s->shadow_edge=s->detail_strength=0;
    s->rim=0;s->rim_power=1;s->spec_alpha=s->spec_height=1;
    Array values=array(field(saved,"m_Floats"));
    while(values.n){
        Field pair=next_field(&values);
        Bytes key=string(field(pair,"first"));
        if(!eq(key,"_DetailRLineR") && !eq(key,"_DetailBLineG") && !eq(key,"_ShadowExtend") &&
           !eq(key,"_ShadowExtendAnother") && !eq(key,"_SpecularPower") && !eq(key,"_SpeclarHeight") &&
           !eq(key,"_notusetexspecular") && !eq(key,"_rimV") && !eq(key,"_rimpower"))continue;
        float x=real(field(pair,"second"));
        if(isfinite(x))property(s,slice(key,1,key.n-1),(Value){.kind=NUMBER,.number=x});
    }
    Array colors=array(field(saved,"m_Colors"));
    while(colors.n){
        Field pair=next_field(&colors);
        Bytes key=string(field(pair,"first"));
        V4 tint;
        if(!load_raw(field(pair,"second"),&tint,sizeof(tint)) || !(len(xyz(tint))<16))continue;
        if(eq(key,"_ShadowColor") && isfinite(tint.w))s->shadow=v4(xyz(tint),clampf(tint.w,0,1));
        if(eq(key,"_SpecularColor")){
            s->specular=xyz(tint);
            if(isfinite(tint.w))s->spec_alpha=clampf(tint.w,0,1);
        }
    }
}
bool editor_material(const Editor *e,Actor *a,Surface *s,Bytes material,int type,int slot,Field cloth){
    bool color_set=false;
    unsigned material_dyes=0;
    bool alpha_plus=false,cloth_alpha=s->shader==SHADER_ALPHA,painted_mask=false;
    bool texture_item=false;
    bool fabric_item=false,fabric_alpha=false;
    s->render_queue=-1;
    if(type==2 && integer(member(map_index(e->hair,slot),"ColorMatch"),0)){
        for(int i=0;i<a->ns-1;i++)if(a->surfaces[i].kind==HAIR){
            memcpy(s->colors,a->surfaces[i].colors,sizeof(s->colors));color_set=true;break;
        }
    }
    Value list;
    if(s->kind==EYESHADE)s->shader=SHADER_ALPHA;
    if(s->kind==CLOTH || s->kind==ACCESSORY || s->kind==HAIR || s->kind==FACE_DETAIL ||
       s->kind==FACE_SKIN || s->kind==IRIS || s->kind==WHITE || face_line(s->kind)){
        list=e->shaders;
        for(int i=0;list.raw.n && i<4096;i++){
            Value row=unpack(&list.raw);
            if(!matches(e,row,type,slot,a->slot) || !same(member(row,"MaterialName").raw,material))continue;
            int queue=integer(member(row,"RenderQueue"),-1);
            if(queue>=0 && queue<=5000)s->render_queue=queue;
            if(s->kind==IRIS || s->kind==WHITE)continue;
            Value name=member(row,"ShaderName");
            if(name.kind==TEXT){
                ShaderKind shader=shader_kind(name.raw);
                // A face submesh is composited before the independent
                // eye passes. It must not occlude their depths.
                if(s->kind==CLOTH || s->kind==ACCESSORY || s->kind==HAIR)
                    s->studio_alpha=eq(name.raw,"Shader Forge/main_item_studio_alpha");
                if(s->kind==CLOTH || s->kind==ACCESSORY){
                    fabric_item=eq(name.raw,"KKUSSitem") || eq(name.raw,"KKUSS");
                    fabric_alpha=eq(name.raw,"KKUSSalpha");
                    if(!cloth_shader(name.raw) && !fabric_item && !fabric_alpha)
                        cloth=(Field){0};
                    s->skin_panel=eq(name.raw,"Shader Forge/main_skin");
                    if(s->skin_panel)shader=SHADER_BASE;
                    s->displacement.enabled=eq(name.raw,"xukmi/MainItemPlusTess") ||
                        eq(name.raw,"xukmi/MainAlphaPlusTess") || eq(name.raw,"xukmi/MainOpaquePlusTess");
                    s->displacement.maximum=4;
                    s->displacement.minimum=1;
                    s->displacement.bias=75;
                    s->displacement.uv=(V4){1,1,0,0};
                    s->dual_ramp=eq(name.raw,"Shader Forge/main_opaque");
                    s->item_emission=eq(name.raw,"Shader Forge/main_item_emission");
                    texture_item=eq(name.raw,"Shader Forge/main_texture");
                    s->cap.uts=eq(name.raw,"KKUTSalpha");
                    // Two opposed item planes may carry different artwork. Draw
                    // only their authored front, including fully opaque texels.
                    s->cap.cull=item_alpha_shader(name.raw)?2:0;
                    alpha_plus=eq(name.raw,"xukmi/MainAlphaPlus") || eq(name.raw,"xukmi/MainAlphaPlusTess");
                    cloth_alpha=fabric_alpha || (cloth_shader(name.raw) && shader==SHADER_ALPHA);
                    s->knit.enabled=eq(name.raw,"Rinfu/StockingShader");
                }
                if(!face_line(s->kind) || shader==SHADER_ALPHA || shader==SHADER_BASE)
                    s->shader=shader;
            }
        }
        if(s->kind==FACE_SKIN && s->shader!=SHADER_BASE && s->shader!=SHADER_OPAQUE)
            s->kind=FACE_DETAIL;
    }
    // Some outfits put the tights in the bottom or accessory slot.
    s->hosiery=s->category==110 || !strncmp(s->name,"o_panst_",8) ||
        eq(material,"panst") || eq(material,"panst_bt");
    if(s->shader==SHADER_IBL_ALPHA){
        // MaterialAPI applies the package defaults after switching the
        // shader, before applying any saved color or float overrides.
        s->parallax=.002f;s->occlusion=1;
        s->rim=0;s->rim_power=1;s->colors[1]=ONE;
    }
    if(s->dual_ramp){s->shadow_edge=0;s->detail_strength=0;}
    if(cloth.node)cloth_defaults(s,cloth);
    // The swap resets the previous garment's shadow tint. The item
    // variants expose a scalar, the alpha variant a color.
    s->fabric_shadow=fabric_item || fabric_alpha;
    if(s->fabric_shadow)s->shadow=(V4){.85f,.85f,.85f,1};
    if(s->knit.enabled){
        s->hosiery=true;
        s->knit=(Stocking){.enabled=true,.pattern=1,.scale=4,.repeat_x=1,.repeat_y=1,
            .exponent=1,.rim=1,.skin={.6f,.5f,.5f},.tint={.065f,.065f,.065f},.light=ONE};
        s->cap=(MatCap){.tint={.5f,.5f,.5f},.normal=1,.add=1};
        s->colors[0]=ONE;s->normal_scale=8;s->rim_power=1;
    }
    if(s->cap.uts){
        s->cap.tint=ONE;
        // The shader package sets Use_BaseAs1st when swapping a material.
        s->cap.base_as_first=1;
        s->cap.light_axis=v(-.5f,.9f,-1);
        s->cap.rim_color=ONE;
        s->cap.rim_power=.1f;
        s->shade=(V4){.5f,.001f,0,.001f};
        s->shade_color[0]=(V4){.75f,.75f,.75f,1};
        s->shade_color[1]=(V4){.6f,.6f,.6f,1};
        s->cap.base_normal=1;
        s->cap.bump=1;
        // MaterialEditor applies the package's swap defaults before card
        // overrides. They differ from the bare shader on these controls.
        s->cap.cull=0;
        s->normal_scale2=0;
        s->detail_strength=0;
        s->specular_power=0;
        s->rim=0;
        s->cap.add=1;
    }
    list=e->colors;
    for(int i=0;list.raw.n && i<4096;i++){
        Value row=unpack(&list.raw);
        if(!matches(e,row,type,slot,a->slot) || !same(member(row,"MaterialName").raw,material))continue;
        Bytes key=member(row,"Property").raw;
        if(s->kind==IRIS && (eq(key,"overcolor1") || eq(key,"overcolor2"))){
            int layer=eq(key,"overcolor2");
            V4 *tint=&s->glint_color[layer];
            Value v=member(row,"Value"),alpha=item(v,3);
            *tint=v4(vector(v,xyz(*tint)),alpha.kind==NUMBER?clampf((float)alpha.number,0,1):tint->w);
            a->edited++;
            continue;
        }
        int channel=eq(key,"Color")?0:eq(key,"Color2")?1:eq(key,"Color3")?2:-1;
        if(s->knit.enabled){
            V3 *dst=eq(key,"SkinColor")?&s->knit.skin:eq(key,"StockingColorTint")?&s->knit.tint:
                eq(key,"HighlightColor")?&s->knit.light:eq(key,"RimColor")?&s->knit.edge:
                eq(key,"MatcapColor")?&s->cap.tint:eq(key,"Color")?s->colors:NULL;
            if(dst){*dst=vector(member(row,"Value"),*dst);a->edited++;}
            continue;
        }
        if(s->shader==SHADER_IBL_ALPHA && eq(key,"rimcolor")){
            s->colors[1]=vector(member(row,"Value"),ONE);a->edited++;
        }else if(!fabric_item && (eq(key,"ShadowColor") || eq(key,"shadowcolor"))){
            s->shadow=v4(vector(member(row,"Value"),ONE),1);a->edited++;
        }else if(eq(key,"1st_ShadeColor") || eq(key,"2nd_ShadeColor")){
            s->shade_color[key.p[0]=='2']=v4(vector(member(row,"Value"),ONE),1);a->edited++;
        }else if(s->cap.uts && eq(key,"RimLightColor")){
            s->cap.rim_color=vector(member(row,"Value"),ONE);a->edited++;
        }else if(s->cap.uts && eq(key,"MatCapColor")){
            s->cap.tint=vector(member(row,"Value"),ONE);a->edited++;
        }else if(eq(key,"SpecularColor")){
            s->specular=vector(member(row,"Value"),ONE);a->edited++;
            Value alpha=item(member(row,"Value"),3);
            if(s->native_cloth && alpha.kind==NUMBER && isfinite(alpha.number))
                s->spec_alpha=clampf((float)alpha.number,0,1);
        }else if(channel>=0){
            if(channel==0){
                color_set=true;
                Value alpha=item(member(row,"Value"),3);
                if(!alpha_plus && blended(s) && alpha.kind==NUMBER)s->opacity=clampf((float)alpha.number,0,1);
            }
            material_dyes|=1u<<channel;
            s->colors[channel]=vector(member(row,"Value"),s->colors[channel]);
            a->edited++;
        }
    }
    list=e->floats;
    for(int i=0;list.raw.n && i<4096;i++){
        Value row=unpack(&list.raw);
        if(!matches(e,row,type,slot,a->slot) || !same(member(row,"MaterialName").raw,material))continue;
        Bytes key=member(row,"Property").raw;
        Value value=member(row,"Value");
        if(fabric_item && eq(key,"ShadowPower")){
            float power;
            if(!property_number(value,&power))continue;
            s->shadow=v4(mul(ONE,clampf(power,0,1)),1);
        }else if(!property(s,key,value))continue;
        a->float_edits++;a->edited++;
    }
    list=e->textures;
    for(int i=0;list.raw.n && i<4096;i++){
        Value row=unpack(&list.raw);
        if(!matches(e,row,type,slot,a->slot) || !same(member(row,"MaterialName").raw,material))continue;
        Bytes key=member(row,"Property").raw;
        int id=integer(member(row,"TexID"),-1);
        // On the iris these are independent highlight layers. The same
        // texture names on face materials refer to unrelated makeup.
        if(s->kind==IRIS && (eq(key,"overtex1") || eq(key,"overtex2"))){
            if(!a->hide_eye_glint && id>=0){
                Value png=map_index(e->images,id);
                if(png.kind==BIN){
                    if(install_map(a,&s->glint[eq(key,"overtex2")],png.raw,false))a->edited++;
                    else a->ignored++;
                }
            }
            continue;
        }
        if(s->displacement.enabled && eq(key,"TessTex")){
            Value png=id<0?(Value){0}:map_index(e->images,id);
            if(png.kind==BIN)s->displacement.density=png.raw;
            continue;
        }
        if(s->displacement.enabled && eq(key,"DisplaceTex")){
            Displacement *d=&s->displacement;
            pair(member(row,"Scale"),&d->uv.x,&d->uv.y);
            pair(member(row,"Offset"),&d->uv.z,&d->uv.w);
            Value png=id<0?(Value){0}:map_index(e->images,id);
            if(png.kind==BIN)d->texture=png.raw;
            continue;
        }
        int extra=eq(key,"NormalMap")?0:(eq(key,"NormalMap2") || eq(key,"NormalMapDetail"))?1:eq(key,"DetailMask")?2:eq(key,"AnotherRamp")?3:-1;
        // The item shader has an animation mask in place of MatCap.
        if(s->item_emission && eq(key,"AnimationMask"))extra=FX_CAP_MASK;
        if((s->dual_ramp || s->native_cloth || s->shader==SHADER_BASE) && eq(key,"LineMask"))extra=FX_CAP_MASK;
        if(s->cap.uts){
            if(eq(key,"1st_ShadeMap"))extra=FX_SHADE1;
            if(eq(key,"2nd_ShadeMap"))extra=FX_SHADE2;
            if(eq(key,"MatCap_Sampler"))extra=FX_CAP;
            if(eq(key,"Set_MatcapMask"))extra=FX_CAP_MASK;
            if(eq(key,"NormalMapForMatCap"))extra=FX_CAP_NORMAL;
        }
        if(s->knit.enabled){
            // The ordinary ramp and detail slots are unused by this shader.
            extra=eq(key,"Normalmap")?FX_NORMAL:eq(key,"Pattern1Tex")?FX_DETAIL:
                eq(key,"Pattern2Tex")?FX_RAMP:eq(key,"DenierMask")?FX_CAP_MASK:
                eq(key,"Matcap")?FX_CAP:-1;
            if(extra<0 && !eq(key,"Maintex"))continue;
        }
        if(extra>=0){
            V4 *st=s->fx_uv+extra;
            bool uv=pair(member(row,"Scale"),&st->x,&st->y);
            if(pair(member(row,"Offset"),&st->z,&st->w) || uv)a->uv_edits++;
            Value png=id<0?(Value){0}:map_index(e->images,id);
            if(png.kind==BIN)s->requested[extra]=png.raw;
            continue;
        }
        Image *map=(s->knit.enabled || eq(key,"MainTex"))?&s->tex:eq(key,"ColorMask") && s->kind!=FACE?&s->mask:NULL;
        if(map){
            V4 *transform=map==&s->tex?&s->uv:&s->mask_uv;
            bool scale=pair(member(row,"Scale"),&transform->x,&transform->y);
            bool offset=pair(member(row,"Offset"),&transform->z,&transform->w);
            if(scale || offset){a->uv_edits++;a->edited++;}
        }
        if(type<=3 && s->shader!=SHADER_IBL_ALPHA && eq(key,"AlphaMask"))map=&s->under;
        if(!map || id<0)continue;
        Value encoded=map_index(e->images,id);
        if(encoded.kind==BIN){
            if(!install_map(a,map,encoded.raw,map!=&s->tex)){a->ignored++;continue;}
            a->edited++;
            if(map==&s->tex)s->edited=true;
            if(map==&s->mask)painted_mask=true;
        }
    }
    // On flat decals, filtering can reduce a thin stroke below the cutout
    // threshold. Keep fractional coverage when the replacement contains
    // both a clear background and artwork. Opaque props can store other
    // data in alpha, so restrict this fallback to these decal materials.
    if(s->kind==ACCESSORY && (texture_item || (s->item_emission && s->shader==SHADER_OPAQUE)) &&
       s->mesh.ni==6 && s->edited && s->tex.format==4 && s->tex.pixels){
        bool empty=false,paint=false;
        for(size_t i=3;i<s->tex.size;i+=4){
            if(s->tex.pixels[i])paint=true;
            else empty=true;
            if(empty && paint){s->shader=SHADER_ALPHA;break;}
        }
    }
    // A prefab can already use this lighting model with no ShaderName
    // override. Require both maps from its own editor record in that case.
    if(s->shader==SHADER_BASE && !s->item_emission && (s->kind==CLOTH || s->kind==ACCESSORY) &&
       s->requested[FX_RAMP].n && s->requested[FX_DETAIL].n)s->dual_ramp=true;
    // A painted alpha decal replaces the built-in line mask. Its RGB is
    // the artwork and should not inherit the procedural nose-line tint.
    if(s->kind==NOSE && s->edited && !color_set && blended(s))s->colors[0]=ONE;
    // The game composites the skin color into a generated main texture.
    // A replacement for that output is already painted. Preserve explicit
    // tint edits, but do not apply the character's skin color a second time.
    if(s->edited && !color_set && (s->kind==BODY || s->kind==FACE || s->kind==FACE_SKIN))
        s->colors[0]=ONE;
    // MainAlphaPlus samples the finished texture and has a separate alpha
    // scalar. It does not consume Color or ColorMask from the old shader.
    if(s->edited && alpha_plus){
        for(int k=0;k<3;k++)s->colors[k]=ONE;
    }
    // An outfit's CustomTextureCreate inputs are already baked into a
    // replacement main map. Keep explicit material dyes and custom masks.
    bool generated=s->shader==SHADER_BASE || cloth_alpha;
    if(s->native_cloth)s->dual_ramp=true;
    if(s->edited && s->kind==CLOTH && (s->cap.uts || (generated && !painted_mask))){
        for(int k=0;k<3;k++)if(!(material_dyes&(1u<<k)))s->colors[k]=ONE;
    }
    // A prefab can ship a finished main map without a dye mask. The
    // coordinate still stores colors, sometimes from a different outfit.
    // Only an explicit material tint belongs on that artwork. A missing
    // main map still needs the solid fallback color.
    bool painted=s->kind==CLOTH && generated && s->tex.pixels && !s->mask.pixels;
    // IBL replacements have no dye input even if the old mask survives.
    bool replacement=s->edited && (s->kind==CLOTH || s->kind==ACCESSORY) &&
        (!s->mask.pixels || s->shader==SHADER_IBL_ALPHA);
    if(!color_set && (painted || replacement))
        s->colors[0]=ONE;
    // The body supplies the base color of replacement skin. An explicit
    // material tint or a painted main texture takes priority.
    if(s->skin_panel && !color_set)s->colors[0]=s->edited?ONE:a->skin;
    // A duplicate pass needs its own artwork and a supported shader to
    // avoid obscuring the original with an unmodified material clone.
    return !s->copy || (s->edited && s->shader!=SHADER_OTHER);
}

// PlusTess displaces the surface along the authored normal. Sample
// the red height and its separate alpha mask at each triangle domain point.
// Keep source data immutable and displace each material copy independently.
static float sample_height(const Image *map,float u,float v,bool density){
    if(!map->pixels || !isfinite(u) || !isfinite(v))return 0;
    float x=(u-floorf(u))*map->w-.5f,y=(v-floorf(v))*map->h-.5f;
    int ix=(int)floorf(x),iy=(int)floorf(y);
    float r=0,alpha=0;
    for(int j=0;j<2;j++)for(int i=0;i<2;i++){
        int a=(ix+i+map->w)%map->w,b=(iy+j+map->h)%map->h;
        const uint8_t *p=map->pixels+4*(b*map->w+a);
        float w=(i?x-ix:1-(x-ix))*(j?y-iy:1-(y-iy))/255.f;
        r+=w*p[0];alpha+=w*p[3];
    }
    return density?r:(2*powf(r,1/2.2f)-1)*alpha;
}
static float displacement(const Displacement *d,const Image *map,float u,float v){
    float h=sample_height(map,u*d->uv.x+d->uv.z,v*d->uv.y+d->uv.w,false);
    return .01f*d->multiplier*(h+d->full);
}
// SDL GPU has no hull/domain stages. Build a bounded triangular lattice
// once and evaluate the surface from posed controls in the vertex shader.
// Use the same odd partition on every edge to avoid cracks, including at
// UV seams. Keep shared controls in the same order for both incident faces.
static bool patch_build(Surface *s,int n,float smooth,const Image *map,const Image *density,int *budget){
    const Mesh *m=&s->mesh;
    int stride=(n+1)*(n+2)/2;
    if(n<2 || n>5 || m->ni<3 || m->ni%3 || m->ni/3>*budget/stride)return false;
    Patch patch={.nv=m->ni/3*stride,.ni=m->ni*n*n,.smooth=smooth,.divisions=n};
    patch.points=calloc(patch.nv,sizeof(*patch.points));
    patch.indices=calloc(patch.ni,sizeof(*patch.indices));
    if(!patch.points || !patch.indices){
        free(patch.points);free(patch.indices);return false;
    }
    int at=0,out=0;
    for(int t=0;t<m->ni;t+=3){
        const uint32_t *ids=m->indices+t;
        if(ids[0]>=(uint32_t)m->nv || ids[1]>=(uint32_t)m->nv || ids[2]>=(uint32_t)m->nv){
            free(patch.points);free(patch.indices);return false;
        }
        int seq[3]={0,1,2};
        for(int j=1;j<3;j++)for(int k=j;k>0 && ids[seq[k-1]]>ids[seq[k]];k--){
            int swap=seq[k-1];seq[k-1]=seq[k];seq[k]=swap;
        }
        // Xukmi samples the density map at the undeformed UV midpoint
        // of each edge, at mip 0. Store the three samples opposite the
        // sorted corners. Red is independent of the height alpha mask.
        uint32_t edges=0;
        float corner[3]={0};
        for(int k=0;k<3;k++){
            const Vertex *a=m->vertices+ids[seq[k]];
            const Vertex *b=m->vertices+ids[seq[(k+1)%3]];
            const Vertex *c=m->vertices+ids[seq[(k+2)%3]];
            if(map)corner[k]=displacement(&s->displacement,map,a->uv[0],a->uv[1]);
            float mask=density->pixels?sample_height(density,.5f*(b->uv[0]+c->uv[0]),
                                                      .5f*(b->uv[1]+c->uv[1]),true):1;
            edges|=(uint32_t)roundf(mask*1023)<<(10*k);
        }
        for(int y=0;y<=n;y++)for(int x=0;x<=n-y;x++){
            Domain *sample=patch.points+at;
            int w[3]={n-x-y,x,y};
            float weight[3],u=0,v=0;
            for(int k=0;k<3;k++){
                sample->ids[k]=ids[seq[k]];
                weight[k]=(float)w[seq[k]]/n;
                const Vertex *p=m->vertices+sample->ids[k];
                u+=weight[k]*p->uv[0];v+=weight[k]*p->uv[1];
            }
            float offset=map?displacement(&s->displacement,map,u,v):0;
            sample->bary=(V4){weight[0],weight[1],weight[2],offset};
            sample->ids[3]=edges;
            sample->coarse=weight[0]*corner[0]+weight[1]*corner[1]+weight[2]*corner[2];
            int next=at+n-y+1;
            if(x+y<n){
                patch.indices[out++]=at;
                patch.indices[out++]=at+1;
                patch.indices[out++]=next;
            }
            if(x+y+1<n){
                patch.indices[out++]=at+1;
                patch.indices[out++]=next+1;
                patch.indices[out++]=next;
            }
            at++;
        }
    }
    if(s->displacement.enabled){
        const Displacement *d=&s->displacement;
        patch.levels=v(d->bias,d->minimum,d->maximum);
    }
    s->patch=patch;
    *budget-=patch.nv;
    return true;
}
static void displace_garment(Surface *s,int n,float smooth,int *budget){
    Displacement *d=&s->displacement;
    Bytes input=d->texture,mask=d->density;
    d->texture=d->density=(Bytes){0};
    if(!d->multiplier && !smooth)return;
    Image map={0};
    if(input.n && !image_png(&map,input,true))d->multiplier=0;
    Image density={0};
    if(mask.n)image_png(&density,mask,true);
    bool built=patch_build(s,n,smooth,d->multiplier?&map:NULL,&density,budget);
    free(density.pixels);
    if(built){
        free(map.pixels);
        return;
    }
    for(int i=0;i<s->mesh.nv;i++){
        Vertex *p=s->mesh.vertices+i;
        float offset=displacement(d,&map,p->uv[0],p->uv[1]);
        p->pos=add(p->pos,mul(p->normal,offset));
    }
    free(map.pixels);
}

// Overlays exported from the same leg template may have different
// shading normals. A common tangent plane field keeps their geometry
// together. Never share the artist's colors, UVs, lighting or bone weights.
static bool same_template(const Mesh *a,const Mesh *b){
    if(a->nv!=b->nv || a->ni!=b->ni ||
       memcmp(a->indices,b->indices,a->ni*sizeof(*a->indices)))return false;
    for(int i=0;i<a->nv;i++){
        const Vertex *p=a->vertices+i,*q=b->vertices+i;
        if(memcmp(&p->pos,&q->pos,sizeof(V3)) || dot(p->normal,q->normal)<.5f)return false;
    }
    return true;
}
typedef struct {V3 pos;int index;} Seam;
static int seam_order(const void *a,const void *b){
    const Seam *p=a,*q=b;
    if(p->pos.x!=q->pos.x)return p->pos.x<q->pos.x?-1:1;
    if(p->pos.y!=q->pos.y)return p->pos.y<q->pos.y?-1:1;
    if(p->pos.z!=q->pos.z)return p->pos.z<q->pos.z?-1:1;
    return p->index-q->index;
}
// UV splits must use the same projection plane on both sides. An edge
// manufactured by a UV seam must not open up under curved interpolation.
static V3 *seam_planes(const Mesh *m){
    Seam *order=malloc(m->nv*sizeof(*order));
    V3 *out=malloc(m->nv*sizeof(*out));
    if(!order || !out){free(order);free(out);return NULL;}
    for(int i=0;i<m->nv;i++)order[i]=(Seam){m->vertices[i].pos,i};
    qsort(order,m->nv,sizeof(*order),seam_order);
    for(int i=0;i<m->nv;){
        int end=i+1;
        V3 sum=m->vertices[order[i].index].normal;
        while(end<m->nv){
            V3 diff=sub(order[end].pos,order[i].pos);
            if(dot(diff,diff)!=0)break;
            sum=add(sum,m->vertices[order[end++].index].normal);
        }
        V3 normal=unit(sum);
        for(;i<end;i++)out[order[i].index]=normal;
    }
    free(order);
    return out;
}
static void refine_cloth(Actor *a){
    int budget=600000;
    int *group=calloc(a->ns,sizeof(*group));
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        Displacement d=s->displacement;
        if(!group || !s->hosiery || !s->mesh.ni){
            if(d.enabled && !s->patch.nv)displace_garment(s,(int)ceilf(d.maximum)|1,d.smooth,&budget);
            continue;
        }
        if(group[i] || s->patch.nv)continue;
        // Use a common odd partition across fitted layers, including material
        // copies. The half projection reproduces the leading term of the
        // circular arc's sagitta at the edge midpoint on unmarked surfaces.
        int count=0,n=3,driver=-1;
        bool fitted=true,woven=false;
        float curvature=.5f;
        const Mesh *guide=&s->mesh;
        for(int j=i;j<a->ns;j++){
            Surface *p=a->surfaces+j;
            if(j!=i && (group[j] || !p->hosiery || !same_template(&p->mesh,&s->mesh)))continue;
            group[j]=i+1;
            woven|=p->knit.enabled;
            count+=p->mesh.ni/3;
            const Displacement *setting=&p->displacement;
            if(!setting->enabled)guide=&p->mesh;
            else{
                n=(int)ceilf(setting->maximum)|1;
                if(setting->smooth_set){
                    driver=j;
                    fitted=false;
                    curvature=setting->smooth;
                }
            }
        }
        while(n>1 && count>budget/((n+1)*(n+2)/2))n-=2;
        V3 *planes=n>1 && curvature?seam_planes(guide):NULL;
        for(int j=i;j<a->ns;j++)if(group[j]==i+1){
            Surface *p=a->surfaces+j;
            // A separate yarn pass already supplies its own transmitted
            // light. Never apply single-layer recovery beneath that pass.
            p->cap.single_hosiery=p->cap.uts && !woven;
            displace_garment(p,n,planes?curvature:0,&budget);
            if(!planes || !p->patch.nv)continue;
            p->patch.fitted=fitted;
            size_t bytes=guide->nv*sizeof(*planes);
            p->patch.planes=malloc(bytes);
            if(p->patch.planes)memcpy(p->patch.planes,planes,bytes);
            else p->patch.smooth=0;
        }
        // Authored curvature on a shared template must not vary with
        // the overlay's shader. Drive all copies with the same edge field.
        if(driver>=0 && planes){
            Patch *source=&a->surfaces[driver].patch;
            for(int j=i;j<a->ns;j++)if(group[j]==i+1 && j!=driver){
                Patch *target=&a->surfaces[j].patch;
                if(target->nv!=source->nv)continue;
                target->levels=source->levels;
                for(int k=0;k<target->nv;k++)target->points[k].ids[3]=source->points[k].ids[3];
            }
        }
        free(planes);
    }
    free(group);
}

// Queue secondary maps until after the skin, clothing and face have their
// base layers. These borrowed ranges never survive assembly.
static int normal_encoding(const Image *map,bool clothing){
    if(!map->pixels || map->format!=4)return 1;
    int count=map->w*map->h,step=SDL_max(1,count/1024);
    int replicated=0,alpha=0,samples=0,green=0;
    for(int i=0;i<count;i+=step){
        const uint8_t *p=map->pixels+i*4;
        // Exported A/G normals can have red replaced by white. Reading
        // that constant as X tilts the entire panel into the shadow ramp.
        bool duplicate=abs(p[0]-p[1])<=2 || (clothing && p[0]==255);
        samples++;replicated+=duplicate && abs(p[1]-p[2])<=2;
        alpha+=p[3]<250;green+=p[1];
    }
    if(alpha*2<samples || replicated*5<samples*4)return 1;
    return green>samples*160?3:2;
}
void load_details(Actor *a){
    refine_cloth(a);
    // Small ramps first. A large detail mask must not displace them.
    static const int order[]={FX_RAMP,FX_SHADE1,FX_SHADE2,FX_CAP,FX_CAP_MASK,FX_DETAIL,FX_NORMAL2,FX_NORMAL,FX_CAP_NORMAL};
    _Static_assert(SDL_arraysize(order)==FX_COUNT,"texture load order");
    for(int pass=0;pass<FX_COUNT;pass++)for(int i=0;i<a->ns;i++){
        int k=order[pass];
        Surface *s=a->surfaces+i;
        Bytes data=s->requested[k];
        s->requested[k]=(Bytes){0};
        if(k>=FX_CAP && k<=FX_CAP_NORMAL && s->cap.amount<=0 &&
           !((s->knit.enabled || s->item_emission || s->dual_ramp) && k==FX_CAP_MASK))continue;
        if(k==FX_CAP_NORMAL && s->cap.normal<=0)continue;
        if(!data.n)continue;
        if(install_layer(a,&s->fx[k],data,true,true)){
            if(k==FX_CAP_NORMAL)s->cap.encoding=normal_encoding(&s->fx[k],false);
            // Both IBL_Shader_alpha and the stocking shader read A/G directly.
            // The material editor's normal conversion only replaces red.
            if(k<2)s->encoding[k]=(s->shader==SHADER_IBL_ALPHA || s->knit.enabled)?2:
                normal_encoding(&s->fx[k],s->native_cloth);
            a->edited++;
        }else a->ignored++;
    }
}

static void layer(Actor *a,Surface *s,Value store,Value map,int key,bool over){
    int id=integer(map_index(map,key),-1);
    if(id<0)return;
    char field_name[64];
    snprintf(field_name,sizeof(field_name),"_TextureID_%d",id);
    Value data=member(store,field_name);
    Image *image=over?&s->over:&s->under;
    if(!image->pixels && data.kind==BIN){
        if(install_layer(a,image,data.raw,false,true))a->overlays++;
        else a->ignored++;
    }
}
void apply_overlays(Actor *a,Value plugins){
    Value ksox=member(plugins,"KSOX");
    if(integer(item(ksox,0),-1)!=2)return;
    Value store=item(ksox,1);
    Value lookup=map_index(embedded(member(store,"Lookup")),a->slot);
    if(!lookup.kind)return;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(s->kind==BODY || s->kind==FACE || s->skin_panel){
            bool face=s->kind==FACE;
            layer(a,s,store,lookup,face?4:3,false);
            layer(a,s,store,lookup,face?2:1,true);
        }else if(s->kind==IRIS){
            bool right=strstr(s->name,"_R")!=NULL;
            layer(a,s,store,lookup,right?9:7,false);
            layer(a,s,store,lookup,right?10:8,true);
            layer(a,s,store,lookup,5,false);
            layer(a,s,store,lookup,6,true);
        }else if(s->kind==BROW || s->kind==EYELINE){
            layer(a,s,store,lookup,s->kind==BROW?20:30,false);
        }
    }
}

// Pushup v0 stores the unclothed values separately from the current
// sliders. Treat a coordinate as a layer over that base, never as an
// edit to the card. Entries can be indexed maps or standalone records.
static Value fit_fields(Value plugins){
    Value v=member(plugins,"com.deathweasel.bepinex.pushup");
    return integer(item(v,0),-1)==0?item(v,1):(Value){0};
}
static Value fit_layer(Value fields,bool top,int slot){
    const char *key=slot<0?(top?"PushupCoordinate_TopData":"PushupCoordinate_BraData"):
                          (top?"Pushup_TopData":"Pushup_BraData");
    Value layer=embedded(member(fields,key));
    if(slot>=0)layer=map_index(layer,slot);
    return integer(member(layer,"EnablePushup"),0)?layer:(Value){0};
}
static float fit_value(Value fields,const char *key,float original){
    Value x=member(fields,key);
    return x.kind==NUMBER && x.number>=-2 && x.number<=3?(float)x.number:original;
}
static float stronger(Value top,Value bra,const char *key){
    return clampf(fmaxf(fit_value(top,key,0),fit_value(bra,key,0)),0,1);
}
BodyFit outfit_fit(Value sliders,Value plugins,const Value *coordinate,int slot,unsigned worn){
    static const char *fields[]={"Size","VerticalPosition","HorizontalAngle","HorizontalPosition",
        "VerticalAngle","Depth","Roundness","AreolaDepth","NippleWidth","NippleDepth"};
    BodyFit fit={0};
    Value card=fit_fields(plugins),base=embedded(member(card,"Pushup_BodyData"));
    Value active=coordinate?fit_fields(*coordinate):card;
    if(coordinate)slot=-1;
    Value top=(worn&1)?fit_layer(active,true,slot):(Value){0};
    Value bra=(worn&4)?fit_layer(active,false,slot):(Value){0};
    if(!base.kind && !top.kind && !bra.kind)return fit;
    Value advanced=integer(member(top,"UseAdvanced"),0)?top:
                   integer(member(bra,"UseAdvanced"),0)?bra:(Value){0};
    float *x=fit.value;
    for(int i=0;i<SDL_arraysize(fields);i++){
        Value saved=item(sliders,4+i);
        if(saved.kind!=NUMBER || !isfinite(saved.number))return (BodyFit){0};
        float v=fit_value(base,fields[i],(float)saved.number);
        x[i]=fit_value(advanced,fields[i],v);
    }
    fit.active=true;
    if(advanced.kind || (!top.kind && !bra.kind))return fit;
    // Simple supports combine by maximum per control. Reducing depth
    // changes size by a tenth of the displaced depth.
    x[1]=fmaxf(x[1],stronger(top,bra,"Lift"));
    float spread=1-stronger(top,bra,"PushTogether");
    x[2]=fminf(x[2],spread);
    x[3]=fminf(x[3],spread);
    x[4]+=(.5f-x[4])*stronger(top,bra,"CenterNipples");
    float depth=fminf(x[5],1-stronger(top,bra,"Squeeze"));
    x[0]+=(x[5]-depth)/10;
    x[5]=depth;
    if(integer(member(top,"FlattenNipples"),0) || integer(member(bra,"FlattenNipples"),0))x[7]=x[9]=0;
    return fit;
}
static const char *cloth_key(int category){
    static const char *parts[]={"ct_top_parts_A","ct_top_parts_B","ct_top_parts_C"};
    static const char *names[]={"ct_clothesTop","ct_clothesBot","ct_bra","ct_shorts","ct_gloves",
                                "ct_panst","ct_socks","ct_shoes_outer"};
    if(category>=200 && category<=202)return parts[category-200];
    if(category>=210 && category<=212)return parts[category-210];
    return category>=105 && category<=112?names[category-105]:NULL;
}
void clothes_overlays(Actor *a,Value plugins,int outfit){
    Value plugin=member(plugins,"KCOX");
    int version=integer(item(plugin,0),-1);
    if(version!=1 && version!=2)return;
    Value store=embedded(member(item(plugin,1),"Overlays"));
    Value row=map_index(store,outfit<0?0:outfit);
    // Standalone coordinate cards may omit the outer coordinate map.
    if(outfit<0 && !row.kind)row=store;
    if(row.kind!=MAP)return;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        // These panels replace the underlying skin cut out by BodyMask.
        // Reapplying a garment print or mask here would cover them twice.
        if(s->skin_panel)continue;
        // A saved body mask can leave holes when the outer layer failed.
        // Only the top drives body coverage. Half wear switches the
        // active channels in the shader, including for a saved KCOX mask.
        if(s->kind==BODY && (!(a->garments&1) || (a->wear.off&1)))continue;
        if(s->kind==CLOTH && (a->garments&1) && !(a->wear.off&1)){
            const char *mask=s->category==107?"BraMask":
                (s->category==200 || s->category==210)?"InnerMask":NULL;
            if(mask){
                Value atlas=item(member(row,mask),0);
                if(atlas.kind==BIN && atlas.raw.n){
                    if(install_map(a,&s->under,atlas.raw,true))s->coverage=true;
                    else a->ignored++;
                }
            }
        }
        const char *key=s->kind==BODY?"BodyMask":s->kind==CLOTH?cloth_key(s->category):NULL;
        if(!key)continue;
        Value record=member(row,key);
        if(!record.kind && s->kind==CLOTH && s->category>=200)record=member(row,"ct_clothesTop");
        Value data=item(record,0);
        if(data.kind!=BIN || !data.raw.n)continue;
        Image *dest=s->kind==BODY?&s->mask:&s->over;
        if(!install_map(a,dest,data.raw,s->kind==BODY)){a->ignored++;continue;}
        s->clothes_map=true;
        s->replace=s->kind==CLOTH && integer(item(record,1),0)==1;
        if(s->kind==BODY)a->body_masks++;
        else a->cloth_maps++;
    }
}
