#include "dnd_platform_player.h"
#include "dnd_runtime_features.h"
#include "dnd_platform.h"
#include "dnd_managed.h"
#include "dnd_input.h"
#include "dnd_audio.h"
#include "dnd_graphics.h"
#include "dnd_draw.h"
#include "dnd_console.h"
#include "dnd_network.h"
#include "dnd_storage.h"
#include "dnd_dol.h"
#include "dnd_launch.h"
#include <stdint.h>
#include <stdlib.h>

#ifdef DND_GDB_ENABLED
extern void dnd_gdb_init(void);
#endif

/* Native builds may opt into a larger managed budget. Keep the historical
 * default for applications that store bulk assets in native buffers. */
#ifndef DND_MANAGED_HEAP_BYTES
#define DND_MANAGED_HEAP_BYTES (256 * 1024)
#endif
#if DND_MANAGED_HEAP_BYTES < (256 * 1024) || DND_MANAGED_HEAP_BYTES > (16 * 1024 * 1024)
#error DND_MANAGED_HEAP_BYTES must be between 256 KiB and 16 MiB
#endif
static uint8_t managed_heap_memory[DND_MANAGED_HEAP_BYTES];
extern intptr_t dnd_aot_entry(DndManagedHeap *heap);

int main(int argc,char **argv) {
    DndManagedHeap heap;
#ifdef DND_CAPTURE_LAUNCH_ARGUMENTS
    dnd_launch_capture(argc,(const char *const *)argv);
#else
    (void)argc;(void)argv;
#endif
    dnd_platform_init();
#ifdef DND_GDB_ENABLED
    // Debugger rendezvous occurs before managed code and normal BBA init.
    dnd_gdb_init();
#endif
    dnd_managed_heap_init(&heap,managed_heap_memory,sizeof(managed_heap_memory));
    dnd_console_write_line("DOLPHINDOTNET");
    dnd_console_write_line("MANAGED C# AOT / GX / PAD");
#if defined(DND_FEATURE_NETWORK) && !defined(DND_NO_AUTONETWORK)
    int network_status=dnd_network_init();
    network_status=network_status<0?-1:dnd_net_status();
    dnd_console_write_line(network_status==1?"NETWORK: READY":network_status==0?"NETWORK: CONFIGURING":"NETWORK: UNAVAILABLE");
#endif

    intptr_t managed_result=dnd_aot_entry(&heap);
#ifdef DND_PLATFORM_AUDIO
    dnd_platform_player_shutdown();
#endif
#ifdef DND_FEATURE_AUDIO
    dnd_audio_shutdown();
#endif
#ifdef DND_FEATURE_CARD_MANAGER
    dnd_cmgr_shutdown();
#endif
#ifdef DND_FEATURE_DOL
    if (dnd_dol_pending() && managed_result==0 && !dnd_exception_pending()) {
        dnd_input_shutdown();
#ifdef DND_FEATURE_NETWORK
        dnd_net_stop();
#endif
#ifdef DND_FEATURE_CARD
        dnd_storage_shutdown();
#endif
    }
    dnd_dol_finish(managed_result==0 && !dnd_exception_pending());
#endif
    bool failed=managed_result!=0 || dnd_exception_pending();
    dnd_console_write_line(failed?"MANAGED MAIN: FAILED":"MANAGED MAIN: OK");
    if (failed) {
        /* Preserve diagnostics without allocating from a possibly exhausted heap. */
        if (dnd_exception_pending()) {
            dnd_console_write_line(dnd_exception_message());
            DndObject *error=dnd_exception_object();
            if (error && dnd_type_is_assignable_from(&DND_TYPE_EXCEPTION,error->type)) {
                DndString *message=dnd_exception_get_message((DndException *)error);
                if (message) {
                    char text[79];
                    size_t length=message->length<78?message->length:78;
                    for(size_t i=0;i<length;i++)
                        text[i]=message->chars[i]>=32 && message->chars[i]<127?(char)message->chars[i]:'?';
                    text[length]=0;
                    dnd_console_write_line(text);
                }
            }
        }
        /* An exception can leave a partially submitted frame or raw pass. */
        dnd_device_shutdown();
        dnd_console_set_visible(1);
        dnd_console_write_line("START: EXIT");
        dnd_platform_wait_forever();
        return 1;
    }
#ifdef DND_SAMPLE_CONTROLS
    dnd_console_write_line("Z: STATISTICS   START: EXIT");
    dnd_platform_wait_forever();
#endif
    return managed_result==0?0:1;
}
