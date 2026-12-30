#include "unity.h"
static int inspect_objects(const char *path,int type,int limit,int depth) {
    Unity u;
    if(!unity_open(&u,path)){puts("unsupported bundle or metadata");return 1;}
    printf("serial %d, objects %d, refs %d, types:",u.version,u.count,u.refs);
    for(int j=0;j<u.ntypes;j++)printf(" %d",u.types[j].id);
    puts("");
    for(int i=0;i<u.count && limit;i++){
        Object *o=u.objects+i;
        if(type && o->type->id!=type)continue;
        Bytes name=object_name(&u,o);
        printf("%d %.*s [%zu]\n",o->type->id,(int)name.n,name.p,o->size);
        if(depth && type==49){
            Bytes script=string(field(fields(&u,o),"m_Script"));
            printf("script %zu: ",script.n);
            for(size_t j=0;j<script.n && j<160;j++)printf("%c",script.p[j]>=32 && script.p[j]<127?script.p[j]:'.');
            puts("");
            for(size_t j=0;j<script.n && j<40;j++)printf("%02x",script.p[j]);
            puts("");
        }
        if(depth && type==43) {
            Field mesh=fields(&u,o),vd=field(mesh,"m_VertexData");
            Array channels=array(field(vd,"m_Channels"));
            printf("vertices=%d data=%d indices=%d bones=%d channels=",number(field(vd,"m_VertexCount")),
                array(field(vd,"m_DataSize")).n,array(field(mesh,"m_IndexBuffer")).n,array(field(mesh,"m_BindPose")).n);
            while(channels.n)printf(" %08x",number(next_field(&channels)));
            puts("");
        }
        if(depth) {
            Node *root=o->type->nodes;
            for(Node *n=root+1;n<root->end;n++)if(n->depth<=depth)
                printf("%*s%s%s%d(%d) ",n->depth,"",n->name,n->array?"[]":"",n->common,n->size);
            puts("");
            depth=0;
        }
        limit--;
    }
    unity_close(&u);
    return 0;
}
