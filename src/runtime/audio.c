/* Sound for both of the game's audio paths:
 *   - the Java AudioManager (MediaPlayer per slot), reached through JNI
 *   - OpenSL ES (SLPlayerManager), reached through slCreateEngine
 * Both map onto one host voice model: an asset decoded to 16-bit stereo
 * 44.1 kHz PCM (decode.c), mixed by an SDL3 audio stream callback. */
#include "runtime.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* decode.c: decode an mp3/ogg asset to interleaved s16 stereo 44100 Hz */
int16_t *audio_decode(const uint8_t *data, size_t len, const char *name, uint32_t *frames);

typedef struct {
    int used;
    char name[256];
    int16_t *pcm; uint32_t frames;
    uint32_t pos;             /* frame position */
    int playing, paused, loop;
    float volume;
} Voice;

#define MAX_VOICES 256
static Voice voices[MAX_VOICES];
static SDL_Mutex *alock;
static SDL_AudioStream *stream;

/* decoded PCM cache, shared by voices playing the same asset */
typedef struct { char name[256]; int16_t *pcm; uint32_t frames; } Cached;
static Cached cache[512];
static int ncache;

static void load_pcm(Voice *v)
{
    for (int i = 0; i < ncache; i++)
        if (!strcmp(cache[i].name, v->name)) { v->pcm = cache[i].pcm; v->frames = cache[i].frames; return; }
    size_t n = 0;
    uint8_t *d = apk_read(v->name, &n);
    if (!d) {
        /* SLPlayer names .aif files; the APK has .mp3 */
        char alt[256]; snprintf(alt, sizeof alt, "%s", v->name);
        char *dot = strrchr(alt, '.');
        if (dot) { strcpy(dot, ".mp3"); d = apk_read(alt, &n); }
    }
    if (!d) { LOG("audio: %s not in APK", v->name); return; }
    v->pcm = audio_decode(d, n, v->name, &v->frames);
    free(d);
    if (v->pcm) LOG("audio: decoded %s (%.1f s)", v->name, v->frames / 44100.0);
    if (ncache < 512) { snprintf(cache[ncache].name, 256, "%s", v->name); cache[ncache].pcm = v->pcm; cache[ncache].frames = v->frames; ncache++; }
}

static void SDLCALL mix(void *ud, SDL_AudioStream *s, int additional, int total)
{
    (void)ud; (void)total;
    int frames = additional / 4;
    if (frames <= 0) return;
    static float *acc; static int cap;
    static int16_t *out;
    if (frames > cap) { cap = frames; acc = (float *)realloc(acc, (size_t)cap * 8); out = (int16_t *)realloc(out, (size_t)cap * 4); }
    memset(acc, 0, (size_t)frames * 8);
    SDL_LockMutex(alock);
    for (int i = 0; i < MAX_VOICES; i++) {
        Voice *v = &voices[i];
        if (!v->used || !v->playing || v->paused) continue;
        for (int f = 0; f < frames; f++) {
            if (v->pos >= v->frames) {
                if (v->loop && v->frames) v->pos = 0;
                else { v->playing = 0; v->pos = v->frames; break; }
            }
            if (v->pcm) {
                acc[f * 2] += v->pcm[v->pos * 2] * v->volume;
                acc[f * 2 + 1] += v->pcm[v->pos * 2 + 1] * v->volume;
            }
            v->pos++;
        }
    }
    SDL_UnlockMutex(alock);
    for (int f = 0; f < frames * 2; f++) {
        float x = acc[f];
        out[f] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
    }
    SDL_PutAudioStreamData(s, out, frames * 4);
}

void audio_init(int muted)
{
    alock = SDL_CreateMutex();
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, 44100};
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, mix, NULL);
    if (!stream) { LOG("audio: no output device (%s); running silent", SDL_GetError()); return; }
    if (muted) SDL_SetAudioStreamGain(stream, 0.0f);
    SDL_ResumeAudioStreamDevice(stream);
}

