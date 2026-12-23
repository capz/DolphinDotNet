/* Optional single music voice. Only application code allocates and retains
 * ARAM. The audio callback never enters managed code or performs file I/O. */
#ifdef DND_ARAM_MUSIC
#include "dnd_aram.h"
#include "dnd_audio.h"
#include "dnd_audio_codec.h"
#include <limits.h>
#ifndef DND_ARAM_MUSIC_TEST
#include <malloc.h>
#endif
#include <stdlib.h>
#include <string.h>

#define DND_RESIDENT 0x80u
#ifndef DND_ARAM_MUSIC_TEST
#include "dnd-aesnd.inc"
#endif

enum { PAGE = 4096, PCM_BLOCK = 1152, STEREO_DSP = 3 };

typedef struct {
    unsigned char data[2][PAGE], pcm[2*PCM_BLOCK];
    DndAudioSource source;
    DndAudioSpan span;
    DndAudioDecoder decoder;
    ARQRequest dma;
    volatile int pending;
    unsigned current, end, next_offset;
    volatile unsigned underruns;
} MusicStream;

static struct {
    int token;
    unsigned rate, channels, loop_start, loop_end, bytes, address, volume;
    AESNDPB *voice;
    MusicStream *stream;
} music;

/* Split the last two pages evenly if necessary. A tiny tail must not
 * leave the decoder only a few samples to fetch the start of the loop. */
static unsigned page_size(unsigned offset) {
    unsigned left=music.bytes-offset;
    if(left<=PAGE)return left;
    if(left<2*PAGE)return ((left/2)+31)&~31u;
    return PAGE;
}

static void page_ready(ARQRequest *request) {
    MusicStream *s=music.stream;
    if(s && request==&s->dma)s->pending=0;
}

static void activate_page(MusicStream *s, unsigned index, unsigned offset) {
    unsigned length=page_size(offset);
    s->current=index;
    s->source.data=s->data[index];
    s->source.size=length;
    s->span.first=offset/16*14;
    s->span.samples=length/16*14;
    if(s->span.samples>music.loop_end-s->span.first)s->span.samples=music.loop_end-s->span.first;
    s->end=s->span.first+s->span.samples;
    unsigned next=offset+length;
    /* ARQ requires 32-byte alignment (28 stereo frames). The decoder
     * retains both the predictor history and any partially consumed frame. */
    if(next==music.bytes){
        if(music.loop_start>=s->span.first)return; /* Loop fits in this page. */
        next=music.loop_start/28*32;
    }
    s->next_offset=next;
    unsigned char *dst=s->data[index^1];
    unsigned count=page_size(next);
    DCInvalidateRange(dst,count);
    s->pending=1;
    ARQ_PostRequestAsync(&s->dma,0x41544d55u,ARQ_ARAMTOMRAM,ARQ_PRIO_HI,
                         music.address+next,MEM_VIRTUAL_TO_PHYSICAL(dst),count,page_ready);
}

static void decode_pcm(MusicStream *s,unsigned char *out,unsigned frames) {
    while(frames) {
        unsigned position=s->decoder.state.position;
        if(position==music.loop_end)position=music.loop_start;
        if(position<s->span.first || position>=s->end){
            if(s->pending){
                if(s->underruns<INT_MAX)s->underruns++;
                memset(out,0,frames*4);
                return;
            }
            unsigned index=s->current^1;
            DCInvalidateRange(s->data[index],page_size(s->next_offset));
            activate_page(s,index,s->next_offset);
        }
        unsigned n=s->end-position;
        if(n>frames)n=frames;
        if(!n || dnd_audio_decode(&s->decoder,out,n)!=n){
            if(s->underruns<INT_MAX)s->underruns++;
            memset(out,0,frames*4);
            return;
        }
        out+=n*4;frames-=n;
    }
}

static void stream_callback(AESNDPB *pb,u32 state) {
    if(state!=VOICE_STATE_STREAM)return;
    MusicStream *s=music.stream;
    decode_pcm(s,s->pcm,PCM_BLOCK/4);
    AESND_SetVoiceBuffer(pb,s->pcm,PCM_BLOCK);
}

