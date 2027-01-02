#include "dnd_draw.h"
#include "dnd_model_internal.h"
#include "dnd_runtime_features.h"
#include "dnd_storage.h"
#include "dnd_aram.h"
#include "dnd_verified_copy.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <string.h>
#ifdef DND_GAMECUBE_STORAGE
#include <gccore.h>
#include <malloc.h>
#endif
DndModel *dnd_models[DND_MODEL_SLOTS];
DndInstance *dnd_instances[DND_INSTANCE_SLOTS];
bool dnd_model_frame_active;
static int next_token = 1;
unsigned dnd_model_u32(const unsigned char *p) {
  return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
         ((unsigned)p[2] << 8) | p[3];
}
float dnd_model_f32(const unsigned char *p) {
  unsigned u = dnd_model_u32(p);
  float f;
  memcpy(&f, &u, 4);
  return f;
}
unsigned dnd_model_hash(const void *data, unsigned n) {
  const unsigned char *p = data;
  unsigned h = 2166136261u;
  while (n--)
    h = (h ^ *p++) * 16777619u;
  return h;
}
void *dnd_model_alloc_uninitialized(unsigned size, unsigned *used, unsigned budget) {
  if (size > UINT_MAX - 63)
    return NULL;
  unsigned total = (size + 63u) & ~31u;
  if (total > budget || *used > budget - total)
    return NULL;
#ifdef DND_GAMECUBE_STORAGE
  unsigned *p = memalign(32, total);
#else
  unsigned *p = aligned_alloc(32, total);
#endif
  if (!p)
    return NULL;
  p[0] = total;
  *used += total;
  return (unsigned char *)p + 32;
}
void *dnd_model_alloc(unsigned size, unsigned *used, unsigned budget) {
  void *data = dnd_model_alloc_uninitialized(size, used, budget);
  if (data) memset(data, 0, ((size + 31u) & ~31u));
  return data;
}
void dnd_model_free(void *data, unsigned *used) {
  if (!data)
    return;
  unsigned *p = (unsigned *)((unsigned char *)data - 32);
  *used -= p[0];
  free(p);
}
DndModel *dnd_model_find(int token, bool closed) {
  for (int i = 0; i < DND_MODEL_SLOTS; i++)
    if (dnd_models[i] && dnd_models[i]->token == token &&
        (closed || !dnd_models[i]->closed))
      return dnd_models[i];
  return NULL;
}
DndInstance *dnd_instance_find(int token) {
  for (int i = 0; i < DND_INSTANCE_SLOTS; i++)
    if (dnd_instances[i] && dnd_instances[i]->token == token)
      return dnd_instances[i];
  return NULL;
}
/* Texture payloads are immutable and shared across independently loaded models.
 */
static struct {
  void *data;
  unsigned size, hash, refs;
} texture_cache[512];
static unsigned texture_cache_bytes;
/* Loaders may publish on the service executor. Only the application renderer
 * consumes this handshake and emits the corresponding GX cache command. */
