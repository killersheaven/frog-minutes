#ifdef __ANDROID__
#include <unistd.h>
#endif
/* A fake JavaVM / JNIEnv in guest memory, and host versions of the game's
 * Java classes (jp.co.artnw.kaerugoogleplay.*). There is no JVM: every
 * jobject is a handle into a host table, method calls are dispatched by
 * "Class.method" to C functions below. Unknown calls are logged once and
 * return zero, so new ones show up in the log while the game keeps going. */
#include "runtime.h"
#include "qol.h"
extern int g_sprite_2x;
#include <stdio.h>
#include <stdlib.h>

#define PKG "jp/co/artnw/kaerugoogleplay/"

/* ---- objects -------------------------------------------------------------- */
enum { K_CLASS = 1, K_STRING, K_OBJECT, K_ARRAY };
typedef struct { char name[32]; uint64_t v; int host_int; } Field; /* host_int: set by host C code as a plain integer */
typedef struct {
    int kind;
    char cls[96];
    char *str;               /* K_STRING: UTF-8 */
    uint32_t data, len, esz; /* K_ARRAY: guest buffer, element count, element size */
    Field f[12];
    int nf;
    int refs;                /* live local + global refs; handles are shared, so count them */
} JObj;

#define MAX_OBJ 65536
#define H_OBJ 0x7E000000u
#define H_MID 0x7D000000u
#define H_FID 0x7C000000u
static JObj *objs[MAX_OBJ];
static uint32_t nobj = 1;
static SDL_Mutex *jlock;

static uint32_t newobj(int kind, const char *cls)
{
    SDL_LockMutex(jlock);
    uint32_t i = nobj;
    /* reuse freed slots once the table wraps */
    if (i >= MAX_OBJ) { for (i = 1; i < MAX_OBJ && objs[i]; i++); if (i >= MAX_OBJ) fatal("JNI object table full"); }
    else nobj++;
    JObj *o = (JObj *)calloc(1, sizeof *o);
    o->kind = kind;
    o->refs = 1;
    snprintf(o->cls, sizeof o->cls, "%s", cls);
    objs[i] = o;
    SDL_UnlockMutex(jlock);
    return H_OBJ | i;
}
static JObj *obj(uint32_t h) { return (h & 0xFF000000u) == H_OBJ && (h & 0xFFFFFF) < MAX_OBJ ? objs[h & 0xFFFFFF] : NULL; }
static void delobj(uint32_t h)
{
    JObj *o = obj(h);
    if (!o || o->kind == K_CLASS) return; /* classes are cached by the game */
    SDL_LockMutex(jlock);
    objs[h & 0xFFFFFF] = NULL;
    SDL_UnlockMutex(jlock);
    if (o->kind == K_ARRAY && o->data) gfree(o->data);
    free(o->str);
    free(o);
}

uint32_t jni_new_object(const char *cls) { return newobj(K_OBJECT, cls); }
uint32_t jni_new_string(const char *s) { uint32_t h = newobj(K_STRING, "java/lang/String"); obj(h)->str = strdup(s); return h; }
static uint32_t new_array(const char *cls, uint32_t n, uint32_t esz)
{
    uint32_t h = newobj(K_ARRAY, cls);
    JObj *o = obj(h);
    o->len = n; o->esz = esz;
    o->data = gmalloc(n * esz ? n * esz : 1);
    memset(gstr(o->data), 0, n * esz);
    return h;
}
static uint32_t new_byte_array(const uint8_t *src, uint32_t n)
{
    uint32_t h = new_array("[B", n, 1);
    if (src) memcpy(gstr(obj(h)->data), src, n);
    return h;
}
static void setfield_raw(uint32_t h, const char *name, uint64_t v, int host_int)
{
    JObj *o = obj(h);
    if (!o) return;
    for (int i = 0; i < o->nf; i++) if (!strcmp(o->f[i].name, name)) { o->f[i].v = v; o->f[i].host_int = host_int; return; }
    if (o->nf < 12) { snprintf(o->f[o->nf].name, 32, "%s", name); o->f[o->nf].host_int = host_int; o->f[o->nf++].v = v; }
}
/* host code stores numbers as integers; Get{Float,Double}Field convert them */
static void setfield(uint32_t h, const char *name, uint64_t v) { setfield_raw(h, name, v, 1); }
static Field *findfield(uint32_t h, const char *name)
{
    JObj *o = obj(h);
    if (!o) return NULL;
    for (int i = 0; i < o->nf; i++) if (!strcmp(o->f[i].name, name)) return &o->f[i];
    LOG("JNI: %s has no field %s", o->cls, name);
    return NULL;
}
static uint64_t getfield(uint32_t h, const char *name) { Field *f = findfield(h, name); return f ? f->v : 0; }

