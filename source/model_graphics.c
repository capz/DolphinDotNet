#include "dnd_draw.h"
#include "dnd_graphics.h"
#include "dnd_model_internal.h"
#include "dnd_performance.h"
#include <math.h>
#include <string.h>
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
#include <gccore.h>
#endif
__attribute__((weak)) bool dnd_draw_backend_scene_active(void){return false;}
__attribute__((weak)) void dnd_draw_backend_scene(int lit,const float *view){(void)lit;(void)view;}
__attribute__((weak)) void dnd_draw_backend_scene_source(int lit,const float *view,bool register_color){
  (void)register_color;dnd_draw_backend_scene(lit,view);
}
__attribute__((weak)) void dnd_draw_backend_imported_sampler(void *o,int s,int n,int l,int u,int v){(void)o;(void)s;(void)n;(void)l;(void)u;(void)v;}
#if defined(DND_MODEL_GX_TEST)
__attribute__((weak)) void dnd_draw_backend_projection(const float *projection,bool ortho){
    Mtx44 p;for(int r=0;r<4;r++)for(int c=0;c<4;c++)p[r][c]=projection[c*4+r];
    GX_LoadProjectionMtx(p,ortho?GX_ORTHOGRAPHIC:GX_PERSPECTIVE);
}
#endif
static float frame_view[16], frame_projection[16];
static bool owns_frame;
/* Temporary, frame-local animated J3D draw state. Never retained beyond one draw. */
static const float *animated_material_channels;
static unsigned animated_material_count;
static const float *animated_mesh_visibility;
#define DND_ANIM_CHANNELS 12
/* Synchronous opaque groups borrow the submission's pose/world pointers only
 * during draw_model_selected. Ordinary, blended and tail draws use slot zero. */
typedef struct {
  DndInstance *instances[DND_MATRIX_SLOTS];
  const float *worlds[DND_MATRIX_SLOTS];
} RigidGroup;
static const RigidGroup *rigid_group;
static bool indexed_models_enabled=true;
static bool model_state_cache_enabled=true,model_batch_active;
static bool model_batch_light_ready,model_batch_vertex_ready;
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
static const DndModel *batch_model;
static const DndMaterial *batch_material;
static unsigned batch_tint;

/* Standard DNMD programs use at most three stages and never write register 2.
 * Lerp after texture and emission, passing through the existing alpha. */
static void model_tint_stage(u8 stage,unsigned rgba) {
    GX_SetNumTevStages(stage+1);
    GX_SetTevDirect(stage);
    GX_SetTevSwapMode(stage,GX_TEV_SWAP0,GX_TEV_SWAP0);
    GX_SetTevOrder(stage,GX_TEXCOORDNULL,GX_TEXMAP_NULL,GX_COLORNULL);
    GX_SetTevColor(GX_TEVREG2,(GXColor){rgba>>24,(rgba>>16)&255,(rgba>>8)&255,rgba&255});
    GX_SetTevColorIn(stage,GX_CC_CPREV,GX_CC_C2,GX_CC_A2,GX_CC_ZERO);
    GX_SetTevColorOp(stage,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);
    GX_SetTevAlphaIn(stage,GX_CA_ZERO,GX_CA_ZERO,GX_CA_ZERO,GX_CA_APREV);
    GX_SetTevAlphaOp(stage,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);
}
static const DndMesh *batch_mesh;
static const float *batch_skin;
#endif
int dnd_model_state_cache(int enabled){
  if(enabled==-1)return model_state_cache_enabled?1:0;
  if((enabled!=0&&enabled!=1)||dnd_device_active()||dnd_model_frame_active)return -1;
  model_state_cache_enabled=enabled!=0;return enabled;
}
int dnd_model_indexed_path(int enabled){
  if(enabled==-1)return indexed_models_enabled?1:0;
  if((enabled!=0&&enabled!=1)||dnd_device_active())return -1;
  indexed_models_enabled=enabled!=0;return enabled;
}
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
#include "dnd_rigid_palette.inc"
#include "dnd_indexed_model.inc"
#include "dnd_authored_model.inc"
#endif

