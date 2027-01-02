#include "math3.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <SDL3/SDL.h>
#include <miniz.h>
#include "data.h"
#include "cards.h"
#include "gallery.h"
#include "bundle.h"
#include "objects.h"
#include "tree.h"
#include "index.h"
#include "audit.h"
#include "load.h"
#include "physics.h"
#include "batch.h"
#include "garment.h"
#include "editor.h"
static bool editor_apply(const Editor *e,Actor *a,Surface *s,Bytes material,int type,int slot){
    return editor_material(e,a,s,material,type,slot,(Field){0});
}

static void component_edits(void){
    const uint8_t packed[]="\x91\x84\xa4" "Slot" "\x02\xaf" "CoordinateIndex" "\x01"
        "\xa8" "BoneName" "\xa1" "A" "\xaa" "FreezeAxis" "\x03";
    Bytes buf={packed,sizeof(packed)-1};
    Value edits=unpack(&buf);
    Joint joints[]={{.name="A"},{.name="A",.depth=1},{.depth=2},{.depth=2},{.name="B",.depth=2}};
    Prefab p={.j=joints,.count=5};
    int map[]={0,1,2,3,4};
    Bone bones[5]={0};
    Actor a={.bones=bones,.nb=5};
    bones[1].spring=(Spring){.authored=true,.root=true,.chain=1,.weight=1};
    bones[2].spring=(Spring){.authored=true,.chain=1,.weight=1};
    bones[4].spring=(Spring){.authored=true,.root=true,.chain=4,.weight=1};
    edit_dynamics(&a,&p,map,edits,0,2);
    edit_dynamics(&a,&p,map,edits,1,3);
    assert(!a.spring_edits && !a.ignored);
    edit_dynamics(&a,&p,map,edits,1,2);
    assert(a.spring_edits==1 && bones[1].spring.axis==3 && bones[2].spring.axis==3);
    assert(!bones[0].spring.authored && !bones[3].spring.authored && !bones[4].spring.axis);
    joints[1].name[0]='C';
    edit_dynamics(&a,&p,map,edits,1,2);
    assert(a.ignored==1 && !bones[0].spring.authored);
}
static void hair_slots(void){
    // Card data is indexed by outfit, standalone data directly by slot.
    const uint8_t packed[]="\x81\xd9\x2f" "com.deathweasel.bepinex.hairaccessorycustomizer"
        "\x92\x00\x82\xaf" "HairAccessories" "\xc4\x11\x81\x03\x81\x05\x81\xaa" "HairLength" "\x01"
        "\xb9" "CoordinateHairAccessories" "\xc4\x0f\x81\x02\x81\xaa" "HairLength" "\x00";
    Bytes data={packed,sizeof(packed)-1};
    Value plugins=unpack(&data);
    assert(plugins.kind==MAP && !data.n);
    assert(!editor_read(plugins,0).hair.kind);
    Editor card=editor_read(plugins,3),trial=editor_read(plugins,-1);
    assert(integer(member(map_index(card.hair,5),"HairLength"),-1)==1);
    assert(integer(member(map_index(trial.hair,2),"HairLength"),-1)==0);
    assert(!map_index(card.hair,2).kind && !map_index(trial.hair,5).kind);
}
static void renderer_visibility(void){
    // Property 1 controls shadow casting separately from renderer enablement.
    #define RENDER_EDIT(prop,value) "\x91\x86\xaa" "ObjectType" "\x02\xa4" "Slot" "\x00\xaf" \
        "CoordinateIndex" "\x04\xac" "RendererName" "\xa5" "proxy" "\xa8" "Property" prop "\xa5" "Value" value
    const uint8_t shadow[]=RENDER_EDIT("\x01","\xa1" "3");
    const uint8_t off[]=RENDER_EDIT("\x01","\x00");
    const uint8_t hide[]=RENDER_EDIT("\x00","\xa1" "0");
    #undef RENDER_EDIT
    Actor a={.slot=4};
    Editor e={0};
    Bytes b={shadow,sizeof(shadow)-1};
    e.renderers=unpack(&b);
    assert(!b.n && renderer_visible(&e,&a,"proxy",2,1,false));
    assert(!renderer_visible(&e,&a,"proxy",2,0,false));
    assert(!renderer_visible(&(Editor){0},&a,"proxy",2,0,true));
    b=(Bytes){off,sizeof(off)-1};
    e.renderers=unpack(&b);
    assert(renderer_visible(&e,&a,"proxy",2,0,true));
    b=(Bytes){hide,sizeof(hide)-1};
    e.renderers=unpack(&b);
    assert(!renderer_visible(&e,&a,"proxy",2,0,false));
    a.slot=0;
    assert(renderer_visible(&e,&a,"proxy",2,0,false));
    e.standalone=true;
    assert(!renderer_visible(&e,&a,"proxy",2,0,false));
    assert(renderer_visible(&e,&a,"proxy",2,1,false));
}
static void copy_rules(void){
    // Repeated records appear after merging a coordinate. Drawing the
    // duplicate pass twice makes the painted transparent layer darker.
    #define COPY_ROW(name) "\x85\xaa" "ObjectType" "\x02\xa4" "Slot" "\x00\xaf" "CoordinateIndex" \
        "\x04\xac" "MaterialName" "\xa1x\xb0" "MaterialCopyName" "\xa1" name
    const uint8_t packed[]="\x94" COPY_ROW("x") COPY_ROW("y") COPY_ROW("y") COPY_ROW("z");
    #undef COPY_ROW
    Bytes data={packed,sizeof(packed)-1},source={(const uint8_t*)"x",1},names[2]={0};
    Editor e={.copies=unpack(&data)};
    assert(e.copies.count==4 && data.p && !data.n);
    assert(!material_copies(&e,source,2,1,4,names,2));
    assert(!material_copies(&e,source,2,0,1,names,2));
    assert(!material_copies(&e,source,1,0,4,names,2));
    assert(material_copies(&e,source,2,0,4,names,2)==2 && eq(names[0],"y") && eq(names[1],"z"));
    // Only a blended secondary material reads the opacity slider.
    const uint8_t floats[]="\x91\x86\xaa" "ObjectType" "\x04\xa4" "Slot" "\x00\xaf" "CoordinateIndex"
        "\x00\xac" "MaterialName" "\xa1x\xa8" "Property" "\xa5" "alpha" "\xa5" "Value" "\xa1" "0";
    Bytes f={floats,sizeof(floats)-1};
    e.floats=unpack(&f);
    Actor a={.slot=4};
    Surface skin={.kind=FACE,.opacity=1},extra={.kind=FACE_DETAIL,.opacity=1};
    assert(editor_apply(&e,&a,&skin,source,4,0) && skin.opacity==1);
    assert(editor_apply(&e,&a,&extra,source,4,0) && extra.opacity==1);
    Surface liner={.kind=EYELINE,.opacity=1};
    assert(editor_apply(&e,&a,&liner,source,4,0) && liner.opacity==1);
    extra.shader=SHADER_ALPHA;
    assert(editor_apply(&e,&a,&extra,source,4,0) && extra.opacity==0 && a.float_edits==1);
    const uint8_t shader[]="\x91\x85\xaa" "ObjectType" "\x04\xa4" "Slot" "\x00\xaf" "CoordinateIndex"
        "\x00\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xb7" "Shader Forge/main_alpha";
    Bytes shader_data={shader,sizeof(shader)-1};
    e.shaders=unpack(&shader_data);
    assert(editor_apply(&e,&a,&liner,source,4,0) && blended(&liner) && liner.opacity==0);
    const uint8_t item_alpha[]="\x91\x85\xaa" "ObjectType" "\x02\xa4" "Slot" "\x00\xaf" "CoordinateIndex"
        "\x00\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xb7" "xukmi/MainItemAlphaPlus";
    shader_data=(Bytes){item_alpha,sizeof(item_alpha)-1};
    Editor item_editor={.shaders=unpack(&shader_data)};
    Surface plane={.kind=ACCESSORY,.opacity=1};
    assert(editor_apply(&item_editor,&(Actor){0},&plane,source,2,0));
    assert(blended(&plane) && plane.cap.cull==2);
    uint8_t pixels[]={0,0,0,0, 32,220,255,255};
    Surface light={.kind=ACCESSORY,.opacity=1,.item_emission=true,.shader=SHADER_OPAQUE,
        .edited=true,.mesh={.ni=6},.tex={2,1,4,sizeof(pixels),pixels}};
    Editor plain={0};
    assert(editor_apply(&plain,&a,&light,source,2,0) && blended(&light));
    light.shader=SHADER_OPAQUE;light.mesh.ni=36;
    assert(editor_apply(&plain,&a,&light,source,2,0) && !blended(&light));
    light.mesh.ni=6;pixels[3]=255;
    assert(editor_apply(&plain,&a,&light,source,2,0) && !blended(&light));
    const uint8_t texture_item[]="\x91\x85\xaa" "ObjectType" "\x02\xa4" "Slot" "\x00\xaf" "CoordinateIndex"
        "\x00\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xb9" "Shader Forge/main_texture";
    shader_data=(Bytes){texture_item,sizeof(texture_item)-1};
    item_editor.shaders=unpack(&shader_data);
    pixels[3]=0;pixels[7]=93;
    Surface ring={.kind=ACCESSORY,.opacity=1,.edited=true,.mesh={.ni=6},.tex={2,1,4,sizeof(pixels),pixels}};
    assert(editor_apply(&item_editor,&(Actor){0},&ring,source,2,0) && blended(&ring));
    ring.mesh.ni=36;
    assert(editor_apply(&item_editor,&(Actor){0},&ring,source,2,0) && !blended(&ring));
    Actor wearer={.skin={.79f,.66f,.55f}};
    Surface insert={.kind=CLOTH,.skin_panel=true,.opacity=1};
    assert(editor_apply(&plain,&wearer,&insert,source,1,0));
    assert(insert.kind==CLOTH && insert.colors[0].y==wearer.skin.y);
    insert.edited=true;
    assert(editor_apply(&plain,&wearer,&insert,source,1,0) && insert.colors[0].y==1);
    const uint8_t studio[]="\x91\x85\xaa" "ObjectType" "\x01\xa4" "Slot" "\x00\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xd9\x23" "Shader Forge/main_item_studio_alpha";
    shader_data=(Bytes){studio,sizeof(studio)-1};
    e.shaders=unpack(&shader_data);
    Surface veil={.kind=CLOTH,.opacity=1};
    assert(editor_apply(&e,&a,&veil,source,1,0) && veil.studio_alpha && blended(&veil));
    assert(editor_apply(&e,&a,&extra,source,4,0) && !extra.studio_alpha);
    e.shaders=(Value){0};
    for(int i=0;i<3;i++){
        Surface painted={.kind=i==0?BODY:i==1?FACE:FACE_SKIN,.opacity=1,.edited=true};
        assert(editor_apply(&e,&a,&painted,source,4,0) && len(sub(painted.colors[0],ONE))==0);
    }
    const uint8_t highlights[]="\x91\x86\xaa" "ObjectType" "\x04\xa4" "Slot" "\x00\xaf" "CoordinateIndex"
        "\x00\xac" "MaterialName" "\xa1x\xa8" "Property" "\xaa" "overcolor2" "\xa5" "Value" "\x94\x00\x01\x00\x01";
    data=(Bytes){highlights,sizeof(highlights)-1};
    e.colors=unpack(&data);
    Surface iris={.kind=IRIS,.opacity=1},white={.kind=WHITE,.opacity=1};
    assert(blended(&iris) && blended(&white));
    liner=(Surface){.kind=EYELINE,.opacity=1};
    assert(!blended(&liner));
    uint8_t sample=255;
    liner.tex.pixels=&sample;
    assert(blended(&liner));
    liner.tex.pixels=NULL;
    Surface face_layer={.kind=FACE_DETAIL,.render_queue=-1};
    iris.render_queue=white.render_queue=liner.render_queue=-1;
    assert(surface_queue(&face_layer,true)<surface_queue(&white,true));
    assert(surface_queue(&white,true)<surface_queue(&iris,true));
    assert(surface_queue(&iris,true)<surface_queue(&liner,true));
    face_layer.render_queue=3010;
    assert(surface_queue(&face_layer,true)==3010);
    assert(editor_apply(&e,&a,&iris,source,4,0) && !iris.glint_color[0].w);
    assert(iris.glint_color[1].w==1 && iris.glint_color[1].y==1);
    assert(editor_apply(&e,&a,&skin,source,4,0) && !skin.glint_color[1].w);
    e.standalone=true;
    assert(material_copies(&e,source,2,0,1,names,1)==1 && eq(names[0],"y"));
}
static void garment_shape(void){
    const uint8_t values[]={0x9e,0,0,0,0,1,0,1,1,0,1,1,1,1,1};
    Bytes data={values,sizeof(values)};
    Value sliders=unpack(&data);
    const uint8_t ext[]="\x81\xbe" "com.deathweasel.bepinex.pushup" "\x92\x00\x82"
        "\xae" "Pushup_TopData" "\x81\x04\x84\xac" "EnablePushup" "\x01\xa4" "Lift" "\x01\xa7" "Squeeze" "\x01\xae" "FlattenNipples" "\x01"
        "\xae" "Pushup_BraData" "\x81\x04\x83\xac" "EnablePushup" "\x01\xab" "UseAdvanced" "\x01\xa4" "Size" "\x02";
    data=(Bytes){ext,sizeof(ext)-1};
    Value plugin=unpack(&data);
    assert(!outfit_fit(sliders,plugin,NULL,4,0).active);
    assert(!outfit_fit(sliders,plugin,NULL,3,1).active);
    BodyFit fit=outfit_fit(sliders,plugin,NULL,4,1);
    assert(fit.active && fit.value[0]==1.1f && fit.value[1]==1 && fit.value[5]==0);
    assert(!fit.value[7] && !fit.value[9] && fit.value[8]==1);
    fit=outfit_fit(sliders,plugin,NULL,4,5);
    assert(fit.active && fit.value[0]==2 && fit.value[1]==0);
    assert(!outfit_fit(sliders,plugin,&(Value){0},4,1).active);
    assert(item(sliders,4).number==1);
}
static void light_profile(void){
    const uint8_t xml[]="<rampId>9</rampId><Graphic><rampId>7</rampId><shadowDepth>0</shadowDepth>"
        "<lineWidth>0</lineWidth><lineDepth>0.35</lineDepth></Graphic>";
    StudioLight l=studio_light((Bytes){xml,sizeof(xml)-1});
    assert(l.ramp==7 && !l.shadow_depth && !l.line_width && l.line_depth==.35f);
    const uint8_t bad[]="<Graphic><rampId>-1</rampId><shadowDepth>0.9bad</shadowDepth></Graphic>";
    l=studio_light((Bytes){bad,sizeof(bad)-1});
    assert(l.ramp==1 && l.shadow_depth==.26f && l.line_depth==1 && l.line_width==.307f);
    l=studio_light((Bytes){xml,sizeof(xml)-2});
    assert(l.ramp==1 && l.shadow_depth==.26f);
}
static void fabric_controls(void){
    #define FABRIC_ROW(key,value) "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex" \
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" key "\xa5" "Value" value
    const uint8_t values[]="\x92" FABRIC_ROW("\xa8" "Parallax","\xa4" "0.03")
        FABRIC_ROW("\xa9" "Occlusion","\xa4" "0.25");
    const uint8_t rim[]="\x92" FABRIC_ROW("\xa4" "rimV","\x01")
        FABRIC_ROW("\xa8" "rimpower","\x00");
    const uint8_t cloth_values[]="\x93" FABRIC_ROW("\xac" "DetailBLineG","\x01")
        FABRIC_ROW("\xad" "SpeclarHeight","\xa3" "0.8")
        FABRIC_ROW("\xb1" "notusetexspecular","\x01");
    #undef FABRIC_ROW
    Bytes data={values,sizeof(values)-1},name={(const uint8_t*)"x",1};
    Editor e={.floats=unpack(&data)};
    Actor a={.slot=4};
    Surface sheer={.category=110,.kind=CLOTH,.shader=SHADER_IBL_ALPHA,.opacity=1};
    assert(editor_apply(&e,&a,&sheer,name,1,5) && sheer.hosiery);
    assert(sheer.parallax==.01f && sheer.occlusion==.25f && a.float_edits==2);
    Surface plain={.kind=CLOTH,.shader=SHADER_ALPHA,.opacity=1};
    assert(editor_apply(&e,&a,&plain,name,1,5) && !plain.hosiery);
    assert(!plain.parallax && !plain.occlusion && a.float_edits==2);
    Surface bottom={.kind=CLOTH,.category=106,.shader=SHADER_IBL_ALPHA,.opacity=1};
    assert(editor_apply(&e,&a,&bottom,(Bytes){(const uint8_t*)"panst",5},1,1) && bottom.hosiery);
    assert(bottom.parallax==.002f && bottom.occlusion==1);
    assert(!bottom.rim && bottom.rim_power==1 && len(sub(bottom.colors[1],ONE))==0);
    Bytes edge={rim,sizeof(rim)-1};
    Editor light={.floats=unpack(&edge)};
    assert(editor_apply(&light,&a,&bottom,name,1,5) && bottom.rim==1 && bottom.rim_power==0);
    assert(cloth_shader((Bytes){(const uint8_t*)"Shader Forge/main_opaque",24}));
    assert(!cloth_shader((Bytes){(const uint8_t*)"Shader Forge/main_skin",22}));
    Node empty={0};
    Field saved={.node=&empty};
    Bytes options={cloth_values,sizeof(cloth_values)-1};
    Editor config={.floats=unpack(&options)};
    Surface jacket={.kind=CLOTH,.shader=SHADER_ALPHA,.opacity=1};
    assert(editor_material(&config,&a,&jacket,name,1,5,saved));
    assert(jacket.native_cloth && jacket.dual_ramp && blended(&jacket));
    assert(jacket.spec_alpha==1 && jacket.detail_line==1 && jacket.spec_height==.8f && jacket.spec_clear==1);
    const uint8_t switch_shader[]="\x91\x85\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xb0" "IBL_Shader_alpha";
    options=(Bytes){switch_shader,sizeof(switch_shader)-1};
    config.shaders=unpack(&options);
    Surface replaced={.kind=CLOTH,.opacity=1};
    assert(editor_material(&config,&a,&replaced,name,1,5,saved));
    assert(!replaced.native_cloth && !replaced.dual_ramp && replaced.shader==SHADER_IBL_ALPHA);
    Surface swapped={.kind=CLOTH,.shader=SHADER_IBL_ALPHA,.edited=true,.mask={.pixels=(uint8_t*)"x"}};
    assert(editor_apply(&e,&a,&swapped,name,1,5) && len(sub(swapped.colors[0],ONE))==0);
    Surface atlas={.kind=CLOTH,.tex=swapped.mask,.colors={{1,0,0}}};
    Surface masked=atlas,solid=atlas,prop=atlas;
    masked.mask=atlas.tex;
    solid.tex=(Image){0};
    prop.kind=ACCESSORY;
    assert(editor_apply(&e,&a,&atlas,name,1,5) && len(sub(atlas.colors[0],ONE))==0);
    assert(editor_apply(&e,&a,&masked,name,1,5) && masked.colors[0].y==0);
    assert(editor_apply(&e,&a,&solid,name,1,5) && solid.colors[0].y==0);
    assert(editor_apply(&e,&a,&prop,name,2,5) && prop.colors[0].y==0);
    const uint8_t tint[]="\x91\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xa5" "Color" "\xa5" "Value" "\x94\x00\x01\x00\x01";
    data=(Bytes){tint,sizeof(tint)-1};
    e.colors=unpack(&data);
    assert(editor_apply(&e,&a,&swapped,name,1,5) && len(sub(swapped.colors[0],v(0,1,0)))==0);
    assert(editor_apply(&e,&a,&atlas,name,1,5) && len(sub(atlas.colors[0],v(0,1,0)))==0);
    Surface uniform={.kind=CLOTH,.edited=true,.mask=swapped.mask};
    assert(editor_apply(&e,&a,&uniform,name,1,5));
    assert(len(sub(uniform.colors[0],v(0,1,0)))==0);
    for(int k=1;k<3;k++)assert(len(sub(uniform.colors[k],ONE))==0);
    uniform.edited=false;
    uniform.colors[1]=ZERO;
    assert(editor_apply(&e,&a,&uniform,name,1,5) && len(uniform.colors[1])==0);
    Surface dyed={.kind=CLOTH,.cap={.uts=true},.shader=SHADER_ALPHA,.edited=true,.mask=swapped.mask};
    assert(editor_apply(&e,&a,&dyed,name,1,5));
    assert(len(sub(dyed.colors[0],v(0,1,0)))==0 && len(sub(dyed.colors[1],ONE))==0);
    const uint8_t plus[]="\x91\x85\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xb3" "xukmi/MainAlphaPlus";
    data=(Bytes){plus,sizeof(plus)-1};
    Editor alpha={.shaders=unpack(&data),.colors=e.colors};
    Surface painted={.kind=CLOTH,.edited=true,.mask=swapped.mask,.opacity=.75f};
    assert(editor_apply(&alpha,&a,&painted,name,1,5) && painted.shader==SHADER_ALPHA);
    assert(painted.opacity==.75f && len(sub(painted.colors[0],ONE))==0);
    // A saved item shader can replace the generated clothing map without
    // replacing the original mask. Preserve the explicit green tint only.
    const uint8_t item_shader[]="\x91\x85\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xa9" "KKUSSitem";
    data=(Bytes){item_shader,sizeof(item_shader)-1};
    Editor print={.shaders=unpack(&data),.colors=e.colors,.standalone=true};
    Surface skirt={.kind=CLOTH,.edited=true,.mask=swapped.mask};
    assert(editor_apply(&print,&a,&skirt,name,1,5) && skirt.shader==SHADER_BASE);
    assert(len(sub(skirt.colors[0],v(0,1,0)))==0 && len(sub(skirt.colors[1],ONE))==0);
    const uint8_t power[]="\x91\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xab" "ShadowPower" "\xa5" "Value" "\xa3" "0.7";
    data=(Bytes){power,sizeof(power)-1};
    print.floats=unpack(&data);
    assert(editor_material(&print,&a,&skirt,name,1,5,saved));
    assert(skirt.fabric_shadow && skirt.shadow.x==.7f && skirt.shadow.z==.7f);
    const uint8_t sheer_shader[]="\x91\x85\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xaa" "KKUSSalpha";
    data=(Bytes){sheer_shader,sizeof(sheer_shader)-1};
    print.shaders=unpack(&data);
    Surface glove={.kind=CLOTH,.edited=true,.mask=swapped.mask,.opacity=1};
    assert(editor_material(&print,&a,&glove,name,1,5,saved));
    assert(glove.shader==SHADER_ALPHA && blended(&glove) && glove.native_cloth);
    assert(glove.fabric_shadow && glove.shadow.x==.85f && glove.shadow.z==.85f && glove.opacity==1);
    assert(len(sub(glove.colors[0],v(0,1,0)))==0 && len(sub(glove.colors[1],ONE))==0);
    e.colors=(Value){0};
    assert(editor_apply(&e,&a,&dyed,name,1,5) && len(sub(dyed.colors[0],ONE))==0);
    dyed.edited=false;
    dyed.colors[2]=ZERO;
    assert(editor_apply(&e,&a,&dyed,name,1,5) && len(dyed.colors[2])==0);
    const uint8_t width[]="\x91\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xaa" "LineWidthS" "\xa5" "Value" "\xa4" "0.35";
    data=(Bytes){width,sizeof(width)-1};
    e.floats=unpack(&data);
    assert(editor_apply(&e,&a,&uniform,name,1,5) && uniform.line_width==.35f);
    const uint8_t matcap[]="\x91\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xa6" "MatCap" "\xa5" "Value" "\xa3" "0.6";
    data=(Bytes){matcap,sizeof(matcap)-1};
    e.floats=unpack(&data);
    assert(editor_apply(&e,&a,&plain,name,1,5) && !plain.cap.amount);
    plain.cap.uts=true;
    assert(editor_apply(&e,&a,&plain,name,1,5) && plain.cap.amount==.6f && plain.cap.base_normal==1);
    assert(plain.cap.bump==1 && !plain.cap.ortho && !plain.cap.shadow_mix && plain.cap.cull==0);
    assert(!plain.detail_strength && !plain.normal_scale2 && !plain.specular_power);
    const uint8_t sides[]="\x91\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xa8" "CullMode" "\xa5" "Value" "\xa1" "2";
    data=(Bytes){sides,sizeof(sides)-1};
    e.floats=unpack(&data);
    assert(editor_apply(&e,&a,&plain,name,1,5) && plain.cap.cull==2);
    assert(plain.shade_color[1].x==.6f && !plain.cap.rim && plain.cap.rim_power==.1f);
    assert(plain.cap.base_as_first==1 && plain.cap.first_as_second==0);
    assert(!plain.cap.light_mix && len(sub(plain.cap.light_axis,v(-.5f,.9f,-1)))<1e-5f);
    const uint8_t uts[]="\x96"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xa6" "Is_BLD" "\xa5" "Value" "\xa4" "0.15"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xb1" "Offset_X_Axis_BLD" "\xa5" "Value" "\xa3" "0.3"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xb2" "Inverse_Z_Axis_BLD" "\xa5" "Value" "\xa1" "0"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xac" "Use_1stAs2nd" "\xa5" "Value" "\xa4" "0.85"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xa8" "RimLight" "\xa5" "Value" "\xa3" "0.2"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xb3" "RimLight_InsideMask" "\xa5" "Value" "\xa4" "0.07";
    data=(Bytes){uts,sizeof(uts)-1};
    e.floats=unpack(&data);
    assert(editor_apply(&e,&a,&plain,name,1,5) && plain.cap.rim==.2f && plain.cap.rim_inside==.07f);
    assert(plain.cap.light_mix==.15f && len(sub(plain.cap.light_axis,v(3,.9f,1)))<1e-5f);
    assert(!plain.cap.rim_hard && !plain.cap.rim_normal && !plain.cap.rim_direction);
    assert(plain.cap.first_as_second==.85f && surface_map(&plain,MAP_SHADE1)==plain.fx+FX_SHADE1);
    assert(surface_map(&plain,MAP_SHADE2)==plain.fx+FX_SHADE2);
    data=(Bytes){matcap,sizeof(matcap)-1};
    e.floats=unpack(&data);
    const uint8_t knit[]="\x91\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xaa" "ShaderName" "\xb4" "Rinfu/StockingShader"
        "\xab" "RenderQueue" "\xcd\x0a\xf0";
    data=(Bytes){knit,sizeof(knit)-1};
    e.shaders=unpack(&data);
    Surface pattern={.kind=CLOTH,.opacity=1,.copy=true};
    assert(!editor_apply(&e,&a,&pattern,name,1,5));
    pattern.edited=true;
    assert(editor_apply(&e,&a,&pattern,name,1,5) && blended(&pattern));
    assert(pattern.render_queue==2800 && plain.render_queue==-1);
    Surface fitted={.kind=CLOTH,.hosiery=true,.render_queue=-1};
    Surface dress={.kind=CLOTH,.render_queue=-1};
    assert(surface_queue(&pattern,true)==2800 && surface_queue(&fitted,true)<surface_queue(&dress,true));
    assert(surface_queue(&fitted,false)==surface_queue(&dress,false));
    fitted.fabric_decal=true;
    assert(surface_queue(&fitted,true)==surface_queue(&dress,true));
    assert(pattern.knit.enabled && !pattern.cap.uts && pattern.knit.scale==4);
    // A previous shader's MatCap float must not enable MatcapIntensity.
    assert(!pattern.cap.amount && pattern.hosiery);
    assert(pattern.normal_scale==8 && pattern.rim_power==1);
    assert(pattern.knit.outline==0);
    const uint8_t weave[]="\x94"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xac" "OutlineWidth" "\xa5" "Value" "\xa4" "0.01"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xaf" "NormalIntensity" "\xa5" "Value" "\xa2" "16"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xa8" "RimPower" "\xa5" "Value" "\xa1" "3"
        "\x86\xaa" "ObjectType" "\x01\xa4" "Slot" "\x05\xaf" "CoordinateIndex"
        "\x04\xac" "MaterialName" "\xa1x\xa8" "Property" "\xae" "RotateMatcapUV" "\xa5" "Value" "\xa4" "-0.5";
    data=(Bytes){weave,sizeof(weave)-1};
    e.floats=unpack(&data);
    assert(editor_apply(&e,&a,&pattern,name,1,5));
    assert(pattern.normal_scale==16 && pattern.rim_power==3 && pattern.knit.rotation==-.5f);
    assert(pattern.knit.outline==.01f);
    assert(surface_map(&plain,MAP_CAP)==plain.fx+FX_CAP && surface_map(&plain,MAP_GLINT_DOWN)==plain.glint+1);
}
static void long_editor_list(void){
    const uint8_t other[]="\x82\xaa" "ObjectType" "\x01\xaf" "CoordinateIndex" "\x00";
    size_t n=sizeof(other)-1;
    uint8_t *rows=malloc(4099*n);
    assert(rows);
    for(size_t i=0;i<4099;i++)memcpy(rows+i*n,other,n);
    rows[4097*n-1]=4;             // selected outfit
    rows[4097*n+12]=3;            // coordinate-zero global
    Editor e={.floats={.kind=LIST,.count=4099,.raw={rows,4099*n}}};
    void *selected=editor_select(&e,4);
    assert(selected && e.floats.count==2);
    assert(integer(member(item(e.floats,0),"CoordinateIndex"),-1)==4);
    assert(integer(member(item(e.floats,1),"ObjectType"),-1)==3);
    free(selected);free(rows);
}
static void displacement_test(void){
    uint8_t pixels[]={255,0,0,255, 255,0,0,0, 0,0,0,255};
    size_t n=0;
    void *png=tdefl_write_image_to_png_file_in_memory(pixels,3,1,4,&n);
    assert(png);
    Vertex vertices[3]={0};
    for(int i=0;i<3;i++){
        vertices[i].uv[0]=(i+.5f)/3;
        vertices[i].normal=v(0,0,1);
    }
    Surface layers[2]={{.mesh={.nv=3,.vertices=vertices},
        .displacement={.enabled=true,.full=.25f,.multiplier=.5f,.uv={1,1,0,0},.texture={png,n}}}};
    Actor a={.surfaces=layers,.ns=2};
    load_details(&a);
    assert(!layers[0].displacement.texture.n);
    for(int i=0;i<3;i++)assert(fabsf(vertices[i].pos.z-.005f*(1.25f-i))<1e-6f);

    // Two adjacent triangles traverse the common edge in opposite directions.
    Vertex quad[4]={0};
    for(int i=0;i<4;i++){
        quad[i].uv[0]=(i%2?5.f:1.f)/6;
        quad[i].uv[1]=i/2;
        quad[i].normal=v(0,0,1);
    }
    uint32_t indices[]={0,1,2,2,1,3};
    layers[0].mesh=(Mesh){.nv=4,.ni=6,.vertices=quad,.indices=indices};
    layers[0].displacement.maximum=3;
    layers[0].displacement.density=(Bytes){png,n};
    layers[0].displacement.texture=(Bytes){png,n};
    load_details(&a);
    Patch patch=layers[0].patch;
    assert(patch.nv==20 && patch.ni==54 && patch.divisions==3);
    assert(!layers[0].displacement.density.n);
    // The common midpoint is red, despite the zero alpha in that texel.
    assert((patch.points[6].ids[3]&1023)==1023 && (patch.points[12].ids[3]>>20)==1023);
    assert(patch.points[6].coarse==patch.points[12].coarse);
    assert(fabsf(patch.points[2].coarse-.005f*(.25f-1.f/3))<1e-6f);
    V3 positions[20]={0};
    for(int i=0;i<patch.nv;i++){
        Domain d=patch.points[i];
        float w[]={d.bary.x,d.bary.y,d.bary.z};
        assert(fabsf(w[0]+w[1]+w[2]-1)<1e-6f);
        for(int j=0;j<3;j++){
            assert(d.ids[j]<4 && w[j]>=0);
            positions[i].x+=w[j]*(d.ids[j]%2);
            positions[i].y+=w[j]*(d.ids[j]/2);
        }
        positions[i].z=d.bary.w;
    }
    for(int i=0;i<patch.ni;i+=3){
        uint32_t *t=patch.indices+i;
        assert(t[0]<20 && t[1]<20 && t[2]<20);
        V3 p=positions[t[0]],q=positions[t[1]],r=positions[t[2]];
        assert(fabsf(cross(sub(q,p),sub(r,p)).z-1.f/9)<1e-6f);
    }
    assert(!memcmp(positions+6,positions+12,sizeof(V3)));
    assert(!memcmp(positions+8,positions+11,sizeof(V3)));
    assert(fabsf(positions[2].z-.005f*(.25f+(2*powf(2.f/3,1/2.2f)-1)/3))<1e-6f);
    assert(quad[0].pos.z==0);
    free(patch.points);free(patch.indices);
    mz_free(png);

    // A second UV island duplicates one edge with split normals. A
    // translucent copy has its own material normals on the same template.
    Vertex seam[6]={0},copy[6];
    uint32_t split[]={0,1,2,3,4,5};
    for(int i=0;i<6;i++){
        int h=indices[i];
        seam[i].pos=v(h%2,h/2,0);
        seam[i].normal=unit(v(i<3?.2f:-.2f,0,1));
    }
    memcpy(copy,seam,sizeof(seam));
    copy[0].normal=v(0,0,1);
    layers[0]=(Surface){.hosiery=true,.mesh={.nv=6,.ni=6,.vertices=seam,.indices=split},
        .displacement={.enabled=true,.maximum=4}};
    layers[1]=(Surface){.hosiery=true,.mesh={.nv=6,.ni=6,.vertices=copy,.indices=split}};
    layers[0].cap.uts=true;
    load_details(&a);
    assert(layers[0].cap.single_hosiery && !layers[1].cap.single_hosiery);
    for(int i=0;i<2;i++){
        Patch p=layers[i].patch;
        assert(p.nv==42 && p.ni==150 && p.fitted && p.smooth==.5f && p.planes);
        assert(p.planes[1].z==1 && p.planes[4].z==1 && p.planes[0].x==0);
        assert(p.planes[2].x==p.planes[3].x && p.planes[2].x==0);
        free(p.points);free(p.indices);free(p.planes);
    }
    assert(seam[0].normal.x>0 && seam[4].normal.x<0 && copy[0].normal.x==0);
    layers[0].patch=layers[1].patch=(Patch){0};
    layers[0].displacement=(Displacement){.enabled=true,.maximum=4,.minimum=1,.bias=75,
        .smooth_set=true,.smooth=1};
    layers[1].knit.enabled=true;
    load_details(&a);
    assert(!layers[0].cap.single_hosiery && !layers[1].cap.single_hosiery);
    for(int i=0;i<2;i++){
        Patch p=layers[i].patch;
        assert(!p.fitted && p.smooth==1 && p.divisions==5);
        assert(p.levels.x==75 && p.levels.y==1 && p.levels.z==4);
        free(p.points);free(p.indices);free(p.planes);
    }
}
static void shared_maps(void){
    // Two opposing normals have zero mean slope but nonzero variance.
    const uint8_t input[]={7,0,7,128,7,255,7,127,2,128,5,0};
    uint8_t packed[sizeof(input)];
    normal_moments(packed,input,3);
    const uint8_t expected[]={0,0,255,128,0,255,255,127,255,128,0,0};
    assert(!memcmp(packed,expected,sizeof(packed)));
    // A transparent white neighbour must contribute no RGB to an eye mip.
    const uint8_t eye[]={255,255,255,0,213,9,0,128,7,129,3,255};
    const uint8_t weighted[]={0,0,0,0,107,5,0,128,7,129,3,255};
    premultiply_rgba(packed,eye,3);
    assert(!memcmp(packed,weighted,sizeof(packed)));
    uint32_t pixels[]={0xff112233,0xff778899};
    size_t n=0;
    void *png=tdefl_write_image_to_png_file_in_memory(pixels,2,1,4,&n);
    assert(png);
    Bytes data={png,n};
    Actor a={.surfaces=calloc(2,sizeof(Surface)),.ns=2,.texture_limit=64};
    Image *x=&a.surfaces[0].tex,*y=&a.surfaces[1].tex;
    assert(install_map(&a,x,data,false) && install_map(&a,y,data,false));
    assert(x->pixels==y->pixels && x->ref->users==2 && a.texture_bytes==8);
    assert(!install_map(&a,x,slice(data,0,n/2),true) && x->ref==y->ref);
    assert(install_map(&a,x,data,true) && x->pixels!=y->pixels && a.texture_bytes==16);
    assert(install_map(&a,x,data,false) && x->ref==y->ref && a.texture_bytes==8);
    release_map(&a,y);
    assert(a.texture_bytes==8 && !memcmp(x->pixels,pixels,8));
    release_map(&a,x);
    assert(!a.texture_bytes);
    // Identical pixels, different channel layouts selected by the shader.
    a.surfaces[0].shader=SHADER_IBL_ALPHA;
    for(int i=0;i<2;i++)for(int k=0;k<2;k++)a.surfaces[i].requested[k]=data;
    load_details(&a);
    for(int k=0;k<2;k++){
        assert(a.surfaces[0].encoding[k]==2 && a.surfaces[1].encoding[k]==1);
        for(int i=0;i<2;i++)release_map(&a,&a.surfaces[i].fx[k]);
    }
    assert(!a.texture_bytes);
    a.surfaces[0].shader=SHADER_BASE;
    // A packed, gamma-encoded cloth normal may have white in R.
    // The other material shares the bytes but keeps its normal layout.
    const uint8_t ag[]={255,187,187,127,255,188,187,129};
    size_t size=0;
    void *normal_png=tdefl_write_image_to_png_file_in_memory(ag,2,1,4,&size);
    assert(normal_png);
    a.surfaces[0].native_cloth=true;
    for(int i=0;i<2;i++)a.surfaces[i].requested[FX_NORMAL]=(Bytes){normal_png,size};
    load_details(&a);
    assert(a.surfaces[0].encoding[0]==3 && a.surfaces[1].encoding[0]==1);
    for(int i=0;i<2;i++)release_map(&a,&a.surfaces[i].fx[FX_NORMAL]);
    a.surfaces[0].native_cloth=false;
    mz_free(normal_png);
    a.texture_limit=8;
    assert(!install_map(&a,x,data,false) && !a.texture_bytes);
    // A coordinate mask follows the mounted top, not the bottom.
    const uint8_t head[]="\x81\xa4" "KCOX" "\x92\x02\x81\xa8" "Overlays"
        "\x81\x04\x81\xa8" "BodyMask" "\x92\xc4";
    uint8_t msg[512];
    assert(n<256);
    memcpy(msg,head,sizeof(head)-1);
    msg[sizeof(head)-1]=(uint8_t)n;
    memcpy(msg+sizeof(head),png,n);
    msg[sizeof(head)+n]=0;
    Bytes wire={msg,sizeof(head)+n+1};
    Value plugin=unpack(&wire);
    a.texture_limit=64;a.surfaces[1].kind=FACE;
    clothes_overlays(&a,plugin,4);
    assert(!a.body_masks);
    a.garments=1;a.partial=1;a.wear.off=2;
    clothes_overlays(&a,plugin,3);
    assert(!a.body_masks);
    clothes_overlays(&a,plugin,4);
    assert(a.body_masks==1 && !memcmp(a.surfaces[0].mask.pixels,pixels,8));
    Surface *inner=a.surfaces+1;
    inner->kind=CLOTH;inner->category=200;
    const uint8_t inner_head[]="\x81\xa4" "KCOX" "\x92\x02\x81\xa8" "Overlays"
        "\x81\x04\x81\xa9" "InnerMask" "\x92\xc4";
    memcpy(msg,inner_head,sizeof(inner_head)-1);
    msg[sizeof(inner_head)-1]=(uint8_t)n;
    memcpy(msg+sizeof(inner_head),png,n);
    msg[sizeof(inner_head)+n]=0;
    wire=(Bytes){msg,sizeof(inner_head)+n+1};
    plugin=unpack(&wire);
    clothes_overlays(&a,plugin,4);
    assert(inner->coverage && inner->under.pixels && !inner->over.pixels);
    actor_free(&a);mz_free(png);
}
#include "motion.h"
#include "actor_test.h"
#include "catalog.h"

