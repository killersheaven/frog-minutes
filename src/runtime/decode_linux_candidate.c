/* RECOMPILED BY KILLERS' HEAVEN, 2026.
 * Linux host audio decoder using the installed libsndfile public ABI.
 * API contract: https://libsndfile.github.io/libsndfile/api.html
 * Caller-owned memory only; no file lookup, asset extraction or caching.
 * Actual decode failures return NULL with a generic diagnostic.
 */
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#define PCM_LIMIT ((size_t)128*1024*1024)
typedef int64_t sf_count;
typedef struct SNDFILE_tag SNDFILE;
typedef struct {sf_count frames; int samplerate,channels,format,sections,seekable;} SFInfo;
typedef struct {
    sf_count (*length)(void*);
    sf_count (*seek)(sf_count,int,void*);
    sf_count (*read)(void*,sf_count,void*);
    sf_count (*write)(const void*,sf_count,void*);
    sf_count (*tell)(void*);
} SFVIO;
typedef struct {const uint8_t *bytes;sf_count len,pos;} Input;
extern void logf_(const char *fmt,...);
static sf_count length(void *u){return ((Input*)u)->len;}
static sf_count tell(void *u){return ((Input*)u)->pos;}
static sf_count seek_to(sf_count delta,int whence,void *u){
    Input *i=u;sf_count base;
    if(whence==SEEK_SET)base=0;else if(whence==SEEK_CUR)base=i->pos;else if(whence==SEEK_END)base=i->len;else return -1;
    if(delta < -base || delta > i->len-base)return -1;
    i->pos=base+delta;return i->pos;
}
static sf_count read_bytes(void *dst,sf_count count,void *u){
    Input *i=u;if(count<=0)return 0;
    if(count>i->len-i->pos)count=i->len-i->pos;
    if(count>0){memcpy(dst,i->bytes+i->pos,(size_t)count);i->pos+=count;}
    return count;
}
static sf_count write_unavailable(const void *src,sf_count n,void *u){(void)src;(void)n;(void)u;return 0;} /* read-only input */
int16_t *audio_decode(const uint8_t *data,size_t len,const char *name,uint32_t *frames){
    (void)name;
    if(!frames)return NULL;
    *frames=0;
    if(!data||!len||len>INT64_MAX)return NULL;
    void *lib=dlopen("libsndfile.so.1",RTLD_NOW|RTLD_LOCAL);
    if(!lib){logf_("Linux decoder unavailable: libsndfile.so.1");return NULL;}
    SNDFILE *(*open_virtual)(SFVIO*,int,SFInfo*,void*)=dlsym(lib,"sf_open_virtual");
    sf_count (*read_frames)(SNDFILE*,short*,sf_count)=dlsym(lib,"sf_readf_short");
    int (*sf_err)(SNDFILE*)=dlsym(lib,"sf_error");
    int (*close_file)(SNDFILE*)=dlsym(lib,"sf_close");
    SFInfo info={0};SFVIO vio={length,seek_to,read_bytes,write_unavailable,tell};Input in={data,(sf_count)len,0};
    SNDFILE *sf=NULL;uint8_t *pcm=NULL,*converted=NULL;int converted_len=0;
    int16_t *result=NULL;
    size_t used=0,cap=0;
    const char *reason="public decoder symbols";
    if(!open_virtual||!read_frames||!sf_err||!close_file)goto done;
    reason="unsupported audio input";
    sf=open_virtual(&vio,0x10,&info,&in); /* SFM_READ */
    if(!sf||info.samplerate<8000||info.samplerate>192000||(info.channels!=1&&info.channels!=2))goto done;
    reason="PCM read";
    short chunk[4096*2];
    for(;;){
        sf_count got=read_frames(sf,chunk,4096);
        if(got<0||got>4096)goto done;
        if(!got)break;
        size_t n=(size_t)got*(size_t)info.channels*sizeof(short);
        if(n>PCM_LIMIT-used)goto done;
        if(used+n>cap){
            size_t next=cap?cap:65536;
            while(next<used+n&&next<PCM_LIMIT/2)next*=2;
            if(next<used+n)next=used+n;
            uint8_t *q=realloc(pcm,next);if(!q)goto done;pcm=q;cap=next;
        }
        memcpy(pcm+used,chunk,n);used+=n;
    }
    if(sf_err(sf)!=0)goto done;
    reason="PCM conversion";
    if(!used||used>INT_MAX||(uint64_t)(used/(2u*(unsigned)info.channels))*44100u*4u/(unsigned)info.samplerate>PCM_LIMIT)goto done;
    SDL_AudioSpec src={.format=SDL_AUDIO_S16,.channels=info.channels,.freq=info.samplerate};
    SDL_AudioSpec dst={.format=SDL_AUDIO_S16LE,.channels=2,.freq=44100};
    if(!SDL_ConvertAudioSamples(&src,pcm,(int)used,&dst,&converted,&converted_len)||
       converted_len<=0||converted_len%4||(size_t)converted_len>PCM_LIMIT)goto done;
    result=malloc((size_t)converted_len);if(!result)goto done;
    memcpy(result,converted,(size_t)converted_len);*frames=(uint32_t)(converted_len/4);
done:
    if(!result)logf_("Linux decoder failed: %s",reason);
    if(converted)SDL_free(converted);
    free(pcm);if(sf)close_file(sf);dlclose(lib);
    return result;
}

