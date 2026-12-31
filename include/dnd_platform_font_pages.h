#ifndef DND_PLATFORM_FONT_PAGES_H
#define DND_PLATFORM_FONT_PAGES_H
#include "dnd_platform_font.h"

#define DND_PLATFORM_PAGE_SIZE 128
#define DND_PLATFORM_PAGE_IA4_BYTES (DND_PLATFORM_PAGE_SIZE * DND_PLATFORM_PAGE_SIZE)
#define DND_PLATFORM_PAGE_BYTES (DND_PLATFORM_PAGE_SIZE * DND_PLATFORM_PAGE_SIZE * 2)
#define DND_PLATFORM_GLYPHS_PER_PAGE 16
#define DND_PLATFORM_PAGE_COUNT ((DND_PLATFORM_GLYPHS + DND_PLATFORM_GLYPHS_PER_PAGE - 1) / DND_PLATFORM_GLYPHS_PER_PAGE)

typedef struct DndPlatformFontPages DndPlatformFontPages;

/* Build a temporary atlas from the same firmware font as dnd_platform_font_build.
 * Use the graphics/application thread. Close the reader after uploading pages.
 * The shared firmware cache still follows dnd_platform_font_shutdown. */
DndPlatformFontPages *dnd_platform_font_pages_open(void);
void dnd_platform_font_pages_close(DndPlatformFontPages *pages);

/* Copy one GX IA8 page and the full font metadata. Glyph bounds are local to
 * each 32x32 cell, with a transparent texel where available for filtering.
 * Advance widths are unchanged and any unused cell is zero-filled. The
 * supplied buffers are left untouched on failure. */
int dnd_platform_font_page_read(const DndPlatformFontPages *pages, int page,
                           uint8_t *pixels, size_t bytes,
                           int32_t *metadata, size_t count);
/* Same metadata, with the original 8x4 GX IA4 tiles (one byte per texel). */
int dnd_platform_font_page_read_ia4(const DndPlatformFontPages *pages, int page,
                                    uint8_t *pixels, size_t bytes,
                                    int32_t *metadata, size_t count);
#endif
