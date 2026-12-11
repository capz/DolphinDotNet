#ifndef DND_PLATFORM_SEQUENCE_H
#define DND_PLATFORM_SEQUENCE_H
#include <stdbool.h>
#include <stdint.h>

/* Private, bounded IPL sequence machine. No file addresses, ports or bytecode
 * are part of the managed SDK contract. Its consumer is a native producer;
 * callbacks must never enter the managed runtime. */
#define DND_PLATFORM_TRACKS 32
#define DND_PLATFORM_STACK 8
#define DND_PLATFORM_PARAMS 18
typedef struct {
  float value, target, step;
  unsigned remaining;
} DndPlatformParameter;
typedef struct {
  unsigned generation, owner, pc, wait, identifier, stack[DND_PLATFORM_STACK];
  uint64_t born_block;
  unsigned stack_depth, loop_pc[DND_PLATFORM_STACK], loop_count[DND_PLATFORM_STACK], loop_depth;
  unsigned interrupt[8], interrupt_mask, pending, interrupt_pc, interrupt_wait;
  unsigned timer, timer_period, timer_count;
  unsigned ticks, tempo, timebase, mix[6], adsr[5], simple_oscillator, oscillator_route, sync_mask;
  uint16_t reg[32], port[16], imported, exported;
  int parent, child[16], transpose, last_key;
  float clock, oscillator_time;
  unsigned parameter_written, oscillator_modes[2], oscillator_slot;
  bool oscillator_enabled;
  DndPlatformParameter parameter[DND_PLATFORM_PARAMS];
  bool active, in_interrupt, interrupts_enabled, independent, override_tempo;
  bool has_adsr, release_override, time_relative, registered;
} DndPlatformTrack;
typedef enum {
  DND_PLATFORM_NOTE_ON, DND_PLATFORM_NOTE_OFF, DND_PLATFORM_TRACK_CLOSED,
  DND_PLATFORM_TRACK_UPDATED, DND_PLATFORM_SYNC
} DndPlatformEventKind;
typedef struct {
  DndPlatformEventKind kind;
  unsigned track, generation, owner, slot, key, velocity;
  unsigned duration, gate_percent, connection, release;
} DndPlatformEvent;
typedef void (*DndPlatformEventHandler)(void *, const DndPlatformEvent *);
typedef struct {
  const uint8_t *sequence;
  unsigned length, generation, work, fault, fault_pc, fault_opcode;
  uint64_t blocks;
  float tick_divisor;
  bool processing_tick, modern;
  DndPlatformTrack track[DND_PLATFORM_TRACKS];
  DndPlatformEventHandler handler;
  void *context;
} DndPlatformSequence;
/* The sequence extent remains owned by the caller for the VM lifetime. */
bool dnd_platform_sequence_init(DndPlatformSequence *, const uint8_t *, unsigned,
                           DndPlatformEventHandler, void *);
void dnd_platform_sequence_modern(DndPlatformSequence *,bool);
bool dnd_platform_sequence_block(DndPlatformSequence *);
float dnd_platform_sequence_tick_rate(const DndPlatformSequence *,unsigned);
bool dnd_platform_sequence_port(DndPlatformSequence *, unsigned identifier, unsigned port, unsigned value);
void dnd_platform_sequence_stop_owner(DndPlatformSequence *, unsigned owner);
int dnd_platform_sequence_open(DndPlatformSequence *, unsigned entry, unsigned owner);
#endif