static int bundle_test(const char *path) {
    Source s=source_open(path);
    Bundle u;
    if(!bundle_open(&u,s.bytes)) {source_close(&s);return 1;}
    Bytes b=bundle_get(&u,0,0,20);
    uint32_t meta=be32(&b);
    be32(&b);
    uint32_t version=be32(&b);
    printf("files=%d blocks=%d meta=%u serial=%u decoded=%zu\n",u.files,u.count,meta,version,u.decoded);
    assert(b.p && !bundle_get(&u,0,SIZE_MAX,123).p);
    if(u.count>1 && u.entries[0].size>u.blocks[0].size+4) {
        size_t edge=u.blocks[0].size;
        Bytes span=bundle_get(&u,0,edge-4,8);
        assert(span.p && !memcmp(span.p,bundle_get(&u,0,edge-4,4).p,4)
              && !memcmp(span.p+4,bundle_get(&u,0,edge,4).p,4));
    }
    bundle_close(&u);
    source_close(&s);
    return 0;
}
#include <SDL3/SDL_main.h>

static void data_test(void) {
    const uint8_t dict[]={0x81,0xa1,'a',0x93,0xd1,255,253,0xca,63,0,0,0,0xc4,1,'b'};
    Bytes s={dict,sizeof(dict)};
    Value a=member(unpack(&s),"a");
    assert(s.p && !s.n && a.count==3);
    assert(integer(item(a,0),0)==-3 && item(a,1).number==0.5 && eq(item(a,2).raw,"b"));
    for(size_t i=0;i<sizeof(dict);i++){
        s=(Bytes){dict,i};
        unpack(&s);
        assert(!s.p);
    }
    uint8_t nest[55];
    memset(nest,0x91,sizeof(nest));
    s=(Bytes){nest,sizeof(nest)};
    unpack(&s);
    assert(!s.p && !slice((Bytes){dict,2},SIZE_MAX,1).p);
    assert(safe_path("a/b.c") && !safe_path("a/../b") && !safe_path("a/.. /b"));
}

