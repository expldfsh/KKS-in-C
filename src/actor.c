#include "actor.h"
#include <miniz.h>
#include "resolve.h"
#include "editor.h"

int bone(const Actor *a,const char *name) {
    for(int i=0;i<a->nb;i++)if(!strcmp(a->bones[i].name,name))return i;
    return -1;
}
// Parents precede children in the assembled bone array. This order lets
// a single forward pass propagate a local edit through every attached part.
void world_pose(Actor *a) {
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        Mat local=transform(b->pose);
        b->world=b->parent<0?local:mm(a->bones[b->parent].world,local);
    }
}
void actor_free(Actor *a){
    for(int i=0;i<a->ns;i++){
        mesh_free(&a->surfaces[i].mesh);
        free(a->surfaces[i].patch.points);
        free(a->surfaces[i].patch.indices);
        free(a->surfaces[i].patch.planes);
        for(int j=0;j<MAP_COUNT;j++)release_map(a,surface_map(a->surfaces+i,j));
    }
    free(a->surfaces);free(a->bones);free(a->grade.pixels);free(a->ramp.pixels);
    *a=(Actor){0};
}

static void mark_weights(Actor *a,const Mesh *mesh){
    for(int j=0;j<mesh->ni;j++){
        const Vertex *p=mesh->vertices+mesh->indices[j];
        for(int k=0;k<4;k++)if(p->weights[k]>.001f)
            a->bones[mesh->bones[p->joints[k]].joint].weighted=true;
    }
}
// A second, alpha-blended draw of the same accessory mesh often fills
// the cutout edges. Use the same light response as its painted hair pass.
static void hair_layers(Actor *a){
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(s->kind!=ACCESSORY || s->shader!=SHADER_ALPHA || !s->tex.ref || s->tex.ref->users<2)continue;
        for(int j=0;j<a->ns;j++){
            Surface *base=a->surfaces+j;
            if(base->shader==SHADER_HAIR && base->accessory==s->accessory && base->tex.ref==s->tex.ref &&
               base->mesh.nv==s->mesh.nv && base->mesh.ni==s->mesh.ni && base->mesh.nb==s->mesh.nb){
                s->hair_layer=true;
                break;
            }
        }
    }
}
static void refresh_visibility(Actor *a){
    bool hide=false;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(s->kind==ACCESSORY && !s->hidden && s->hide_hair){hide=true;break;}
    }
    // Only visible meshes should drive secondary motion.
    for(int i=0;i<a->nb;i++)a->bones[i].weighted=false;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(s->kind==HAIR)s->hidden=hide;
        if(!s->hidden)mark_weights(a,&s->mesh);
    }
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(!b->dynamic || b->weighted)continue;
        b->swing=b->velocity=b->particle.joint.impulse=ZERO;
        b->anchored=false;
    }
}
void toggle_accessory(Actor *a,int slot){
    if(slot<0)return;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(s->kind==ACCESSORY && s->accessory==slot)s->hidden=!s->hidden;
    }
    refresh_visibility(a);
}
// map converts prefab-local joint indices to actor indices. Shared joints
// can reuse the base rig. Keep indices across attachments because growing
// a->bones may invalidate every previously returned Bone pointer.
static bool join(Actor *a,Prefab *p,int parent,bool shared,int *map,int kind){
    if(a->nb+p->count>16384)return false;
    Bone *more=realloc(a->bones,(a->nb+p->count)*sizeof(Bone));
    if(!more)return false;
    a->bones=more;
    // The Studio head is a separate rig. Custom meshes supply the bind
    // pose for matching joints and can add their own extra controls.
    // Never bind to a namesake in the body, another renderer or garment.
    int rig=kind==ACCESSORY && !shared?body_armature(p):-1;
    int head=kind==FACE?bone(a,"p_cf_head_bone"):-1,stop=a->nb;
    for(int i=0;i<p->count;i++){
        Joint *j=p->j+i;
        if(head>=0 && i && !j->renderer){
            int k=head+1;
            while(k<stop && strcmp(a->bones[k].name,j->name))k++;
            if(k<stop){
                map[i]=k;
                a->bones[k].pose=a->bones[k].rest=j->rest;
                continue;
            }
        }
        if(rig>=0 && i>rig && j->depth<=p->j[rig].depth)rig=-1;
        int index=shared || (rig>=0 && i>=rig)?bone(a,j->name):-1;
        if(index>=0 && index<a->base){
            // The animation rig contains zeroed deformation pivots. The body
            // prefab supplies their bind transforms, shared by the outfit.
            // Keep rig sockets and reject matches across different parents.
            Bone *b=a->bones+index;
            if(kind==BODY && i && b->parent==map[j->parent] &&
               (!strncmp(j->name,"cf_d_",5) || !strncmp(j->name,"cf_s_",5) ||
                !strncmp(j->name,"cf_hit_",7)))
                b->pose=b->rest=j->rest;
            map[i]=index;
            continue;
        }
        map[i]=a->nb++;
        Bone *b=a->bones+map[i];
        *b=(Bone){.parent=i?map[j->parent]:parent,.pose=j->rest,.rest=j->rest,.shape=REST};
        strcpy(b->name,j->name);
        if(b->parent>=0){
            a->bones[b->parent].children++;
            uint32_t hash=a->bones[b->parent].path;
            if(hash)hash=(uint32_t)mz_crc32(hash,(void*)"/",1);
            b->path=(uint32_t)mz_crc32(hash,(void*)b->name,strlen(b->name));
        }
        b->dynamic=(kind==HAIR && j->depth>=3 && SDL_strcasestr(j->name,"hair")) ||
            (kind<0 && !strncmp(j->name,"cf_j_sk_",8));
    }
    return true;
}
// Classify standalone state tokens only. The b in n_top_blouse is part
// of a garment name. Common nodes outside A/B/C are shared by all states.
static int branch(const char *name){
    const char *prefix[]={"n_top_","n_bot_","n_panst_","n_bra_","n_shorts_"};
    for(int i=0;i<SDL_arraysize(prefix);i++){
        const char *s=strstr(name,prefix[i]);
        if(!s || (s!=name && s[-1]!='_'))continue;
        s+=strlen(prefix[i]);
        if(*s<'a' || *s>'c')continue;
        if(!s[1] || s[1]=='_' || s[1]=='.' || s[1]==' ')return *s-'a'+1;
    }
    return 0;
}
static int branch_at(const Prefab *p,int i){
    for(;i>0;i=p->j[i].parent){
        const char *n=p->j[i].name;
        if(strstr(n,"_emblem") || strstr(n,"_low_"))return -1;
        int group=branch(n);
        if(group)return group;
    }
    return 0;
}
bool clothing_variant(const char *name){
    return branch(name)>1 || strstr(name,"_emblem") || strstr(name,"_low_");
}
static int face_kind(const char *n,Value face,Value status) {
    if(!strcmp(n,"cf_O_tooth"))return MOUTH;
    if(!strcmp(n,"cf_O_canine"))return integer(member(face,"doubleTooth"),0)?MOUTH:-1;
    if(!strcmp(n,"o_tang"))return integer(member(status,"tongueState"),0)==0?MOUTH:-1;
    if(!strcmp(n,"cf_O_face"))return FACE;
    if(!strcmp(n,"cf_O_noseline"))return NOSE;
    if(strstr(n,"eyeline"))return EYELINE;
    if(strstr(n,"mayuge"))return BROW;
    if(strstr(n,"hitomi"))return strstr(n,"02")?IRIS:WHITE;
    return -1;
}
// A custom head can bake its liner and highlights into the same skinned
// renderer as the face. These groups share expression deltas, not skin UV
// overlays, color, opacity or the lip mask of the first material.
static int face_group(Bytes material,bool secondary){
    char name[128];
    if(!copy_text(name,sizeof(name),material))return FACE;
    if(SDL_strcasestr(name,"eyeline"))return SDL_strcasestr(name,"kage")?EYESHADE:EYELINE;
    if(SDL_strcasestr(name,"mayuge"))return BROW;
    if(SDL_strcasestr(name,"sirome"))return WHITE;
    if(SDL_strcasestr(name,"tooth") || SDL_strcasestr(name,"tang"))return MOUTH;
    return secondary?FACE_DETAIL:FACE;
}
typedef struct {
    const char *root;
    const Catalog *db;
    Bytes body_curve;
    Image bra_mask,inner_mask;
    bool torso_top,allow_bra,no_bra,show_shorts;
    Card *card;
    Actor *a;
    ModIndex index;
    Mounted *mount;
    const char *part_guid;
    Redirects redirects;
    int accessory,clothing,hair,filtered;
    // Object identities are valid for one mounted prefab only. A jacket
    // can use the same normal atlas across several skinned renderers.
    struct {Object *texture;int surface,slot;} maps[32];
    int map_count;
    Editor editor;
    SDL_AtomicInt *serial;
    int expected;
} Build;
static int editor_type(int kind){
    return kind==ACCESSORY?2:kind==CLOTH?1:kind==HAIR?3:4;
}
static int editor_slot(const Build *ctx,int type){
    return type==2?ctx->accessory:type==1?ctx->clothing:type==3?ctx->hair:0;
}
static int source_slot(const Build *ctx){
    return ctx->editor.standalone?-1:ctx->a->slot;
}
static bool cancelled(Build *ctx){
    return ctx->serial && SDL_GetAtomicInt(ctx->serial)!=ctx->expected;
}
static void missing(Actor *a,int cat,int id,const char *guid,const char *issue){
    a->missing++;
    size_t n=strlen(a->report);
    if(sizeof(a->report)-n<128)return;
    char source[72]={0};
    if(guid)SDL_utf8strlcpy(source,guid,sizeof(source));
    for(char *p=source;*p;p++)if((unsigned char)*p<32)*p=' ';
    snprintf(a->report+n,sizeof(a->report)-n,"\n%d/%d  %s  %s",cat,id,issue,source);
}
static void linked_map(Build *ctx,Unity *source,Unity *owner,Object *mat,Image *image,const char *key){
    if(image->pixels || !mat)return;
    Unity *file;
    Object *obj=linked_object(ctx->mount,owner,material_map(owner,mat,key),&file);
    if(texture_read(image,file,obj) && file!=source)ctx->a->cross_maps++;
}
// A null material binding can select a shader default. Test the actual
// property, since a broken nonzero reference still needs a diagnostic.
static bool white_diffuse(Build *ctx,Unity *owner,Object *mat){
    if(!mat)return false;
    Field ref=material_map(owner,mat,"_MainTex");
    if(ref.bytes.n<12 || number(ref) || pointer(ref))return false;
    Unity *file;
    Object *shader=linked_object(ctx->mount,owner,field(fields(owner,mat),"m_Shader"),&file);
    if(!shader || shader->type->id!=48)return false;
    Field parsed=field(fields(file,shader),"m_ParsedForm");
    Array props=array(field(field(parsed,"m_PropInfo"),"m_Props"));
    while(props.n){
        Field prop=next_field(&props);
        if(eq(string(field(prop,"m_Name")),"_MainTex"))
            return eq(string(field(field(prop,"m_DefTexture"),"m_DefaultName")),"white");
    }
    return false;
}
static void listed_texture(Build *ctx,Image *out,int cat,int id,bool shadow){
    if(id<0)return;
    int head=integer(member(ctx->card->face,"headId"),0);
    const Reference *ref=redirect(&ctx->redirects,cat,id,source_slot(ctx),-1);
    if(ref){
        Mounted m;
        bool packed=mount_part(&m,&ctx->index,ref);
        if(empty_face_map(&m.part)){unmount_part(&m);return;}
        face_map(out,packed?&m.unity:NULL,&m,&m.part,head,shadow,&ctx->a->loose);
        if(!shadow && m.matches>1)ctx->a->conflicts++;
        if(!shadow && !out->pixels)missing(ctx->a,cat,ref->slot,ref->guid,m.issue);
        unmount_part(&m);
        if(shadow || out->pixels || cat==430 || cat==414 || cat==404 || cat==407 || cat==423 || (cat>=409 && cat<=411))return;
        // A marked generic lash/brow texture prevents solid black quads.
        id=0;
    }
    const Part *map=lookup(ctx->db,cat,id);
    Unity source;
    const char *name=map?(shadow?map->eye_shadow:map->name):"";
    if(*name && strcmp(name,"0") && strcmp(map->ab,"0") && open_resource(&source,ctx->root,map->ab)){
        face_map(out,&source,NULL,map,head,shadow,&ctx->a->loose);
        unity_close(&source);
    }
}
static float unit_value(Value x,float fallback){
    return x.kind==NUMBER?clampf((float)x.number,0,1):fallback;
}
static void eye_layers(Build *ctx,Surface *s,Value face){
    bool right=strstr(s->name,"_R")!=NULL;
    Value pupil=item(member(face,"pupil"),right?1:0);
    listed_texture(ctx,&s->mask,409,integer(member(pupil,"gradMaskId"),-1),false);
    s->gradient=(V4){unit_value(member(pupil,"gradBlend"),0),
        unit_value(member(pupil,"gradOffsetY"),.5f)-.5f,4*(1-unit_value(member(pupil,"gradScale"),.5f)),0};
    float x=(right?-1:1)*.4f;
    s->glint_offset=(V4){x*(.5f-unit_value(member(face,"hlUpX"),.5f)),
        .2f*(.5f-unit_value(member(face,"hlUpY"),.5f)),
        x*(.5f-unit_value(member(face,"hlDownX"),.5f)),
        .2f*(.5f-unit_value(member(face,"hlDownY"),.5f))};
    if(ctx->a->hide_eye_glint)return;
    for(int j=0;j<2;j++){
        Value tint=member(face,j?"hlDownColor":"hlUpColor");
        float opacity=unit_value(item(tint,3),1);
        // A material override can supply the texture even if the card
        // has no built-in highlight selected for this layer.
        s->glint_color[j]=v4(vector(tint,ONE),opacity);
        if(opacity<=0)continue;
        listed_texture(ctx,&s->glint[j],410+j,integer(member(face,j?"hlDownId":"hlUpId"),-1),false);
        ctx->a->texture_bytes+=s->glint[j].size;
    }
}
static void material(Build *ctx,Unity *u,Surface *s,Unity *owner,Object *mat,Value spec,const Part *part){
    if(ctx->a->texture_bytes>=ctx->a->texture_limit*7/8)return;
    int cat=0,id=0;
    if(s->kind==BODY){
        // The body material uses UV1 and the red vertex mask for its first
        // overlay. The eye highlight sampler is free on this draw.
        Value tint=member(spec,"nipColor");
        int id=integer(member(spec,"nipId"),-1);
        float alpha=unit_value(item(tint,3),1);
        if(id>=0 && alpha>0 && tint.kind==LIST){
            listed_texture(ctx,&s->glint[0],423,id,false);
            if(s->glint[0].pixels){
                ctx->a->texture_bytes+=s->glint[0].size;
                s->glint_color[0]=v4(vector(tint,ONE),alpha);
                Value size=member(spec,"areolaSize"),gloss=member(spec,"nipGlossPower");
                s->glint_offset=(V4){size.kind==NUMBER?clampf((float)size.number,-2,3):.5f,
                    gloss.kind==NUMBER?clampf((float)gloss.number,0,4):.5f,0,0};
            }
        }
    }
    if(s->kind==IRIS){
        eye_layers(ctx,s,spec);
        cat=408;
        id=piece_id(member(spec,"pupil"),strstr(s->name,"_R")?1:0);
    }
    if(s->kind==WHITE){cat=407;id=integer(member(spec,"whiteId"),-1);}
    if(s->kind==NOSE){cat=414;id=integer(member(spec,"noseId"),-1);}
    if(s->kind==BROW){cat=406;id=integer(member(spec,"eyebrowId"),0);}
    if(s->kind==EYELINE){
        cat=strstr(s->name,"low")?413:412;
        id=integer(member(spec,cat==412?"eyelineUpId":"eyelineDownId"),0);
    }
    if(s->kind==EYESHADE){
        cat=412;
        id=integer(member(spec,"eyelineUpId"),0);
    }
    if(cat) {
        listed_texture(ctx,&s->tex,cat,id,s->kind==EYESHADE);
    }else if(s->kind==CLOTH || s->kind==FACE || (s->kind==ACCESSORY && clothing_layer(s->category)>=0)){
        if(part){
            named_texture(&s->tex,u,ctx->mount,ctx->root,part,false,&ctx->a->cross_maps,&ctx->a->loose);
            if(s->kind==FACE){
                // The face uses its own line atlas. A zero selection has no overlay.
                int line=integer(member(spec,"lipLineId"),0);
                listed_texture(ctx,&s->mask,404,line,false);
            }else named_texture(&s->mask,u,ctx->mount,ctx->root,part,true,&ctx->a->cross_maps,&ctx->a->loose);
        }
    }
    if(s->kind==EYESHADE || s->kind==FACE_DETAIL)linked_map(ctx,u,owner,mat,&s->tex,"_MainTex");
    if(s->kind==HAIR || s->kind==CLOTH || s->kind==ACCESSORY || s->kind==MOUTH){
        linked_map(ctx,u,owner,mat,&s->tex,"_MainTex");
        linked_map(ctx,u,owner,mat,&s->mask,"_ColorMask");
    }
    ctx->a->texture_bytes+=s->tex.size+s->mask.size;
}
// Hair colors come from ChaFileHair. Shadow and detail parameters
// belong to the material and may be superseded by a saved override.
static void hair_defaults(Surface *s,Unity *owner,Object *mat){
    Field props=field(fields(owner,mat),"m_SavedProperties");
    Array colors=array(field(props,"m_Colors"));
    while(colors.n){
        Field pair=next_field(&colors);
        V4 tint;
        if(eq(string(field(pair,"first")),"_ShadowColor") &&
           load_raw(field(pair,"second"),&tint,sizeof(tint)) && len(xyz(tint))<16)
            s->shadow=v4(xyz(tint),1);
    }
    Array values=array(field(props,"m_Floats"));
    while(values.n){
        Field pair=next_field(&values);
        if(eq(string(field(pair,"first")),"_ShadowExtend"))
            s->shadow_extend=clampf(real(field(pair,"second")),0,1);
    }
}
static void inherited_maps(Build *ctx,Unity *u,Surface *s,Unity *owner,Object *mat){
    // Shader changes preserve saved texture bindings. A card may replace
    // only the weave while keeping a garment's original surface normal.
    static const char *keys[]={[FX_NORMAL]="_NormalMap",[FX_NORMAL2]="_NormalMap2",
        [FX_DETAIL]="_DetailMask",[FX_RAMP]="_AnotherRamp",[FX_CAP_MASK]="_LineMask"};
    Actor *a=ctx->a;
    size_t limit=a->texture_limit*7/8;
    bool ibl=s->shader==SHADER_IBL_ALPHA;
    for(int i=0;i<=FX_CAP_MASK;i++){
        if(!keys[i] || s->requested[i].n)continue;
        if(ibl && i>FX_DETAIL)continue;
        if(s->native_cloth && i==FX_NORMAL2)continue;
        if(!ibl && !s->native_cloth && i!=FX_DETAIL && i!=FX_RAMP)continue;
        Unity *file=NULL;
        Object *obj=linked_object(ctx->mount,owner,material_map(owner,mat,keys[i]),&file);
        if(!obj)continue;
        if(i==FX_NORMAL || i==FX_NORMAL2)s->encoding[i]=2;
        for(int j=0;j<ctx->map_count;j++){
            if(ctx->maps[j].texture!=obj || ctx->maps[j].slot!=i)continue;
            s->fx[i]=a->surfaces[ctx->maps[j].surface].fx[i];
            s->fx[i].ref->users++;
            a->reused++;
            break;
        }
        if(s->fx[i].pixels || a->texture_bytes>=limit)continue;
        Image map={0};
        if(!texture_read(&map,file,obj))continue;
        if(map.size>limit-a->texture_bytes){free(map.pixels);continue;}
        if(file!=u)a->cross_maps++;
        if(ctx->map_count<SDL_arraysize(ctx->maps) && (map.ref=calloc(1,sizeof(ImageRef)))){
            *map.ref=(ImageRef){.w=map.w,.h=map.h,.users=1};
            int at=ctx->map_count++;
            ctx->maps[at].texture=obj;
            ctx->maps[at].surface=a->ns-1;
            ctx->maps[at].slot=i;
        }
        s->fx[i]=map;
        a->texture_bytes+=map.size;
    }
}
// Teeth and tongue get their own material tints, independent of skin.
static void mouth_colors(Surface *s,Unity *owner,Object *mat){
    if(!mat)return;
    Array colors=array(field(field(fields(owner,mat),"m_SavedProperties"),"m_Colors"));
    while(colors.n){
        Field pair=next_field(&colors);
        Bytes name=string(field(pair,"first"));
        int k=eq(name,"_Color")?0:eq(name,"_Color2")?1:eq(name,"_Color3")?2:-1;
        V4 tint;
        if(k>=0 && load_raw(field(pair,"second"),&tint,sizeof(tint)) && len(xyz(tint))<16)
            s->colors[k]=xyz(tint);
    }
}
// EyeLookMaterialControll scales each layer around its texture center.
// The source's transparent margins are part of the artwork.
static V4 iris_uv(Value face){
    float x=2.8f-2*unit_value(member(face,"pupilWidth"),.85f);
    float y=2.8f-2*unit_value(member(face,"pupilHeight"),.85f);
    return (V4){x,y,(1-x)*.5f,(1-y)*.5f};
}
V4 eye_offset(V4 control,V4 uv,V3 gaze){
    V3 rate=v(control.x+gaze.x,control.y-gaze.y,0);
    if(len(rate)>1)rate=unit(rate);
    float x=.1f*mixf(1,5,clampf(uv.x-1,0,1));
    float y=.1f*mixf(1,5,clampf(uv.y-1,0,1));
    return (V4){x*rate.x,-y*rate.y,control.z,0};
}
// Takes ownership of m, including hidden or rejected material groups.
static bool append_surface(Build *ctx,Unity *u,Joint *j,int renderer,int kind,int style,Value spec,
                           const Part *part,Mesh m,Field reference,bool secondary,Bytes copy){
    Actor *a=ctx->a;
    if(a->ns>=512 || m.nv+a->nv>2000000 || m.ni+a->ni>12000000){mesh_free(&m);return false;}
    Surface *surfaces=realloc(a->surfaces,(a->ns+1)*sizeof(Surface));
    if(!surfaces){mesh_free(&m);return false;}
    a->surfaces=surfaces;
    Surface *s=surfaces+a->ns++;
    *s=(Surface){.kind=style,.renderer=renderer,.mesh=m,.uv={1,1,0,0},.mask_uv={1,1,0,0},
        .cutoff=style==HAIR?.4f:style==NOSE?.37f:face_line(style)?.42f:.48f,
        .opacity=1,.normal_scale=1,.rim=.07f,.accessory=ctx->accessory,.category=part?part->category:0};
    if(kind==ACCESSORY && ctx->editor.standalone)s->accessory+=ACCESSORY_SLOTS;
    s->hide_hair=style==ACCESSORY && part && part->hide_hair && !ctx->editor.standalone;
    s->detail_strength=1;s->shadow_edge=.5f;s->shadow_extend=1;
    s->line_width=1;
    s->specular=ONE;s->normal_scale2=1;s->rim_power=2;
    s->shade=(V4){.5f,.04f,.25f,.04f};
    for(int k=0;k<FX_COUNT;k++)s->fx_uv[k]=(V4){1,1,0,0};
    strcpy(s->name,j->name);
    Unity *owner;
    Object *mat=linked_object(ctx->mount,u,reference,&owner);
    Field cloth={0};
    if(mat && (kind==CLOTH || kind==ACCESSORY || kind==HAIR || style==FACE || style==BODY)){
        Field source=fields(owner,mat);
        Array values=array(field(field(source,"m_SavedProperties"),"m_Floats"));
        while(values.n){
            Field pair=next_field(&values);
            if(eq(string(field(pair,"first")),"_LineWidthS")){
                float width=real(field(pair,"second"));
                if(isfinite(width))s->line_width=clampf(width,0,1);
            }
        }
        if(kind==CLOTH || kind==ACCESSORY){
            Unity *file=NULL;
            Object *shader=linked_object(ctx->mount,owner,field(source,"m_Shader"),&file);
            if(shader && shader->type->id==48){
                Bytes name=string(field(field(fields(file,shader),"m_ParsedForm"),"m_Name"));
                // Some garments supply their own exposed skin mesh. Its
                // ownership stays with the garment through layer changes.
                s->skin_panel=eq(name,"Shader Forge/main_skin");
                if(style==CLOTH && !copy.n && cloth_shader(name))cloth=field(source,"m_SavedProperties");
                s->studio_alpha=eq(name,"Shader Forge/main_item_studio_alpha");
                if((cloth_shader(name) && shader_kind(name)==SHADER_ALPHA) ||
                   s->studio_alpha)s->shader=SHADER_ALPHA;
            }
        }
    }
    if(secondary && kind==CLOTH && a->texture_bytes<a->texture_limit*7/8){
        linked_map(ctx,u,owner,mat,&s->tex,"_MainTex");
        linked_map(ctx,u,owner,mat,&s->mask,"_ColorMask");
    }
    material(ctx,u,s,owner,mat,spec,part);
    for(int k=0;k<3;k++){
        V3 color=a->skin;
        switch(style){
            case HAIR:color=vector(member(spec,k==0?"baseColor":k==1?"startColor":"endColor"),v(.2f,.16f,.2f));break;
            case FACE:if(k==2)color=vector(member(spec,"lipLineColor"),v(.49f,.24f,.21f));break;
            case NOSE:color=v(.43f,.23f,.19f);break;
            case WHITE:color=vector(member(spec,k?"whiteSubColor":"whiteBaseColor"),ONE);break;
            case FACE_DETAIL:case MOUTH:color=ONE;break;
            case EYESHADE:color=a->skin;break;
            case IRIS:color=vector(member(item(member(spec,"pupil"),strstr(s->name,"_R")?1:0),k?"subColor":"baseColor"),v(.25f,.3f,.4f));break;
            case EYELINE:case BROW:color=vector(member(spec,style==BROW?"eyebrowColor":"eyelineColor"),v(.15f,.1f,.1f));break;
            case CLOTH:{
                Value dyes=member(spec,"colorInfo");
                color=vector(member(item(dyes,k),"baseColor"),v(.4f,.4f,.5f));
                // The third piece of a sailor or blazer top maps its main
                // mask to the fourth dye. Older cards may lack this slot.
                if(!k && part && (part->category==202 || part->category==212))
                    color=vector(member(item(dyes,3),"baseColor"),color);
                break;
            }
            case ACCESSORY:color=vector(item(member(spec,"color"),k),ONE);break;
        }
        s->colors[k]=color;
    }
    if(style==MOUTH || style==FACE_DETAIL)mouth_colors(s,owner,mat);
    if(style==IRIS){
        s->uv=iris_uv(spec);
        Value x=member(spec,"pupilX"),y=member(spec,"pupilY"),tilt=item(member(spec,"shapeValueFace"),33);
        float side=strstr(s->name,"_R")?-1.f:1.f;
        // Keep iris paint and its separate overlay at the same center.
        float dx=x.kind==NUMBER?(.2f-.8f*clampf((float)x.number,0,1))*side:0;
        float dy=y.kind==NUMBER?clampf((float)y.number,0,1)-.5f:0;
        float angle=tilt.kind==NUMBER?(.5f-clampf((float)tilt.number,0,1))*.04f*side:0;
        s->iris=(V4){dx,dy,angle*TAU,0};
    }
    s->copy=copy.n!=0;
    Bytes material_name=s->copy?copy:object_name(owner,mat);
    // The base body material is assigned at runtime in the game.
    if(style==BODY && !material_name.n)material_name=(Bytes){(const uint8_t*)"cf_m_body",9};
    int type=editor_type(kind),slot=editor_slot(ctx,type);
    // Hair meshes can be mounted in accessory slots without any explicit
    // shader edit. Keep the accessory slot, tint and visibility semantics.
    if(style==ACCESSORY && !strncmp(j->name,"cf_hair_",8) && s->mask.pixels)
        s->shader=SHADER_HAIR;
    if(style==FACE_DETAIL && mat){
        Unity *shader_owner=NULL;
        Object *shader=linked_object(ctx->mount,owner,field(fields(owner,mat),"m_Shader"),&shader_owner);
        if(shader){
            Bytes name=string(field(field(fields(shader_owner,shader),"m_ParsedForm"),"m_Name"));
            if(shader_kind(name)==SHADER_ALPHA)s->shader=SHADER_ALPHA;
            // Some heads keep ears and the back of the neck in a second
            // main_skin group with the prefab's default tint. Apply the
            // character skin first, then honor any material-specific edit.
            if(eq(name,"Shader Forge/main_skin")){
                s->kind=FACE_SKIN;
                s->colors[0]=a->skin;
            }
        }
    }
    if(mat && (style==HAIR || s->shader==SHADER_HAIR))hair_defaults(s,owner,mat);
    bool show=editor_material(&ctx->editor,a,s,material_name,type,slot,s->mask.pixels?cloth:(Field){0});
    // A small garment may use an entire body mesh. Its prefab alpha
    // mask, independent of the dye map, selects the visible islands.
    size_t limit=a->texture_limit*7/8;
    if(show && mat && style==CLOTH && !s->skin_panel && !s->under.pixels &&
       !s->knit.enabled && !s->cap.uts && s->shader!=SHADER_IBL_ALPHA && a->texture_bytes<limit){
        Image mask={0};
        linked_map(ctx,u,owner,mat,&mask,"_AlphaMask");
        if(mask.size<=limit-a->texture_bytes){
            s->under=mask;
            a->texture_bytes+=mask.size;
        }else free(mask.pixels);
    }
    if(mat && s->render_queue<0){
        Field queue=field(fields(owner,mat),"m_CustomRenderQueue");
        if(queue.node){
            int value=number(queue);
            if(value>=0 && value<=5000)s->render_queue=value;
        }
    }
    // Body-fitted accessory decals can use an opaque displacement shader
    // on a copy of a complete stocking mesh. Without tessellation, only
    // the painted islands belong on top of the base garment.
    if(style==ACCESSORY && s->shader==SHADER_OPAQUE && s->edited && s->tex.format==4 &&
       m.nb>=4 && m.bones[0].joint<a->base && !strncmp(j->name,"o_panst_",8)){
        size_t blank=0,solid=0;
        for(size_t k=3;k<s->tex.size;k+=4){
            blank+=s->tex.pixels[k]==0;
            solid+=s->tex.pixels[k]==255;
        }
        if(blank && solid && blank+solid>s->tex.size/8){
            // Draw after the translucent base mesh even if the pattern
            // itself has fully opaque pixels at exactly the same depth.
            s->shader=SHADER_ALPHA;s->fabric_decal=true;
        }
    }
    s->lens=kind==ACCESSORY && SDL_strcasestr(j->name,"glasses_lends");
    bool decal=kind==ACCESSORY && !s->edited && !s->lens &&
        !s->tex.pixels && (m.ni<=12 || !SDL_strcasecmp(s->name,"O_nosetama")) && !white_diffuse(ctx,owner,mat);
    if(!show || s->opacity<=0)ctx->filtered++;
    if(!show || decal || s->opacity<=0 || ((style==NOSE || style==EYESHADE || (style==FACE_DETAIL && blended(s))) && !s->tex.pixels)){
        for(int k=0;k<MAP_COUNT;k++)release_map(a,surface_map(s,k));
        mesh_free(&s->mesh);a->ns--;
        if(decal && show && s->opacity>0)missing(a,part?part->category:0,part?part->id:0,ctx->part_guid,"缺失贴花纹理");
        return true;
    }
    if(mat && (s->native_cloth || s->shader==SHADER_IBL_ALPHA || style==HAIR || s->shader==SHADER_HAIR))
        inherited_maps(ctx,u,s,owner,mat);
    a->nv+=m.nv;a->ni+=m.ni;
    if(!s->copy && (type<=3 || face_line(style)) && material_name.n){
        Bytes names[8];
        int count=material_copies(&ctx->editor,material_name,type,slot,a->slot,names,SDL_arraysize(names));
        for(int i=0;i<count && a->ns<512;i++){
            Mesh extra={0};
            // m owns separate allocations and stays valid across surface
            // array reallocations. The copy is scoped to this material.
            if(!mesh_part(&extra,&m,0,m.submeshes)){a->ignored++;break;}
            if(!append_surface(ctx,u,j,renderer,kind,style,spec,part,extra,reference,secondary,names[i])){
                a->ignored++;break;
            }
        }
    }
    return true;
}
static bool same_reference(Field x,Field y){
    return x.bytes.n==12 && y.bytes.n==12 && !memcmp(x.bytes.p,y.bytes.p,12);
}
static void place_part(Bone *b,V3 offset,V3 rot,V3 scale){
    b->rest.t=add(b->rest.t,mul(offset,.01f));
    b->rest.r=qmul(b->rest.r,angles(rot.x*PI/180,rot.y*PI/180,rot.z*PI/180));
    if(len(scale)<10)b->rest.s=scale;
    b->pose=b->rest;
}
static void place_accessory(Actor *a,const Prefab *p,const int *map,Value move,bool fixed){
    // addMove stores two position/rotation/scale triplets. Applying the
    // first to the entire prefab moves both sides of paired accessories.
    int pivots[]={-1,-1};
    for(int i=0;i<p->count;i++){
        if(pivots[0]<0 && !strcmp(p->j[i].name,"N_move"))pivots[0]=i;
        if(pivots[1]<0 && !strcmp(p->j[i].name,"N_move2"))pivots[1]=i;
    }
    bool fallback=pivots[0]<0 && pivots[1]<0;
    if(fallback && !fixed)pivots[0]=0;
    for(int j=0;j<2;j++)if(pivots[j]>=0){
        if(map[pivots[j]]<a->base)continue;
        Bone *pivot=a->bones+map[pivots[j]];
        // Native N_move values are assignments. HideHair accessories use
        // identity pivots, even if a prior item left saved offsets here.
        if(fixed){pivot->pose=pivot->rest=REST;continue;}
        if(move.kind!=LIST || move.count<3*(j+1))continue;
        if(!fallback)pivot->rest=REST;
        int k=3*j;
        place_part(pivot,vector(item(move,k),ZERO),
                   vector(item(move,k+1),ZERO),vector(item(move,k+2),ONE));
    }
}
// The front length slider addresses only the serialized length pivots.
// These offsets are absolute local Y assignments relative to the component's
// captured base, not a scale on the complete hairstyle.
static void hair_length(Actor *a,Prefab *p,const int *map,Value value){
    float rate=unit_value(value,0);
    if(!rate)return;
    for(int j=0;j<p->count;j++){
        Array parts=array(field(fields(p->u,p->j[j].go),"m_Component"));
        while(parts.n){
            Object *o=object(p->u,pointer(next_field(&parts)));
            if(!o || o->type->id!=114)continue;
            Field f=fields(p->u,o);
            if(!field(f,"addLength").node)continue;
            Array refs=array(field(f,"trfLength")),base=array(field(f,"baseLength"));
            float offset=real(field(f,"addLength"))*rate;
            if(refs.n!=base.n || refs.n>p->count || !(fabsf(offset)<1))continue;
            for(int k=0;k<refs.n;k++){
                int index=joint_id(p,pointer(element(refs,k)));
                if(index<0 || map[index]<a->base)continue;
                float y=real(element(base,k))+offset;
                if(!(fabsf(y)<2))continue;
                Bone *b=&a->bones[map[index]];
                b->rest.t.y=b->pose.t.y=y;
                a->hair_pivots++;
            }
        }
    }
}
static Field face_controller(Prefab *p){
    for(int i=0;i<p->count;i++){
        Array parts=array(field(fields(p->u,p->j[i].go),"m_Component"));
        while(parts.n){
            Object *o=object(p->u,pointer(next_field(&parts)));
            if(!o || o->type->id!=114)continue;
            Field f=fields(p->u,o);
            if(field(f,"EyesCtrl").node && field(f,"MouthCtrl").node)return f;
        }
    }
    return (Field){0};
}
static void expression(Build *ctx,Field controller,Field source,Joint *j,int style,Mesh *m){
    Value status=ctx->card->status;
    int eye=integer(member(status,"eyesPtn"),0);
    int brow=integer(member(status,"eyebrowPtn"),0);
    int mouth=integer(member(status,"mouthPtn"),0);
    int pattern=(unsigned)eye<SDL_arraysize(ctx->db->eye_pattern)?ctx->db->eye_pattern[eye]:0;
    // Some heads use a single renderer for eyes, brows and mouth.
    // Each target has its own pattern table and its own open fraction.
    bool animated=style!=MOUTH && style!=BROW &&
        face_frames(m,source,field(controller,"EyesCtrl"),j->go->id,pattern,1,MORPH_LIDS);
    if(style==FACE || style==BROW)
        animated|=face_frames(m,source,field(controller,"EyebrowCtrl"),j->go->id,brow,1,MORPH_BROWS);
    if(animated)ctx->a->blink_meshes++;
    if(style==FACE || style==NOSE || style==MOUTH){
        Value open=member(status,"mouthOpenMax");
        float rate=integer(member(status,"mouthFixed"),0) && open.kind==NUMBER?
            face_open((float)open.number,1):0;
        face_frames(m,source,field(controller,"MouthCtrl"),j->go->id,mouth,rate,MORPH_MOUTH);
    }
}
static void layer_mask(Build *ctx,Unity *u,const Part *part,Image *out,const char *name,const char *bundle){
    Actor *a=ctx->a;
    if(out->pixels || !name[0] || !strcmp(name,"0") || a->texture_bytes>=a->texture_limit*7/8)return;
    Part mask=*part;
    strcpy(mask.mask,name);strcpy(mask.mask_ab,bundle);
    if(named_texture(out,u,ctx->mount,ctx->root,&mask,true,&a->cross_maps,&a->loose))
        a->texture_bytes+=out->size;
}
// The mask belongs to the outer part's bundle, but is sampled by one
// or more renderers of the inner layer. Keep dye and decal maps intact.
static void bind_coverage(Actor *a,Image *img,bool bra){
    if(!img->pixels)return;
    img->ref=calloc(1,sizeof(ImageRef));
    if(!img->ref){release_map(a,img);return;}
    img->ref->users=1;
    img->ref->mask=true;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(s->kind!=CLOTH || (bra?s->category!=107:s->category!=200 && s->category!=210))continue;
        // Keep explicit material edits. A bound outer layer replaces
        // only the prefab's default mask.
        if(s->under.ref)continue;
        release_map(a,&s->under);
        s->under=*img;s->coverage=true;
        img->ref->users++;
    }
    release_map(a,img);
}
static bool head_socket(const Actor *a,int parent);
static int attach(Build *ctx,Unity *u,const char *name,int kind,int parent,Value spec,const Part *part) {
    Prefab p;
    ctx->map_count=0;
    Actor *a=ctx->a;
    if(!prefab_read(&p,u,name))return 0;
    int *map=calloc(p.count,sizeof(int));
    int before=a->ns;
    Value hair_edits=ctx->editor.hair;
    // A garment in an accessory slot still carries a complete body skin.
    // Preserve the slot's material edits and visibility, but never parent a
    // second skeleton (sometimes exported at 100x scale) under its socket.
    int layer=kind==ACCESSORY && part?clothing_layer(part->category):ctx->clothing;
    bool wearable=kind==ACCESSORY && layer>=0;
    // A converted legwear prefab retains its skinned clothing renderers
    // but has an accessory category and independent material slot.
    bool legwear=false;
    bool body_rig=kind==ACCESSORY && body_armature(&p)>=0;
    // A reused slot can carry a hair edit from a previous accessory.
    // Treating a skinned belt as hair would create a second skeleton
    // under the waist socket and apply the waist transform twice.
    if(body_rig && !head_socket(a,parent))ctx->editor.hair=(Value){0};
    if(body_rig && !wearable){
        for(int j=0;j<p.count;j++)if(p.j[j].renderer && !strncmp(p.j[j].name,"o_panst_",8)){
            layer=clothing_layer(110);
            legwear=true;
            a->configured|=1u<<layer;
            if(a->wear.off&(1u<<layer)){ctx->filtered++;goto done;}
            break;
        }
    }
    bool garment=wearable || kind==CLOTH;
    Value hair=kind==ACCESSORY?
        map_index(ctx->editor.hair,ctx->accessory):(Value){0};
    int chain=hair.kind?HAIR:kind;
    if(!map || !join(a,&p,parent,kind==BODY || garment,map,chain))goto done;
    if(kind<0){a->base=a->nb;read_colliders(a,&p,map);goto done;}
    if(kind==HAIR || kind==ACCESSORY || kind==CLOTH){
        if(kind==HAIR)hair_length(a,&p,map,member(spec,"length"));
        // HairAccessoryCustomizer writes the accessory slot's saved length
        // to the same component as the native hair slider.
        else if(hair.kind==MAP)hair_length(a,&p,map,member(hair,"HairLength"));
        read_dynamics(a,&p,map,ctx->editor.dynamics,source_slot(ctx),kind==ACCESSORY?ctx->accessory:-1);
        if(kind!=CLOTH && integer(member(spec,"noShake"),0)){
            for(int i=0;i<p.count;i++)if(map[i]>=a->base)a->bones[map[i]].dynamic=false;
        }
    }
    Field controller=kind==FACE?face_controller(&p):(Field){0};
    if(controller.node){
        a->lid_correction=v(clampf(real(field(controller,"EyeLookUpCorrect")),0,1),
            clampf(real(field(controller,"EyeLookDownCorrect")),0,1),clampf(real(field(controller,"EyeLookSideCorrect")),0,1));
        Field blink=field(controller,"BlinkCtrl"),sync=field(field(controller,"EyebrowCtrl"),"SyncBlink");
        int frequency=number(field(blink,"BlinkFrequency"));
        float speed=real(field(blink,"BaseSpeed"));
        if(frequency>0 && frequency<=10000)a->blink_frequency=frequency;
        if(speed>0 && speed<=10)a->blink_speed=speed;
        a->independent_brow=sync.node && !number(sync);
    }
    if(kind==FACE){
        char curve[160];
        const char *suffix=strrchr(name,'_');
        snprintf(curve,sizeof(curve),"cf_anmShapeHead%s",suffix?suffix:"_00");
        // Head assets and animation tables can have unrelated names. Older
        // lists sometimes omit the table, so keep the conventional fallback.
        if(part && part->shape_anime[0] && strcmp(part->shape_anime,"0") && find_object(u,49,part->shape_anime))
            SDL_strlcpy(curve,part->shape_anime,sizeof(curve));
        Bytes data=string(field(fields(u,find_object(u,49,curve)),"m_Script"));
        shape_read(a,data,ctx->root,member(spec,"shapeValueFace"),true,(BodyFit){0});
    }
    if(kind==ACCESSORY && !wearable && !legwear)place_accessory(a,&p,map,item(member(spec,"addMove"),2),part && part->hide_hair);
    if(kind==HAIR)place_part(a->bones+map[0],vector(member(spec,"pos"),ZERO),
        vector(member(spec,"rot"),ZERO),vector(member(spec,"scl"),ONE));
    // Resolve visibility once per renderer, before choosing a wear state.
    // A hidden B group does not provide a usable half-dressed variant.
    int selected=1,type=editor_type(kind),slot=editor_slot(ctx,type);
    for(int i=0;i<p.count;i++){
        Joint *j=p.j+i;
        if(!j->renderer || !j->enabled || !j->active)continue;
        bool shadow=number(field(fields(u,j->renderer),"m_CastShadows"))==3;
        if(!renderer_visible(&ctx->editor,a,j->name,type,slot,shadow)){
            j->enabled=false;
            ctx->filtered++;
            continue;
        }
        if((garment || legwear) && branch_at(&p,i)==2){
            unsigned bit=1u<<layer;
            a->has_half|=bit;
            if(a->wear.half&bit)selected=2;
        }
    }
    for(int i=0;i<p.count && a->ns<512;i++){
        Joint *j=p.j+i;
        if(!j->renderer || !j->enabled || !j->active)continue;
        if(garment || legwear){
            int group=branch_at(&p,i);
            if(group && group!=selected)continue;
        }
        if(!j->mesh && j->mesh_ref.bytes.n>=12){
            j->mesh=linked_object(ctx->mount,u,j->mesh_ref,&j->mesh_source);
            if(!j->mesh && number(j->mesh_ref)!=0){
                missing(a,part?part->category:0,part?part->id:0,ctx->part_guid,"缺失外部网格");
                continue;
            }
        }
        if(!j->mesh)continue;
        if(kind==BODY && strcmp(j->name,"o_body_a"))continue;
        int style=kind==FACE?face_kind(j->name,spec,ctx->card->status):kind;
        if(style<0)continue;
        Mesh m;
        if(!mesh_read(&m,&p,i)){
            missing(a,part?part->category:0,part?part->id:0,ctx->part_guid,"对象或网格不支持");
            continue;
        }
        if(kind==FACE && style!=IRIS)
            expression(ctx,controller,fields(j->mesh_source?j->mesh_source:u,j->mesh),j,style,&m);
        for(int k=0;k<m.nb;k++)m.bones[k].joint=map[m.bones[k].joint];
        Array materials=array(field(fields(u,j->renderer),"m_Materials"));
        bool wearable_mesh=kind==ACCESSORY || kind==CLOTH || kind==HAIR;
        bool split=(wearable_mesh || (style==FACE && m.submeshes==materials.n)) &&
            m.submeshes>0 && materials.n>=m.submeshes && materials.n>1 &&
            materials.n<=64 && a->ns+materials.n<=512;
        // Unity can submit a second material over the last submesh. Upper
        // eyelashes use this for an independently painted shadow layer.
        if(style==EYELINE && m.submeshes==1 && materials.n==2 && a->ns<511){
            Mesh extra={0};
            bool shadow=mesh_part(&extra,&m,0,1);
            if(!append_surface(ctx,u,j,map[i],kind,style,spec,part,m,element(materials,0),false,(Bytes){0})){
                mesh_free(&extra);break;
            }
            if(shadow && !append_surface(ctx,u,j,map[i],kind,EYESHADE,spec,part,extra,element(materials,1),true,(Bytes){0}))break;
            continue;
        }
        if(!split){
            if(!append_surface(ctx,u,j,map[i],kind,style,spec,part,m,element(materials,0),false,(Bytes){0}))break;
            continue;
        }
        for(int first=0,end;first<materials.n;first=end){
            Field ref=element(materials,first);
            end=first+1;
            // Extra material slots are additional passes on the last
            // submesh. Never merge one into the preceding index range.
            while(end<m.submeshes && same_reference(ref,element(materials,end)))end++;
            // A null primary binding can still use the catalog atlas. A
            // null slot beyond the final submesh has no pass of its own.
            if(kind==CLOTH && first>=m.submeshes && ref.bytes.n==12 &&
               !number(ref) && !pointer(ref))continue;
            int begin=SDL_min(first,m.submeshes-1),stop=SDL_min(end,m.submeshes);
            if(m.ends && m.ends[stop-1]==(begin?m.ends[begin-1]:0))continue;
            Mesh group;
            if(!mesh_part(&group,&m,begin,stop)){
                missing(a,part?part->category:0,part?part->id:0,ctx->part_guid,"对象或网格不支持");
                break;
            }
            int draw_style=style;
            if(style==FACE){
                Unity *owner=NULL;
                Object *mat=linked_object(ctx->mount,u,ref,&owner);
                draw_style=face_group(object_name(owner,mat),first>0 && !same_reference(ref,element(materials,0)));
            }
            if(!append_surface(ctx,u,j,map[i],kind,draw_style,spec,part,group,ref,first>0,(Bytes){0}))break;
        }
        mesh_free(&m);
    }
    // Do not cut the underlying mesh when the covering part failed.
    if(kind==CLOTH && ctx->clothing==0 && part && a->ns>before){
        int cat=part->category;
        if(cat==105 || cat==200 || cat==210){
            for(int i=0;i<before;i++)if(a->surfaces[i].kind==BODY)
                layer_mask(ctx,u,part,&a->surfaces[i].mask,part->body_mask,part->body_mask_ab);
            layer_mask(ctx,u,part,&ctx->bra_mask,part->bra_mask,part->bra_mask_ab);
        }
        if(cat==201 || cat==211)
            layer_mask(ctx,u,part,&ctx->inner_mask,part->inner_mask,part->inner_mask_ab);
        // A modular uniform can consist solely of a collar and a bow.
        // Only a successfully assembled torso piece implies coverage.
        ctx->torso_top|=cat==105 || cat==200 || cat==210;
        ctx->no_bra|=part->not_bra;
        ctx->allow_bra|=part->bra_flag || ctx->bra_mask.pixels!=NULL;
    }
    // A skirt or sheer overlay can explicitly leave the layer below it
    // visible. Missing metadata retains the old coverage fallback.
    if(kind==CLOTH && part && part->category==106 && a->ns>before)
        ctx->show_shorts=part->show_shorts;
    if(kind==CLOTH && part && part->category==107)
        for(int i=before;i<a->ns;i++)a->surfaces[i].bra_atlas=part->bra_atlas;
    if(legwear && a->ns>before)a->garments|=1u<<layer;
    if(selected==2 && a->ns>before)a->partial|=1u<<layer;
done:
    ctx->editor.hair=hair_edits;
    free(map);prefab_free(&p);
    return kind<0?a->base:a->ns-before;
}
static bool piece(Build *ctx,int cat,int id,int style,int parent,Value spec) {
    if(cancelled(ctx))return false;
    const Reference *ref=redirect(&ctx->redirects,cat,id,source_slot(ctx),ctx->accessory);
    int previous_missing=ctx->a->missing,filtered=ctx->filtered;
    if(ref){
        Mounted m;
        bool ok=mount_part(&m,&ctx->index,ref);
        if(!strcmp(m.part.name,"p_dummy")){unmount_part(&m);return false;}
        if(m.matches>1)ctx->a->conflicts++;
        ctx->mount=&m;ctx->part_guid=ref->guid;
        int count=ok?attach(ctx,&m.unity,m.part.name,style,parent,spec,&m.part):0;
        ctx->mount=NULL;ctx->part_guid=NULL;
        if(!count && ctx->filtered==filtered && previous_missing==ctx->a->missing)missing(ctx->a,cat,ref->slot,ref->guid,m.issue);
        unmount_part(&m);
        if(count){ctx->a->custom++;return true;}
        return false;
    }
    const Part *part=lookup(ctx->db,cat,id);
    Unity u;
    if(part && !strcmp(part->name,"p_dummy"))return false;
    // A stock bundle can fail to open intermittently even when the same
    // catalog entry just worked in another slot. Reopen it once, and only
    // before the actor has acquired any joints, surfaces or diagnostics.
    int joints=ctx->a->nb;
    for(int attempt=0;part && attempt<2 && !cancelled(ctx);attempt++){
        if(attempt)ctx->a->retries++;
        if(!open_resource(&u,ctx->root,part->ab))continue;
        int count=attach(ctx,&u,part->name,style,parent,spec,part);
        unity_close(&u);
        if(count)return true;
        if(ctx->a->nb!=joints || ctx->a->missing!=previous_missing)break;
    }
    if(ctx->filtered==filtered && previous_missing==ctx->a->missing)missing(ctx->a,cat,id,NULL,part?"原版资源或网格不可读":"无原版列表行");
    return false;
}
// The face controller converts the interpolated opening to whole percent
// before assigning complementary weights to the open and closed frames.
float face_open(float maximum,float rate){
    return (int)(clampf(maximum,0,1)*clampf(rate,0,1)*100)*.01f;
}
static float opening(Value status,const char *key,float limit){
    Value x=member(status,key);
    return x.kind==NUMBER && x.number>=0 && x.number<=1?fminf((float)x.number,limit):limit;
}
static bool body_and_rig(Build *ctx,Bytes *script){
    Actor *a=ctx->a;
    Unity u;
    bool studio=open_resource(&u,ctx->root,"studio/base/00.unity3d");
    bool rig=studio && attach(ctx,&u,"p_cf_body_bone",-1,-1,(Value){0},NULL);
    Unity base;
    bool ok=open_resource(&base,ctx->root,"chara/oo_base.unity3d");
    if(ok){
        // Non-Studio installations retain the character rig fallback.
        if(!rig)rig=attach(ctx,&base,"p_cf_body_bone",-1,-1,(Value){0},NULL)!=0;
        ok=rig && attach(ctx,&base,"p_cf_body_00",BODY,0,ctx->card->body,NULL);
        // Coverage and actual half-wear are known only after loading the
        // garments. Keep the small curve table, not the entire body bundle.
        Bytes data=string(field(fields(&base,find_object(&base,49,"cf_anmShapeBody")),"m_Script"));
        if(ok && data.n && data.n<=8u<<20){
            uint8_t *copy=malloc(data.n);
            if(copy)*script=(Bytes){memcpy(copy,data.p,data.n),data.n};
            else ok=false;
        }
        unity_close(&base);
    }
    int parent=bone(a,"cf_s_head");
    Prefab p;
    if(studio && ok && parent>=0 && prefab_read(&p,&u,"p_cf_head_bone")){
        int *map=calloc(p.count,sizeof(int));
        if(map && join(a,&p,parent,false,map,FACE))
            read_eye_rig(a,&u,&p,ctx->card->status);
        free(map);
        prefab_free(&p);
    }
    if(studio)unity_close(&u);
    return ok && parent>=0;
}
// The same accessory category can contain a wig, a pair of ears or a
// garment. Follow the socket up the actual rig instead of guessing by ID.
static bool head_socket(const Actor *a,int parent){
    for(int i=parent;i>=0;i=a->bones[i].parent){
        const char *name=a->bones[i].name;
        if(!strcmp(name,"cf_j_head") || !strcmp(name,"cf_s_head"))return true;
    }
    return false;
}
typedef enum { ALL_PROPS, HEAD_PROPS, BODY_PROPS } PropSelection;
static void attach_accessories(Build *ctx,Value list,PropSelection selection){
    Actor *a=ctx->a;
    for(size_t i=0;i<list.count && i<ACCESSORY_SLOTS && !cancelled(ctx);i++){
        Value spec=unpack(&list.raw);
        int cat=integer(member(spec,"type"),120);
        if(cat==120)continue;
        int id=integer(member(spec,"id"),-1);
        int layer=clothing_layer(cat);
        if(layer>=0){
            if(selection==HEAD_PROPS)continue;
            unsigned bit=1u<<layer;
            a->configured|=bit;
            if(a->wear.off&bit)continue;
            ctx->clothing=layer;
            ctx->accessory=(int)i;
            if(piece(ctx,cat,id,ACCESSORY,0,spec))a->garments|=bit;
            continue;
        }
        char key[128];
        int parent=copy_text(key,sizeof(key),member(spec,"parentKey").raw)?bone(a,key):-1;
        if(selection!=ALL_PROPS && head_socket(a,parent)!=(selection==HEAD_PROPS))continue;
        if(parent<0){missing(a,cat,id,NULL,"未找到配件挂点");continue;}
        ctx->accessory=(int)i;
        piece(ctx,cat,id,ACCESSORY,parent,spec);
    }
    ctx->accessory=-1;
}
static float print_parameter(Value v,float fallback){
    // Some cards extend the normal slider range, including negative scales.
    return v.kind==NUMBER && isfinite(v.number)?clampf((float)v.number,-16,16):fallback;
}
static void clothing_patterns(Build *ctx,Value clothes){
    // Ordinary cloth has no eye highlights or UTS shade maps. Reuse their
    // bindings so the fragment pass stays within sixteen sampled textures.
    static const int slots[]={MAP_GLINT_UP,MAP_GLINT_DOWN,MAP_SHADE1};
    Actor *a=ctx->a;
    size_t limit=a->texture_limit*7/8;
    // All clothing layers in this assembly share one coordinate. Read each
    // distinct pattern once, even when a garment has many submeshes.
    struct {int id;Image image;} cache[LAYER_COUNT*4]={0};
    int count=0;
    for(int i=0;i<a->ns && !cancelled(ctx);i++){
        Surface *s=&a->surfaces[i];
        if(s->kind!=CLOTH || !s->mask.pixels || s->skin_panel || s->replace || s->edited ||
           s->cap.uts || s->knit.enabled || s->item_emission || s->shader==SHADER_IBL_ALPHA)continue;
        int layer=clothing_layer(s->category);
        if(layer<0)continue;
        Value dyes=member(item(clothes,layer),"colorInfo");
        for(int k=0;k<3;k++){
            bool trim=!k && (s->category==202 || s->category==212) && dyes.count>=4;
            Value info=item(dyes,trim?3:k),ink=member(info,"patternColor");
            int id=integer(member(info,"pattern"),0);
            float strength=unit_value(item(ink,3),1);
            if(id<=0 || strength<=0)continue;
            Image *dst=surface_map(s,slots[k]);
            if(dst->pixels || (k==2 && s->requested[FX_SHADE1].n))continue;
            int at=0;
            while(at<count && cache[at].id!=id)at++;
            if(at==count){
                if(count>=SDL_arraysize(cache) || a->texture_bytes>=limit)continue;
                cache[count++].id=id;
                Image img={0};
                listed_texture(ctx,&img,430,id,false);
                if(!img.pixels)continue;
                if(img.size>limit-a->texture_bytes || !(img.ref=calloc(1,sizeof(ImageRef)))){
                    free(img.pixels);a->ignored++;continue;
                }
                img.ref->w=img.w;img.ref->h=img.h;
                a->texture_bytes+=img.size;
                cache[at].image=img;
            }
            if(!cache[at].image.pixels)continue;
            *dst=cache[at].image;
            if(dst->ref->users++)a->reused++;
            Value tiling=member(info,"tiling"),offset=member(info,"offset");
            float x=20-19*print_parameter(item(tiling,0),0);
            float y=20-19*print_parameter(item(tiling,1),0);
            float u=2*print_parameter(item(offset,0),.5f)-1;
            float v=2*print_parameter(item(offset,1),.5f)-1;
            s->prints[k]=(DyePattern){.id=id,.ink=v4(vector(ink,ONE),strength),
                .uv={x,y,x*u-.5f,y*v-.5f},.angle=TAU*(print_parameter(member(info,"rotate"),.5f)-.5f)};
        }
    }
}
static bool build_actor(Build *job,const Card *trial,Redirects trial_refs){
    Build ctx=*job;
    Actor *a=ctx.a;
    Card *card=ctx.card;
    Outfit o=trial?trial->slots[0]:card->slots[a->slot];
    // ChaControl caps only the eye controller's OpenMax. Brows have
    // their own range, even when both are driven by the same blink.
    float eyes=opening(card->status,"eyesOpenMax",.92f);
    a->no_blink=!integer(member(card->status,"eyesBlink"),1);
    Value ext=member(card->plugins,"com.deathweasel.bepinex.eyecontrol");
    if(integer(item(ext,0),-1)==0){
        Value data=item(ext,1);
        if(member(data,"EyeOpenMax").kind==NUMBER)eyes=opening(data,"EyeOpenMax",.92f);
        if(integer(member(data,"DisableBlinking"),0))a->no_blink=true;
    }
    float brow=opening(card->status,"eyebrowOpenMax",1);
    a->rest_lids=1-eyes;
    a->rest_brow=1-brow;
    a->eyelids[0]=a->eyelids[1]=1-face_open(eyes,1);
    a->brow=1-face_open(brow,1);
    a->hide_eye_glint=integer(member(card->status,"hideEyesHighlight"),0)!=0;
    a->skin=vector(member(card->body,"skinMainColor"),v(1,.84f,.77f));
    a->failure=BAD_BODY;
    if(!body_and_rig(&ctx,&job->body_curve))return false;
    int head=bone(a,"cf_s_head");
    a->failure=BAD_HEAD;
    if(!piece(&ctx,100,integer(member(card->face,"headId"),-1),FACE,head,card->face))return false;
    bool face=false;
    for(int i=0;i<a->ns;i++)face|=a->surfaces[i].kind==FACE;
    if(!face)return false;
    int crown=bone(a,"cf_J_FaceUp_ty");
    for(int i=0;i<4;i++){
        ctx.hair=i;
        int id=piece_id(card->hair,i);
        if(id>=0)piece(&ctx,101+i,id,HAIR,crown>=0?crown:head,item(card->hair,i));
    }
    if(trial){
        // Some cards put the *entire* hairstyle in an accessory slot.
        // Finish the head using the character's own material and part tables
        // before switching to the standalone coordinate for the body.
        attach_accessories(&ctx,card->slots[a->slot].accessories,HEAD_PROPS);
        ctx.redirects=trial_refs;
        ctx.editor=editor_read(trial->plugins,-1);
    }
    // Each garment is optional. An empty stock entry or a missing redirect
    // must never replace the chosen coordinate or discard the shared body.
    for(int i=0;i<LAYER_COUNT && !cancelled(&ctx);i++){
        unsigned bit=1u<<i;
        if(!(ALL_LAYERS&bit))continue;
        int id=piece_id(o.clothes,i),cat=clothes_category(i);
        const Reference *replacement=redirect(&ctx.redirects,cat,id,source_slot(&ctx),-1);
        if(id>0 || replacement)a->configured|=bit;
        if(a->wear.off&bit)continue;
        unsigned outer=a->garments & ~a->partial;
        if(i==2 && (outer&1) && (ctx.no_bra || (ctx.torso_top && !ctx.allow_bra)))continue;
        if(i==3 && (outer&2) && !ctx.show_shorts)continue;
        ctx.clothing=i;
        int before=a->ns;
        if(!i && (id==1 || id==2) && o.sub.count>=3 && !replacement){
            for(int k=0;k<3;k++){
                int sub=integer(item(o.sub,k),-1),cat=(id==1?200:210)+k;
                if(sub>=0)piece(&ctx,cat,sub,CLOTH,0,item(o.clothes,0));
            }
        }else if(id>=0)piece(&ctx,cat,id,CLOTH,0,item(o.clothes,i));
        if(a->ns>before)a->garments|=1u<<i;
    }
    bind_coverage(a,&ctx.bra_mask,true);
    bind_coverage(a,&ctx.inner_mask,false);
    attach_accessories(&ctx,o.accessories,trial?BODY_PROPS:ALL_PROPS);
    // Resolve garment-dependent body adjustments after attachment. A requested
    // layer may have been absent, hidden or replaced by its half-dressed variant.
    Value sliders=member(card->body,"shapeValueBody");
    BodyFit fit=outfit_fit(sliders,card->plugins,trial?&trial->plugins:NULL,a->slot,a->garments & ~a->partial);
    shape_read(a,job->body_curve,ctx.root,sliders,false,fit);
    if(integer(member(card->body,"typeBone"),0)){
        Unity table;
        bool applied=false;
        if(open_resource(&table,ctx.root,"list/shapecorrect/shapecorrect.unity3d")){
            Object *record=find_object(&table,49,"shapecorrect");
            applied=correct_head(a,string(field(fields(&table,record),"m_Script")));
            unity_close(&table);
        }
        if(!applied)a->ignored++;
    }
    if(a->garments)clothes_overlays(a,trial?trial->plugins:card->plugins,source_slot(&ctx));
    apply_overlays(a,card->plugins);
    load_details(a);
    if(a->garments)clothing_patterns(&ctx,o.clothes);
    abmx(a,card->plugins);
    customize_pose(a);
    world_pose(a);
    update_gaze(a,1);
    hair_layers(a);
    refresh_visibility(a);
    bind_panels(a);
    fit_crown(a);
    return !cancelled(&ctx);
}
static void studio_ramp(const char *root,const Catalog *db,Actor *a){
    a->light=db->light;
    const Part *entry=lookup(db,432,db->light.ramp);
    if(!entry)entry=lookup(db,432,1);
    Unity u={0};
    if(!entry || !open_resource(&u,root,entry->ab))return;
    Object *o=find_object(&u,28,entry->name);
    if(o){
        Field tex=fields(&u,o);
        if(number(field(tex,"m_Width"))<=4096 && number(field(tex,"m_Height"))<=256)
            texture_read(&a->ramp,&u,o);
    }
    unity_close(&u);
}
// Scene filter zero is selected from the installation's own table.
// Missing studio data must not prevent opening a character.
static void studio_grade(const char *root,Image *out){
    Unity u={0};
    if(!open_resource(&u,root,"studio/info/00.unity3d"))return;
    Object *info=find_object(&u,114,"Filter_00");
    char ab[160]={0},name[128]={0};
    if(info){
        Array rows=array(field(fields(&u,info),""));
        for(int i=0;rows.n && i<4096;i++){
            Array cells=array(field(next_field(&rows),""));
            if(cells.n<4 || !eq(string(next_field(&cells)),"0"))continue;
            next_field(&cells);
            Bytes path=string(next_field(&cells)),asset=string(next_field(&cells));
            if(!copy_text(ab,sizeof(ab),path) || !copy_text(name,sizeof(name),asset))ab[0]=0;
            break;
        }
    }
    unity_close(&u);
    if(!ab[0] || !name[0] || !open_resource(&u,root,ab))return;
    Object *o=find_object(&u,28,name);
    if(o){
        Field f=fields(&u,o);
        int width=number(field(f,"m_Width")),size=number(field(f,"m_Height"));
        if(size>=2 && size<=64 && width==size*size && texture_read(out,&u,o) && out->format!=4){
            free(out->pixels);*out=(Image){0};
        }
    }
    unity_close(&u);
}
bool assemble_job(Actor *a,const char *root,const Catalog *db,Card *card,int slot,const Card *trial,
                  Wear wear,SDL_AtomicInt *serial,int expected){
    *a=(Actor){.wear=wear,.slot=slot,.slots=card->count,.legacy=card->legacy,.failure=BAD_SLOT};
    if(slot<0 || slot>=card->count || integer(member(card->parameter,"sex"),-1)!=1)return false;
    if(trial && (trial->count!=1 || !trial->slots || trial->face.kind))return false;
    Build ctx={.root=root,.db=db,.card=card,.a=a,.accessory=-1,.serial=serial,.expected=expected};
    // Bound decoded memory per actor. A pending outfit coexists with the
    // active model, upload staging buffers and the GPU copies.
    int ram=SDL_GetSystemRAM();
    a->texture_limit=(size_t)(ram>=15360?768:ram>=7680?512:256)<<20;
    ctx.editor=editor_read(card->plugins,slot);
    void *selected=editor_select(&ctx.editor,slot);
    a->failure=BAD_RESOLVER;
    bool ok=redirects_read(&ctx.redirects,card->resolver);
    Redirects trial_refs={0};
    if(ok && trial)ok=redirects_read(&trial_refs,trial->resolver);
    if(ok && (ctx.redirects.count || trial_refs.count)){
        a->failure=BAD_INDEX;
        ok=mod_cached(&ctx.index,root,serial,expected);
    }
    if(ok)ok=build_actor(&ctx,trial,trial_refs);
    free((void*)ctx.body_curve.p);
    if(ok){studio_grade(root,&a->grade);studio_ramp(root,db,a);}
    if(cancelled(&ctx)){a->failure=CANCELLED_JOB;ok=false;}
    else if(ok)a->failure=ASSEMBLED;
    free(selected);
    free(trial_refs.refs);free(ctx.redirects.refs);mod_free(&ctx.index);
    return ok;
}
bool assemble(Actor *a,const char *root,const Catalog *db,Card *card,int slot){
    return assemble_job(a,root,db,card,slot,NULL,(Wear){0},NULL,0);
}
