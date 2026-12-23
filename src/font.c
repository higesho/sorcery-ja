/*
 * 日本語の字を描く。
 * ゲームの字体は 1 種 255 字までなので、AP_Font_Run（1 行分の字の並び）の番号を 16 ビットに広げる。
 *   0〜255: 元の字体の字    256〜: 日本語の文字画像（資源 2 の表、資源 3〜 の PNG）の字
 * 描くときは、同じ文字画像を使う区間ごとに元の描画処理を呼ぶ。
 */
#include "srjp.h"
#include <math.h>
id flag_name(const uint16_t *s, uint32_t n);     /* text.c */
typedef struct { uint16_t cp, adv; int16_t x0, y0, x1, y1; uint16_t u, v; } jg_t;     /* 単位は 1/16 画素。1em = face_t.em */
typedef struct { const char *name; int n, tex, em; float scale; const jg_t *g; uint16_t *map; id fd; uint8_t file[32 + 40]; int res; } face_t;
static face_t g_face[4]; static int g_nface;
static const struct { const char *font; int face; float size, dy; } USE[] = {      /* 元の字体 → 日本語の書体、大きさ、上下 */
#include "fontuse.h"
};
typedef struct { id fd; int use; float upm, scale; int tex; uint8_t space, bad; } info_t;
static info_t g_info[32]; static int g_ninfo;
static int iAB, iIB, iFD, iRD, iGL, iPO, iST, iEN, iOR, iIM;
#define IV(o, off, t) (*(t*)((char*)(o) + (off)))
typedef struct { float x, y; } pt_t; typedef struct { float m[6]; } tf_t; typedef struct { float c[4]; } col_t;
static id (__cdecl *o_runfor)(id, SEL, const uint16_t *, uint32_t, float);
static id (__cdecl *o_splitw)(id, SEL, float, id *); static id (__cdecl *o_splitl)(id, SEL, id *); static id (__cdecl *o_splitb)(id, SEL, id *);
static void (__cdecl *o_render)(id, SEL, tf_t, col_t);
static id (__cdecl *o_item)(id, SEL, id);
static SEL s_glyph, s_data, s_kern, s_alloc, s_initrd, s_sub, s_buf, s_bytes, s_mut;

