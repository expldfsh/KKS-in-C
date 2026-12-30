// Cross sections in the character's own head frame. Sample triangle
// edges rather than pixels or vertex counts, so occlusion, framing and
// tessellation density cannot change the measurement.
typedef struct {float height,width[3];int groups,vertices;} FaceSection;
static bool section_group(const Surface *s){
    // A renderer can span several materials. The same face must produce
    // the same section when the ears, neck or liner are drawn separately.
    return !s->copy && (s->kind==FACE || !strcmp(s->name,"cf_O_face"));
}
static bool face_section(const Actor *a,FaceSection *out){
    int head=bone(a,"cf_j_head");
    if(head<0)return false;
    int max_bones=0,max_vertices=0;
    size_t count=0;
    *out=(FaceSection){0};
    for(int i=0;i<a->ns;i++){
        const Surface *s=a->surfaces+i;
        if(!section_group(s))continue;
        const Mesh *m=&s->mesh;
        if(m->nb<=0 || m->nv<=0 || m->ni<=0 || m->ni%3)return false;
        max_bones=SDL_max(max_bones,m->nb);
        max_vertices=SDL_max(max_vertices,m->nv);
        count+=m->ni;
        out->groups++;
        out->vertices+=m->nv;
    }
    if(!count)return false;
    bool ok=false;
    Mat frame=inverse(a->bones[head].world);
    Mat *palette=calloc(max_bones,sizeof(Mat));
    V3 *positions=calloc(max_vertices,sizeof(V3)),*tri=calloc(count,sizeof(V3));
    if(!palette || !positions || !tri)goto done;
    float bottom=INFINITY,top=-INFINITY;
    size_t cursor=0;
    for(int i=0;i<a->ns;i++){
        const Surface *s=a->surfaces+i;
        if(!section_group(s))continue;
        const Mesh *mesh=&s->mesh;
        for(int k=0;k<mesh->nb;k++){
            Binding b=mesh->bones[k];
            palette[k]=mm(frame,mm(a->bones[b.joint].world,b.bind));
        }
        for(int j=0;j<mesh->nv;j++){
            Vertex v=mesh->vertices[j];
            v.pos=add(v.pos,mul(v.blink,a->eyelids[v.pos.x<0?0:1]));
            v.pos=add(v.pos,mul(v.brow,a->brow));
            positions[j]=deform(&v,palette);
        }
        for(int j=0;j<mesh->ni;j++){
            V3 p=positions[mesh->indices[j]];
            if(!isfinite(len(p)))goto done;
            bottom=fminf(bottom,p.y);
            top=fmaxf(top,p.y);
            tri[cursor++]=p;
        }
    }
    out->height=top-bottom;
    if(!(out->height>1e-5f))goto done;
    for(int k=0;k<3;k++){
        float y=bottom+out->height*.1f*(k+1),lo=INFINITY,hi=-INFINITY;
        for(size_t i=0;i+2<count;i+=3)for(int j=0;j<3;j++){
            V3 u=tri[i+j],v=tri[i+(j+1)%3];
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
    free(palette);free(positions);free(tri);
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
    Surface split[3]={face,face,face};
    Vertex outer[3];
    memcpy(outer,vtx,sizeof(outer));
    outer[1].pos.x=-2;
    split[1].kind=FACE_SKIN;
    strcpy(split[1].name,"cf_O_face");
    split[1].mesh.vertices=outer;
    split[2].copy=true;
    a.surfaces=split;a.ns=3;
    assert(face_section(&a,&section) && section.groups==2 && section.vertices==6);
    for(int k=0;k<3;k++)assert(fabsf(section.width[k]-.3f*(k+1))<1e-5f);
}
