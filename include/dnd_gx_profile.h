#ifndef DND_GX_PROFILE_H
#define DND_GX_PROFILE_H
/* Benchmark-only exclusive use of GX counters. Call outside the draw loop,
 * after GX initialization. Sample after each existing presentation fence so
 * 32-bit clocks cannot wrap over a long capture. Zero clocks means unavailable. */
#include <gccore.h>
typedef struct { u32 clocks, events; } DndGxCounters;
static inline void dnd_gx_counters_begin(u32 event) {
    GX_DrawDone();
    GX_SetGPMetric(GX_PERF0_CLOCKS, event);
    GX_DrawDone();
    GX_ClearGPMetric();
}
static inline DndGxCounters dnd_gx_counters_sample(void) {
    DndGxCounters value;
    GX_ReadGPMetric(&value.clocks, &value.events);
    GX_ClearGPMetric();
    return value;
}
static inline void dnd_gx_counters_end(void) {
    GX_DrawDone();
    GX_SetGPMetric(GX_PERF0_NONE, GX_PERF1_NONE);
}
#endif
