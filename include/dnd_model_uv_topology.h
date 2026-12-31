#ifndef DND_MODEL_UV_TOPOLOGY_H
#define DND_MODEL_UV_TOPOLOGY_H

#define DND_MODEL_UV_MAX_INDICES 75000u

typedef struct {
    unsigned triangles, islands, edges;
    unsigned *island; /* Lowest triangle index in each triangle's island. */
    unsigned *edge;   /* Two vertex indices for each open or seam edge. */
} DndModelUvTopology;

/* Read one DNDM v3 mesh. Position and UV matches join edges across split
 * normals. Supply complete buffers and an empty output. The vertex count
 * determines index width. Free a successful result before reuse. */
int dnd_model_uv_build(const unsigned char *vertices, unsigned vertex_count, unsigned stride,
                              const unsigned char *indices, unsigned index_count,
                              DndModelUvTopology *out);
void dnd_model_uv_free(DndModelUvTopology *topology);
#endif