static uint32_t find_class(const char *name)
{
    for (uint32_t i = 1; i < nobj && i < MAX_OBJ; i++)
        if (objs[i] && objs[i]->kind == K_CLASS && !strcmp(objs[i]->cls, name)) return H_OBJ | i;
    return newobj(K_CLASS, name);
}

/* method and field ids */
typedef struct { char cls[96], name[64], sig[160]; } Member;
static Member mids[1024], fids[256];
static uint32_t nmid = 1, nfid = 1;
static uint32_t member_id(Member *tab, uint32_t *n, uint32_t tag, const char *cls, const char *name, const char *sig)
{
    SDL_LockMutex(jlock); /* the game looks members up from worker threads too */
    for (uint32_t i = 1; i < *n; i++)
        if (!strcmp(tab[i].cls, cls) && !strcmp(tab[i].name, name) && !strcmp(tab[i].sig, sig)) { SDL_UnlockMutex(jlock); return tag | i; }
    if (*n >= (tag == H_MID ? 1024u : 256u)) fatal("too many JNI members");
    Member *m = &tab[*n];
    snprintf(m->cls, sizeof m->cls, "%s", cls);
    snprintf(m->name, sizeof m->name, "%s", name);
    snprintf(m->sig, sizeof m->sig, "%s", sig);
    uint32_t id = tag | (*n)++;
    SDL_UnlockMutex(jlock);
    if (getenv("FROG_JNIDEBUG")) LOG("JNI: %s %s.%s %s -> %08X", tag == H_MID ? "method" : "field", cls, name, sig, id);
    return id;
}

/* ---- the game's Java side ----------------------------------------------------
 * jargs: arguments decoded per signature; floats as float bits, longs/doubles
 * 64-bit, references as handles. Return value in *ret. */
typedef struct { uint64_t a[8]; int n; } JArgs;
static float jf(uint64_t v) { uint32_t u = (uint32_t)v; float f; memcpy(&f, &u, 4); return f; }
static uint64_t fj(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static const char *jstr(uint64_t h) { JObj *o = obj((uint32_t)h); return o && o->kind == K_STRING ? o->str : ""; }
const char *jni_string(uint64_t h) { return jstr(h); }

extern uint32_t gl_upload_rgba(const uint8_t *px, int w, int h);
extern void audio_call(const char *method, JArgs *a, uint64_t *ret);
extern void md5_hex(const uint8_t *data, size_t len, char out[33]);
extern const char *save_dir(void);
int g_quit_requested;

static uint8_t *read_asset(const char *path, size_t *len)
{
    char full[512];
    snprintf(full, sizeof full, "assets/%s", path);
    uint8_t *d = apk_read(full, len);
    if (!d) d = apk_read(path, len);
    return d;
}

/* TextureLoaderAssets.loadAssetsTexture(String path, int, int) -> TextureLoader
 * The iOS-era resource tables name .pvr files; the APK ships .png. */
static uint32_t load_texture(const char *path, uint32_t a1, uint32_t a2)
{
    char p[512];
    snprintf(p, sizeof p, "%s", path);
    char *dot = strrchr(p, '.');
    if (dot && !strcmp(dot, ".pvr")) strcpy(dot, ".png");
    size_t n = 0;
    uint8_t *d = read_asset(p, &n);
    int w = 0, h = 0;
    uint8_t *px = d ? png_decode(d, n, &w, &h) : NULL;
    free(d);
    uint32_t o = jni_new_object(PKG "TextureLoader");
    if (!px) {
        LOG("texture: %s not found or undecodable", p);
        return o;
    }
    /* The third argument picks the Bitmap config. 1 is ALPHA_8: the UI text
     * sheets are greyscale PNGs (white text on black) whose grey becomes
     * alpha, and GLUtils uploads them as GL_ALPHA, which samples as (0,0,0,a).
     * The text shader takes its colour from the vertices and alpha from here. */
    if (a2 == 1) {
        for (size_t i = 0; i < (size_t)w * h; i++) {
            uint8_t *q = px + i * 4;
            q[3] = q[0]; q[0] = q[1] = q[2] = 0;
        }
    }
    /* Android uploads Bitmaps premultiplied (GLUtils.texImage2D) */
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint8_t *q = px + i * 4;
        q[0] = (uint8_t)((q[0] * q[3] + 127) / 255);
        q[1] = (uint8_t)((q[1] * q[3] + 127) / 255);
        q[2] = (uint8_t)((q[2] * q[3] + 127) / 255);
    }
    uint8_t *enhanced = NULL;
    if (g_sprite_2x && frog_sprite_eligible(p,w,h,a2==1)) enhanced=frog_sprite_2x(px,w,h);
    uint32_t tex = enhanced ? gl_upload_rgba(enhanced,w*2,h*2) : gl_upload_rgba(px,w,h);
    if (enhanced) { LOG("host sprite 2x: %s %dx%d",p,w*2,h*2); free(enhanced); }
    /* Preserve original dimensions reported to the guest for sprite layout and UVs. */
    free(px);
    setfield(o, "width", (uint32_t)w);
    setfield(o, "height", (uint32_t)h);
    setfield(o, "configInt", 0); /* Bitmap.Config ordinal-ish; logged by the game only */
    setfield(o, "textureId", tex);
    LOG("texture: %s %dx%d -> %u (args %u, %u) obj %08X", p, w, h, tex, a1, a2, o);
    return o;
}

