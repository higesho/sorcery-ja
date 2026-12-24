/*
 * 文字の入った画像（呪文書のページ、旗、札など）を日本語にする。
 * 画像が GPU へ送られるところで、中身のハッシュ（資源 7 の表）が合うものだけを展開し、英字を周りの色で消して日本語の字を重ねる。
 * 元の画像はパッチに含まない。合わない画像はそのまま通す。
 */
#include "srjp.h"
typedef void (WINAPI *tex_t)(uint32_t, int, int, int, int, int, uint32_t, uint32_t, const void *);
typedef void (WINAPI *ctex_t)(uint32_t, int, uint32_t, int, int, int, int, const void *);
static tex_t o_tex; static ctex_t o_ctex;
/* 32 ビットずつの多項式ハッシュ */
static uint64_t poly(const void *p, uint32_t n) { const uint32_t *w = (const uint32_t*)p; uint64_t h = 0; for (n /= 4; n; n--) h = h * 0x9e3779b97f4a7c15ull + *w++; return h; }
/* ---- 資源 7: "SRI1", 画像の数, 指示の数, 字の形の数, 画像{鍵, 大きさ, 指示の先頭, 指示の数}, 指示, 字の形{場所, 幅, 高さ} */
#pragma pack(push, 1)
typedef struct { uint64_t key; uint32_t size; uint16_t first, n; } ent_t;
typedef struct { uint8_t op, r, g, b; int16_t x, y, w, h, a, m; } op_t;      /* 1 消す（r=1 明るい字、2 白い字、a=しきい値、m=範囲の形） 2 描く 3 透明にする 4 地図の線を消す 5 地図に線の字を描く（a=線の濃さ）。r=3 は形の内側の色だけを埋める */
typedef struct { uint32_t at; uint16_t w, h; } shape_t;
#pragma pack(pop)
static const uint8_t *R; static const ent_t *E; static const op_t *O; static const shape_t *M; static uint32_t NE, NM;
static int image_load(void)
{
    static int st; uint32_t l; if (st) return st > 0;
    R = res(7, &l); if (!R || l < 16 || memcmp(R, "SRI1", 4)) { st = -1; return 0; }
    NE = ((uint32_t*)R)[1]; NM = ((uint32_t*)R)[3]; E = (const ent_t*)(R + 16); O = (const op_t*)(E + NE); M = (const shape_t*)(O + ((uint32_t*)R)[2]); st = 1; return 1;
}
static uint8_t *shape(int i, int *w, int *h)
{
    uint8_t *o; const uint8_t *p; uint32_t n, k = 0; if ((uint32_t)i >= NM) return NULL;
    *w = M[i].w; *h = M[i].h; n = *w * *h; p = R + M[i].at; if (!(o = (uint8_t*)malloc(n + 16))) return NULL;
    while (k < n) { int c = (*p & 15) + 1; memset(o + k, (*p >> 4) * 17, c); k += c; p++; }
    return o;
}
/* BC1 / BC3 を RGBA に開く */
static void unpack(const uint8_t *s, int bc3, int w, int h, uint8_t *d)
{
    int x, y, i, j;
    for (y = 0; y < h; y += 4) for (x = 0; x < w; x += 4) {
        uint8_t a[8], c[4][4]; uint64_t ab = 0; uint32_t cb; uint16_t c0, c1;
        if (bc3) { a[0] = s[0]; a[1] = s[1]; for (i = 2; i < 8; i++) a[i] = a[0] > a[1] ? (uint8_t)(((8 - i) * a[0] + (i - 1) * a[1]) / 7) : i < 6 ? (uint8_t)(((6 - i) * a[0] + (i - 1) * a[1]) / 5) : i == 6 ? 0 : 255; memcpy(&ab, s + 2, 6); s += 8; }
        c0 = *(const uint16_t*)s; c1 = *(const uint16_t*)(s + 2); cb = *(const uint32_t*)(s + 4); s += 8;
        for (i = 0; i < 2; i++) { uint16_t v = i ? c1 : c0; int r = v >> 11, g = v >> 5 & 63, b = v & 31; c[i][0] = (uint8_t)(r << 3 | r >> 2); c[i][1] = (uint8_t)(g << 2 | g >> 4); c[i][2] = (uint8_t)(b << 3 | b >> 2); c[i][3] = 255; }
        for (i = 0; i < 4; i++) if (bc3 || c0 > c1) { c[2][i] = (uint8_t)((2 * c[0][i] + c[1][i]) / 3); c[3][i] = (uint8_t)((c[0][i] + 2 * c[1][i]) / 3); } else { c[2][i] = (uint8_t)((c[0][i] + c[1][i]) / 2); c[3][i] = 0; }
        for (j = 0; j < 4; j++) for (i = 0; i < 4; i++, cb >>= 2, ab >>= 3) if (x + i < w && y + j < h) { uint8_t *q = d + 4 * ((y + j) * w + x + i); memcpy(q, c[cb & 3], 4); if (bc3) q[3] = a[ab & 7]; }
    }
}
/* 幅 2rx+1、高さ 2ry+1 の和（はみ出しは 0）。t は作業場所 */
static void box(const float *s, float *d, float *t, int w, int h, int rx, int ry)
{
    int x, y; double *c = (double*)calloc(w > h ? w + 1 : h + 1, 8 * 1); double *col = (double*)calloc(w, 8); if (!c || !col) { free(c); free(col); return; }
    for (y = 0; y < h; y++) { const float *p = s + y * w; for (x = 0; x < w; x++) c[x + 1] = c[x] + p[x]; for (x = 0; x < w; x++) { int a = x - rx, b = x + rx + 1; t[y * w + x] = (float)(c[b > w ? w : b] - c[a < 0 ? 0 : a]); } }
    for (y = 0; y < ry && y < h; y++) for (x = 0; x < w; x++) col[x] += t[y * w + x];
    for (y = 0; y < h; y++) { const float *in = y + ry < h ? t + (y + ry) * w : NULL, *out = y - ry - 1 >= 0 ? t + (y - ry - 1) * w : NULL; for (x = 0; x < w; x++) { if (in) col[x] += in[x]; if (out) col[x] -= out[x]; d[y * w + x] = (float)col[x]; } }
    free(c); free(col);
}
static void dilate(const float *s, float *d, int n, int step, int lines, int next, int r)      /* 1 方向の最大値 */
{
    int l, i, k; for (l = 0; l < lines; l++) { const float *p = s + l * next; float *q = d + l * next; int at = -1; float v = -1e9f;
        for (i = 0; i < n; i++) {
            if (at < i - r) { v = -1e9f; at = i - r; for (k = i - r < 0 ? 0 : i - r; k <= i + r && k < n; k++) if (p[k * step] >= v) { v = p[k * step]; at = k; } }
            else if (i + r < n && p[(i + r) * step] >= v) { v = p[(i + r) * step]; at = i + r; }
            q[i * step] = v;
        } }
}
static void erase(uint8_t *px, int W, int H, const op_t *o)
{
    static const int RR[5] = { 4, 10, 30, 80, 200 }; int x = o->x, y = o->y, w = o->w, h = o->h, n, i, j, k, sw, sh, map = o->r == 3; uint8_t *P = NULL, *left; float *f, *S, *m, *g, *t, *q, *c[4], *nn;
    if (x < 0 || y < 0 || x + w > W || y + h > H || w < 8 || h < 8) return;
    n = w * h; if (o->m >= 0 && (!(P = shape(o->m, &sw, &sh)) || sw != w || sh != h)) { free(P); return; }
    f = (float*)malloc(sizeof(float) * n * 10); left = (uint8_t*)calloc(n, 2); if (!f || !left) { free(f); free(left); free(P); return; }
    S = f; m = f + n; g = f + 2 * n; t = f + 3 * n; q = f + 4 * n; nn = f + 5 * n; for (i = 0; i < 4; i++) c[i] = f + (6 + i) * n;
#define PX(i) (px + 4 * ((y + (i) / w) * W + x + (i) % w))
#undef IN
#define IN(i) (map || (!P || P[i] > 127) && PX(i)[3] > 40)
    for (i = 0; i < n; i++) {
        const uint8_t *p = PX(i); int hi = p[0] > p[1] ? p[0] : p[1], lo = p[0] < p[1] ? p[0] : p[1]; if (p[2] > hi) hi = p[2]; if (p[2] < lo) lo = p[2];
        S[i] = o->r == 2 ? (float)-lo : o->r ? (float)-hi : (p[0] + 2 * p[1] + p[2]) / 4.f; q[i] = IN(i) ? S[i] : -1e9f;
    }
    if (map) { if (P) for (i = 0; i < n; i++) left[i] = P[i] > 127; }
    else if (o->a) {
        if (o->r == 2) { for (i = 0; i < n; i++) q[i] = IN(i) && S[i] < -o->a ? 1.f : 0.f; goto grow; }
        dilate(q, t, w, 1, h, w, 20); dilate(t, m, h, w, w, 1, 12);
        for (i = 0; i < n; i++) { g[i] = m[i] > -1e8f; m[i] *= g[i]; }
        box(m, c[0], t, w, h, 20, 12); box(g, c[1], t, w, h, 20, 12);
        for (i = 0; i < n; i++) q[i] = IN(i) && S[i] < c[0][i] / (c[1][i] > .001f ? c[1][i] : .001f) - o->a ? 1.f : 0.f;
    grow:
        dilate(q, t, w, 1, h, w, 3); dilate(t, m, h, w, w, 1, 3);
        for (i = 0; i < n; i++) left[i] = m[i] > .5f && IN(i);
    } else for (i = 0; i < n; i++) left[i] = IN(i) && i % w >= 3 && i % w < w - 3 && i / w >= 3 && i / w < h - 3;
    for (i = 0; i < n; i++) q[i] = IN(i) && !left[i] ? 1.f : 0.f;
    memcpy(left + n, left, n);
    { uint8_t *src = (uint8_t*)malloc(4 * n); if (src) {
        for (i = 0; i < n; i++) memcpy(src + 4 * i, PX(i), 4);
        for (j = 0; j < 5; j++) { float need = j < 4 ? (2 * RR[j] + 1) * (2 * RR[j] + 1) * .12f : .99f; int rest = 0;
            for (i = 0; i < n && !rest; i++) rest = left[i]; if (!rest) break;
            box(q, nn, t, w, h, RR[j], RR[j]); for (k = 0; k < 4; k++) { for (i = 0; i < n; i++) m[i] = src[4 * i + k] * q[i]; box(m, c[k], t, w, h, RR[j], RR[j]); }
            for (i = 0; i < n; i++) if (left[i] && nn[i] >= need) { uint8_t *p = PX(i); for (k = 0; k < (map ? 3 : 4); k++) p[k] = (uint8_t)(c[k][i] / nn[i]); left[i] = 0; }
        } free(src); } }
    free(f); free(left); free(P);
}
static void draw(uint8_t *px, int W, int H, const op_t *o)
{
    int w, h, x, y, k; uint8_t *s = shape(o->m, &w, &h); if (!s) return;
    for (y = 0; y < h; y++) if (o->y + y >= 0 && o->y + y < H) for (x = 0; x < w; x++) if (s[y * w + x] && o->x + x >= 0 && o->x + x < W) {
        uint8_t *p = px + 4 * ((o->y + y) * W + o->x + x); float q = s[y * w + x] * o->a / 65025.f, a = p[3] / 255.f, t = q + a * (1 - q), f = q / t;
        for (k = 0; k < 3; k++) p[k] = (uint8_t)(p[k] * (1 - f) + (&o->r)[k] * f + .5f);
        p[3] = (uint8_t)(t * 255 + .5f);
    }
    free(s);
}
/* 地図（α の層に 255=紙、60 前後=線 が入っている） */
static void line(uint8_t *px, int W, int H, const op_t *o)
{
    int w, h, x, y; uint8_t *s = shape(o->m, &w, &h); if (!s) return;
    for (y = 0; y < h; y++) if (o->y + y >= 0 && o->y + y < H) for (x = 0; x < w; x++) if (o->x + x >= 0 && o->x + x < W) {
        uint8_t *p = px + 4 * ((o->y + y) * W + o->x + x) + 3; int v = s[y * w + x];
        if (o->op == 5) *p = (uint8_t)((*p * (255 - v) + o->a * v + 127) / 255); else if (v > 127) *p = 255;
    }
    free(s);
}
/* 64 画素のます目ごとの「α を変えた」「色を変えた」の印。大きい画像は、印のある所だけを圧縮し直す */
#define TILE 64
static uint8_t g_mark[64 * 64]; static int g_big;
static void mark(const op_t *o, int W, int H)
{
    int w = o->w, h = o->h, x, y; if (o->op != 1) { w = M[o->m].w; h = M[o->m].h; }
    for (y = o->y / TILE; y <= (o->y + h) / TILE && y < H / TILE && y < 64; y++) for (x = o->x / TILE; x <= (o->x + w) / TILE && x < W / TILE && x < 64; x++) g_mark[y * 64 + x] |= o->op == 1 ? 2 : 1;
}
static void pack_block(const uint8_t *px, int W, uint8_t *d, int what)
{
    int i, j, k;
    if (what & 1) {
        int hi = 0, lo = 255, a[8]; uint64_t b = 0;
        for (i = 0; i < 16; i++) { int v = px[4 * ((i >> 2) * W + (i & 3)) + 3]; if (v > hi) hi = v; if (v < lo) lo = v; }
        a[0] = hi; a[1] = lo; for (i = 2; i < 8; i++) a[i] = ((8 - i) * hi + (i - 1) * lo) / 7;
        if (hi > lo) for (i = 0; i < 16; i++) { int v = px[4 * ((i >> 2) * W + (i & 3)) + 3], best = 0, e = 999; for (j = 0; j < 8; j++) { k = v > a[j] ? v - a[j] : a[j] - v; if (k < e) { e = k; best = j; } } b |= (uint64_t)best << (3 * i); }
        d[0] = (uint8_t)hi; d[1] = (uint8_t)lo; memcpy(d + 2, &b, 6);
    }
    if (what & 2) {
        int hi = -1, lo = 9999, c[4][3], ih = 0, il = 0; uint16_t e[2]; uint32_t b = 0;
        for (i = 0; i < 16; i++) { const uint8_t *p = px + 4 * ((i >> 2) * W + (i & 3)); k = p[0] + 2 * p[1] + p[2]; if (k > hi) { hi = k; ih = i; } if (k < lo) { lo = k; il = i; } }
        for (j = 0; j < 2; j++) { const uint8_t *p = px + 4 * (((j ? il : ih) >> 2) * W + ((j ? il : ih) & 3)); e[j] = (uint16_t)(((p[0] * 31 + 127) / 255) << 11 | ((p[1] * 63 + 127) / 255) << 5 | ((p[2] * 31 + 127) / 255)); }
        if (e[0] < e[1]) { uint16_t t = e[0]; e[0] = e[1]; e[1] = t; }
        for (j = 0; j < 2; j++) { c[j][0] = (e[j] >> 11) * 255 / 31; c[j][1] = (e[j] >> 5 & 63) * 255 / 63; c[j][2] = (e[j] & 31) * 255 / 31; }
        for (k = 0; k < 3; k++) { c[2][k] = (2 * c[0][k] + c[1][k]) / 3; c[3][k] = (c[0][k] + 2 * c[1][k]) / 3; }
        if (e[0] != e[1]) for (i = 0; i < 16; i++) { const uint8_t *p = px + 4 * ((i >> 2) * W + (i & 3)); int best = 0, m = 1 << 30; for (j = 0; j < 4; j++) { int r = p[0] - c[j][0], g = p[1] - c[j][1], l = p[2] - c[j][2]; k = r * r + 2 * g * g + l * l; if (k < m) { m = k; best = j; } } b |= (uint32_t)best << (2 * i); }
        memcpy(d + 8, e, 4); memcpy(d + 12, &b, 4);
    }
}
/* 印のある所だけを差しかえた圧縮データを作る（lv = 縮小の段） */
static uint8_t *repack(const uint8_t *px, int w, int h, int lv, const void *src, int n)
{
    uint8_t *d = (uint8_t*)malloc(n); int x, y; if (!d) return NULL; memcpy(d, src, n);
    if (lv <= 4) for (y = 0; y < h; y += 4) for (x = 0; x < w; x += 4) { int m = g_mark[((y << lv) / TILE) * 64 + (x << lv) / TILE]; if (m) pack_block(px + 4 * (y * w + x), w, d + 16 * ((y / 4) * (w / 4) + x / 4), m); }
    return d;
}
/* 表にある画像なら、日本語にした RGBA を返す */
uint8_t *image_make(const void *p, int n, int w, int h, int bc3)
{
    uint32_t i, k; uint64_t key; uint8_t *d; if (!image_load()) return NULL;
    for (i = 0; i < NE && E[i].size != (uint32_t)n; i++); if (i == NE) return NULL;
    key = poly(p, n); for (; i < NE && !(E[i].key == key && E[i].size == (uint32_t)n); i++); if (i == NE) return NULL;
    if (!(d = (uint8_t*)malloc(4 * w * h))) return NULL; g_big = bc3 == 1 && w >= 2048 && h >= 2048; if (g_big) memset(g_mark, 0, sizeof g_mark);
    unpack((const uint8_t*)p, bc3, w, h, d);
    for (k = 0; k < E[i].n; k++) { const op_t *o = &O[E[i].first + k]; int y;
        if (g_big) mark(o, w, h);
        if (o->op >= 4) line(d, w, h, o); else if (o->op == 1) erase(d, w, h, o); else if (o->op == 2) draw(d, w, h, o);
        else if (o->op == 3 && o->x >= 0 && o->y >= 0 && o->x + o->w <= w && o->y + o->h <= h) for (y = 0; y < o->h; y++) memset(d + 4 * ((o->y + y) * w + o->x), 0, 4 * o->w); }
    dbg("image %u/%u %dx%d\n", i, NE, w, h); return d;
}
/* 縮小版（mip）も、作った絵から作る */
static uint8_t *g_px; static int g_w, g_h, g_lv; static uint32_t g_target;
static void half(void)
{
    int w = g_w > 1 ? g_w / 2 : 1, h = g_h > 1 ? g_h / 2 : 1, x, y, k;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (k = 0; k < 4; k++) { int x2 = 2 * x + 1 < g_w ? 2 * x + 1 : 2 * x < g_w ? 2 * x : 0, y2 = 2 * y + 1 < g_h ? 2 * y + 1 : 2 * y < g_h ? 2 * y : 0, x1 = 2 * x < g_w ? 2 * x : 0, y1 = 2 * y < g_h ? 2 * y : 0;
        g_px[4 * (y * w + x) + k] = (uint8_t)((g_px[4 * (y1 * g_w + x1) + k] + g_px[4 * (y1 * g_w + x2) + k] + g_px[4 * (y2 * g_w + x1) + k] + g_px[4 * (y2 * g_w + x2) + k] + 2) / 4); }
    g_w = w; g_h = h;
}
static void WINAPI h_ctex(uint32_t t, int lv, uint32_t f, int w, int h, int b, int n, const void *p)
{
    int bc3 = f == 0x83f3 || f == 0x8c4f;
#ifdef SRJP_TEST
    if (!lv && w >= 1024) dbg("ctex %x %x %dx%d n %d key %08x%08x\n", t, f, w, h, n, (uint32_t)(poly(p, n) >> 32), (uint32_t)poly(p, n));
#endif
    if (!lv) {
        free(g_px); g_px = NULL;
        if (t == 0x0de1 && p && o_tex && (bc3 || f == 0x83f0 || f == 0x83f1 || f == 0x8c4c || f == 0x8c4d) && n == ((w + 3) / 4) * ((h + 3) / 4) * (bc3 ? 16 : 8) && (g_px = image_make(p, n, w, h, bc3)) != NULL) { g_w = w; g_h = h; g_lv = 0; g_target = t; }
    } else if (g_px && t == g_target && lv == g_lv + 1) { half(); g_lv = lv; if (g_w != w || g_h != h) { free(g_px); g_px = NULL; } }
    else { free(g_px); g_px = NULL; }
    if (g_px && g_big) { uint8_t *d = repack(g_px, w, h, lv, p, n); if (d) { o_ctex(t, lv, f, w, h, b, n, d); free(d); if (lv >= 4) { free(g_px); g_px = NULL; } return; } }
    else if (g_px) { o_tex(t, lv, f >= 0x8c00 ? 0x8c43 : 0x8058, w, h, b, 0x1908, 0x1401, g_px); return; }
    o_ctex(t, lv, f, w, h, b, n, p);
}
static void *(__cdecl *o_gpa)(const char *);
static void *__cdecl h_gpa(const char *n)
{
    void *p = o_gpa(n); if (!p) return p;
    if (!strcmp(n, "glCompressedTexImage2D")) { *(void**)&o_ctex = p; return h_ctex; }
    if (!strcmp(n, "glTexImage2D")) *(void**)&o_tex = p;
    return p;
}
void *image_proc(void *real) { *(void**)&o_gpa = real; return h_gpa; }
