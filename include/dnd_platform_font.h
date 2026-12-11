#ifndef DND_PLATFORM_FONT_H
#define DND_PLATFORM_FONT_H
#include <stddef.h>
#include <stdint.h>
#define DND_PLATFORM_FIRST 32
#define DND_PLATFORM_GLYPHS 95
#define DND_PLATFORM_METADATA (8 + DND_PLATFORM_GLYPHS * 5)
#define DND_PLATFORM_WIDTH 512
#define DND_PLATFORM_HEIGHT 256
/* White-intensity IA8 atlas, built from the console ROM through libogc. */
int dnd_platform_font_build(uint8_t *atlas,size_t bytes,int32_t *metadata,size_t count);
int dnd_platform_font_cache_bytes(void);
void dnd_platform_font_shutdown(void);
#endif