static uint32_t load_file(const char *path)
{
    size_t n = 0;
    uint8_t *d = read_asset(path, &n);
    uint32_t o = jni_new_object(PKG "JA_File");
    if (!d) { LOG("file: %s not found", path); return o; }
    setfield(o, "dataArray", new_byte_array(d, (uint32_t)n));
    setfield(o, "length", n);
    setfield(o, "size", n);
    free(d);
    return o;
}

static char rettype(const char *sig);
static int java_call(const char *cls, const char *name, const char *sig, uint32_t self, JArgs *a, uint64_t *ret)
{
    const char *c = strncmp(cls, PKG, strlen(PKG)) ? cls : cls + strlen(PKG);
    (void)self;
    *ret = 0;
    if (!strcmp(c, "TextureLoaderAssets") && !strcmp(name, "loadAssetsTexture")) {
        *ret = load_texture(jstr(a->a[0]), (uint32_t)a->a[1], (uint32_t)a->a[2]);
        return 1;
    }
    if (!strcmp(c, "AudioManager")) { audio_call(name, a, ret); return 1; }
    if (!strcmp(c, "Hash") && !strcmp(name, "md5")) {
        JObj *arr = obj((uint32_t)a->a[0]);
        char hex[33] = "";
        if (arr) md5_hex((const uint8_t *)gstr(arr->data), arr->len, hex);
        *ret = jni_new_string(hex);
        return 1;
    }
    if (!strcmp(name, "loadAssetsFile")) { *ret = load_file(jstr(a->a[0])); return 1; }
    if (!strcmp(name, "loadFile")) { *ret = load_file(jstr(a->a[1])); return 1; }
    if (!strcmp(name, "getURI")) { *ret = jni_new_string(jstr(a->a[0])); return 1; }
    /* AppSystem.getScreenWidth/Height()F: floats, not ints */
    if (!strcmp(name, "getScreenWidth")) { *ret = rettype(sig) == 'F' ? fj((float)g_screen_w) : (uint32_t)g_screen_w; return 1; }
    if (!strcmp(name, "getScreenHeight")) { *ret = rettype(sig) == 'F' ? fj((float)g_screen_h) : (uint32_t)g_screen_h; return 1; }
    if (!strcmp(name, "setKeepScreen") || !strcmp(name, "setIsPauseLifecycle")) return 1;
    if (!strcmp(name, "callFinish") || !strcmp(name, "finish")) { g_quit_requested = 1; return 1; }
    if (!strcmp(name, "writeFile")) {
        JObj *arr = obj((uint32_t)a->a[1]);
        const char *base = strrchr(jstr(a->a[0]), '/');
        base = base ? base + 1 : jstr(a->a[0]);
        char host[1024]; int hlen=snprintf(host,sizeof host,"%s%s",save_dir(),base);
        *ret=0;
        if(!arr || !*base || !strcmp(base,".") || !strcmp(base,"..") || hlen<0 || hlen>=(int)sizeof host || a->a[2]>arr->len) {LOG("save: invalid write request");return 1;}
        size_t n=(size_t)a->a[2];
#ifdef __ANDROID__
        char temp[1060]; int tlen=snprintf(temp,sizeof temp,"%s.tmp.XXXXXX",host);
        if(tlen<0||tlen>=(int)sizeof temp){LOG("save: temp path too long");return 1;}
        int fd=mkstemp(temp); FILE *f=fd>=0?fdopen(fd,"wb"):NULL;
        if(!f){if(fd>=0){close(fd);unlink(temp);}LOG("save: open failed");return 1;}
        bool ok=fwrite(gstr(arr->data),1,n,f)==n && fflush(f)==0 && fsync(fd)==0;
        if(fclose(f)!=0)ok=false;
        if(ok)ok=rename(temp,host)==0;
        if(!ok)unlink(temp);
        *ret=ok;
#else
        FILE *f=fopen(host,"wb"); if(f){bool ok=fwrite(gstr(arr->data),1,n,f)==n && fflush(f)==0;if(fclose(f)!=0)ok=false;*ret=ok;}
#endif
        LOG("save: %s (%zu bytes)",*ret?"committed":"write failed",n); return 1;
    }
    if (!strcmp(name, "readFile")) {
        const char *base = strrchr(jstr(a->a[0]), '/');
        base = base ? base + 1 : jstr(a->a[0]);
        char host[1024]; snprintf(host, sizeof host, "%s%s", save_dir(), base);
        FILE *f = fopen(host, "rb");
        uint32_t o = jni_new_object(PKG "JA_File");
        setfield(o,"dataArray",0); setfield(o,"length",0); setfield(o,"size",0);
        if (f) {
            long n=-1; if(fseek(f,0,SEEK_END)==0) n=ftell(f);
            if(n<0||n>32*1024*1024||fseek(f,0,SEEK_SET)!=0){fclose(f);LOG("save: read rejected");*ret=o;return 1;}
            uint32_t arr = new_array("[B", (uint32_t)n, 1);
            size_t got = fread(gstr(obj(arr)->data), 1, (size_t)n, f);
            fclose(f);
            if(got!=(size_t)n){LOG("save: short read");*ret=o;return 1;}
            LOG("save: read %zu bytes",got);
            setfield(o, "dataArray", arr);
            setfield(o, "length", (uint64_t)n);
            setfield(o, "size", (uint64_t)n); /* the save reader reads size */
        }
        *ret = strstr(sig, ")L" PKG "JA_File;") ? o : (f ? 1 : 0);
        return 1;
    }
    return 0;
}

