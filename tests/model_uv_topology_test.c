#include "dnd_model_uv_topology.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

static void putfloat(unsigned char *p, float f)
{
    uint32_t bits;
    memcpy(&bits, &f, sizeof(bits));
    put32(p, bits);
}

static void vertex(unsigned char *data, unsigned i, float x, float y, float u, float v)
{
    putfloat(data + i * 80, x);
    putfloat(data + i * 80 + 4, y);
    putfloat(data + i * 80 + 24, u);
    putfloat(data + i * 80 + 28, v);
}

int main(void)
{
    unsigned char data[6 * 80] = {0}, indices[6 * 4];
    unsigned ids[] = {0, 1, 2, 0, 2, 3};
    for (unsigned i = 0; i < 6; i++) put32(indices + i * 4, ids[i]);
    vertex(data, 0, 0, 0, 0, 0);
    vertex(data, 1, 1, 0, 1, 0);
    vertex(data, 2, 1, 1, 1, 1);
    vertex(data, 3, 0, 1, 0, 1);
    DndModelUvTopology topology = {0};
    assert(dnd_model_uv_build(data, 4, indices, 6, &topology) == 0);
    assert(topology.triangles == 2 && topology.islands == 1 && topology.edges == 4);
    assert(topology.island[0] == 0 && topology.island[1] == 0);
    dnd_model_uv_free(&topology);

    unsigned char packed[64]={0},shorts[12]={0};
    for (unsigned i=0;i<4;i++) packed[i*16+1]=(unsigned char)i;
    for (unsigned i=0;i<6;i++) shorts[2*i+1]=(unsigned char)ids[i];
    assert(!dnd_model_uv_build_layout(packed,4,16,shorts,6,2,&topology));
    assert(topology.islands==1 && topology.edges==4);
    dnd_model_uv_free(&topology);
    assert(dnd_model_uv_build_layout(packed,4,12,shorts,6,2,&topology)<0);
    shorts[1]=4;
    assert(dnd_model_uv_build_layout(packed,4,16,shorts,6,2,&topology)<0);

    /* Duplicate endpoints with split normals and signed zero still join. */
    vertex(data, 4, -0.0f, 0, 0, -0.0f);
    vertex(data, 5, 1, 1, 1, 1);
    putfloat(data + 4 * 80 + 12, 1.f);
    put32(indices + 12, 4);
    put32(indices + 16, 5);
    assert(dnd_model_uv_build(data, 6, indices, 6, &topology) == 0);
    assert(topology.islands == 1 && topology.edges == 4);
    dnd_model_uv_free(&topology);

    vertex(data, 4, 0, 0, .25f, 0);
    vertex(data, 5, 1, 1, .75f, 1);
    assert(dnd_model_uv_build(data, 6, indices, 6, &topology) == 0);
    assert(topology.islands == 2 && topology.edges == 6);
    assert(topology.island[0] == 0 && topology.island[1] == 1);
    dnd_model_uv_free(&topology);

    put32(indices, 99);
    assert(dnd_model_uv_build(data, 6, indices, 6, &topology) < 0);
    assert(!topology.edge && !topology.island);
    assert(dnd_model_uv_build(data, 6, indices, 5, &topology) < 0);
    assert(dnd_model_uv_build(data, 6, indices, DND_MODEL_UV_MAX_INDICES + 3, &topology) < 0);
    assert(dnd_model_uv_build(data, 6, indices, 0, &topology) == 0 && !topology.triangles);
    puts("DNMD UV topology: islands, seam edges, normal splits and index bounds passed");
    return 0;
}