static _Atomic unsigned model_textures_dirty;
void dnd_model_mark_texture_publication(void) {
  atomic_store_explicit(&model_textures_dirty,1u,memory_order_release);
}
bool dnd_model_take_texture_publication(void) {
  if(!atomic_load_explicit(&model_textures_dirty,memory_order_relaxed))return false;
  return atomic_exchange_explicit(&model_textures_dirty,0u,memory_order_acq_rel)!=0;
}
#define TEXTURE_LOADING UINT_MAX
static bool texture_acquire(DndModel *m, DndTexture *t, const void *data) {
  unsigned charge = (t->size + 63u) & ~31u;
  if (charge > m->budget || m->bytes > m->budget - charge)
    return false;
  unsigned hash = dnd_model_hash(data, t->size);
  t->hash = hash;
  int slot = -1;
  for (int i = 0; i < 512; i++) {
    if (!texture_cache[i].refs) {
      if (slot < 0)
        slot = i;
    } else if (texture_cache[i].refs != TEXTURE_LOADING && texture_cache[i].size == t->size &&
               texture_cache[i].hash == hash &&
               !memcmp(texture_cache[i].data, data, t->size)) {
      texture_cache[i].refs++;
      t->cache = i;
      t->data = texture_cache[i].data;
      m->bytes += charge;
      return true;
    }
  }
  if (slot < 0)
    return false;
  void *copy = dnd_model_alloc(t->size, &texture_cache_bytes, DND_MODEL_LIMIT);
  if (!copy)
    return false;
  memcpy(copy, data, t->size);
  texture_cache[slot].data = copy;
  texture_cache[slot].size = t->size;
  texture_cache[slot].hash = hash;
#ifdef DND_GAMECUBE_STORAGE
  DCFlushRange(copy, t->size);
#endif
  dnd_model_mark_texture_publication();
  texture_cache[slot].refs = 1;
  t->cache = slot;
  t->data = copy;
  m->bytes += charge;
  return true;
}
static void drop_textures(DndModel *m) {
  if (m->texture)
    for (unsigned i = 0; i < m->textures; i++) {
      DndTexture *t = &m->texture[i];
      if (!t->data)
        continue;
      m->bytes -= (t->size + 63u) & ~31u;
      if (--texture_cache[t->cache].refs == 0) {
        dnd_model_free(texture_cache[t->cache].data, &texture_cache_bytes);
        texture_cache[t->cache].data = NULL;
      }
      t->data = NULL;
    }
}
void dnd_model_release(DndModel *m) {
  if (--m->refs)
    return;
  for (int i = 0; i < DND_MODEL_SLOTS; i++)
    if (dnd_models[i] == m)
      dnd_models[i] = NULL;
#ifdef DND_FEATURE_MODEL_FILES
  int file = m->file;
  m->file = 0;
#endif
  drop_textures(m);
  dnd_model_free(m->package, &m->bytes);
  dnd_model_free(m->staged, &m->bytes);
  dnd_model_free(m->node, &m->bytes);
  dnd_model_free(m->rigid, &m->bytes);
  dnd_model_free(m->mesh, &m->bytes);
  dnd_model_free(m->material, &m->bytes);
  dnd_model_free(m->texture, &m->bytes);
  dnd_model_free(m->skin, &m->bytes);
  dnd_model_free(m->clip, &m->bytes);
  dnd_model_free(m->authored, &m->bytes);
  free(m);
#ifdef DND_FEATURE_MODEL_FILES
  if (file)
    dnd_fs_close(file);
#endif
}
int dnd_model_dispose(int token) {
  DndModel *m = dnd_model_find(token, true);
  if (!m || m->closed)
    return -1;
  m->closed = true;
  dnd_model_release(m);
  return 0;
}
typedef struct {
  const unsigned char *p, *end;
  bool ok;
} Reader;
static const unsigned char *take(Reader *r, unsigned n) {
  if (!r->ok || n > (unsigned)(r->end - r->p)) {
    r->ok = false;
    return r->end;
  }
  const unsigned char *p = r->p;
  r->p += n;
  return p;
}
static unsigned number(Reader *r) {
  const unsigned char *p = take(r, 4);
  return r->ok ? dnd_model_u32(p) : 0;
}
static float scalar(Reader *r) {
  const unsigned char *p = take(r, 4);
  float f = r->ok ? dnd_model_f32(p) : 0;
  if (!isfinite(f))
    r->ok = false;
  return f;
}
static void floats(Reader *r, float *out, unsigned n) {
  while (n--)
    *out++ = scalar(r);
}
static void name(Reader *r, char out[64]) {
  const unsigned char *p = take(r, 64);
  if (!r->ok)
    return;
  memcpy(out, p, 64);
  if (!memchr(out, 0, 64))
    r->ok = false;
}
static bool validate(DndModel *m, unsigned char *package, bool restoring) {
  if (m->length < 160 || dnd_model_u32(package) != 0x444e444d ||
      dnd_model_u32(package + 4) != 3 ||
      dnd_model_u32(package + 8) != m->length ||
      dnd_model_u32(package + 12) != 6)
    return false;
  Reader r[6];
  unsigned last = 160;
  for (unsigned i = 0; i < 6; i++) {
    const unsigned char *d = package + 16 + i * 16;
    unsigned type = dnd_model_u32(d), off = dnd_model_u32(d + 4),
             len = dnd_model_u32(d + 8);
    if (type != i + 1 || off % 32 || off < last || off > m->length ||
        len > m->length - off || len < 4 ||
        dnd_model_hash(package + off, len) != dnd_model_u32(d + 12))
      return false;
    r[i] = (Reader){package + off, package + off + len, true};
    last = off + len;
  }
  const unsigned char *geometry=r[1].p;
  unsigned counts[6];
  unsigned limits[6] = {1024, 4096, 4097, 4096, 1024, 256};
  for (unsigned i = 0; i < 6; i++) {
    counts[i] = number(&r[i]);
    if (counts[i] > limits[i])
      return false;
  }
  if (!counts[0] || !counts[1] || !counts[2])
    return false;
  if(m->authored_count&&(!m->authored||m->authored_count!=counts[2]))return false;
  for(unsigned i=0;i<m->authored_count;i++)
    if(!dnd_authored_material_valid(&m->authored[i]))return false;
  if (restoring) {
    if (counts[0] != m->nodes || counts[1] != m->meshes ||
        counts[2] != m->materials || counts[3] != m->textures ||
        counts[4] != m->skins || counts[5] != m->clips)
      return false;
  } else {
    m->nodes = counts[0];
    m->meshes = counts[1];
    m->materials = counts[2];
    m->textures = counts[3];
    m->skins = counts[4];
    m->clips = counts[5];
#define ALLOC(field, count, type)                                              \
  m->field = dnd_model_alloc((count) * sizeof(type), &m->bytes, m->budget);    \
  if ((count) && !m->field)                                                    \
  return false
    ALLOC(node, m->nodes, DndNode);
    ALLOC(mesh, m->meshes, DndMesh);
    ALLOC(material, m->materials, DndMaterial);
    ALLOC(texture, m->textures, DndTexture);
    ALLOC(skin, m->skins, DndSkin);
    ALLOC(clip, m->clips, DndClip);
#undef ALLOC
  }
  for (unsigned i = 0; i < m->nodes; i++) {
    DndNode *n = &m->node[i];
    n->parent = (int)number(&r[0]);
    name(&r[0], n->name);
    floats(&r[0], n->rest.t, 3);
    floats(&r[0], n->rest.q, 4);
    floats(&r[0], n->rest.s, 3);
    if (n->parent < -1 || n->parent >= (int)m->nodes || n->parent == (int)i)
      return false;
    float q = 0;
    for (int j = 0; j < 4; j++)
      q += n->rest.q[j] * n->rest.q[j];
    if (q < 0.99f || q > 1.01f)
      return false;
    for (int j = 0; j < 3; j++)
      if (fabsf(n->rest.s[j]) < 1e-6f)
        return false;
  }
  for (unsigned i = 0; i < m->nodes; i++) {
    int n = (int)i;
    unsigned steps = 0;
    while (n >= 0) {
      if (++steps > 128)
        return false;
      n = m->node[n].parent;
    }
  }
  for (unsigned i = 0; i < m->materials; i++) {
    DndMaterial *mat = &m->material[i];
    floats(&r[2], mat->color, 4);
    mat->texture = (int)number(&r[2]);
    mat->mode = (int)number(&r[2]);
    mat->cutoff = scalar(&r[2]);
    mat->two = (int)number(&r[2]);
    mat->secondary = (int)number(&r[2]);
    mat->combiner = (int)number(&r[2]);
    if(mat->secondary < -1 || mat->secondary >= (int)m->textures ||
       mat->combiner<0 || mat->combiner>2 ||
       ((mat->combiner==0)!=(mat->secondary==-1)))return false;
    if (mat->texture < -1 || mat->texture >= (int)m->textures ||
        mat->mode < 0 || (mat->mode & ~0x7ff) ||
        ((mat->mode & 0x7e0) && !(mat->mode & 16)) ||
        ((mat->mode & 16) && (!(mat->mode & 4) || (mat->mode & 8))) ||
        ((mat->mode & 8) && !(mat->mode & 4)) ||
        ((mat->mode & 4) && (mat->mode & 1)) ||
        mat->two < 0 || mat->two > 1 ||
        mat->cutoff < 0 || mat->cutoff > 1)
      return false;
    for (int j = 0; j < 4; j++)
      if (mat->color[j] < 0 || mat->color[j] > 1)
        return false;
  }
  unsigned texture_payload_bytes = 0;
  for (unsigned i = 0; i < m->textures; i++) {
    DndTexture *t = &m->texture[i];
    t->width = number(&r[3]);
    t->height = number(&r[3]);
    t->levels = number(&r[3]);
    t->wrap_s = (int)number(&r[3]);
    t->wrap_t = (int)number(&r[3]);
    /* DNMD sampler word: legacy 0/1 = RGBA8, 0x0e00/01 = GX CMPR. */
    unsigned sampler = number(&r[3]);
    if ((sampler & ~1u) != 0 && (sampler & ~1u) != 0x0e00u)
      return false;
    t->linear = sampler & 1u;
    t->format = sampler > 1 ? 14 : 6;
    t->size = number(&r[3]);
    if (t->width < 4 || t->height < 4 || t->width > 1024 || t->height > 1024 ||
        (((t->width & (t->width - 1)) || (t->height & (t->height - 1)))&&
         !(m->authored_count&&t->levels==1&&!(t->width&3)&&!(t->height&3))) ||
        t->levels < 1 || t->levels > 9 || t->wrap_s < 0 || t->wrap_s > 2 ||
        t->wrap_t < 0 || t->wrap_t > 2)
      return false;
    unsigned size = 0;
    for (unsigned j = 0; j < t->levels; j++) {
      unsigned w = t->width >> j, h = t->height >> j;
      if (w < 4 || h < 4)
        return false;
      size += t->format == 14 ? ((w + 7) / 8) * ((h + 7) / 8) * 32
                              : w * h * 4;
    }
    if (size != t->size)
      return false;
    const unsigned char *data = take(&r[3], size);
    if (!r[3].ok)
      return false;
    t->package_offset = (unsigned)(data - package);
    t->compact_offset = t->package_offset - texture_payload_bytes;
    texture_payload_bytes += size;
    if (!texture_acquire(m, t, data))
      return false;
  }
  for (unsigned i = 0; i < m->skins; i++) {
    DndSkin *sk = &m->skin[i];
    sk->count = (int)number(&r[4]);
    if (sk->count < 1 || sk->count > 256)
      return false;
    sk->data = r[4].p;
    for (int j = 0; j < sk->count; j++) {
      unsigned node = number(&r[4]);
      if (node >= m->nodes)
        return false;
      float matrix[16];
      floats(&r[4], matrix, 16);
    }
  }
  for (unsigned i = 0; i < m->meshes; i++) {
    DndMesh *mesh = &m->mesh[i];
    mesh->node = (int)number(&r[1]);
    mesh->skin = (int)number(&r[1]);
    mesh->material = (int)number(&r[1]);
    mesh->vertices = number(&r[1]);
    mesh->indices = number(&r[1]);
    float bounds[6];
    floats(&r[1], bounds, 6);
    for (unsigned c = 0; c < 3; c++) {
      if (bounds[c] > bounds[c + 3]) return false;
      mesh->center[c] = bounds[c] * .5f + bounds[c + 3] * .5f;
    }
    if (mesh->node < 0 || mesh->node >= (int)m->nodes || mesh->skin < -1 ||
        mesh->skin >= (int)m->skins || mesh->material < 0 ||
        mesh->material >= (int)m->materials || !mesh->vertices ||
        mesh->vertices > 1000000 || !mesh->indices || mesh->indices > 3000000 ||
        mesh->indices % 3)
      return false;
    unsigned stride = number(&r[1]);
    if (stride!=80 && !((stride==16 || stride==24) && mesh->skin<0) &&
        !(stride==32 && mesh->skin>=0)) return false;
    mesh->stride = (unsigned char)stride;
    mesh->small_indices = mesh->vertices<=65536;
    take(&r[1], (32-((unsigned)(r[1].p-geometry)&31))&31);
    mesh->data = take(&r[1], stride*mesh->vertices);
    mesh->index = take(&r[1], (mesh->small_indices?2:4)*mesh->indices);
    if (!r[1].ok) return false;
    mesh->uniform_color = mesh->unit_normals = true;
    for (unsigned v = 0; v < mesh->vertices; v++) {
      const unsigned char *p = dnd_mesh_vertex(mesh,v);
      float attributes[6];
      dnd_mesh_pose(mesh,p,attributes);
      for(int c=0;c<6;c++) if(!isfinite(attributes[c])) return false;
      for(int c=0;c<2;c++) if(!isfinite(dnd_mesh_uv(mesh,p,c))) return false;
      if ((stride==24 || stride==32) &&
          (p[12]==128 || p[13]==128 || p[14]==128)) return false;
      float normal_length=attributes[3]*attributes[3]+attributes[4]*attributes[4]+attributes[5]*attributes[5];
      /* Zero normals produce ambient-only lighting in both paths. Several
       * exporters use them on degenerate faces; do not reject an otherwise
       * eligible whole mesh for those vertices. */
      bool zero_normal=attributes[3]==0&&attributes[4]==0&&attributes[5]==0;
      /* snorm8 component rounding can change squared unit length by
       * up to 2*sqrt(3)/254 + 3/254^2. Keep the float tolerance strict. */
      float tolerance = (stride==24 || stride==32) ? .0137f : .0001f;
      if(!zero_normal&&fabsf(normal_length-1)>tolerance)mesh->unit_normals=false;
      for(int c=0;c<4;c++){
        float color=dnd_mesh_color(mesh,p,c);
        if(!isfinite(color))return false;
        if(v==0)mesh->color[c]=color;
        if(color!=mesh->color[c]||color<0||color>1)mesh->uniform_color=false;
      }
      if (stride==16 || stride==24) continue;
      if (stride==32 && p[28]+p[29]+p[30]+p[31]!=255) return false;
      float sum = 0;
      for (int j = 0; j < 4; j++) {
        float weight=dnd_mesh_weight(mesh,p,j);
        if (!isfinite(weight) || weight < 0 ||
            (mesh->skin >= 0 && dnd_mesh_joint(mesh,p,j) >= (unsigned)m->skin[mesh->skin].count))
          return false;
        sum += weight;
      }
      if (mesh->skin >= 0 && (sum < 0.99f || sum > 1.01f))
        return false;
    }
    for (unsigned j = 0; j < mesh->indices; j++)
      if (dnd_mesh_index(mesh,j) >= mesh->vertices)
        return false;
  }
  for (unsigned i = 0; i < m->clips; i++) {
    DndClip *clip = &m->clip[i];
    name(&r[5], clip->name);
    clip->duration = scalar(&r[5]);
    clip->size = number(&r[5]);
    if (clip->duration < 0 || clip->size < 4)
      return false;
    for (unsigned j = 0; j < i; j++)
      if (!strcmp(clip->name, m->clip[j].name))
        return false;
    clip->tracks = take(&r[5], clip->size);
    if (!r[5].ok)
      return false;
    Reader tr = {clip->tracks, clip->tracks + clip->size, true};
    unsigned count = number(&tr);
    if (!count || count > m->nodes * 3)
      return false;
    unsigned char seen[1024 * 3] = {0};
    for (unsigned j = 0; j < count; j++) {
      unsigned node = number(&tr), prop = number(&tr), mode = number(&tr),
               keys = number(&tr);
      if (node >= m->nodes || prop > 2 || mode > 2 || !keys || keys > 1000000 ||
          seen[node * 3 + prop])
        return false;
      seen[node * 3 + prop] = 1;
      unsigned width = prop == 1 ? 4 : 3;
      float prev = -1;
      for (unsigned k = 0; k < keys; k++) {
        float time = scalar(&tr);
        if (time < 0 || time <= prev || time > clip->duration)
          return false;
        prev = time;
        for (unsigned v = 0; v < width * (mode == 2 ? 3 : 1); v++)
          (void)scalar(&tr);
      }
    }
    if (!tr.ok || tr.p != tr.end)
      return false;
  }
  for (int i = 0; i < 6; i++)
    if (!r[i].ok || r[i].p != r[i].end)
      return false;
#ifdef DND_GAMECUBE_STORAGE
  /* GX indexed arrays read RAM, not the CPU's dirty data cache. Publication
   * and ARAM restore both pass here, outside any active render pass. */
  DCFlushRange(package,m->length);
#endif
  return true;
}
/* Texture pixels have independent, shared ownership. Keep the remaining DNMD
 * bytes compact while exposing the exact original snapshot to save/ARAM code.
 * Offsets below always describe the immutable, unmodified source package. */
