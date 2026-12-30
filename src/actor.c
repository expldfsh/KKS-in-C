#include "actor.h"
#include <miniz.h>
#include "resolve.h"
#include "editor.h"

int bone(const Actor *a,const char *name) {
    for(int i=0;i<a->nb;i++)if(!strcmp(a->bones[i].name,name))return i;
    return -1;
}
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
        free(a->surfaces[i].over.pixels);free(a->surfaces[i].under.pixels);
        free(a->surfaces[i].tex.pixels);free(a->surfaces[i].mask.pixels);
    }
    free(a->surfaces);free(a->bones);
    *a=(Actor){0};
}

static void mark_weights(Actor *a,const Mesh *mesh){
    for(int j=0;j<mesh->nv;j++){
        const Vertex *p=mesh->vertices+j;
        for(int k=0;k<4;k++)if(p->weights[k]>.001f)
            a->bones[mesh->bones[p->joints[k]].joint].weighted=true;
    }
}
void toggle_accessory(Actor *a,int slot){
    if(slot<0)return;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(s->kind==ACCESSORY && s->accessory==slot)s->hidden=!s->hidden;
    }
    for(int i=a->base;i<a->nb;i++)if(a->bones[i].dynamic)a->bones[i].weighted=false;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(!s->hidden)mark_weights(a,&s->mesh);
    }
}
static bool join(Actor *a,Prefab *p,int parent,bool shared,int *map,int kind){
    if(a->nb+p->count>16384)return false;
    Bone *more=realloc(a->bones,(a->nb+p->count)*sizeof(Bone));
    if(!more)return false;
    a->bones=more;
    for(int i=0;i<p->count;i++){
        Joint *j=p->j+i;
        int index=shared?bone(a,j->name):-1;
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
            uint32_t hash=a->bones[b->parent].path;
            if(hash)hash=(uint32_t)mz_crc32(hash,(void*)"/",1);
            b->path=(uint32_t)mz_crc32(hash,(void*)b->name,strlen(b->name));
        }
        b->dynamic=(kind==HAIR && j->depth>=3 && SDL_strcasestr(j->name,"hair")) ||
            (kind<0 && !strncmp(j->name,"cf_j_sk_",8));
    }
    return true;
}
bool clothing_variant(const char *name){
    // A parent like n_bot_cheer is the entire model, not state C.
    const char *tokens[]={"n_top_b","n_top_c","n_bot_b","n_bot_c"};
    for(int i=0;i<4;i++){
        const char *match=strstr(name,tokens[i]);
        if(!match || (match>name && match[-1]!='_'))continue;
        char next=match[strlen(tokens[i])];
        if(!next || next=='_' || next=='.' || next==' ')return true;
    }
    return strstr(name,"_emblem") || strstr(name,"_low_");
}
static bool variant(Prefab *p,int i) {
    for(;i>0;i=p->j[i].parent){
        const char *n=p->j[i].name;
        if(clothing_variant(n))return true;
    }
    return false;
}
static int face_kind(const char *n) {
    if(!strcmp(n,"cf_O_face"))return FACE;
    if(strstr(n,"eyeline"))return EYELINE;
    if(strstr(n,"mayuge"))return BROW;
    if(strstr(n,"hitomi"))return strstr(n,"02")?IRIS:WHITE;
    return -1;
}
typedef struct {
    const char *root;
    const Catalog *db;
    Card *card;
    Actor *a;
    ModIndex index;
    Mounted *mount;
    const char *part_guid;
    Redirects redirects,trial;
    int accessory,clothing,hair;
    Editor editor,trial_editor;
    bool override,onepiece;
    SDL_AtomicInt *serial;
    int expected;
} Build;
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
static void material(Build *ctx,Unity *u,Surface *s,Unity *owner,Object *mat,Value spec,const Part *part){
    if(ctx->a->texture_bytes>(192u<<20))return;
    int cat=0,id=0;
    if(s->kind==IRIS){
        cat=408;
        id=piece_id(member(spec,"pupil"),strstr(s->name,"_R")?1:0);
    }
    if(s->kind==BROW){cat=406;id=integer(member(spec,"eyebrowId"),0);}
    if(s->kind==EYELINE){
        cat=strstr(s->name,"low")?413:412;
        id=integer(member(spec,cat==412?"eyelineUpId":"eyelineDownId"),0);
    }
    if(cat) {
        const Reference *ref=redirect(&ctx->redirects,cat,id,ctx->a->slot,-1);
        if(ref){
            Mounted m;
            bool packed=mount_part(&m,&ctx->index,ref);
            if(mounted_png(&m,&s->tex,m.part.ab,m.part.name))ctx->a->loose++;
            else if(packed)texture_read(&s->tex,&m.unity,find_asset(&m.unity,28,m.part.name));
            if(m.matches>1)ctx->a->conflicts++;
            if(!s->tex.pixels)missing(ctx->a,cat,ref->slot,ref->guid,m.issue);
            unmount_part(&m);
            if(s->tex.pixels){ctx->a->texture_bytes+=s->tex.size;return;}
            // A marked generic lash/brow texture prevents solid black quads.
            id=0;
        }
        const Part *map=lookup(ctx->db,cat,id);
        Unity source;
        if(map && open_resource(&source,ctx->root,map->ab)){
            texture_read(&s->tex,&source,find_asset(&source,28,map->name));
            unity_close(&source);
        }
    }else if(s->kind==CLOTH || s->kind==FACE){
        if(part){
            named_texture(&s->tex,u,ctx->mount,ctx->root,part,false,&ctx->a->cross_maps,&ctx->a->loose);
            named_texture(&s->mask,u,ctx->mount,ctx->root,part,true,&ctx->a->cross_maps,&ctx->a->loose);
        }
    }
    if(s->kind==HAIR || s->kind==CLOTH || s->kind==ACCESSORY){
        linked_map(ctx,u,owner,mat,&s->tex,"_MainTex");
        linked_map(ctx,u,owner,mat,&s->mask,"_ColorMask");
    }
    ctx->a->texture_bytes+=s->tex.size+s->mask.size;
}
// Some custom irises use half-size artwork centered in a transparent
// canvas. Estimate only centered, compact images. Leave full, off-center
// or compressed artwork alone and let explicit editor UVs take precedence.
static V4 iris_uv(Image image,Value face){
    V4 uv={1,1,0,0};
    int w=image.w,h=image.h;
    if(!image.pixels || image.format!=4 || w<32 || h<32)return uv;
    int step=SDL_max(1,SDL_max(w,h)/512);
    int l=w,r=-1,t=h,b=-1;
    for(int y=0;y<h;y+=step)for(int x=0;x<w;x+=step){
        if(image.pixels[((size_t)y*w+x)*4+3]<115)continue;
        l=SDL_min(l,x);r=SDL_max(r,x);t=SDL_min(t,y);b=SDL_max(b,y);
    }
    float width=(r-l+step)/(float)w,height=(b-t+step)/(float)h;
    if(width<.11f || height<.15f || width>.28f || height>.42f ||
       abs(l+r-w)>w/10 || abs(t+b-h)>h/10)return uv;
    Value x=member(face,"pupilWidth"),y=member(face,"pupilHeight");
    float sx=x.kind==NUMBER?clampf((float)x.number,0,1):.5f;
    float sy=y.kind==NUMBER?clampf((float)y.number,0,1):.5f;
    uv.x=clampf(width/(.24f+.14f*sx),.45f,1);
    uv.y=clampf(height/(.36f+.22f*sy),.45f,1);
    uv.z=(1-uv.x)*.5f;uv.w=(1-uv.y)*.5f;
    return uv;
}
// Takes ownership of m, including hidden or rejected material groups.
static bool append_surface(Build *ctx,Unity *u,Joint *j,int kind,int style,Value spec,
                           const Part *part,Mesh m,Field reference,bool secondary){
    Actor *a=ctx->a;
    if(m.nv+a->nv>2000000 || m.ni+a->ni>12000000){mesh_free(&m);return false;}
    Surface *surfaces=realloc(a->surfaces,(a->ns+1)*sizeof(Surface));
    if(!surfaces){mesh_free(&m);return false;}
    a->surfaces=surfaces;
    Surface *s=surfaces+a->ns++;
    *s=(Surface){.kind=style,.mesh=m,.uv={1,1,0,0},.mask_uv={1,1,0,0},
        .cutoff=style==HAIR?.4f:.48f,.opacity=1,.rim=.07f,.outline=1,.accessory=ctx->accessory,.category=part?part->category:0};
    strcpy(s->name,j->name);
    Unity *owner;
    Object *mat=linked_object(ctx->mount,u,reference,&owner);
    if(secondary && kind==CLOTH && a->texture_bytes<=(192u<<20)){
        linked_map(ctx,u,owner,mat,&s->tex,"_MainTex");
        linked_map(ctx,u,owner,mat,&s->mask,"_ColorMask");
    }
    material(ctx,u,s,owner,mat,spec,part);
    for(int k=0;k<3;k++){
        V3 color=a->skin;
        switch(style){
            case HAIR:color=vector(member(spec,k==0?"baseColor":k==1?"startColor":"endColor"),v(.2f,.16f,.2f));break;
            case WHITE:color=ONE;break;
            case IRIS:color=vector(member(item(member(spec,"pupil"),strstr(s->name,"_R")?1:0),"baseColor"),v(.25f,.3f,.4f));break;
            case EYELINE:case BROW:color=vector(member(spec,style==BROW?"eyebrowColor":"eyelineColor"),v(.15f,.1f,.1f));break;
            case CLOTH:color=vector(member(item(member(spec,"colorInfo"),k),"baseColor"),v(.4f,.4f,.5f));break;
            case ACCESSORY:color=vector(item(member(spec,"color"),k),ONE);break;
        }
        s->colors[k]=color;
    }
    if(style==IRIS)s->uv=iris_uv(s->tex,spec);
    Bytes material_name=object_name(owner,mat);
    int type=kind==ACCESSORY?2:kind==CLOTH?1:kind==HAIR?3:4;
    int slot=type==2?ctx->accessory:type==1?ctx->clothing:type==3?ctx->hair:0;
    Editor *active_editor=ctx->override && type<=2?&ctx->trial_editor:&ctx->editor;
    bool show=editor_apply(active_editor,a,s,material_name,type,slot);
    s->lens=kind==ACCESSORY && SDL_strcasestr(j->name,"glasses_lends");
    bool decal=kind==ACCESSORY && !s->edited && !s->lens &&
        !s->tex.pixels && (m.ni<=12 || !SDL_strcasecmp(s->name,"O_nosetama"));
    if(!show || decal || s->opacity<=0){
        a->texture_bytes-=s->tex.size+s->mask.size+s->under.size;
        free(s->under.pixels);
        free(s->tex.pixels);free(s->mask.pixels);
        mesh_free(&s->mesh);a->ns--;
        if(decal)missing(a,part?part->category:0,part?part->id:0,ctx->part_guid,"缺失贴花纹理");
        return true;
    }
    mark_weights(a,&m);
    a->nv+=m.nv;a->ni+=m.ni;
    return true;
}
static bool same_reference(Field x,Field y){
    return x.bytes.n==12 && y.bytes.n==12 && !memcmp(x.bytes.p,y.bytes.p,12);
}
static int attach(Build *ctx,Unity *u,const char *name,int kind,int parent,Value spec,const Part *part) {
    Prefab p;
    Actor *a=ctx->a;
    if(kind==CLOTH && ctx->clothing==0 && part && part->coordinate>0 && part->coordinate<=2)
        ctx->onepiece=true;
    if(!prefab_read(&p,u,name))return 0;
    int *map=calloc(p.count,sizeof(int));
    int before=a->ns;
    int chain=kind;
    if(kind==ACCESSORY && map_index(ctx->override?ctx->trial_editor.hair:ctx->editor.hair,ctx->accessory).kind)
        chain=HAIR;
    if(!map || !join(a,&p,parent,kind==BODY || kind==CLOTH,map,chain))goto done;
    if(kind<0){a->base=a->nb;goto done;}
    if(kind==HAIR || kind==ACCESSORY || kind==CLOTH){
        Editor *e=ctx->override && kind!=HAIR?&ctx->trial_editor:&ctx->editor;
        read_dynamics(a,&p,map,e->dynamics,e->standalone?-1:a->slot,kind==ACCESSORY?ctx->accessory:-1);
    }
    if(kind==BODY)shape_read(a,u,ctx->root,"cf_anmShapeBody",member(spec,"shapeValueBody"),false);
    if(kind==FACE){
        char curve[160];
        const char *suffix=strrchr(name,'_');
        snprintf(curve,sizeof(curve),"cf_anmShapeHead%s",suffix?suffix:"_00");
        shape_read(a,u,ctx->root,curve,member(spec,"shapeValueFace"),true);
    }
    if(kind==ACCESSORY || kind==HAIR){
        Bone *b=a->bones+map[0];
        Value move=item(member(spec,"addMove"),2);
        V3 offset=kind==HAIR?vector(member(spec,"pos"),ZERO):vector(item(move,0),ZERO);
        V3 rot=kind==HAIR?vector(member(spec,"rot"),ZERO):vector(item(move,1),ZERO);
        V3 scale=kind==HAIR?vector(member(spec,"scl"),ONE):vector(item(move,2),ONE);
        b->rest.t=add(b->rest.t,mul(offset,0.01f));
        b->rest.r=qmul(b->rest.r,angles(rot.x*PI/180,rot.y*PI/180,rot.z*PI/180));
        if(len(scale)<10)b->rest.s=scale;
        b->pose=b->rest;
    }
    for(int i=0;i<p.count && a->ns<512;i++){
        Joint *j=p.j+i;
        if(!j->renderer || !j->enabled || !j->active)continue;
        if(!j->mesh && j->mesh_ref.bytes.n>=12){
            j->mesh=linked_object(ctx->mount,u,j->mesh_ref,&j->mesh_source);
            if(!j->mesh && number(j->mesh_ref)!=0){
                missing(a,part?part->category:0,part?part->id:0,ctx->part_guid,"缺失外部网格");
                continue;
            }
        }
        if(!j->mesh)continue;
        if(kind==BODY && strcmp(j->name,"o_body_a"))continue;
        if(kind==CLOTH && variant(&p,i))continue;
        int style=kind==FACE?face_kind(j->name):kind;
        if(style<0)continue;
        Mesh m;
        if(!mesh_read(&m,&p,i)){
            missing(a,part?part->category:0,part?part->id:0,ctx->part_guid,"对象或网格不支持");
            continue;
        }
        for(int k=0;k<m.nb;k++)m.bones[k].joint=map[m.bones[k].joint];
        Array materials=array(field(fields(u,j->renderer),"m_Materials"));
        bool split=(kind==ACCESSORY || kind==CLOTH || kind==HAIR) &&
            m.submeshes>1 && m.submeshes<=64 && m.submeshes==materials.n && a->ns+materials.n<=512;
        if(!split){
            if(!append_surface(ctx,u,j,kind,style,spec,part,m,element(materials,0),false))break;
            continue;
        }
        for(int first=0,end;first<materials.n;first=end){
            Field ref=element(materials,first);
            end=first+1;
            while(end<materials.n && same_reference(ref,element(materials,end)))end++;
            if(m.ends[end-1]==(first?m.ends[first-1]:0))continue;
            Mesh group;
            if(!mesh_part(&group,&m,first,end)){
                missing(a,part?part->category:0,part?part->id:0,ctx->part_guid,"对象或网格不支持");
                break;
            }
            if(!append_surface(ctx,u,j,kind,style,spec,part,group,ref,first>0))break;
        }
        mesh_free(&m);
    }
done:
    free(map);prefab_free(&p);
    return kind<0?a->base:a->ns-before;
}
static bool piece(Build *ctx,int cat,int id,int style,int parent,Value spec) {
    if(cancelled(ctx))return false;
    bool trial=ctx->override && (style==CLOTH || style==ACCESSORY);
    const Reference *ref=redirect(trial?&ctx->trial:&ctx->redirects,cat,id,trial?-1:ctx->a->slot,ctx->accessory);
    int previous_missing=ctx->a->missing;
    if(ref){
        Mounted m;
        bool ok=mount_part(&m,&ctx->index,ref);
        if(!strcmp(m.part.name,"p_dummy")){unmount_part(&m);return false;}
        if(m.matches>1)ctx->a->conflicts++;
        ctx->mount=&m;ctx->part_guid=ref->guid;
        int count=ok?attach(ctx,&m.unity,m.part.name,style,parent,spec,&m.part):0;
        ctx->mount=NULL;ctx->part_guid=NULL;
        if(!count && previous_missing==ctx->a->missing)missing(ctx->a,cat,ref->slot,ref->guid,m.issue);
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
    if(previous_missing==ctx->a->missing)missing(ctx->a,cat,id,NULL,part?"原版资源或网格不可读":"无原版列表行");
    return false;
}
// A final, labelled fallback for opening a character without a usable outfit.
// Resolve stock outerwear locally, isolated from outfit redirects,
// renderer edits and body masks on the failed coordinate.
static bool basic_clothes(Build *ctx){
    static const struct {int cat,id;const char *name;} pieces[]={
        {105,4,"p_o_top_jaji01"},{106,28,"p_o_bot_pants04_cargo"},{112,3,"p_o_shoes_run01"}
    };
    Actor *a=ctx->a;
    int first=a->ns;
    Editor saved=ctx->editor;
    ctx->editor=(Editor){0};
    bool ok=true;
    for(int i=0;i<3;i++){
        int cat=pieces[i].cat;
        const Part *p=lookup(ctx->db,cat,pieces[i].id);
        Unity u;
        if(!p || strcmp(p->name,pieces[i].name) || cancelled(ctx) || !open_resource(&u,ctx->root,p->ab)){
            ok=i==2;break;
        }
        ctx->clothing=i==2?8:i;
        int begin=a->ns;
        int count=attach(ctx,&u,p->name,CLOTH,0,(Value){0},p);
        unity_close(&u);
        if(!count && i<2){ok=false;break;}
        for(int k=begin;k<a->ns;k++){
            Surface *s=a->surfaces+k;
            s->colors[0]=i==0?v(.32f,.44f,.65f):v(.18f,.22f,.32f);
            s->colors[1]=v(.78f,.83f,.91f);s->colors[2]=v(.38f,.48f,.65f);
        }
    }
    ctx->editor=saved;
    return ok && covers_torso(a,first) && covers_hips(a,first);
}
static bool build_actor(Build *job,Outfit *override){
    Build ctx=*job;
    Actor *a=ctx.a;
    const char *root=ctx.root;
    Card *card=ctx.card;
    Outfit o=override?*override:card->slots[a->slot];
    a->skin=vector(member(card->body,"skinMainColor"),v(1,.84f,.77f));
    Unity u;
    a->failure=BAD_BODY;
    if(!open_resource(&u,root,"chara/oo_base.unity3d"))return false;
    bool ok=attach(&ctx,&u,"p_cf_body_bone",-1,-1,(Value){0},NULL) &&
        attach(&ctx,&u,"p_cf_body_00",BODY,0,card->body,NULL);
    unity_close(&u);
    int head=bone(a,"cf_s_head");
    if(!ok || head<0)return false;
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
    // Do not publish incomplete outfits. A missing outer layer keeps the previous actor.
    int first_garment=a->ns;
    if(a->basic){
        a->failure=BAD_TOP;
        if(!basic_clothes(&ctx))return false;
    }else for(int i=0;i<9;i++){
        if(i==2 || i==3 || i==7)continue;
        ctx.clothing=i;
        int id=piece_id(o.clothes,i);
        if(i==1 && id==0 && ctx.onepiece && covers_hips(a,first_garment))continue;
        bool found=false;
        if(!i && (id==1 || id==2) && o.sub.count>=3 &&
           !redirect(override?&ctx.trial:&ctx.redirects,105,id,override?-1:a->slot,-1)){
            // The stock sailor and jacket IDs denote three child lists.
            bool dummy=false;
            for(int k=0;k<3;k++){
                int sub=integer(item(o.sub,k),-1),cat=(id==1?200:210)+k;
                if(sub<0)continue;
                int warnings=a->missing;
                bool layer=piece(&ctx,cat,sub,CLOTH,0,item(o.clothes,0));
                if(!k){
                    found=layer;
                    dummy=!layer && a->missing==warnings;
                }
            }
            // An intentionally empty first child may be paired with a
            // complete second layer. A missing package cannot qualify.
            if(dummy){
                found=covers_torso(a,first_garment);
                if(!found){
                    a->failure=EMPTY_TOP;
                    missing(a,105,id,NULL,"无可用上装（主层为空，其他层覆盖不足）");
                    return false;
                }
            }
        }else if(id>=0)found=piece(&ctx,clothes_category(i),id,CLOTH,0,item(o.clothes,i));
        if(!found && i<2){
            a->failure=i?(id==0?EMPTY_BOTTOM:BAD_BOTTOM):(id==0?EMPTY_TOP:BAD_TOP);
            missing(a,clothes_category(i),id,NULL,i?"无可用下装":"无可用上装");
            return false;
        }
    }
    Value list=o.accessories;
    for(size_t i=0;i<o.accessories.count && i<512;i++){
        Value spec=unpack(&list.raw);
        int cat=integer(member(spec,"type"),120);
        if(cat==120)continue;
        char key[128];
        if(!copy_text(key,sizeof(key),member(spec,"parentKey").raw)){a->missing++;continue;}
        int parent=bone(a,key);
        if(parent<0){missing(a,cat,integer(member(spec,"id"),-1),NULL,"未找到配件挂点");continue;}
        ctx.accessory=(int)i;
        piece(&ctx,cat,integer(member(spec,"id"),-1),ACCESSORY,parent,spec);
    }
    if(!a->basic)clothes_overlays(a,override?override->plugins:card->plugins,override?-1:a->slot);
    apply_overlays(a,card->plugins);
    abmx(a,card->plugins);
    customize_pose(a);
    world_pose(a);
    fit_crown(a);
    return !cancelled(&ctx);
}
static bool assemble_core(Actor *a,const char *root,const Catalog *db,Card *card,int slot,Outfit *override,
                          SDL_AtomicInt *serial,int expected,bool basic){
    *a=(Actor){.slot=slot,.slots=card->count,.legacy=card->legacy,.failure=BAD_SLOT,.basic=basic};
    if(slot<0 || slot>=card->count || integer(member(card->parameter,"sex"),-1)!=1)return false;
    Build ctx={.root=root,.db=db,.card=card,.a=a,.accessory=-1,.override=override!=NULL,.serial=serial,.expected=expected};
    ctx.editor=editor_read(card->plugins,slot);
    a->failure=BAD_RESOLVER;
    bool ok=redirects_read(&ctx.redirects,card->resolver);
    if(ok && override){
        ok=redirects_read(&ctx.trial,override->resolver);
        ctx.trial_editor=editor_read(override->plugins,-1);
    }
    if(ok && !basic){
        Outfit *selected=override?override:card->slots+slot;
        int top=piece_id(selected->clothes,0);
        const Part *stock=lookup(db,105,top);
        // Entries 1 and 2 also use p_dummy but expand to composite garment lists.
        if(top==0 && stock && !strcmp(stock->name,"p_dummy") &&
           !redirect(override?&ctx.trial:&ctx.redirects,105,top,override?-1:slot,-1)){
            a->failure=EMPTY_TOP;
            missing(a,105,top,NULL,"卡片此槽未设置外层上装");
            ok=false;
        }
    }
    if(ok && (ctx.redirects.count || ctx.trial.count)){
        a->failure=BAD_INDEX;
        ok=mod_cached(&ctx.index,root,serial,expected);
    }
    if(ok)ok=build_actor(&ctx,override);
    if(cancelled(&ctx)){a->failure=CANCELLED_JOB;ok=false;}
    else if(ok)a->failure=ASSEMBLED;
    free(ctx.trial.refs);free(ctx.redirects.refs);mod_free(&ctx.index);
    return ok;
}
bool assemble_basic(Actor *a,const char *root,const Catalog *db,Card *card,int slot,
                    SDL_AtomicInt *serial,int expected){
    return assemble_core(a,root,db,card,slot,NULL,serial,expected,true);
}
bool assemble_job(Actor *a,const char *root,const Catalog *db,Card *card,int slot,Outfit *override,
                  SDL_AtomicInt *serial,int expected){
    return assemble_core(a,root,db,card,slot,override,serial,expected,false);
}
bool assemble(Actor *a,const char *root,const Catalog *db,Card *card,int slot,Outfit *override){
    return assemble_job(a,root,db,card,slot,override,NULL,0);
}
