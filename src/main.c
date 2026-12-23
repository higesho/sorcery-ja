/*
 * Sorcery! Parts 1 & 2 日本語化パッチ（実行時部分）
 * SDL2.dll が使う winmm.dll の代理として読み込まれる。ゲームのファイルは書き換えない。
 *  - 文章: 書庫（.obb）から取り出した文章の中の英文だけを、メモリの上で日本語に替えて渡す（text.c）
 *  - 字体: 日本語の文字画像を加え、1 行の中で元の英字と混ぜて描く。日本語の折り返しと禁則もここ（font.c）
 * 差し替える場所は番地ではなく、本体が持つ Objective-C のクラス名とメソッド名で探す。
 */
#include "srjp.h"
void proxy_init(void);
HMODULE g_me;
Class (__cdecl *o_getClass)(const char *); SEL (__cdecl *o_sel)(const char *); IMP (__cdecl *o_lookup)(id, SEL);
id (__cdecl *o_retain)(id); void (__cdecl *o_release)(id); id (__cdecl *o_autorelease)(id);
static void *(__cdecl *o_im)(Class, SEL), *(__cdecl *o_cm)(Class, SEL), *(__cdecl *o_iv)(Class, const char *);
static IMP (__cdecl *o_set)(void *, IMP); static ptrdiff_t (__cdecl *o_off)(void *);

const uint8_t *res(int id, uint32_t *len)
{
#ifdef SRJP_TEST
    const uint8_t *test_file(int id, uint32_t *len); { const uint8_t *t = test_file(id, len); if (t) return t; }
#endif
    HRSRC r; r = FindResourceA(g_me, MAKEINTRESOURCEA(id), RT_RCDATA);
    if (!r) { *len = 0; return NULL; }
    *len = SizeofResource(g_me, r); return (const uint8_t*)LockResource(LoadResource(g_me, r));
}
uint64_t fnv(const uint8_t *p, uint32_t n) { uint64_t h = 0xcbf29ce484222325ull; while (n--) h = (h ^ *p++) * 0x100000001b3ull; return h; }
int objc_init(void)
{
    HMODULE m = GetModuleHandleA("objc2.dll"); if (!m) return 0;
#define G(v, n) if (!(*(void**)&v = (void*)GetProcAddress(m, n))) return 0;
    G(o_getClass, "objc_getClass") G(o_sel, "sel_registerName") G(o_lookup, "objc_msg_lookup") G(o_retain, "objc_retain") G(o_release, "objc_release") G(o_autorelease, "objc_autorelease")
    G(o_im, "class_getInstanceMethod") G(o_cm, "class_getClassMethod") G(o_iv, "class_getInstanceVariable") G(o_set, "method_setImplementation") G(o_off, "ivar_getOffset")
    return 1;
}
int objc_hook(const char *cls, const char *sel, int meta, void *hook, void *old)
{
    Class c = o_getClass(cls); void *m = c ? (meta ? o_cm : o_im)(c, o_sel(sel)) : NULL;
    if (!m) { dbg("no method %s %s\n", cls, sel); return 0; }
    *(IMP*)old = o_set(m, (IMP)hook); return 1;
}
int objc_ivar(const char *cls, const char *name)
{
    Class c = o_getClass(cls); void *v = c ? o_iv(c, name) : NULL;
    if (!v) { dbg("no ivar %s %s\n", cls, name); return -1; }
    return (int)o_off(v);
}
id ns_string(const char *s) { return MSG(id, o_getClass("NSString"), SELOF("stringWithUTF8String:"), (id, SEL, const char *), s); }
id ns_data(const void *p, uint32_t n) { return MSG(id, o_getClass("NSData"), SELOF("dataWithBytes:length:"), (id, SEL, const void *, uint32_t), p, n); }
const char *utf8(id s) { return s ? MSG0(const char *, s, SELOF("UTF8String")) : ""; }

static void start(void)
{
    static int done; if (done) return; done = 1;
#ifdef SRJP_TEST
    if (g_english) return;
#endif
    if (!objc_init()) { dbg("objc_init failed\n"); return; }
    if (!font_init()) { dbg("font_init failed\n"); return; }     /* 字が出せないなら、文章も替えない */
    if (!text_init()) dbg("text_init failed\n");
}
/* SDL_Init は本体の初期化の最初に呼ばれ、このときクラスはもう登録されている */
static int (__cdecl *o_sdlinit)(uint32_t);
static int __cdecl h_sdlinit(uint32_t f) { start(); return o_sdlinit(f); }
static void poke(void *at, void *v) { DWORD old; VirtualProtect(at, 4, PAGE_READWRITE, &old); *(void**)at = v; VirtualProtect(at, 4, old, &old); }
static void hook_iat(void)
{
    uint8_t *b = (uint8_t*)GetModuleHandleA(NULL); IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR*)(b + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
    for (; d->Name; d++) {
        uint32_t *n = (uint32_t*)(b + d->OriginalFirstThunk), *a = (uint32_t*)(b + d->FirstThunk);
        if (!d->OriginalFirstThunk) continue;
        for (; *n; n++, a++) {
            const char *s; void *h = NULL;
            if (*n & 0x80000000) continue;
            s = (const char*)(b + *n + 2);
            if (!strcmp(s, "SDL_Init")) { *(void**)&o_sdlinit = *(void**)a; h = h_sdlinit; }
            if (!strcmp(s, "SDL_GL_GetProcAddress")) h = image_proc(*(void**)a);
#ifdef SRJP_TEST
            if (!h) h = testio_proc(s, *(void**)a);
#endif
            if (h) { poke(a, h); dbg("iat %s %p\n", s, *(void**)a); }
        }
    }
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) {
        g_me = h; DisableThreadLibraryCalls(h); proxy_init();
#ifdef SRJP_TEST
        testio_init();
#endif
        if (GetModuleHandleA("objc2.dll") && GetModuleHandleA("SDL2.dll")) hook_iat();
    }
    return TRUE;
}
