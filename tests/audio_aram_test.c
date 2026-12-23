#define _POSIX_C_SOURCE 200809L
/* Host shim for AESND, the DMA interrupt and the DSP voice.
 * The actual SDK allocator and audio decoder run unmodified. */
#include <assert.h>
#include <stdio.h>
#define DND_ARAM_TEST
#include "../source/aram.c"

/* Darwin links the poller's optional graphics release even for raw-memory
 * tickets. Audio must never own a graphics buffer. */
int dnd_buffer_unhold(int token){(void)token;abort();}

typedef uint32_t u32;
typedef struct { int unused; } ARQRequest;
typedef struct { unsigned buf_curr,buf_start,buf_end,flags,voiceno; } AESNDPB;
enum { VOICE_STATE_STREAM=2, VOICE_MONO16=2, VOICE_STEREO16=3, VOICE_STOPPED=4,
       VOICE_RUNNING=8, VOICE_LOOP=16, __aesnddspinit=0, __aesndcurrvoice=32 };
#define _CPU_ISR_Disable(level) ((level)=0)
#define _CPU_ISR_Restore(level) ((void)(level))
#define _CPU_ISR_Flash(level) ((void)(level))
#define DCInvalidateRange(dst,count) ((void)0)
#define MEM_VIRTUAL_TO_PHYSICAL(dst) (dst)
#define ARQ_PostRequestAsync(req,owner,dir,priority,src,dst,count,cb) \
    do { assert(!(((src) | (uintptr_t)dst | count) & 31)); memcpy(dst,memory+src,count); cb(req); } while(0)

static AESNDPB voice;
static bool unavailable;
static void (*callback)(AESNDPB*,u32);
static inline AESNDPB *AESND_AllocateVoice(void (*cb)(AESNDPB*,u32)) {
    if(unavailable)return NULL;
    callback=cb;
    memset(&voice,0,sizeof(voice));
    return &voice;
}
#define AESND_FreeVoice(pb) (callback=NULL)
#define AESND_SetVoiceFormat(pb,format) ((void)0)
#define AESND_SetVoiceFrequency(pb,rate) ((void)0)
#define AESND_SetVoiceVolume(pb,l,r) ((void)0)
#define AESND_SetVoiceStream(pb,on) ((void)0)
#define AESND_SetVoiceStop(pb,on) ((void)0)
#define AESND_SetVoiceBuffer(pb,buf,bytes) assert((pb)==&voice && (bytes)%32==0)
void dnd_audio_backend_init(void){}

static void *test_memalign(size_t align,size_t size){
    void *result=NULL;
    return posix_memalign(&result,align,size)==0?result:NULL;
}
#define memalign test_memalign
#define DND_ARAM_MUSIC
#define DND_ARAM_MUSIC_TEST
#include "../source/audio_aram.c"

int main(void){
    assert(dnd_aram_initialize(1024*1024));
    int token=dnd_aram_allocate(8192);
    assert(token && !dnd_audio_aram_play(token,2,2049,32000,96));
    assert(!dnd_audio_aram_play(token,3,7169,32000,96));
    assert(!dnd_audio_aram_play(token,4,1024,32000,96));
    unavailable=true;
    assert(!dnd_audio_aram_play(token,1,4096,32000,96));
    unavailable=false;
    assert(dnd_audio_aram_play(token,2,2047,32000,96));
    assert(!callback && !music.stream && (voice.flags&DND_RESIDENT));
    assert(!dnd_audio_aram_play(token,1,4096,32000,96));
    assert(voice.buf_start*2==music.address && voice.buf_curr==voice.buf_start);
    assert(voice.buf_end+1-voice.buf_start==4094);
    dnd_aram_dispose(token);
    assert(dnd_aram_stat(1)==8192);
    dnd_audio_aram_stop();
    assert(!dnd_aram_stat(1));

    // Tiny, uneven tail, exact page, and many pages. Each nibble is a
    // literal sample so discontinuities at any page or loop are observable.
    unsigned sizes[]={1024,3584,3585,7167,18345};
    for(unsigned test=0;test<sizeof(sizes)/sizeof(sizes[0]);test++){
        unsigned frames=sizes[test],bytes=(((frames+13)/14)*16+31)&~31u;
        token=dnd_aram_allocate(bytes);
        unsigned char *data=memory+slots[locate(token)].offset;
        memset(data,0,bytes);
        for(unsigned i=0;i<frames;i++)for(unsigned ch=0;ch<2;ch++)
            data[i/14*16+8*ch+1+i%14/2]|=((i+ch)%7+1)<<(4*(1-i%2));
        dnd_aram_test_fail_next();
        assert(!dnd_audio_aram_play(token,3,frames,32000,96));
        assert(dnd_audio_aram_play(token,3,frames,32000,96));
        dnd_aram_dispose(token);
        assert(callback && sizeof(MusicStream)<12*1024);
        for(unsigned at=0;at<frames*3;){
            unsigned count=at?PCM_BLOCK:2*PCM_BLOCK;
            if(at)callback(&voice,VOICE_STATE_STREAM);
            for(unsigned i=0;i<count;i+=4,at++)for(unsigned ch=0;ch<2;ch++){
                unsigned char *pcm=music.stream->pcm+i+2*ch;
                assert(!pcm[0] && pcm[1]==(at%frames+ch)%7+1);
            }
        }
        assert(!dnd_audio_aram_underruns());
        dnd_audio_aram_stop();
        assert(!dnd_aram_stat(1));
    }
    puts("ARAM music address, ownership, failure cleanup, streaming and loop boundaries passed.");
}
