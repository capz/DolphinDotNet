#ifndef DND_PLATFORM_FONT_H
#define DND_PLATFORM_FONT_H
#include <stddef.h>
#include <stdint.h>
#define DND_PLATFORM_FIRST 32
#define DND_PLATFORM_GLYPHS 95
#define DND_PLATFORM_METADATA (8 + DND_PLATFORM_GLYPHS * 5)
#define DND_PLATFORM_CELL 32
#define DND_PLATFORM_COLUMNS 16
#define DND_PLATFORM_WIDTH (DND_PLATFORM_COLUMNS * DND_PLATFORM_CELL)
#define DND_PLATFORM_HEIGHT (((DND_PLATFORM_GLYPHS + DND_PLATFORM_COLUMNS - 1) / DND_PLATFORM_COLUMNS) * DND_PLATFORM_CELL)
#define DND_PLATFORM_BYTES (DND_PLATFORM_WIDTH * DND_PLATFORM_HEIGHT)
/* GX IA4 stores a white intensity nibble and the original four bits of
 * coverage in each texel, in row-major 8x4 tiles. */
static inline size_t dnd_platform_font_offset(int x,int y)
{
    return ((size_t)(y/4)*(DND_PLATFORM_WIDTH/8)+x/8)*32+(y%4)*8+x%8;
}
int dnd_platform_font_build(uint8_t *atlas,size_t bytes,int32_t *metadata,size_t count);
int dnd_platform_font_cache_bytes(void);
void dnd_platform_font_shutdown(void);
#endif