static unsigned model_compact_length(const DndModel *m) {
  if (!m->textures) return m->length;
  const DndTexture *t=&m->texture[m->textures-1];
  return m->length-(t->package_offset+t->size-t->compact_offset);
}
static unsigned model_compact_offset(const DndModel *m,unsigned offset) {
  unsigned lo=0,hi=m->textures;
  while(lo<hi) {
    unsigned mid=lo+(hi-lo)/2;
    const DndTexture *t=&m->texture[mid];
    if(t->package_offset+t->size<=offset)lo=mid+1;else hi=mid;
  }
  if(!lo)return offset;
  const DndTexture *t=&m->texture[lo-1];
  return offset-(t->package_offset+t->size-t->compact_offset);
}
static unsigned model_original_offset(const DndModel *m,unsigned offset) {
  unsigned lo=0,hi=m->textures;
  while(lo<hi) {
    unsigned mid=lo+(hi-lo)/2;
    if(m->texture[mid].compact_offset<=offset)lo=mid+1;else hi=mid;
  }
  if(!lo)return offset;
  const DndTexture *t=&m->texture[lo-1];
  return offset+t->package_offset+t->size-t->compact_offset;
}
static void model_snapshot_read(const DndModel *m,unsigned offset,void *output,
                                 unsigned count) {
  unsigned char *destination=output;
  if(!m->package_compact) {
    memcpy(destination,m->package+offset,count);return;
  }
  unsigned lo=0,hi=m->textures;
  while(lo<hi) {
    unsigned mid=lo+(hi-lo)/2;
    if(m->texture[mid].package_offset+m->texture[mid].size<=offset)lo=mid+1;
    else hi=mid;
  }
  unsigned removed=lo?m->texture[lo-1].package_offset+m->texture[lo-1].size-
                           m->texture[lo-1].compact_offset:0;
  for(unsigned i=lo;count&&i<m->textures;i++) {
    const DndTexture *t=&m->texture[i];
    if(offset<t->package_offset) {
      unsigned bytes=t->package_offset-offset;if(bytes>count)bytes=count;
      memcpy(destination,m->package+offset-removed,bytes);
      destination+=bytes;offset+=bytes;count-=bytes;
    }
    if(count&&offset<t->package_offset+t->size) {
      unsigned bytes=t->package_offset+t->size-offset;if(bytes>count)bytes=count;
      memcpy(destination,(const unsigned char *)t->data+offset-t->package_offset,bytes);
      destination+=bytes;offset+=bytes;count-=bytes;
    }
    removed+=t->size;
  }
  if(count)memcpy(destination,m->package+offset-removed,count);
}
static unsigned char *model_compact_allocate(DndModel *m) {
#if defined(DND_MODEL_PACKAGE_COMPACTION) && DND_MODEL_PACKAGE_COMPACTION
  unsigned length=model_compact_length(m);
  /* Admission counts both copies against the model's native budget. That
   * budget cannot see caller-owned buffers or other live resources, so only
   * opt-in builds may create the second package. Tiny textures never repay it. */
  return m->length-length>=4096?dnd_model_alloc_uninitialized(length,&m->bytes,m->budget):NULL;
#else
  (void)m;
  return NULL;
#endif
}
static const unsigned char *model_compact_pointer(const DndModel *m,
                  const unsigned char *pointer,const unsigned char *source,
                  unsigned char *destination) {
  return destination+model_compact_offset(m,(unsigned)(pointer-source));
}
static void model_compact_commit(DndModel *m,unsigned char **source,
                                  unsigned char *destination) {
  dnd_model_free(*source,&m->bytes);*source=destination;m->package_compact=true;
}
static void model_compact_package(DndModel *m,unsigned char **source) {
  unsigned char *destination=model_compact_allocate(m);
  if(!destination)return;
  unsigned offset=0,removed=0;
  for(unsigned i=0;i<m->textures;i++) {
    DndTexture *t=&m->texture[i];
    unsigned bytes=t->package_offset-offset;
    memcpy(destination+offset-removed,*source+offset,bytes);
    offset=t->package_offset+t->size;removed+=t->size;
  }
  memcpy(destination+offset-removed,*source+offset,m->length-offset);
  for(unsigned i=0;i<m->meshes;i++) {
    DndMesh *mesh=&m->mesh[i];
    mesh->data=model_compact_pointer(m,mesh->data,*source,destination);
    mesh->index=model_compact_pointer(m,mesh->index,*source,destination);
  }
  for(unsigned i=0;i<m->skins;i++)
    m->skin[i].data=model_compact_pointer(m,m->skin[i].data,*source,destination);
  for(unsigned i=0;i<m->clips;i++)
    m->clip[i].tracks=model_compact_pointer(m,m->clip[i].tracks,*source,destination);
#ifdef DND_GAMECUBE_STORAGE
  DCFlushRange(destination,model_compact_length(m));
#endif
  model_compact_commit(m,source,destination);
}
/* Create a resident model from caller-owned memory (validated, copied first).
 * Also used by the direct console OBJ importer. */
