#ifndef DND_MODEL_UV_TOPOLOGY_H
#define DND_MODEL_UV_TOPOLOGY_H

#define DND_MODEL_UV_MAX_INDICES 75000u

typedef struct {
    unsigned triangles, islands, edges;
    unsigned *island; /* Lowest triangle index in each triangle's island. */
    unsigned *edge;   /* Two vertex indices for each open or seam edge. */
} DndModelUvTopology;

/* Read one indexed DNMD mesh (80-byte vertices, big-endian uint32 indices).
 * Edges with matching positions and UVs join islands, including across split
 * normals. The caller must supply complete buffers for the given counts and
 * an empty output. Returns 0 on success and -1 on invalid input or allocation
 * failure. Free the result before reuse. */
int dnd_model_uv_build(const unsigned char *vertices, unsigned vertex_count,
                       const unsigned char *indices, unsigned index_count,
                       DndModelUvTopology *out);
/* Packed and legacy DNDM layouts. Pass the validated mesh strides in bytes. */
int dnd_model_uv_build_layout(const unsigned char *vertices, unsigned vertex_count, unsigned stride,
                              const unsigned char *indices, unsigned index_count, unsigned index_bytes,
                              DndModelUvTopology *out);
void dnd_model_uv_free(DndModelUvTopology *topology);
#endif