/* ---- argument decoding -------------------------------------------------- */
typedef struct { CPU *c; int idx; uint32_t ap; uint32_t jv; } ArgSrc; /* exactly one of: regs (idx), va_list (ap), jvalue* (jv) */
static uint64_t src32(ArgSrc *s)
{
    if (s->jv) { uint64_t v = ld32(s->jv); s->jv += 8; return v; }
    if (s->ap) { uint32_t v = ld32(s->ap); s->ap += 4; return v; }
    return arg(s->c, s->idx++);
}
static uint64_t src64(ArgSrc *s)
{
    if (s->jv) { uint64_t v = ld32(s->jv) | (uint64_t)ld32(s->jv + 4) << 32; s->jv += 8; return v; }
    if (s->ap) { s->ap = (s->ap + 7) & ~7u; uint64_t v = ld32(s->ap) | (uint64_t)ld32(s->ap + 4) << 32; s->ap += 8; return v; }
    s->idx = (s->idx + 1) & ~1;
    uint64_t v = arg(s->c, s->idx) | (uint64_t)arg(s->c, s->idx + 1) << 32;
    s->idx += 2;
    return v;
}
static void decode_args(const char *sig, ArgSrc *s, JArgs *a)
{
    a->n = 0;
    for (const char *p = sig + 1; *p && *p != ')' && a->n < 8; p++) {
        uint64_t v;
        switch (*p) {
        case 'J': v = src64(s); break;
        case 'D': v = src64(s); break;
        case 'F':
            if (s->jv) v = src32(s); /* jvalue holds a float */
            else { uint64_t d = src64(s); double dd; memcpy(&dd, &d, 8); v = fj((float)dd); } /* promoted in varargs */
            break;
        case 'L': v = src32(s); while (*p && *p != ';') p++; break;
        case '[': v = src32(s); while (*p == '[') p++; if (*p == 'L') while (*p && *p != ';') p++; break;
        default: v = src32(s); break;
        }
        a->a[a->n++] = v;
    }
}

static char rettype(const char *sig) { const char *r = strchr(sig, ')'); return r ? r[1] : 'V'; }

static void store_ret(CPU *c, const char *sig, uint64_t v)
{
    char t = rettype(sig);
    if (t == 'J' || t == 'D') ret64(c, v);
    else c->r[0] = (uint32_t)v;
}

/* Call<Type>Method[V|A] and CallStatic<Type>Method[V|A]:
 * (env, obj-or-class, methodID, ...) / (..., va_list) / (..., jvalue*) */
