#ifndef DND_DRAW_H
#define DND_DRAW_H
int dnd_device_configure_display(int resolution,int scan,int widescreen);
int dnd_device_configure_quality(int resolution,int scan,int widescreen,int aa);
int dnd_device_display_stat(int kind);
int dnd_canvas_layout(int token,float width,float height);
void dnd_draw_backend_2d_projection(float width,float height);
#include "dnd_managed.h"
#include "dnd_effect.h"
#include <stdint.h>
#include <math.h>
#include <stdbool.h>
void dnd_draw_backend_projection(const float *projection,bool ortho);

typedef struct { float x,y,z,nx,ny,nz,u,v; uint32_t color; } DndDrawVertex;
typedef struct { const void *data; uint32_t bytes; int width,height,format; bool linear; int levels; bool sampler_set; int wrap_s,wrap_t,min_filter,mag_filter; float lod_bias; } DndDrawTexture;
typedef struct { uint32_t color; int flags; float cutoff; const DndDrawEffect *effect; const DndDrawTexture *secondary; } DndDrawMaterial;
bool dnd_draw_backend_mesh(const DndDrawVertex *vertices,const uint16_t *indices,int count,uint32_t uniform_color,
                           const DndDrawTexture *texture,const DndDrawMaterial *material,const float *world);
bool dnd_draw_backend_mesh_colors(const DndDrawVertex *vertices,const uint16_t *indices,int count,
                           const DndDrawTexture *texture,const DndDrawMaterial *material,const float *world);
bool dnd_draw_backend_mesh_color_stream(const DndDrawVertex*,const uint16_t*,int,const uint32_t*,const DndDrawTexture*,const DndDrawMaterial*,const float*);
int dnd_mesh_color_view(int token,DndArray *colors);
int dnd_mesh_color_update(int token,DndArray *colors);
int dnd_mesh_prepare_passes(int token);
int dnd_mesh_prepare_instances(int token,int texture_sets,int budget);
enum { DND_MATRIX_SLOTS=10 };
typedef struct {
    const unsigned char *commands;
    int bytes,copies;
    DndArray *const *worlds;
} DndMeshReplay;
bool dnd_draw_backend_instances(const DndDrawVertex*,const uint16_t*,int,uint32_t,bool,
                                const DndDrawTexture*,const DndDrawMaterial*,const DndMeshReplay*);
int dnd_mesh_draw_passes(int token,DndArray *world,DndArray *colors,DndArray *uv,int passes,int tex,int secondary,uint32_t color,int flags,float cutoff,int effect);
bool dnd_draw_backend_mesh_passes(const DndDrawVertex*,uint32_t,const DndDrawTexture*,const DndDrawMaterial*,const float*,const unsigned char*,int,int,const unsigned char*,const float*,int);
void dnd_draw_backend_mesh_changed(void);
void dnd_draw_backend_overlay_shutdown(void);
/* One graphics owner and one active pass: 1=3D, 2=2D, 3=raw, 4=compatibility immediate. */
int dnd_device_begin(float r,float g,float b,float a);
int dnd_device_end(void);
int dnd_device_next_part(void);
int dnd_device_pass_begin(int pass);
int dnd_device_pass_end(int pass);
int dnd_device_pass(void);
bool dnd_device_active(void);
int dnd_device_raw_begin(void);
int dnd_device_raw_end(void);
int dnd_device_viewport(int x,int y,int width,int height);
int dnd_device_scissor(int x,int y,int width,int height);
int dnd_device_width(void);
int dnd_device_height(void);
int dnd_device_wait(void);
/* Conservative frame fence: a frame completes after GX_DrawDone on present. */
int dnd_device_fence_insert(void);
int dnd_device_fence_completed(int fence);

void dnd_device_shutdown(void);
void dnd_immediate_begin(float r,float g,float b,float a);
void dnd_immediate_end(void);
bool dnd_draw_backend_immediate_ready(void);

int dnd_buffer_create(int bytes,int alignment);
uint64_t dnd_buffer_io_begin(int token,int offset,int count);
void dnd_buffer_io_end(int token);
int dnd_buffer_hold(int token);
int dnd_buffer_unhold(int token);
uint64_t dnd_buffer_held_address(int token,int offset,int count);
uint64_t dnd_buffer_address(int token,int offset);
int dnd_buffer_copy(int token,int offset,DndArray *array,int index,int count,int write);
int dnd_buffer_write(int token,int offset,DndArray *a,int index,int count);
int dnd_buffer_read(int token,int offset,DndArray *a,int index,int count);
uint32_t dnd_buffer_crc32(int token,int offset,int count,uint32_t initial);
int dnd_buffer_flush(int token,int offset,int count,int invalidate);
int dnd_draw_release(int token);
int dnd_draw_bytes(int token);
int dnd_draw_live(void);
int dnd_draw_total_bytes(void);
void dnd_draw_collect(void);
void dnd_draw_shutdown(void);
int dnd_texture_replace_rgba(int token,DndArray *rgba,int offset);
int dnd_texture_create_range(int width,int height,DndArray *rgba,int offset,int linear);
int dnd_texture_create(int width,int height,DndArray *rgba,int linear);
int dnd_texture_png(DndArray *png,int linear);
int dnd_texture_png_alpha(DndArray *png,int linear);
int dnd_texture_font_package(DndArray *package,int linear);
int dnd_texture_package(DndArray *package,int linear);
int dnd_texture_platform_font(DndArray *metadata,int linear);
int dnd_texture_sampler(int token,int wrap_s,int wrap_t,int min_filter,int mag_filter,float lod_bias);
int dnd_texture_allocate_native(int width,int height,int format,int linear);
int dnd_texture_update_native(int token,DndArray *payload,int source_offset,int count);
int dnd_texture_update_buffer(int texture_token,int buffer_token,int source_offset,int count);
/* CPU-only staging to a texture allocation that is NOT referenced by in-flight GX
 * commands. No GX call, no GPU wait, safe for the background executor. */
