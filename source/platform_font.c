#include "dnd_platform_font.h"
#include <stdlib.h>
#include <string.h>
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_PLATFORM_FONT_TEST)
#if defined(DND_PLATFORM_FONT_TEST)
#define font_allocate(bytes) aligned_alloc(32,(bytes))
#else
#include <malloc.h>
#define font_allocate(bytes) memalign(32,(bytes))
#endif
#include <ogc/system.h>
/* libogc retains pointers into SYS_InitFont's storage. Keep it alive until
 * graphics shutdown, rather than free it after copying an atlas. */
static sys_fontheader *firmware;
static int firmware_bytes;
static int firmware_encoding;
int dnd_platform_font_cache_bytes(void){return firmware_bytes;}
void dnd_platform_font_shutdown(void){free(firmware);firmware=NULL;firmware_bytes=0;}
int dnd_platform_font_build(uint8_t *atlas,size_t bytes,int32_t *metadata,size_t count)
{
    if(!atlas||!metadata||bytes!=DND_PLATFORM_BYTES||count!=DND_PLATFORM_METADATA)return 0;
    if(!firmware){
        int encoding=SYS_GetFontEncoding();
        int size=encoding==SYS_FONTENC_SJIS?SYS_FONTSIZE_SJIS:SYS_FONTSIZE_ANSI;
        sys_fontheader *data=font_allocate((size_t)size);
        if(!data)return 0;
        if(!SYS_InitFont(data)){free(data);return 0;}
        firmware=data;firmware_bytes=size;firmware_encoding=encoding;
    }
    if(!firmware->cell_width||firmware->cell_width>DND_PLATFORM_CELL||
       !firmware->cell_height||firmware->cell_height>DND_PLATFORM_CELL||!firmware->leading)return 0;
    /* Extract one tiled I4 glyph at a time instead of staging a second atlas. */
    uint8_t i4[DND_PLATFORM_CELL*DND_PLATFORM_CELL/2] __attribute__((aligned(32)));
    memset(atlas,0x0f,bytes);
    memset(metadata,0,count*sizeof(*metadata));
    metadata[0]=firmware->cell_width;metadata[1]=firmware->cell_height;
    metadata[2]=firmware->asc;metadata[3]=firmware->desc;metadata[4]=firmware->leading;
    metadata[5]=firmware_encoding;metadata[6]=firmware_bytes;metadata[7]=1;
    for(int i=0;i<DND_PLATFORM_GLYPHS;i++){
        int x=i%DND_PLATFORM_COLUMNS*DND_PLATFORM_CELL,y=i/DND_PLATFORM_COLUMNS*DND_PLATFORM_CELL,width=0;
        memset(i4,0,sizeof(i4));
        SYS_GetFontTexel(i+DND_PLATFORM_FIRST,i4,0,DND_PLATFORM_CELL/2,&width);
        if(width<0||width>DND_PLATFORM_CELL)return 0;
        int *m=metadata+8+i*5;m[0]=x;m[1]=y;m[2]=firmware->cell_width;m[3]=firmware->cell_height;m[4]=width;
        for(int row=0;row<m[3];row++)for(int col=0;col<m[2];col++){
            size_t src=((row/8)*(DND_PLATFORM_CELL/8)+col/8)*32+(row%8)*4+(col%8)/2;
            unsigned alpha=(col&1)?i4[src]&15:i4[src]>>4;
            atlas[dnd_platform_font_offset(x+col,y+row)]=(uint8_t)((alpha<<4)|15);
        }
    }
    return 1;
}
#else
int dnd_platform_font_cache_bytes(void){return 0;}
void dnd_platform_font_shutdown(void){}
int dnd_platform_font_build(uint8_t *atlas,size_t bytes,int32_t *metadata,size_t count)
{(void)atlas;(void)bytes;(void)metadata;(void)count;return 0;}
#endif
