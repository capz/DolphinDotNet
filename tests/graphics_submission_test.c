#include "dnd_draw.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static int pass,draws,options,scissor[4];static float translation;
bool dnd_device_active(void){return pass!=0;}int dnd_device_pass(void){return pass;}
int dnd_device_pass_begin(int p){if(pass)return -1;pass=p;return 0;}int dnd_device_pass_end(int p){if(pass!=p)return -1;pass=0;return 0;}
int dnd_device_width(void){return 640;}int dnd_device_height(void){return 480;}int dnd_raw_depth(void){return 0;}
void dnd_draw_backend_wait(void){}void dnd_draw_backend_flush(void *p,int n,int i){(void)p;(void)n;(void)i;}
void dnd_draw_backend_2d(int w,int h){assert(w==640&&h==480);}
void dnd_draw_backend_viewport(int x,int y,int w,int h){assert(x>=0&&y>=0&&w>0&&h>0);}
void dnd_draw_backend_scissor(int x,int y,int w,int h){assert(w>0&&h>0);scissor[0]=x;scissor[1]=y;scissor[2]=w;scissor[3]=h;}
void dnd_draw_backend_options(const float *p,int scene){(void)p;(void)scene;options++;}
void dnd_performance_add_triangles(uint32_t n){assert(n>0);}
void dnd_performance_drawing_api(void){}
void dnd_exception_throw(DndExceptionKind k,const char *m){(void)k;(void)m;abort();}
bool dnd_draw_backend_mesh(const DndDrawVertex *v,const uint16_t *i,int n,uint32_t c,const DndDrawTexture *t,const DndDrawMaterial *m,const float *w){(void)v;(void)i;(void)c;(void)t;(void)m;assert(n==3);draws++;translation=w[12];return true;}
void dnd_draw_backend_vertices(const DndDrawVertex *v,int n,int primitive,const DndDrawTexture *t,const DndDrawMaterial *m,const float *w){(void)v;(void)m;(void)w;assert(n==6&&primitive==0x90&&t);draws++;}
static DndArray *array(unsigned n,unsigned size){DndArray *a=calloc(1,sizeof(*a)+n*size);assert(a);a->length=n;a->element_size=size;return a;}
static int groups,singles,instances;
bool dnd_draw_backend_instances(const DndDrawVertex *v,const uint16_t *idx,int count,uint32_t color,
 bool colors,const DndDrawTexture *tex,const DndDrawMaterial *mat,const DndMeshReplay *list){
 (void)v;(void)color;(void)mat;
 assert(idx&&count==300&&colors&&tex);
 assert(((uintptr_t)list->commands&31)==0&&!(list->bytes&31));
 int copies=list->copies;
 if(copies==10)groups++;else{assert(copies==1);singles++;}
 const unsigned char *p=list->commands;
 assert(p[0]==0x90&&((p[1]<<8)|p[2])==copies*count);int at=3;
 for(int k=0;k<copies;k++){
  assert(((float*)list->worlds[k]->data)[12]==instances++);
  for(int j=0;j<count;j++){
   if(copies>1)assert(p[at++]==3*k);
   for(int a=0;a<3;a++){assert(p[at]==(idx[j]>>8)&&p[at+1]==(idx[j]&255));at+=2;}
  }
 }
 while(at<list->bytes)assert(p[at++]==0);
 return true;
}
static void repeated_props(void){
 DndArray *v=array(300,16),*indices=array(300,2),*ids=array(32,4),*matrix=array(32,sizeof(DndArray*)),*pixels=array(64,1);
 matrix->elements_are_references=true;
 DndArray **rows=(DndArray**)matrix->data;
 for(int i=0;i<300;i++){
  v->data[i*16+12]=(unsigned char)i;
  ((uint16_t*)indices->data)[i]=299-i;
 }
 int mesh=dnd_mesh_create(v,indices,0,1),tex=dnd_texture_create(4,4,pixels,0);
 assert(mesh&&tex);
 int baseline=dnd_draw_bytes(mesh);
 assert(!dnd_mesh_prepare_instances(mesh,1,1823)&&dnd_draw_bytes(mesh)==baseline);
 assert(dnd_mesh_prepare_instances(mesh,1,22848)==10);
 assert(dnd_draw_bytes(mesh)==baseline+22848&&dnd_mesh_prepare_passes(mesh)<0);
 assert(!dnd_mesh_prepare_instances(mesh,0,22848));
 for(int i=0;i<32;i++){
  ((int*)ids->data)[i]=mesh;rows[i]=array(16,4);
  float *world=(float*)rows[i]->data;
  for(int j=0;j<16;j+=5)world[j]=1;
  world[12]=(float)i;
 }
 pass=1;
 ((int*)ids->data)[29]=0;
 assert(dnd_mesh_draw_many(ids,matrix,30,tex,0,0xffffffff,4,0,0)<0&&instances==0);
 ((int*)ids->data)[29]=mesh;
 assert(!dnd_mesh_draw_many(ids,matrix,30,tex,0,0xffffffff,4,0,0));
 assert(groups==3&&singles==0&&instances==30);
 groups=instances=0;
 ((float*)rows[1]->data)[0]=-1;
 assert(!dnd_mesh_draw_many(ids,matrix,32,tex,0,0xffffffff,4,0,0));
 assert(groups==3&&singles==2&&instances==32);
 pass=0;
 assert(!dnd_draw_release(mesh));
 mesh=dnd_mesh_create(v,indices,0,0);
 assert(dnd_mesh_prepare_instances(mesh,1,1824)==1);
 assert(dnd_draw_bytes(mesh)==baseline+1824);
 for(int i=0;i<32;i++)((int*)ids->data)[i]=mesh;
 groups=singles=instances=0;pass=1;
 assert(!dnd_mesh_draw_many(ids,matrix,30,tex,0,0xffffffff,4,0,0));
 assert(groups==0&&singles==30&&instances==30);
 pass=0;
 assert(!dnd_draw_release(mesh)&&!dnd_draw_release(tex)&&!dnd_draw_total_bytes());
 for(int i=0;i<32;i++)free(rows[i]);
 free(v);free(indices);free(ids);free(matrix);free(pixels);
}
int main(void){
 repeated_props();
 DndArray *v=array(3,16),*ids=array(2,4),*matrices=array(2,sizeof(DndArray*)),*m0=array(16,4),*m1=array(16,4),*rgba=array(64,1),*vertices=array(48,4),*colors=array(2,4),*style=array(40,4);
 for(int i=0;i<3;i++){uint32_t white=0xffffffff;memcpy(v->data+i*16+12,&white,4);}
 int mesh=dnd_mesh_create(v,NULL,0,0),tex=dnd_texture_create(4,4,rgba,0);assert(mesh&&tex);int *tokens=(int*)ids->data;tokens[0]=tokens[1]=mesh;
 matrices->elements_are_references=true;DndArray **rows=(DndArray**)matrices->data;rows[0]=m0;rows[1]=m1;for(int i=0;i<2;i++)for(int j=0;j<16;j++)((float*)rows[i]->data)[j]=j%5==0?1:0;float *w=(float*)m1->data;w[12]=2;
 pass=1;tokens[1]=-1;assert(dnd_mesh_draw_many(ids,matrices,2,0,0,0xffffffff,0,0,0)<0&&draws==0);tokens[1]=mesh;
 w[15]=NAN;assert(dnd_mesh_draw_many(ids,matrices,2,0,0,0xffffffff,0,0,0)<0&&draws==0);w[15]=1;
 assert(dnd_mesh_draw_many(ids,matrices,2,0,0,0xffffffff,0,0,0)==0&&draws==2&&translation==2);
 ((float*)style->data)[0]=3;assert(dnd_render_material(style)<0&&options==0);((float*)style->data)[0]=2;
 assert(dnd_render_material(style)==0&&options==1);
 int before=draws;
 assert(dnd_mesh_draw_many(ids,matrices,2,tex,0,0xffffffff,256,0,0)==0&&draws==before+2);
 before=draws;
 assert(dnd_mesh_draw_many(ids,matrices,2,0,tex,0xffffffff,256,0,0)<0&&draws==before);
 assert(dnd_mesh_draw_many(ids,matrices,2,tex,0,0xffffffff,256|64,0,0)<0&&draws==before);
 assert(dnd_mesh_draw_material(mesh,tex,0,m0,0xffffffff,256,0,0)==0&&draws==before+1);
 assert(dnd_mesh_draw_material(mesh,0,tex,m0,0xffffffff,256,0,0)<0);
 assert(dnd_mesh_primitives(v,0,3,0,0x90,m0,0xffffffff,256)<0);
 pass=0;assert(dnd_render_material(style)<0&&options==1);
 int canvas=dnd_canvas_create(6);assert(canvas);assert(dnd_canvas_begin(canvas,640,480)==0);draws=0;
 assert(dnd_canvas_viewport(canvas,100,50,320,240)==0);assert(dnd_canvas_clip(canvas,20,40,100,80)==0);assert(scissor[0]==110&&scissor[1]==70&&scissor[2]==50&&scissor[3]==40);
 tokens[0]=tokens[1]=tex;
 assert(dnd_canvas_clip(canvas,0,0,1,2)==0);
 assert(dnd_canvas_sprites(canvas,ids,vertices,colors,2)==0&&dnd_canvas_stats(canvas,2)==0);
 assert(dnd_canvas_clip(canvas,0,0,2,1)==0);
 assert(dnd_canvas_sprites(canvas,ids,vertices,colors,2)==0&&dnd_canvas_stats(canvas,2)==0);
 assert(dnd_canvas_clip(canvas,20,40,100,80)==0);
 tokens[0]=tex;tokens[1]=-1;assert(dnd_canvas_sprites(canvas,ids,vertices,colors,2)<0&&draws==0&&dnd_canvas_stats(canvas,2)==0);tokens[1]=tex;
 ((float*)vertices->data)[47]=NAN;assert(dnd_canvas_sprites(canvas,ids,vertices,colors,2)<0&&draws==0);((float*)vertices->data)[47]=0;
 assert(dnd_canvas_clip(canvas,0,0,0,1)==0);assert(dnd_canvas_sprites(canvas,ids,vertices,colors,2)==0&&dnd_canvas_stats(canvas,2)==0);
 assert(dnd_canvas_clip(canvas,0,0,640,480)==0);assert(dnd_canvas_sprites(canvas,ids,vertices,colors,2)==0&&draws==1&&dnd_canvas_stats(canvas,2)==6);
 assert(dnd_draw_release(tex)==0);assert(dnd_canvas_sprites(canvas,ids,vertices,colors,1)<0);assert(dnd_canvas_end(canvas)==0&&draws==2);dnd_draw_collect();
 assert(dnd_draw_release(mesh)==0&&dnd_draw_release(canvas)==0&&dnd_draw_total_bytes()==0);
 free(v);free(ids);free(matrices);free(m0);free(m1);free(rgba);free(vertices);free(colors);free(style);
 puts("Bulk indexed submission and sprites: whole-block preflight, viewport mapping, empty clips, capacity flush and deferred texture lifetime passed.");
}
