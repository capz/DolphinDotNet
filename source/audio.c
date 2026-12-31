#include "dnd_audio.h"
#ifdef DND_ARAM_MUSIC
#include "dnd_aram.h"
#endif
#include "dnd_audio_codec.h"
#include "dnd_runtime_features.h"
#include "dnd_storage.h"
#include <limits.h>
#if !defined(__APPLE__)
#include <malloc.h>
#endif
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Darwin has posix_memalign but no memalign/malloc.h; GameCube/newlib keeps
 * the established allocator. Encoded sources use ordinary CPU-owned malloc. */
#if defined(__APPLE__)
static void *audio_memalign(size_t alignment,size_t bytes) {
  void *result=NULL;
  return posix_memalign(&result,alignment,bytes)==0?result:NULL;
}
#else
#define audio_memalign memalign
#endif

enum { CLIPS = 16, VOICES = 32, MAX_PCM_BYTES = 16 * 1024 * 1024 };
typedef struct MenuPreparation MenuPreparation;
typedef struct {
  int token, ready;
  unsigned length, format, rate;
  uint8_t *pcm;
#ifdef DND_ARAM_MUSIC
  int aram_token;
  unsigned aram_address;
#endif
#ifdef DND_FEATURE_AUDIO_FILES
  int file, auxiliary_file, input_index;
  unsigned position, input_position[2];
#endif
#ifdef DND_FEATURE_AUDIO_CODECS
  int encoded, parsed;
  unsigned input_size[2], requested_format, entry, budget;
  uint8_t *input[2];
  DndAudioSource source;
  DndAudioDecoder *validation;
  MenuPreparation *menu;
  unsigned preparation_peak;
  struct SoundBankData *bank;
  struct BankPlayer *players;
#endif
} Clip;
typedef struct {
  int token, clip;
  unsigned rate;
  struct BankPlayer *one_shot;
} Voice;
static Clip clips[CLIPS];
static Voice voices[VOICES];
static int next_clip = 1, next_voice = 1, initialized;

