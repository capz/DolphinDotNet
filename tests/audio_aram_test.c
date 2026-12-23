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
       VOICE_RUNNING=8, VOICE_LOOP=16, VOICE_ONCE=32, __aesnddspinit=0, __aesndcurrvoice=32 };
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
#define DND_ARAM_MUSIC_TEST
#include "../source/audio_aram.c"

static AESNDPB effect;
void dnd_fs_close(int token){(void)token;abort();}
int dnd_audio_backend_play(unsigned slot,const void *data,unsigned bytes,unsigned format,
                           unsigned rate,bool loop,float volume,float pitch){
    (void)slot;(void)data;(void)bytes;(void)format;(void)rate;(void)loop;(void)volume;(void)pitch;abort();
}
int dnd_audio_backend_play_encoded(unsigned slot,const DndAudioSource *source,bool loop,unsigned start,
                                   unsigned end,float volume,float pitch){
    (void)slot;(void)source;(void)loop;(void)start;(void)end;(void)volume;(void)pitch;abort();
}
int dnd_audio_backend_play_aram(unsigned slot,unsigned address,unsigned length,unsigned rate,
                               bool loop,float volume,float pitch){
    assert(!slot && !effect.flags && length==512 && rate==16000 && volume==0.125f && pitch==1);
    dnd_audio_aram_start_pcm8(&effect,address,length,loop);
    return 1;
}
int dnd_audio_backend_playing(unsigned slot){assert(!slot);return !!effect.flags;}
void dnd_audio_backend_stop(unsigned slot){assert(!slot);effect.flags=0;}

static void check_effect(void){
    int data=dnd_aram_allocate(544);
    unsigned base=slots[locate(data)].offset;
    assert(!dnd_audio_aram_create_pcm8(data,513,16000));
    int clip=dnd_audio_aram_create_pcm8(data,512,16000);
    assert(clip && dnd_audio_stat(clip,8)==0 && dnd_audio_stat(clip,4)==512);
    dnd_aram_dispose(data);
    for(unsigned i=0;i<1024;i++){
        int channel=dnd_audio_play(clip,0,0.125f,1);
        assert(channel && (effect.flags&VOICE_ONCE) && (effect.flags&DND_RESIDENT));
        assert(effect.buf_curr==base && effect.buf_start==base+512 && effect.buf_end==base+543);
        assert(music.voice && voice.buf_curr*2==music.address);
        dnd_audio_voice_stop(channel);
    }
    assert(dnd_audio_play(clip,1,0.125f,1) && (effect.flags&VOICE_LOOP));
    assert(effect.buf_start==base && effect.buf_end==base+511);
    dnd_audio_dispose(clip);
    assert(!effect.flags && dnd_aram_stat(1)==8192);
}

/* Compare against one linear decode with nonzero predictor history, including
 * partial codec frames, two-page boundaries and short loops after long intros. */
static void check_range(unsigned start,unsigned end){
    enum { frames=19003, bytes=(frames+27)/28*32 };
    int token=dnd_aram_allocate(bytes);
    assert(token);
    unsigned char *data=memory+slots[locate(token)].offset;
    for(unsigned i=0;i<bytes;i++)data[i]=i%8?(i*191+i/13)&255:0x73;
    assert(dnd_audio_aram_play_loop(token,3,frames,32000,96,start,end));
    dnd_aram_dispose(token);
    DndAudioSource source=music.stream->source;
    DndAudioSpan span={.samples=frames,.interleave=8,.stride=16,.channel={0,8}};
    source.span=&span;source.samples=frames;source.data=data;source.size=bytes;
    unsigned char linear[frames*4];
    DndAudioDecoder decoder;
    dnd_audio_decoder_init(&decoder,&source,false);
    assert(dnd_audio_decode(&decoder,linear,frames)==frames);
    for(unsigned at=0;at<end+3*(end-start)+1152;){
        unsigned count=at?PCM_BLOCK:2*PCM_BLOCK;
        if(at)callback(&voice,VOICE_STATE_STREAM);
        for(unsigned i=0;i<count;i+=4,at++){
            unsigned frame=at<end?at:start+(at-end)%(end-start);
            assert(!memcmp(music.stream->pcm+i,linear+4*frame,4));
        }
    }
    assert(!dnd_audio_aram_underruns());
    dnd_audio_aram_stop();
    assert(!dnd_aram_stat(1));
}

int main(void){
    assert(dnd_aram_initialize(1024*1024));
    int token=dnd_aram_allocate(8192);
    assert(!dnd_audio_aram_play_at(token,-32,1,1024,32000,96,0,1024));
    assert(!dnd_audio_aram_play_at(token,17,1,1024,32000,96,0,1024));
    assert(!dnd_audio_aram_play_at(token,4096,2,1025,32000,96,0,1025));
    assert(dnd_audio_aram_play_at(token,4096,2,1024,32000,96,9,1024));
    assert(music.address==slots[locate(token)].offset+4096 && voice.buf_start==music.address/2+18);
    check_effect();
    dnd_audio_aram_stop();
    assert(token && !dnd_audio_aram_play(token,2,2049,32000,96));
    assert(!dnd_audio_aram_play(token,3,7169,32000,96));
    assert(!dnd_audio_aram_play(token,4,1024,32000,96));
    assert(!dnd_audio_aram_play_loop(token,2,2048,32000,96,-1,50));
    assert(!dnd_audio_aram_play_loop(token,2,2048,32000,96,10,10));
    assert(!dnd_audio_aram_play_loop(token,2,2048,32000,96,100,99));
    assert(!dnd_audio_aram_play_loop(token,2,2048,32000,96,10,2049));
    for(unsigned ch=1;ch<=2;ch++){
        assert(dnd_audio_aram_play_loop(token,ch,2048,32000,96,145,1547));
        assert(!callback && !music.stream && (voice.flags&DND_RESIDENT));
        assert(voice.buf_curr*2==music.address && voice.buf_start==voice.buf_curr+ch*145);
        assert(voice.buf_end+1==voice.buf_curr+ch*1547);
        dnd_audio_aram_stop();
    }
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
    check_range(1,2);
    check_range(17,3251);
    check_range(3583,3585);
    check_range(3577,7167);
    check_range(3584,7168);
    check_range(3591,7169);
    check_range(14000,14001);
    check_range(15005,19003);
    check_range(4027,18555);
    check_range(0,9197);
    puts("ARAM music address, ownership, failure cleanup, streaming and loop boundaries passed.");
}