static int voice_new(const char *name)
{
    SDL_LockMutex(alock);
    for (int i = 1; i < MAX_VOICES; i++) if (!voices[i].used) {
        memset(&voices[i], 0, sizeof voices[i]);
        voices[i].used = 1;
        voices[i].volume = 1.0f;
        snprintf(voices[i].name, sizeof voices[i].name, "%s", name);
        SDL_UnlockMutex(alock);
        load_pcm(&voices[i]);
        return i;
    }
    SDL_UnlockMutex(alock);
    LOG("audio: out of voices");
    return 0;
}
static void voice_free(int i) { if (i > 0 && i < MAX_VOICES) { SDL_LockMutex(alock); voices[i].used = 0; SDL_UnlockMutex(alock); } }
static Voice *V(int i) { return i > 0 && i < MAX_VOICES && voices[i].used ? &voices[i] : NULL; }
static uint32_t ms_of(uint32_t frames) { return (uint32_t)((uint64_t)frames * 1000 / 44100); }

/* ---- Java AudioManager: static methods on numbered slots ---------------- */
typedef struct { uint64_t a[8]; int n; } JArgs;
static int slot_voice[1024];

void audio_call(const char *m, JArgs *a, uint64_t *ret)
{
    uint32_t id = (uint32_t)a->a[0];
    int vi = id < 1024 ? slot_voice[id] : 0;
    Voice *v = V(vi);
    *ret = 0;
    if (!strcmp(m, "init") || !strcmp(m, "setup")) { *ret = 1; return; }
    if (!strcmp(m, "release")) {
        if (a->n == 0) { for (int i = 0; i < 1024; i++) { voice_free(slot_voice[i]); slot_voice[i] = 0; } }
        else if (id < 1024) { voice_free(vi); slot_voice[id] = 0; }
        return;
    }
    if (!strcmp(m, "set")) {
        /* set(int slot, String path): path is relative to assets/ */
        extern const char *jni_string(uint64_t h);
        char full[300]; snprintf(full, sizeof full, "assets/%s", jni_string(a->a[1]));
        if (id < 1024) { voice_free(vi); slot_voice[id] = voice_new(full); }
        *ret = 1;
        return;
    }
    if (!v) return;
    SDL_LockMutex(alock);
    if (!strcmp(m, "play")) { if (!v->paused && !v->playing) v->pos = 0; v->playing = 1; v->paused = 0; }
    else if (!strcmp(m, "stop")) { v->playing = 0; v->paused = 0; v->pos = 0; }
    else if (!strcmp(m, "pause")) { v->paused = 1; }
    else if (!strcmp(m, "isPlaying")) *ret = v->playing && !v->paused;
    else if (!strcmp(m, "setLoop")) v->loop = a->a[1] != 0;
    else if (!strcmp(m, "getLoop")) *ret = (uint64_t)v->loop;
    else if (!strcmp(m, "setVolume")) { uint32_t u = (uint32_t)a->a[1]; memcpy(&v->volume, &u, 4); }
    else if (!strcmp(m, "getVolume")) { uint32_t u; memcpy(&u, &v->volume, 4); *ret = u; }
    else if (!strcmp(m, "getDuration")) *ret = ms_of(v->frames);
    else if (!strcmp(m, "getCurrentPosition")) *ret = ms_of(v->pos);
    else if (!strcmp(m, "setSeek")) { v->pos = (uint32_t)((uint64_t)(uint32_t)a->a[1] * 44100 / 1000); if (v->pos > v->frames) v->pos = v->frames; }
    else LOG("audio: AudioManager.%s not handled", m);
    SDL_UnlockMutex(alock);
}

/* ---- OpenSL ES -------------------------------------------------------------
 * Objects live in guest memory as: [itf ptr] -> vtable of thunk addresses.
 * Each object gets one guest block: word 0 = SLObjectItf vtable pointer, and
 * further words point to the Play/Seek/Volume vtables; word 8 holds the voice. */
#define IMP(name) void imp_##name(CPU *c)
static uint32_t iid_engine, iid_play, iid_seek, iid_volume, iid_bufq, iid_effectsend, iid_reverb;
static uint32_t vt_object, vt_engine, vt_play, vt_seek, vt_volume, vt_dummy;

