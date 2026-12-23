/*
 * 文章の差し替え。
 * 訳の表（資源 1）: 'SRT1', 件数, { 元の長さ, 元の FNV-1a 64, 種類, 語数, 中身の位置 }
 *   種類 0: JSON。中身は { 何番目の文字列か, 長さ, JSON に入れる形の UTF-8 }
 *           長さの最上位ビットが立つものは項目名を指し、その値（配列や辞書）を丸ごと替える（戦闘文）
 *   種類 1: 本体に書かれた文字列（ObjC の定数）。中身は { 元の長さ, FNV 64, 長さ, UTF-8 }
 *   種類 3: 描くときにだけ訳す名前（精霊や神。本体が検索の鍵にも使うので、文字列そのものは替えない）。中身は種類 1 と同じ形
 *   種類 4: 位置を決めて差しかえる（クレジットの HTML）。中身は { 元の位置, 消す長さ, 入れる長さ, UTF-8 }
 * 元の英文は表に持たず、長さと FNV が一致したものだけを替える。違う版では何も起きない。
 */
#include "srjp.h"
#pragma pack(push, 1)
typedef struct { uint32_t len; uint64_t h; uint32_t kind, n, ofs; } file_t;
#pragma pack(pop)
static const uint8_t *T; static uint32_t TL; static const file_t *F; static int FN;
static id g_done[256];
static id (__cdecl *o_data)(id, SEL);

/* JSON の文字列を順に数え、表にあるものを差し替える。
 * SorceryN.json が持つ「SorceryN.inkcontent の中の位置」も、訳の長さに合わせた値を表に入れてある */
