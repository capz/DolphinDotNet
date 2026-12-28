#ifndef DND_GX_PRELOAD_H
#define DND_GX_PRELOAD_H
#include <gccore.h>
#include <stdbool.h>
#include <stdint.h>

/* The caller owns a reserved, cache/TLUT-disjoint range in one TMEM bank.
 * A successful return is the fence after which the MEM1 source may retire.
 * Recreate the region from backing storage after GX reset, before binding. */
static inline bool dnd_gx_preload_image(GXTexRegion *region, uint32_t address,
                                        uint32_t capacity, const void *source,
                                        uint32_t bytes, unsigned w, unsigned h,
                                        unsigned format) {
    const uint32_t bank = 512u * 1024u;
    if (!region || !source || !bytes || ((uintptr_t)source & 31u) ||
        (address & 31u) || address >= 2u * bank || bytes > capacity ||
        bytes > bank - (address % bank) || w < 4 || h < 4 ||
        w > 1024 || h > 1024 || (w & (w - 1)) || (h & (h - 1)) ||
        (format > GX_TF_RGB5A3 && format != GX_TF_CMPR) ||
        bytes != GX_GetTexBufferSize(w, h, format, GX_FALSE, 0))
        return false;
    GXTexObj object;
    GX_InitTexObj(&object, (void *)source, w, h, format, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexPreloadRegion(region, address, bytes, 0, 0);
    GX_DrawDone();
    DCFlushRange((void *)source, bytes);
    GX_PreloadEntireTexture(&object, region);
    GX_TexModeSync();
    GX_DrawDone();
    return true;
}
#endif
