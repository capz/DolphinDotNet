#include "dnd_draw.h"
#include "dnd_model_internal.h"
#include "dnd_runtime_features.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef DND_GAMECUBE_STORAGE
#include <gccore.h>
#endif
/* Transform and camera APIs share this math without owning model instances. */
void dnd_model_identity(float m[16]) {
  memset(m, 0, 64);
  m[0] = m[5] = m[10] = m[15] = 1;
}
void dnd_model_multiply(float out[16], const float a[16], const float b[16]) {
  float t[16];
  for (int c = 0; c < 4; c++)
    for (int r = 0; r < 4; r++) {
      float v = 0;
      for (int k = 0; k < 4; k++)
        v += a[k * 4 + r] * b[c * 4 + k];
      t[c * 4 + r] = v;
    }
  memcpy(out, t, 64);
}
bool dnd_model_inverse(float out[16], const float m[16]) {
  for (int i = 0; i < 16; i++)
    if (!isfinite(m[i]))
      return false;
  float a[4][8];
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 8; c++)
      a[r][c] = c < 4 ? m[c * 4 + r] : (c - 4 == r ? 1 : 0);
  for (int c = 0; c < 4; c++) {
    int pivot = c;
    for (int r = c + 1; r < 4; r++)
      if (fabsf(a[r][c]) > fabsf(a[pivot][c]))
        pivot = r;
    if (fabsf(a[pivot][c]) < 1e-8f)
      return false;
    if (pivot != c)
      for (int j = 0; j < 8; j++) {
        float t = a[c][j];
        a[c][j] = a[pivot][j];
        a[pivot][j] = t;
      }
    float div = a[c][c];
    for (int j = 0; j < 8; j++)
      a[c][j] /= div;
    for (int r = 0; r < 4; r++)
      if (r != c) {
        float f = a[r][c];
        for (int j = 0; j < 8; j++)
          a[r][j] -= f * a[c][j];
      }
  }
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 4; c++) {
      out[c * 4 + r] = a[r][c + 4];
      if (!isfinite(out[c * 4 + r]))
        return false;
    }
  return true;
}
#ifdef DND_FEATURE_MODELS
static int next_instance = 1;
static bool normalize(float *q, int count) {
  float sum = 0;
  for (int i = 0; i < count; i++)
    sum += q[i] * q[i];
  if (!isfinite(sum) || sum < 1e-12f)
    return false;
  sum = 1 / sqrtf(sum);
  for (int i = 0; i < count; i++)
    q[i] *= sum;
  return true;
}
static void slerp(float *out, const float *a, const float *b, float t) {
  float dot = 0;
  for (int i = 0; i < 4; i++)
    dot += a[i] * b[i];
  float sign = dot < 0 ? -1 : 1;
  dot = fabsf(dot);
  float x = 1 - t, y = t;
  if (dot < 0.9995f) {
    float angle = acosf(fminf(dot, 1));
    float inv = 1 / sinf(angle);
    x = sinf((1 - t) * angle) * inv;
    y = sinf(t * angle) * inv;
  }
  for (int i = 0; i < 4; i++)
    out[i] = a[i] * x + b[i] * sign * y;
  (void)normalize(out, 4);
}
static void trs(float out[16], const DndPose *p) {
  float x = p->q[0], y = p->q[1], z = p->q[2], w = p->q[3];
  dnd_model_identity(out);
  out[0] = (1 - 2 * y * y - 2 * z * z) * p->s[0];
  out[1] = (2 * x * y + 2 * z * w) * p->s[0];
  out[2] = (2 * x * z - 2 * y * w) * p->s[0];
  out[4] = (2 * x * y - 2 * z * w) * p->s[1];
  out[5] = (1 - 2 * x * x - 2 * z * z) * p->s[1];
  out[6] = (2 * y * z + 2 * x * w) * p->s[1];
  out[8] = (2 * x * z + 2 * y * w) * p->s[2];
  out[9] = (2 * y * z - 2 * x * w) * p->s[2];
  out[10] = (1 - 2 * x * x - 2 * y * y) * p->s[2];
  out[12] = p->t[0];
  out[13] = p->t[1];
  out[14] = p->t[2];
}
static bool sample(DndModel *m, int clip, float time, DndPose *poses) {
  for (unsigned i = 0; i < m->nodes; i++)
    poses[i] = m->node[i].rest;
  if (clip < 0)
    return true;
  const unsigned char *p = m->clip[clip].tracks;
  unsigned tracks = dnd_model_u32(p);
  p += 4;
  for (unsigned track = 0; track < tracks; track++) {
    unsigned node = dnd_model_u32(p), prop = dnd_model_u32(p + 4),
             mode = dnd_model_u32(p + 8), keys = dnd_model_u32(p + 12);
    p += 16;
    unsigned width = prop == 1 ? 4 : 3,
             stride = 4 + width * 4 * (mode == 2 ? 3 : 1);
    const unsigned char *first = p;
    unsigned lo = 0, hi = keys - 1;
    while (lo < hi) {
      unsigned mid = (lo + hi + 1) / 2;
      if (dnd_model_f32(first + mid * stride) <= time)
        lo = mid;
      else
        hi = mid - 1;
    }
    unsigned left = lo, right = left + 1 < keys ? left + 1 : left;
    const unsigned char *a = first + left * stride, *b = first + right * stride;
    float ta = dnd_model_f32(a), tb = dnd_model_f32(b),
          u = tb > ta ? fminf(1, fmaxf(0, (time - ta) / (tb - ta))) : 0;
    float va[4], vb[4], value[4];
    for (unsigned j = 0; j < width; j++) {
      va[j] = dnd_model_f32(a + 4 + (mode == 2 ? width * 4 : 0) + j * 4);
      vb[j] = dnd_model_f32(b + 4 + (mode == 2 ? width * 4 : 0) + j * 4);
    }
    if (mode == 0 || left == right || time <= ta)
      memcpy(value, va, width * 4);
    else if (mode == 1 && prop == 1)
      slerp(value, va, vb, u);
    else
      for (unsigned j = 0; j < width; j++) {
        if (mode == 1)
          value[j] = va[j] + (vb[j] - va[j]) * u;
        else {
          float out = dnd_model_f32(a + 4 + width * 8 + j * 4) * (tb - ta),
                in = dnd_model_f32(b + 4 + j * 4) * (tb - ta), u2 = u * u,
                u3 = u2 * u;
          value[j] = (2 * u3 - 3 * u2 + 1) * va[j] + (u3 - 2 * u2 + u) * out +
                     (-2 * u3 + 3 * u2) * vb[j] + (u3 - u2) * in;
        }
      }
    if (prop == 1 && !normalize(value, 4))
      return false;
    float *dest = prop == 0   ? poses[node].t
                  : prop == 1 ? poses[node].q
                              : poses[node].s;
    memcpy(dest, value, width * 4);
    for (unsigned j = 0; j < width; j++)
      if (!isfinite(value[j]) || (prop == 2 && fabsf(value[j]) < 1e-6f))
        return false;
    p += keys * stride;
  }
  return true;
}
static void global(DndInstance *in, unsigned node) {
  if (in->done[node])
    return;
  int parent = in->model->node[node].parent;
  float local[16];
  trs(local, &in->pose[node]);
  if (parent >= 0) {
    global(in, (unsigned)parent);
    dnd_model_multiply(in->global + node * 16,
                       in->global + (unsigned)parent * 16, local);
  } else
    memcpy(in->global + node * 16, local, 64);
  in->done[node] = 1;
}
void dnd_model_drop_vertices(DndInstance *in) {
  if (in->evaluation == DND_POSE_READY)
    in->evaluation = DND_POSE_SKIN_RETIRED;
  dnd_model_free(in->workspace, &in->bytes);
  in->workspace = NULL;
  in->palette_joints = 0;
  if (in->vertices)
    for (unsigned i = 0; i < in->model->meshes; i++) {
      dnd_model_free(in->vertices[i], &in->bytes);
      in->vertices[i] = NULL;
    }
}
void dnd_rigid_matrix(float out[16],const DndInstance *in,const DndMesh *mesh,unsigned j) {
  const unsigned char *joint=in->model->skin[mesh->skin].data+j*68;
  float bind[16];
  for(int k=0;k<16;k++)bind[k]=dnd_model_f32(joint+4+k*4);
  dnd_model_multiply(out,in->global+dnd_model_u32(joint)*16,bind);
}
static bool skin_joint(DndInstance *in, unsigned mesh_index, unsigned j) {
  float (*palette)[16] = (float (*)[16])in->workspace;
  float (*normal)[16] = (float (*)[16])(in->workspace + in->palette_joints * 16);
  dnd_rigid_matrix(palette[j],in,&in->model->mesh[mesh_index],j);
  return dnd_model_inverse(normal[j], palette[j]);
}
static void skin_vertex(DndInstance *in, unsigned mesh_index, unsigned vertex) {
  const DndMesh *mesh=&in->model->mesh[mesh_index];
  const unsigned char *src = dnd_mesh_vertex(mesh,vertex);
  float (*palette)[16] = (float (*)[16])in->workspace;
  float (*normal)[16] = (float (*)[16])(in->workspace + in->palette_joints * 16);
  float pose[6], out[6] = {0};
  dnd_mesh_pose(mesh,src,pose);
  const float *pos=pose, *n=pose+3;
  for (int j = 0; j < 4; j++) {
    unsigned bone = dnd_mesh_joint(mesh,src,j);
    float weight = dnd_mesh_weight(mesh,src,j);
    for (int r = 0; r < 3; r++) {
      out[r] += weight *
          (palette[bone][r] * pos[0] + palette[bone][4 + r] * pos[1] +
           palette[bone][8 + r] * pos[2] + palette[bone][12 + r]);
      out[3 + r] += weight *
          (normal[bone][r * 4] * n[0] + normal[bone][r * 4 + 1] * n[1] +
           normal[bone][r * 4 + 2] * n[2]);
    }
  }
  if (!normalize(out + 3, 3)) {
    out[3] = 0;
    out[4] = 1;
    out[5] = 0;
  }
  memcpy(in->vertices[mesh_index] + vertex * 6, out, sizeof(out));
}