const uint8_t *font_file(const char *name, uint32_t *len)
{
    int i; size_t l;
    for (i = 0; i < g_nface; i++) { l = strlen(g_face[i].name);
        if (strncmp(name, g_face[i].name, l)) continue;
        if (!strcmp(name + l, ".font")) { *len = sizeof g_face[i].file; return g_face[i].file; }
        if (!strcmp(name + l, ".ktx") || !strcmp(name + l, ".png")) return res(g_face[i].res, len);
    }
    return NULL;
}
static id __cdecl h_item(id self, SEL c, id name)
{
    static id cache[16]; static char key[16][40]; const char *s; const uint8_t *p; uint32_t n; int i;
    s = utf8(name); if (strncmp(s, "SRJP", 4)) return o_item(self, c, name);
    for (i = 0; i < 16 && cache[i]; i++) if (!strcmp(key[i], s)) return cache[i];
    if (!(p = font_file(s, &n)) || i == 16) return NULL;
    { id a = MSG0(id, o_getClass("PAK_Item"), s_alloc); lstrcpynA(key[i], s, 40);
      cache[i] = MSG(id, a, SELOF("initWithParent:name:length:data:"), (id, SEL, id, id, int, id), NULL, name, (int)n, ns_data(p, n)); }
    dbg("font file %s %u %p\n", s, n, cache[i]); return cache[i];
}
static info_t *info(id fd)
{
    int i; const uint8_t *h; const char *nm;
    for (i = 0; i < g_ninfo; i++) if (g_info[i].fd == fd) return &g_info[i];
    if (g_ninfo == 32) return &g_info[0];
    g_info[i].fd = o_retain(fd); h = MSG0(const uint8_t *, fd, SELOF("header")); nm = utf8(MSG0(id, fd, SELOF("name")));
    g_info[i].upm = *(int16_t*)(h + 20); g_info[i].tex = *(int16_t*)(h + 22); g_info[i].scale = *(float*)(h + 24);
    g_info[i].space = MSG(uint8_t, fd, s_glyph, (id, SEL, uint32_t), ' ');
#ifdef SRJP_TEST
    g_info[i].bad = MSG(uint8_t, fd, s_glyph, (id, SEL, uint32_t), 0xfffe);
#endif
    { int k, n = sizeof USE / sizeof *USE; for (k = 0; k < n - 1 && strcmp(USE[k].font, nm); k++); g_info[i].use = k; }
    dbg("font %s upm %g tex %d scale %g use %d\n", nm, g_info[i].upm, g_info[i].tex, g_info[i].scale, g_info[i].use);
    g_ninfo++; return &g_info[i];
}
/* ---- 折り返しと禁則 */
static int in(const wchar_t *s, uint32_t c) { for (; *s; s++) if (*s == c) return 1; return 0; }
static const wchar_t NOHEAD[] = L"、。，．・：；？！ー―…‥ゝゞヽヾ々）］｝」』】〕〉》”’ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ～〜％℃)]}!?,.:;%–—";
static const wchar_t NOTAIL[] = L"（［｛「『【〔〈《“‘([{";
static int wide(uint32_t c) { return c >= 0x3000 && c < 0xfff0; }
/* 字 a と字 b の間で折れるか（空白はここでは扱わない） */
static int can_break(uint32_t a, uint32_t b)
{
    if (!wide(a) && !wide(b) && !(a == 0x2026 || a == 0x2015 || a == 0x2014)) return 0;
    if (in(NOHEAD, b) || in(NOTAIL, a)) return 0;
    if (a == b && (a == 0x2026 || a == 0x2015 || a == 0x2014)) return 0;
    return 1;
}
#define CLOSE L"、。，．）］｝」』】〕〉》"
#define OPEN  L"（［｛「『【〔〈《"
static float squeeze(uint32_t a, uint32_t b) { if (in(CLOSE, a) && (in(CLOSE, b) || in(OPEN, b))) return .5f; if (in(OPEN, a) && in(OPEN, b)) return .5f; if (a == 0x30fb && b == 0x30fb) return .5f; return 0; }

