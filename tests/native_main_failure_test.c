/* Also compile with -DDND_SELECTIVE_RUNTIME and subsets of DND_FEATURE_*.
 * The link must succeed without stubs for unselected modules. */
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#define main dnd_native_main
#include "../source/main.c"
#undef main

static jmp_buf stopped;
static intptr_t entry_result;
static bool pending, waited, reset;
static char cleanup[64];
static char output[2048];
const DndType DND_TYPE_EXCEPTION = { .name="System.Exception" };
static DndException error = { .object={ .type=&DND_TYPE_EXCEPTION } };

void dnd_platform_init(void) {}
void dnd_managed_heap_init(DndManagedHeap *h,void *m,size_t n) {(void)h;(void)m;(void)n;}
intptr_t dnd_aot_entry(DndManagedHeap *h) {(void)h;return entry_result;}
#ifdef DND_PLATFORM_AUDIO
void dnd_platform_player_shutdown(void) {strcat(cleanup,"ipl ");}
#endif
#ifdef DND_FEATURE_AUDIO
void dnd_audio_shutdown(void) {strcat(cleanup,"audio ");}
#endif
#ifdef DND_FEATURE_CARD_MANAGER
void dnd_cmgr_shutdown(void) {strcat(cleanup,"cards ");}
#endif
#if defined(DND_FEATURE_NETWORK) && !defined(DND_NO_AUTONETWORK)
int dnd_network_init(void) {return -1;}
int dnd_net_status(void) {return -1;}
#endif
#ifdef DND_FEATURE_DOL
void dnd_input_shutdown(void) {strcat(cleanup,"input ");}
#ifdef DND_FEATURE_NETWORK
int dnd_net_stop(void) {strcat(cleanup,"network ");return 0;}
#endif
#ifdef DND_FEATURE_CARD
void dnd_storage_shutdown(void) {strcat(cleanup,"storage ");}
#endif
bool dnd_dol_pending(void) {return true;}
void dnd_dol_finish(bool success) {strcat(cleanup,success?"launch":"cancel");}
#endif
bool dnd_exception_pending(void) {return pending;}
const char *dnd_exception_message(void) {return "Managed heap exhausted.";}
DndObject *dnd_exception_object(void) {return &error.object;}
bool dnd_type_is_assignable_from(const DndType *a,const DndType *b) {return a==b;}
DndString *dnd_exception_get_message(DndException *e) {return e->message;}
void dnd_device_shutdown(void) {reset=true;}
void dnd_console_set_visible(int v) {assert(v==1);}
void dnd_console_write_line(const char *s) {
    assert(strlen(output)+strlen(s)+2<sizeof(output));
    strcat(output,s);strcat(output,"\n");
}
void dnd_platform_wait_forever(void) {
    waited=true;
    assert(reset);
    longjmp(stopped,1);
}
static void run(int result,bool exception) {
    entry_result=result;pending=exception;
    waited=reset=false;output[0]=cleanup[0]=0;
    if(setjmp(stopped)==0)assert(dnd_native_main(0,NULL)==0);
    char expected[sizeof(cleanup)]="";
#ifdef DND_PLATFORM_AUDIO
    strcat(expected,"ipl ");
#endif
#ifdef DND_FEATURE_AUDIO
    strcat(expected,"audio ");
#endif
#ifdef DND_FEATURE_CARD_MANAGER
    strcat(expected,"cards ");
#endif
#ifdef DND_FEATURE_DOL
    if(result||exception) strcat(expected,"cancel");
    else {
        strcat(expected,"input ");
#ifdef DND_FEATURE_NETWORK
        strcat(expected,"network ");
#endif
#ifdef DND_FEATURE_CARD
        strcat(expected,"storage ");
#endif
        strcat(expected,"launch");
    }
#endif
    assert(!strcmp(cleanup,expected));
}
int main(void) {
    run(0,false);
    assert(!waited && !reset);
    assert(strstr(output,"MANAGED MAIN: OK"));
#if defined(DND_FEATURE_NETWORK) && !defined(DND_NO_AUTONETWORK)
    assert(strstr(output,"NETWORK: UNAVAILABLE"));
#else
    assert(!strstr(output,"NETWORK:"));
#endif
    run(1,false);
    assert(waited);
    assert(strstr(output,"MANAGED MAIN: FAILED"));
    run(0,true);
    assert(waited);
    assert(strstr(output,"Managed heap exhausted."));
    /* Managed exception messages are UTF-16 and must not require allocation. */
    struct {DndObject object;uint32_t length;uint16_t chars[100];} message={0};
    message.length=100;
    for(int i=0;i<100;i++)message.chars[i]='X';
    message.chars[1]=0x1234;
    error.message=(DndString *)&message;
    run(1,true);
    assert(waited && strstr(output,"X?XXX"));
    assert(strstr(output,"START: EXIT"));
    puts("native main failure diagnostics: PASS");
    return 0;
}
