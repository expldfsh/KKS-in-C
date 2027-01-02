#include "resolve.h"
#include "mesh.h"
#include <SDL3/SDL_main.h>
#undef NDEBUG
#include <assert.h>

static void asset_names(void){
    // Two scene objects with equal names. The bundle path selects the root.
    uint8_t bytes[]={1,0,0,0,12,0,0,0,'a','/','H','a','t','.','p','r','e','f','a','b',
                     0,0,0,0,3,0,0,0,0,0,0,0,3,0,0,0,'h','a','t',3,0,0,0,'h','a','t'};
    Node nodes[7]={{.end=nodes+7},{.name="m_Container",.array=true,.size=-1,.end=nodes+7},
                   {.size=4,.end=nodes+3},{.size=28,.end=nodes+7},
                   {.name="first",.size=16,.end=nodes+5},{.name="second",.size=12,.end=nodes+7},
                   {.name="asset",.size=12,.end=nodes+7}};
    Node game[2]={{.end=game+2},{.name="m_Name",.size=7,.end=game+2}};
    Type ab={142,nodes},go={1,game};
    Object objects[]={{1,0,32,&ab},{2,32,7,&go},{3,39,7,&go}};
    Entry entry={.size=sizeof(bytes)};
    Block block={.size=sizeof(bytes)};
    Unity file={.pack={.file={bytes,sizeof(bytes)},.count=1,.blocks=&block,.files=1,.entries=&entry},
                .count=3,.objects=objects};
    assert(find_asset(&file,1,"hat")==objects+2);
    assert(!find_asset(&file,28,"hat") && !find_asset(&file,1,"ha"));
    assert(find_variant(&file,1,"hat","other")==objects+2);
    bytes[36]='c'; // a private object is not an exported variant of hat
    assert(find_asset(&file,1,"cat")==objects+1);
    assert(!find_variant(&file,1,"cat","hat"));
    bytes[36]='h';
    bytes[20]=1; // an external file ID cannot refer to a local object
    assert(!find_asset(&file,1,"HAT"));
    bytes[43]='c';
    assert(find_asset(&file,1,"HAT")==objects+1);
}

static void head_atlas(void){
    // Two small alpha textures, with and without a custom head suffix.
    uint8_t data[][29]={
        {3,0,0,0,'l','i','d',0,0,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0,30},
        {5,0,0,0,'l','i','d','_','7',0,0,0,1,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0,70}
    };
    Node n[8]={{.end=n+8},{.name="m_Name",.size=12,.end=n+2},
               {.name="m_Width",.size=4,.end=n+3},{.name="m_Height",.size=4,.end=n+4},
               {.name="m_TextureFormat",.size=4,.end=n+5},{.name="image data",.array=true,.size=-1,.end=n+8},
               {.size=4,.end=n+7},{.size=1,.end=n+8}};
    Type tex={28,n};
    Object objects[]={{1,0,29,&tex},{2,29,29,&tex}};
    Entry entry={.size=sizeof(data)};
    Block block={.size=sizeof(data)};
    Unity file={.pack={.file={(uint8_t*)data,sizeof(data)},.count=1,.blocks=&block,.files=1,.entries=&entry},
                .count=2,.objects=objects};
    int loose=0;
    for(int i=0;i<6;i++){
        Part p={.category=i==2?413:i==5?406:412,.name="lid",.eye_shadow="lid"};
        if(i==1)strcpy(p.name,"absent");
        Image img={0};
        assert(face_map(&img,&file,NULL,&p,i==3?0:i==4?8:7,i==1,&loose));
        assert(img.pixels[3]==(i<3?70:30) && !loose);
        free(img.pixels);
    }
}
static void streamed_data(void){
    uint8_t data[]={1,2,3,4,5,6,7,8};
    uint8_t info[]={2,0,0,0,4,0,0,0,6,0,0,0,'a','/','d','a','t','a'};
    Node nodes[4]={{.end=nodes+4},{.name="offset",.size=4,.end=nodes+2},
                   {.name="size",.size=4,.end=nodes+3},{.name="path",.size=10,.end=nodes+4}};
    Entry entry={.name={(const uint8_t*)"data",4},.size=8};
    Block block={.size=8};
    Unity file={.pack={.file={data,8},.count=1,.blocks=&block,.files=1,.entries=&entry}};
    Field stream={nodes,{info,sizeof(info)}};
    Bytes bytes=unity_stream(&file,stream,4);
    assert(bytes.p==data+2 && bytes.n==4 && !unity_stream(&file,stream,5).n);
    info[13]='x';assert(!unity_stream(&file,stream,4).n);
    info[13]='/';info[0]=6;assert(!unity_stream(&file,stream,4).n);
}

