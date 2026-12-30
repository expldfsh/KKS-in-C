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
    Editor e={0};
    if(integer(item(editor,0),-1)==0){
        e.images=embedded(member(fields,"TextureDictionary"));
        e.textures=embedded(member(fields,"MaterialTexturePropertyList"));
        e.colors=embedded(member(fields,"MaterialColorPropertyList"));
        e.renderers=embedded(member(fields,"RendererPropertyList"));
    }
    if(integer(item(hair,0),-1)==0)
        e.hair=map_index(embedded(member(item(hair,1),"HairAccessories")),outfit);
    return e;
}
static bool matches(Value record,int type,int slot,int outfit) {
    if(integer(member(record,"ObjectType"),-1)!=type ||
       integer(member(record,"Slot"),-1)!=slot)return false;
    int coord=integer(member(record,"CoordinateIndex"),-1);
    return coord==outfit || (coord==0 && (type==4 || type==3));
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
        if(matches(row,type,slot,a->slot) && eq(member(row,"RendererName").raw,s->name) &&
           integer(member(row,"Property"),-1)==0 && eq(member(row,"Value").raw,"0")){
            a->edited++;return false;
        }
    }
    list=e->colors;
    for(int i=0;list.raw.n && i<4096;i++){
        Value row=unpack(&list.raw);
        if(!matches(row,type,slot,a->slot) || !same(member(row,"MaterialName").raw,material))continue;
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
        if(!matches(row,type,slot,a->slot) || !same(member(row,"MaterialName").raw,material))continue;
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