int dnd_model_begin_authored_data(const unsigned char *data,unsigned length,int budget,
                                 const DndAuthoredMaterial *materials,unsigned count) {
  if (!data || length < 160 || length > DND_MODEL_LIMIT ||
      budget < 1024 || budget > (int)DND_MODEL_LIMIT ||
      next_token == INT_MAX || count>4097 || (count&&!materials))
    return 0;
  int slot = -1;
  for (int i = 0; i < DND_MODEL_SLOTS; i++)
    if (!dnd_models[i]) {slot = i; break;}
  if (slot < 0) return 0;
  DndModel *m = calloc(1, sizeof(*m));
  if (!m) return 0;
  m->token = next_token++;
  m->refs = 1;
  m->budget = (unsigned)budget;
  m->bytes = sizeof(*m);
  m->length = length;
  m->package = dnd_model_alloc(length, &m->bytes, m->budget);
  if (!m->package) {free(m); return 0;}
  memcpy(m->package, data, length);
  dnd_models[slot] = m;
  if(count) {
    m->authored=dnd_model_alloc(count*sizeof(*materials),&m->bytes,m->budget);
    if(!m->authored){dnd_model_dispose(m->token);return 0;}
    memcpy(m->authored,materials,count*sizeof(*materials));m->authored_count=count;
  }
  if (!validate(m, m->package, false)) {
    dnd_model_dispose(m->token);
    return 0;
  }
  m->hash = dnd_model_hash(m->package, m->length);
  model_compact_package(m,&m->package);
  m->ready = true;
  return m->token;
}
int dnd_model_begin_data(const unsigned char *data,unsigned length,int budget) {
  return dnd_model_begin_authored_data(data,length,budget,NULL,0);
}
int dnd_model_begin_bytes(DndArray *data, int budget) {
  if (!data || data->element_size != 1 || data->elements_are_references)
    return 0;
  return dnd_model_begin_data(data->data, data->length, budget);
}
#ifdef DND_FEATURE_MODEL_FILES
int dnd_model_begin(DndString *path, int budget) {
  if (budget < 1024 || budget > (int)DND_MODEL_LIMIT || next_token == INT_MAX)
    return 0;
  int slot = -1;
  for (int i = 0; i < DND_MODEL_SLOTS; i++)
    if (!dnd_models[i]) {
      slot = i;
      break;
    }
  if (slot < 0)
    return 0;
  int file = dnd_fs_open(path, 3, 1, 1);
  if (!file)
    return 0;
  int64_t length = dnd_fs_length_native(file);
  if (length < 160 || length > DND_MODEL_LIMIT || length > budget) {
    dnd_fs_close(file);
    return 0;
  }
  DndModel *m = calloc(1, sizeof(*m));
  if (!m) {
    dnd_fs_close(file);
    return 0;
  }
  m->token = next_token++;
  m->refs = 1;
  m->file = file;
  m->budget = (unsigned)budget;
  m->bytes = sizeof(*m);
  m->length = (unsigned)length;
  m->package = dnd_model_alloc(m->length, &m->bytes, m->budget);
  if (!m->package) {
    free(m);
    dnd_fs_close(file);
    return 0;
  }
  dnd_models[slot] = m;
  return m->token;
}
int dnd_model_step(int token) {
  DndModel *m = dnd_model_find(token, false);
  if (!m || m->ready || !m->file)
    return -1;
  unsigned n = m->length - m->position;
  if (n > 4096)
    n = 4096;
  int got = dnd_fs_read_native(m->file, m->package + m->position, (int)n);
  if (got <= 0)
    return -1;
  m->position += (unsigned)got;
  if (m->position < m->length)
    return 0;
  int file = m->file;
  m->file = 0;
  dnd_fs_close(file);
  if (!validate(m, m->package, false))
    return -1;
  m->hash = dnd_model_hash(m->package, m->length);
  model_compact_package(m,&m->package);
  m->ready = true;
  return 1;
}
#endif
/* TNT1 is the last 128 bytes after section six, optionally preceded by
 * a 96-byte ATEY record. Locate it in the resident package, including after
 * compaction. Missing or invalid optional data always means Original only. */