/* These phases deliberately charge scans and allocations as well as skin math.
 * A model can contain many unskinned meshes or unused skins; neither can turn
 * one residency callback into an unbounded walk. The verified package and its
 * retained global matrices stay private until every instance is prepared. */
enum {
  SKIN_SCAN, SKIN_MESH, SKIN_WORKSPACE, SKIN_OUTPUT, SKIN_JOINTS,
  SKIN_VERTICES, SKIN_FINISHED
};
int dnd_model_skin_prepare_step(DndInstance *in, DndSkinPrepareProgress *p,
                                 unsigned maximum_work) {
  if (p)
    p->work = 0;
  if (!in || !in->model || !p || !maximum_work || dnd_device_active())
    return -1;
  DndModel *m = in->model;
  if (p->phase > SKIN_FINISHED || p->mesh > m->meshes || (!in->vertices&&!m->rigid))
    return -1;
  if (m->rigid) {
    /* The retained globals are the whole pose. No CPU palette or output
     * stream has to be reconstructed after restoring the source arrays. */
    p->phase=SKIN_FINISHED;
    p->work=1;
    if(in->evaluation==DND_POSE_SKIN_RETIRED)in->evaluation=DND_POSE_READY;
    return 1;
  }
  if (p->phase != SKIN_FINISHED && in->evaluation == DND_POSE_READY)
    in->evaluation = DND_POSE_SKIN_RETIRED;
  while (p->work < maximum_work) {
    if (p->phase == SKIN_FINISHED) {
      if (in->evaluation == DND_POSE_SKIN_RETIRED)
        in->evaluation = DND_POSE_READY;
      return 1;
    }
    if (p->phase == SKIN_SCAN) {
      if (in->workspace) {
        p->joint = 0;
        p->phase = SKIN_MESH;
        continue;
      }
      if (p->joint > m->skins)
        return -1;
      if (!p->joint)
        in->palette_joints = 0;
      if (p->joint < m->skins) {
        int count = m->skin[p->joint++].count;
        p->work++;
        if (count < 1 || count > 256)
          return -1;
        if ((unsigned)count > in->palette_joints)
          in->palette_joints = (unsigned)count;
        continue;
      }
      p->joint = 0;
      p->phase = SKIN_MESH;
      continue;
    }
    if (p->phase == SKIN_MESH) {
      if (p->mesh == m->meshes) {
        p->phase = SKIN_FINISHED;
        if (in->evaluation == DND_POSE_SKIN_RETIRED)
          in->evaluation = DND_POSE_READY;
        return 1;
      }
      DndMesh *mesh = &m->mesh[p->mesh];
      p->work++;
      if (mesh->skin < 0) {
        p->mesh++;
        continue;
      }
      if ((unsigned)mesh->skin >= m->skins ||
          mesh->vertices > UINT_MAX / (6 * sizeof(float)))
        return -1;
      p->joint = p->vertex = 0;
      p->phase = SKIN_WORKSPACE;
      continue;
    }
    if (p->phase == SKIN_WORKSPACE) {
      if (!in->workspace) {
        p->work++;
        if (!in->palette_joints)
          return -1;
        in->workspace = dnd_model_alloc_uninitialized(
            in->palette_joints * 32 * sizeof(float), &in->bytes, in->budget);
        if (!in->workspace)
          return -2;
      }
      p->phase = SKIN_OUTPUT;
      continue;
    }
    if (p->mesh >= m->meshes)
      return -1;
    DndMesh *mesh = &m->mesh[p->mesh];
    if (p->phase == SKIN_OUTPUT) {
      if (!in->vertices[p->mesh]) {
        p->work++;
        in->vertices[p->mesh] = dnd_model_alloc_uninitialized(
            mesh->vertices * 6 * sizeof(float), &in->bytes, in->budget);
        if (!in->vertices[p->mesh])
          return -2;
      }
      p->phase = SKIN_JOINTS;
      continue;
    }
    if (p->phase == SKIN_JOINTS) {
      unsigned count = (unsigned)m->skin[mesh->skin].count;
      if (count > in->palette_joints || p->joint > count)
        return -1;
      if (p->joint < count) {
        p->work++;
        if (!skin_joint(in, p->mesh, p->joint++))
          return -1;
        continue;
      }
      p->phase = SKIN_VERTICES;
      continue;
    }
    if (p->vertex > mesh->vertices)
      return -1;
    unsigned first = p->vertex;
    while (p->vertex < mesh->vertices && p->work < maximum_work) {
      skin_vertex(in, p->mesh, p->vertex++);
      p->work++;
    }
#ifdef DND_GAMECUBE_STORAGE
    /* Flush only this call's bounded output span. GX cannot read the model
     * until the owning residency operation publishes all of its instances. */
    if (p->vertex != first)
      DCFlushRange(in->vertices[p->mesh] + first * 6,
                   (p->vertex - first) * 6 * sizeof(float));
#else
    (void)first;
#endif
    if (p->vertex == mesh->vertices) {
      p->mesh++;
      p->joint = p->vertex = 0;
      p->phase = SKIN_MESH;
    }
  }
  return p->phase == SKIN_FINISHED ? 1 : 0;
}
int dnd_model_skin_retire_step(DndInstance *in, unsigned *cursor,
                                unsigned maximum_work) {
  if (!in || !in->model || !cursor || !maximum_work || dnd_device_active() ||
      *cursor > in->model->meshes + 1)
    return -1;
  for (unsigned work = 0; work < maximum_work; work++) {
    if (*cursor == in->model->meshes + 1)
      return 1;
    if (!*cursor) {
      if (in->evaluation == DND_POSE_READY)
        in->evaluation = DND_POSE_SKIN_RETIRED;
      dnd_model_free(in->workspace, &in->bytes);
      in->workspace = NULL;
      in->palette_joints = 0;
    } else if (in->vertices) {
      unsigned mesh = *cursor - 1;
      dnd_model_free(in->vertices[mesh], &in->bytes);
      in->vertices[mesh] = NULL;
    }
    (*cursor)++;
  }
  return *cursor == in->model->meshes + 1 ? 1 : 0;
}
int dnd_model_evaluate(DndInstance *in) {
  /* A failed sample/allocation must be retried even when playback time stays
   * clamped on the following Update. Only a complete pose is reusable. */
  in->evaluation = DND_POSE_DIRTY;
  DndModel *m = in->model;
  if (!m->ready)
    return -1;
  if (!sample(m, in->clip, in->time, in->pose))
    return -1;
  if (in->next >= 0) {
    if (!sample(m, in->next, in->next_time, in->other))
      return -1;
    float u = in->fade > 0 ? fminf(1, in->elapsed / in->fade) : 1;
    for (unsigned i = 0; i < m->nodes; i++) {
      for (int j = 0; j < 3; j++) {
        in->pose[i].t[j] += (in->other[i].t[j] - in->pose[i].t[j]) * u;
        in->pose[i].s[j] += (in->other[i].s[j] - in->pose[i].s[j]) * u;
      }
      float q[4];
      slerp(q, in->pose[i].q, in->other[i].q, u);
      memcpy(in->pose[i].q, q, 16);
    }
  }
  if(in->offset)for(unsigned i=0;i<m->nodes;i++)if(in->offset_set[i]) {
    DndPose *p=&in->pose[i],*o=&in->offset[i];float a[4];memcpy(a,p->q,16);
    for(unsigned j=0;j<3;j++){p->t[j]+=o->t[j];p->s[j]*=o->s[j];}
    p->q[0]=a[3]*o->q[0]+a[0]*o->q[3]+a[1]*o->q[2]-a[2]*o->q[1];
    p->q[1]=a[3]*o->q[1]-a[0]*o->q[2]+a[1]*o->q[3]+a[2]*o->q[0];
    p->q[2]=a[3]*o->q[2]+a[0]*o->q[1]-a[1]*o->q[0]+a[2]*o->q[3];
    p->q[3]=a[3]*o->q[3]-a[0]*o->q[0]-a[1]*o->q[1]-a[2]*o->q[2];
    if(!normalize(p->q,4))return -1;
  }
  memset(in->done, 0, m->nodes);
  for (unsigned i = 0; i < m->nodes; i++)
    global(in, i);
  if(m->rigid) {
    for(unsigned i=0;i<m->nodes*16;i++)if(!isfinite(in->global[i]))return -1;
    in->evaluation=DND_POSE_READY;
    return 0;
  }
  for (unsigned i = 0; i < m->meshes; i++) {
    DndMesh *mesh = &m->mesh[i];
    if (mesh->skin < 0)
      continue;
    if (!in->vertices[i]) {
      in->vertices[i] =
          dnd_model_alloc(mesh->vertices * 6 * 4, &in->bytes, in->budget);
      if (!in->vertices[i])
        return -2;
    }
    DndSkin *skin = &m->skin[mesh->skin];
    if (!in->workspace) {
      /* Validated skins have 1..256 joints. Cache their largest bound with this
       * allocation, shared by both palette halves and every skinned mesh. */
      in->palette_joints = 0;
      for (unsigned j = 0; j < m->skins; j++)
        if ((unsigned)m->skin[j].count > in->palette_joints)
          in->palette_joints = (unsigned)m->skin[j].count;
      in->workspace = dnd_model_alloc(in->palette_joints * 32 * sizeof(float), &in->bytes, in->budget);
      if (!in->workspace)
        return -2;
    }
    for (int j = 0; j < skin->count; j++)
      if (!skin_joint(in, i, (unsigned)j))
        return -1;
    for (unsigned v = 0; v < mesh->vertices; v++)
      skin_vertex(in, i, v);
#ifdef DND_GAMECUBE_STORAGE
    /* Publish the completed pose once. Indexed GX reads this existing buffer;
     * Update/evaluation is prohibited while a device frame is active. */
    DCFlushRange(in->vertices[i],mesh->vertices*6*sizeof(float));
#endif
  }
  in->evaluation = DND_POSE_READY;
  return 0;
}
int dnd_model_instance(int token, int budget) {
  DndModel *m = dnd_model_find(token, false);
  if (!m || !m->ready || budget < 1024 || budget > (int)DND_MODEL_LIMIT ||
      next_instance == INT_MAX)
    return 0;
  int slot = -1;
  for (int i = 0; i < DND_INSTANCE_SLOTS; i++)
    if (!dnd_instances[i]) {
      slot = i;
      break;
    }
  if (slot < 0)
    return 0;
  DndInstance *in = calloc(1, sizeof(*in));
  if (!in)
    return 0;
  in->model = m;
  in->token = next_instance++;
  in->budget = (unsigned)budget;
  in->bytes = sizeof(*in);
  in->clip = in->next = -1;
  in->speed = 1;
  in->pose =
      dnd_model_alloc(m->nodes * sizeof(DndPose), &in->bytes, in->budget);
  in->other =
      dnd_model_alloc(m->nodes * sizeof(DndPose), &in->bytes, in->budget);
  in->global = dnd_model_alloc(m->nodes * 64, &in->bytes, in->budget);
  in->done = dnd_model_alloc(m->nodes, &in->bytes, in->budget);
  if(!m->rigid)
    in->vertices=dnd_model_alloc(m->meshes * sizeof(float *), &in->bytes, in->budget);
  bool blended = m->authored!=NULL;
  for (unsigned i = 0; i < m->materials; i++) blended |= (m->material[i].mode & 4) != 0;
  if (blended) {
    in->draw_order = dnd_model_alloc(m->meshes * sizeof(unsigned), &in->bytes, in->budget);
    in->draw_depth = dnd_model_alloc(m->meshes * sizeof(float), &in->bytes, in->budget);
  }
  m->refs++;
  dnd_instances[slot] = in;
  if (!in->pose || !in->other || !in->global || !in->done || (!m->rigid&&!in->vertices) ||
      (blended && (!in->draw_order || !in->draw_depth)) ||
      dnd_model_evaluate(in) < 0) {
    dnd_model_instance_dispose(in->token);
    return 0;
  }
  return in->token;
}
int dnd_model_instance_dispose(int token) {
  DndInstance *in = dnd_instance_find(token);
  if (!in || dnd_device_active())
    return -1;
  for (int i = 0; i < DND_INSTANCE_SLOTS; i++)
    if (dnd_instances[i] == in)
      dnd_instances[i] = NULL;
  DndModel *m = in->model;
  dnd_model_drop_vertices(in);
  dnd_model_free(in->vertices, &in->bytes);
  dnd_model_free(in->pose, &in->bytes);
  dnd_model_free(in->other, &in->bytes);
  dnd_model_free(in->global, &in->bytes);
  dnd_model_free(in->done, &in->bytes);
  dnd_model_free(in->draw_order, &in->bytes);
  dnd_model_free(in->draw_depth, &in->bytes);
  dnd_model_free(in->offset,&in->bytes);dnd_model_free(in->offset_set,&in->bytes);
  dnd_model_free(in->colors,&in->bytes);dnd_model_free(in->color_set,&in->bytes);
  free(in);
  dnd_model_release(m);
  return 0;
}
int dnd_model_play(int token, int clip, int loop, float fade) {
  DndInstance *in = dnd_instance_find(token);
  if (!in || !in->model->ready || clip < 0 ||
      (unsigned)clip >= in->model->clips || !isfinite(fade) || fade < 0 ||
      dnd_device_active())
    return -1;
  if (fade > 0 && in->clip >= 0) {
    if (in->next >= 0)
      return -1;
    in->next = clip;
    in->next_time = 0;
    in->next_loop = loop != 0;
    in->fade = fade;
    in->elapsed = 0;
  } else {
    in->clip = clip;
    in->time = 0;
    in->loop = loop != 0;
    in->next = -1;
  }
  in->paused = false;
  return dnd_model_evaluate(in);
}
static float advance(float time, float delta, float duration, bool loop) {
  time += delta;
  if (duration <= 0)
    return 0;
  return loop ? fmodf(time, duration) : fminf(time, duration);
}
int dnd_model_control(int token, int op, float value) {
  DndInstance *in = dnd_instance_find(token);
  if (!in || !isfinite(value) || value < 0 || dnd_device_active())
    return -1;
  if (op == 1) {
    in->paused = true;
    return 0;
  }
  if (op == 2) {
    in->paused = false;
    return 0;
  }
  if (op == 5) {
    in->speed = value;
    return 0;
  }
  if (!in->model->ready)
    return -1;
  if (op == 0) {
    if (in->paused || value == 0 || (in->clip < 0 && in->next < 0))
      return 0;
    int clip = in->clip, next = in->next;
    float time = in->time, next_time = in->next_time, elapsed = in->elapsed;
    float delta = value * in->speed;
    if (!isfinite(delta))
      return -1;
    if (in->clip >= 0)
      in->time = advance(in->time, delta, in->model->clip[in->clip].duration,
                         in->loop);
    if (in->next >= 0) {
      in->next_time =
          advance(in->next_time, delta, in->model->clip[in->next].duration,
                  in->next_loop);
      in->elapsed += value;
      if (in->elapsed >= in->fade) {
        in->clip = in->next;
        in->time = in->next_time;
        in->loop = in->next_loop;
        in->next = -1;
      }
    }
    /* Speed zero, a completed non-looping clip, or an exact loop period can
     * leave every pose input unchanged. Fades still advance on wall time. */
    if (in->evaluation == DND_POSE_READY && in->clip == clip && in->next == next &&
        in->time == time && in->next_time == next_time && in->elapsed == elapsed)
      return 0;
  } else if (op == 3) {
    in->clip = in->next = -1;
    in->time = 0;
  } else if (op == 4) {
    if (in->clip < 0)
      return -1;
    in->next = -1;
    in->time = fminf(value, in->model->clip[in->clip].duration);
  } else
    return -1;
  return dnd_model_evaluate(in);
}
int dnd_model_node_matrix(int token, int node, DndArray *out) {
  DndInstance *in = dnd_instance_find(token);
  if (!in || node < 0 || (unsigned)node >= in->model->nodes || !out ||
      out->element_size != 4 || out->elements_are_references ||
      out->length != 16)
    return -1;
  memcpy(out->data, in->global + (unsigned)node * 16, 64);
  return 0;
}
int dnd_model_vertex(int token, int mesh, int vertex, float out[6]) {
  DndInstance *in = dnd_instance_find(token);
  if (!in || !in->model->ready || mesh < 0 ||
      (unsigned)mesh >= in->model->meshes || vertex < 0 ||
      (unsigned)vertex >= in->model->mesh[mesh].vertices)
    return -1;
  DndMesh *m = &in->model->mesh[mesh];
  if(in->model->rigid) {
    /* Diagnostic reference only. The draw path never expands these vertices. */
    if(in->evaluation!=DND_POSE_READY)return -1;
    const unsigned char *src=dnd_mesh_vertex(m,(unsigned)vertex);
    float v[6],matrix[16],inverse[16];
    dnd_mesh_pose(m,src,v);
    dnd_rigid_matrix(matrix,in,m,(unsigned)dnd_rigid_selector(m,src));
    if(!dnd_model_inverse(inverse,matrix))return -1;
    for(int r=0;r<3;r++) {
      out[r]=matrix[r]*v[0]+matrix[4+r]*v[1]+matrix[8+r]*v[2]+matrix[12+r];
      out[3+r]=inverse[r*4]*v[3]+inverse[r*4+1]*v[4]+inverse[r*4+2]*v[5];
    }
    if(!normalize(out+3,3)){out[3]=0;out[4]=1;out[5]=0;}
  } else if (m->skin >= 0) {
    if (!in->vertices[mesh])
      return -1;
    memcpy(out, in->vertices[mesh] + (unsigned)vertex * 6, 24);
  } else {
    dnd_mesh_pose(m,dnd_mesh_vertex(m,(unsigned)vertex),out);
  }
  return 0;
}