uint32_t sles_iid(const char *name)
{
    /* the import is a variable holding a pointer to a 16-byte id */
    uint32_t var = galloc_static(4), id = galloc_static(16);
    st32(var, id);
    if (!strcmp(name, "SL_IID_ENGINE")) iid_engine = id;
    else if (!strcmp(name, "SL_IID_PLAY")) iid_play = id;
    else if (!strcmp(name, "SL_IID_SEEK")) iid_seek = id;
    else if (!strcmp(name, "SL_IID_VOLUME")) iid_volume = id;
    else if (!strcmp(name, "SL_IID_BUFFERQUEUE")) iid_bufq = id;
    else if (!strcmp(name, "SL_IID_EFFECTSEND")) iid_effectsend = id;
    else if (!strcmp(name, "SL_IID_ENVIRONMENTALREVERB")) iid_reverb = id;
    return var;
}

/* object layout (guest): +0 itf self pointer target (vtable ptr), +4 kind, +8 voice,
 * +12 engine itf (vt_engine ptr), +16 play itf, +20 seek itf, +24 volume itf, +28 dummy itf */
enum { O_ENGINE = 1, O_MIX, O_PLAYER };
static uint32_t obj_of(uint32_t itf)
{
    /* every interface pointer is the address of a word inside the object block */
    uint32_t vt = ld32(itf);
    if (vt == vt_object) return itf;
    if (vt == vt_engine) return itf - 12;
    if (vt == vt_play) return itf - 16;
    if (vt == vt_seek) return itf - 20;
    if (vt == vt_volume) return itf - 24;
    return itf - 28;
}
static uint32_t sl_new(int kind)
{
    uint32_t o = galloc_static(32);
    st32(o, vt_object); st32(o + 4, (uint32_t)kind);
    st32(o + 12, vt_engine); st32(o + 16, vt_play); st32(o + 20, vt_seek); st32(o + 24, vt_volume); st32(o + 28, vt_dummy);
    return o;
}
#define SL_OK 0
static void sl_ok(CPU *c) { c->r[0] = SL_OK; }
static void sl_GetInterface(CPU *c)
{
    uint32_t o = obj_of(c->r[0]), iid = c->r[1], out = c->r[2];
    if (getenv("FROG_SLDEBUG")) LOG("SLES: GetInterface kind %u iid %s", ld32(o + 4), iid == iid_engine ? "ENGINE" : iid == iid_play ? "PLAY" : iid == iid_seek ? "SEEK" : iid == iid_volume ? "VOLUME" : iid == iid_bufq ? "BUFFERQUEUE" : iid == iid_effectsend ? "EFFECTSEND" : iid == iid_reverb ? "REVERB" : "?");
    uint32_t itf = iid == iid_engine ? o + 12 : iid == iid_play ? o + 16 : iid == iid_seek ? o + 20 : iid == iid_volume ? o + 24 : o + 28;
    st32(out, itf);
    c->r[0] = SL_OK;
}
static void sl_GetState(CPU *c) { st32(c->r[1], 2 /* SL_OBJECT_STATE_REALIZED */); c->r[0] = SL_OK; }
static void sl_Destroy(CPU *c)
{
    uint32_t o = obj_of(c->r[0]);
    if (getenv("FROG_SLDEBUG")) LOG("SLES: Destroy kind %u voice %u", ld32(o + 4), ld32(o + 8));
    if (ld32(o + 4) == O_PLAYER) voice_free((int)ld32(o + 8));
}

/* CreateAudioPlayer(self, SLObjectItf *pPlayer, SLDataSource *src, SLDataSink *snk, n, ids, req)
 * Data source: { void *pLocator, void *pFormat }; locator kinds handled:
 * SL_DATALOCATOR_URI (1): { u32 kind, char *uri }
 * SL_DATALOCATOR_ANDROIDFD (0x800007BC): { u32 kind, i32 fd, i64 offset, i64 length } */