static void jcall(CPU *c)
{
    const char *fn = g_thunk_name;
    size_t n = strlen(fn);
    char variant = fn[n - 1] == 'V' ? 'V' : fn[n - 1] == 'A' ? 'A' : 0;
    uint32_t self = c->r[1], mid = c->r[2] & 0xFFFFFF;
    if ((c->r[2] & 0xFF000000u) != H_MID || mid >= nmid) { LOG("JNI: %s with bad method id %08X", fn, c->r[2]); c->r[0] = 0; return; }
    Member *m = &mids[mid];
    ArgSrc s = {c, 3, 0, 0};
    if (variant == 'V') s.ap = c->r[3];
    if (variant == 'A') s.jv = c->r[3];
    JArgs a;
    decode_args(m->sig, &s, &a);
    uint64_t ret = 0;
    if (!java_call(m->cls, m->name, m->sig, self, &a, &ret)) {
        static char seen[64][160]; static int nseen;
        int known = 0;
        char key[160]; snprintf(key, sizeof key, "%s.%s", m->cls, m->name);
        for (int i = 0; i < nseen; i++) if (!strcmp(seen[i], key)) known = 1;
        if (!known && nseen < 64) { strcpy(seen[nseen++], key); LOG("JNI: unhandled %s.%s%s (returns 0)", m->cls, m->name, m->sig); }
    }
    store_ret(c, m->sig, ret);
}

/* ---- JNIEnv functions ---- */
#define JNI(name) static void j_##name(CPU *c)
JNI(GetVersion) { c->r[0] = 0x00010006; }
JNI(FindClass) { c->r[0] = find_class(gstr(c->r[1])); }
JNI(GetObjectClass) { JObj *o = obj(c->r[1]); c->r[0] = o ? find_class(o->cls) : 0; }
JNI(GetMethodID)
{
    JObj *k = obj(c->r[1]);
    c->r[0] = member_id(mids, &nmid, H_MID, k ? k->cls : "?", gstr(c->r[2]), gstr(c->r[3]));
}
JNI(GetFieldID)
{
    JObj *k = obj(c->r[1]);
    c->r[0] = member_id(fids, &nfid, H_FID, k ? k->cls : "?", gstr(c->r[2]), gstr(c->r[3]));
}
static const char *fname(uint32_t fid) { return (fid & 0xFFFFFF) < nfid ? fids[fid & 0xFFFFFF].name : "?"; }
JNI(GetIntField)
{
    c->r[0] = (uint32_t)getfield(c->r[1], fname(c->r[2]));
    if (getenv("FROG_JNIDEBUG")) LOG("JNI: get %08X.%s -> %u (lr %08X)", c->r[1], fname(c->r[2]), c->r[0], c->r[14]);
}
JNI(GetObjectField) { c->r[0] = (uint32_t)getfield(c->r[1], fname(c->r[2])); }
JNI(GetLongField) { ret64(c, getfield(c->r[1], fname(c->r[2]))); }
JNI(GetFloatField)
{
    Field *f = findfield(c->r[1], fname(c->r[2]));
    uint32_t v = f ? (uint32_t)f->v : 0;
    if (f && f->host_int) { float x = (float)(int32_t)v; memcpy(&v, &x, 4); }
    c->r[0] = v;
}
JNI(GetDoubleField)
{
    Field *f = findfield(c->r[1], fname(c->r[2]));
    uint64_t v = f ? f->v : 0;
    if (f && f->host_int) { double x = (double)(int64_t)v; memcpy(&v, &x, 8); }
    ret64(c, v);
}
JNI(SetIntField) { setfield_raw(c->r[1], fname(c->r[2]), c->r[3], 0); }
/* jlong/jdouble after (env, obj, fid): the EABI puts the whole value on the stack */
JNI(SetLongField) { setfield_raw(c->r[1], fname(c->r[2]), (uint64_t)ld32(c->r[13]) | (uint64_t)ld32(c->r[13] + 4) << 32, 0); }
JNI(NewStringUTF) { c->r[0] = c->r[1] ? jni_new_string(gstr(c->r[1])) : 0; }
JNI(GetStringUTFChars)
{
    JObj *o = obj(c->r[1]);
    const char *s = o && o->str ? o->str : "";
    uint32_t n = (uint32_t)strlen(s) + 1, p = gmalloc(n);
    memcpy(gstr(p), s, n);
    if (c->r[2]) st8(c->r[2], 1);
    c->r[0] = p;
}
JNI(ReleaseStringUTFChars) { gfree(c->r[2]); }
JNI(GetStringUTFLength) { JObj *o = obj(c->r[1]); c->r[0] = o && o->str ? (uint32_t)strlen(o->str) : 0; }
JNI(GetArrayLength) { JObj *o = obj(c->r[1]); c->r[0] = o ? o->len : 0; }
JNI(NewByteArray) { c->r[0] = new_array("[B", c->r[1], 1); }
JNI(NewIntArray) { c->r[0] = new_array("[I", c->r[1], 4); }
/* arrays already live in guest memory: hand out the buffer itself */
JNI(GetArrayElements) { JObj *o = obj(c->r[1]); if (c->r[2]) st8(c->r[2], 0); c->r[0] = o ? o->data : 0; }
JNI(ReleaseArrayElements) { (void)c; }
JNI(GetByteArrayRegion) { JObj *o = obj(c->r[1]); if (o) memcpy(gstr(arg(c, 4)), gstr(o->data + c->r[2]), c->r[3]); }
JNI(SetByteArrayRegion) { JObj *o = obj(c->r[1]); if (o) memcpy(gstr(o->data + c->r[2]), gstr(arg(c, 4)), c->r[3]); }
/* A global ref is the same handle as the local one (no JVM to tell them apart),
 * so count refs: the game takes NewGlobalRef on a TextureLoader, then deletes
 * the local ref and keeps reading fields through the global one. */
