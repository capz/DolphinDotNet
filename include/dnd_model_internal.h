#ifndef DND_MODEL_INTERNAL_H
#define DND_MODEL_INTERNAL_H
#include "dnd_model.h"
#include "dnd_model_material.h"
#define DND_MODEL_SLOTS 64
#define DND_INSTANCE_SLOTS 128
#define DND_MODEL_LIMIT (16u * 1024u * 1024u)
typedef struct {
  float t[3], q[4], s[3];
} DndPose;
typedef struct {
  int parent;
  char name[64];
  DndPose rest;
} DndNode;
typedef struct {
  int node, skin, material;
  unsigned vertices, indices;
  float center[3];
  const unsigned char *data, *index;
  /* Validated once while publishing/restoring immutable package geometry. */
  bool uniform_color, unit_normals; /* unit_normals also permits zero normals. */
  unsigned char stride; /* 16, 24, 32 or 80 */
  bool small_indices;
  float color[4];
} DndMesh;
typedef struct {
  int count;
  const unsigned char *data;
} DndSkin;
typedef struct {
  char name[64];
  float duration;
  const unsigned char *tracks;
  unsigned size;
} DndClip;
typedef struct {
  float color[4], cutoff;
  int texture, mode, two;
  int secondary, combiner; /* DNDM v3: 0=original, 1=multiply, 2=add */
} DndMaterial;
typedef struct {
  unsigned width, height, levels, size;
  int wrap_s, wrap_t;
  unsigned short linear, format;
  int cache;
  unsigned hash; /* Retained immutable content hash for sliced cache restore. */
  /* The public DNMD snapshot retains its original layout while resident
   * storage omits pixels already owned by the shared texture cache. */
  unsigned package_offset, compact_offset;
  void *data;
} DndTexture;
/* Shared display lists encode attribute indices only. They never hold addresses
 * into a model package, so restoring that package needs no list relocation. */
typedef struct {
  unsigned offset, single_bytes, group_bytes;
} DndRigidList;
typedef struct {
  unsigned joints, copies, bytes;
  DndRigidList lists[];
} DndRigidSkin;
struct DndModelResidency;
typedef struct {
  int token, file, refs;
  bool closed, ready, restoring, package_compact;
  unsigned budget, bytes, length, position, hash;
  unsigned char *package, *staged;
  unsigned nodes, meshes, materials, textures, skins, clips;
  DndNode *node;
  DndMesh *mesh;
  DndMaterial *material;
  DndTexture *texture;
  DndSkin *skin;
  DndClip *clip;
  DndRigidSkin *rigid;
  DndAuthoredMaterial *authored;
  unsigned authored_count;
  struct DndModelResidency *residency;
  unsigned char residency_digest[32];
  bool residency_digest_valid, residency_offsets, residency_disabled;
} DndModel;
/* Retirement preserves sampled/global pose validity, unlike a failed evaluate.
 * Reconstruction may restore READY only from that retained-global state. */