static void sl_CreateAudioPlayer(CPU *c)
{
    uint32_t out = c->r[1], src = c->r[2];
    uint32_t loc = ld32(src), kind = ld32(loc);
    char name[300] = "";
    if (kind == 1) {
        const char *uri = gstr(ld32(loc + 4));
        if (!strncmp(uri, "file:///android_asset/", 22)) uri += 22;
        snprintf(name, sizeof name, "assets/%s", uri);
    } else if (kind == 0x800007BCu) {
        extern const char *asset_name_for_fd(uint32_t fd);
        const char *n = asset_name_for_fd(ld32(loc + 4));
        snprintf(name, sizeof name, "%s", n ? n : "");
    } else {
        LOG("SLES: unsupported data locator %08X", kind);
    }
    if (getenv("FROG_SLDEBUG")) LOG("SLES: CreateAudioPlayer locator %08X '%s'", kind, name);
    uint32_t o = sl_new(O_PLAYER);
    st32(o + 8, name[0] ? (uint32_t)voice_new(name) : 0);
    st32(out, o);
    c->r[0] = SL_OK;
}
static void sl_CreateOutputMix(CPU *c) { st32(c->r[1], sl_new(O_MIX)); c->r[0] = SL_OK; }

static Voice *pv(CPU *c) { return V((int)ld32(obj_of(c->r[0]) + 8)); }
/* SL_PLAYSTATE_STOPPED 1, PAUSED 2, PLAYING 3 */
static void play_SetPlayState(CPU *c)
{
    Voice *v = pv(c);
    if (v) {
        SDL_LockMutex(alock);
        if (c->r[1] == 3) { if (!v->playing) v->pos = v->paused ? v->pos : 0; v->playing = 1; v->paused = 0; if (v->pos >= v->frames) v->pos = 0; }
        else if (c->r[1] == 2) { v->paused = 1; }
        else { v->playing = 0; v->paused = 0; v->pos = 0; }
        SDL_UnlockMutex(alock);
    }
    c->r[0] = SL_OK;
}
static void play_dbg(CPU *c) { if (getenv("FROG_SLDEBUG")) LOG("SLES: %s r1 %08X r2 %08X lr %08X", g_thunk_name, c->r[1], c->r[2], c->r[14]); c->r[0] = SL_OK; }
static void play_GetPlayState(CPU *c) { Voice *v = pv(c); st32(c->r[1], v && v->playing ? (v->paused ? 2 : 3) : 1); c->r[0] = SL_OK; }
static void play_GetDuration(CPU *c) { Voice *v = pv(c); st32(c->r[1], v ? ms_of(v->frames) : 0xFFFFFFFFu); c->r[0] = SL_OK; }
static void play_GetPosition(CPU *c) { Voice *v = pv(c); st32(c->r[1], v ? ms_of(v->pos) : 0); c->r[0] = SL_OK; }
static void seek_SetPosition(CPU *c) { Voice *v = pv(c); if (v) v->pos = (uint32_t)((uint64_t)c->r[1] * 44100 / 1000); c->r[0] = SL_OK; }
static void seek_SetLoop(CPU *c) { Voice *v = pv(c); if (v) v->loop = c->r[1] != 0; c->r[0] = SL_OK; }
/* millibels: 0 = full, -9600 ~ silence */
static void vol_SetVolumeLevel(CPU *c)
{
    Voice *v = pv(c);
    int16_t mb = (int16_t)c->r[1];
    if (v) v->volume = mb <= -9600 ? 0.0f : powf(10.0f, mb / 2000.0f);
    c->r[0] = SL_OK;
}
static void vol_GetVolumeLevel(CPU *c) { Voice *v = pv(c); st16(c->r[1], (uint16_t)(int16_t)(v && v->volume > 0 ? 2000.0f * log10f(v->volume) : -9600)); c->r[0] = SL_OK; }
static void vol_GetMaxVolumeLevel(CPU *c) { st16(c->r[1], 0); c->r[0] = SL_OK; }
static void sl_unhandled(CPU *c)
{
    LOG("SLES: unhandled %s (itf %08X, obj kind %u, r1 %08X, lr %08X)", g_thunk_name, c->r[0], ld32(obj_of(c->r[0]) + 4), c->r[1], c->r[14]);
    c->r[0] = SL_OK;
}