static bool start_voice(void) {
    if(!dnd_audio_init())return false;
    MusicStream *s=music.stream;
    if(s){
        s->source.channels=2;
        s->source.samples=music.loop_end;
        s->source.loop_start=music.loop_start;
        s->source.loop_end=music.loop_end;
        s->source.has_loop=1;
        s->source.rate=music.rate;
        s->source.codec=1; /* AC_DSP in the pinned SDK. */
        s->source.span_count=1;s->source.span=&s->span;
        s->span.interleave=8;s->span.stride=16;s->span.channel[1]=8;
        /* Same Q11 prediction table as the offline encoder. */
        static const int coef[16]={0,0,2048,0,4096,-2048,3584,-1536,
                                   3072,-1024,1536,0,3840,-1824,1856,-896};
        for(int ch=0;ch<2;ch++)memcpy(s->source.coefficients[ch],coef,sizeof(coef));
        dnd_audio_decoder_init(&s->decoder,&s->source,true);
        activate_page(s,0,0);
        decode_pcm(s,s->pcm,sizeof(s->pcm)/4);
    }
    AESNDPB *pb=AESND_AllocateVoice(s?stream_callback:NULL);
    if(!pb)return false;
    music.voice=pb;
    AESND_SetVoiceFormat(pb,music.channels==1?VOICE_MONO16:VOICE_STEREO16);
    AESND_SetVoiceFrequency(pb,music.rate);
    AESND_SetVoiceVolume(pb,music.volume,music.volume);
    if(s){
        AESND_SetVoiceBuffer(pb,s->pcm,sizeof(s->pcm));
        AESND_SetVoiceStream(pb,true);
        AESND_SetVoiceStop(pb,false);
    }else{
        /* AESND's stock DSP accelerator wraps at an inclusive sample address.
         * Publish the held ARAM range atomically, bypassing MRAM refill. */
        u32 level;
        _CPU_ISR_Disable(level);
        pb->buf_curr=music.address>>1;
        pb->buf_start=pb->buf_curr+music.loop_start*music.channels;
        pb->buf_end=pb->buf_curr+music.loop_end*music.channels-1;
        pb->flags=(pb->flags&~VOICE_STOPPED)|VOICE_RUNNING|VOICE_LOOP|DND_RESIDENT;
        _CPU_ISR_Restore(level);
    }
    return true;
}

void dnd_audio_aram_start_pcm8(void *voice, unsigned address, unsigned length, bool loop) {
    AESNDPB *pb=voice;
    u32 level;
    _CPU_ISR_Disable(level);
    pb->buf_curr=address;
    pb->buf_start=loop?address:address+length;
    pb->buf_end=address+length-1+(loop?0:32);
    pb->flags=(pb->flags&~VOICE_STOPPED)|VOICE_RUNNING|DND_RESIDENT|(loop?VOICE_LOOP:VOICE_ONCE);
    _CPU_ISR_Restore(level);
}

void dnd_audio_aram_free_voice(void *voice) {
    AESNDPB *pb=voice;
    /* A DSP command in flight can write its flags back. Drain it before
     * freeing the voice or returning its ARAM range to the allocator. */
    u32 level;
    _CPU_ISR_Disable(level);
    while(__aesnddspinit && __aesndcurrvoice==pb->voiceno)
        _CPU_ISR_Flash(level);
    AESND_FreeVoice(pb);
    _CPU_ISR_Restore(level);
}

void dnd_audio_aram_stop(void) {
    if(music.voice)dnd_audio_aram_free_voice(music.voice);
    if(music.stream){
        while(music.stream->pending){}
        free(music.stream);
    }
    if(music.token)dnd_aram_release(music.token);
    memset(&music,0,sizeof(music));
}

int dnd_audio_aram_underruns(void) {
    return music.stream?(int)music.stream->underruns:0;
}

int dnd_audio_aram_play(int token,int format,int frames,int rate,int volume) {
    return dnd_audio_aram_play_loop(token,format,frames,rate,volume,0,frames);
}

int dnd_audio_aram_play_loop(int token,int format,int frames,int rate,int volume,int start,int end) {
    return dnd_audio_aram_play_at(token,0,format,frames,rate,volume,start,end);
}

int dnd_audio_aram_play_at(int token,int offset,int format,int frames,int rate,int volume,int start,int end) {
    if(music.token || offset<0 || (offset&31) || offset>=16*1024*1024 ||
       format<1 || format>STEREO_DSP || frames<1 || frames>16*1024*1024 ||
       start<0 || start>=end || end>frames ||
       rate<8000 || rate>48000 || volume<0 || volume>256)return 0;
    unsigned bytes=format==STEREO_DSP?(((frames+13)/14*16+31)&~31):frames*format*2;
    unsigned address=dnd_aram_hold_audio(token,offset+bytes);
    if(!address)return 0;
    music.token=token;music.address=address+offset;
    music.bytes=format==STEREO_DSP?((end+27u)/28)*32:bytes;
    music.rate=rate;music.channels=format==1?1:2;music.volume=volume;
    music.loop_start=start;music.loop_end=end;
    if(format==STEREO_DSP){
        music.stream=memalign(32,sizeof(MusicStream));
        if(!music.stream)goto fail;
        memset(music.stream,0,sizeof(MusicStream));
        int ticket=dnd_aram_request_memory(token,offset,music.stream->data[0],page_size(0),0,0);
        if(ticket<=0)goto fail;
        int result;
        do{result=dnd_aram_request_poll(ticket);}while(!result);
        if(result!=1)goto fail;
    }
    if(start_voice())return 1;
fail:
    dnd_audio_aram_stop();
    return 0;
}
#endif