#ifdef DND_FEATURE_AUDIO_CODECS
static uint32_t le32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}
#endif
static Clip *find_clip(int token) {
  for (int i = 0; i < CLIPS; i++)
    if (token && clips[i].token == token)
      return &clips[i];
  return NULL;
}
static Voice *find_voice(int token) {
  for (int i = 0; i < VOICES; i++)
    if (token && voices[i].token == token)
      return &voices[i];
  return NULL;
}
#ifdef DND_FEATURE_AUDIO_FILES
static uint16_t le16(const uint8_t *p) {
  return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static bool read_exact(int file, uint8_t *out, unsigned count) {
  unsigned done = 0;
  while (done < count) {
    int got = dnd_fs_read_native(file, out + done, (int)(count - done));
    if (got <= 0)
      return false;
    done += (unsigned)got;
  }
  return true;
}
static bool wav_header(int file, int64_t length, unsigned *offset,
                       unsigned *size, unsigned *format, unsigned *rate) {
  uint8_t header[12];
  if (length < 44 || !read_exact(file, header, 12) ||
      memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVE", 4) ||
      (uint64_t)le32(header + 4) + 8u > (uint64_t)length)
    return false;
  int64_t end = (int64_t)le32(header + 4) + 8;
  int has_fmt = 0;
  for (int64_t pos = 12; pos + 8 <= end;) {
    uint8_t chunk[8];
    if (dnd_fs_seek(file, pos, 0) != pos || !read_exact(file, chunk, 8))
      return false;
    uint32_t n = le32(chunk + 4);
    int64_t start = pos + 8, next = start + (int64_t)n + (n & 1u);
    if (next > end || next < start)
      return false;
    if (!memcmp(chunk, "fmt ", 4)) {
      uint8_t fmt[16];
      if (n < 16 || !read_exact(file, fmt, 16))
        return false;
      unsigned channels = le16(fmt + 2), bits = le16(fmt + 14),
               hz = le32(fmt + 4);
      unsigned block = channels * (bits / 8);
      if (le16(fmt) != 1 || (channels != 1 && channels != 2) ||
          (bits != 8 && bits != 16) || hz < 8000 || hz > 48000 ||
          le16(fmt + 12) != block || le32(fmt + 8) != hz * block)
        return false;
      *format = (channels == 1 ? (bits == 8 ? 4u : 2u) : (bits == 8 ? 5u : 3u));
      *rate = hz;
      has_fmt = 1;
    } else if (!memcmp(chunk, "data", 4) && has_fmt) {
      unsigned bytes_per_frame =
          (*format & 1u ? 2u : 1u) * ((*format & 2u) ? 2u : 1u);
      /* AESND expects even/whole frames and 32-byte-padded DMA memory. */
      if (n == 0 || n > MAX_PCM_BYTES || n % bytes_per_frame)
        return false;
      *offset = (unsigned)start;
      *size = n;
      return true;
    }
    pos = next;
  }
  return false;
}
#endif
#ifdef DND_FEATURE_AUDIO_CODECS
#include "audio_formats.inc"
#include "audio_bank.inc"
bool dnd_audio_source_parse_memory(DndAudioSource *s,const uint8_t *header,
    unsigned header_bytes,const uint8_t *body,unsigned body_bytes,
    unsigned format,unsigned entry,unsigned budget) {
  if(!s)return false;
  memset(s,0,sizeof(*s));
  if(!header||!header_bytes||header_bytes>MAX_PCM_BYTES||body_bytes>MAX_PCM_BYTES||
     (body_bytes&&!body)||budget>MAX_PCM_BYTES)return false;
  AudioView h={header,header_bytes,0},b={body,body_bytes,0};
  if(ac_parse(s,&h,&b,format,entry,budget))return true;
  dnd_audio_source_dispose(s);return false;
}
void dnd_audio_source_dispose(DndAudioSource *s) {
  if(!s)return;
  free(s->span);memset(s,0,sizeof(*s));
}
#include "audio_menu.inc"
#endif

int dnd_audio_init(void) {
  if (!initialized) {
    dnd_audio_backend_init();
    initialized = 1;
  }
  return 1;
}
#ifdef DND_FEATURE_AUDIO_FILES
static int prepare_wav(Clip *c, int64_t total, unsigned budget) {
  unsigned offset = 0, size = 0, format = 0, rate = 0;
  if (total < 44 || total > INT_MAX ||
      !wav_header(c->file, total, &offset, &size, &format, &rate) ||
      dnd_fs_seek(c->file, offset, 0) != (int64_t)offset)
    return 0;
  size_t aligned = ((size_t)size + 31u) & ~(size_t)31u;
  if (aligned > budget)
    return 0;
  c->pcm = audio_memalign(32, aligned);
  if (!c->pcm)
    return 0;
  memset(c->pcm, 0, aligned);
  c->length = size;
  c->format = format;
  c->rate = rate;
  c->encoded = 0;
  return 1;
}
int dnd_audio_begin(DndString *path) {
  if (!path || next_clip == INT_MAX)
    return 0;
  dnd_audio_init();
  int slot = -1;
  for (int i = 0; i < CLIPS; i++)
    if (!clips[i].token) {
      slot = i;
      break;
    }
  if (slot < 0)
    return 0;
  int file = dnd_fs_open(path, 3, 1, 1);
  if (!file)
    return 0;
  Clip clip = {.file = file};
  if (!prepare_wav(&clip, dnd_fs_length_native(file), MAX_PCM_BYTES)) {
    dnd_fs_close(file);
    return 0;
  }
  int token = next_clip++;
  clip.token = token;
  clips[slot] = clip;
  return token;
}
int dnd_audio_begin_source(DndString *path, DndString *body, int format,
                           int entry, int budget) {
  if (!path || format < 0 || format > 14 || entry < 0 || entry > 65535 ||
      (format == 14 && (entry || body)) ||
      budget < 1024 || budget > MAX_PCM_BYTES || next_clip == INT_MAX)
    return 0;
  dnd_audio_init();
  Clip *c = NULL;
  for (int i = 0; i < CLIPS; i++)
    if (!clips[i].token) {
      c = &clips[i];
      break;
    }
  if (!c)
    return 0;
  memset(c, 0, sizeof(*c));
  c->token = next_clip++;
  c->encoded = 1;
  c->requested_format = (unsigned)format;
  c->entry = (unsigned)entry;
  c->budget = (unsigned)budget;
  DndEhFrame frame;
  dnd_eh_push(&frame);
  int success = 0;
  if (setjmp(frame.environment) == 0) {
    c->file = dnd_fs_open(path, 3, 1, 1);
    if (c->file) {
      int64_t n = dnd_fs_length_native(c->file), extra = 0;
      int wave = format == 13;
      if (format == 0 && n >= 12) {
        uint8_t signature[12];
        if (!read_exact(c->file, signature, sizeof(signature)) ||
            dnd_fs_seek(c->file, 0, 0) != 0)
          n = -1;
        else
          wave = !memcmp(signature, "RIFF", 4) &&
                 !memcmp(signature + 8, "WAVE", 4);
      }
      if (n > 0 && wave) {
        if (!body && entry == 0)
          success = prepare_wav(c, n, (unsigned)budget);
      } else if (n > 0) {
        if (body) {
          c->auxiliary_file = dnd_fs_open(body, 3, 1, 1);
          if (c->auxiliary_file)
            extra = dnd_fs_length_native(c->auxiliary_file);
        }
        if (n > 0 && n <= budget &&
            (!body || (c->auxiliary_file && extra > 0)) &&
            extra <= budget - n &&
            n + extra + sizeof(DndAudioDecoder) + 64 <= (unsigned)budget) {
          c->input_size[0] = (unsigned)n;
          c->input_size[1] = (unsigned)extra;
          c->input[0] = malloc((size_t)n);
          if (extra)
            c->input[1] = malloc((size_t)extra);
          if (c->input[0] && (!extra || c->input[1]))
            success = 1;
        }
      }
    }
  }
  dnd_eh_pop(&frame);
  if (dnd_exception_pending()) {
    dnd_exception_clear();
    success = 0;
  }
  if (!success) {
    dnd_audio_dispose(c->token);
    return 0;
  }
  return c->token;
}
#endif
#ifdef DND_FEATURE_AUDIO_CODECS
int dnd_audio_begin_memory(DndArray *header,DndArray *body,int format,int entry,int budget) {
  if (!header || header->elements_are_references || header->element_size != 1 ||
      !header->length || (body && (body->elements_are_references || body->element_size != 1)) ||
      format < 0 || format > 12 || entry < 0 || entry > 65535 ||
      budget < 1024 || budget > MAX_PCM_BYTES || next_clip == INT_MAX)
    return 0;
  unsigned head=header->length,extra=body?body->length:0;
  unsigned overhead=(unsigned)sizeof(DndAudioDecoder)+64;
  if (head>(unsigned)budget || extra>(unsigned)budget-head ||
      overhead>(unsigned)budget-head-extra)return 0;
  dnd_audio_init();
  Clip *c=NULL;
  for(int i=0;i<CLIPS;i++)if(!clips[i].token){c=&clips[i];break;}
  if(!c)return 0;
  memset(c,0,sizeof(*c));
  c->token=next_clip++;c->encoded=1;
#ifdef DND_FEATURE_AUDIO_FILES
  c->input_index=2; /* Both inputs are already in memory. */
#endif
  c->requested_format=(unsigned)format;c->entry=(unsigned)entry;c->budget=(unsigned)budget;
  c->input_size[0]=head;c->input_size[1]=extra;
  c->input[0]=malloc(head);
  if(extra)c->input[1]=malloc(extra);
  if(!c->input[0]||(extra&&!c->input[1])){dnd_audio_dispose(c->token);return 0;}
  memcpy(c->input[0],header->data,head);
  if(extra)memcpy(c->input[1],body->data,extra);
  return c->token;
}
static int audio_encoded_step(Clip *c) {
#ifdef DND_FEATURE_AUDIO_FILES
  if (c->input_index < 2) {
    unsigned i = (unsigned)c->input_index;
    if (c->input_position[i] < c->input_size[i]) {
      unsigned n = c->input_size[i] - c->input_position[i];
      if (n > 4096)
        n = 4096;
      int got = dnd_fs_read_native(i ? c->auxiliary_file : c->file,
                                   c->input[i] + c->input_position[i], (int)n);
      if (got <= 0 || (unsigned)got > n)
        return -1;
      c->input_position[i] += (unsigned)got;
      if (c->input_position[i] < c->input_size[i])
        return 0;
    }
    int *file = i ? &c->auxiliary_file : &c->file;
    if (*file) {
      dnd_fs_close(*file);
      *file = 0;
    }
    c->input_index++;
    return 0;
  }
#endif
  if (!c->parsed) {
    if (!c->validation) {
      c->validation = malloc(sizeof(*c->validation));
      if (!c->validation) return -1;
    }
    AudioView h = {c->input[0], c->input_size[0], 0},
              body = {c->input[1], c->input_size[1], 0};
    unsigned remaining = c->budget - c->input_size[0] - c->input_size[1] -
                         (unsigned)sizeof(DndAudioDecoder);
    if (c->requested_format == 14) {
      c->bank = sb_parse(h.data, h.size, remaining);
      if (!c->bank)
        return -1;
      c->rate = c->bank->rate;
      c->format = c->bank->channels == 2 ? 3 : 2;
      c->length = c->bank->frames * c->bank->channels * 2;
      dnd_audio_decoder_init(c->validation, &c->bank->adx, false);
      c->parsed = 1;
      return 0;
    }
    if (!ac_parse(&c->source, &h, &body, c->requested_format, c->entry,
                  remaining))
      return -1;
    c->length = c->source.samples * c->source.channels * 2;
    c->format = c->source.channels == 2 ? 3 : 2;
    c->rate = c->source.rate;
    dnd_audio_decoder_init(c->validation, &c->source, false);
    c->parsed = 1;
  }
  /* Bound every background validation slice; retain compressed input for
   * playback. */
  if (c->bank) {
    int status = sb_validate_step(c->bank, c->validation);
    c->ready = status == 1;
    return status;
  }
  uint8_t scratch[1024];
  unsigned frames = sizeof(scratch) / (c->source.channels * 2);
  unsigned got = dnd_audio_decode(c->validation, scratch, frames);
  if (c->validation->failed ||
      (!got && c->validation->state.position < c->source.samples))
    return -1;
  if (c->validation->state.position < c->source.samples)
    return 0;
  c->ready = 1;
  return 1;
}
#endif
#ifdef DND_ARAM_MUSIC
int dnd_audio_aram_create_pcm8(int token, int length, int rate) {
  if (length <= 0 || length > MAX_PCM_BYTES - 32 || rate < 8000 ||
      rate > 48000 || next_clip == INT_MAX || !dnd_audio_init())
    return 0;
  for (int i = 0; i < CLIPS; i++) {
    if (clips[i].token) continue;
    unsigned address = dnd_aram_hold_audio(token, (unsigned)length + 32);
    if (!address) return 0;
    clips[i] = (Clip){.token = next_clip++, .ready = 1, .length = (unsigned)length,
                      .format = 4, .rate = (unsigned)rate, .aram_token = token,
                      .aram_address = address};
    return clips[i].token;
  }
  return 0;
}
#endif
int dnd_audio_create_pcm8(DndArray *samples, int rate) {
  if (!samples || samples->elements_are_references ||
      samples->element_size != 1 || rate < 8000 || rate > 48000 ||
      next_clip == INT_MAX)
    return 0;
  unsigned size = dnd_array_length(samples);
  if (size == 0 || size > MAX_PCM_BYTES)
    return 0;
  dnd_audio_init();
  int slot = -1;
  for (int i = 0; i < CLIPS; i++)
    if (!clips[i].token) {
      slot = i;
      break;
    }
  if (slot < 0)
    return 0;
  size_t aligned = ((size_t)size + 31u) & ~(size_t)31u;
  uint8_t *pcm = audio_memalign(32, aligned);
  if (!pcm)
    return 0;
  /* AESND reads native memory asynchronously: never retain a managed pointer.
   */
  memset(pcm, 128, aligned);
  for (unsigned i = 0; i < size; i++)
    pcm[i] = (uint8_t)dnd_array_load_scalar(samples, i, 1, false);
  int token = next_clip++;
  clips[slot] = (Clip){.token = token,
                       .ready = 1,
                       .length = size,
                       .format = 4,
                       .rate = (unsigned)rate,
                       .pcm = pcm};
  return token;
}
int dnd_audio_step(int token) {
  Clip *c = find_clip(token);
  if (!c)
    return -1;
  if (c->ready)
    return 1;
#ifdef DND_FEATURE_AUDIO_CODECS
  if (c->menu)
    return audio_menu_step(c);
  if (c->encoded) {
    int status = audio_encoded_step(c);
    if (status == 1) {
      free(c->validation);
      c->validation = NULL;
    }
    return status;
  }
#endif
#ifdef DND_FEATURE_AUDIO_FILES
  unsigned remain = c->length - c->position;
  unsigned count = remain > 4096 ? 4096 : remain;
  int got = dnd_fs_read_native(c->file, c->pcm + c->position, (int)count);
  if (got <= 0)
    return -1;
  c->position += (unsigned)got;
  if (c->position < c->length)
    return 0;
  dnd_fs_close(c->file);
  c->file = 0;
  /* WAV is little-endian; GameCube PCM16 samples are big-endian. */
  if (c->format == 2 || c->format == 3)
    for (unsigned i = 0; i < c->length; i += 2) {
      uint8_t b = c->pcm[i];
      c->pcm[i] = c->pcm[i + 1];
      c->pcm[i + 1] = b;
    }
  c->ready = 1;
  return 1;
#else
  /* In-memory PCM is already ready. Only a file-backed WAV can reach here. */
  return -1;
#endif
}
int dnd_audio_stat(int token, int kind) {
  Clip *c = find_clip(token);
  if (!c)
    return -1;
#ifdef DND_FEATURE_AUDIO_CODECS
  unsigned validation = c->validation ? sizeof(*c->validation) : 0;
  if (kind == 8 && c->bank)
    return (int)(c->input_size[0] + sizeof(*c->bank) + validation +
                 (c->bank->pcm ? 0 : sizeof(DndAudioSpan) +
                      c->bank->histories * sizeof(*c->bank->history)));
#ifdef DND_ARAM_MUSIC
  if (kind == 8 && c->aram_token) return 0;
#endif
  return kind == 0   ? c->ready
         : kind == 1 ? (int)c->length
         : kind == 2 ? (int)c->rate
         : kind == 3 ? (int)(c->format & 1u ? 2 : 1)
         : kind == 4 ? (int)(c->length / ((c->format & 1u ? 2 : 1) *
                                          ((c->format & 2u) ? 2 : 1)))
         : kind == 5 ? (int)c->source.has_loop
         : kind == 6 ? (int)c->source.loop_start
         : kind == 7
             ? (c->encoded ? (int)c->source.loop_end
                           : (int)(c->length / ((c->format & 1u ? 2 : 1) *
                                                ((c->format & 2u) ? 2 : 1))))
         : kind == 8 ? (int)(c->encoded ? c->input_size[0] + c->input_size[1] +
                                              c->source.span_count *
                                                  sizeof(DndAudioSpan) +
                                              validation
                                        : ((c->length + 31u) & ~31u))
         : kind == 10 ? (int)c->preparation_peak
         : kind == 9 ? c->encoded
                     : -1;
#else
  unsigned channels = (c->format & 1u) ? 2 : 1;
  switch (kind) {
  case 0: return c->ready;
  case 1: return (int)c->length;
  case 2: return (int)c->rate;
  case 3: return (int)channels;
  case 4:
  case 7: return (int)(c->length / (channels * ((c->format & 2u) ? 2 : 1)));
  case 8: return (int)((c->length + 31u) & ~31u);
  case 5: case 6: case 9: case 10: return 0;
  default: return -1;
  }
#endif
}
static void stop_slot(int i) {
  if (!voices[i].token)
    return;
  dnd_audio_backend_stop((unsigned)i);
  free(voices[i].one_shot);
  memset(&voices[i], 0, sizeof(voices[i]));
}
int dnd_audio_dispose(int token) {
  Clip *c = find_clip(token);
  if (!c)
    return -1;
  for (int i = 0; i < VOICES; i++)
    if (voices[i].clip == token)
      stop_slot(i);
#ifdef DND_FEATURE_AUDIO_FILES
  if (c->file)
    dnd_fs_close(c->file);
  if (c->auxiliary_file)
    dnd_fs_close(c->auxiliary_file);
#endif
#ifdef DND_FEATURE_AUDIO_CODECS
  free(c->input[0]);
  free(c->input[1]);
  free(c->validation);
  free(c->source.span);
  while (c->players) {
    BankPlayer *next = c->players->next;
    free(c->players);
    c->players = next;
  }
  sb_free(c->bank);
#ifdef DND_ARAM_MUSIC
  if (c->aram_token) dnd_aram_release(c->aram_token);
#endif
  audio_menu_free(c->menu);
#endif
  free(c->pcm);
  memset(c, 0, sizeof(*c));
  return 0;
}
static int play_clip(Clip *c, int loop, unsigned start, unsigned end,
                     float volume, float pitch, struct BankPlayer *player) {
#ifdef DND_FEATURE_AUDIO_CODECS
  if (c && c->bank && !player)
    return 0;
#else
  (void)start; (void)end; (void)player;
#endif
  if (!c || !c->ready || next_voice == INT_MAX || !isfinite(volume) ||
      volume < 0 || volume > 1 || !isfinite(pitch) || pitch < 0.25f ||
      pitch > 3.0f || c->rate * pitch > 144000)
    return 0;
  int slot = -1;
  for (int i = 0; i < VOICES; i++) {
    if (voices[i].token && !dnd_audio_backend_playing((unsigned)i))
      stop_slot(i);
    if (slot < 0 && !voices[i].token)
      slot = i;
  }
  if (slot < 0)
    return 0;
  int started;
#ifdef DND_ARAM_MUSIC
  if (c->aram_token)
    started = dnd_audio_backend_play_aram((unsigned)slot, c->aram_address,
                                          c->length, c->rate, loop != 0, volume, pitch);
  else
#endif
#ifdef DND_FEATURE_AUDIO_CODECS
  if (c->encoded)
    started = dnd_audio_backend_play_encoded((unsigned)slot, player ? &player->output : &c->source,
                                              loop != 0, start, end, volume, pitch);
  else
#endif
    started = dnd_audio_backend_play((unsigned)slot, c->pcm, c->length, c->format,
                                     c->rate, loop != 0, volume, pitch);
  if (!started)
    return 0;
  int voice = next_voice++;
  voices[slot] = (Voice){.token = voice, .clip = c->token, .rate = c->rate};
#ifdef DND_FEATURE_AUDIO_CODECS
  if (player && !player->graph)
    voices[slot].one_shot = player;
#endif
  return voice;
}
int dnd_audio_play(int token, int loop, float volume, float pitch) {
  Clip *c = find_clip(token);
#ifdef DND_FEATURE_AUDIO_CODECS
  if (c && c->encoded)
    return play_clip(c, loop, c->source.loop_start, c->source.loop_end, volume, pitch, NULL);
#endif
  return play_clip(c, loop, 0, 0, volume, pitch, NULL);
}
int dnd_audio_play_range(int token, int start, int end, float volume,
                         float pitch) {
#ifdef DND_FEATURE_AUDIO_CODECS
  Clip *c = find_clip(token);
  if (!c || !c->ready || !c->encoded || start < 0 || end <= start ||
      (unsigned)end > c->source.samples)
    return 0;
  return play_clip(c, 1, (unsigned)start, (unsigned)end, volume, pitch, NULL);
#else
  (void)token; (void)start; (void)end; (void)volume; (void)pitch;
  return 0;
#endif
}
#ifdef DND_FEATURE_AUDIO_CODECS
#include "audio_bank_api.inc"
#endif
int dnd_audio_voice_stat(int token) {
  Voice *v = find_voice(token);
  if (!v)
    return 0;
  return dnd_audio_backend_playing((unsigned)(v - voices)) ? 1 : 0;
}
int dnd_audio_voice_control(int token, int kind, float value) {
  Voice *v = find_voice(token);
  if (!v || !dnd_audio_backend_playing((unsigned)(v - voices)) ||
      !isfinite(value) || (kind == 0 && (value < 0 || value > 1)) ||
      (kind == 1 && (value < 0.25f || value > 3 || value * v->rate > 144000)) ||
      (kind != 0 && kind != 1))
    return -1;
  dnd_audio_backend_control((unsigned)(v - voices), kind, value, v->rate);
  return 0;
}
int dnd_audio_voice_stop(int token) {
  Voice *v = find_voice(token);
  if (!v)
    return 0; /* A finished voice is already stopped. */
  stop_slot((int)(v - voices));
  return 0;
}
void dnd_audio_shutdown(void) {
  if (!initialized)
    return;
  for (int i = 0; i < VOICES; i++)
    stop_slot(i);
  for (int i = 0; i < CLIPS; i++)
    if (clips[i].token)
      dnd_audio_dispose(clips[i].token);
  dnd_audio_backend_shutdown();
  initialized = 0;
}
