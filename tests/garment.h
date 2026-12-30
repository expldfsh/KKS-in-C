#include "resolve.h"

// Re-open a selected batch entry using the same deterministic ordering. Never
// emit the source name, list row text, user material names or package paths.
static void garment_probe(const char *root,const Catalog *db,const ModIndex *mods,const Redirects *refs,
                          int slot,int cat,int id){
    const Reference *ref=redirect(refs,cat,id,slot,-1);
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
            mesh_free(&data);
        }
    }else puts(" no hierarchy");
    prefab_free(&prefab);unmount_part(&m);
}
static int garment_test(const char *root,const char *dir,int index,int slot){
    Gallery files={0}; Catalog db={0}; ModIndex mods={0}; Redirects refs={0};
    Card c={0};Source s={0};int result=1;
    if(!gallery_scan(&files,dir,false,false,NULL) || index<0 || index>=files.count)goto done;
    s=source_open(files.paths[index]);
    if(card_read(&c,s.bytes)!=CHARACTER || slot<0 || slot>=c.count ||
       !catalog_load(&db,root) || !redirects_read(&refs,c.resolver) ||
       (refs.count && !mod_cached(&mods,root,NULL,0)))goto done;
    Outfit o=c.slots[slot];
    for(int i=0;i<2;i++){
        int id=piece_id(o.clothes,i);
        garment_probe(root,&db,&mods,&refs,slot,105+i,id);
        if(!i && (id==1 || id==2) && !redirect(&refs,105,id,slot,-1))
            for(int j=0;j<3;j++)garment_probe(root,&db,&mods,&refs,slot,(id==1?200:210)+j,integer(item(o.sub,j),-1));
    }
    result=0;
done:
    free(refs.refs);mod_free(&mods);card_free(&c);source_close(&s);catalog_free(&db);gallery_free(&files);
    return result;
}
