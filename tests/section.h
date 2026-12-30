// Cross sections in the character's own head frame. Sample triangle
// edges rather than pixels or vertex counts, so occlusion, framing and
// tessellation density cannot change the measurement.
typedef struct {float height,width[3];} FaceSection;
static bool face_section(const Actor *a,FaceSection *out){
    int head=bone(a,"cf_j_head");
    const Mesh *mesh=NULL;
    for(int i=0;i<a->ns;i++)if(a->surfaces[i].kind==FACE){mesh=&a->surfaces[i].mesh;break;}
    if(head<0 || !mesh || mesh->nv<=0 || mesh->nb<=0)return false;
    bool ok=false;
    Mat frame=inverse(a->bones[head].world);
    Mat *palette=calloc(mesh->nb,sizeof(Mat));
    V3 *positions=calloc(mesh->nv,sizeof(V3));
    if(!palette || !positions)goto done;
    for(int k=0;k<mesh->nb;k++){
        Binding b=mesh->bones[k];
        palette[k]=mm(frame,mm(a->bones[b.joint].world,b.bind));
    }
    for(int i=0;i<mesh->nv;i++){
        Vertex v=mesh->vertices[i];
        v.pos=add(v.pos,mul(v.blink,a->eyelids[v.pos.x<0?0:1]));
        v.pos=add(v.pos,mul(v.brow,a->brow));
        positions[i]=deform(&v,palette);
    }
    float bottom=INFINITY,top=-INFINITY;
    for(int i=0;i<mesh->ni;i++){
        V3 p=positions[mesh->indices[i]];
        if(!isfinite(len(p)))goto done;
        bottom=fminf(bottom,p.y);
        top=fmaxf(top,p.y);
    }
    out->height=top-bottom;
    if(!(out->height>1e-5f))goto done;
    for(int k=0;k<3;k++){
        float y=bottom+out->height*.1f*(k+1),lo=INFINITY,hi=-INFINITY;
        for(int i=0;i+2<mesh->ni;i+=3)for(int j=0;j<3;j++){
            V3 u=positions[mesh->indices[i+j]],v=positions[mesh->indices[i+(j+1)%3]];
            if((u.y<=y)==(v.y<=y))continue;
            float x=mixf(u.x,v.x,(y-u.y)/(v.y-u.y));
            lo=fminf(lo,x);
            hi=fmaxf(hi,x);
        }
        if(!(hi>lo))goto done;
        out->width[k]=hi-lo;
    }
    ok=true;
done:
    free(palette);free(positions);
    return ok;
}
static void section_test(void){
    Bone head={.parent=-1,.name="cf_j_head",.world=identity()};
    Binding b={.bind=identity()};
    Vertex vtx[3]={{{0,0,0}},{{-1,2,0}},{{1,2,0}}};
    for(int i=0;i<3;i++)vtx[i].weights[0]=1;
    uint32_t indices[]={0,1,2};
    Surface face={.kind=FACE,.mesh={.vertices=vtx,.indices=indices,.bones=&b,.nv=3,.ni=3,.nb=1}};
    Actor a={.bones=&head,.nb=1,.ns=1,.surfaces=&face};
    FaceSection section;
    head.world=transform((TRS){v(3,-2,1),angles(.2f,.4f,.3f),v(.9f,1.1f,1)});
    assert(face_section(&a,&section) && fabsf(section.height-2)<1e-5f);
    for(int k=0;k<3;k++)assert(fabsf(section.width[k]-.2f*(k+1))<1e-5f);
}