static uint32_t vtable(const char *prefix, int n, const struct { int i; GuestFn f; } *impl, int nimpl)
{
    uint32_t vt = galloc_static((uint32_t)n * 4);
    for (int i = 0; i < n; i++) {
        GuestFn f = sl_unhandled;
        for (int k = 0; k < nimpl; k++) if (impl[k].i == i) f = impl[k].f;
        char *nm = (char *)malloc(48);
        snprintf(nm, 48, "%s#%d", prefix, i);
        st32(vt + 4 * (uint32_t)i, thunk_new(nm, f));
    }
    return vt;
}

static void sles_init(void)
{
    static const struct { int i; GuestFn f; } o[] = {{0, sl_ok}, {1, sl_ok}, {2, sl_GetState}, {3, sl_GetInterface}, {4, sl_ok}, {5, sl_ok}, {6, sl_Destroy}};
    static const struct { int i; GuestFn f; } e[] = {{2, sl_CreateAudioPlayer}, {7, sl_CreateOutputMix}};
    static const struct { int i; GuestFn f; } p[] = {{0, play_SetPlayState}, {1, play_GetPlayState}, {2, play_GetDuration}, {3, play_GetPosition}, {4, play_dbg}, {5, play_dbg}};
    static const struct { int i; GuestFn f; } s[] = {{0, seek_SetPosition}, {1, seek_SetLoop}};
    static const struct { int i; GuestFn f; } v[] = {{0, vol_SetVolumeLevel}, {1, vol_GetVolumeLevel}, {2, vol_GetMaxVolumeLevel}, {3, sl_ok}};
    vt_object = vtable("SLObject", 10, (void *)o, 7);
    vt_engine = vtable("SLEngine", 12, (void *)e, 2);
    vt_play = vtable("SLPlay", 12, (void *)p, 6);
    vt_seek = vtable("SLSeek", 3, (void *)s, 2);
    vt_volume = vtable("SLVolume", 9, (void *)v, 4);
    /* any other interface (EnvironmentalReverb has 22 methods; the game calls
     * #20 SetEnvironmentalReverbProperties on the output mix): log and succeed */
    static const struct { int i; GuestFn f; } r[] = {{20, sl_ok}}; /* reverb properties: accepted, not applied */
    vt_dummy = vtable("SLOther", 40, (void *)r, 1);
}

/* slCreateEngine(SLObjectItf *pEngine, n, options, nIfs, ids, required) */
IMP(slCreateEngine)
{
    if (!vt_object) sles_init();
    uint32_t o = sl_new(O_ENGINE);
    st32(c->r[0], o);
    c->r[0] = SL_OK;
}

/* ---- MD5 for the Java Hash.md5 shim (RFC 1321) ---- */
void md5_hex(const uint8_t *msg, size_t len, char out[33])
{
    static const uint32_t K[64] = {
        0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
        0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
        0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
        0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
        0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
        0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
        0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
        0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
    static const int R[64] = {7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
                              4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
    uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    size_t n = ((len + 8) / 64 + 1) * 64;
    uint8_t *m = (uint8_t *)calloc(n, 1);
    memcpy(m, msg, len);
    m[len] = 0x80;
    uint64_t bits = (uint64_t)len * 8;
    memcpy(m + n - 8, &bits, 8);
    for (size_t off = 0; off < n; off += 64) {
        uint32_t w[16];
        memcpy(w, m + off, 64);
        uint32_t a = h[0], b = h[1], cc = h[2], d = h[3];
        for (int i = 0; i < 64; i++) {
            uint32_t f; int g;
            if (i < 16) { f = (b & cc) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & cc); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ cc ^ d; g = (3 * i + 5) % 16; }
            else { f = cc ^ (b | ~d); g = (7 * i) % 16; }
            uint32_t t = d; d = cc; cc = b;
            uint32_t x = a + f + K[i] + w[g];
            b = b + ((x << R[i]) | (x >> (32 - R[i])));
            a = t;
        }
        h[0] += a; h[1] += b; h[2] += cc; h[3] += d;
    }
    free(m);
    const uint8_t *hb = (const uint8_t *)h;
    for (int i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02x", hb[i]);
}
