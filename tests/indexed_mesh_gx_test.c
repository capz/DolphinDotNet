#include "dnd_draw.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef float Mtx[3][4];
static float view_matrix[16],positions_x[10];
static int loaded;
enum {GX_VA_PTNMTXIDX=0,GX_DIRECT=20};
static void multiply(float *mv,const float *view,const float *world){
 assert(view==view_matrix);memcpy(mv,world,64);mv[12]+=view[12];
}
static void GX_LoadPosMtxImm(Mtx m,int index){
 assert(index>=3&&index<=27&&index%3==0);
 positions_x[index/3]=m[0][3];loaded++;
}
typedef unsigned char u8;
typedef unsigned short u16;
typedef struct {u8 r,g,b,a;} GXColor;
enum {GX_DISABLE=0,GX_SRC_REG=1,GX_LIGHTNULL=2,GX_DF_NONE=3,GX_AF_NONE=4,
 GX_COLOR0=5,GX_ALPHA0=6,GX_COLOR0A0=7,GX_VA_POS=8,GX_VA_TEX0=9,GX_VA_TEX1=10,
 GX_INDEX16=11,GX_TRIANGLES=12,GX_VTXFMT0=13,GX_VA_CLR0=14,GX_SRC_VTX=15};
static int states,invalidations,cache_invalidations,begins,positions,texcoords,expected_texcoords;
static int descriptors[16],counts[4];static const void *arrays[16];static int strides[16];
static bool state_valid=true;static u16 last_index;static GXColor material_color;
static bool indexed_layout;
static int vertex_colors;
static uint32_t checksum,recorded_draws,recorded_binds;
typedef struct {uint32_t bindings;} DndVertexState;
static void dnd_performance_add_draw(uint32_t binds){recorded_draws++;recorded_binds+=binds;}
static bool draw_state(const DndDrawTexture *t,const DndDrawMaterial *m,const float *w,DndVertexState *out)
{(void)m;(void)w;assert(out);out->bindings=t?1:0;states++;return state_valid;}
void dnd_draw_backend_invalidate_cache(void){invalidations++;}
static GXColor color(uint32_t c){return (GXColor){c>>24,c>>16,c>>8,c};}
static uint32_t tint(uint32_t a,uint32_t b){uint32_t c=0;for(int s=0;s<32;s+=8)c|=(((a>>s&255)*(b>>s&255)/255)<<s);return c;}
static void GX_InvVtxCache(void){cache_invalidations++;}
static void GX_SetChanCtrl(int channel,int enabled,int ambient,int material,int lights,int diffuse,int attenuation)
{assert(channel==GX_COLOR0||channel==GX_ALPHA0);assert(enabled==GX_DISABLE&&ambient==GX_SRC_REG&&(material==GX_SRC_REG||material==GX_SRC_VTX)&&lights==GX_LIGHTNULL&&diffuse==GX_DF_NONE&&attenuation==GX_AF_NONE);}
static void GX_SetChanMatColor(int channel,GXColor c){assert(channel==GX_COLOR0A0);material_color=c;}
static void GX_ClearVtxDesc(void){memset(descriptors,0,sizeof descriptors);}
static void GX_SetVtxDesc(int attribute,int mode){descriptors[attribute]=mode;}
static void GX_SetArray(int attribute,void *data,int stride){arrays[attribute]=data;strides[attribute]=stride;}
static void GX_Begin(int primitive,int format,u16 count){assert(primitive==GX_TRIANGLES&&format==GX_VTXFMT0&&count%3==0);counts[begins++]=count;}
static void GX_Position1x16(u16 index){last_index=index;positions++;checksum=checksum*31+index;}
static void GX_Color1x16(u16 index){assert(index==last_index);vertex_colors++;}
static void GX_TexCoord1x16(u16 index){assert(index==last_index);texcoords++;}
static void GX_End(void){assert(texcoords==positions*expected_texcoords);}
static bool style_options_active;static float style_options[40];
static int uv_calls,list_calls;static float observed_uv[2];static GXColor pass_colors[2];
static void managed_uv(int slot){assert(slot==0);observed_uv[uv_calls++]=style_options[8];}
static void GX_CallDispList(void *data,uint32_t bytes){assert(data&&bytes>0);pass_colors[list_calls++]=material_color;}
#include "dnd_indexed_mesh.inc"
int main(void) {
 DndDrawVertex vertices[3]={{0}};uint16_t indices[3]={2,0,1};float world[16]={0};
 DndDrawTexture texture={0};DndDrawMaterial material={0x80402080u,0,0,NULL,NULL};
 assert(dnd_draw_backend_mesh(vertices,indices,3,0x80c8ff80u,NULL,&material,world));
 assert(states==1&&begins==1&&positions==3&&cache_invalidations==1&&invalidations==0&&indexed_layout);
 assert(material_color.r==64&&material_color.g==50&&material_color.b==32&&material_color.a==64);
 assert(descriptors[GX_VA_POS]==GX_INDEX16&&descriptors[GX_VA_TEX0]==0);
 assert(arrays[GX_VA_POS]==&vertices[0].x&&strides[GX_VA_POS]==sizeof(DndDrawVertex));
 assert(checksum==(2u*31+0)*31+1);
 positions=texcoords=begins=0;expected_texcoords=1;
 assert(dnd_draw_backend_mesh(vertices,NULL,3,0xffffffffu,&texture,&material,world));
 assert(cache_invalidations==2&&descriptors[GX_VA_TEX0]==GX_INDEX16);
 assert(arrays[GX_VA_TEX0]==&vertices[0].u&&strides[GX_VA_TEX0]==sizeof(DndDrawVertex));
 dnd_draw_backend_mesh_changed();material.secondary=&texture;expected_texcoords=2;positions=texcoords=begins=0;
 assert(dnd_draw_backend_mesh(vertices,NULL,3,0xffffffffu,&texture,&material,world));
 assert(cache_invalidations==3&&descriptors[GX_VA_TEX1]==GX_INDEX16&&arrays[GX_VA_TEX1]==&vertices[0].u);
 for(int flags=32;flags<=128;flags*=2){int previous=states;material.flags=flags;assert(!dnd_draw_backend_mesh(vertices,NULL,3,0,NULL,&material,world));assert(states==previous);}
 // Projective coordinates are generated from the same indexed positions;
 // only normal-based generated modes require the expanded fallback.
 material.flags=256;positions=texcoords=begins=0;
 assert(dnd_draw_backend_mesh(vertices,NULL,3,0xffffffffu,&texture,&material,world));
 assert(positions==3&&arrays[GX_VA_POS]==&vertices[0].x);
 material.flags=0;state_valid=false;int previous=begins;
 assert(dnd_draw_backend_mesh(vertices,NULL,3,0,NULL,&material,world));assert(begins==previous);
 static uint16_t large[65538];for(int i=0;i<65538;i++)large[i]=(uint16_t)(i%3);
 state_valid=true;begins=positions=texcoords=0;checksum=0;
 uint32_t old_draws=recorded_draws,old_binds=recorded_binds;
 assert(dnd_draw_backend_mesh(vertices,large,65538,0,&texture,&material,world));
 assert(begins==2&&counts[0]==65535&&counts[1]==3&&positions==65538);
 assert(recorded_draws==old_draws+2&&recorded_binds==old_binds+1);
 material.secondary=NULL;material.color=0xffffffffu;begins=positions=texcoords=0;expected_texcoords=1;vertex_colors=0;
 assert(dnd_draw_backend_mesh_colors(vertices,indices,3,&texture,&material,world));
 assert(vertex_colors==3&&descriptors[GX_VA_CLR0]==GX_INDEX16&&arrays[GX_VA_CLR0]==&vertices[0].color);
 int before=states;material.color=0xfffffffeu;
 assert(!dnd_draw_backend_mesh_colors(vertices,indices,3,&texture,&material,world)&&states==before);
 material.color=0xffffffffu;material.flags=32;
 assert(!dnd_draw_backend_mesh_colors(vertices,indices,3,&texture,&material,world)&&states==before);
 material.flags=0;begins=positions=texcoords=0;vertex_colors=0;
 assert(dnd_draw_backend_mesh(vertices,indices,3,0xffffffffu,&texture,&material,world));
 assert(vertex_colors==0&&descriptors[GX_VA_CLR0]==0);
 uint32_t separate[3]={0xff0000ff,0x00ff00ff,0x0000ffff};begins=positions=texcoords=vertex_colors=0;
 assert(dnd_draw_backend_mesh_color_stream(vertices,indices,3,separate,&texture,&material,world));
 assert(arrays[GX_VA_CLR0]==separate&&strides[GX_VA_CLR0]==4);
 float saved[40];for(int i=0;i<40;i++)saved[i]=style_options[i]=(float)i;style_options_active=true;
 unsigned char commands[32]={0x90,0,3},passes[8]={255,0,0,128,0,255,0,64};float uv[12]={1,0,0,1,.25f,0,1,0,0,1,.75f,0};
 int prior_states=states;old_draws=recorded_draws;old_binds=recorded_binds;
 assert(dnd_draw_backend_mesh_passes(vertices,0xffffffff,&texture,&material,world,commands,32,3,passes,uv,2));
 assert(states==prior_states+1&&list_calls==2&&uv_calls==2&&observed_uv[0]==.25f&&observed_uv[1]==.75f);
 assert(pass_colors[0].r==255&&pass_colors[0].a==128&&pass_colors[1].g==255&&pass_colors[1].a==64);
 assert(recorded_draws==old_draws+2&&recorded_binds==old_binds+1&&style_options_active&&memcmp(saved,style_options,sizeof saved)==0);
 state_valid=false;assert(dnd_draw_backend_mesh_passes(vertices,0xffffffff,&texture,&material,world,commands,32,3,passes,uv,2));
 assert(list_calls==2&&memcmp(saved,style_options,sizeof saved)==0);
 state_valid=true;list_calls=0;
 DndArray *worlds[10];view_matrix[12]=12;
 for(int i=0;i<10;i++){
    worlds[i]=calloc(1,sizeof(DndArray)+64);assert(worlds[i]);
    ((float*)worlds[i]->data)[12]=(float)i;
 }
 DndMeshReplay replay={commands,32,10,worlds};
 int old_positions=positions;
 assert(dnd_draw_backend_instances(vertices,indices,3,0,true,&texture,&material,&replay));
 assert(descriptors[GX_VA_PTNMTXIDX]==GX_DIRECT&&loaded==9&&list_calls==1&&positions==old_positions);
 for(int i=1;i<10;i++)assert(positions_x[i]==12+i);
 replay.copies=1;
 assert(dnd_draw_backend_instances(vertices,indices,3,0,true,&texture,&material,&replay));
 assert(!descriptors[GX_VA_PTNMTXIDX]&&loaded==9&&list_calls==2);
 for(int i=0;i<10;i++)free(worlds[i]);
 puts("GX indexed meshes: descriptors, register tint/alpha, UV arrays, index order, cache invalidation, fallbacks and triangle splitting passed.");
}
