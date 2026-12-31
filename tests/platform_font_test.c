/* Synthetic font provider: no ROM/firmware font data is distributed. */
#include "dnd_platform_font.h"
#include "dnd_platform_font_pages.h"
#include "dnd_draw.h"
#include <ogc/system.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int loads,encoding,fail,bad_cell,flushes;
static bool frame;
bool dnd_device_active(void){return frame;}
int dnd_raw_depth(void){return 0;}
void dnd_async_require_application_thread(void){}
bool dnd_exception_pending(void){return false;}
void dnd_draw_backend_wait(void){}
void dnd_draw_backend_flush(void *p,int n,int invalidate){
    assert(p&&((uintptr_t)p%32)==0&&n==96*1024&&invalidate==2);flushes++;
}
uint16_t SYS_GetFontEncoding(void){return (uint16_t)encoding;}
uint32_t SYS_InitFont(sys_fontheader *font){loads++;if(fail)return 0;memset(font,0,sizeof(*font));font->cell_width=bad_cell?40:24;font->cell_height=24;font->asc=18;font->desc=6;font->leading=26;return 1;}
static unsigned value(int c,int x,int y){
    if(c==' ')return 0;
    if(c=='!')return x==11&&y==13?15:0;
    return (unsigned)(c+x+3*y)&15;
}
void SYS_GetFontTexel(int c,void *image,int pos,int stride,int *width)
{
    uint8_t *out=image;int pixels=stride*2;
    for(int y=0;y<24;y++)for(int x=0;x<24;x++){
        int dx=pos+x;size_t at=((size_t)(y/8)*(pixels/8)+dx/8)*32+(y%8)*4+(dx%8)/2;
        unsigned v=value(c,x,y);if(dx&1)out[at]=(uint8_t)((out[at]&0xf0)|v);else out[at]=(uint8_t)((out[at]&15)|(v<<4));
    }
    *width=c==' '?8:11+c%8;
}
static unsigned alpha(const uint8_t *data,int x,int y)
{
    size_t at=((size_t)(y/4)*64+x/8)*32+(y%4)*8+x%8;
    assert((data[at]&15)==15);
    return (data[at]>>4)*17;
}