int main(int argc,char **argv) {
    asset_names();head_atlas();streamed_data();
    const uint8_t pixels[]={1,2,3,4,5,6,7,8};
    uint8_t converted[8];
    unpack_rgba(converted,pixels,5,2);
    assert(!memcmp(converted,(uint8_t[]){2,3,4,1,6,7,8,5},8));
    unpack_rgba(converted,pixels,14,2);
    assert(!memcmp(converted,(uint8_t[]){3,2,1,4,7,6,5,8},8));
    for(int mask=0;mask<2;mask++){
        Image odd={3,1,4,12,malloc(12)};
        memcpy(odd.pixels,(uint8_t[]){255,0,0,255,0,0,255,0,5,6,7,255},12);
        assert(fit_rgba(&odd,8,mask) && odd.w==2 && odd.h==1 && odd.size==8);
        assert(odd.pixels[0]==(mask?128:255) && odd.pixels[2]==(mask?128:0) && odd.pixels[3]==128);
        assert(odd.pixels[4]==5 && odd.pixels[7]==255 && !fit_rgba(&odd,0,mask));
        free(odd.pixels);
    }
    Package any={0},restricted={0},exact={0};
    mod_manifest(&any,"<guid>a</guid><game> \t</game><game></game>");
    mod_manifest(&restricted,"<guid>b</guid><game></game><game>Other</game>");
    mod_manifest(&exact,"<guid>c</guid><game></game><game>KKS</game>");
    assert(any.rank==2 && restricted.rank==0 && exact.rank==3);
    Package packs[]={
        {.guid="unit.test",.version="v1.11",.rank=1},
        {.guid="UNIT.test",.version="v1.2",.rank=3},
        {.guid="unit.test",.version="v1.10",.rank=3}
    };
    ModIndex db={.items=packs,.count=3};
    int matches=0;
    assert(package_for(&db,"unit.test",&matches)==packs+2 && matches==3);
    assert(!package_for(&db,"other",&matches) && matches==0);
    packs[1].rank=MOD_PENDING;
    assert(package_for(&db,"unit.test",&matches)==packs+2 && matches==2);
    const char csv[]="\xef\xbb\xbf" "101\r\n0\nx\nID,Name,MainData,MainAB\n7,\"a,b\",test,chara/part.unity3d\n";
    Part part;
    assert(csv_match((Bytes){(void*)csv,sizeof(csv)-1},101,7,&part) && !strcmp(part.name,"test"));
    assert(!csv_match((Bytes){(void*)csv,sizeof(csv)-1},102,7,&part));
    const char padded[]="108 \n0\nx\nID,MainAB,MainData\n4 ,cloth.unity3d,trim\n5,bad/../a,part\n";
    Bytes list={(void*)padded,sizeof(padded)-1};
    assert(csv_lookup(list,108,4,&part)==LIST_FOUND && !strcmp(part.name,"trim"));
    assert(csv_lookup(list,108,6,&part)==LIST_NO_ID);
    assert(csv_lookup(list,128,4,&part)==LIST_OTHER);
    assert(csv_lookup(list,108,5,&part)==LIST_INVALID);
    const char head[]="100\n1\nmanifest\nID,MainAB,MainData,ShapeAnime\n4,heads/a.unity3d,face_30,profile_02\n";
    assert(csv_match((Bytes){(void*)head,sizeof(head)-1},100,4,&part));
    assert(!strcmp(part.shape_anime,"profile_02") && !strcmp(part.name,"face_30"));
    const char hat[]="121\n0\nx\nID,MainData,MainAB,HideHair\n7,item,a.unity3d,1\n";
    assert(csv_match((Bytes){(void*)hat,sizeof(hat)-1},121,7,&part) && part.hide_hair);
    const char layers[]="106\n0\nx\nID,MainData,MainAB,HideShorts\n"
        "1,skirt,a.unity3d,0\n2,slacks,a.unity3d,1\n3,legacy,a.unity3d,\n";
    for(int id=1;id<=3;id++){
        assert(csv_match((Bytes){(void*)layers,sizeof(layers)-1},106,id,&part));
        assert(part.show_shorts==(id==1));
    }
    const char maps[]="105\n0\nx\nID,MainData,MainAB,MainTex,MainTexAB,ColorMaskTex,ColorMaskAB,OverBodyMaskAB,OverBodyMask,OverBraMask,OverBraMaskAB,OverInnerMask,OverInnerMaskAB,NotBra,MabUV,Coordinate\n"
        "7,item,a.unity3d,cloth,maps/b.unity3d,mask,maps/c.unity3d,maps/d.unity3d,coverage,bra,maps/e.unity3d,inner,maps/f.unity3d,1,0,2\n";
    assert(csv_match((Bytes){(void*)maps,sizeof(maps)-1},105,7,&part));
    assert(part.bra_flag && part.not_bra && !part.bra_atlas && part.coordinate==2);
    assert(!strcmp(part.bra_mask,"bra") && !strcmp(part.bra_mask_ab,"maps/e.unity3d"));
    assert(!strcmp(part.inner_mask,"inner") && !strcmp(part.inner_mask_ab,"maps/f.unity3d"));
    assert(!strcmp(part.body_mask,"coverage") && !strcmp(part.body_mask_ab,"maps/d.unity3d"));
    assert(!strcmp(part.mask_ab,"maps/c.unity3d") && !strcmp(part.tex_ab,"maps/b.unity3d"));
    const char lash[]="412\n0\nx\nID,MainAB,EyelineUpTex,EyelineShadowTex\n5,eye.unity3d,lash,shade\n";
    assert(csv_match((Bytes){(void*)lash,sizeof(lash)-1},412,5,&part));
    assert(!strcmp(part.name,"lash") && !strcmp(part.eye_shadow,"shade"));
    const char gradient[]="409\n0\nx\nID,MainAB,ColorMaskAB,ColorMaskTex\n1,0,iris.unity3d,gradient\n";
    assert(csv_match((Bytes){(void*)gradient,sizeof(gradient)-1},409,1,&part));
    assert(!strcmp(part.ab,"iris.unity3d") && !strcmp(part.name,"gradient"));
    const char pattern[]="430\n0\nx\nID,MainTexAB,MainTex\n2,prints.unity3d,plaid\n";
    assert(csv_match((Bytes){(void*)pattern,sizeof(pattern)-1},430,2,&part));
    assert(!strcmp(part.ab,"prints.unity3d") && !strcmp(part.name,"plaid"));
    assert(!empty_face_map(&part) && !empty_face_map(&(Part){0}));
    const char blank[]="409\n0\nx\nID,ColorMaskTexAB,ColorMaskTex\n2,0,0\n3,0,missing\n";
    assert(csv_match((Bytes){(void*)blank,sizeof(blank)-1},409,2,&part) && empty_face_map(&part));
    assert(csv_match((Bytes){(void*)blank,sizeof(blank)-1},409,3,&part) && !empty_face_map(&part));
    assert(!empty_face_map(&(Part){.category=408,.ab="0",.name="0"}));
    const char body[]="423\n0\nx\nID,MainAB,MainData,NipTex\n5,skin.unity3d,unused,tint\n6,0,0,0\n";
    assert(csv_match((Bytes){(void*)body,sizeof(body)-1},423,5,&part));
    assert(!strcmp(part.ab,"skin.unity3d") && !strcmp(part.name,"tint"));
    assert(csv_match((Bytes){(void*)body,sizeof(body)-1},423,6,&part) && empty_face_map(&part));
    Unity other={0};
    void *allocation=NULL;
    assert(!bundle_resource(&other,&allocation,NULL,".", "a/../foo.unity3d"));
    {
        // The same path ID can exist in both files. A broken file ID or
        // mismatching CAB must never fall back to the source object's ID.
        Object objects[]={{.id=7},{.id=7}};
        Entry cab={.name={(const uint8_t*)"CAB-test",8}};
        Bytes refname={(const uint8_t*)"archive:/x/CAB-test",19};
        Mounted scope={.dependency_count=1};
        Unity *src=&scope.unity,*dst=&scope.dependencies[0].unity,*owner=NULL;
        *src=(Unity){.refs=1,.external=&refname,.objects=objects,.count=1};
        *dst=(Unity){.pack={.files=1,.entries=&cab},.objects=objects+1,.count=1};
        uint8_t bytes[12]={1,0,0,0,7};
        Field ref={.bytes={bytes,sizeof(bytes)}};
        assert(linked_object(&scope,src,ref,&owner)==objects+1 && owner==dst);
        refname.n--;assert(!linked_object(&scope,src,ref,&owner));
        bytes[0]=2;assert(!linked_object(&scope,src,ref,&owner));
        bytes[0]=0;assert(linked_object(&scope,src,ref,&owner)==objects && owner==src);
    }
    if(argc==3 && !strcmp(argv[1],"resources")){
        Catalog c={0};
        assert(catalog_load(&c,argv[2]));
        int explicit_maps=0,mask_maps=0,cross=0,loose=0;
        for(int i=0;i<c.count;i++){
            const Part *q=c.parts+i;
            explicit_maps+=*q->tex_ab && strcmp(q->tex_ab,"0") && SDL_strcasecmp(q->tex_ab,q->ab);
            mask_maps+=*q->mask_ab && strcmp(q->mask_ab,"0") && SDL_strcasecmp(q->mask_ab,q->ab);
            if(q->category!=408 || cross)continue;
            strcpy(part.tex_ab,q->ab);strcpy(part.texture,q->name);
            Image img={0};
            if(named_texture(&img,&other,NULL,argv[2],&part,false,&cross,&loose)){
                assert(img.w>0 && img.h>0 && cross==1 && !loose);
                printf("split list test read %dx%d from separate game bundle\n",img.w,img.h);
            }
            free(img.pixels);
        }
        printf("catalog across bundles: texture=%d mask=%d\n",explicit_maps,mask_maps);
        catalog_free(&c);
        return cross==1?0:1;
    }
    Reference row={.cat=105,.slot=2,.local=200,.property="outfit6.ChaFileClothes.ClothesTop"};
    Redirects refs={&row,1};
    assert(!redirect(&refs,105,2,0,-1) && redirect(&refs,105,200,6,-1));
    strcpy(row.property,"outfit1.ChaFileClothes.ClothesTopPattern0");row.cat=430;
    assert(!redirect(&refs,430,2,0,-1) && redirect(&refs,430,200,1,-1)==&row);
    assert(!redirect(&refs,430,200,-1,-1));
    strcpy(row.property,"ChaFileClothes.ClothesTopPattern0");
    assert(redirect(&refs,430,200,-1,-1)==&row && !redirect(&refs,430,2,1,-1));
    strcpy(row.property,"accessory18.ChaFileAccessory.PartsInfo.id");row.cat=123;
    assert(!redirect(&refs,123,200,0,18) && !redirect(&refs,123,200,-1,1));
    assert(redirect(&refs,123,200,-1,18)==&row);
    strcpy(row.property,"outfit0.accessory18.ChaFileAccessory.PartsInfo.id");
    assert(!redirect(&refs,123,200,-1,18));
    assert(redirect(&refs,123,200,0,18)==&row && !redirect(&refs,123,200,0,1));
    Mounted missing;
    Reference absent={.guid="not.installed",.cat=100,.slot=1};
    assert(!mount_part(&missing,&db,&absent) && !missing.matches && missing.issue);
    unmount_part(&missing);
    SDL_AtomicInt serial={0};
    ModIndex empty={0};
    if(argc==3 && !strcmp(argv[1],"cache")){
        Uint64 start=SDL_GetTicks();
        if(!mod_cached(&empty,argv[2],NULL,0))return 1;
        printf("cached %d parsed %d reused %d ms=%llu\n",empty.count,empty.parsed,empty.reused,SDL_GetTicks()-start);
        mod_free(&empty);return 0;
    }
    if(argc>1){
        Archive a;
        if(!archive_open(&a,argv[1]))return 1;
        int n=mz_zip_reader_locate_file(&a.zip,"manifest.xml",NULL,0);
        void *temp=NULL;
        Bytes xml=archive_read(&a,n,1<<20,&temp);
        assert(xml.p && xml.n);
        printf("valid manifest %zu bytes, entries=%u\n",xml.n,mz_zip_reader_get_num_files(&a.zip));
        mz_free(temp);archive_close(&a);
        if(argc>4) {
            Package pack={.path=argv[1],.guid="test",.rank=3};
            ModIndex single={.items=&pack,.count=1};
            Reference ref={.guid="test",.cat=atoi(argv[3]),.slot=atoi(argv[4])};
            Mounted m;
            bool ok=mount_part(&m,&single,&ref);
            printf("row=%d method=%d serial=%d objects=%d files=%d\n",m.part.category,m.method,m.unity.version,m.unity.count,m.unity.pack.files);
            if(ref.cat>=400){
                Image image={0};
                if(argc>5){
                    Object *t=find_object(&m.unity,28,m.part.name);
                    int same=0,total=0;
                    for(int i=0;i<m.unity.count;i++)if(m.unity.objects[i].type->id==28){
                        Bytes name=object_name(&m.unity,m.unity.objects+i);
                        total++;
                        if(name.n==strlen(m.part.name) && !SDL_strncasecmp((const char*)name.p,m.part.name,name.n))same++;
                    }
                    printf("lookup=%d caseInsensitive=%d textures=%d format=%d external=%d\n",!!t,same,total,
                        number(field(fields(&m.unity,t),"m_TextureFormat")),m.unity.refs);
                }
                bool loose=mounted_png(&m,&image,m.part.ab,m.part.name);
                if(!loose && ok)texture_read(&image,&m.unity,find_object(&m.unity,28,m.part.name));
                printf("texture %dx%d standalone=%d\n",image.w,image.h,loose);
                free(image.pixels);unmount_part(&m);
                return image.w?0:1;
            }
            Prefab prefab;
            if(ok){
                ok=prefab_read(&prefab,&m.unity,m.part.name);
                printf("prefab %d nodes\n",prefab.count);
                int total=0,loaded=0;
                for(int j=0;j<prefab.count;j++)if(prefab.j[j].mesh){
                    Mesh mesh;
                    total++;
                    if(argc>5){
                        Joint *info=prefab.j+j;
                        printf("state=%d/%d",info->active,info->enabled);
                        for(int k=j;k>0;k=prefab.j[k].parent)printf("/%s",prefab.j[k].name);
                        puts("");
                    }
                    if(mesh_read(&mesh,&prefab,j)){loaded++;mesh_free(&mesh);}
                    else if(total==2 || argc>5){
                        Field root=fields(&m.unity,prefab.j[j].mesh);
                        for(Node *k=root.node+1;k<root.node->end;k=k->end)printf("%s ",k->name);
                        Field vd=field(root,"m_VertexData");
                        Array ch=array(field(vd,"m_Channels")),skin=array(field(root,"m_Skin"));
                        printf("\nv=%d skin=%d/%d data=%d binds=%d bones=%d ",number(field(vd,"m_VertexCount")),
                            skin.n,skin.stride,array(field(vd,"m_DataSize")).n,array(field(root,"m_BindPose")).n,
                            array(field(fields(&m.unity,prefab.j[j].renderer),"m_Bones")).n);
                        while(ch.n)printf("%x ",number(next_field(&ch)));
                        Array bindings=array(field(fields(&m.unity,prefab.j[j].renderer),"m_Bones"));
                        int missing=0,empty=0,outside=0,count=bindings.n;
                        bool invalid[8192]={0};
                        for(int k=0;bindings.n && k<8192;k++)
                            if(joint_id(&prefab,pointer(next_field(&bindings)))<0){missing++;invalid[k]=true;}
                        while(skin.n && skin.stride==32){
                            Field record=next_field(&skin);float weights[4];unsigned joints[4];
                            memcpy(weights,record.bytes.p,16);memcpy(joints,record.bytes.p+16,16);
                            if(weights[0]+weights[1]+weights[2]+weights[3]<.001f)empty++;
                            for(int k=0;k<4;k++)if(weights[k]>0 && (joints[k]>=count || joints[k]>=8192 || invalid[joints[k]]))outside++;
                        }
                        printf(" unresolved=%d emptyWeights=%d outside=%d",missing,empty,outside);
                        puts("");
                    }
                }
                printf("meshes=%d/%d\n",loaded,total);
                prefab_free(&prefab);
            }
            unmount_part(&m);
            if(!ok)return 1;
        }
    }
    if(argc>2){
        assert(!mod_scan(&empty,argv[2],&serial,1));
        puts("cancelled before archive read");
    }
    return 0;
}
