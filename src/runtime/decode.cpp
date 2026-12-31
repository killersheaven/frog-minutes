// Decodes the game's mp3 (and, where Windows has a Vorbis decoder, ogg) audio
// to s16 stereo 44.1 kHz with Media Foundation, which ships with Windows, so
// the port carries no third-party codec. Off Windows this returns silence.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern "C" void logf_(const char *fmt, ...);

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shlwapi.h>

static bool mf_ready()
{
    static int state = 0;
    if (state == 0) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        state = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE)) ? 1 : -1;
    }
    return state == 1;
}

extern "C" int16_t *audio_decode(const uint8_t *data, size_t len, const char *name, uint32_t *frames)
{
    *frames = 0;
    if (!mf_ready()) return nullptr;
    // each decoding thread needs COM
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IStream *mem = SHCreateMemStream(data, (UINT)len);
    IMFByteStream *bs = nullptr;
    IMFSourceReader *rd = nullptr;
    IMFAttributes *attr = nullptr;
    IMFMediaType *mt = nullptr;
    int16_t *out = nullptr;
    size_t cap = 0, n = 0; // n counts int16 samples
    UINT32 src_ch = 2, src_rate = 44100;
    if (!mem || FAILED(MFCreateMFByteStreamOnStream(mem, &bs))) goto done;
    {
        // help MF pick the parser for formats it sniffs poorly
        IMFAttributes *ba = nullptr;
        if (SUCCEEDED(bs->QueryInterface(IID_PPV_ARGS(&ba)))) {
            const char *dot = strrchr(name, '.');
            ba->SetString(MF_BYTESTREAM_CONTENT_TYPE, dot && !_stricmp(dot, ".ogg") ? L"audio/ogg" : L"audio/mpeg");
            ba->Release();
        }
    }
    MFCreateAttributes(&attr, 1);
    if (FAILED(MFCreateSourceReaderFromByteStream(bs, attr, &rd))) goto done;
    // ask for 16-bit PCM at the source's own rate and channel count; converted below
    MFCreateMediaType(&mt);
    mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    mt->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    mt->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (FAILED(rd->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, mt))) goto done;
    {
        IMFMediaType *cur = nullptr;
        if (SUCCEEDED(rd->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur))) {
            cur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &src_ch);
            cur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &src_rate);
            cur->Release();
        }
    }
    for (;;) {
        DWORD flags = 0;
        IMFSample *s = nullptr;
        if (FAILED(rd->ReadSample((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, &s))) break;
        if (s) {
            IMFMediaBuffer *b = nullptr;
            if (SUCCEEDED(s->ConvertToContiguousBuffer(&b))) {
                BYTE *p; DWORD bl = 0;
                if (SUCCEEDED(b->Lock(&p, nullptr, &bl))) {
                    size_t add = bl / 2;
                    if (n + add > cap) { cap = (n + add) * 2; out = (int16_t *)realloc(out, cap * 2); }
                    memcpy(out + n, p, bl);
                    n += add;
                    b->Unlock();
                }
                b->Release();
            }
            s->Release();
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
done:
    if (mt) mt->Release();
    if (rd) rd->Release();
    if (attr) attr->Release();
    if (bs) bs->Release();
    if (mem) mem->Release();
    if (!out) { logf_("audio: could not decode %s", name); return nullptr; }
    // convert to stereo 44100 Hz (linear interpolation; the game's audio is 22.05/44.1 kHz)
    if (src_ch < 1) src_ch = 1;
    size_t in_frames = n / src_ch;
    size_t out_frames = src_rate == 44100 ? in_frames : (size_t)((double)in_frames * 44100 / src_rate);
    int16_t *res = (int16_t *)malloc(out_frames * 4 + 4);
    for (size_t f = 0; f < out_frames; f++) {
        double pos = src_rate == 44100 ? (double)f : (double)f * src_rate / 44100;
        size_t i0 = (size_t)pos, i1 = i0 + 1 < in_frames ? i0 + 1 : i0;
        double t = pos - (double)i0;
        for (int ch = 0; ch < 2; ch++) {
            int sc = src_ch == 1 ? 0 : ch;
            double a = out[i0 * src_ch + sc], b = out[i1 * src_ch + sc];
            res[f * 2 + ch] = (int16_t)(a + (b - a) * t);
        }
    }
    free(out);
    *frames = (uint32_t)out_frames;
    return res;
}
#else
extern "C" int16_t *audio_decode(const uint8_t *, size_t, const char *name, uint32_t *frames)
{
    *frames = 0;
    logf_("audio: no decoder on this platform for %s", name);
    return nullptr;
}
#endif