static void check_shared_atlas(void)
{
    DndArray *a=calloc(1,sizeof(*a)+4*DND_PLATFORM_METADATA);
    DndArray *b=calloc(1,sizeof(*b)+4*DND_PLATFORM_METADATA);
    DndArray *pixels=calloc(1,sizeof(*pixels)+DND_PLATFORM_BYTES);
    assert(a&&b&&pixels);
    a->length=b->length=DND_PLATFORM_METADATA;a->element_size=b->element_size=4;
    pixels->length=DND_PLATFORM_BYTES;pixels->element_size=1;
    fail=1;
    assert(!dnd_texture_platform_font(a,0)&&!dnd_draw_live()&&!dnd_draw_total_bytes());
    fail=0;
    int first=dnd_texture_platform_font(a,0),second=dnd_texture_platform_font(b,1);
    assert(first&&second&&first!=second&&flushes==1&&dnd_draw_live()==2);
    assert(!memcmp(a->data,b->data,4*DND_PLATFORM_METADATA));
    assert(dnd_draw_total_bytes()==96*1024&&dnd_draw_bytes(first)==96*1024&&dnd_draw_bytes(second)==96*1024);
    assert(dnd_texture_sampler(first,0,0,1,1,0)==0);
    DndDrawTexture x,y;
    assert(!dnd_texture_resolve(first,&x)&&!dnd_texture_resolve(second,&y));
    assert(x.data==y.data&&x.format==2&&x.width==512&&x.height==192);
    assert(!x.linear&&y.linear&&x.sampler_set&&!y.sampler_set);
    frame=true;
    assert(!dnd_texture_platform_font(a,1));
    assert(!dnd_draw_release(first)&&dnd_texture_resolve(first,&x)<0);
    frame=false;
    dnd_draw_collect();
    assert(dnd_draw_live()==1&&dnd_draw_total_bytes()==96*1024);
    assert(!dnd_texture_resolve(second,&y)&&alpha(y.data,32+11,13)==255);

    /* A full update detaches just the writer. Background staging cannot
     * mutate shared pixels, even if a caller holds a valid texture token. */
    int filler=dnd_buffer_create(16*1024*1024-DND_PLATFORM_BYTES,32);
    assert(filler&&!dnd_buffer_create(32,32));
    int third=dnd_texture_platform_font(a,1);
    assert(third&&flushes==1&&dnd_texture_stage_array(third,pixels,0,DND_PLATFORM_BYTES)<0);
    assert(dnd_texture_update_buffer(third,filler,0,DND_PLATFORM_BYTES)<0);
    assert(!dnd_texture_resolve(third,&x)&&x.data==y.data);
    assert(!dnd_draw_release(filler));
    assert(!dnd_texture_update_native(third,pixels,0,DND_PLATFORM_BYTES));
    assert(dnd_draw_total_bytes()==192*1024&&!dnd_texture_resolve(third,&x));
    assert(x.data!=y.data&&alpha(y.data,32+11,13)==255&&!memcmp(x.data,pixels->data,DND_PLATFORM_BYTES));
    assert(!dnd_draw_release(third));
    int source=dnd_buffer_create(DND_PLATFORM_BYTES,32);
    assert(source&&!dnd_texture_update_buffer(second,source,0,DND_PLATFORM_BYTES));
    assert(!dnd_draw_release(source));
    assert(dnd_draw_total_bytes()==96*1024);
    int fresh=dnd_texture_platform_font(a,0);
    assert(fresh&&!dnd_texture_resolve(fresh,&x)&&alpha(x.data,32+11,13)==255);
    assert(!dnd_draw_release(second)&&!dnd_draw_release(fresh));
    assert(!dnd_draw_live()&&!dnd_draw_total_bytes()&&dnd_platform_font_cache_bytes()==SYS_FONTSIZE_ANSI);
    assert(dnd_texture_platform_font(a,0)&&dnd_texture_platform_font(b,1));
    dnd_draw_shutdown();
    assert(!dnd_draw_live()&&!dnd_draw_total_bytes()&&!dnd_platform_font_cache_bytes());
    free(pixels);free(a);free(b);
}

