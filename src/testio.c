/*
 * テスト用（build.bat test のときだけ組み込む）。環境変数 SRJP_TEST=<_jp\test の場所> のときだけ動く。
 * 窓の題名は「SORCERYJP-TEST <pid>」。入力は SDL のイベントとして入れ、画面は glReadPixels で取る。保存先はテスト用フォルダへ向け、音は出さない。
 */
#include "srjp.h"
#include <stdarg.h>
#include <shlobj.h>
#pragma comment(lib, "ole32.lib")
typedef struct { volatile LONG req, ack, frame, w, h, err; char cmd[600]; } shm_t;
static shm_t *S; static int g_on; int g_english; static char g_dir[MAX_PATH]; static void *g_wnd; static uint32_t g_wid = 1; static CRITICAL_SECTION g_cs;
static HANDLE g_log, g_runs;
void dbg(const char *fmt, ...)
{
    char t[2048]; int n; DWORD w; va_list ap; if (!g_on) return;
    va_start(ap, fmt); n = _vsnprintf(t, sizeof t - 1, fmt, ap); va_end(ap); if (n < 0) n = sizeof t - 1;
    WriteFile(g_log, t, n, &w, NULL);
}
/* 描いた文を一度ずつ記録する */
void test_run(const uint16_t *s, int n, const char *font, float pt)
{
    static uint64_t seen[65536]; char t[6000]; int k; DWORD w; uint64_t h = fnv((const uint8_t*)s, n * 2) ^ fnv((const uint8_t*)font, (uint32_t)strlen(font)); uint32_t i = (uint32_t)h & 65535;
    if (!g_on || !n) return; while (seen[i] && seen[i] != h) i = (i + 1) & 65535; if (seen[i]) return; seen[i] = h;
    k = sprintf(t, "%s\t%.1f\t", font, pt); if (n > 1500) n = 1500; k += WideCharToMultiByte(CP_UTF8, 0, (LPCWSTR)s, n, t + k, sizeof t - k - 2, NULL, NULL);
    { int j; for (j = 0; j < k; j++) if (t[j] == '\n' || t[j] == '\r') t[j] = '|'; } t[k++] = '\n'; WriteFile(g_runs, t, k, &w, NULL);
}
static int (__cdecl *o_push)(void *);
static void ev(uint32_t type, int a, int b, int c, int d)
{
    uint32_t e[14] = {0}; static int px, py; e[0] = type; e[1] = GetTickCount(); e[2] = g_wid;
    if (type == 0x400) { e[4] = c; e[5] = a; e[6] = b; e[7] = a - px; e[8] = b - py; px = a; py = b; }
    if (type == 0x401 || type == 0x402) { e[4] = 1 | (type == 0x401) << 8 | 1 << 16; e[5] = a; e[6] = b; }
    if (type == 0x403) { e[4] = a; e[5] = b; }
    if (type == 0x300 || type == 0x301) { e[3] = type == 0x300; e[4] = a; e[5] = b; e[6] = c; }
    (void)d; if (o_push) o_push(e);
}
/* ゲームの時計だけを速める（speed n） */
static BOOL (WINAPI *o_qpc)(LARGE_INTEGER *); static volatile LONG g_speed = 1; static LONGLONG q_real, q_game;
static BOOL WINAPI h_qpc(LARGE_INTEGER *p)
{
    LARGE_INTEGER n; o_qpc(&n); EnterCriticalSection(&g_cs); if (!q_real) q_real = q_game = n.QuadPart;
    if (n.QuadPart > q_real) { q_game += (n.QuadPart - q_real) * g_speed; q_real = n.QuadPart; } p->QuadPart = q_game; LeaveCriticalSection(&g_cs); return TRUE;
}
static DWORD WINAPI th(LPVOID q)
{
    (void)q;
    for (;; Sleep(2)) if (S->req != S->ack) {
        int a = 0, b = 0, c = 0, d = 0, ms = 0, i; char *s = S->cmd; char v[32] = "";
        if (!strncmp(s, "shot ", 5)) continue;                       /* 撮影は描画の側で応える */
        sscanf(s, "%31s %d %d %d %d %d", v, &a, &b, &c, &d, &ms);
        if (!strcmp(v, "click")) { ev(0x400, a, b, 0, 0); Sleep(60); ev(0x401, a, b, 0, 0); Sleep(c ? c : 90); ev(0x402, a, b, 0, 0); }
        if (!strcmp(v, "speed")) g_speed = a;
        if (!strcmp(v, "move")) ev(0x400, a, b, 0, 0);
        if (!strcmp(v, "drag")) { ev(0x400, a, b, 0, 0); Sleep(40); ev(0x401, a, b, 0, 0); Sleep(60); for (i = 1; i <= 20; i++) { ev(0x400, a + (c - a) * i / 20, b + (d - b) * i / 20, 1, 0); Sleep((ms ? ms : 300) / 20); } Sleep(60); ev(0x402, c, d, 0, 0); }
        if (!strcmp(v, "wheel")) ev(0x403, 0, a, 0, 0);
        if (!strcmp(v, "key")) { ev(0x300, a, b, c, 0); Sleep(70); ev(0x301, a, b, c, 0); }
        InterlockedExchange(&S->ack, S->req);
    }
}
static void (__cdecl *o_swap)(void *); static void (__cdecl *o_dsize)(void *, int *, int *);
static void __cdecl h_swap(void *w)
{
    if (S->req != S->ack && !strncmp(S->cmd, "shot ", 5)) {
        typedef void (WINAPI *rp)(int, int, int, int, uint32_t, uint32_t, void *); rp r = (rp)((void *(__cdecl *)(const char *))GetProcAddress(GetModuleHandleA("SDL2.dll"), "SDL_GL_GetProcAddress"))("glReadPixels"); int x = 0, y = 0; void *p; FILE *f;
        if (o_dsize) o_dsize(w, &x, &y); S->w = x; S->h = y;
        if (r && x && (p = malloc(x * y * 4))) { r(0, 0, x, y, 0x1908, 0x1401, p); if ((f = fopen(S->cmd + 5, "wb")) != NULL) { fwrite(p, 4, x * y, f); fclose(f); } free(p); } else S->err++;
        InterlockedExchange(&S->ack, S->req);
    }
    S->frame++; o_swap(w);
}
static void *(__cdecl *o_cw)(const char *, int, int, int, int, uint32_t);
static void *__cdecl h_cw(const char *t, int x, int y, int w, int h, uint32_t f)
{
    char b[100], v[32]; (void)t; sprintf(b, "SORCERYJP-TEST %lu", GetCurrentProcessId());
    if (GetEnvironmentVariableA("SRJP_RES", v, 32)) sscanf(v, "%dx%d", &w, &h);
    dbg("window %d,%d %dx%d flags %x\n", x, y, w, h, f);
    return g_wnd = o_cw(b, 20, 20, w, h, f & ~(0x1001u | 0x80u | 0x40u));
}
static uint32_t (__cdecl *o_flags)(void *); static uint32_t __cdecl h_flags(void *w) { return (o_flags(w) | 0x604) & ~0x40u; }
static uint32_t (__cdecl *o_wid)(void *); static uint32_t __cdecl h_wid(void *w) { return g_wid = o_wid(w); }
static void __cdecl h_none(void *w) { (void)w; }
static int __cdecl h_zero(void *w, uint32_t f) { (void)w; (void)f; return 0; }
static int __cdecl h_smb(uint32_t f, const char *t, const char *m, void *w) { (void)f; (void)w; dbg("MSG %s: %s\n", t, m); return 0; }
static int WINAPI h_mb(HWND h, LPCWSTR t, LPCWSTR c, UINT u) { char a[1000]; (void)h; (void)c; (void)u; WideCharToMultiByte(CP_UTF8, 0, t, -1, a, 1000, 0, 0); dbg("MSGBOX %s\n", a); return IDOK; }
static HRESULT WINAPI h_cci(REFCLSID c, LPUNKNOWN u, DWORD x, REFIID i, LPVOID *o) { (void)c; (void)u; (void)x; (void)i; dbg("CoCreateInstance %08x\n", c->Data1); *o = NULL; return REGDB_E_CLASSNOTREG; }
static HRESULT WINAPI h_folder(REFIID id, DWORD f, HANDLE t, PWSTR *o)
{
    char p[MAX_PATH]; WCHAR w[MAX_PATH]; int n; (void)f; (void)t; (void)id;
    sprintf(p, "%s\\appdata", g_dir); CreateDirectoryA(p, NULL); n = MultiByteToWideChar(CP_ACP, 0, p, -1, w, MAX_PATH); *o = (PWSTR)CoTaskMemAlloc(n * 2); memcpy(*o, w, n * 2); dbg("folder %08x -> %s\n", id->Data1, p); return S_OK;
}
/* 訳の表と字の表は、作り直さずに試せるようファイルから読む */
const uint8_t *test_file(int id, uint32_t *len)
{
    static uint8_t *c[8]; static uint32_t n[8]; char f[MAX_PATH]; FILE *h; const char *P = PART == 3 ? "3" : PART == 4 ? "4" : "", *Q = PART >= 3 ? "34" : "", *U = PART >= 3 ? "_" : ""; if (id < 1 || id > 7) return NULL;
    if (!c[id]) { if (id == 1) sprintf(f, "%s\\..\\build\\text%s.bin", g_dir, P); else if (id == 7) sprintf(f, "%s\\..\\build\\image%s.bin", g_dir, P); else if (id == 2) sprintf(f, "%s\\..\\build\\font%s.bin", g_dir, Q); else sprintf(f, "%s\\..\\build\\font%s%s%d.png", g_dir, Q, U, id - 3);
        if (!(h = fopen(f, "rb"))) return NULL; fseek(h, 0, SEEK_END); n[id] = ftell(h); rewind(h); c[id] = (uint8_t*)malloc(n[id] + 1); fread(c[id], 1, n[id], h); fclose(h); }
    *len = n[id]; return c[id];
}
void test_dump(int k, const void *p, uint32_t n) { char f[MAX_PATH]; FILE *h; sprintf(f, "%s\\dump%d.json", g_dir, k); if ((h = fopen(f, "wb")) != NULL) { fwrite(p, 1, n, h); fclose(h); } }
static LONG CALLBACK veh(EXCEPTION_POINTERS *e)
{
    DWORD c = e->ExceptionRecord->ExceptionCode, *sp = (DWORD*)e->ContextRecord->Esp; int i, n = 0; static int cnt; HMODULE me = g_me;
    if (c < 0xc0000000 || c >= 0xd0000000 || cnt++ > 20) return 0;
    { HMODULE h; char n[260]; uint32_t *sp = (uint32_t*)e->ContextRecord->Esp, *bp = (uint32_t*)e->ContextRecord->Ebp; int i;
      for (i = -1; i < 14; i++) { uint32_t a = i < 0 ? (uint32_t)(uintptr_t)e->ExceptionRecord->ExceptionAddress : 0;
        if (i >= 0) { if (IsBadReadPtr(bp, 8)) break; a = bp[1]; bp = (uint32_t*)bp[0]; }
        if (GetModuleHandleExA(6, (LPCSTR)(uintptr_t)a, &h) && GetModuleFileNameA(h, n, 260)) dbg("  %s+%x\n", strrchr(n, '\\') + 1, a - (uint32_t)(uintptr_t)h); }
      (void)sp; }
    dbg("exc %x at %p info %x %x eax %x ecx %x me %p\n", c, e->ExceptionRecord->ExceptionAddress, (unsigned)e->ExceptionRecord->ExceptionInformation[0], (unsigned)e->ExceptionRecord->ExceptionInformation[1], e->ContextRecord->Eax, e->ContextRecord->Ecx, me);
    for (i = 0; i < 600 && n < 24 && !IsBadReadPtr(sp + i, 4); i++) if ((sp[i] > 0x401000 && sp[i] < 0x6ac000) || (sp[i] > (DWORD)me + 0x1000 && sp[i] < (DWORD)me + 0x30000)) { dbg("  [%d] %x\n", i, sp[i]); n++; }
    return 0;
}
void testio_init(void)
{
    char p[MAX_PATH]; HANDLE h; SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, FALSE };
    if (!GetEnvironmentVariableA("SRJP_TEST", g_dir, MAX_PATH)) return;
    sprintf(p, "%s\\log.txt", g_dir); g_log = CreateFileA(p, GENERIC_WRITE, 3, &sa, CREATE_ALWAYS, 0, NULL); sprintf(p, "%s\\runs.txt", g_dir); g_runs = CreateFileA(p, GENERIC_WRITE, 3, &sa, CREATE_ALWAYS, 0, NULL);
    g_on = 1; g_english = GetEnvironmentVariableA("SRJP_EN", p, 9) > 0; InitializeCriticalSection(&g_cs); AddVectoredExceptionHandler(1, veh);
    h = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096,  (PART == 3 ? "SRJP_TESTIO3" : PART == 4 ? "SRJP_TESTIO4" : "SRJP_TESTIO")); S = (shm_t*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(shm_t)); memset(S, 0, sizeof *S);
    CreateThread(NULL, 0, th, NULL, 0, NULL);
}
void *testio_proc(const char *n, void *real)
{
#define H(name, var, hook) if (!strcmp(n, name)) { *(void**)&var = real; return hook; }
    static void *dummy; if (!g_on) return NULL;
    if (!strcmp(n, "SDL_PushEvent")) { *(void**)&o_push = real; return NULL; }
    if (!strcmp(n, "SDL_GL_GetDrawableSize")) { *(void**)&o_dsize = real; return NULL; }
    H("QueryPerformanceCounter", o_qpc, h_qpc)
    H("SDL_GL_SwapWindow", o_swap, h_swap) H("SDL_CreateWindow", o_cw, h_cw) H("SDL_GetWindowFlags", o_flags, h_flags) H("SDL_GetWindowID", o_wid, h_wid)
    H("SDL_RaiseWindow", dummy, h_none) H("SDL_SetWindowFullscreen", dummy, h_zero) H("SDL_ShowSimpleMessageBox", dummy, h_smb) H("MessageBoxW", dummy, h_mb) H("CoCreateInstance", dummy, h_cci) H("SHGetKnownFolderPath", dummy, h_folder)
    return NULL;
}