static const unsigned char *model_tints(const DndModel *m) {
  if (!m->ready || !m->package || m->length < 288 || m->authored) return NULL;
  const unsigned char *p=m->package;
  unsigned off=dnd_model_u32(p+100), size=dnd_model_u32(p+104);
  if(off>m->length || size>m->length-off) return NULL;
  unsigned end=(off+size+31u)&~31u;
  if(end>m->length || (m->length-end!=128 && m->length-end!=224))return NULL;
  unsigned start=m->length-128;
  p+=m->package_compact?model_compact_offset(m,start):start;
  if(dnd_model_u32(p)!=0x544e5431u || dnd_model_hash(p,124)!=dnd_model_u32(p+124))return NULL;
  for(unsigned i=4;i<116;i+=16){
    unsigned color=dnd_model_u32(p+i);
    bool pad=false;
    if((color && (!(color&255) || !p[i+4])))return NULL;
    for(unsigned j=i+4;j<i+16;j++){
      if(!p[j])pad=true;
      else if(!color || pad || p[j]<32 || p[j]>126)return NULL;
    }
  }
  for(unsigned i=116;i<124;i++)if(p[i])return NULL;
  return p;
}

int dnd_model_tint(int token,int slot) {
  DndInstance *in=dnd_instance_find(token);
  if(!in || !in->model->ready || dnd_device_active() || dnd_model_frame_active ||
     slot<0 || slot>7)return -1;
  if(!slot){in->tint_rgba=0;return 0;}
  const unsigned char *p=model_tints(in->model);
  if(!p || !p[7+16*(slot-1)])return -1;
  in->tint_rgba=dnd_model_u32(p+4+16*(slot-1));
  return 0;
}