enum { DND_POSE_DIRTY, DND_POSE_READY, DND_POSE_SKIN_RETIRED };
typedef struct {
  int token, clip, next;
  bool loop, next_loop, paused;
  unsigned char evaluation;
  float time, next_time, speed, fade, elapsed;
  DndModel *model;
  unsigned budget, bytes;
  DndPose *pose, *other, *offset;
  unsigned char *offset_set, *color_set;
  float *colors;
  float *global;
  unsigned char *done;
  float **vertices;
  float *workspace;
  unsigned palette_joints;
  unsigned *draw_order;
  float *draw_depth;
  unsigned tint_rgba;
} DndInstance;
static inline bool dnd_model_translucent(const DndInstance *in,unsigned material) {
  return (in->model->material[material].mode&4)||
    (in->color_set&&(in->color_set[material*4]&2)&&in->colors[material*16+3]<255);
}
extern DndModel *dnd_models[DND_MODEL_SLOTS];
extern DndInstance *dnd_instances[DND_INSTANCE_SLOTS];
extern bool dnd_model_frame_active;
unsigned dnd_model_u32(const unsigned char *p);
float dnd_model_f32(const unsigned char *p);
/* DNDM v3 stores big-endian attributes in place. */
static inline unsigned dnd_mesh_u16(const unsigned char *p) {
  return ((unsigned)p[0] << 8) | p[1];
}
static inline unsigned dnd_mesh_index(const DndMesh *m,unsigned i) {
  return m->small_indices ? dnd_mesh_u16(m->index+2*i) : dnd_model_u32(m->index+4*i);
}
static inline const unsigned char *dnd_mesh_vertex(const DndMesh *m,unsigned i) {
  return m->data + i*m->stride;
}
static inline void dnd_mesh_pose(const DndMesh *m,const unsigned char *p,float out[6]) {
  if (m->stride == 16) {
    for (int c=0;c<3;c++) out[c]=(short)dnd_mesh_u16(p+2*c)*.001f;
    out[3]=0;out[4]=1;out[5]=0;
  } else {
    for (int c=0;c<3;c++) out[c]=dnd_model_f32(p+4*c);
    for (int c=0;c<3;c++) out[c+3]=(m->stride==24 || m->stride==32)
      ? (signed char)p[12+c]/127.f : dnd_model_f32(p+12+4*c);
  }
}
static inline float dnd_mesh_uv(const DndMesh *m,const unsigned char *p,int c) {
  if (m->stride==80) return dnd_model_f32(p+24+4*c);
  return dnd_mesh_u16(p+(m->stride==16?8:16)+2*c)/65535.f;
}
static inline float dnd_mesh_color(const DndMesh *m,const unsigned char *p,int c) {
  if (m->stride==80) return dnd_model_f32(p+32+4*c);
  return p[(m->stride==16?12:20)+c]/255.f;
}
static inline unsigned dnd_mesh_joint(const DndMesh *m,const unsigned char *p,int j) {
  return m->stride==32 ? p[24+j] : dnd_model_u32(p+48+4*j);
}
static inline float dnd_mesh_weight(const DndMesh *m,const unsigned char *p,int j) {
  return m->stride==32 ? p[28+j]/255.f : dnd_model_f32(p+64+4*j);
}

/* DNDM parsing already verifies indices. Require one exact unit weight
 * independently of slot order, including for the floating-point layout. */
static inline int dnd_rigid_selector(const DndMesh *m,const unsigned char *p) {
  int joint=-1;
  for (int k=0;k<4;k++) {
    float w=dnd_mesh_weight(m,p,k);
    if(w==0)continue;
    if(w!=1||joint>=0)return -1;
    joint=(int)dnd_mesh_joint(m,p,k);
  }
  return joint;
}
void dnd_rigid_matrix(float out[16],const DndInstance *in,const DndMesh *mesh,unsigned joint);
unsigned dnd_model_hash(const void *p, unsigned length);
void *dnd_model_alloc(unsigned size, unsigned *used, unsigned budget);
void dnd_model_free(void *p, unsigned *used);
DndModel *dnd_model_find(int token, bool closed);
int dnd_model_begin_data(const unsigned char *bytes, unsigned length, int budget);
int dnd_model_begin_authored_data(const unsigned char *bytes,unsigned length,int budget,
                                 const DndAuthoredMaterial *materials,unsigned count);
DndInstance *dnd_instance_find(int token);
void dnd_model_release(DndModel *model);
void dnd_model_identity(float m[16]);
void dnd_model_multiply(float out[16], const float a[16], const float b[16]);
bool dnd_model_inverse(float out[16], const float m[16]);
int dnd_model_evaluate(DndInstance *instance);
void dnd_model_sort_draws(DndInstance *instance, const float world[16],
                           const float view[16]);
void dnd_model_drop_vertices(DndInstance *instance);
/* New cache images are flushed before marking, including service-thread loads.
 * Consume only on the application renderer immediately before model emission. */
void dnd_model_mark_texture_publication(void);
bool dnd_model_take_texture_publication(void);
/* Residency rebuilds use retained global matrices and never advance playback.
 * Each charged work item is one skin/mesh inspection, allocation, joint matrix
 * or output vertex. work reports units consumed by the most recent call. */
typedef struct {
  unsigned mesh, joint, vertex, phase, work;
} DndSkinPrepareProgress;
void *dnd_model_alloc_uninitialized(unsigned size, unsigned *used,
                                    unsigned budget);
int dnd_model_skin_prepare_step(DndInstance *instance,
                                DndSkinPrepareProgress *progress,
                                unsigned maximum_work);
/* Cursor zero retires the palette workspace; cursors 1..meshes retire one
 * output each. Resources may only be retired after their last GPU reader. */
int dnd_model_skin_retire_step(DndInstance *instance, unsigned *cursor,
                               unsigned maximum_work);
#endif
