#include "mesh.h"

void mesh_free(Mesh *m) {
    free(m->vertices);free(m->indices);free(m->bones);free(m->ends);
    *m=(Mesh){0};
}
// Compact one contiguous group of submeshes. Shared vertices may appear in
// several draws, each with its own lifetime and its own material.
bool mesh_part(Mesh *out,const Mesh *m,int first,int end){
    *out=(Mesh){0};
    if((!m->ends && m->submeshes!=1) || first<0 || end<=first || end>m->submeshes || m->nv<=0 || m->nb<=0)return false;
    int start=first?m->ends[first-1]:0,stop=m->ends?m->ends[end-1]:m->ni;
    if(start<0 || stop<=start || stop>m->ni || start%3 || stop%3)return false;
    uint32_t *remap=calloc(m->nv,sizeof(uint32_t));
    if(!remap)return false;
    int count=stop-start;
    Mesh part={.ni=count,.nb=m->nb,.submeshes=1};
    part.indices=calloc(count,sizeof(uint32_t));
    part.vertices=calloc(count<m->nv?count:m->nv,sizeof(Vertex));
    part.bones=calloc(m->nb,sizeof(Binding));
    if(!part.indices || !part.vertices || !part.bones)goto fail;
    memcpy(part.bones,m->bones,m->nb*sizeof(Binding));
    for(int i=0;i<count;i++){
        uint32_t old=m->indices[start+i];
        if(old>=(uint32_t)m->nv)goto fail;
        if(!remap[old]){
            part.vertices[part.nv]=m->vertices[old];
            remap[old]=++part.nv;
        }
        part.indices[i]=remap[old]-1;
    }
    free(remap);*out=part;
    return true;
fail:
    free(remap);mesh_free(&part);
    return false;
}
V3 deform(const Vertex *vtx,const Mat *palette) {
    V3 r=ZERO;
    for(int k=0;k<4;k++)if(vtx->weights[k])
        r=add(r,mul(point(palette[vtx->joints[k]],vtx->pos),vtx->weights[k]));
    return r;
}
typedef struct {uint8_t stream,offset,format,dims;} Channel;
static float half_float(const uint8_t *p){
    int x=p[0]+256*p[1],e=(x>>10)&31,m=x&1023;
    if(e==31)return 0;
    return ldexpf((x&32768?-1.f:1.f)*(m+(e?1024:0)),e?e-25:-24);
}
bool normalize_weights(Vertex *vtx,int bones){
    if(bones<=0)return false;
    float total=0;
    for(int k=0;k<4;k++){
        // A few legacy exports contain negative residuals smaller than 0.5%.
        float w=vtx->weights[k];
        if(!(w>=-.005f && w<=1.005f))return false;
        if(w<=0){vtx->joints[k]=0;vtx->weights[k]=0;}
        if(vtx->joints[k]>=(unsigned)bones)return false;
        total+=vtx->weights[k];
    }
    if(!(total>.001f && total<2))return false;
    for(int k=0;k<4;k++)vtx->weights[k]/=total;
    return true;
}
// Some Unity 5 exports leave a zero weight vector but repeat the same
// nonzero joint in every lane. There is exactly one possible influence.
bool restore_rigid_weight(Vertex *vtx,int bones){
    uint32_t joint=vtx->joints[0];
    if(bones<=0 || !joint || joint>=(unsigned)bones)return false;
    for(int i=0;i<4;i++)if(vtx->weights[i]!=0 || vtx->joints[i]!=joint)return false;
    vtx->weights[0]=1;
    return true;
}
bool repair_residuals(Vertex *vtx){
    float total=0,negative=0;
    for(int i=0;i<4;i++){
        float w=vtx->weights[i];
        total+=w;
        if(w<0)negative-=w;
    }
    if(negative<=.005f)return true;
    // Both v17 BoneWeights4 and v21 four-lane float streams can carry
    // signed residuals from the exporter.
    // Require a unit sum before dropping it. normalize_weights still
    // checks every positive index and scales the survivors to one.
    // Some meshes have two valid influences and a signed pair in
    // the tail. Limit each correction and their sum, retaining the tighter
    // single-remainder limit for every other layout.
    bool pair=vtx->weights[0]>0 && vtx->weights[1]>0 &&
              vtx->weights[2]<0 && vtx->weights[3]<0 &&
              vtx->weights[2]>=-.125f && vtx->weights[3]>=-.125f;
    if(!(negative<=(pair?.15f:.0625f) && fabsf(total-1)<.0001f))return false;
    for(int i=0;i<4;i++)if(vtx->weights[i]<0)vtx->weights[i]=0;
    return true;
}
// Some legacy accessories contain small unweighted islands alongside the
// skinned shell. Borrow only from original vertices within one centimeter.
// Never propagate repairs or accept malformed positive influences.
bool fill_unbound(Mesh *m,int count){
    if(!count)return true;
    if(count<0 || count>m->nv/8 || (size_t)m->nv*count>16000000)return false;
    int *source=malloc(count*sizeof(int));
    if(!source)return false;
    int n=0;
    for(int i=0;i<m->nv;i++){
        Vertex *x=m->vertices+i;
        float sum=x->weights[0]+x->weights[1]+x->weights[2]+x->weights[3];
        if(sum>0)continue;
        int nearest=-1;
        float distance=.01f*.01f;
        for(int j=0;j<m->nv;j++){
            const Vertex *y=m->vertices+j;
            V3 delta=sub(x->pos,y->pos);
            float d=dot(delta,delta);
            if(d<distance && y->weights[0]+y->weights[1]+y->weights[2]+y->weights[3]>0){
                distance=d;nearest=j;
            }
        }
        if(nearest<0 || n>=count){free(source);return false;}
        source[n++]=nearest;
    }
    if(n!=count){free(source);return false;}
    n=0;
    for(int i=0;i<m->nv;i++){
        Vertex *x=m->vertices+i;
        if(x->weights[0]+x->weights[1]+x->weights[2]+x->weights[3]>0)continue;
        Vertex *y=m->vertices+source[n++];
        memcpy(x->weights,y->weights,sizeof(x->weights));
        memcpy(x->joints,y->joints,sizeof(x->joints));
    }
    free(source);
    return true;
}
static bool vertices(Mesh *m,Field mesh,Unity *source) {
    bool legacy=source->version==17;
    Array skin=legacy?array(field(mesh,"m_Skin")):(Array){0};
    Field data=field(mesh,"m_VertexData");
    m->nv=number(field(data,"m_VertexCount"));
    Array channels=array(field(data,"m_Channels")),raw=array(field(data,"m_DataSize"));
    if(m->nv<=0 || m->nv>1000000 || channels.n<1 || channels.n>16)return false;
    Bytes bytes=slice(raw.element.bytes,0,raw.n);
    if(!raw.n){
        Field stream=field(mesh,"m_StreamData");
        int n=number(field(stream,"size"));
        if(n<1 || n>(128<<20))return false;
        bytes=unity_stream(source,stream,n);
    }
    if(!bytes.n)return false;
    // Unity 2019 VertexAttributeFormat. Every stream starts at a 16-byte boundary.
    static const int width[]={4,2,1,1,2,2,1,1,2,2,4,4};
    Channel desc[16]={0};
    size_t stride[16]={0},base[16]={0};
    for(int i=0;i<channels.n;i++) {
        Channel *c=desc+i;
        if(!load_raw(element(channels,i),c,4))return false;
        c->dims&=15;
        if(legacy && c->format==2)c->dims=4;
        if(c->stream>=16 || c->dims>4 || c->format>=12)return false;
        if(!c->dims)continue;
        size_t end=c->offset+c->dims*width[c->format];
        if(end>stride[c->stream])stride[c->stream]=end;
    }
    size_t pos=0;
    for(int i=0;i<16;i++){
        if(!stride[i])continue;
        base[i]=pos;
        pos+=stride[i]*m->nv;
        if(pos>bytes.n)return false;
        pos=(pos+15)&~15ull;
    }
    if(legacy){
        // Version 17 has color at channel 2, UV0 at 3, tangents at 7
        // and an independent BoneWeights4 vector rather than streams 12/13.
        if(skin.n && (skin.n!=m->nv || skin.stride!=32))return false;
        desc[5]=desc[4];desc[4]=desc[3];desc[3]=desc[2];desc[2]=desc[7];
    }
    // Rigidly weighted vertices may select different bones. A single
    // blend index with no explicit weight has an implicit weight of one.
    bool rigid=!legacy && !desc[12].dims && desc[13].dims==1;
    if(desc[0].dims!=3 || desc[0].format || (!rigid && desc[12].dims!=desc[13].dims) ||
       (m->nb>1 && !desc[12].dims && !skin.n && !rigid))return false;
    m->vertices=calloc(m->nv,sizeof(Vertex));
    if(!m->vertices)return false;
    int unbound=0;
    for(int i=0;i<m->nv;i++){
        Vertex *vtx=m->vertices+i;
        for(int j=0;j<channels.n;j++){
            Channel c=desc[j];
            if(!c.dims)continue;
            const uint8_t *ptr=bytes.p+base[c.stream]+stride[c.stream]*i+c.offset;
            if(j==2 && c.dims==4){
                V4 t={0};
                if(!c.format)memcpy(&t,ptr,16);
                if(c.format==1)t=(V4){half_float(ptr),half_float(ptr+2),half_float(ptr+4),half_float(ptr+6)};
                float n=len(xyz(t));
                if(n>.001f && n<10 && fabsf(t.w)>.5f && fabsf(t.w)<2)
                    vtx->tangent=v4(mul(xyz(t),1/n),t.w<0?-1.f:1.f);
            }else if(j==3){
                float red=0;
                if(c.format==2)red=ptr[0]/255.f;
                else if(c.format==1)red=half_float(ptr);
                else if(c.format==0)memcpy(&red,ptr,sizeof(red));
                vtx->color_red=isfinite(red)?clampf(red,0,1):0;
            }else if(j==13){
                if(c.format!=10 && c.format!=11 && c.format!=8 && c.format!=6)return false;
                for(int k=0;k<c.dims;k++)memcpy(vtx->joints+k,ptr+k*width[c.format],width[c.format]);
            }else if(j==0 || j==1 || j==4 || j==5 || j==12) {
                if(c.format==1 && j==1 && c.dims>=3){
                    vtx->normal=v(half_float(ptr),half_float(ptr+2),half_float(ptr+4));
                    continue;
                }
                if(c.format==1 && (j==4 || j==5) && c.dims>=2){
                    float *uv=j==4?vtx->uv:vtx->uv2;
                    uv[0]=half_float(ptr);uv[1]=half_float(ptr+2);
                    continue;
                }
                if(c.format!=0)return false;
                if(j<=1 && c.dims>=3)memcpy(j?&vtx->normal:&vtx->pos,ptr,12);
                if((j==4 || j==5) && c.dims>=2)memcpy(j==4?vtx->uv:vtx->uv2,ptr,8);
                if(j==12)memcpy(vtx->weights,ptr,4*c.dims);
            }
        }
        if(skin.n){
            Field weights=element(skin,i);
            memcpy(vtx->weights,weights.bytes.p,16);
            memcpy(vtx->joints,weights.bytes.p+16,16);
        }else if(!desc[12].dims)vtx->weights[0]=1;
        if((skin.n || desc[12].dims==4) && !repair_residuals(vtx))return false;
        if(!(len(vtx->pos)<100))return false;
        if(skin.n && !vtx->weights[0] && !vtx->weights[1] && !vtx->weights[2] && !vtx->weights[3]){
            if(!vtx->joints[0] && !vtx->joints[1] && !vtx->joints[2] && !vtx->joints[3])unbound++;
            else if(!restore_rigid_weight(vtx,m->nb))return false;
        }else if(!normalize_weights(vtx,m->nb))return false;
        float n=len(vtx->normal);
        if(!(n>1e-6f && n<10))vtx->normal=ZERO;
    }
    return fill_unbound(m,unbound);
}
static bool triangles(Mesh *m,Field mesh) {
    Array ib=array(field(mesh,"m_IndexBuffer")),sub=array(field(mesh,"m_SubMeshes"));
    int width=number(field(mesh,"m_IndexFormat"))?4:2;
    if(!ib.n || ib.n>48000000 || !sub.n || sub.n>2048)return false;
    m->indices=calloc(ib.n/width,sizeof(uint32_t));
    if(!m->indices)return false;
    m->submeshes=sub.n;
    if(sub.n>1 && !(m->ends=calloc(sub.n,sizeof(int))))return false;
    while(sub.n){
        Field part=next_field(&sub);
        int offset=number(field(part,"firstByte")),count=number(field(part,"indexCount"));
        unsigned base=number(field(part,"baseVertex"));
        if(number(field(part,"topology"))!=0 || count<0 || count%3 || count>ib.n/width-m->ni ||
           base>=(unsigned)m->nv)return false;
        Bytes indices=slice(ib.element.bytes,offset,(size_t)count*width);
        if(!indices.p)return false;
        for(int i=0;i<count;i++){
            size_t x=read_num(&indices,width,false)+base;
            if(x>=m->nv)return false;
            m->indices[m->ni++]=(uint32_t)x;
        }
        if(m->ends)m->ends[m->submeshes-sub.n-1]=m->ni;
    }
    return m->ni>0;
}
static bool bind(Mesh *m,Prefab *p,int node,Field mesh){
    Joint *j=p->j+node;
    Array bones=array(field(fields(p->u,j->renderer),"m_Bones")),binds=array(field(mesh,"m_BindPose"));
    if(bones.n>8192 || binds.n>8192)return false;
    // Some renderers retain bones of a different garment variant after
    // export. Accept a shorter palette only if every bound path agrees.
    bool extra=bones.n>binds.n;
    Array hashes=array(field(mesh,"m_BoneNameHashes"));
    if(bones.n && (!binds.n || bones.n<binds.n || (extra && hashes.n!=binds.n)))return false;
    m->nb=bones.n?binds.n:1;
    m->bones=calloc(m->nb,sizeof(Binding));
    if(!m->bones)return false;
    if(!bones.n){m->bones[0]=(Binding){node,identity()};return true;}
    for(int i=0;i<m->nb;i++){
        int64_t key=pointer(next_field(&bones));
        int k=joint_id(p,key);
        Mat a;
        if(k<0 || !load_raw(next_field(&binds),&a,64))return false;
        if(extra && p->j[k].path_hash!=(uint32_t)number(next_field(&hashes)))return false;
        // The serialized e00, e01, ... order is row-major.
        m->bones[i].joint=k;
        for(int n=0;n<16;n++){
            if(!(fabsf(a.m[n])<10000))return false;
            m->bones[i].bind.m[n]=a.m[n/4+4*(n%4)];
        }
    }
    return true;
}
// Preserve authored normals. Rebuild only absent or non-finite ones from
// incident triangles, aligning their winding with intact neighbours.
void repair_normals(Mesh *m){
    int first=0;
    while(first<m->nv && dot(m->vertices[first].normal,m->vertices[first].normal)>0)first++;
    if(first==m->nv)return;
    V3 *sum=calloc(m->nv,sizeof(V3));
    if(sum){
        for(int i=0;i<m->ni;i+=3){
            const uint32_t *t=m->indices+i;
            Vertex a=m->vertices[t[0]],b=m->vertices[t[1]],c=m->vertices[t[2]];
            V3 face=cross(sub(b.pos,a.pos),sub(c.pos,a.pos));
            if(dot(face,add(a.normal,add(b.normal,c.normal)))<0)face=mul(face,-1);
            for(int k=0;k<3;k++)sum[t[k]]=add(sum[t[k]],face);
        }
    }
    for(int i=first;i<m->nv;i++){
        V3 *n=&m->vertices[i].normal;
        if(!dot(*n,*n))*n=sum && len(sum[i])>1e-8f?unit(sum[i]):v(0,1,0);
    }
    free(sum);
}
// Frame indices are per mesh, even when several renderers use the same
// expression pattern. Validate both sparse frames before mutating a vertex.
// A zero-length frame represents the unmodified mesh and is valid.
typedef struct {int first,count;} Span;
static bool span(Array channels,Array frames,Array deltas,int index,int vertices,Span *out){
    if(index<0 || index>=channels.n)return false;
    Field c=element(channels,index);
    int at=number(field(c,"frameIndex"));
    if(number(field(c,"frameCount"))!=1 || at<0 || at>=frames.n)return false;
    Field frame=element(frames,at);
    int first=number(field(frame,"firstVertex")),count=number(field(frame,"vertexCount"));
    if(first<0 || count<0 || count>vertices || first>deltas.n-count || (count && deltas.stride!=40))
        return false;
    for(int i=0;i<count;i++){
        Field d=element(deltas,first+i);
        V3 move,n;
        if(field(d,"index").bytes.n!=4 || (unsigned)number(field(d,"index"))>=(unsigned)vertices ||
           !load_raw(field(d,"vertex"),&move,sizeof(move)) || !(len(move)<.12f) ||
           !load_raw(field(d,"normal"),&n,sizeof(n)) || !(len(n)<4))return false;
    }
    *out=(Span){first,count};
    return true;
}
static void blend(Mesh *m,Array deltas,Span span,float base,float blink,FacialTrack track){
    for(int i=0;i<span.count;i++){
        Field d=element(deltas,span.first+i);
        Vertex *v=m->vertices+number(field(d,"index"));
        V3 p,n;
        load_raw(field(d,"vertex"),&p,sizeof(p));
        load_raw(field(d,"normal"),&n,sizeof(n));
        v->pos=add(v->pos,mul(p,base));
        v->normal=add(v->normal,mul(n,base));
        if(track==MORPH_BROWS){
            v->brow=add(v->brow,mul(p,blink));
            v->brow_normal=add(v->brow_normal,mul(n,blink));
        }else if(track==MORPH_LIDS){
            v->blink=add(v->blink,mul(p,blink));
            v->blink_normal=add(v->blink_normal,mul(n,blink));
        }
    }
}
static bool defaults(Array channels,int *closed,int *open,FacialTrack track){
    for(int i=0;i<channels.n;i++){
        char name[128];
        if(!copy_text(name,sizeof(name),string(field(element(channels,i),"name"))) ||
           (track==MORPH_LIDS?strncmp(name,"eye_",4):strncmp(name,"mayuge.",7)))continue;
        size_t n=strlen(name);
        if(n<7)continue;
        if(!strcmp(name+n-7,"_def_cl"))*closed=i;
        if(!strcmp(name+n-7,"_def_op"))*open=i;
    }
    return *closed>=0;
}
static bool pattern(Field control,int64_t go,int id,int *closed,int *open){
    Array targets=array(field(control,"FBSTarget"));
    if(targets.n>128)return false;
    while(targets.n){
        Field target=next_field(&targets);
        if(pointer(field(target,"ObjTarget"))!=go)continue;
        Array set=array(field(target,"PtnSet"));
        if(set.n<=0 || set.n>512)return false;
        Field row=element(set,id>=0 && id<set.n?id:0);
        Field a=field(row,"Close"),b=field(row,"Open");
        if(!a.node || !b.node)return false;
        *closed=number(a);*open=number(b);
        return true;
    }
    return false;
}
bool face_frames(Mesh *m,Field mesh,Field ctrl,int64_t go,int id,float opening,FacialTrack track){
    bool blink=track!=MORPH_MOUTH;
    Field f=field(mesh,"m_Shapes");
    Array channels=array(field(f,"channels")),frames=array(field(f,"shapes"));
    if(channels.n>512 || frames.n>2048)return false;
    int closed=-1,open=-1;
    bool mapped=pattern(ctrl,go,id,&closed,&open);
    if(!mapped && (!blink || !defaults(channels,&closed,&open,track)))return false;
    Array deltas=array(field(f,"vertices"));
    // A missing (-1) member of a valid pair is an unmodified endpoint.
    Span a={0},b={0};
    if((closed==-1 && open==-1) || (closed!=-1 && !span(channels,frames,deltas,closed,m->nv,&a)) ||
       (open!=-1 && !span(channels,frames,deltas,open,m->nv,&b)))return false;
    // Eyelids interpolate on the GPU. Fixed expressions, including the
    // mouth at rest, contribute to the bind mesh independently.
    blend(m,deltas,a,blink?0:1-opening,blink?1:0,track);
    blend(m,deltas,b,blink?1:opening,blink?-1:0,track);
    return true;
}
bool mesh_read(Mesh *m,Prefab *p,int node){
    *m=(Mesh){0};
    Joint *j=p->j+node;
    if(!j->mesh || !j->renderer || j->mesh->type->id!=43)return false;
    // The renderer and transform palette remain in the owning prefab.
    Unity *source=j->mesh_source?j->mesh_source:p->u;
    Field mesh=fields(source,j->mesh);
    if(bind(m,p,node,mesh) && vertices(m,mesh,source) && triangles(m,mesh)){
        repair_normals(m);return true;
    }
    mesh_free(m);
    return false;
}