static void compressed_block(void){
    // Synthetic LZMA1 stream, known size without an end marker.
    const char plain[]="UnityFS.UnityFS.UnityFS.UnityFS.UnityFS.Raw data.UnityFS.UnityFS.UnityFS.UnityFS.UnityFS.";
    uint8_t packed[]={0x5d,0,0x10,0,0,0,0x2a,0x9b,0x89,0x27,0x78,0x61,0x25,0xf4,
        0x73,0x94,0x2c,0xa8,0xa9,0x26,0x7f,0x40,1,0x61,0x42,0x58,0xa9,0xba,0xfc,0x40,0x2e,0x80,0};
    uint8_t out[sizeof(plain)];
    Bytes input={packed,sizeof(packed)};
    assert(lzma_block(input,out,sizeof(out)-1) && !memcmp(out,plain,sizeof(out)-1));
    assert(!lzma_block(input,out,sizeof(out)-2) && !lzma_block(input,out,sizeof(out)));
    for(size_t i=0;i<input.n;i++)assert(!lzma_block(slice(input,0,i),out,sizeof(out)-1));
    packed[0]=225;
    assert(!lzma_block(input,out,sizeof(out)-1));
}
int main(int argc, char **argv) {
    _set_error_mode(_OUT_TO_STDERR);
    if(argc==5 && !strcmp(argv[1],"wear"))return wear_test(argv[2],argv[3],atoi(argv[4]));
    if(argc==3 && !strcmp(argv[1],"inspect"))return inspect(argv[2]);
    if(argc==3 && !strcmp(argv[1],"bundle"))return bundle_test(argv[2]);
    uint8_t dst[8], in[]={0x22,'a','b',2,0};
    assert(lz4_read((Bytes){in,5},dst,8) && !memcmp(dst,"abababab",8));
    assert(!lz4_read((Bytes){in,4},dst,8) && !lz4_read((Bytes){in,5},dst,7));
    compressed_block();
    if(argc==6 && !strcmp(argv[1],"objects"))return inspect_objects(argv[2],atoi(argv[3]),atoi(argv[4]),atoi(argv[5]));
    if(argc==4 && !strcmp(argv[1],"resolve"))return resolve(argv[2],argv[3]);
    if(argc==4 && !strcmp(argv[1],"tree"))return tree(argv[2],argv[3]);
    if((argc==5 || argc==6) && !strcmp(argv[1],"actor"))return actor_test(argv[2],argv[3],atoi(argv[4]),argc==6?argv[5]:NULL);
    if(argc==5 && !strcmp(argv[1],"pose"))return pose_test(argv[2],argv[3],argv[4]);
    if(argc==5 && !strcmp(argv[1],"session"))return load_test(argv[2],argv[3],atoi(argv[4]));
    if(argc==3 && !strcmp(argv[1],"audit"))return audit(argv[2]);
    if(argc==3 && !strcmp(argv[1],"index"))return index_test(argv[2]);
    if(argc==5 && !strcmp(argv[1],"motion-trace"))return motion_trace(argv[2],argv[3],atoi(argv[4]));
    if(argc==5 && !strcmp(argv[1],"physics"))return physics_test(argv[2],argv[3],atoi(argv[4]));
    if(argc==6 && (!strcmp(argv[1],"garment") || !strcmp(argv[1],"parts")))
        return garment_test(argv[2],argv[3],atoi(argv[4]),atoi(argv[5]),!strcmp(argv[1],"parts"));
    if(argc>=5 && !strcmp(argv[1],"batch"))return batch(argv[2],argv[3],atoi(argv[4]),argc==6 && !strcmp(argv[5],"all"),NULL,NULL);
    {
        Mat p=reversed_perspective(PI/4,1,.01f,50);
        assert(fabsf(point(p,v(0,0,-.01f)).z/.01f-1)<1e-6f);
        assert(fabsf(point(p,v(0,0,-50)).z)<1e-6f);
        // A fitted garment must remain closer than the underlying skin
        // across the entire zoom range, even at 50 micrometres apart.
        for(int i=1;i<=12;i++){
            float z=(float)i,d=z-.00005f;
            assert(point(p,v(0,0,-d)).z/d>point(p,v(0,0,-z)).z/z);
        }
    }
    card_test();
    {
        // Synthetic body table. A truncated record must leave the entire
        // rig intact. Shape precedes the per-card scale on FaceBase.
        Bone joints[4]={{.name="cf_s_head"},{.name="cf_s_neck"},
                        {.name="cf_hit_head"},{.name="cf_J_FaceBase"}};
        Actor a={.bones=joints,.base=3,.nb=4};
        for(int i=0;i<4;i++){
            joints[i].shaped=true;
            joints[i].pose=joints[i].shape=REST;
            joints[i].absolute=TARGET_SCALE|TARGET_ROTATION|TARGET_Y;
        }
        joints[2].pose.s=joints[2].shape.s=v(1.2f,1.2f,1.2f);
        joints[2].pose.t=v(0,.123f,0);
        joints[3].shape.s.x=1.2f;
        joints[3].modified=true;joints[3].length=1;
        joints[3].adjust=REST;joints[3].adjust.s.x=2;
        struct {uint32_t count;float row[3][9];} table={.count=3};
        table.row[1][3]=15;table.row[1][6]=.1f;
        table.row[2][1]=-.009f;table.row[2][7]=.15f;
        Bytes data={(const uint8_t*)&table,sizeof(table)};
        assert(!correct_head(&a,slice(data,0,data.n-1)));
        table.row[1][6]=NAN;
        assert(!correct_head(&a,data) && joints[0].shape.s.y==1 && joints[3].shape.s.x==1.2f);
        table.row[1][6]=.1f;
        assert(joints[2].shape.s.x==1.2f && correct_head(&a,data));
        customize_pose(&a);
        assert(fabsf(joints[0].pose.t.y+.009f)<1e-6f && joints[0].pose.s.y==1.15f);
        assert(joints[1].pose.s.x==1.1f && fabsf(joints[1].pose.r.x-sinf(PI/24))<1e-6f);
        assert(len(sub(joints[2].pose.s,v(1.08f,1.08f,1.08f)))<1e-6f && joints[2].pose.t.y==.123f);
        assert(len(sub(joints[3].pose.s,v(2.13913f,.869565f,.969049f)))<1e-5f);
    }
    {
        // A flat leaf stays flat through skinning, without affecting its parent.
        uint8_t records[]={0x91,0x92,0xa9,'c','f','_','J','_','T','e','s','t',
            0x91,0x94,0x93,0,0,1,1,0x93,0,0,0,0x93,0,0,0};
        const char header[]="\x81\xb3" "KKABMPlugin.ABMData" "\x92\x02\x81\xa8" "boneData" "\xc4";
        uint8_t data[sizeof(header)+sizeof(records)];
        memcpy(data,header,sizeof(header));
        data[sizeof(header)-1]=sizeof(records);
        memcpy(data+sizeof(header),records,sizeof(records));
        Bytes src={data,sizeof(data)};
        Bone bones[2]={{.name="cf_s_head",.parent=-1,.pose=REST},{.name="cf_J_Test",.parent=0,.pose=REST}};
        Actor a={.bones=bones,.base=1,.nb=2};
        abmx(&a,unpack(&src));
        customize_pose(&a);world_pose(&a);
        assert(a.modifiers==1 && bones[1].pose.s.x==0 && bones[1].pose.s.y==0 && bones[1].pose.s.z==1);
        assert(len(sub(point(bones[1].world,ONE),v(0,0,1)))==0 && bones[0].pose.s.x==1);
    }
    {
        Bone b[4]={{.parent=-1,.pose=REST},{.parent=0,.pose=REST},
                   {.parent=1,.pose=REST},{.parent=1,.pose=REST}};
        b[1].pose.t.y=.1f;b[2].pose.t.x=-.05f;b[3].pose.t.x=.05f;
        Actor a={.bones=b,.nb=4,.rest_lids=.08f,.lid_correction={0,.3f,.1f},
            .eyes={.root=0,.center=1,.pivot={2,3},.distance=1,.front={0,0,1},
                .separation=.05f,.low=-35,.high=25,.down=10,.up=-30,.bend=.4f,.lag=10}};
        world_pose(&a);
        V3 g=forward_gaze(&a);
        assert(fabsf(g.x-1.f/6)<1e-5f && fabsf(g.z+g.x)<1e-5f);
        assert(fabsf(g.y-atanf(.1f)*180/PI*.04f)<1e-5f);
        update_gaze(&a,1);
        assert(len(sub(a.eye_look,g))<1e-5f);
        b[0].pose.r=angles(0,.8f,0);b[0].pose.t=v(1,2,3);
        world_pose(&a);
        assert(len(sub(forward_gaze(&a),g))<1e-5f);
        update_gaze(&a,1);
        assert(a.eyelids[0]>.2f && a.eyelids[0]<.3f);
        update_gaze(&a,0);
        assert(a.eyelids[0]==1 && a.eyelids[1]==1);
    }
    assert(fabsf(face_open(.92f,1)-.92f)<1e-6f && face_open(1,1)==1);
    assert(fabsf(face_open(.83f,.5f)-.41f)<1e-6f && face_open(.92f,0)==0);
    {
        Actor a={.blink_frequency=1,.blink_speed=.15f,.rest_lids=.08f};
        Motion m=motion_start(&a);
        motion_update(&a,&m,NULL,.01f);
        float close=m.lids.duration;
        assert(close>=.15f && close<=.2f && m.lids.hold>=1 && m.lids.hold<=3);
        motion_update(&a,&m,NULL,close*.5f);
        assert(fabsf(a.eyelids[0]-.54f)<.001f && fabsf(a.brow-.5f)<.001f);
        a.independent_brow=true;
        motion_update(&a,&m,NULL,close*.5f);
        assert(a.eyelids[1]==1 && a.brow==0);
        for(int k=0;k<3 && m.lids.hold>0;k++)motion_update(&a,&m,NULL,.01f);
        assert(!m.lids.hold && m.lids.duration>=.15f && m.lids.duration<=.2f);
        motion_update(&a,&m,NULL,m.lids.duration*.5f);
        assert(fabsf(a.eyelids[1]-.54f)<.001f && a.brow==0);
        m.eyes=EYES_LEFT;
        motion_update(&a,&m,NULL,.02f);
        assert(a.eyelids[0]==1 && !a.eyelids[1]);
        m.eyes=EYES_MOTION;m.blink=false;
        motion_update(&a,&m,NULL,.1f);
        assert(fabsf(a.eyelids[0]-.08f)<1e-5f && a.brow==0);
    }
    {
        V4 st={1.5f,1,-.25f,0},control={.25f,.25f,.01f,0};
        V4 at=eye_offset(control,st,ZERO);
        assert(fabsf(at.x-.075f)<1e-6f && fabsf(at.y+.025f)<1e-6f && at.z==control.z);
        at=eye_offset(control,st,v(2,-2,0));
        assert(fabsf(len(v(at.x/.3f,at.y/.1f,0))-1)<1e-5f);
        Actor a={.no_blink=true,.rest_lids=.08f,.lid_correction={0,.33f,.17f}};
        Motion m=motion_start(&a);
        assert(!m.blink);
        motion_update(&a,&m,NULL,0);
        assert(fabsf(a.eyelids[0]-.08f)<1e-5f && a.brow==0 && len(a.eye_look)==0);
    }
    {
        Bone b={.pose=REST,.shaped=true,.modified=true,.length=2,
            .absolute=TARGET_Y|TARGET_SCALE|TARGET_ROTATION,
            .shape={.t={0,.04f,0},.r=IDQ,.s={4,1,1}},
            .adjust={.t={0,.01f,0},.r=IDQ,.s={.5f,1,1}}};
        b.pose.t=v(.1f,.03f,0);b.pose.s=v(.8f,1,1);b.pose.r=angles(0,.2f,0);
        Actor a={.nb=1,.bones=&b};
        customize_pose(&a);
        assert(fabsf(b.pose.t.y-.09f)<1e-6f && b.pose.t.x==.2f && b.pose.r.w==1 && b.pose.s.x==2);
    }
    {
        Surface parts[3]={{.kind=HAIR},{.kind=ACCESSORY,.accessory=1,.hide_hair=true},
            {.kind=ACCESSORY,.accessory=2,.hide_hair=true}};
        Bone bones[2]={{.dynamic=true},{.dynamic=true}};
        Binding binding[2]={{.joint=0},{.joint=1}};
        Vertex points[2]={0};
        points[0].weights[0]=points[1].weights[0]=1;
        points[1].joints[0]=1;
        uint32_t indices[]={1,1,1};
        parts[0].mesh=(Mesh){.vertices=points,.nv=2,.indices=indices,.ni=3,.bones=binding,.nb=2};
        Actor a={.surfaces=parts,.ns=3,.bones=bones,.nb=2};
        toggle_accessory(&a,1);assert(parts[0].hidden && !bones[1].weighted);
        toggle_accessory(&a,2);assert(!parts[0].hidden && bones[1].weighted && !bones[0].weighted);
        bones[1].velocity=ONE;
        toggle_accessory(&a,1);assert(parts[0].hidden && !bones[1].weighted && !len(bones[1].velocity));
    }
    section_test();
    particle_test();
    for(int i=0;i<LAYER_COUNT;i++)if(ALL_LAYERS&(1u<<i))assert(clothing_layer(clothes_category(i))==i);
    assert(clothing_layer(201)==0 && clothing_layer(212)==0 && clothing_layer(126)<0);
    assert(clothing_variant("n_panst_b") && !clothing_variant("n_panst_a"));
    assert(!clothing_variant("n_panst_band") && !clothing_variant("o_panst_00_b"));
    {
        Joint joints[]={{.name="prop",.parent=-1},{.name="cf_j_root",.parent=0},
                        {.name="cf_n_height",.parent=1},{.name="cf_j_hips",.parent=2}};
        Prefab p={.j=joints,.count=4};
        assert(body_armature(&p)==1);
        joints[2].parent=0;
        assert(body_armature(&p)<0);
        joints[2].parent=1;joints[3].parent=1;
        assert(body_armature(&p)<0);
    }
    assert(clothing_variant("n_top_b") && clothing_variant("n_bot_c.001"));
    assert(clothing_variant("n_bot_b_extra") && !clothing_variant("n_bot_a"));
    assert(!clothing_variant("n_top_blouse") && !clothing_variant("n_bot_costume"));
    {
        Bone bones[3]={
            {.name="cf_j_thigh00_L",.parent=-1,.pose=REST},
            {.name="cf_j_thigh00_R",.parent=-1,.pose=REST},
            {.name="cf_j_leg01_L",.parent=-1,.pose=REST}
        };
        bones[2].pose.t.y=-.5f;
        Vertex corners[8]={0};
        for(int i=0;i<8;i++){
            corners[i].pos=v(i&1?.15f:-.15f,i&2?.15f:-.15f,i&4?.1f:-.1f);
            corners[i].weights[0]=1;
        }
        uint32_t indices[]={0,1,2,1,2,3,4,5,6,5,6,7};
        Binding binding={0,identity()};
        Surface upper={.kind=CLOTH,.mesh={corners,indices,&binding,8,12,1}};
        int ends[]={3,6,12};
        Mesh group=upper.mesh,part;
        group.submeshes=3;group.ends=ends;
        corners[1].blink.y=.003f;corners[1].brow.y=-.007f;
        assert(mesh_part(&part,&group,0,2));
        assert(part.vertices[1].blink.y==.003f && part.vertices[1].brow.y==-.007f);
        assert(part.nv==4 && part.ni==6 && part.indices[3]==1 && part.indices[4]==2);
        assert(part.bones!=group.bones && part.bones[0].joint==binding.joint);
        mesh_free(&part);
        assert(mesh_part(&part,&group,2,3));
        assert(part.nv==4 && part.indices[0]==0 && part.vertices[0].pos.z==corners[4].pos.z);
        mesh_free(&part);
        assert(!mesh_part(&part,&group,1,4) && !mesh_part(&part,&group,2,2));
        ends[2]=15;assert(!mesh_part(&part,&group,2,3));
        Actor a={.bones=bones,.nb=3,.surfaces=&upper,.ns=1};
        assert(covers_hips(&a,0));
        upper.mesh.ni=6;assert(!covers_hips(&a,0));
        upper.mesh.ni=12;for(int i=0;i<8;i++)corners[i].pos.y+=.12f;
        assert(!covers_hips(&a,0));
        strcpy(bones[0].name,"cf_j_arm00_L");bones[0].pose.t.x=-.12f;
        strcpy(bones[1].name,"cf_j_arm00_R");bones[1].pose.t.x=.12f;
        strcpy(bones[2].name,"cf_j_waist02");bones[2].pose.t=ZERO;
        binding.joint=2;
        for(int i=0;i<8;i++)corners[i].pos.y-=.12f;
        assert(covers_torso(&a,0));
        upper.mesh.ni=6;assert(!covers_torso(&a,0));
    }
    {
        Gallery g={.dir=SDL_strdup("test"),.count=10};
        g.paths=calloc(g.count,sizeof(char*));g.matches=calloc(g.count,sizeof(int));
        for(int i=0;i<g.count;i++)SDL_asprintf(g.paths+i,"test/分组 %d/Ab [%d].PNG",i%2,i);
        gallery_filter(&g,"");gallery_page(&g,1);gallery_page(&g,1);
        assert(g.found==10 && g.page==1 && !gallery_path(&g,2));
        gallery_filter(&g,"分组 1/ab");assert(g.found==5 && g.page==0);
        gallery_filter(&g,"[9]");assert(g.found==1 && gallery_path(&g,0)==g.paths[9]);
        assert(gallery_hit(50,150)==0 && gallery_hit(852,480)==7 && gallery_hit(289,200)<0);
        gallery_free(&g);
    }
    {
        Bone head={.name="cf_j_head",.parent=-1,.world=identity()};
        Binding bind={0,identity()};
        Vertex face[10]={0},cover[500]={0};
        for(int i=0;i<10;i++){
            face[i].weights[0]=1;
            if(i<9)face[i].pos=v((i-4)*.012f,.2f,.08f);
        }
        uint32_t triangles[]={0,1,2,1,2,3};
        for(int i=0;i<4;i++){
            cover[i].weights[0]=1;
            cover[i].pos=v(i&1?.07f:-.07f,.18f,i&2?.10f:.06f);
        }
        Surface pieces[]={
            {.kind=FACE,.mesh={face,NULL,&bind,10,0,1}},
            {.kind=ACCESSORY,.category=122,.opacity=1,.mesh={cover,triangles,&bind,500,6,1}}
        };
        Actor test={.bones=&head,.nb=1,.surfaces=pieces,.ns=2};
        fit_crown(&test);
        assert(pieces[1].crown>0 && pieces[1].crown<=.34f);
        pieces[1].crown=0;pieces[1].category=123;
        fit_crown(&test);assert(!pieces[1].crown);
        pieces[1].shader=SHADER_HAIR;
        fit_crown(&test);assert(pieces[1].crown>0);
        pieces[1].crown=0;pieces[1].copy=true;
        fit_crown(&test);assert(!pieces[1].crown);
        pieces[1].copy=false;pieces[1].kind=HAIR;pieces[1].shader=SHADER_BASE;
        fit_crown(&test);assert(pieces[1].crown>0);
        pieces[1].crown=0;
        for(int i=0;i<4;i++)cover[i].pos.x*=.2f;
        fit_crown(&test);assert(!pieces[1].crown);
        for(int i=0;i<4;i++){cover[i].pos.x*=5;cover[i].pos.y=.21f;}
        fit_crown(&test);assert(!pieces[1].crown);
    }
    {
        Vertex points[16]={0};
        Mesh island={.nv=16,.vertices=points};
        for(int i=0;i<14;i++){
            points[i].weights[0]=.75f;points[i].weights[1]=.25f;
            points[i].joints[0]=1;
        }
        points[14].pos.x=.006f;points[15].pos.x=.012f;
        assert(!fill_unbound(&island,2) && !points[14].weights[0]);
        points[15].pos.x=.009f;
        assert(fill_unbound(&island,2) && points[15].joints[0]==1 && points[14].weights[1]==.25f);
        assert(!fill_unbound(&island,3));
    }
    Vertex rigid={.joints={16,16,16,16}};
    assert(!restore_rigid_weight(&rigid,16));
    rigid.joints[2]=0;assert(!restore_rigid_weight(&rigid,27));
    rigid.joints[2]=16;assert(restore_rigid_weight(&rigid,27) && rigid.weights[0]==1);
    assert(!restore_rigid_weight(&rigid,27) && !restore_rigid_weight(&(Vertex){0},1));
    Vertex skin_test={.weights={.6f,.404f,-.004f,0},.joints={0,1,17,0}};
    assert(normalize_weights(&skin_test,2) && skin_test.weights[2]==0 &&
           fabsf(skin_test.weights[0]+skin_test.weights[1]-1)<1e-6f);
    skin_test.weights[0]=-.02f;assert(!normalize_weights(&skin_test,2));
    skin_test.weights[0]=NAN;assert(!normalize_weights(&skin_test,2));
    skin_test.weights[0]=.5f;skin_test.joints[0]=3;assert(!normalize_weights(&skin_test,2));
    Vertex tri[4]={ {.normal={0,0,-1}}, {.pos={1,0,0}}, {.pos={0,1,0}}, {0} };
    uint32_t face_indices[]={0,1,2};
    Mesh bad_normals={.vertices=tri,.indices=face_indices,.nv=4,.ni=3};
    repair_normals(&bad_normals);
    assert(tri[0].normal.z==-1 && tri[1].normal.z==-1 && tri[2].normal.z==-1 && tri[3].normal.y==1);
    Vertex exported={.weights={.75f,.29f,-.04f,0},.joints={0,1,9,0}};
    assert(repair_residuals(&exported) && normalize_weights(&exported,2));
    assert(exported.weights[2]==0 && fabsf(exported.weights[0]+exported.weights[1]-1)<1e-6f);
    exported.weights[2]=-.04f;assert(!repair_residuals(&exported));
    exported.weights[0]=.9f;exported.weights[1]=.2f;exported.weights[2]=-.1f;
    assert(!repair_residuals(&exported));
    Vertex face_stream={.weights={.81f,.21f,-.012f,-.008f},.joints={2,1,0,3}};
    assert(repair_residuals(&face_stream) && normalize_weights(&face_stream,4));
    assert(fabsf(face_stream.weights[0]-.81f/1.02f)<1e-6f && face_stream.weights[1]>0 &&
           !face_stream.weights[2] && !face_stream.weights[3]);
    face_stream=(Vertex){.weights={.81f,.24f,-.012f,-.008f}};
    assert(!repair_residuals(&face_stream));
    Vertex signed_pair={.weights={.55f,.59f,-.11f,-.03f},.joints={1,0,2,3}};
    assert(repair_residuals(&signed_pair) && normalize_weights(&signed_pair,2));
    assert(signed_pair.weights[2]==0 && signed_pair.weights[3]==0);
    signed_pair=(Vertex){.weights={.58f,.62f,-.1f,-.1f}};
    assert(!repair_residuals(&signed_pair));
    signed_pair=(Vertex){.weights={.55f,.59f,-.11f,-.03f},.joints={2,0,0,0}};
    assert(repair_residuals(&signed_pair) && !normalize_weights(&signed_pair,2));
    Vertex vertex={.pos={1,0,0},.weights={0.25f,0.75f},.joints={0,1}};
    Mat skin[2]={identity(),transform((TRS){ZERO,axis(v(0,0,1),PI/2),ONE})};
    assert(len(sub(deform(&vertex,skin),v(.25f,.75f,0)))<1e-5f);
    data_test();displacement_test();shared_maps();renderer_visibility();copy_rules();garment_shape();light_profile();fabric_controls();long_editor_list();hair_slots();component_edits();
    V3 anchor=v(.2f,.3f,0),crossing=v(.02f,.3f,0);
    V3 safe=limit_swing(anchor,crossing,ZERO,v(0,1,0),.08f);
    assert(fabsf(safe.x-.08f)<1e-5f && safe.y==anchor.y);
    assert(len(sub(limit_swing(crossing,crossing,ZERO,v(0,1,0),.08f),crossing))<1e-6f);
    assert(shader_kind((Bytes){(const uint8_t*)"Koikano/hair_main_sun_front",27})==SHADER_HAIR);
    assert(shader_kind((Bytes){(const uint8_t*)"xukmi/HairFrontPlus",19})==SHADER_HAIR);
    assert(shader_kind((Bytes){(const uint8_t*)"KKUTShair",9})==SHADER_HAIR);
    assert(shader_kind((Bytes){(const uint8_t*)"KKUTSalpha",10})==SHADER_ALPHA);
    const char *alpha_items[]={"xukmi/MainItemAlphaPlus","xukmi/MainItemAlphaPlusTess"};
    for(int i=0;i<SDL_arraysize(alpha_items);i++){
        Bytes name={(const uint8_t*)alpha_items[i],strlen(alpha_items[i])};
        Surface decal={.kind=ACCESSORY,.opacity=1,.shader=shader_kind(name)};
        assert(decal.shader==SHADER_ALPHA && blended(&decal));
    }
    assert(shader_kind((Bytes){(const uint8_t*)"xukmi/MainOpaquePlus",20})==SHADER_OPAQUE);
    const char *ibl="IBL_Shader_alpha";
    Surface sheer={.opacity=1,.shader=shader_kind((Bytes){(const uint8_t*)ibl,strlen(ibl)})};
    assert(sheer.shader==SHADER_IBL_ALPHA && blended(&sheer));
    sheer.shader=shader_kind((Bytes){(const uint8_t*)ibl,strlen(ibl)-1});
    assert(sheer.shader==SHADER_OTHER && !blended(&sheer));
    TRS bone = {v(1,2,3), axis(v(0,1,0), PI/2), v(1,2,1)};
    Mat world = transform(bone);
    V3 p = point(world,v(1,1,0));
    assert(len(sub(p,v(1,4,2))) < 1e-5f);
    assert(len(sub(point(inverse(world),p),v(1,1,0))) < 1e-5f);
    assert(mz_crc32(0,(void*)"123456789",9) == 0xcbf43926);
    printf("math, CRC and SDL %d OK\n", SDL_GetVersion());
    return 0;
}
