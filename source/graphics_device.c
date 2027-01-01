#include "dnd_draw.h"
#include "dnd_graphics.h"
#include "dnd_frame_clear.h"
#include "dnd_performance.h"
#include "dnd_async.h"
#include <math.h>
#include <stdint.h>
/* Isolated model host tests intentionally omit the full GX backend.
 * Their device passes have no persistent GX state to invalidate. */
#if !defined(DND_GAMECUBE_STORAGE)
__attribute__((weak)) void dnd_draw_backend_invalidate_cache(void){}
__attribute__((weak)) void dnd_draw_backend_overlay_shutdown(void){}
__attribute__((weak)) int dnd_graphics_configure_display(int resolution,int scan){return resolution==0&&scan==0?0:-1;}
__attribute__((weak)) int dnd_graphics_configure_quality(int r,int s,int aa){return aa?-1:dnd_graphics_configure_display(r,s);}
/* Device dimensions also exist in model-only hosts without GX video symbols. */
__attribute__((weak)) int dnd_graphics_display_stat(int kind){return kind==0?2:kind==1?1:kind==2||kind==4?dnd_device_width():kind==3||kind==5?dnd_device_height():kind==6?59940:kind==8?0:kind==9?1:-1;}
#endif
static bool reuse_clear;
static DndFrameClear frame_clear;
void dnd_graphics_frame_reuse(int enabled){reuse_clear=enabled!=0;dnd_frame_clear_invalidate(&frame_clear);}
bool dnd_graphics_begin_clear(uint32_t c){return dnd_frame_clear_begin(&frame_clear,reuse_clear,c);}
void dnd_graphics_clear_completed(void){dnd_frame_clear_end(&frame_clear);}
void dnd_graphics_clear_invalidated(void){dnd_frame_clear_invalidate(&frame_clear);}

static bool active,external,widescreen,part_finished;
#if !defined(DND_GAMECUBE_STORAGE)
__attribute__((weak)) int dnd_graphics_next_part(void){return 0;}
#endif
/* GX presentation synchronizes the GPU; never signal an in-flight frame. */
static uint32_t frame_completed;
static int pass, raw_depth;
static int viewport[4], scissor[4];
static bool finite_color(float x) { return isfinite(x) && x>=0 && x<=1; }
int dnd_device_begin(float r,float g,float b,float a) {
    dnd_async_require_application_thread();
    if(external || active || raw_depth || !finite_color(r)||!finite_color(g)||!finite_color(b)||!finite_color(a)) return -1;
    active=true; pass=0;part_finished=false;
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_GRAPHICS_TEST)
    dnd_graphics_begin_frame(r,g,b,a);
#endif
    if(dnd_exception_pending()){active=false;return -1;}
    viewport[0]=viewport[1]=scissor[0]=scissor[1]=0;
    viewport[2]=scissor[2]=dnd_device_width();viewport[3]=scissor[3]=dnd_device_height();
    /* Asset completions and application callbacks must not reenter rendering. */
    dnd_async_enter_critical();
    dnd_performance_begin_frame();
    return 0;
}
int dnd_device_end(void) {
    dnd_async_require_application_thread();
    if(!active || pass || raw_depth || (dnd_device_display_stat(8)==2&&!part_finished)) return -1;
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_GRAPHICS_TEST)
    dnd_graphics_present();
#endif
    active=false;
    frame_completed++;
    if(frame_completed==0)frame_completed=1;
    dnd_draw_collect();
    dnd_async_leave_critical();
    return 0;
}
int dnd_device_next_part(void) {
    dnd_async_require_application_thread();
    if(!active||pass||raw_depth||part_finished)return -1;
    int result=dnd_graphics_next_part();
    part_finished=result==0;
    viewport[0]=viewport[1]=scissor[0]=scissor[1]=0;
    viewport[2]=scissor[2]=dnd_device_width();viewport[3]=scissor[3]=dnd_device_height();
    return result;
}
int dnd_device_pass_begin(int next) {
    dnd_async_require_application_thread();
    if(!active || part_finished || pass || next<1 || next>4 || raw_depth) return -1;
    if(next!=3){dnd_draw_backend_viewport(viewport[0],viewport[1],viewport[2],viewport[3]);dnd_draw_backend_scissor(scissor[0],scissor[1],scissor[2],scissor[3]);}
    dnd_draw_backend_invalidate_cache();
    pass=next; return 0;
}
int dnd_device_pass_end(int expected) {
    dnd_async_require_application_thread();
    if(!active || pass!=expected || raw_depth) return -1;
    pass=0;
    dnd_draw_backend_invalidate_cache();
    return 0;
}
int dnd_device_pass(void) { return pass; }
bool dnd_device_active(void) { return active; }
int dnd_device_raw_begin(void) { return dnd_device_pass_begin(3); }
int dnd_device_raw_end(void) { return dnd_device_pass_end(3); }
int dnd_device_width(void) {
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_GRAPHICS_TEST)
    if(!external)dnd_graphics_init();
    return dnd_graphics_width();
#else
    return 640;