int dnd_model_instance_bytes(int token) {
  DndInstance *in = dnd_instance_find(token);
  return in ? (int)in->bytes : -1;
}

/* Per-instance absolute colors and relative local poses. Owned native buffers;
 * no managed pointers survive the call, and changes require a frame boundary. */
static bool instance_colors(DndInstance *in) {
  if(!in->colors){
    float *colors=dnd_model_alloc(in->model->materials*64,&in->bytes,in->budget);
    unsigned char *set=dnd_model_alloc(in->model->materials*4,&in->bytes,in->budget);
    if(!colors||!set){dnd_model_free(colors,&in->bytes);dnd_model_free(set,&in->bytes);return false;}
    in->colors=colors;in->color_set=set;
  }
  return true;
}
int dnd_model_opacity(int token,int material,float opacity) {
  DndInstance *in=dnd_instance_find(token);
  if(!in||!in->model->ready||dnd_device_active()||!in->model->authored||
     material<0||(unsigned)material>=in->model->materials||!isfinite(opacity)||opacity<0||opacity>1)return -1;
  const DndAuthoredMaterial *program=&in->model->authored[material];
  if(program->rgb.output||program->opacity.output||program->alpha[0]!=7||program->alpha[3]!=7||program->alpha[2]>1)return -1;
  if(!instance_colors(in))return -2;
  unsigned index=(unsigned)material*4;float *value=in->colors+index*4;
  if(!in->color_set[index])for(unsigned c=0;c<3;c++)value[c]=in->model->material[material].color[c]*255;
  value[3]=opacity*255;in->color_set[index]=3;
  return 0;
}
int dnd_model_color(int token,int material,int slot,DndArray *values) {
  DndInstance *in=dnd_instance_find(token);
  if(!in||!in->model->ready||dnd_device_active()||!in->model->authored||
     material<0||(unsigned)material>=in->model->materials||slot<0||slot>3)return -1;
  unsigned index=(unsigned)material*4+(unsigned)slot;
  if(!values){if(in->color_set)in->color_set[index]=0;return 0;}
  if(values->element_size!=4||values->elements_are_references||values->length!=4)return -1;
  float copy[4];memcpy(copy,values->data,16);
  for(unsigned i=0;i<4;i++)if(!isfinite(copy[i])||copy[i]<(slot?-1024:0)||copy[i]>(slot?1023:255))return -1;
  if(!instance_colors(in))return -2;
  memcpy(in->colors+index*4,copy,16);in->color_set[index]=1;return 0;
}
int dnd_model_node_offset(int token,int node,DndArray *values) {
  DndInstance *in=dnd_instance_find(token);
  if(!in||!in->model->ready||dnd_device_active()||node<0||(unsigned)node>=in->model->nodes)return -1;
  DndPose value={{0,0,0},{0,0,0,1},{1,1,1}};
  if(values){
    if(values->element_size!=4||values->elements_are_references||values->length!=10)return -1;
    memcpy(&value,values->data,40);
    for(unsigned i=0;i<10;i++)if(!isfinite(((float*)&value)[i])||fabsf(((float*)&value)[i])>1000000)return -1;
    for(unsigned i=0;i<3;i++)if(fabsf(value.s[i])<.000001f)return -1;
    if(!normalize(value.q,4))return -1;
  }
  if(!in->offset&&values){
    DndPose *offset=dnd_model_alloc(in->model->nodes*sizeof(DndPose),&in->bytes,in->budget);
    unsigned char *set=dnd_model_alloc(in->model->nodes,&in->bytes,in->budget);
    if(!offset||!set){dnd_model_free(offset,&in->bytes);dnd_model_free(set,&in->bytes);return -2;}
    in->offset=offset;in->offset_set=set;
  }
  if(!in->offset)return 0;
  DndPose old=in->offset[node];unsigned char old_set=in->offset_set[node];
  in->offset[node]=value;in->offset_set[node]=values!=NULL;
  int result=dnd_model_evaluate(in);
  if(result<0){in->offset[node]=old;in->offset_set[node]=old_set;(void)dnd_model_evaluate(in);}
  return result;
}
#endif