static void check_pages(const uint8_t *atlas)
{
    DndPlatformFontPages *pages = dnd_platform_font_pages_open();
    assert(pages && loads == 1);
    uint8_t pixels[DND_PLATFORM_PAGE_BYTES] = {23};
    int32_t metadata[DND_PLATFORM_METADATA] = {42};
    assert(!dnd_platform_font_page_read(pages, -1, pixels, sizeof(pixels), metadata, DND_PLATFORM_METADATA));
    assert(!dnd_platform_font_page_read(pages, 0, pixels, sizeof(pixels) - 1, metadata, DND_PLATFORM_METADATA));
    assert(!dnd_platform_font_page_read(pages, 0, pixels, sizeof(pixels), metadata, DND_PLATFORM_METADATA - 1));
    assert(!dnd_platform_font_page_read(pages, DND_PLATFORM_PAGE_COUNT, pixels, sizeof(pixels), metadata, DND_PLATFORM_METADATA));
    assert(pixels[0] == 23 && metadata[0] == 42);
    uint8_t compact[DND_PLATFORM_PAGE_IA4_BYTES] = {23};
    assert(!dnd_platform_font_page_read_ia4(pages, 0, compact, sizeof(compact)-1, metadata, DND_PLATFORM_METADATA));
    assert(compact[0] == 23);
    for (int page = DND_PLATFORM_PAGE_COUNT - 1; page >= 0; page--) {
        assert(dnd_platform_font_page_read(pages, page, pixels, sizeof(pixels), metadata, DND_PLATFORM_METADATA));
        assert(dnd_platform_font_page_read_ia4(pages, page, compact, sizeof(compact), metadata, DND_PLATFORM_METADATA));
        assert(metadata[0] == 24 && metadata[1] == 24 && metadata[4] == 26);
        assert(metadata[8] == 0 && metadata[9] == 0 && metadata[10] == 0 && metadata[11] == 0 && metadata[12] == 8);
        assert(metadata[13] == 10 && metadata[14] == 12 && metadata[15] == 3 && metadata[16] == 3);
        for (int y = 0; y < 128; y++) {
            for (int x = 0; x < 128; x++) {
                int glyph = page * 16 + y / 32 * 4 + x / 32;
                size_t offset = ((y / 4 * 32 + x / 4) * 32) + (y % 4 * 4 + x % 4) * 2;
                size_t tile = (y / 4 * 16 + x / 8) * 32 + y % 4 * 8 + x % 8;
                assert((compact[tile] >> 4) * 17 == pixels[offset]);
                assert((compact[tile] & 15) == (pixels[offset+1] >> 4));
                if (glyph >= DND_PLATFORM_GLYPHS) {
                    assert(pixels[offset] == 0 && pixels[offset + 1] == 0);
                } else {
                    int ax = glyph % 16 * 32 + x % 32, ay = glyph / 16 * 32 + y % 32;
                    assert(pixels[offset] == alpha(atlas, ax, ay) && pixels[offset + 1] == 255);
                }
            }
        }
    }
    dnd_platform_font_pages_close(pages);
    assert(dnd_platform_font_cache_bytes() == SYS_FONTSIZE_ANSI);
}
int main(void)
{
    size_t bytes=96*1024;uint8_t *data=malloc(bytes);assert(data);int32_t metrics[DND_PLATFORM_METADATA];
    assert(!dnd_platform_font_build(NULL,bytes,metrics,DND_PLATFORM_METADATA));assert(!dnd_platform_font_build(data,bytes-1,metrics,DND_PLATFORM_METADATA));assert(!dnd_platform_font_build(data,bytes,metrics,DND_PLATFORM_METADATA-1));assert(loads==0);
    assert(dnd_platform_font_build(data,bytes,metrics,DND_PLATFORM_METADATA));assert(loads==1&&metrics[0]==24&&metrics[1]==24&&metrics[2]==18&&metrics[3]==6&&metrics[4]==26&&metrics[5]==0&&metrics[6]==SYS_FONTSIZE_ANSI);
    for(int i=0;i<DND_PLATFORM_GLYPHS;i++){int *m=metrics+8+i*5;assert(m[0]==i%16*32&&m[1]==i/16*32&&m[2]==24&&m[3]==24);for(int y=0;y<24;y++)for(int x=0;x<24;x++)assert(alpha(data,m[0]+x,m[1]+y)==value(i+32,x,y)*17);assert(alpha(data,m[0]+24,m[1])==0);}
    check_pages(data);
    assert(dnd_platform_font_build(data,bytes,metrics,DND_PLATFORM_METADATA)&&loads==1);dnd_platform_font_shutdown();assert(dnd_platform_font_cache_bytes()==0);
    encoding=1;assert(dnd_platform_font_build(data,bytes,metrics,DND_PLATFORM_METADATA)&&metrics[5]==1&&metrics[6]==SYS_FONTSIZE_SJIS);dnd_platform_font_shutdown();
    fail=1;assert(!dnd_platform_font_build(data,bytes,metrics,DND_PLATFORM_METADATA)&&dnd_platform_font_cache_bytes()==0);fail=0;bad_cell=1;assert(!dnd_platform_font_build(data,bytes,metrics,DND_PLATFORM_METADATA));dnd_platform_font_shutdown();free(data);
    bad_cell=0;encoding=0;check_shared_atlas();
    puts("Platform font: 96 KiB IA4, shared lifetimes, independent writes and exact IA8 paging passed");return 0;
}
