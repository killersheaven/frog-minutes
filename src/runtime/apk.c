/* Reads files straight out of the user's APK (a zip). No game data is ever
 * extracted to disk. Includes a small raw-DEFLATE decoder (RFC 1951), also
 * used by png.c. */
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>

/* ---- inflate ---------------------------------------------------------- */
typedef struct {
    const uint8_t *src; size_t srclen, pos;
    uint32_t bitbuf; int bitcnt;
    uint8_t *dst; size_t dstlen, out;
    int err;
} Inf;

static int bits(Inf *s, int need)
{
    uint32_t v = s->bitbuf;
    while (s->bitcnt < need) {
        if (s->pos >= s->srclen) { s->err = 1; return 0; }
        v |= (uint32_t)s->src[s->pos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = v >> need;
    s->bitcnt -= need;
    return (int)(v & ((1u << need) - 1));
}

typedef struct { short count[16], symbol[288]; } Huff;

static int decode(Inf *s, const Huff *h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= bits(s, 1);
        int count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
        if (s->err) return -1;
    }
    s->err = 1;
    return -1;
}

static void build(Huff *h, const short *length, int n)
{
    short offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[length[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (int len = 1; len < 15; len++) offs[len + 1] = offs[len] + h->count[len];
    for (int i = 0; i < n; i++) if (length[i]) h->symbol[offs[length[i]]++] = (short)i;
}

static const short lbase[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const short lext[]  = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const short dbase[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const short dext[]  = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

static int codes(Inf *s, const Huff *lc, const Huff *dc)
{
    for (;;) {
        int sym = decode(s, lc);
        if (s->err) return 1;
        if (sym < 256) {
            if (s->out >= s->dstlen) return 1;
            s->dst[s->out++] = (uint8_t)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            sym -= 257;
            if (sym >= 29) return 1;
            size_t len = (size_t)lbase[sym] + (size_t)bits(s, lext[sym]);
            int ds = decode(s, dc);
            if (ds < 0 || ds >= 30) return 1;
            size_t dist = (size_t)dbase[ds] + (size_t)bits(s, dext[ds]);
            if (s->err || dist > s->out || s->out + len > s->dstlen) return 1;
            for (size_t i = 0; i < len; i++, s->out++) s->dst[s->out] = s->dst[s->out - dist];
        }
    }
}

int inflate_raw(const uint8_t *src, size_t srclen, uint8_t *dst, size_t dstlen)
{
    Inf s = {src, srclen, 0, 0, 0, dst, dstlen, 0, 0};
    static Huff fixl, fixd;
    static int fixed_ready;
    if (!fixed_ready) {
        short l[288];
        int i = 0;
        for (; i < 144; i++) l[i] = 8;
        for (; i < 256; i++) l[i] = 9;
        for (; i < 280; i++) l[i] = 7;
        for (; i < 288; i++) l[i] = 8;
        build(&fixl, l, 288);
        for (i = 0; i < 30; i++) l[i] = 5;
        build(&fixd, l, 30);
        fixed_ready = 1;
    }
    int last;
    do {
        last = bits(&s, 1);
        int type = bits(&s, 2);
        if (s.err) return 1;
        if (type == 0) {
            s.bitbuf = 0; s.bitcnt = 0;
            if (s.pos + 4 > s.srclen) return 1;
            unsigned len = s.src[s.pos] | (s.src[s.pos + 1] << 8);
            s.pos += 4;
            if (s.pos + len > s.srclen || s.out + len > s.dstlen) return 1;
            memcpy(s.dst + s.out, s.src + s.pos, len);
            s.pos += len; s.out += len;
        } else if (type == 1) {
            if (codes(&s, &fixl, &fixd)) return 1;
        } else if (type == 2) {
            static const short order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            short lengths[320];
            int nlen = bits(&s, 5) + 257, ndist = bits(&s, 5) + 1, ncode = bits(&s, 4) + 4;
            if (nlen > 286 || ndist > 30) return 1;
            memset(lengths, 0, sizeof lengths);
            for (int i = 0; i < ncode; i++) lengths[order[i]] = (short)bits(&s, 3);
            Huff lc, dc;
            build(&lc, lengths, 19);
            int idx = 0;
            while (idx < nlen + ndist) {
                int sym = decode(&s, &lc);
                if (s.err || sym < 0) return 1;
                if (sym < 16) { lengths[idx++] = (short)sym; continue; }
                short rep = 0; int n;
                if (sym == 16) { if (!idx) return 1; rep = lengths[idx - 1]; n = 3 + bits(&s, 2); }
                else if (sym == 17) n = 3 + bits(&s, 3);
                else n = 11 + bits(&s, 7);
                if (idx + n > nlen + ndist) return 1;
                while (n--) lengths[idx++] = rep;
            }
            build(&lc, lengths, nlen);
            build(&dc, lengths + nlen, ndist);
            if (codes(&s, &lc, &dc)) return 1;
        } else {
            return 1;
        }
    } while (!last);
    return 0;
}

/* ---- zip -------------------------------------------------------------- */
typedef struct { char *name; uint32_t method, csize, usize, lho; } Entry;
static Entry *entries;
static int nentries;
static FILE *apk;
static SDL_Mutex *apk_lock;

static uint32_t r16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t r32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

int apk_open(const char *path)
{
    apk = fopen(path, "rb");
    if (!apk) return 0;
    apk_lock = SDL_CreateMutex();
    fseek(apk, 0, SEEK_END);
    long size = ftell(apk);
    long tail = size < 70000 ? size : 70000;
    uint8_t *buf = (uint8_t *)malloc((size_t)tail);
    fseek(apk, size - tail, SEEK_SET);
    if (fread(buf, 1, (size_t)tail, apk) != (size_t)tail) { free(buf); return 0; }
    long eocd = -1;
    for (long i = tail - 22; i >= 0; i--)
        if (r32(buf + i) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) { free(buf); return 0; }
    uint32_t count = r16(buf + eocd + 10), cdsize = r32(buf + eocd + 12), cdoff = r32(buf + eocd + 16);
    free(buf);
    uint8_t *cd = (uint8_t *)malloc(cdsize);
    fseek(apk, (long)cdoff, SEEK_SET);
    if (fread(cd, 1, cdsize, apk) != cdsize) { free(cd); return 0; }
    entries = (Entry *)calloc(count, sizeof(Entry));
    uint8_t *p = cd;
    for (uint32_t i = 0; i < count && p + 46 <= cd + cdsize && r32(p) == 0x02014b50; i++) {
        uint32_t nlen = r16(p + 28), xlen = r16(p + 30), clen = r16(p + 32);
        Entry *e = &entries[nentries++];
        e->method = r16(p + 10);
        e->csize = r32(p + 20);
        e->usize = r32(p + 24);
        e->lho = r32(p + 42);
        e->name = (char *)malloc(nlen + 1);
        memcpy(e->name, p + 46, nlen);
        e->name[nlen] = 0;
        p += 46 + nlen + xlen + clen;
    }
    free(cd);
    LOG("apk: %d entries in %s", nentries, path);
    return nentries > 0;
}

static const Entry *find(const char *name)
{
    for (int i = 0; i < nentries; i++)
        if (!strcmp(entries[i].name, name)) return &entries[i];
    /* the game builds some paths with doubled or leading slashes */
    char norm[512];
    size_t j = 0;
    for (const char *s = name; *s && j < sizeof norm - 1; s++) {
        if (*s == '/' && (j == 0 || norm[j - 1] == '/')) continue;
        norm[j++] = *s;
    }
    norm[j] = 0;
    if (strcmp(norm, name)) return find(norm);
    return NULL;
}

int apk_exists(const char *name) { return find(name) != NULL; }

uint8_t *apk_read(const char *name, size_t *len)
{
    const Entry *e = find(name);
    if (!e) return NULL;
    SDL_LockMutex(apk_lock);
    uint8_t lh[30];
    fseek(apk, (long)e->lho, SEEK_SET);
    if (fread(lh, 1, 30, apk) != 30 || r32(lh) != 0x04034b50) { SDL_UnlockMutex(apk_lock); return NULL; }
    fseek(apk, (long)(e->lho + 30 + r16(lh + 26) + r16(lh + 28)), SEEK_SET);
    uint8_t *comp = (uint8_t *)malloc(e->csize ? e->csize : 1);
    size_t got = fread(comp, 1, e->csize, apk);
    SDL_UnlockMutex(apk_lock);
    if (got != e->csize) { free(comp); return NULL; }
    uint8_t *out = (uint8_t *)malloc(e->usize + 1);
    out[e->usize] = 0; /* convenient for text files */
    if (e->method == 0) {
        memcpy(out, comp, e->usize);
    } else if (e->method != 8 || inflate_raw(comp, e->csize, out, e->usize)) {
        LOG("apk: could not decompress %s", name);
        free(comp); free(out);
        return NULL;
    }
    free(comp);
    *len = e->usize;
    return out;
}