static bool matrix_array(DndArray *a, float out[16]) {
  if (!a || a->element_size != 4 || a->elements_are_references ||
      a->length != 16)
    return false;
  memcpy(out, a->data, 64);
  for (int i = 0; i < 16; i++)
    if (!isfinite(out[i]))
      return false;
  return true;
}
int dnd_model_frame_begin(DndArray *view, DndArray *projection) {
  if (dnd_model_frame_active || !matrix_array(view, frame_view) ||
      !matrix_array(projection, frame_projection))
    return -1;
  owns_frame = !dnd_device_active();
  if (owns_frame && dnd_device_begin(0.025f, 0.035f, 0.06f, 1) < 0)
    return -1;
  if (dnd_device_pass_begin(1) < 0)
    return -1;
  dnd_draw_set_camera(frame_view, frame_projection);
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
  dnd_draw_backend_projection(frame_projection,frame_projection[15]==1&&frame_projection[11]==0);
#endif
  dnd_model_frame_active = true;
  return 0;
}
int dnd_model_frame_end(void) {
  if (!dnd_model_frame_active)
    return -1;
  if (dnd_device_pass_end(1) < 0)
    return -1;
  dnd_model_frame_active = false;
  if (owns_frame)
    return dnd_device_end();
  return 0;
}
/* Opaque geometry precedes depth-sorted translucency within each model draw.
 * Buffers belong to the instance and are budgeted once, never per frame. */
static bool draw_later(DndInstance *in, unsigned a, unsigned b) {
  return in->draw_depth[a] > in->draw_depth[b] ||
         (in->draw_depth[a] == in->draw_depth[b] && a > b);
}
static void draw_sift(DndInstance *in, unsigned *order, unsigned count,
                      unsigned root) {
  for (;;) {
    unsigned child = root * 2 + 1;
    if (child >= count)
      return;
    if (child + 1 < count && draw_later(in, order[child + 1], order[child]))
      child++;
    if (!draw_later(in, order[child], order[root]))
      return;
    unsigned swap = order[root];
    order[root] = order[child];
    order[child] = swap;
    root = child;
  }
}
static void sort_material_draws(DndInstance *in, const float world[16],
                          const float view[16],int override_blend) {
  if (!in->draw_order)
    return;
  DndModel *m = in->model;
  unsigned opaque = 0;
  for (unsigned i = 0; i < m->meshes; i++)
    if (!(override_blend<0?dnd_model_translucent(in,(unsigned)m->mesh[i].material):override_blend))
      in->draw_order[opaque++] = i;
  unsigned count = 0;
  for (unsigned i = 0; i < m->meshes; i++) {
    DndMesh *mesh = &m->mesh[i];
    if (!(override_blend<0?dnd_model_translucent(in,(unsigned)mesh->material):override_blend))
      continue;
    float object[16], mv[16];
    if (mesh->skin < 0)
      dnd_model_multiply(object, world, in->global + (unsigned)mesh->node * 16);
    else
      memcpy(object, world, 64);
    dnd_model_multiply(mv, view, object);
    in->draw_depth[i] = mv[2] * mesh->center[0] + mv[6] * mesh->center[1] +
                        mv[10] * mesh->center[2] + mv[14];
    in->draw_order[opaque + count++] = i;
  }
  unsigned *order = in->draw_order + opaque;
  for (unsigned i = count / 2; i > 0; i--)
    draw_sift(in, order, count, i - 1);
  for (unsigned end = count; end > 1; end--) {
    unsigned swap = order[0];
    order[0] = order[end - 1];
    order[end - 1] = swap;
    draw_sift(in, order, end - 1, 0);
  }
}
void dnd_model_sort_draws(DndInstance *in,const float world[16],const float view[16]){sort_material_draws(in,world,view,-1);}
int dnd_model_draw(int token, DndArray *transform) {
  return dnd_model_draw_effect(token, transform, 0);
}
/* Full override submission shares the managed mesh backend, so lighting,
 * coordinates, samplers, opacity and render state cannot diverge. Bounded
 * application-executor scratch storage; never allocate or mutate model assets. */
