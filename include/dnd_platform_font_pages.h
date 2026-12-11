#ifndef DND_IPL_FONT_PAGES_H
#define DND_IPL_FONT_PAGES_H
#include "dnd_ipl_font.h"

#define DND_IPL_PAGE_SIZE 128
#define DND_IPL_PAGE_BYTES (DND_IPL_PAGE_SIZE * DND_IPL_PAGE_SIZE * 2)
#define DND_IPL_GLYPHS_PER_PAGE 16
#define DND_IPL_PAGE_COUNT ((DND_IPL_GLYPHS + DND_IPL_GLYPHS_PER_PAGE - 1) / DND_IPL_GLYPHS_PER_PAGE)

typedef struct DndIplFontPages DndIplFontPages;

/* Build a temporary atlas from the same firmware font as dnd_ipl_font_build.
 * Use the graphics/application thread. Close the reader after uploading pages.
 * The shared firmware cache still follows dnd_ipl_font_shutdown. */
DndIplFontPages *dnd_ipl_font_pages_open(void);
void dnd_ipl_font_pages_close(DndIplFontPages *pages);

/* Copy one GX IA8 page and the full font metadata. Glyph bounds are local to
 * each 32x32 cell, with a transparent texel where available for filtering.
 * Advance widths are unchanged and any unused cell is zero-filled. The
 * supplied buffers are left untouched on failure. */
int dnd_ipl_font_page_read(const DndIplFontPages *pages, int page,
                           uint8_t *pixels, size_t bytes,
                           int32_t *metadata, size_t count);
#endif
