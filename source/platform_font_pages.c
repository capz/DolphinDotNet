#include "dnd_platform_font_pages.h"
#include <stdlib.h>
#include <string.h>

#define CELL DND_PLATFORM_CELL
#define ATLAS_COLUMNS DND_PLATFORM_COLUMNS
#define PAGE_COLUMNS (DND_PLATFORM_PAGE_SIZE / CELL)

struct DndPlatformFontPages {
    uint8_t atlas[DND_PLATFORM_BYTES];
    int32_t metadata[DND_PLATFORM_METADATA];
};

static void trim_glyph(DndPlatformFontPages *pages, int glyph)
{
    int width = pages->metadata[0], height = pages->metadata[1];
    int sx = glyph % ATLAS_COLUMNS * CELL, sy = glyph / ATLAS_COLUMNS * CELL;
    int left = width, top = height, right = -1, bottom = -1;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            if (!(pages->atlas[dnd_platform_font_offset(sx+x,sy+y)] >> 4)) continue;
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
        }
    }
    int32_t *bounds = pages->metadata + 8 + glyph * 5;
    if (right < 0) {
        memset(bounds, 0, 4 * sizeof(*bounds));
        return;
    }
    if (left > 0) left--;
    if (top > 0) top--;
    if (right + 1 < width) right++;
    if (bottom + 1 < height) bottom++;
    bounds[0] = left;
    bounds[1] = top;
    bounds[2] = right - left + 1;
    bounds[3] = bottom - top + 1;
}

DndPlatformFontPages *dnd_platform_font_pages_open(void)
{
    DndPlatformFontPages *pages = malloc(sizeof(*pages));
    if (!pages) return NULL;
    if (!dnd_platform_font_build(pages->atlas, sizeof(pages->atlas), pages->metadata, DND_PLATFORM_METADATA)) {
        free(pages);
        return NULL;
    }
    for (int glyph = 0; glyph < DND_PLATFORM_GLYPHS; glyph++) trim_glyph(pages, glyph);
    return pages;
}

void dnd_platform_font_pages_close(DndPlatformFontPages *pages)
{
    free(pages);
}

static int read_page(const DndPlatformFontPages *pages, int page,
                           uint8_t *pixels, size_t bytes,
                           int32_t *metadata, size_t count, int compact)
{
    if (!pages || page < 0 || page >= DND_PLATFORM_PAGE_COUNT ||
        !pixels || bytes != (compact ? DND_PLATFORM_PAGE_IA4_BYTES : DND_PLATFORM_PAGE_BYTES) || !metadata || count != DND_PLATFORM_METADATA)
        return 0;

    memset(pixels, 0, bytes);
    memcpy(metadata, pages->metadata, sizeof(pages->metadata));
    for (int cell = 0; cell < DND_PLATFORM_GLYPHS_PER_PAGE; cell++) {
        int glyph = page * DND_PLATFORM_GLYPHS_PER_PAGE + cell;
        if (glyph >= DND_PLATFORM_GLYPHS) break;
        int sx = glyph % ATLAS_COLUMNS * CELL, sy = glyph / ATLAS_COLUMNS * CELL;
        int dx = cell % PAGE_COLUMNS * CELL, dy = cell / PAGE_COLUMNS * CELL;
        if (compact) {
            /* A 32x4 strip occupies four consecutive tiles in either atlas. */
            for (int row = 0; row < CELL; row += 4) {
                size_t at = (dy + row) * DND_PLATFORM_PAGE_SIZE + dx * 4;
                memcpy(pixels + at, pages->atlas + dnd_platform_font_offset(sx,sy+row), CELL * 4);
            }
            continue;
        }
        /* Preserve the page API's GX IA8 (4x4) layout, including white edges. */
        for (int row = 0; row < CELL; row++) for (int col = 0; col < CELL; col++) {
            unsigned alpha = pages->atlas[dnd_platform_font_offset(sx+col,sy+row)] >> 4;
            int x = dx + col, y = dy + row;
            size_t at = ((y/4)*(DND_PLATFORM_PAGE_SIZE/4)+x/4)*32 + (y%4*4+x%4)*2;
            pixels[at] = (uint8_t)(alpha * 17);
            pixels[at+1] = 255;
        }
    }
    return 1;
}

int dnd_platform_font_page_read(const DndPlatformFontPages *pages, int page,
                                uint8_t *pixels, size_t bytes,
                                int32_t *metadata, size_t count)
{
    return read_page(pages, page, pixels, bytes, metadata, count, 0);
}

int dnd_platform_font_page_read_ia4(const DndPlatformFontPages *pages, int page,
                                    uint8_t *pixels, size_t bytes,
                                    int32_t *metadata, size_t count)
{
    return read_page(pages, page, pixels, bytes, metadata, count, 1);
}