#endif
}
int dnd_device_height(void) {
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_GRAPHICS_TEST)
    if(!external)dnd_graphics_init();
    return dnd_graphics_height();
#else
    return 480;
#endif
}
static bool rectangle(int x,int y,int w,int h) {
    return x>=0 && y>=0 && w>0 && h>0 && x<=dnd_device_width()-w && y<=dnd_device_height()-h;
}
int dnd_device_viewport(int x,int y,int w,int h) {
    dnd_async_require_application_thread();
    if(!active || pass || !rectangle(x,y,w,h)) return -1;
    viewport[0]=x;viewport[1]=y;viewport[2]=w;viewport[3]=h;dnd_draw_backend_viewport(x,y,w,h); return 0;
}
int dnd_device_scissor(int x,int y,int w,int h) {
    dnd_async_require_application_thread();
    if(!active || pass || !rectangle(x,y,w,h)) return -1;
    scissor[0]=x;scissor[1]=y;scissor[2]=w;scissor[3]=h;dnd_draw_backend_scissor(x,y,w,h); return 0;
}
int dnd_device_fence_insert(void) {
    dnd_async_require_application_thread();
    if(!active || raw_depth || frame_completed==UINT32_MAX)return 0;
    return (int)(frame_completed+1u);
}
int dnd_device_fence_completed(int fence) {
    /* modulo-2^32 comparison, safe for fences younger than 2^31 frames */
    return fence!=0 && (int32_t)(frame_completed-(uint32_t)fence)>=0;
}
int dnd_device_wait(void) {
    dnd_async_require_application_thread();
    if(raw_depth) return -1;
    dnd_draw_backend_wait(); return 0;
}
int dnd_device_claim_external(void) {
    if(active || raw_depth) return -1;
    external=true;dnd_draw_backend_external();return 0;
}
int dnd_raw_enter(int kind) {
    dnd_async_require_application_thread();
    if((kind!=1&&kind!=2&&kind!=4) || (raw_depth&kind) || (kind!=1&&raw_depth) || (active&&pass!=3)) return -1;
    if(!raw_depth)dnd_async_enter_critical();
    raw_depth|=kind;return 0;
}
int dnd_raw_leave(int kind) {
    dnd_async_require_application_thread();
    if(!(raw_depth&kind) || (kind!=1&&(raw_depth&1)))return -1;
    raw_depth&=~kind;if(!raw_depth)dnd_async_leave_critical();return 0;
}
int dnd_raw_depth(void) { return raw_depth; }
void dnd_device_shutdown(void) {
    /* Native shutdown never executes user callbacks and retains pending errors. */
    if(raw_depth) { dnd_draw_backend_abort();raw_depth=0; dnd_async_leave_critical(); }
    dnd_draw_backend_wait();dnd_draw_backend_overlay_shutdown(); if(active)dnd_async_leave_critical(); active=false; pass=0; dnd_draw_shutdown(); external=false;
}
void dnd_immediate_begin(float r,float g,float b,float a) {
    if(dnd_device_begin(r,g,b,a)<0 || dnd_device_pass_begin(4)<0)
        dnd_exception_throw(DND_EXCEPTION_INVALID_OPERATION,"Graphics frame already active or clear color invalid.");
}
void dnd_immediate_end(void) {
    if(!dnd_draw_backend_immediate_ready() || dnd_device_pass_end(4)<0 || dnd_device_end()<0)
        dnd_exception_throw(DND_EXCEPTION_INVALID_OPERATION,"No complete immediate frame.");
}

int dnd_device_configure_display(int resolution,int scan,int wide){
    dnd_async_require_application_thread();
    if(active||pass||raw_depth||external||resolution<0||resolution>3||scan<0||scan>2||(wide!=0&&wide!=1))return -1;
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_GRAPHICS_TEST)
    int r=dnd_graphics_configure_display(resolution,scan);if(r<0)return r;
#else
    if(resolution||scan)return -1;
#endif
    widescreen=wide!=0;return 0;
}
int dnd_device_configure_quality(int resolution,int scan,int wide,int aa){
    dnd_async_require_application_thread();
    if(active||pass||raw_depth||external||resolution<0||resolution>3||scan<0||scan>2||(wide!=0&&wide!=1)||(aa<0||aa>2))return -1;
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_GRAPHICS_TEST)
    int result=dnd_graphics_configure_quality(resolution,scan,aa);if(result<0)return result;
#else
    if(resolution||scan||aa)return -1;
#endif
    widescreen=wide!=0;return 0;
}
int dnd_device_display_stat(int kind){
    if(kind==7)return widescreen;
    if(external){dnd_exception_throw(DND_EXCEPTION_INVALID_OPERATION,"Display information requires SDK-owned GX.");return -1;}
#if defined(DND_GAMECUBE_STORAGE) || defined(DND_GRAPHICS_TEST)
    return dnd_graphics_display_stat(kind);
#else
    return kind==0?2:kind==1?1:kind==2||kind==4?640:kind==3||kind==5?480:kind==6?59940:kind==8?0:kind==9?1:-1;
#endif
}