static id convert(const file_t *f, const uint8_t *s, uint32_t n)
{
    const uint8_t *p = T + f->ofs, *e = s + n; uint32_t left = f->n, idx = 0, cap, i, want = left ? *(uint32_t*)p : ~0u; uint8_t *out, *q; id r;
    for (cap = n + 64, i = 0; i < f->n; i++) { uint32_t l = ((uint32_t*)p)[1] & 0x7fffffff; cap += l; p += 8 + l; }
    p = T + f->ofs; q = out = (uint8_t*)malloc(cap); if (!out) return NULL;
    while (s < e) {
        const uint8_t *t; uint32_t l;
        if (*s != '"') { *q++ = *s++; continue; }
        for (t = s + 1; t < e && *t != '"'; ) t += *t == '\\' ? 2 : 1;
        t++;
        if (idx != want) { memcpy(q, s, t - s); q += t - s; }
        else {
            l = ((uint32_t*)p)[1];
            if (l >> 31) {
                int d = 0; l &= 0x7fffffff; memcpy(q, s, t - s); q += t - s; *q++ = ':'; memcpy(q, p + 8, l); q += l;
                for (; t < e; t++) {        /* 元の値を読み飛ばす。中の文字列も番号には数える */
                    if (*t == '"') { idx++; for (t++; t < e && *t != '"'; t++) if (*t == '\\') t++; }
                    else if (*t == '{' || *t == '[') d++;
                    else if ((*t == '}' || *t == ']') && !--d) { t++; break; }
                }
            } else { *q++ = '"'; memcpy(q, p + 8, l); q += l; *q++ = '"'; }
            p += 8 + l; want = --left ? *(uint32_t*)p : ~0u;
        }
        idx++; s = t;
    }
#ifdef SRJP_TEST
    test_dump((int)(f - F), out, (uint32_t)(q - out));
#endif
    r = o_retain(ns_data(out, (uint32_t)(q - out))); dbg("text %d: %u -> %u, %u of %u\n", (int)(f - F), n, (uint32_t)(q - out), f->n - left, f->n);
    free(out); return r;
}
static id patch(const file_t *f, const uint8_t *s, uint32_t n)
{
    const uint8_t *p = T + f->ofs; uint32_t i, at = 0, k = 0, cap = n + 64; uint8_t *out; id r;
    for (i = 0; i < f->n; i++) { uint32_t l = ((uint32_t*)p)[2]; cap += l; p += 12 + l; }
    if (!(out = (uint8_t*)malloc(cap))) return NULL; p = T + f->ofs;
    for (i = 0; i < f->n; i++) { const uint32_t *w = (const uint32_t*)p; memcpy(out + k, s + at, w[0] - at); k += w[0] - at; memcpy(out + k, p + 12, w[2]); k += w[2]; at = w[0] + w[1]; p += 12 + w[2]; }
    memcpy(out + k, s + at, n - at); k += n - at; r = o_retain(ns_data(out, k)); free(out); return r;
}
static id __cdecl h_data(id self, SEL c)
{
    id d = o_data(self, c); uint32_t n, i; const uint8_t *b;
    if (!d) return d;
    n = MSG0(uint32_t, d, SELOF("length"));
    for (i = 0; i < (uint32_t)FN && F[i].len != n; i++);
    if (i == (uint32_t)FN) return d;
    b = MSG0(const uint8_t *, d, SELOF("bytes")); { uint64_t h = fnv(b, n);
    for (; i < (uint32_t)FN; i++) if (F[i].len == n && F[i].h == h && F[i].kind != 1 && F[i].kind != 3) {
        if (!g_done[i]) g_done[i] = F[i].kind == 4 ? patch(&F[i], b, n) : convert(&F[i], b, n);
        return g_done[i] ? g_done[i] : d;
    } }
    return d;
}
/* 本体に書かれた文字列: { クラス, 文字の番地, 長さ } の並びを探し、中身が表と一致したら日本語へ向ける */
static void constants(const file_t *f)
{
    typedef struct { uint32_t len; uint64_t h; const uint8_t *p; uint32_t n; } ent; ent *E = (ent*)malloc(sizeof *E * f->n); const uint8_t *p = T + f->ofs; uint32_t i, hit = 0, isa = 0; uint8_t has[4096] = {0};
    uint8_t *b = (uint8_t*)GetModuleHandleA(NULL); IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew); IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt); uint32_t top = (uint32_t)b + nt->OptionalHeader.SizeOfImage; int k, pass;
    if (!E) return;
    for (i = 0; i < f->n; i++) { memcpy(&E[i].len, p, 4); memcpy(&E[i].h, p + 4, 8); memcpy(&E[i].n, p + 12, 4); E[i].p = p + 16; p += 16 + E[i].n + 1; if (E[i].len < 4096) has[E[i].len] = 1; }
    /* 1 回目は長い文で「文字列のクラス」の番地を覚え、2 回目はそのクラスのものだけを替える（短い語が別の表に当たらないように） */
    for (pass = 0; pass < 2; pass++) for (k = 0; k < nt->FileHeader.NumberOfSections; k++) if (!memcmp(s[k].Name, ".data\0", 6)) {
        uint32_t *w = (uint32_t*)(b + s[k].VirtualAddress), *e = w + s[k].Misc.VirtualSize / 4 - 2, a0 = (uint32_t)b + 0x1000; DWORD old;
        for (; w < e; w++) {
            uint32_t a = w[1], l = w[2]; uint64_t h;
            if (pass ? w[0] != isa : isa || l < 40) continue;
            if (l >= 4096 || !has[l] || a < a0 || a + l >= top || ((const uint8_t*)a)[l]) continue;
            h = fnv((const uint8_t*)a, l);
            for (i = 0; i < f->n; i++) if (E[i].len == l && E[i].h == h) { if (!pass) { isa = w[0]; break; } VirtualProtect(w + 1, 8, PAGE_READWRITE, &old); w[1] = (uint32_t)E[i].p; w[2] = E[i].n; hit++; break; }
        }
    }
    dbg("constants %u hits for %u\n", hit, f->n); free(E);
}
/* 戦闘文: 相手を指す言葉と、つなぎ目の句読点 */
static id (__cdecl *o_name)(id, SEL, id, id, id), *(__cdecl *o_pron)(id, SEL, id), *(__cdecl *o_tidy)(id, SEL, id);
static id __cdecl h_name(id self, SEL c, id pron, id the, id ctx) { (void)the; return o_name(self, c, pron, ns_string(""), ctx); }
static id __cdecl h_pron(id self, SEL c, id p) { const char *s = utf8(p); (void)self; (void)c; return ns_string((s[0] | 32) == 'h' && s[1] == 'i' ? "相手の" : "相手"); }
static id __cdecl h_tidy(id self, SEL c, id str)
{
    const uint8_t *s = (const uint8_t*)utf8(str), *p; uint8_t *o, *q; id r; int jp = 0; uint32_t last = 0;
    for (p = s; *p; p++) jp |= *p >= 0xe3 && *p < 0xf0;
    if (!jp) return o_tidy(self, c, str);
    if (!(o = q = (uint8_t*)malloc(strlen((const char*)s) + 1))) return str;
    for (p = s; *p; ) {
        int n = *p < 0x80 ? 1 : *p < 0xe0 ? 2 : *p < 0xf0 ? 3 : 4; uint32_t u = n == 3 ? p[0] << 16 | p[1] << 8 | p[2] : *p;
        int stop = last == 0xe38082 || last == 0xefbc81 || last == 0xefbc9f || last == 0xe38081 || !last;      /* 。！？、 と文頭 */
        if ((u == 0xe38082 || u == 0xe38081) && stop) { if (u == 0xe38082 && last == 0xe38081) { q[-1] = 0x82; last = u; } p += n; continue; }
        if (u == ' ') { p++; continue; }
        memcpy(q, p, n); q += n; p += n; if (u != '>' ) last = u; if (u == '<') { while (*p && *p != '>') *q++ = *p++; if (*p) *q++ = *p++; last = last == '<' ? 1 : last; }
    }
    *q = 0; r = ns_string((const char*)o); free(o); return r;
}
/* 精霊や神の名: 画面に出す所でだけ日本語にする */
static const file_t *g_names;
static id name_ja(id n)
{
    const char *s = utf8(n); uint32_t l = (uint32_t)strlen(s), i; uint64_t h = fnv((const uint8_t*)s, l); const uint8_t *p = g_names ? T + g_names->ofs : NULL;
    for (i = 0; p && i < g_names->n; i++) { uint32_t a, b; uint64_t k; memcpy(&a, p, 4); memcpy(&k, p + 4, 8); memcpy(&b, p + 12, 4); if (a == l && k == h) return ns_string((const char*)p + 16); p += 17 + b; }
    return n;
}
/* 旗には大文字にした名が出る。字を並べる直前に、全部大文字の短い語だけを見て替える */
id flag_name(const uint16_t *s, uint32_t n)
{
    char t[16]; uint32_t i; id a, b; if (n < 3 || n > 12) return NULL;
    for (i = 0; i < n; i++) { if (!(s[i] >= 'A' && s[i] <= 'Z') && s[i] != '\'') return NULL; t[i] = (char)(i && s[i] != '\'' ? s[i] | 32 : s[i]); }
    t[n] = 0; a = ns_string(t); b = name_ja(a); return a == b ? NULL : b;
}
static id (__cdecl *o_spirit)(id, SEL, float, float, float, float, id, id, int, int, int), *(__cdecl *o_save)(id, SEL, id, int, int, int, int, id, id, int);
static id __cdecl h_spirit(id self, SEL c, float x, float y, float w, float h, id name, id desc, int is, int no, int fem) { return o_spirit(self, c, x, y, w, h, name_ja(name), desc, is, no, fem); }
static id __cdecl h_save(id self, SEL c, id name, int st, int gold, int rat, int comp, id story, id items, int fem) { return o_save(self, c, name_ja(name), st, gold, rat, comp, story, items, fem); }
/* サイコロ勝負の会話。元は英語の引用符を目印に、せりふを切り出し、末尾に賭けの中身を差しこむ。それを「」で行う */
/* 直前の字が、句点を足さなくてよい字か */
static int stop3(const char *q) { static const char *S[] = { "。", "、", "…", "！", "？", "「", "―" }; int i; for (i = 0; i < 7; i++) if (!memcmp(q - 3, S[i], 3)) return 1; return 0; }
static id (__cdecl *o_dlg)(id, SEL, id, int, id);
static id __cdecl h_dlg(id self, SEL c, id str, int only, id bid)
{
    const char *s = utf8(str), *b = bid ? utf8(bid) : "", *p, *end = NULL; char *o, *q; id r; int in = 0;
    if (!strstr(s, "「") && !strstr(s, "『")) for (p = s; ; p++) { if (!*p) return o_dlg(self, c, str, only, bid); if ((uint8_t)*p >= 0xe3) break; }
    for (p = s; (p = strstr(p, "」")) != NULL; p += 3) end = p;
    if (!(q = o = (char*)malloc(2 * strlen(s) + strlen(b) + 16))) return str;
    for (p = s; ; ) {
        if (*b && (end ? p == end : !*p)) {                 /* ここに賭けの中身を入れる */
            if (!end && !only) { memcpy(q, "「", 3); q += 3; }
            else if (q > o + 2 && !stop3(q)) { memcpy(q, "。", 3); q += 3; }
            strcpy(q, b); q += strlen(q); memcpy(q, "。", 3); q += 3; if (!end && !only) { memcpy(q, "」", 3); q += 3; }
        }
        if (!*p) break;
        if (!strncmp(p, "「", 3)) { in = 1; if (only) { p += 3; continue; } }
        else if (!strncmp(p, "」", 3)) { in = 0; if (only) { if (q > o + 2 && !stop3(q)) { memcpy(q, "。", 3); q += 3; } p += 3; continue; } }
        if (!only || in || !end) *q++ = *p;
        p++;
    }
    *q = 0; r = ns_string(o); free(o); return r;
}
int text_init(void)
{
    int i; T = res(1, &TL);
    if (!T || TL < 8 || memcmp(T, "SRT1", 4)) return 0;
    FN = *(int*)(T + 4); F = (const file_t*)(T + 8); if (FN > 256) return 0;
    if (!objc_hook("PAK_Item", "data", 0, h_data, &o_data)) return 0;
    for (i = 0; i < FN; i++) if (F[i].kind == 1) constants(&F[i]);
    if (FN) {
        objc_hook("CombatTextGenerator", "replaceMonsterName:prefixText:nameContext:", 0, h_name, &o_name);
        objc_hook("CombatTextGenerator", "genderedPronoun:", 0, h_pron, &o_pron);
        for (i = 0; i < FN; i++) if (F[i].kind == 3) g_names = &F[i];
        objc_hook("SpiritView", "initWithFrame:spiritName:description:isSpirit:noSpirit:isFemale:", 0, h_spirit, &o_spirit);
        objc_hook("SaveSummaryView", "initWithSpiritName:stamina:gold:rations:completions:storySummary:itemsSummary:asFemale:", 0, h_save, &o_save);
        objc_hook("DiceGame", "processDiceDialogue:creatingDialogue:appending:", 0, h_dlg, &o_dlg);
        objc_hook("CombatTextGenerator", "tidyPunctuationAndCasing:", 0, h_tidy, &o_tidy);
    }
    return 1;
}