/* ---- 字の並びを作る。中身は 位置 float[n+1]、番号 u16[n]、文字 u16[n] */
static id make_run(id fd, float pt, float kern, const uint16_t *s, uint32_t n)
{
    info_t *in_ = info(fd); int u = in_->use; face_t *fc = &g_face[USE[u].face]; id run, rd, vb, ib; float *pos, *v, x = 0; uint16_t *gl, *ch, *ix; uint32_t i, k; int dot = 0;
    float jk = pt * USE[u].size / fc->em, dy = pt * USE[u].dy;
    run = MSG0(id, o_getClass("AP_Font_Run"), s_alloc);
    run = MSG(id, run, s_initrd, (id, SEL, id, float, float, const uint8_t *, uint32_t), fd, pt, kern, &in_->space, 1);
    if (!run) return NULL;
    if (n > 16000) n = 16000;
    rd = MSG(id, o_getClass("NSMutableData"), s_mut, (id, SEL, uint32_t), 4 * (n + 1) + 4 * n + 4); pos = MSG0(float *, rd, s_bytes); gl = (uint16_t*)(pos + n + 1); ch = gl + n;
    v = (float*)calloc(n + 1, 64); ix = (uint16_t*)calloc(n + 1, 12); if (!v || !ix) return run;
    for (i = 0; i < n; i++) dot |= s[i] >= 0x3041 && s[i] < 0xa000;      /* 日本語の文に exe が足した末尾の「.」は「。」で描く */
    for (i = 0; i < n; i++) {
        uint32_t c = s[i] == '.' && dot && i + 1 == n ? 0x3002 : s[i]; int j = fc->map[c]; float x0, y0, w, h, uu, vv, uw, vh, adv; float *q = v + 16 * i;
        ch[i] = (uint16_t)c; pos[i] = x;
        if (c < 0x2e80 && !in(L"―“”‘’…─→←↑↓★☆○●◎□■△▲▽▼◇◆※×÷′″〜", c)) j = 0;   /* 英数字と欧文の記号は元の字体 */
        if (!j) {
            uint8_t g = MSG(uint8_t, fd, s_glyph, (id, SEL, uint32_t), c); const int16_t *d = MSG(const int16_t *, fd, s_data, (id, SEL, uint8_t), g);
            float r = pt / in_->upm, w2, h2;
#ifdef SRJP_TEST
            if (c != '?' && c != 0xa0 && in_->bad == g) dbg("TOFU U+%04x\n", c);
#endif
            gl[i] = g; w2 = (float)ceil((d[5] - d[3]) * in_->scale) + 8; h2 = (float)ceil((d[6] - d[4]) * in_->scale) + 8;
            x0 = d[3] * r - 4 * in_->scale * r; y0 = d[4] * r - 4 * in_->scale * r; w = w2 * r / in_->scale; h = h2 * r / in_->scale;
            uu = ((uint16_t)d[7] - 4) / (float)in_->tex; vv = ((uint16_t)d[8] - 4) / (float)in_->tex; uw = w2 / in_->tex; vh = h2 / in_->tex; adv = (uint16_t)d[2] * r;
            if (i + 1 < n && s[i + 1] < 0x2e80) adv += MSG(int16_t, fd, s_kern, (id, SEL, uint8_t, uint8_t), g, MSG(uint8_t, fd, s_glyph, (id, SEL, uint32_t), s[i + 1])) * r;
        } else {
            const jg_t *d = &fc->g[j - 1]; float t = (float)fc->tex, m = 4 / fc->scale;     /* 余白 4 画素ぶんも描く */
            gl[i] = (uint16_t)(255 + j);
            /* 元の字体の描画は字を 4 画素ぶん右下へずらす癖があり、それに合わせる */
            { float sh = 4 / in_->scale / in_->upm * pt;
              x0 = (d->x0 - m) * jk + sh; y0 = (d->y0 - m) * jk + sh + dy; }
            w = (d->x1 - d->x0 + 2 * m) * jk; h = (d->y1 - d->y0 + 2 * m) * jk;
            uu = (d->u - 4) / t; vv = (d->v - 4) / t; uw = ((d->x1 - d->x0) * fc->scale + 8) / t; vh = ((d->y1 - d->y0) * fc->scale + 8) / t; adv = d->adv * jk;
            if (i + 1 < n) adv -= squeeze(c, s[i + 1]) * fc->em * jk;
        }
        for (k = 0; k < 4; k++) { q[4 * k] = x + x0 + (k & 1 ? w : 0); q[4 * k + 1] = y0 + (k & 2 ? h : 0); q[4 * k + 2] = uu + (k & 1 ? uw : 0); q[4 * k + 3] = vv + (k & 2 ? vh : 0); }
        { uint16_t *y = ix + 6 * i, b = (uint16_t)(4 * i); y[0] = b + 1; y[1] = b; y[2] = b + 2; y[3] = b + 3; y[4] = b + 1; y[5] = b + 2; }
        x += adv + (i + 1 < n ? kern : 0);
    }
    pos[n] = x;
    { Class B = o_getClass("AP_GLBuffer"); vb = MSG(id, B, s_buf, (id, SEL, uint32_t, uint32_t, id), 0x8892, 0x88e4, ns_data(v, 64 * (n ? n : 1))); ib = MSG(id, B, s_buf, (id, SEL, uint32_t, uint32_t, id), 0x8893, 0x88e4, ns_data(ix, 12 * (n ? n : 1))); }
    free(v); free(ix);
#define PUT(off, val) { id old = IV(run, off, id); IV(run, off, id) = o_retain(val); o_release(old); }
    PUT(iRD, rd) PUT(iAB, vb) PUT(iIB, ib)
    IV(run, iPO, float *) = pos; IV(run, iGL, uint16_t *) = gl; IV(run, iST, int) = 0; IV(run, iEN, int) = (int)n;
    return run;
}
static id __cdecl h_runfor(id self, SEL c, const uint16_t *s, uint32_t n, float kern)
{
    id fd = MSG0(id, self, SELOF("fontData")); float pt; typedef float (__cdecl *ff)(id, SEL);
    if (!fd) return o_runfor(self, c, s, n, kern);
    pt = ((ff)o_lookup(self, SELOF("pointSize")))(self, SELOF("pointSize"));
    { id j = flag_name(s, n); uint16_t w[32]; if (j && (n = MultiByteToWideChar(CP_UTF8, 0, utf8(j), -1, (LPWSTR)w, 32)) > 1) return o_autorelease(make_run(fd, pt, kern, w, n - 1)); }
#ifdef SRJP_TEST
    test_run(s, n, utf8(MSG0(id, fd, SELOF("name"))), pt);
#endif
    if (pt > 60 && n > 4 && n < 16 && s[0] >= 0x2e80) pt *= 4.4f / n;       /* 精霊の名前の大見出し。5 字以上は枠に収まる大きさにする */
    return o_autorelease(make_run(fd, pt, kern, s, n));
}
static uint16_t *chars(id r) { float *p = IV(r, iPO, float *); uint16_t *g = IV(r, iGL, uint16_t *); return g + ((char*)g - (char*)p) / 4 - 1; }
static id sub(id r, int a, int b)
{
    if (b < a) b = a;
    return o_autorelease(MSG(id, MSG0(id, o_getClass("AP_Font_Run"), s_alloc), s_sub, (id, SEL, id, int, int), r, a, b));
}
static id cut(id r, int k, int skip, id *rest) { int a = IV(r, iST, int), b = IV(r, iEN, int); *rest = sub(r, k + skip, b); return sub(r, a, k); }
static id __cdecl h_splitw(id self, SEL c, float w, id *rest)
{
    float *p = IV(self, iPO, float *); uint16_t *ch = chars(self); int a = IV(self, iST, int), b = IV(self, iEN, int), i, best = a, skip = 0; (void)c;
    if (ch[a] == ' ' && a < b) skip = 0;
    for (i = a; i < b; i++) {
        if (ch[i] == ' ') { best = i; skip = 1; }
        else if (i > a && ch[i - 1] != ' ' && can_break(ch[i - 1], ch[i])) { best = i; skip = 0; }
        if (p[i + 1] - p[a] > w) {
            if (ch[i] == 0x3000 && i > a) { best = i; skip = 1; }                      /* 行末の全角空白は捨てる */
            if (best == a && !skip && in(NOHEAD, ch[a]) && a + 1 < b && !in(NOHEAD, ch[a + 1])) { best = a + 1; }   /* 行の途中から始まる約物は、行頭へ送らずはみ出させる */
            return cut(self, best, skip, rest);
        }
    }
    *rest = NULL; return o_autorelease(o_retain(self));
}
static id __cdecl h_splitl(id self, SEL c, id *rest)
{
    uint16_t *ch = chars(self); int a = IV(self, iST, int), b = IV(self, iEN, int), i; (void)c;
    for (i = a; i < b; i++) if (ch[i] == '\n') return cut(self, i, 1, rest);
    *rest = NULL; return o_autorelease(o_retain(self));
}
static id __cdecl h_splitb(id self, SEL c, id *rest)
{
    uint16_t *ch = chars(self); int a = IV(self, iST, int), b = IV(self, iEN, int), i; (void)c;
    for (i = a; i < b; i++) { if (ch[i] == ' ') return cut(self, i, 1, rest); if (i > a && can_break(ch[i - 1], ch[i])) return cut(self, i, 0, rest); }
    *rest = NULL; return o_autorelease(o_retain(self));
}
static id jp_data(face_t *f)
{
    if (!f->fd) { f->fd = MSG(id, o_getClass("AP_Font_Data"), SELOF("fontDataNamed:"), (id, SEL, id), ns_string(f->name)); if (f->fd) o_retain(f->fd); }
    return f->fd;
}
static void __cdecl h_render(id self, SEL c, tf_t t, col_t col)
{
    int a = IV(self, iST, int), b = IV(self, iEN, int), i, j; uint16_t *g = IV(self, iGL, uint16_t *); float *p = IV(self, iPO, float *); id fd = IV(self, iFD, id); pt_t o = IV(self, iOR, pt_t);
    if (IV(self, iIM, id) || a >= b) { o_render(self, c, t, col); return; }
    for (i = a; i < b; i = j) {
        int jp = g[i] > 255; id use = jp ? jp_data(&g_face[USE[info(fd)->use].face]) : fd;
        for (j = i + 1; j < b && (g[j] > 255) == jp; j++);
        if (!use) continue;
        IV(self, iST, int) = i; IV(self, iEN, int) = j; IV(self, iFD, id) = use; IV(self, iOR, pt_t).x = o.x + p[i] - p[a];
        o_render(self, c, t, col);
    }
    IV(self, iST, int) = a; IV(self, iEN, int) = b; IV(self, iFD, id) = fd; IV(self, iOR, pt_t) = o;
}
int font_init(void)
{
    uint32_t l; const uint8_t *r = res(2, &l); int i, k; static char names[4][16];
    if (!r || memcmp(r, "SRF1", 4)) return 0;
    g_nface = *(int*)(r + 4); if (g_nface < 1 || g_nface > 4) return 0; r += 8;
    for (i = 0; i < g_nface; i++) {
        face_t *f = &g_face[i]; uint8_t *h = f->file; f->n = ((int*)r)[0]; f->tex = ((int*)r)[1]; f->em = ((int*)r)[2]; f->scale = 1 / 16.f; f->g = (const jg_t*)(r + 12); r += 12 + f->n * sizeof(jg_t); f->res = 3 + i;
        sprintf(names[i], "SRJP%d", i); f->name = names[i]; f->map = (uint16_t*)calloc(65536, 2); if (!f->map) return 0;
        for (k = 0; k < f->n; k++) f->map[f->g[k].cp] = (uint16_t)(k + 1);
        /* ゲームが読む形の、空白と改行だけの字体 */
        memcpy(h, "fontex02", 8); *(int16_t*)(h + 8) = 2; *(int16_t*)(h + 14) = 880; *(int16_t*)(h + 16) = -120; *(int16_t*)(h + 20) = 1000; *(int16_t*)(h + 22) = (int16_t)f->tex; *(float*)(h + 24) = f->scale;
        *(uint32_t*)(h + 32) = 10; *(uint32_t*)(h + 52) = 32; *(uint16_t*)(h + 56) = 500;
    }
#define I(v, n) if ((v = objc_ivar("AP_Font_Run", n)) < 0) return 0;
    I(iAB, "_arrayBuffer") I(iIB, "_indexBuffer") I(iFD, "_fontData") I(iRD, "_runData") I(iGL, "_glyphs") I(iPO, "_positions") I(iST, "_start") I(iEN, "_end") I(iOR, "_origin") I(iIM, "_image")
    s_glyph = SELOF("glyphForChar:"); s_data = SELOF("dataForGlyph:"); s_kern = SELOF("kerningForGlyph1:glyph2:"); s_alloc = SELOF("alloc"); s_initrd = SELOF("initWithData:pointSize:kerning:glyphs:length:");
    s_sub = SELOF("initWithRun:start:end:"); s_buf = SELOF("bufferWithTarget:usage:data:"); s_bytes = SELOF("bytes"); s_mut = SELOF("dataWithLength:");
    { static const char *C = "AP_Font_Run"; Class c = o_getClass(C); if (!c || !o_getClass("AP_GLBuffer") || !o_getClass("PAK_Item") || !o_getClass("NSMutableData")) return 0;
      return objc_hook("PAK_Search", "item:", 1, h_item, &o_item) && objc_hook(C, "splitAtWidth:leaving:", 0, h_splitw, &o_splitw) && objc_hook(C, "splitAtLineBreakLeaving:", 0, h_splitl, &o_splitl)
          && objc_hook(C, "splitAtWordBreakLeaving:", 0, h_splitb, &o_splitb) && objc_hook(C, "renderWithBoundsToGL:color:", 0, h_render, &o_render) && objc_hook("UIFont", "runForChars:size:kerning:", 0, h_runfor, &o_runfor); }
}
