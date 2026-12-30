#include "resolve.h"

// Re-open a selected batch entry using the same deterministic ordering. Never
// emit the source name, list row text, user material names or package paths.
static void garment_probe(const char *root,const Catalog *db,const ModIndex *mods,const Redirects *refs,
                          int slot,int cat,int id,int accessory){
    const Reference *ref=redirect(refs,cat,id,slot,accessory);
    Mounted m={0};
    const Part *p=NULL;
    bool ok=false;
    if(ref){
        ok=mount_part(&m,mods,ref);
        p=&m.part;
    }else{
        p=lookup(db,cat,id);
        if(p)ok=open_resource(&m.unity,root,p->ab);
    }
    printf("part=%d/%d mod=%d dummy=%d coord=%d bundle=%d",cat,id,!!ref,p && !strcmp(p->name,"p_dummy"),p?p->coordinate:-1,ok);
    if(ref)printf(" sourceID=%d",ref->slot);
    if(ok && cat>=400){
        Object *tex=find_asset(&m.unity,28,p->name);
        Field f=fields(&m.unity,tex);
        printf(" texture=%d fmt=%d\n",!!tex,number(field(f,"m_TextureFormat")));
        unmount_part(&m);return;
    }
    Prefab prefab={0};
    if(ok && prefab_read(&prefab,&m.unity,p->name)){
        printf(" v=%d joints=%d\n",m.unity.version,prefab.count);
        for(int j=0;j<prefab.count;j++){
            Joint *joint=prefab.j+j;
            if(!joint->renderer)continue;
            Field mesh=fields(&m.unity,joint->mesh),vd=field(mesh,"m_VertexData");
            Array bones=array(field(fields(&m.unity,joint->renderer),"m_Bones"));
            int missing=0,nb=bones.n;
            while(bones.n)if(joint_id(&prefab,pointer(next_field(&bones)))<0)missing++;
            Mesh data;
            bool decoded=mesh_read(&data,&prefab,j);
            printf("  node=%d active=%d/%d mesh=%d vertices=%d data=%d bones=%d binds=%d invalid=%d decoded=%d\n",
                j,joint->active,joint->enabled,!!joint->mesh,number(field(vd,"m_VertexCount")),
                array(field(vd,"m_DataSize")).n,nb,array(field(mesh,"m_BindPose")).n,missing,decoded);
            if(!decoded){
                Array channels=array(field(vd,"m_Channels"));
                Field stream=field(mesh,"m_StreamData");
                printf("  stream=%d compression=%d channels(index:stream/offset/format/dims)",
                    number(field(stream,"size")),number(field(mesh,"m_MeshCompression")));
                for(int k=0;k<channels.n;k++){
                    uint8_t ch[4];
                    if(load_raw(element(channels,k),ch,4) && ch[3])printf(" %d:%d/%d/%d/%d",k,ch[0],ch[1],ch[2],ch[3]);
                }
                puts("");
            }
            mesh_free(&data);
        }
    }else puts(" no hierarchy");
    prefab_free(&prefab);unmount_part(&m);
}
static int garment_test(const char *root,const char *dir,int index,int slot,bool extras){
    Gallery files={0}; Catalog db={0}; ModIndex mods={0}; Redirects refs={0};
    Card c={0};Source s={0};int result=1;
    if(!gallery_batch(&files,dir) || index<0 || index>=files.count)goto done;
    s=source_open(files.paths[index]);
    if(card_read(&c,s.bytes)!=CHARACTER || slot<0 || slot>=c.count ||
       !catalog_load(&db,root) || !redirects_read(&refs,c.resolver) ||
       (refs.count && !mod_cached(&mods,root,NULL,0)))goto done;
    Outfit o=c.slots[slot];
    for(int i=0;i<LAYER_COUNT;i++){
        if(!(ALL_LAYERS&(1u<<i)))continue;
        int id=piece_id(o.clothes,i);
        garment_probe(root,&db,&mods,&refs,slot,clothes_category(i),id,-1);
        if(!i && (id==1 || id==2) && !redirect(&refs,105,id,slot,-1))
            for(int j=0;j<3;j++)garment_probe(root,&db,&mods,&refs,slot,(id==1?200:210)+j,integer(item(o.sub,j),-1),-1);
    }
    if(extras){
        garment_probe(root,&db,&mods,&refs,slot,100,integer(member(c.face,"headId"),-1),-1);
        garment_probe(root,&db,&mods,&refs,slot,104,piece_id(c.hair,3),-1);
        garment_probe(root,&db,&mods,&refs,slot,406,integer(member(c.face,"eyebrowId"),0),-1);
        garment_probe(root,&db,&mods,&refs,slot,412,integer(member(c.face,"eyelineUpId"),0),-1);
        Value list=o.accessories;
        for(size_t i=0;i<list.count && i<512;i++){
            Value spec=unpack(&list.raw);
            int cat=integer(member(spec,"type"),120);
            if(cat!=120)garment_probe(root,&db,&mods,&refs,slot,cat,integer(member(spec,"id"),-1),(int)i);
        }
    }
    result=0;
done:
    free(refs.refs);mod_free(&mods);card_free(&c);source_close(&s);catalog_free(&db);gallery_free(&files);
    return result;
}
