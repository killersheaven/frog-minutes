/* Minimal PNG decoder to RGBA8: bit depth 8 (and 1/2/4 for palette and gray),
 * all colour types, non-interlaced and Adam7. Stands in for Android's
 * BitmapFactory behind the TextureLoader shim. */
#include "runtime.h"
#include <stdlib.h>

static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

static uint8_t paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (uint8_t)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

static int unfilter(uint8_t *raw, int w, int h, int bpp_bits)
{
    size_t stride = ((size_t)w * bpp_bits + 7) / 8;
    int bpp = bpp_bits < 8 ? 1 : bpp_bits / 8;
    uint8_t *prev = NULL;
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw + y * (stride + 1);
        int f = row[0];
        uint8_t *cur = row + 1;
        for (size_t x = 0; x < stride; x++) {
            int a = x >= (size_t)bpp ? cur[x - bpp] : 0;
            int b = prev ? prev[x] : 0;
            int c = prev && x >= (size_t)bpp ? prev[x - bpp] : 0;
            switch (f) {
            case 0: break;
            case 1: cur[x] += (uint8_t)a; break;
            case 2: cur[x] += (uint8_t)b; break;
            case 3: cur[x] += (uint8_t)((a + b) >> 1); break;
            case 4: cur[x] += paeth(a, b, c); break;
            default: return 1;
            }
        }
        prev = cur;
    }
    return 0;
}

static void expand(const uint8_t *raw, int w, int h, int depth, int ctype,
                   const uint8_t *plte, const uint8_t *trns, int ntrns,
                   uint8_t *out, int ox0, int oy0, int dx, int dy, int fullw)
{
    int ch = ctype == 2 ? 3 : ctype == 4 ? 2 : ctype == 6 ? 4 : 1;
    size_t stride = ((size_t)w * ch * depth + 7) / 8;
    for (int y = 0; y < h; y++) {
        const uint8_t *row = raw + y * (stride + 1) + 1;
        for (int x = 0; x < w; x++) {
            uint8_t r, g, b, a = 255;
            if (depth < 8) {
                int per = 8 / depth;
                int v = (row[x / per] >> ((per - 1 - x % per) * depth)) & ((1 << depth) - 1);
                if (ctype == 3) {
                    r = plte[v * 3]; g = plte[v * 3 + 1]; b = plte[v * 3 + 2];
                    if (trns && v < ntrns) a = trns[v];
                } else {
                    r = g = b = (uint8_t)(v * 255 / ((1 << depth) - 1));
                }
            } else {
                const uint8_t *p = row + (size_t)x * ch * (depth / 8);
                int step = depth / 8; /* 16-bit: take the high byte */
                switch (ctype) {
                case 0: r = g = b = p[0]; break;
                case 2: r = p[0]; g = p[step]; b = p[2 * step]; break;
                case 3: r = plte[p[0] * 3]; g = plte[p[0] * 3 + 1]; b = plte[p[0] * 3 + 2];
                        if (trns && p[0] < ntrns) a = trns[p[0]]; break;
                case 4: r = g = b = p[0]; a = p[step]; break;
                default: r = p[0]; g = p[step]; b = p[2 * step]; a = p[3 * step]; break;
                }
            }
            uint8_t *o = out + ((size_t)(oy0 + y * dy) * fullw + (ox0 + x * dx)) * 4;
            o[0] = r; o[1] = g; o[2] = b; o[3] = a;
        }
    }
}

uint8_t *png_decode(const uint8_t *d, size_t len, int *pw, int *ph)
{
    if (len < 33 || memcmp(d, "\x89PNG\r\n\x1a\n", 8)) return NULL;
    int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0, ntrns = 0;
    const uint8_t *plte = NULL, *trns = NULL;
    uint8_t *idat = NULL;
    size_t idlen = 0;
    for (size_t p = 8; p + 12 <= len;) {
        uint32_t n = be32(d + p);
        const uint8_t *type = d + p + 4, *body = d + p + 8;
        if (p + 12 + n > len) break;
        if (!memcmp(type, "IHDR", 4)) {
            w = (int)be32(body); h = (int)be32(body + 4); depth = body[8]; ctype = body[9]; interlace = body[12];
        } else if (!memcmp(type, "PLTE", 4)) {
            plte = body;
        } else if (!memcmp(type, "tRNS", 4)) {
            trns = body; ntrns = (int)n;
        } else if (!memcmp(type, "IDAT", 4)) {
            idat = (uint8_t *)realloc(idat, idlen + n);
            memcpy(idat + idlen, body, n);
            idlen += n;
        } else if (!memcmp(type, "IEND", 4)) {
            break;
        }
        p += 12 + n;
    }
    if (!w || !h || !idat || idlen < 6 || (ctype == 3 && !plte)) { free(idat); return NULL; }
    int ch = ctype == 2 ? 3 : ctype == 4 ? 2 : ctype == 6 ? 4 : 1;
    int bpp_bits = ch * depth;

    static const int sx[7] = {0,4,0,2,0,1,0}, sy[7] = {0,0,4,0,2,0,1};
    static const int dx[7] = {8,8,4,4,2,2,1}, dy[7] = {8,8,8,4,4,2,2};
    int passes = interlace ? 7 : 1;
    size_t total = 0;
    for (int i = 0; i < passes; i++) {
        int pw_ = interlace ? (w - sx[i] + dx[i] - 1) / dx[i] : w;
        int ph_ = interlace ? (h - sy[i] + dy[i] - 1) / dy[i] : h;
        if (pw_ > 0 && ph_ > 0) total += (size_t)ph_ * (((size_t)pw_ * bpp_bits + 7) / 8 + 1);
    }
    uint8_t *raw = (uint8_t *)malloc(total);
    /* skip the 2-byte zlib header; the adler32 trailer is ignored */
    if (inflate_raw(idat + 2, idlen - 2, raw, total)) { free(idat); free(raw); return NULL; }
    free(idat);
    uint8_t *out = (uint8_t *)malloc((size_t)w * h * 4);
    uint8_t *q = raw;
    for (int i = 0; i < passes; i++) {
        int pw_ = interlace ? (w - sx[i] + dx[i] - 1) / dx[i] : w;
        int ph_ = interlace ? (h - sy[i] + dy[i] - 1) / dy[i] : h;
        if (pw_ <= 0 || ph_ <= 0) continue;
        if (unfilter(q, pw_, ph_, bpp_bits)) { free(raw); free(out); return NULL; }
        expand(q, pw_, ph_, depth, ctype, plte, trns, ntrns, out,
               interlace ? sx[i] : 0, interlace ? sy[i] : 0, interlace ? dx[i] : 1, interlace ? dy[i] : 1, w);
        q += (size_t)ph_ * (((size_t)pw_ * bpp_bits + 7) / 8 + 1);
    }
    free(raw);
    *pw = w; *ph = h;
    return out;
}
