#ifndef DND_PLATFORM_MIXER_H
#define DND_PLATFORM_MIXER_H
#include "dnd_platform_sequence.h"
#define DND_PLATFORM_WAVES 12
#define DND_PLATFORM_VOICES 64
typedef struct {
  const uint8_t *pcm;
  unsigned samples,rate,base_key,loop_start,loop_end;
  bool loop;
} DndPlatformWave;
typedef struct {
  bool active,raw,released,adsr;
  unsigned source,track,generation,owner,slot,key,velocity,manager,manager_generation;
  uint64_t born,off,gate;
  unsigned envelope[5],release_units,release_mode,routing[6];
  float held,source_gain,tuning,step,left,right,send,pan,fx;
  float last_pitch,last_pitch_scale,pan_left,pan_right;
  float current[12],target[12];
  unsigned fixed_phase,fixed_step;
  double phase;
} DndPlatformMixVoice;
typedef struct {
  int16_t *ring;
  unsigned length,position,mode,destination[2];
  int history[8],coefficient[8];
  float left,right;
} DndPlatformMixEffect;
typedef struct {
  DndPlatformSequence sequence;
  int16_t resampler[64][4];
  DndPlatformWave wave[DND_PLATFORM_WAVES];
  DndPlatformMixVoice voice[DND_PLATFORM_VOICES];
  DndPlatformMixEffect effect[4];
  const uint8_t *bank,*coefficients,*oscillators;
  unsigned bank_bytes,fault,early,bytes,mono;
  float volume;
  uint64_t blocks;
} DndPlatformMixer;
/* All PCM, bank and coefficient data stay native-owned for the mixer lifetime.
 * Initialization allocates bounded delay storage; rendering allocates nothing. */
bool dnd_platform_mixer_init(DndPlatformMixer *,const DndPlatformWave *,const uint8_t *,unsigned,
                       const uint8_t *,unsigned,const uint8_t *,const uint8_t *,
                       bool,unsigned);
void dnd_platform_mixer_dispose(DndPlatformMixer *);
bool dnd_platform_mixer_reset(DndPlatformMixer *);
bool dnd_platform_mixer_block(DndPlatformMixer *,uint8_t *);
bool dnd_platform_mixer_sample(DndPlatformMixer *,unsigned,unsigned);
void dnd_platform_mixer_stop_owner(DndPlatformMixer *,unsigned);
bool dnd_platform_mixer_owner_playing(const DndPlatformMixer *,unsigned);
#endif