static void unref(uint32_t h)
{
    JObj *o = obj(h);
    if (!o) return;
    SDL_LockMutex(jlock);
    int left = --o->refs;
    SDL_UnlockMutex(jlock);
    if (left <= 0) delobj(h);
}
JNI(DeleteLocalRef) { unref(c->r[1]); }
JNI(NewRef)
{
    JObj *o = obj(c->r[1]);
    if (o) { SDL_LockMutex(jlock); o->refs++; SDL_UnlockMutex(jlock); }
    c->r[0] = c->r[1];
}
JNI(DeleteGlobalRef) { unref(c->r[1]); }
JNI(Zero) { c->r[0] = 0; }
JNI(ExceptionCheck) { c->r[0] = 0; }
JNI(IsSameObject) { c->r[0] = c->r[1] == c->r[2]; }
JNI(GetJavaVM) { st32(c->r[1], jni_vm()); c->r[0] = 0; }
JNI(Unimplemented) { fatal("guest called unimplemented JNI function %s (lr=%08X)", g_thunk_name, c->r[14]); }

/* JNINativeInterface layout, index -> name (JNI 1.6). */
static const char *const jni_names[233] = {
    [4] = "GetVersion", [5] = "DefineClass", [6] = "FindClass", [7] = "FromReflectedMethod", [8] = "FromReflectedField",
    [9] = "ToReflectedMethod", [10] = "GetSuperclass", [11] = "IsAssignableFrom", [12] = "ToReflectedField",
    [13] = "Throw", [14] = "ThrowNew", [15] = "ExceptionOccurred", [16] = "ExceptionDescribe", [17] = "ExceptionClear",
    [18] = "FatalError", [19] = "PushLocalFrame", [20] = "PopLocalFrame", [21] = "NewGlobalRef", [22] = "DeleteGlobalRef",
    [23] = "DeleteLocalRef", [24] = "IsSameObject", [25] = "NewLocalRef", [26] = "EnsureLocalCapacity", [27] = "AllocObject",
    [28] = "NewObject", [29] = "NewObjectV", [30] = "NewObjectA", [31] = "GetObjectClass", [32] = "IsInstanceOf",
    [33] = "GetMethodID", [94] = "GetFieldID", [113] = "GetStaticMethodID", [144] = "GetStaticFieldID",
    [163] = "NewString", [164] = "GetStringLength", [165] = "GetStringChars", [166] = "ReleaseStringChars",
    [167] = "NewStringUTF", [168] = "GetStringUTFLength", [169] = "GetStringUTFChars", [170] = "ReleaseStringUTFChars",
    [171] = "GetArrayLength", [172] = "NewObjectArray", [173] = "GetObjectArrayElement", [174] = "SetObjectArrayElement",
    [175] = "NewBooleanArray", [176] = "NewByteArray", [177] = "NewCharArray", [178] = "NewShortArray", [179] = "NewIntArray",
    [180] = "NewLongArray", [181] = "NewFloatArray", [182] = "NewDoubleArray",
    [215] = "RegisterNatives", [216] = "UnregisterNatives", [217] = "MonitorEnter", [218] = "MonitorExit", [219] = "GetJavaVM",
    [220] = "GetStringRegion", [221] = "GetStringUTFRegion", [222] = "GetPrimitiveArrayCritical",
    [223] = "ReleasePrimitiveArrayCritical", [224] = "GetStringCritical", [225] = "ReleaseStringCritical",
    [226] = "NewWeakGlobalRef", [227] = "DeleteWeakGlobalRef", [228] = "ExceptionCheck", [229] = "NewDirectByteBuffer",
    [230] = "GetDirectBufferAddress", [231] = "GetDirectBufferCapacity", [232] = "GetObjectRefType",
};
static const char *const types[10] = {"Object", "Boolean", "Byte", "Char", "Short", "Int", "Long", "Float", "Double", "Void"};
static const char *const ftypes[9] = {"Object", "Boolean", "Byte", "Char", "Short", "Int", "Long", "Float", "Double"};
static char namebuf[233][48];