int dnd_texture_stage_array(int texture_token,DndArray *payload,int offset,int count);
int dnd_texture_stage_buffer(int texture_token,int buffer_token,int offset,int count);
/* Application-executor publication: GPU-cache invalidate, no GX_DrawDone. */
int dnd_texture_publish_staged(int texture_token);


int dnd_texture_dimension(int token,int axis);
int dnd_mesh_create_range(DndArray *vertices,int vertex_count,DndArray *indices,int index_count,int format,int dynamic);
int dnd_mesh_create(DndArray *vertices,DndArray *indices,int format,int dynamic);
int dnd_mesh_update(int token,DndArray *vertices,int offset,int count,int format);
int dnd_effect_create(DndArray *package);
int dnd_effect_color(int token,int slot,uint32_t color);
/* Borrowed for this native call only. 0 resolves to NULL; invalid, wrong-kind,
 * stale or pending resources return -2. Never retain across frame collection. */
int dnd_effect_resolve(int token,const DndDrawEffect **result);
int dnd_canvas_effect(int token,int effect);
int dnd_texture_resolve(int token,DndDrawTexture *out);
int dnd_mesh_draw_material(int token,int tex,int secondary,DndArray *world,uint32_t color,int flags,float cutoff,int effect);
int dnd_render_scene(DndArray *settings);
int dnd_render_material(DndArray *settings);
int dnd_render_defaults(DndArray *settings);
void dnd_draw_backend_imported_sampler(void *object,int slot,int levels,int linear,int wrap_s,int wrap_t);
void dnd_draw_backend_options(const float *settings,int scene);
bool dnd_draw_backend_scene_active(void);
void dnd_draw_backend_scene(int lit,const float *view);
void dnd_draw_backend_scene_source(int lit,const float *view,bool register_color);
int dnd_mesh_draw_many(DndArray *meshes,DndArray *worlds,int count,int tex,int secondary,uint32_t color,int flags,float cutoff,int effect);
int dnd_mesh_draw_batch(DndArray *mesh_tokens,int count,int tex,int secondary,DndArray *world,uint32_t color,int flags,float cutoff,int effect);
int dnd_model_draw_material(int token,DndArray *world,int tex,int secondary,uint32_t color,int flags,float cutoff,int effect);
int dnd_mesh_draw_effect(int token,int tex,DndArray *world,uint32_t color,int flags,float cutoff,int effect);
int dnd_mesh_draw(int mesh,int texture,DndArray *world,uint32_t color,int flags,float cutoff);
int dnd_mesh_primitives(DndArray *vertices,int offset,int count,int format,int primitive,DndArray *world,uint32_t color,int flags);
int dnd_canvas_geometry(int token,int mesh,int texture,DndArray *world,uint32_t color);
int dnd_canvas_create(int capacity);
int dnd_canvas_viewport(int token,int x,int y,int width,int height);
int dnd_canvas_sprites(int token,DndArray *textures,DndArray *vertices,DndArray *colors,int count);
int dnd_canvas_begin(int token,int width,int height);
int dnd_canvas_rectangle(int token,float x,float y,float width,float height,uint32_t color);
int dnd_canvas_vertices(int token,int texture,DndArray *vertices,int count,uint32_t color);
int dnd_canvas_flush(int token);
int dnd_canvas_end(int token);
int dnd_canvas_clip(int token,int x,int y,int width,int height);
int dnd_canvas_blend(int token,int blend);
int dnd_canvas_stats(int token,int kind);
int dnd_draw_copy_texture(int texture,int x,int y,int width,int height);
void dnd_draw_set_camera(const float *view,const float *projection);
void dnd_draw_backend_vertices(const DndDrawVertex *vertices,int count,int primitive,const DndDrawTexture *texture,const DndDrawMaterial *material,const float *world);
void dnd_draw_backend_restore(void);
/* Combiner state only: callers retain texture, raster, sampler and draw state. */
void dnd_draw_backend_tev(const DndDrawEffect *effect,bool texture_bound);
void dnd_draw_backend_camera(const float *view,const float *projection);
void dnd_draw_backend_2d(int width,int height);
void dnd_draw_backend_viewport(int x,int y,int width,int height);
void dnd_draw_backend_scissor(int x,int y,int width,int height);
void dnd_draw_backend_copy(const DndDrawTexture *texture,int x,int y,int width,int height);
void dnd_draw_backend_wait(void);
void dnd_draw_backend_invalidate_efb(void);
void dnd_draw_backend_external(void);
void dnd_draw_backend_abort(void);
void dnd_draw_backend_flush(void *data,int bytes,int invalidate);
void dnd_draw_backend_publish_texture(void);
/* Forget GX state after an external/raw/2D pass changes the hardware registers. */
void dnd_draw_backend_invalidate_cache(void);
/* Raw command guard: no executor handoff while a primitive/display list is open. */
int dnd_raw_enter(int kind);
int dnd_raw_leave(int kind);
int dnd_raw_depth(void);
int dnd_device_claim_external(void);
uint64_t dnd_buffer_uncached(int token);
int dnd_native_object_size(int kind);
void dnd_raw_command(int operation,const uint64_t *args,int count);
uint64_t dnd_raw_record(int operation,const uint64_t *args,int count);
#endif
