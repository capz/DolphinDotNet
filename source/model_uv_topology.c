#include "dnd_model_uv_topology.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define VERTEX_BYTES 80
#define UV_OFFSET 24

typedef struct {
    uint32_t key[10];
    unsigned triangle, a, b;
} UvEdge;

static uint32_t read_u32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static unsigned root(unsigned *parent, unsigned n)
{
    while (parent[n] != n) {
        parent[n] = parent[parent[n]];
        n = parent[n];
    }
    return n;
}

static int compare_edges(const void *a, const void *b)
{
    return memcmp(((const UvEdge *)a)->key, ((const UvEdge *)b)->key, sizeof(((const UvEdge *)a)->key));
}

static void vertex_key(const unsigned char *vertex, unsigned stride, uint32_t key[5])
{
    for (unsigned i = 0; i < 5; i++) {
        if (stride == 16 || (stride != 80 && i >= 3)) {
            unsigned off = i < 3 ? 2*i : (stride == 16 ? 8 : 16) + 2*(i-3);
            key[i] = (unsigned)vertex[off]*256 + vertex[off+1];
            continue;
        }
        uint32_t bits = read_u32(vertex + (i < 3 ? i * 4 : UV_OFFSET + (i - 3) * 4));
        key[i] = (bits & UINT32_C(0x7fffffff)) ? bits : 0;
    }
}

void dnd_model_uv_free(DndModelUvTopology *topology)
{
    free(topology->island);
    free(topology->edge);
    memset(topology, 0, sizeof(*topology));
}

int dnd_model_uv_build(const unsigned char *vertices, unsigned vertex_count,
                       const unsigned char *indices, unsigned index_count,
                       DndModelUvTopology *out)
{
    return dnd_model_uv_build_layout(vertices,vertex_count,80,indices,index_count,4,out);
}

int dnd_model_uv_build_layout(const unsigned char *vertices, unsigned vertex_count, unsigned stride,
                              const unsigned char *indices, unsigned index_count, unsigned index_bytes,
                              DndModelUvTopology *out)
{
    if ((stride!=16 && stride!=24 && stride!=32 && stride!=80) ||
        (index_bytes!=2 && index_bytes!=4)) return -1;
    if (!vertices || !indices || !out || !vertex_count || vertex_count > UINT32_MAX / VERTEX_BYTES ||
        index_count % 3 || index_count > DND_MODEL_UV_MAX_INDICES)
        return -1;

    memset(out, 0, sizeof(*out));
    if (!index_count) return 0;
    unsigned triangles = index_count / 3;
    UvEdge *edges = malloc(index_count * sizeof(*edges));
    unsigned *parent = malloc(triangles * sizeof(*parent));
    out->island = malloc(triangles * sizeof(*out->island));
    out->edge = malloc(index_count * 2 * sizeof(*out->edge));
    if (!edges || !parent || !out->island || !out->edge) goto fail;

    for (unsigned t = 0; t < triangles; t++) {
        unsigned vertex[3];
        parent[t] = t;
        for (unsigned j = 0; j < 3; j++) {
            const unsigned char *p = indices + (t * 3 + j) * index_bytes;
            vertex[j] = index_bytes == 2 ? (unsigned)p[0]*256+p[1] : read_u32(p);
            if (vertex[j] >= vertex_count) goto fail;
        }
        for (unsigned j = 0; j < 3; j++) {
            UvEdge *edge = &edges[t * 3 + j];
            edge->triangle = t;
            edge->a = vertex[j];
            edge->b = vertex[(j + 1) % 3];
            uint32_t a[5], b[5];
            vertex_key(vertices + edge->a * stride, stride, a);
            vertex_key(vertices + edge->b * stride, stride, b);
            int reverse = memcmp(a, b, sizeof(a)) > 0;
            memcpy(edge->key, reverse ? b : a, sizeof(a));
            memcpy(edge->key + 5, reverse ? a : b, sizeof(a));
        }
    }

    qsort(edges, index_count, sizeof(*edges), compare_edges);
    for (unsigned i = 0; i < index_count;) {
        unsigned end = i + 1;
        while (end < index_count && !compare_edges(&edges[i], &edges[end])) end++;
        if (end - i == 1) {
            out->edge[out->edges * 2] = edges[i].a;
            out->edge[out->edges * 2 + 1] = edges[i].b;
            out->edges++;
        } else {
            for (unsigned j = i + 1; j < end; j++) {
                unsigned a = root(parent, edges[i].triangle), b = root(parent, edges[j].triangle);
                if (a != b) parent[a > b ? a : b] = a > b ? b : a;
            }
        }
        i = end;
    }
    out->triangles = triangles;
    for (unsigned t = 0; t < triangles; t++) {
        out->island[t] = root(parent, t);
        if (out->island[t] == t) out->islands++;
    }
    free(edges);
    free(parent);
    return 0;

fail:
    free(edges);
    free(parent);
    dnd_model_uv_free(out);
    return -1;
}