#include "dnd_rigid_skin.inc"

int dnd_model_stat(int token, int kind) {
  DndModel *m = dnd_model_find(token, false);
  if (!m)
    return -1;
  switch (kind) {
  case 0:
    return m->ready ? 1 : 0;
  case 1:
    return (int)m->bytes;
  case 2:
    return (int)m->length;
  case 3:
    return (int)m->clips;
  case 4:
    return (int)m->nodes;
  case 5:
    return (int)m->materials;
  case 6:
    return (int)texture_cache_bytes;
  case 7:
    return (int)m->meshes;
  case 8:
    return !m->residency_disabled && m->length>=160;
  case 10: return m->rigid ? (int)m->rigid->joints : 0;
  case 11: return m->rigid ? (int)m->rigid->copies : 0;
  case 9: {
    const unsigned char *p=model_tints(m);
    int mask=1;
    if(p)for(int i=1;i<=7;i++)if(p[7+16*(i-1)])mask|=1<<i;
    return mask;
  }
  default:
    return -1;
  }
}
DndString *dnd_model_name(DndManagedHeap *heap, int token, int clip, int node) {
  DndModel *m = dnd_model_find(token, false);
  if (!m)
    return NULL;
  if (node >= 0 && (unsigned)node < m->nodes)
    return dnd_string_from_utf8(heap, m->node[node].name);
  if (clip >= 0 && (unsigned)clip < m->clips)
    return dnd_string_from_utf8(heap, m->clip[clip].name);
  return NULL;
}
float dnd_model_duration(int token, int clip) {
  DndModel *m = dnd_model_find(token, false);
  return m && clip >= 0 && (unsigned)clip < m->clips ? m->clip[clip].duration
                                                     : -1;
}
int dnd_model_copy(int token, int offset, DndArray *array, int count,
                   int write) {
  DndModel *m = dnd_model_find(token, false);
  if (!m || m->residency || !array || array->element_size != 1 ||
      array->elements_are_references || offset < 0 || count < 0 ||
      (unsigned)count > array->length || (unsigned)offset > m->length ||
      (unsigned)count > m->length - (unsigned)offset)
    return -1;
  unsigned char *p = write ? m->staged : m->package;
  if (!p || (!write && !m->ready))
    return -1;
  if(write)memcpy(p+offset,array->data,(unsigned)count);
  else model_snapshot_read(m,(unsigned)offset,array->data,(unsigned)count);
  return 0;
}
int dnd_model_unload(int token) {
  DndModel *m = dnd_model_find(token, false);
  if (!m || m->residency || !m->ready || m->restoring || dnd_device_active())
    return -1;
  for (int i = 0; i < DND_INSTANCE_SLOTS; i++)
    if (dnd_instances[i] && dnd_instances[i]->model == m)
      dnd_model_drop_vertices(dnd_instances[i]);
  drop_textures(m);
  dnd_model_free(m->package, &m->bytes);
  m->package = NULL;
  m->package_compact = false;
  m->ready = false;
  return 0;
}
int dnd_model_restore_begin(int token) {
  DndModel *m = dnd_model_find(token, false);
  if (!m || m->residency || m->residency_offsets || m->ready || m->restoring || m->file)
    return -1;
  m->staged = dnd_model_alloc(m->length, &m->bytes, m->budget);
  if (!m->staged)
    return -1;
  m->restoring = true;
  return 0;
}
int dnd_model_restore_end(int token, int commit) {
  DndModel *m = dnd_model_find(token, false);
  if (!m || m->residency || !m->restoring)
    return -1;
  int result = 0;
  if (commit) {
    if (dnd_model_hash(m->staged, m->length) != m->hash ||
        !validate(m, m->staged, true)) {
      drop_textures(m);
      result = -1;
    } else {
      model_compact_package(m,&m->staged);
      m->package = m->staged;
      m->staged = NULL;
      m->ready = true;
    }
  }
  dnd_model_free(m->staged, &m->bytes);
  m->staged = NULL;
  m->restoring = false;
  if (m->ready) {
    for (int i = 0; i < DND_INSTANCE_SLOTS; i++)
      if (dnd_instances[i] && dnd_instances[i]->model == m &&
          dnd_model_evaluate(dnd_instances[i]) < 0) {
        (void)dnd_model_unload(token);
        result = -1;
        break;
      }
  }
  return result;
}
int dnd_model_live_handles(void) {
  int n = 0;
  for (int i = 0; i < DND_MODEL_SLOTS; i++)
    if (dnd_models[i])
      n++;
  for (int i = 0; i < DND_INSTANCE_SLOTS; i++)
    if (dnd_instances[i])
      n++;
  return n;
}
#ifdef DND_FEATURE_MODEL_RESIDENCY
#include "model_residency.inc"
#endif