static GuestFn jni_impl(int i, const char *n)
{
    if (i >= 34 && i <= 93) return jcall;    /* Call<T>Method*, CallNonvirtual<T>Method* */
    if (i >= 114 && i <= 143) return jcall;  /* CallStatic<T>Method* */
    if (i == 113) return j_GetMethodID;     /* GetStaticMethodID: same lookup */
    if (i == 144) return j_GetFieldID;      /* GetStaticFieldID */
    if (i == 95 || i == 145) return j_GetObjectField;
    if (i == 100 || i == 150) return j_GetIntField;
    if (i == 96 || i == 97 || i == 98 || i == 99) return j_GetIntField; /* 32-bit fields */
    if (i == 102 || i == 152) return j_GetFloatField;
    if (i == 103 || i == 153) return j_GetDoubleField;
    if (i == 101 || i == 151) return j_GetLongField;
    if (i == 109 || i == 111 || i == 159 || i == 161) return j_SetLongField; /* long, double */
    if ((i >= 104 && i <= 112) || (i >= 154 && i <= 162)) return j_SetIntField;
    if (i >= 183 && i <= 190) return j_GetArrayElements;
    if (i >= 191 && i <= 198) return j_ReleaseArrayElements;
    if (i >= 199 && i <= 206) return j_GetByteArrayRegion;
    if (i >= 207 && i <= 214) return j_SetByteArrayRegion;
    if (!n) return j_Unimplemented;
#define M(s, f) if (!strcmp(n, s)) return f;
    M("GetVersion", j_GetVersion) M("FindClass", j_FindClass) M("GetObjectClass", j_GetObjectClass)
    M("GetMethodID", j_GetMethodID) M("GetFieldID", j_GetFieldID) M("NewStringUTF", j_NewStringUTF)
    M("GetStringUTFChars", j_GetStringUTFChars) M("ReleaseStringUTFChars", j_ReleaseStringUTFChars)
    M("GetStringUTFLength", j_GetStringUTFLength) M("GetArrayLength", j_GetArrayLength)
    M("NewByteArray", j_NewByteArray) M("NewIntArray", j_NewIntArray) M("DeleteLocalRef", j_DeleteLocalRef)
    M("NewGlobalRef", j_NewRef) M("NewLocalRef", j_NewRef) M("DeleteGlobalRef", j_DeleteGlobalRef)
    M("NewWeakGlobalRef", j_NewRef) M("DeleteWeakGlobalRef", j_DeleteGlobalRef)
    M("ExceptionCheck", j_ExceptionCheck) M("ExceptionOccurred", j_Zero) M("ExceptionClear", j_Zero)
    M("ExceptionDescribe", j_Zero) M("PushLocalFrame", j_Zero) M("PopLocalFrame", j_Zero) M("EnsureLocalCapacity", j_Zero)
    M("IsSameObject", j_IsSameObject) M("GetJavaVM", j_GetJavaVM)
    M("GetPrimitiveArrayCritical", j_GetArrayElements) M("ReleasePrimitiveArrayCritical", j_ReleaseArrayElements)
#undef M
    return j_Unimplemented;
}

static uint32_t env_ptr, vm_ptr;

/* JavaVM: GetEnv / AttachCurrentThread hand back the single env (the fake
 * env has no per-thread state, so sharing it across threads is fine). */
static void vm_GetEnv(CPU *c) { st32(c->r[1], env_ptr); c->r[0] = 0; }
static void vm_Ok(CPU *c) { c->r[0] = 0; }

