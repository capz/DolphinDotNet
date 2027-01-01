#ifndef DND_CONSOLE_H
#define DND_CONSOLE_H
#include <stddef.h>
void dnd_console_compact_glyphs(int mode);
int dnd_console_glyph_runs(void);
void dnd_console_init(void);
void dnd_console_write(const char *text);
void dnd_console_write_line(const char *text);
void dnd_console_render(void);
void dnd_console_set_visible(int visible);
int dnd_console_visible(void);
/* Internal 128x64 GX I4 atlas, one padded 8x8 tile per ASCII character. */
void dnd_console_build_font_i4(unsigned char *tiles);
#endif