int dnd_model_draw_material(int token,DndArray *transform,int tex,int secondary,
    uint32_t color,int flags,float cutoff,int effect_token) {
  dnd_performance_drawing_api();
  DndInstance *in=dnd_instance_find(token);float world[16];DndDrawTexture base,extra;
  const DndDrawEffect *effect;
  if(!in||!in->model->ready||!dnd_model_frame_active||!matrix_array(transform,world)||
     flags<0||flags>511||(flags&192)==192||((flags&256)&&((flags&192)||!tex))||!isfinite(cutoff)||cutoff<0||cutoff>1||
     dnd_texture_resolve(tex,&base)<0||dnd_texture_resolve(secondary,&extra)<0||
     dnd_effect_resolve(effect_token,&effect)<0)return -1;
  if((flags&192)&&!tex&&!secondary)return -1;
  if(effect&&(((effect->texture&1)&&!tex)||((effect->texture&2)&&!secondary)))return -1;
  DndModel *model=in->model;
  if(model->rigid)return -1; /* Full material replacement requires CPU output. */
  /* Validate every submitted transform/skinned buffer before sorting or GX. */
  for(unsigned i=0;i<model->meshes;i++){
    DndMesh *mesh=&model->mesh[i];float object[16],mv[16],inverse[16];
    if(mesh->skin<0)dnd_model_multiply(object,world,in->global+(unsigned)mesh->node*16);
    else {if(!in->vertices[i])return -1;memcpy(object,world,64);}
    dnd_model_multiply(mv,frame_view,object);if(!dnd_model_inverse(inverse,mv))return -1;
  }
  sort_material_draws(in,world,frame_view,(flags&3)!=0);
  static DndDrawVertex vertices[768];
  DndDrawMaterial material={color,flags,cutoff,effect,secondary?&extra:NULL};
  for(unsigned draw=0;draw<model->meshes;draw++){
    unsigned mi=in->draw_order?in->draw_order[draw]:draw;DndMesh *mesh=&model->mesh[mi];float object[16];
    if(mesh->skin<0)dnd_model_multiply(object,world,in->global+(unsigned)mesh->node*16);else memcpy(object,world,64);
    for(unsigned first=0;first<mesh->indices;){
      unsigned count=mesh->indices-first;if(count>768)count=768;
      for(unsigned j=0;j<count;j++){
        unsigned index=dnd_mesh_index(mesh,first+j);const unsigned char *src=dnd_mesh_vertex(mesh,index);
        DndDrawVertex *v=&vertices[j];float values[6];
        if(mesh->skin>=0)memcpy(values,in->vertices[mi]+index*6,24);
        else dnd_mesh_pose(mesh,src,values);
        v->x=values[0];v->y=values[1];v->z=values[2];v->nx=values[3];v->ny=values[4];v->nz=values[5];
        v->u=dnd_mesh_uv(mesh,src,0);v->v=dnd_mesh_uv(mesh,src,1);v->color=0;
        for(int c=0;c<4;c++)v->color=(v->color<<8)|(uint32_t)(fminf(1,fmaxf(0,dnd_mesh_color(mesh,src,c)))*255);
      }
      dnd_draw_backend_vertices(vertices,(int)count,0x90,tex?&base:NULL,&material,object);first+=count;
    }
    dnd_performance_add_triangles(mesh->indices/3);
  }
  return 0;
}
static int draw_model_selected(DndInstance *in,const float world[16],const DndDrawEffect *effect,int filter,int only);
int dnd_model_draw_effect(int token, DndArray *transform, int effect_token) {
  dnd_performance_drawing_api();
  DndInstance *in = dnd_instance_find(token);
  float world[16];
  if (!in || !in->model->ready || !dnd_model_frame_active ||
      !matrix_array(transform, world))
    return -1;
  DndModel *model = in->model;
  if(model->authored&&effect_token)return -4; /* RGB-only replacement cannot preserve arbitrary MAT1 alpha. */
  const DndDrawEffect *effect;
  if (dnd_effect_resolve(effect_token, &effect) < 0)
    return -2;
  /* Preflight referenced meshes before sorting, counters or GX submission. */
  if (effect && (effect->texture&2))return -3;
  if (effect && (effect->texture&1))
    for (unsigned mi = 0; mi < model->meshes; mi++)
      if (model->material[model->mesh[mi].material].texture < 0)
        return -3;
  return draw_model_selected(in,world,effect,0,-1);
}
static int draw_model_selected(DndInstance *in,const float world[16],const DndDrawEffect *effect,int filter,int only) {
  DndModel *model=in->model;
  if(model->rigid&&in->evaluation!=DND_POSE_READY)return -1;
  if(only<0)dnd_model_sort_draws(in, world, frame_view);
  for (unsigned draw = 0; draw < (only>=0?1:model->meshes); draw++) {
    unsigned mi = only>=0?(unsigned)only:in->draw_order ? in->draw_order[draw] : draw;
    if (animated_mesh_visibility && animated_mesh_visibility[mi] < 0.5f)continue;
    bool translucent=dnd_model_translucent(in,(unsigned)model->mesh[mi].material);
    if((filter==1&&translucent)||(filter==2&&!translucent))continue;
    DndMesh *mesh = &model->mesh[mi];
    float object[16], mv[16], normal[16];
    if (mesh->skin < 0)
      dnd_model_multiply(object, world, in->global + (unsigned)mesh->node * 16);
    else {
      if (!model->rigid && !in->vertices[mi])
        return -1;
      memcpy(object, world, 64);
    }
    dnd_model_multiply(mv, frame_view, object);
    if (!dnd_model_inverse(normal, mv))
      return -1;
    DndMaterial *mat = &model->material[mesh->material], animated_copy;
    if(in->color_set&&in->color_set[(unsigned)mesh->material*4]) {
      animated_copy=*mat;mat=&animated_copy;
      for(unsigned c=0;c<4;c++)mat->color[c]=in->colors[(unsigned)mesh->material*16+c]/255.f;
      if(in->color_set[(unsigned)mesh->material*4]&2)mat->color[3]=1;
    }
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
    const DndAuthoredMaterial *authored=!effect&&model->authored?&model->authored[mesh->material]:NULL;
#endif
    const float *anim = NULL;
    if (animated_material_channels && (unsigned)mesh->material < animated_material_count) {
      anim = animated_material_channels + (unsigned)mesh->material * DND_ANIM_CHANNELS;
      if (anim[0] < 0.5f) continue;
      animated_copy = *mat;
      for (int c = 0; c < 4; c++) animated_copy.color[c] *= anim[c + 1];
      if (anim[11] >= 0) animated_copy.texture = (int)anim[11];
      mat = &animated_copy;
    }
    /* Common to direct, indexed and authored model emission. A loader can mark
     * new image bytes without issuing GX from its service executor. */
    if(dnd_model_take_texture_publication())dnd_draw_backend_publish_texture();
    dnd_performance_add_triangles(mesh->indices / 3 * (rigid_group?model->rigid->copies:1));
    unsigned bindings=0;
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
    bool reuse=!authored&&model_batch_active&&anim==NULL&&batch_model==model&&batch_material==mat&&batch_tint==in->tint_rgba;
    if(!reuse){dnd_draw_backend_restore();dnd_performance_material();}
    Mtx matrix;
    for (int r = 0; r < 3; r++)
      for (int c = 0; c < 4; c++)
        matrix[r][c] = mv[c * 4 + r];
    if(model->rigid) {
      if(!load_rigid_palette(in,mesh,mv,!(mat->mode&2)))return -1;
    } else GX_LoadPosMtxImm(matrix, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);
    float determinant =
        object[0] * (object[5] * object[10] - object[9] * object[6]) -
        object[4] * (object[1] * object[10] - object[9] * object[2]) +
        object[8] * (object[1] * object[6] - object[5] * object[2]);
    GX_SetCullMode(mat->two          ? GX_CULL_NONE
                   : determinant < 0 ? GX_CULL_FRONT
                                     : GX_CULL_BACK);
    if(!reuse){
    GX_SetZMode(GX_TRUE, GX_LEQUAL, (mat->mode & 4) ? GX_FALSE : GX_TRUE);
    GX_SetBlendMode((mat->mode & 4) ? GX_BM_BLEND : GX_BM_NONE,
                    (mat->mode & 16)  ? (mat->mode >> 5) & 7
                    : (mat->mode & 4) ? GX_BL_SRCALPHA
                                      : GX_BL_ONE,
                    (mat->mode & 16)  ? (mat->mode >> 8) & 7
                    : (mat->mode & 8) ? GX_BL_ONE
                    : (mat->mode & 4) ? GX_BL_INVSRCALPHA
                                      : GX_BL_ZERO,
                    GX_LO_CLEAR);
    GX_SetAlphaCompare(mat->mode & 1 ? GX_GEQUAL : GX_ALWAYS,
                       (u8)(mat->cutoff * 255), GX_AOP_AND, GX_ALWAYS, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX,
                   GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetNumTexGens(!effect&&mat->combiner ? 2 : mat->texture >= 0 ? 1 : 0);
    if (mat->texture >= 0) {
      DndTexture *tx = &model->texture[mat->texture];
      GXTexObj tex;
      GX_InitTexObj(&tex, tx->data, (u16)tx->width, (u16)tx->height,
                    (u8)tx->format, (u8)tx->wrap_s, (u8)tx->wrap_t,
                    tx->levels > 1);
      GX_InitTexObjLOD(
          &tex,
          tx->levels > 1 ? (tx->linear ? GX_LIN_MIP_LIN : GX_NEAR_MIP_NEAR)
                         : (tx->linear ? GX_LINEAR : GX_NEAR),
          tx->linear ? GX_LINEAR : GX_NEAR, 0, (f32)(tx->levels - 1), 0,
          GX_FALSE, GX_FALSE, GX_ANISO_1);
      dnd_draw_backend_imported_sampler(&tex,0,tx->levels,tx->linear,tx->wrap_s,tx->wrap_t);
      GX_LoadTexObj(&tex, GX_TEXMAP0);
#ifndef DND_NO_TELEMETRY
      bindings++;
#endif
      GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    }
    }
#endif
    DndDrawEffect imported={0};
    const DndDrawEffect *selected=effect;
    if(!effect&&mat->combiner){
      imported.count=3;
      imported.stages[0]=(DndTevStage){15,mat->texture>=0?8:15,mat->texture>=0?10:15,mat->texture>=0?15:10,0,0,0,0};
      imported.stages[1]=mat->combiner==1?(DndTevStage){15,0,8,15,0,0,0,1}:(DndTevStage){15,15,15,8,0,1,0,1};
      imported.stages[2]=mat->combiner==1?(DndTevStage){15,15,15,0,0,0,0,0}:(DndTevStage){15,15,15,2,0,0,0,0};
      // Add emission to the previously lit base; final stage returns to TEX0
      // so opacity remains base texture alpha * raster alpha.
      if(mat->combiner==2)imported.stages[2]=(DndTevStage){15,0,12,2,0,0,0,0};
      selected=&imported;
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
      if(!reuse){DndTexture *tx=&model->texture[mat->secondary];GXTexObj tex;
      GX_InitTexObj(&tex,tx->data,(u16)tx->width,(u16)tx->height,(u8)tx->format,(u8)tx->wrap_s,(u8)tx->wrap_t,tx->levels>1);
      GX_InitTexObjLOD(&tex,tx->levels>1?(tx->linear?GX_LIN_MIP_LIN:GX_NEAR_MIP_NEAR):(tx->linear?GX_LINEAR:GX_NEAR),tx->linear?GX_LINEAR:GX_NEAR,0,(f32)(tx->levels-1),0,GX_FALSE,GX_FALSE,GX_ANISO_1);
      dnd_draw_backend_imported_sampler(&tex,1,tx->levels,tx->linear,tx->wrap_s,tx->wrap_t);
      GX_LoadTexObj(&tex,GX_TEXMAP1);
#ifndef DND_NO_TELEMETRY
      bindings++;
#endif
      GX_SetTexCoordGen(GX_TEXCOORD1,GX_TG_MTX2x4,GX_TG_TEX0,GX_IDENTITY);
      }
#endif
    }
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
    if(!reuse)dnd_draw_backend_tev(selected, mat->texture >= 0);
    if(!reuse && in->tint_rgba && !effect && !authored)
      model_tint_stage(selected?selected->count:1,in->tint_rgba);
    batch_tint=in->tint_rgba;
    batch_model=authored?NULL:model;batch_material=!authored&&anim==NULL?mat:NULL;
#else
    dnd_draw_backend_tev(selected, mat->texture >= 0);
    (void)bindings;
#endif
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
    bool custom_scene=dnd_draw_backend_scene_active();
    if(!authored&&indexed_model(mesh,mat,mv,normal,custom_scene,anim!=NULL,mesh->skin>=0&&!model->rigid?in->vertices[mi]:NULL,bindings,model->rigid,mi))continue;
    if(model->rigid)return -1; /* No expanded vertex stream exists. */
    // A preceding mesh may have used indexed/register-color descriptors.
    GX_ClearVtxDesc();GX_SetVtxDesc(GX_VA_POS,GX_DIRECT);GX_SetVtxDesc(GX_VA_CLR0,GX_DIRECT);GX_SetVtxDesc(GX_VA_TEX0,GX_DIRECT);
    model_batch_vertex_ready=false;
    GX_SetChanCtrl(GX_COLOR0A0,GX_DISABLE,GX_SRC_REG,GX_SRC_VTX,GX_LIGHTNULL,GX_DF_NONE,GX_AF_NONE);
    if(custom_scene){
      if(!(mat->mode&2)){Mtx n;for(int r=0;r<3;r++)for(int c=0;c<4;c++)n[r][c]=c<3?normal[r*4+c]:0;GX_LoadNrmMtxImm(n,GX_PNMTX0);GX_SetVtxDesc(GX_VA_NRM,GX_DIRECT);GX_SetVtxAttrFmt(GX_VTXFMT0,GX_VA_NRM,GX_NRM_XYZ,GX_F32,0);}
      dnd_draw_backend_scene(!(mat->mode&2),frame_view);
    }
    if(authored) {
      // Authored lighting replaces the ordinary indexed headlight.
      model_batch_light_ready=false;
      if(custom_scene)dnd_draw_backend_scene(authored->channel[0][0]||authored->channel[1][0],frame_view);
      authored_model_material(authored,mat,normal,custom_scene,in,(unsigned)mesh->material);
    }
    for (unsigned first = 0; first < mesh->indices;) {
      unsigned count = mesh->indices - first;
      if (count > 65535)
        count = 65535;
      GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
      dnd_performance_add_draw(first==0?bindings:0);
      for (unsigned j = 0; j < count; j++) {
        unsigned vertex = dnd_mesh_index(mesh,first+j);
        const unsigned char *src = dnd_mesh_vertex(mesh,vertex);
        float v[6];
        if (mesh->skin >= 0)
          memcpy(v, in->vertices[mi] + vertex * 6, 24);
        else
          dnd_mesh_pose(mesh,src,v);
        float shade = 1;
        if (!(mat->mode & 2)&&!custom_scene) {
          float n[3];
          for (int r = 0; r < 3; r++)
            n[r] = normal[r * 4] * v[3] + normal[r * 4 + 1] * v[4] +
                   normal[r * 4 + 2] * v[5];
          float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
          shade = 0.25f + 0.75f * fmaxf(0, len > 0 ? n[2] / len : 0);
        }
        u8 color[4];
        for (int c = 0; c < 4; c++) {
          float value = dnd_mesh_color(mesh,src,c) * (authored?(anim?anim[c+1]:1):mat->color[c]) *
                        (c < 3 ? shade : 1);
          color[c] = (u8)(fminf(1, fmaxf(0, value)) * 255);
        }
        GX_Position3f32(v[0], v[1], v[2]);
        if(authored||(custom_scene&&!(mat->mode&2)))GX_Normal3f32(v[3],v[4],v[5]);
        GX_Color4u8(color[0], color[1], color[2], color[3]);
        float tex_u=dnd_mesh_uv(mesh,src,0),tex_v=dnd_mesh_uv(mesh,src,1);
        if(anim) {
          float su=anim[5]*tex_u+anim[6]*tex_v+anim[7];
          float sv=anim[8]*tex_u+anim[9]*tex_v+anim[10];
          tex_u=su;tex_v=sv;
        }
        GX_TexCoord2f32(tex_u,tex_v);
      }
      GX_End();
      first += count;
    }
#endif
  }
  return 0;
}

/*
 * Per-material J3D animation draw. Each record is:
 * visible, RGBA multipliers, UV affine 2x3, texture index (-1 retains source).
 * Validate all records BEFORE issuing any GX commands; leave model data and
 * animation state untouched and always reset temporary state on return.
 */
/* Per-mesh BVA visibility is independent of material identity. The caller
 * explicitly maps source SHP1 shape indices onto imported mesh indices. */
int dnd_model_draw_animated_shapes(int token,DndArray *transform,DndArray *channels,DndArray *mesh_visibility) {
  DndInstance *in=dnd_instance_find(token);
  if(!in || !in->model->ready || !mesh_visibility || animated_mesh_visibility ||
     mesh_visibility->element_size!=4 || mesh_visibility->elements_are_references ||
     mesh_visibility->length!=in->model->meshes)return -1;
  const float *mask=(const float*)mesh_visibility->data;
  for(unsigned i=0;i<in->model->meshes;i++)
    if(!isfinite(mask[i]) || (mask[i]!=0 && mask[i]!=1))return -1;
  animated_mesh_visibility=mask;
  int result=dnd_model_draw_animated(token,transform,channels);
  animated_mesh_visibility=NULL;
  return result;
}
int dnd_model_draw_animated(int token,DndArray *transform,DndArray *channels) {
  dnd_performance_drawing_api();
  DndInstance *in=dnd_instance_find(token);
  float world[16];
  if(!in||!in->model->ready||in->model->rigid||!dnd_model_frame_active||
     !matrix_array(transform,world)||animated_material_channels||
     !channels||channels->element_size!=4||channels->elements_are_references||
     in->model->materials>4096 ||
     channels->length!=(unsigned)in->model->materials*DND_ANIM_CHANNELS)
    return -1;
  const float *values=(const float *)channels->data;
  for(unsigned m=0;m<in->model->materials;m++) {
    const float *a=values+m*DND_ANIM_CHANNELS;
    for(int c=0;c<DND_ANIM_CHANNELS;c++)if(!isfinite(a[c]))return -1;
    if(a[0]!=0&&a[0]!=1)return -1;
    for(int c=1;c<5;c++)if(a[c]<0||a[c]>1)return -1;
    for(int c=5;c<11;c++)if(fabsf(a[c])>4096)return -1;
    if(a[11]!=-1 && (a[11]<0||a[11]>=(float)in->model->textures||
                       a[11]!=(float)(int)a[11]))return -1;
  }
  animated_material_channels=values;
  animated_material_count=in->model->materials;
  int result=draw_model_selected(in,world,NULL,0,-1);
  animated_material_channels=NULL;
  animated_material_count=0;
  return result;
}

/* A synchronous batch borrows the caller's flattened matrices. References are
 * bounded and application-executor-owned; no model handles or pointers survive
 * this call. Opaque meshes from all instances precede the global alpha pass. */
typedef struct {uint16_t object,mesh;float depth;} ModelSubmission;
#define MODEL_SUBMISSION_LIMIT 4096
_Static_assert(DND_INSTANCE_SLOTS-1<=UINT16_MAX,"Model object index exceeds 16 bits");
_Static_assert(MODEL_SUBMISSION_LIMIT-1<=UINT16_MAX,"Model mesh index exceeds 16 bits");
_Static_assert(sizeof(ModelSubmission)==8,"Model submissions must fit in eight bytes");
/* The total mesh bound applies to both passes together. Opaque submissions grow
 * from the front, alpha from the back; neither scratch slice survives this call
 * or is referenced by GX after a draw. */
static ModelSubmission submissions[MODEL_SUBMISSION_LIMIT];
static bool submission_later(ModelSubmission a,ModelSubmission b){
  if(a.depth!=b.depth)return a.depth>b.depth;
  /* Each object visits its meshes in ascending order. These indices
   * reconstruct input order even for repeated handles and empty objects. */
  return a.object!=b.object?a.object>b.object:a.mesh>b.mesh;
}
static void submission_sift(ModelSubmission *alpha_submissions,unsigned count,unsigned root){
  for(;;){unsigned child=root*2+1;if(child>=count)return;
    if(child+1<count&&submission_later(alpha_submissions[child+1],alpha_submissions[child]))child++;
    if(!submission_later(alpha_submissions[child],alpha_submissions[root]))return;
    ModelSubmission temp=alpha_submissions[root];alpha_submissions[root]=alpha_submissions[child];alpha_submissions[child]=temp;root=child;}
}
static bool opaque_later(ModelSubmission a,ModelSubmission b,DndInstance *const *instances){
  const DndModel *ma=instances[a.object]->model,*mb=instances[b.object]->model;
  if(ma!=mb)return (uintptr_t)ma>(uintptr_t)mb;
  int am=ma->mesh[a.mesh].material,bm=mb->mesh[b.mesh].material;
  if(am!=bm)return am>bm;
  if(a.mesh!=b.mesh)return a.mesh>b.mesh;
  if(ma->rigid){
    unsigned ca=instances[a.object]->tint_rgba,cb=instances[b.object]->tint_rgba;
    if(ca!=cb)return ca>cb;
    if(a.depth!=b.depth)return a.depth>b.depth; /* Opaque winding key. */
  }
  return a.object>b.object;
}
static void opaque_sift(ModelSubmission *opaque_submissions,unsigned count,unsigned root,DndInstance *const *instances){
  for(;;){unsigned child=root*2+1;if(child>=count)return;
    if(child+1<count&&opaque_later(opaque_submissions[child+1],opaque_submissions[child],instances))child++;
    if(!opaque_later(opaque_submissions[child],opaque_submissions[root],instances))return;
    ModelSubmission temp=opaque_submissions[root];opaque_submissions[root]=opaque_submissions[child];opaque_submissions[child]=temp;root=child;}
}
static bool rigid_mirrored(const float *m) {
  return m[0]*(m[5]*m[10]-m[9]*m[6])-m[4]*(m[1]*m[10]-m[9]*m[2])
      +m[8]*(m[1]*m[6]-m[5]*m[2])<0;
}
/* Inputs are sorted by model, mesh, tint, winding, then original order.
 * Only full compatible groups use the second list. A tail uses single lists. */
static unsigned collect_rigid_group(RigidGroup *group,const ModelSubmission *items,
                                    unsigned count,DndInstance *const *instances,
                                    const float *const *worlds) {
  const DndInstance *first=instances[items->object];
  const DndRigidSkin *plan=first->model->rigid;
  if(!plan||!plan->lists[items->mesh].group_bytes||plan->copies>count)return 1;
  for(unsigned i=0;i<plan->copies;i++) {
    DndInstance *in=instances[items[i].object];
    if(in->model!=first->model||items[i].mesh!=items->mesh||
       in->tint_rgba!=first->tint_rgba||items[i].depth!=items->depth)return 1;
    group->instances[i]=in;
    group->worlds[i]=worlds[items[i].object];
  }
  return plan->copies;
}
static int draw_models(DndArray *tokens,DndArray *matrices,int count,bool rigid) {
  dnd_performance_drawing_api();
  if(!dnd_model_frame_active||count<0||count>DND_INSTANCE_SLOTS||!tokens||!matrices||
     tokens->element_size!=4||tokens->elements_are_references||tokens->length<(unsigned)count)return -1;
  if(rigid) {
    if(matrices->element_size!=sizeof(DndArray*)||!matrices->elements_are_references||
       matrices->length<(unsigned)count)return -1;
  } else if(matrices->element_size!=4||matrices->elements_are_references||
            matrices->length<(unsigned)count*16)return -1;
  int *ids=(int*)tokens->data;
  unsigned alpha_count=0,opaque_count=0,total=0;
  const float *worlds[DND_INSTANCE_SLOTS];
  /* The synchronous batch owns its executor until it returns, so resolved
   * instances remain alive through sorting and both emission passes. */
  DndInstance *instances[DND_INSTANCE_SLOTS]={0};
  // All validation precedes sorting, accounting or any GX submissions.
  for(int i=0;i<count;i++){
    if(!ids[i]&&!rigid)continue;
    DndInstance *in=dnd_instance_find(ids[i]);if(!in||!in->model->ready)return -1;
    instances[i]=in;
    if(rigid){
      DndArray *matrix=((DndArray *const*)matrices->data)[i];
      if(!in->model->rigid||!matrix||matrix->element_size!=4||
         matrix->elements_are_references||matrix->length!=16)return -1;
      worlds[i]=(const float*)matrix->data;
    }else worlds[i]=(const float*)matrices->data+i*16;
    const float *world=worlds[i];
    for(int k=0;k<16;k++)if(!isfinite(world[k]))return -1;
    DndModel *model=in->model;if(model->meshes>MODEL_SUBMISSION_LIMIT-total)return -1;total+=model->meshes;
    if(model->rigid&&in->evaluation!=DND_POSE_READY)return -1;
    bool mirrored=model->rigid&&rigid_mirrored(world);
    for(unsigned j=0;j<model->meshes;j++){
      DndMesh *mesh=&model->mesh[j];float object[16],mv[16],inverse[16];
      if(mesh->skin<0)dnd_model_multiply(object,world,in->global+(unsigned)mesh->node*16);
      else {if(!model->rigid&&!in->vertices[j])return -1;memcpy(object,world,64);}
      dnd_model_multiply(mv,frame_view,object);if(!dnd_model_inverse(inverse,mv))return -1;
      if(dnd_model_translucent(in,(unsigned)mesh->material)){
        float depth=mv[2]*mesh->center[0]+mv[6]*mesh->center[1]+mv[10]*mesh->center[2]+mv[14];
        if(!isfinite(depth))return -1;
        submissions[MODEL_SUBMISSION_LIMIT-1-alpha_count]=(ModelSubmission){(uint16_t)i,(uint16_t)j,depth};
        alpha_count++;
      }else{
        float winding=mirrored&&!model->material[mesh->material].two?1:0;
        submissions[opaque_count]=(ModelSubmission){(uint16_t)i,(uint16_t)j,winding};
        opaque_count++;
      }
    }
  }
  ModelSubmission *opaque_submissions=submissions,*alpha_submissions=submissions+MODEL_SUBMISSION_LIMIT-alpha_count;
  /* Equal depths recover object/mesh order despite backwards insertion. */
  for(unsigned i=alpha_count/2;i>0;i--)submission_sift(alpha_submissions,alpha_count,i-1);
  for(unsigned end=alpha_count;end>1;end--){ModelSubmission t=alpha_submissions[0];alpha_submissions[0]=alpha_submissions[end-1];alpha_submissions[end-1]=t;submission_sift(alpha_submissions,end-1,0);}
  if(model_state_cache_enabled){
    for(unsigned i=opaque_count/2;i>0;i--)opaque_sift(opaque_submissions,opaque_count,i-1,instances);
    for(unsigned end=opaque_count;end>1;end--){ModelSubmission t=opaque_submissions[0];opaque_submissions[0]=opaque_submissions[end-1];opaque_submissions[end-1]=t;opaque_sift(opaque_submissions,end-1,0,instances);}
    model_batch_active=true;model_batch_light_ready=model_batch_vertex_ready=false;
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_MODEL_GX_TEST)
    batch_model=NULL;batch_material=NULL;
#endif
    for(unsigned i=0;i<opaque_count;){
      ModelSubmission s=opaque_submissions[i];
      RigidGroup group;
      unsigned copies=collect_rigid_group(&group,opaque_submissions+i,opaque_count-i,instances,worlds);
      rigid_group=copies>1?&group:NULL;
      int rc=draw_model_selected(instances[s.object],worlds[s.object],NULL,0,(int)s.mesh);
      rigid_group=NULL;
      if(rc<0){model_batch_active=false;return -1;}
      i+=copies;
    }
    model_batch_active=false;
  }else for(int i=0;i<count;i++)if(instances[i]&&draw_model_selected(instances[i],worlds[i],NULL,1,-1)<0)return -1;
  for(unsigned i=0;i<alpha_count;i++){
    ModelSubmission s=alpha_submissions[i];
    if(draw_model_selected(instances[s.object],worlds[s.object],NULL,0,(int)s.mesh)<0)return -1;
  }
  return 0;
}

int dnd_model_draw_models(DndArray *tokens,DndArray *matrices,int count) {
  return draw_models(tokens,matrices,count,false);
}
int dnd_model_draw_rigid_models(DndArray *tokens,DndArray *matrices,int count) {
  return draw_models(tokens,matrices,count,true);
}
