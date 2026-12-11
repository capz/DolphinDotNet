#ifndef DND_PLATFORM_PLAYER_H
#define DND_PLATFORM_PLAYER_H
#include "dnd_managed.h"
#include <stdbool.h>
/* A dedicated native producer owns the sequencer/mixer. The DSP callback only
 * copies up to 320 ready frames across chunk boundaries, or supplies silence
 * on a missed deadline. */
int dnd_platform_player_begin(DndArray *,int);
int dnd_platform_player_step(int);
int dnd_platform_player_start(int,int);
int dnd_platform_player_play(int,int,int);
int dnd_platform_player_control(int,int,float);
int dnd_platform_player_stat(int,int);
int dnd_platform_player_owner(int,int);
void dnd_platform_player_stop_owner(int,int);
void dnd_platform_player_stop(int);
void dnd_platform_player_dispose(int);
void dnd_platform_player_shutdown(void);
/* Backend lifetime: stop unregisters/quiesces the callback before returning. */
typedef void (*DndPlatformPull)(void *,uint8_t *,unsigned);
bool dnd_platform_backend_start(void *,DndPlatformPull);
void dnd_platform_backend_stop(void *);
#endif
