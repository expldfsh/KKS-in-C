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
    if(integer(item(editor,0),-1)==0){
        e.images=embedded(member(fields,"TextureDictionary"));
        e.textures=embedded(member(fields,"MaterialTexturePropertyList"));
        e.colors=embedded(member(fields,"MaterialColorPropertyList"));
        e.renderers=embedded(member(fields,"RendererPropertyList"));
    }
    Value physics=member(plugins,"com.deathweasel.bepinex.dynamicboneeditor");
    if(integer(item(physics,0),-1)==0)
        e.dynamics=embedded(member(item(physics,1),"AccessoryDynamicBoneData"));
    if(integer(item(hair,0),-1)==0)
        e.hair=map_index(embedded(member(item(hair,1),"HairAccessories")),outfit);
    return e;
}
static bool matches(Value record,int type,int slot,int outfit) {
    if(integer(member(record,"ObjectType"),-1)!=type ||
       integer(member(record,"Slot"),-1)!=slot)return false;
    int coord=integer(member(record,"CoordinateIndex"),-1);
    return outfit<0 || coord==outfit || (coord==0 && (type==4 || type==3));
}
static bool same(Bytes a,Bytes b){
    return a.p && b.p && a.n && a.n==b.n && !memcmp(a.p,b.p,a.n);
}
bool editor_apply(const Editor *e,Actor *a,Surface *s,Bytes material,int type,int slot){
    if(type==2 && integer(member(map_index(e->hair,slot),"ColorMatch"),0)){
        for(int i=0;i<a->ns-1;i++)if(a->surfaces[i].kind==HAIR){
            memcpy(s->colors,a->surfaces[i].colors,sizeof(s->colors));break;
        }
    }
    Value list=e->renderers;
    for(int i=0;list.raw.n && i<4096;i++){
        Value row=unpack(&list.raw);
        if(matches(row,type,slot,e->standalone?-1:a->slot) && eq(member(row,"RendererName").raw,s->name) &&
           integer(member(row,"Property"),-1)==0 && eq(member(row,"Value").raw,"0")){
            a->edited++;return false;
        }
    }
    list=e->colors;
    for(int i=0;list.raw.n && i<4096;i++){
        Value row=unpack(&list.raw);
        if(!matches(row,type,slot,e->standalone?-1:a->slot) || !same(member(row,"MaterialName").raw,material))continue;
        Bytes key=member(row,"Property").raw;
        int channel=eq(key,"Color")?0:eq(key,"Color2")?1:eq(key,"Color3")?2:-1;
        if(channel>=0){
            s->colors[channel]=vector(member(row,"Value"),s->colors[channel]);
            a->edited++;
        }
    }
    list=e->textures;
    for(int i=0;list.raw.n && i<4096;i++){
        Value row=unpack(&list.raw);
        if(!matches(row,type,slot,e->standalone?-1:a->slot) || !same(member(row,"MaterialName").raw,material))continue;
        Bytes key=member(row,"Property").raw;
        int id=integer(member(row,"TexID"),-1);
        Image *map=eq(key,"MainTex")?&s->tex:eq(key,"ColorMask")?&s->mask:NULL;
        if(!map || id<0 || a->texture_bytes>192u<<20)continue;
        Value encoded=map_index(e->images,id);
        Image decoded={0};
        if(encoded.kind==BIN && image_png(&decoded,encoded.raw,true)){
            a->texture_bytes+=decoded.size-map->size;
            free(map->pixels);
            *map=decoded;
            a->edited++;
            s->edited=true;
        }
    }
    return true;
}

static void layer(Actor *a,Surface *s,Value store,Value map,int key,bool over){
    int id=integer(map_index(map,key),-1);
    if(id<0 || a->texture_bytes>192u<<20)return;
    char field_name[64];
    snprintf(field_name,sizeof(field_name),"_TextureID_%d",id);
    Value data=member(store,field_name);
    Image *image=over?&s->over:&s->under;
    if(!image->pixels && data.kind==BIN && image_png(image,data.raw,true)){
        a->texture_bytes+=image->size;
        a->overlays++;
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
        if(s->kind==BODY || s->kind==FACE){
            layer(a,s,store,lookup,s->kind==BODY?3:4,false);
            layer(a,s,store,lookup,s->kind==BODY?1:2,true);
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

static const char *cloth_key(int category){
    static const char *parts[]={"ct_top_parts_A","ct_top_parts_B","ct_top_parts_C"};
    static const char *names[]={"ct_clothesTop","ct_clothesBot",NULL,NULL,"ct_gloves",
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
        const char *key=s->kind==BODY?"BodyMask":s->kind==CLOTH?cloth_key(s->category):NULL;
        if(!key)continue;
        Value record=member(row,key);
        if(!record.kind && s->kind==CLOTH && s->category>=200)record=member(row,"ct_clothesTop");
        Value data=item(record,0);
        if(data.kind!=BIN || !data.raw.n)continue;
        Image *dest=s->kind==BODY?&s->mask:&s->over;
        Image decoded={0};
        if(a->texture_bytes>=192u<<20 || !image_png(&decoded,data.raw,true) ||
           a->texture_bytes+decoded.size-dest->size>192u<<20){
            free(decoded.pixels);a->ignored++;continue;
        }
        a->texture_bytes=a->texture_bytes-dest->size+decoded.size;
        free(dest->pixels);*dest=decoded;
        s->clothes_map=true;
        s->replace=s->kind==CLOTH && integer(item(record,1),0)==1;
        if(s->kind==BODY)a->body_masks++;
        else a->cloth_maps++;
    }
}
