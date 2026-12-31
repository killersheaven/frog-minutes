/* RECOMPILED BY KILLERS' HEAVEN, 2026.
 * Host-only Android MediaCodec decoder candidate for caller-supplied bytes.
 * No filename lookup, caching, game data, or storage operations here.
 * Returns malloc-owned s16 stereo 44100 Hz PCM; null on explicit failure.
 * API 28+ NDK custom source; target device Android 13/API33.
 */
#include <media/NdkMediaDataSource.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/types.h>
#define MAX_PCM ((size_t)128*1024*1024)
extern void logf_(const char *fmt, ...);
typedef struct { const uint8_t *data; size_t len; } Input;
static ssize_t read_at(void *ud, off64_t off, void *dst, size_t n) {
    Input *i = ud;
    if (off < 0 || (uint64_t)off >= i->len) return -1;
    size_t remaining = i->len - (size_t)off;
    if (n > remaining) n = remaining;
    if (n > SSIZE_MAX) n = SSIZE_MAX;
    if (n) memcpy(dst, i->data + (size_t)off, n);
    return (ssize_t)n;
}
static ssize_t get_size(void *ud) { return (ssize_t)((Input *)ud)->len; }
static void close_input(void *ud) { (void)ud; } /* borrowed memory, caller owns */
static bool output_spec(AMediaCodec *codec, SDL_AudioSpec *spec) {
    AMediaFormat *fmt = AMediaCodec_getOutputFormat(codec);
    if (!fmt) return false;
    int32_t rate=0, channels=0, encoding=2;
    bool ok = AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_SAMPLE_RATE, &rate) &&
              AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channels);
    (void)AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_PCM_ENCODING, &encoding);
    AMediaFormat_delete(fmt);
    if (!ok || rate < 8000 || rate > 192000 || (channels != 1 && channels != 2)) return false;
    if (encoding == 2) spec->format = SDL_AUDIO_S16LE;
    else if (encoding == 4) spec->format = SDL_AUDIO_F32LE;
    else return false;
    spec->freq = rate; spec->channels = channels;
    return true;
}
int16_t *audio_decode(const uint8_t *data, size_t len, const char *name, uint32_t *frames) {
    (void)name; /* do not log potentially private filenames */
    if (!frames) return NULL;
    *frames=0;
    if (!data || !len || len > SSIZE_MAX) return NULL;
    Input input = {data,len};
    AMediaDataSource *source = AMediaDataSource_new();
    AMediaExtractor *extractor = AMediaExtractor_new();
    AMediaFormat *track = NULL;
    AMediaCodec *codec = NULL;
    bool started=false, sent_eos=false, got_eos=false, have_format=false;
    SDL_AudioSpec spec={0};
    uint8_t *pcm=NULL, *converted=NULL;
    size_t used=0, capacity=0;
    int converted_len=0;
    int16_t *result=NULL;
    const char *reason="input or extractor";
    if (!source || !extractor) goto done;
    AMediaDataSource_setUserdata(source,&input);
    AMediaDataSource_setReadAt(source,read_at);
    AMediaDataSource_setGetSize(source,get_size);
    AMediaDataSource_setClose(source,close_input);
    if (AMediaExtractor_setDataSourceCustom(extractor,source)!=AMEDIA_OK) goto done;
    reason="no supported audio track";
    for (size_t t=0;t<AMediaExtractor_getTrackCount(extractor);++t) {
        track=AMediaExtractor_getTrackFormat(extractor,t);
        if (!track) continue;
        const char *mime=NULL;
        if (AMediaFormat_getString(track,AMEDIAFORMAT_KEY_MIME,&mime) &&
            mime && !strncmp(mime,"audio/",6)) {
            codec=AMediaCodec_createDecoderByType(mime);
            if (codec && AMediaExtractor_selectTrack(extractor,t)==AMEDIA_OK) break;
            if (codec) { AMediaCodec_delete(codec); codec=NULL; }
        }
        AMediaFormat_delete(track); track=NULL;
    }
    if (!codec || !track) goto done;
    reason="codec configuration";
    AMediaFormat_setInt32(track,AMEDIAFORMAT_KEY_PCM_ENCODING,2);
    if (AMediaCodec_configure(codec,track,NULL,NULL,0)!=AMEDIA_OK ||
        AMediaCodec_start(codec)!=AMEDIA_OK) goto done;
    started=true;
    Uint64 start=SDL_GetTicks(), progress=start;
    reason="codec stream timeout or invalid output";
    while (!got_eos) {
        Uint64 now=SDL_GetTicks();
        if (now-progress>10000 || now-start>180000) goto done;
        if (!sent_eos) {
            ssize_t idx=AMediaCodec_dequeueInputBuffer(codec,0);
            if (idx>=0) {
                size_t cap=0; uint8_t *buf=AMediaCodec_getInputBuffer(codec,(size_t)idx,&cap);
                ssize_t n=AMediaExtractor_getSampleSize(extractor);
                if (n<0) {
                    if (AMediaCodec_queueInputBuffer(codec,(size_t)idx,0,0,0,AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM)!=AMEDIA_OK) goto done;
                    sent_eos=true;
                } else {
                    if (!buf || (size_t)n>cap ||
                        AMediaExtractor_readSampleData(extractor,buf,cap)!=n) goto done;
                    int64_t pts=AMediaExtractor_getSampleTime(extractor);
                    if (pts<0 || AMediaCodec_queueInputBuffer(codec,(size_t)idx,0,(size_t)n,(uint64_t)pts,0)!=AMEDIA_OK) goto done;
                    (void)AMediaExtractor_advance(extractor);
                }
                progress=SDL_GetTicks();
            } else if (idx!=AMEDIACODEC_INFO_TRY_AGAIN_LATER) goto done;
        }
        AMediaCodecBufferInfo info={0};
        ssize_t idx=AMediaCodec_dequeueOutputBuffer(codec,&info,10000);
        if (idx==AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            SDL_AudioSpec next={0};
            if (!output_spec(codec,&next) ||
                (used && (spec.format!=next.format || spec.freq!=next.freq || spec.channels!=next.channels))) goto done;
            spec=next; have_format=true; progress=SDL_GetTicks();
        } else if (idx>=0) {
            bool valid=true;
            if (!(info.flags&AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) && info.size>0) {
                size_t n=0; uint8_t *buf=AMediaCodec_getOutputBuffer(codec,(size_t)idx,&n);
                if (!have_format) { have_format=output_spec(codec,&spec); }
                if (!have_format || !buf || info.offset<0 || (size_t)info.offset>n ||
                    (size_t)info.size>n-(size_t)info.offset || (size_t)info.size>MAX_PCM-used) valid=false;
                if (valid && used+(size_t)info.size>capacity) {
                    size_t need=used+(size_t)info.size;
                    size_t next=capacity?capacity:65536;
                    while (next<need && next<MAX_PCM/2) next*=2;
                    if (next<need) next=need;
                    uint8_t *p=realloc(pcm,next);
                    if (!p) valid=false;
                    else { pcm=p; capacity=next; }
                }
                if (valid) { memcpy(pcm+used,buf+info.offset,(size_t)info.size); used+=(size_t)info.size; }
            } else if (info.size<0) valid=false;
            got_eos=(info.flags&AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM)!=0;
            if (AMediaCodec_releaseOutputBuffer(codec,(size_t)idx,false)!=AMEDIA_OK || !valid) goto done;
            progress=SDL_GetTicks();
        } else if (idx!=AMEDIACODEC_INFO_TRY_AGAIN_LATER && idx!=AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) goto done;
    }
    reason="audio format conversion";
    if (!have_format || !used || used>INT_MAX) goto done;
    size_t frame_bytes=(size_t)SDL_AUDIO_BYTESIZE(spec.format)*(size_t)spec.channels;
    if (!frame_bytes || used%frame_bytes || (uint64_t)(used/frame_bytes)*44100u*4u/spec.freq>MAX_PCM) goto done;
    SDL_AudioSpec dst={.format=SDL_AUDIO_S16LE,.channels=2,.freq=44100};
    if (!SDL_ConvertAudioSamples(&spec,pcm,(int)used,&dst,&converted,&converted_len) ||
        converted_len<=0 || converted_len%4 || (size_t)converted_len>MAX_PCM) goto done;
    result=malloc((size_t)converted_len);
    if (!result) goto done;
    memcpy(result,converted,(size_t)converted_len);
    *frames=(uint32_t)(converted_len/4);
done:
    if (!result) logf_("Android decoder failed: %s",reason);
    if (converted) SDL_free(converted);
    free(pcm);
    if (started) (void)AMediaCodec_stop(codec);
    if (codec) AMediaCodec_delete(codec);
    if (track) AMediaFormat_delete(track);
    if (extractor) AMediaExtractor_delete(extractor);
    if (source) AMediaDataSource_delete(source);
    return result;
}