void jni_init(void)
{
    jlock = SDL_CreateMutex();
    uint32_t table = galloc_static(233 * 4);
    for (int i = 0; i < 233; i++) {
        const char *n = jni_names[i];
        if (!n && ((i >= 34 && i <= 143) || (i >= 145 && i <= 162) || (i >= 183 && i <= 214))) {
            /* build Call<T>Method[V|A], Get<T>Field, ... names for the typed ranges */
            int k;
            if (i >= 34 && i <= 63) { k = i - 34; snprintf(namebuf[i], 48, "Call%sMethod%s", types[k / 3], k % 3 == 1 ? "V" : k % 3 == 2 ? "A" : ""); }
            else if (i >= 64 && i <= 93) { k = i - 64; snprintf(namebuf[i], 48, "CallNonvirtual%sMethod%s", types[k / 3], k % 3 == 1 ? "V" : k % 3 == 2 ? "A" : ""); }
            else if (i >= 95 && i <= 103) snprintf(namebuf[i], 48, "Get%sField", ftypes[i - 95]);
            else if (i >= 104 && i <= 112) snprintf(namebuf[i], 48, "Set%sField", ftypes[i - 104]);
            else if (i >= 114 && i <= 143) { k = i - 114; snprintf(namebuf[i], 48, "CallStatic%sMethod%s", types[k / 3], k % 3 == 1 ? "V" : k % 3 == 2 ? "A" : ""); }
            else if (i >= 145 && i <= 153) snprintf(namebuf[i], 48, "GetStatic%sField", ftypes[i - 145]);
            else if (i >= 154 && i <= 162) snprintf(namebuf[i], 48, "SetStatic%sField", ftypes[i - 154]);
            else if (i >= 183 && i <= 190) snprintf(namebuf[i], 48, "Get%sArrayElements", ftypes[i - 182]);
            else if (i >= 191 && i <= 198) snprintf(namebuf[i], 48, "Release%sArrayElements", ftypes[i - 190]);
            else if (i >= 199 && i <= 206) snprintf(namebuf[i], 48, "Get%sArrayRegion", ftypes[i - 198]);
            else snprintf(namebuf[i], 48, "Set%sArrayRegion", ftypes[i - 206]);
            n = namebuf[i];
        }
        if (!n) { snprintf(namebuf[i], 48, "jni_reserved_%d", i); n = namebuf[i]; }
        st32(table + 4 * i, thunk_new(n, jni_impl(i, jni_names[i] ? jni_names[i] : n)));
    }
    env_ptr = galloc_static(4);
    st32(env_ptr, table);

    uint32_t vtab = galloc_static(8 * 4);
    st32(vtab + 3 * 4, thunk_new("DestroyJavaVM", vm_Ok));
    st32(vtab + 4 * 4, thunk_new("AttachCurrentThread", vm_GetEnv));
    st32(vtab + 5 * 4, thunk_new("DetachCurrentThread", vm_Ok));
    st32(vtab + 6 * 4, thunk_new("GetEnv", vm_GetEnv));
    st32(vtab + 7 * 4, thunk_new("AttachCurrentThreadAsDaemon", vm_GetEnv));
    vm_ptr = galloc_static(4);
    st32(vm_ptr, vtab);
}

uint32_t jni_env(void) { return env_ptr; }
uint32_t jni_vm(void) { return vm_ptr; }

/* ---- android/asset_manager.h -------------------------------------------
 * AAsset_openFileDescriptor feeds OpenSL ES file-descriptor data sources;
 * the "fd" is a token the audio shim maps back to the asset name. */
#define IMP(name) void imp_##name(CPU *c)
#define MAX_ASSETS 256
static char *asset_names[MAX_ASSETS];
/* An fd outlives its AAsset: the game closes the asset before it creates the
 * OpenSL ES player. fd tokens index a permanent table of names, one per asset. */
#define MAX_FDS 1024
static char *fd_names[MAX_FDS];
static int n_fd_names;
static SDL_SpinLock fd_lock;
const char *asset_name_for_fd(uint32_t fd) { return fd >= 1000 && fd < 1000u + (uint32_t)n_fd_names ? fd_names[fd - 1000] : NULL; }

IMP(AAssetManager_fromJava) { c->r[0] = 0x7B000001u; }
IMP(AAssetManager_open)
{
    char full[512];
    snprintf(full, sizeof full, "assets/%s", gstr(c->r[1]));
    if (!apk_exists(full)) { LOG("AAssetManager_open: %s missing", full); c->r[0] = 0; return; }
    for (int i = 0; i < MAX_ASSETS; i++) if (!asset_names[i]) { asset_names[i] = strdup(full); c->r[0] = 0x7B100000u + (uint32_t)i; return; }
    fatal("too many open assets");
}
IMP(AAsset_close)
{
    uint32_t i = c->r[0] - 0x7B100000u;
    if (i < MAX_ASSETS) { free(asset_names[i]); asset_names[i] = NULL; }
}
IMP(AAsset_openFileDescriptor)
{
    /* (asset, off_t *start, off_t *length): 32-bit off_t on this ABI */
    uint32_t i = c->r[0] - 0x7B100000u;
    if (i >= MAX_ASSETS || !asset_names[i]) { c->r[0] = (uint32_t)-1; return; }
    if (c->r[1]) st32(c->r[1], 0);
    if (c->r[2]) st32(c->r[2], 0x7FFFFFFF);
    SDL_LockSpinlock(&fd_lock);
    int k = 0;
    while (k < n_fd_names && strcmp(fd_names[k], asset_names[i])) k++;
    if (k == n_fd_names) {
        if (k == MAX_FDS) { SDL_UnlockSpinlock(&fd_lock); fatal("too many asset fds"); }
        fd_names[n_fd_names++] = strdup(asset_names[i]);
    }
    SDL_UnlockSpinlock(&fd_lock);
    c->r[0] = 1000 + (uint32_t)k;
}
