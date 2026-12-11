#include "dnd_platform_font_pages.h"
#include <stdlib.h>
#include <string.h>

#define CELL 32
#define TILE 4
#define TILE_BYTES (TILE * TILE * 2)
#define ATLAS_COLUMNS (DND_PLATFORM_WIDTH / CELL)
#define PAGE_COLUMNS (DND_PLATFORM_PAGE_SIZE / CELL)

struct DndPlatformFontPages {
    uint8_t atlas[DND_PLATFORM_WIDTH * DND_PLATFORM_HEIGHT * 2];
    int32_t metadata[DND_PLATFORM_METADATA];
};

static size_t tile_offset(int x, int y, int width)
{
    return ((size_t)y * (width / TILE) + x) * TILE_BYTES;
}

static void trim_glyph(DndPlatformFontPages *pages, int glyph)
{
    int width = pages->metadata[0], height = pages->metadata[1];
    int sx = glyph % ATLAS_COLUMNS * CELL, sy = glyph / ATLAS_COLUMNS * CELL;
    int left = width, top = height, right = -1, bottom = -1;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            size_t offset = tile_offset((sx + x) / TILE, (sy + y) / TILE, DND_PLATFORM_WIDTH);
            offset += (y % TILE * TILE + x % TILE) * 2;
            if (!pages->atlas[offset]) continue;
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

int dnd_platform_font_page_read(const DndPlatformFontPages *pages, int page,
                           uint8_t *pixels, size_t bytes,
                           int32_t *metadata, size_t count)
{
    if (!pages || page < 0 || page >= DND_PLATFORM_PAGE_COUNT ||
        !pixels || bytes != DND_PLATFORM_PAGE_BYTES || !metadata || count != DND_PLATFORM_METADATA)
        return 0;

    memset(pixels, 0, bytes);
    memcpy(metadata, pages->metadata, sizeof(pages->metadata));
    for (int cell = 0; cell < DND_PLATFORM_GLYPHS_PER_PAGE; cell++) {
        int glyph = page * DND_PLATFORM_GLYPHS_PER_PAGE + cell;
        if (glyph >= DND_PLATFORM_GLYPHS) break;
        int sx = glyph % ATLAS_COLUMNS * (CELL / TILE), sy = glyph / ATLAS_COLUMNS * (CELL / TILE);
        int dx = cell % PAGE_COLUMNS * (CELL / TILE), dy = cell / PAGE_COLUMNS * (CELL / TILE);
        for (int row = 0; row < CELL / TILE; row++) {
            memcpy(pixels + tile_offset(dx, dy + row, DND_PLATFORM_PAGE_SIZE),
                   pages->atlas + tile_offset(sx, sy + row, DND_PLATFORM_WIDTH),
                   (CELL / TILE) * TILE_BYTES);
        }
    }
    return 1;
}
