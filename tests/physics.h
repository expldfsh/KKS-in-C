#include "loader.h"
#include "section.h"
// Measure skinned geometry rather than treating a nonzero solver angle
// as proof of visible motion. The reference stays in memory only.
static float mesh_travel(const Actor *a,V3 *rest,bool save){
    int count=0;
    float peak=0;
    for(int i=0;i<a->ns;i++){
        const Mesh *mesh=&a->surfaces[i].mesh;
        Mat *palette=calloc(mesh->nb,sizeof(Mat));
        assert(palette);
        for(int k=0;k<mesh->nb;k++){
            Binding b=mesh->bones[k];
            palette[k]=mm(a->bones[b.joint].world,b.bind);
        }
        for(int k=0;k<mesh->nv;k++){
            V3 p=deform(mesh->vertices+k,palette);
            assert(len(p)<10 && count<a->nv);
            if(save)rest[count]=p;
            else peak=fmaxf(peak,len(sub(p,rest[count])));
            count++;
        }
        free(palette);
    }
    assert(count==a->nv);
    return peak;
}
// Report the actual skinned span of each visible moving mesh. Custom
// skirts can be accessories and use none of the standard skirt joints.
// Include only triangle references, never unused vertices in a split mesh.
static float indexed_width(const Mesh *mesh,const V3 *points){
    float lo=INFINITY,hi=-INFINITY;
    for(int i=0;i<mesh->ni;i++){
        float x=points[mesh->indices[i]].x;
        lo=fminf(lo,x);
        hi=fmaxf(hi,x);
    }
    return mesh->ni?hi-lo:0;
}
static void strand_widths(const Actor *a,const V3 *disabled){
    V3 *settled=calloc(a->nv,sizeof(V3));
    assert(settled);
    mesh_travel(a,settled,true);
    int first=0;
    for(int i=0;i<a->ns;i++){
        const Surface *s=&a->surfaces[i];
        const Mesh *mesh=&s->mesh;
        int moving=0,authored=0;
        for(int j=0;j<mesh->nb;j++){
            const Bone *b=&a->bones[mesh->bones[j].joint];
            if(!b->dynamic)continue;
            moving++;
            authored+=b->spring.authored;
        }
        if(moving && !s->hidden && !s->copy && mesh->ni){
            float width=indexed_width(mesh,disabled+first),after=indexed_width(mesh,settled+first);
            printf("surface=%d kind=%d authored=%d/%d widthOff=%.6f width120=%.6f delta=%+.6f\n",
                i,s->kind,authored,moving,width,after,after-width);
        }
        first+=mesh->nv;
    }
    free(settled);
}
// World-space particles must not widen a resting garment. Unweighted
// intermediate transforms still constrain the skinned leaf.
static void panel_contact_test(void){
    Bone bones[6]={{0}};
    Binding bind[2]={{.joint=1},{.joint=2}};
    Vertex points[2]={{.pos={.06f,0,0},.weights={1}},{.pos={.06f,0,-.007f},.weights={.3f,.7f},.joints={0,1}}};
    Surface cloth={.kind=CLOTH,.mesh={.nb=2,.bones=bind,.vertices=points,.nv=2}};
    Actor a={.bones=bones,.nb=6,.ns=1,.surfaces=&cloth,.colliders=2};
    for(int i=0;i<6;i++){
        bones[i].parent=-1;
        bones[i].pose=bones[i].rest=REST;
    }
    bones[0].children=1;
    bones[1].parent=0;
    bones[1].pose.t=bones[1].rest.t=v(0,-.1f,0);
    for(int i=0;i<2;i++){
        bones[i].dynamic=bones[i].weighted=true;
        bones[i].spring=(Spring){.authored=true,.root=!i,.contacts=true,.radius=.01f,.weight=1};
        strcpy(bones[2+i].name,i?"cf_hit_thigh01_R":"cf_hit_thigh01_L");
        a.collider[i]=(Collider){.joint=2+i,.radius=.045f,.height=.145f,.axis=1,
            .center={i?.06f:-.06f,-.1f,-.055f}};
    }
    // A free outer sleeve hangs above a supported panel. Only the
    // matching garment supplies padding. A different owner stays free.
    bones[4].children=1;
    bones[4].pose.t=bones[4].rest.t=v(.24f,.14f,0);
    bones[5].parent=4;
    bones[5].pose.t=bones[5].rest.t=v(0,-.15f,0);
    for(int i=4;i<6;i++){
        bones[i].dynamic=bones[i].weighted=true;
        bones[i].spring=(Spring){.authored=true,.root=i==4,.chain=4,.owner=4,.contacts=true,
            .weight=1,.force={0,-.005f,0}};
    }
    world_pose(&a);
    bind_panels(&a);
    assert(!bones[5].spring.panel_radius);
    bones[4].spring.owner=bones[5].spring.owner=0;
    bind_panels(&a);
    assert(fabsf(bones[5].spring.panel_radius-.02f)<1e-6f);
    bones[5].rest.t=v(-.15f,0,0);
    assert(bones[1].spring.support && !bones[0].spring.support);
    assert(fabsf(panel_clearance(&a,&cloth.mesh,0)-.01f)<1e-6f);
    assert(fabsf(panel_clearance(&a,&cloth.mesh,1)-.003f)<1e-6f);
    assert(bones[0].spring.panel_radius==.01f && !bones[2].spring.panel_radius);
    V4 caps[2*PANEL_CAPS];
    panel_capsules(&a,caps);
    assert(caps[0].w==.045f && caps[2].w==.045f && !caps[4].w);
    Motion motion=motion_start(&a);
    motion_update(&a,&motion,NULL,0);
    assert(len(sub(position(&a,1),v(0,-.1f,0)))<1e-6f);
    // Neither capsule reaches the centerline. The sheet between their
    // tangent points must still stay in front when the legs advance.
    a.collider[0].center.z=a.collider[1].center.z=-.02f;
    reset_dynamics(&a);
    motion_update(&a,&motion,NULL,0);
    V3 at=position(&a,1);
    V3 strip=sub(position(&a,5),position(&a,4));
    assert(fabsf(strip.y+.15f)<1e-6f && fabsf(strip.x)<1e-6f);
    assert(fabsf(at.z-.035f)<1e-6f && fabsf(at.x)<1e-6f);
    assert(fabsf(len(at)-.1f)<1e-6f);
}
static void mount_test(void){
    Bone bones[2]={{0}};
    Binding bind={.joint=1};
    Surface part={.kind=ACCESSORY,.mesh={.nb=1,.bones=&bind}};
    Actor a={.bones=bones,.nb=2,.ns=1,.surfaces=&part,.colliders=1};
    for(int i=0;i<2;i++){
        bones[i].parent=i-1;
        bones[i].pose=bones[i].rest=REST;
        bones[i].dynamic=bones[i].weighted=true;
        bones[i].spring=(Spring){.authored=true,.root=!i,.contacts=true,.radius=.15f,.weight=1};
    }
    bones[0].children=1;
    bones[1].pose.t=bones[1].rest.t=v(0,-.06f,0);
    a.collider[0]=(Collider){.joint=0,.center={0,-.15f,0},.radius=.07f};
    world_pose(&a);
    bind_panels(&a);
    Spring s=bones[1].spring;
    assert(s.radius==.15f && fabsf(s.radius-s.pin_overlap-.02f)<1e-6f);
    Motion m=motion_start(&a);
    motion_update(&a,&m,NULL,0);
    assert(len(sub(position(&a,1),bones[1].rest.t))<1e-6f);
    // A reachable obstacle must use the full authored pad.
    a.collider[0].center.y=-.20f;
    bind_panels(&a);
    assert(!bones[1].spring.pin_overlap);
}
static void particle_test(void){
    mount_test();
    panel_contact_test();
    V3 points[]={v(.03f,0,0),v(2,0,0),v(-.08f,.2f,0),v(0,.3f,0)};
    uint32_t subset[]={0,2,3};
    Mesh mesh={.ni=3,.indices=subset};
    assert(fabsf(indexed_width(&mesh,points)-.11f)<1e-6f);
    Bone bones[3]={0};
    Actor a={.bones=bones,.nb=3};
    for(int i=0;i<3;i++){
        Bone *b=bones+i;
        b->rest=REST;
        b->rest.t=i?v(0,-.1f,0):ZERO;
        b->parent=i-1;b->children=i<2;
        b->dynamic=true;b->weighted=i==2;
        b->spring=(Spring){.authored=true,.root=i==0,.weight=1,.rate=60,.axis=3,
            .elasticity=.2f,.damping=.25f,.stiffness=.3f};
    }
    Motion m=motion_start(&a);
    for(int i=0;i<120;i++)motion_update(&a,&m,NULL,1.f/60);
    assert(len(sub(position(&a,2),v(0,-.2f,0)))<1e-6f);
    V3 eye=v(0,-.2f,1),left=v(-.15f,0,-1),right=v(.15f,0,-1),forward=v(0,0,-1);
    sweep_dynamics(&a,eye,forward,left,left);
    assert(!len(bones[2].particle.joint.impulse));
    sweep_dynamics(&a,eye,forward,left,right);
    V3 push=bones[2].particle.joint.impulse;
    assert(fabsf(push.x-.00825f)<1e-6f && !len(bones[1].particle.joint.impulse));
    bones[2].particle.joint.impulse=ZERO;
    sweep_dynamics(&a,eye,forward,left,forward);
    sweep_dynamics(&a,eye,forward,forward,right);
    assert(len(sub(push,bones[2].particle.joint.impulse))<1e-6f);
    sweep_dynamics(&a,eye,forward,left,right);
    assert(len(sub(push,bones[2].particle.joint.impulse))<1e-6f);
    motion_update(&a,&m,NULL,0);
    assert(len(bones[2].particle.joint.impulse)>0);
    motion_update(&a,&m,NULL,1.f/60);
    assert(position(&a,2).x>0 && !len(bones[2].particle.joint.impulse));
    assert(fabsf(len(sub(position(&a,2),position(&a,1)))-.1f)<1e-5f);
    for(int i=0;i<120;i++)motion_update(&a,&m,NULL,1.f/60);
    assert(fabsf(position(&a,2).x)<1e-5f);
    a.collider[0]=(Collider){.joint=0,.center={0,-.2f,.5f},.radius=.09f};
    a.colliders=1;
    sweep_dynamics(&a,eye,forward,left,right);
    assert(!len(bones[2].particle.joint.impulse));
    // Embedded mount with the collider center behind the endpoint.
    a.collider[0].center.z=-.04f;
    sweep_dynamics(&a,eye,forward,left,right);
    assert(!len(bones[2].particle.joint.impulse));
    a.colliders=0;
    bones[2].spring.stiffness=1;
    sweep_dynamics(&a,eye,forward,left,right);
    motion_update(&a,&m,NULL,1.f/60);
    assert(position(&a,2).x>0 && fabsf(len(sub(position(&a,2),position(&a,1)))-.1f)<1e-5f);
    for(int i=0;i<100;i++)motion_update(&a,&m,NULL,1.f/60);
    assert(!len(bones[2].particle.joint.impulse) && fabsf(position(&a,2).x)<1e-6f);
    bones[2].spring.stiffness=.3f;
    V3 target=ZERO;
    for(int hz=30;hz<=120;hz*=2){
        reset_dynamics(&a);
        bones[0].spring.force=v(.005f,0,.01f);
        for(int i=0;i<hz;i++)motion_update(&a,&m,NULL,1.f/hz);
        for(int j=1;j<3;j++){
            V3 link=sub(position(&a,j),position(&a,j-1));
            assert(fabsf(len(link)-.1f)<1e-5f && fabsf(link.z)<1e-6f);
            assert(len(sub(position(&a,j),bones[j].particle.joint.at))<1e-5f);
        }
        if(hz==30)target=position(&a,2);
        assert(target.x>.01f && len(sub(target,position(&a,2)))<1e-5f);
    }
    reset_dynamics(&a);
    assert(!bones[1].particle.ready);
    // A slow frame must neither discard full ticks nor lose half a tick
    // on reaching the previous catch-up limit. Compare the actual samples.
    for(int i=0;i<10;i++)motion_update(&a,&m,NULL,1.f/60);
    PointState reference=bones[2].particle.joint;
    reset_dynamics(&a);
    motion_update(&a,&m,NULL,7.f/120);
    assert(fabsf(bones[0].particle.elapsed-.5f)<1e-5f);
    motion_update(&a,&m,NULL,1.f/120);
    motion_update(&a,&m,NULL,.1f);
    assert(len(sub(reference.at,bones[2].particle.joint.at))<1e-6f);
    assert(len(sub(reference.previous,bones[2].particle.joint.previous))<1e-6f);
    reset_dynamics(&a);
    // At twice the authored rate, present an intermediate constrained
    // link on the integration frame. A redraw must neither advance the
    // display nor feed the interpolated point back into the solver.
    motion_update(&a,&m,NULL,1.f/120);
    motion_update(&a,&m,NULL,1.f/120);
    V3 half=position(&a,1);
    V3 solved=bones[1].particle.joint.at;
    assert(half.x>0 && half.x<solved.x && fabsf(len(half)-.1f)<1e-6f);
    motion_update(&a,&m,NULL,0);
    assert(len(sub(half,position(&a,1)))<1e-6f);
    motion_update(&a,&m,NULL,1.f/120);
    assert(len(sub(solved,position(&a,1)))<1e-6f);
    reset_dynamics(&a);
    bones[0].spring.force=ZERO;
    motion_update(&a,&m,NULL,0);
    assert(len(sub(position(&a,2),v(0,-.2f,0)))<1e-6f);
    // The collision pass handles sphere and capsule limits before
    // restoring the animated length. A null component list stays inert.
    a.colliders=1;
    a.collider[0]=(Collider){.joint=0,.radius=.025f,.height=.045f,.center={-.01f,-.1f,0},.axis=1};
    bones[1].spring.contacts=true;
    float saved_stiffness=bones[1].spring.stiffness;
    bones[1].spring.stiffness=1;
    reset_dynamics(&a);
    motion_update(&a,&m,NULL,0);
    assert(position(&a,1).x>.014f && len(sub(bones[1].particle.joint.at,bones[1].particle.joint.previous))<1e-6f);
    V3 first=position(&a,1);
    // A collision at the anchor must not fold the next free link back
    // to its pre-cut position or become a new Verlet velocity.
    V3 end=position(&a,2);
    assert(len(sub(sub(end,first),v(0,-.1f,0)))<1e-6f);
    assert(len(sub(end,bones[2].particle.joint.previous))<1e-6f);
    motion_update(&a,&m,NULL,0);
    assert(len(sub(first,position(&a,1)))<1e-6f);
    // At 120 Hz an authored 60 Hz chain redraws between integrations.
    // A stiff joint must not snap back through its collider on those frames.
    for(int frame=0;frame<8;frame++){
        motion_update(&a,&m,NULL,1.f/120);
        assert(position(&a,1).x>.014f);
        assert(fabsf(len(position(&a,1))-.1f)<1e-5f);
        assert(len(sub(first,position(&a,1)))<1e-6f);
    }
    // A moving obstacle still affects the displayed link on an in-between
    // frame. Neither Verlet sample may be rewritten by that contact.
    a.collider[0].center.x=.01f;
    motion_update(&a,&m,NULL,1.f/120);
    assert(position(&a,1).x>.034f);
    assert(len(sub(first,bones[1].particle.joint.at))<1e-6f);
    assert(len(sub(first,bones[1].particle.joint.previous))<1e-6f);
    a.collider[0].center.x=-.01f;
    bones[1].spring.stiffness=saved_stiffness;
    motion_update(&a,&m,NULL,1.f/60);
    assert(position(&a,1).x>.014f && fabsf(len(position(&a,1))-.1f)<1e-5f);
    reset_dynamics(&a);
    a.collider[0].height=0;
    motion_update(&a,&m,NULL,1.f/60);
    assert(position(&a,1).x>.014f);
    // A radial push followed by length normalization alone shortens
    // the clearance from this sphere. Satisfy the plane and length too.
    a.collider[0].center=v(.01f,-.075f,0);
    a.collider[0].radius=.04f;
    reset_dynamics(&a);
    motion_update(&a,&m,NULL,0);
    V3 contact=position(&a,1);
    assert(contact.x<0 && fabsf(contact.z)<1e-6f && fabsf(len(contact)-.1f)<1e-6f);
    assert(fabsf(len(sub(contact,a.collider[0].center))-.04f)<1e-6f);
    // A whole link inside a concentric sphere has no valid intersection.
    a.collider[0].center=ZERO;
    a.collider[0].radius=.12f;
    reset_dynamics(&a);
    motion_update(&a,&m,NULL,0);
    assert(len(sub(position(&a,1),v(0,-.1f,0)))<1e-6f);
    // An offset sphere enclosing the whole link cannot be solved by
    // repeating a radial displacement on fractional animation frames.
    a.collider[0].center=v(-.02f,.02f,0);
    a.collider[0].radius=.15f;
    reset_dynamics(&a);
    for(int frame=0;frame<12;frame++){
        motion_update(&a,&m,NULL,1.f/120);
        assert(len(sub(position(&a,1),v(0,-.1f,0)))<1e-6f);
    }
    // An embedded mount can swing out, but not deeper than its rest
    // clearance, including interpolated presentations between ticks.
    bones[0].spring.force=v(-.01f,0,0);
    first=position(&a,1);
    float clearance=len(sub(first,a.collider[0].center));
    for(int frame=0;frame<12;frame++){
        motion_update(&a,&m,NULL,1.f/120);
        assert(len(sub(position(&a,1),a.collider[0].center))>=clearance-1e-6f);
    }
    bones[0].spring.force=v(.01f,0,0);
    for(int frame=0;frame<12;frame++)motion_update(&a,&m,NULL,1.f/120);
    assert(position(&a,1).x>first.x+.001f);
    bones[0].spring.force=ZERO;
    // Opposed spheres overlap at the link. Keep the closest compromise
    // on its arc rather than jumping between the two boundaries.
    a.colliders=2;
    a.collider[0]=(Collider){.joint=0,.center={-.03f,-.1f,0},.radius=.06f};
    a.collider[1]=(Collider){.joint=0,.center={.05f,-.1f,0},.radius=.03f};
    bones[1].spring.stiffness=1;
    reset_dynamics(&a);
    for(int frame=0;frame<24;frame++){
        a.collider[1].center.x=frame%2?.0499f:.0501f;
        motion_update(&a,&m,NULL,1.f/120);
        V3 at=position(&a,1);
        assert(at.x>.024f && at.x<.026f && fabsf(len(at)-.1f)<1e-6f);
    }
    // Freeing the axis gives a nearby intersection of both contacts
    // and the link sphere. Both clearances must hold on redraw too.
    bones[1].spring.stiffness=saved_stiffness;
    bones[1].spring.axis=0;
    // Unequal obstacles turn the contact planes during the slide.
    // A single translation along the initial bisector still penetrates.
    a.collider[0]=(Collider){.joint=0,.center={-.04f,-.14f,-.005f},.radius=.06f};
    a.collider[1]=(Collider){.joint=0,.center={.04f,-.1f,-.005f},.radius=.04f};
    bones[1].spring.stiffness=1;
    reset_dynamics(&a);
    for(int frame=0;frame<12;frame++){
        motion_update(&a,&m,NULL,1.f/120);
        V3 at=position(&a,1);
        assert(fabsf(len(at)-.1f)<1e-6f && len(sub(at,v(0,-.1f,0)))<.012f);
        for(int j=0;j<2;j++)assert(len(sub(at,a.collider[j].center))>=a.collider[j].radius-1e-6f);
    }
    a.collider[0]=(Collider){.joint=0,.center={-.04f,-.1f,-.02f},.radius=.05f};
    a.collider[1]=(Collider){.joint=0,.center={.04f,-.1f,-.02f},.radius=.05f};
    // A rigid mount can relieve a pinch along the shared tangent.
    // Check both clearances, a bounded correction and no creep on redraw.
    bones[1].spring.stiffness=1;
    reset_dynamics(&a);
    motion_update(&a,&m,NULL,1.f/60);
    V3 locked=position(&a,1);
    assert(locked.z>0 && locked.z<.011f && fabsf(len(locked)-.1f)<1e-6f);
    for(int j=0;j<2;j++)assert(len(sub(locked,a.collider[j].center))>=.05f-1e-6f);
    for(int frame=0;frame<8;frame++){
        motion_update(&a,&m,NULL,0);
        assert(len(sub(position(&a,1),locked))<1e-6f);
    }
    bones[1].spring.stiffness=saved_stiffness;
    reset_dynamics(&a);
    for(int frame=0;frame<12;frame++){
        motion_update(&a,&m,NULL,1.f/120);
        V3 at=position(&a,1);
        assert(at.z>0 && fabsf(len(at)-.1f)<1e-6f);
        for(int j=0;j<2;j++)assert(len(sub(at,a.collider[j].center))>=.05f-1e-6f);
    }
    bones[1].spring.axis=3;
    reset_dynamics(&a);
    a.colliders=0;
    bones[2].spring.end_length=1;
    bones[2].spring.elasticity=0;
    bones[0].spring.force=v(.004f,0,0);
    motion_update(&a,&m,NULL,1.f/60);
    Particle *leaf=&bones[2].particle;
    assert(fabsf(len(sub(leaf->tip.at,leaf->joint.at))-.1f)<1e-5f);
    assert(len(sub(point(bones[2].world,leaf->tip_local),leaf->tip.at))<1e-5f);

    // A component offset is a direction, unaffected by owner scale.
    // The parent aims with rotation alone, then places the next joint
    // using the complete inverse matrix, even for mirrored components.
    for(int sign=-1;sign<=1;sign+=2){
        reset_dynamics(&a);
        bones[0].rest.s=v(2.f*sign,.5f,1);
        bones[0].spring.force=ZERO;
        bones[1].rest.t=v(.04f,-.1f,0);
        bones[2].spring.end_length=0;
        bones[2].spring.end_offset=v(.03f,-.04f,0);
        motion_update(&a,&m,NULL,0);
        assert(fabsf(len(sub(leaf->tip.at,leaf->joint.at))-.05f)<1e-5f);
        V3 direction=dir(transform((TRS){ZERO,bones[0].pose.r,ONE}),bones[1].rest.t);
        assert(len(sub(unit(direction),unit(v(.08f,-.05f,0))))<1e-5f);
        assert(len(sub(position(&a,1),v(.08f*sign,-.05f,0)))<1e-5f);
    }
}
// Use the same pose selection and playback path as the viewer. Report rapid
// direction changes separately from distance: long hair can legitimately
// travel a long way without flickering. No card or bone names in the log.
static int motion_trace(const char *root,const char *path,int slot){
    Loader loader={0};
    if(!request(&loader,root,path,slot,NULL))return 2;
    Candidate *c=finish_load(&loader);
    if(!c || c->error){candidate_free(c);return 2;}
    Actor *a=&c->actor;
    typedef struct {V3 last,delta;} History;
    History *track=calloc(a->nb,sizeof(*track));
    if(!track){candidate_free(c);return 2;}
    const int poses[]={DEFAULT_POSE,5,3,18,23,33,7,39,12,24,30};
    int cases=0,bad=0;
    for(int i=0;i<SDL_arraysize(poses);i++){
        int id=poses[i];
        if(id!=DEFAULT_POSE && !c->clips[id].tracks)continue;
        for(int rate=120;rate>=(i<2?60:120);rate/=2){
            Motion m=motion_start(a);
            m.blink=false;
            reset_dynamics(a);
            play(a,&m,c->clips,0);
            if(id!=DEFAULT_POSE)choose_clip(&m,id);
            int reversals=0,peak_frame=0;
            float peak=0;
            for(int frame=0;frame<5*rate;frame++){
                play(a,&m,c->clips,1.f/rate);
                for(int j=0;j<a->nb;j++){
                    Bone *b=a->bones+j;
                    if(!b->dynamic || !b->weighted)continue;
                    V3 p=position(a,j),d=sub(p,track[j].last);
                    float distance=len(d);
                    if(!isfinite(distance)){bad=1;continue;}
                    if(frame>=2*rate){
                        if(distance>peak){peak=distance;peak_frame=frame;}
                        if(distance>.001f && dot(track[j].delta,d)<-.5f*len(track[j].delta)*distance)
                            reversals++;
                    }
                    track[j]=(History){p,d};
                }
            }
            printf("pose=%d hz=%d peak=%.6f frame=%d reversals=%d\n",id,rate,peak,peak_frame,reversals);
            cases++;
        }
    }
    free(track);
    candidate_free(c);
    return bad || !cases?2:0;
}
static int physics_test(const char *root,const char *path,int slot){
    Loader loader={0};
    assert(request(&loader,root,path,slot,NULL));
    Candidate *c=finish_load(&loader);
    if(!c || c->error){candidate_free(c);return 2;}
    Actor *a=&c->actor;
    Motion m=motion_start(a);
    printf("prefab chains=%d editor matches=%d colliders=%d\n",a->spring_roots,a->spring_edits,a->colliders);
    play(a,&m,c->clips,0);
    int count[2]={0};
    int selected=-1;
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(!b->dynamic || !b->weighted)continue;
        int group=!strncmp(b->name,"cf_j_sk_",8);
        count[group]++;
        if(selected<0 && b->parent>=0 && !b->spring.root && !b->spring.axis && len(b->rest.t)>.001f)
            selected=i;
    }
    printf("weighted hair=%d skirt=%d\n",count[0],count[1]);
    if(selected<0){candidate_free(c);return 2;}
    V3 *rest=calloc(a->nv,sizeof(V3));
    assert(rest);
    mesh_travel(a,rest,true);
    // A zero-time physics pass can still orient a scaled chain. Record
    // the unmodified animation separately for the physics-off check.
    V3 *disabled=calloc(a->nv,sizeof(V3));
    assert(disabled);
    m.physics=false;
    play(a,&m,c->clips,0);
    mesh_travel(a,disabled,true);
    m.physics=true;
    play(a,&m,c->clips,0);
    assert(mesh_travel(a,rest,false)<.00001f);
    FaceSection before,after;
    assert(face_section(a,&before));
    V3 pivot=position(a,selected);
    m.blink=false;
    for(int i=0;i<120;i++)play(a,&m,c->clips,1.f/60);
    strand_widths(a,disabled);
    float idle=mesh_travel(a,rest,false);
    assert(face_section(a,&after));
    float drift=fabsf(after.height-before.height);
    for(int i=0;i<3;i++)drift=fmaxf(drift,fabsf(after.width[i]-before.width[i]));
    printf("face groups=%d vertices=%d\n",before.groups,before.vertices);
    printf("headHeight=%.6f jaw10=%.6f jaw20=%.6f jaw30=%.6f drift=%.7f\n",
        before.height,before.width[0],before.width[1],before.width[2],drift);
    assert(drift<1e-4f);
    printf("idle mesh travel=%.6f\n",idle);
    // A settled bind pose can remain perfectly still. The impulse below
    // tests actual vertex response and recovery independently of idle drift.
    assert(isfinite(idle) && idle>=0 && idle<.18f);
    reset_dynamics(a);
    V3 baseline=ZERO;
    for(int rate=30;rate<=120;rate*=2){
        m=motion_start(a);
        reset_dynamics(a);
        Bone *b=a->bones+selected;
        b->velocity=v(.5f,0,0);
        for(int i=0;i<rate/10;i++)play(a,&m,c->clips,1.f/rate);
        assert(m.current==DEFAULT_POSE && len(b->swing)>.001f);
        if(rate==30)baseline=b->swing;
        printf("fps=%d swing=%.6f diff=%.6f\n",rate,len(b->swing),len(sub(baseline,b->swing)));
        assert(len(sub(baseline,b->swing))<.001f);
        for(int i=0;i<rate*2;i++)play(a,&m,c->clips,1.f/rate);
        assert(len(b->swing)<.001f);
    }
    a->bones[selected].velocity=v(.8f,.7f,.5f);
    for(int i=0;i<6;i++)play(a,&m,c->clips,1.f/60);
    float held=len(a->bones[selected].swing);
    assert(held>.001f && held<=.2401f);
    float travel=mesh_travel(a,rest,false),moved=len(sub(pivot,position(a,selected)));
    printf("dynamic endpoint=%.6f mesh travel=%.6f\n",moved,travel);
    assert(moved>.00001f && travel>.00001f && travel<.35f);
    for(int i=0;i<120;i++)play(a,&m,c->clips,1.f/60);
    assert(len(a->bones[selected].swing)<.001f);
    reset_dynamics(a);
    play(a,&m,c->clips,0);
    assert(mesh_travel(a,rest,false)<.00001f);
    m.physics=false;
    play(a,&m,c->clips,.016f);
    assert(mesh_travel(a,disabled,false)<.00001f);
    free(disabled);
    free(rest);
    printf("impulse=%.4f settling OK\n",held);
    candidate_free(c);
    return 0;
}
