#pragma once
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#ifdef SRJP_TEST
void dbg(const char *fmt, ...);
void testio_init(void);
void *testio_proc(const char *name, void *real);
void test_run(const uint16_t *s, int n, const char *font, float pt);
void test_dump(int k, const void *p, uint32_t n);
extern int g_english;
#else
#define dbg(...) ((void)0)
#endif
/* ---- Objective-C（objc2.dll）。クラスもメソッドも変数も、すべて名前で探す */
typedef void *id; typedef const void *SEL; typedef void *Class; typedef void (*IMP)(void);
extern Class (__cdecl *o_getClass)(const char *);
extern SEL (__cdecl *o_sel)(const char *);
extern IMP (__cdecl *o_lookup)(id, SEL);
extern id (__cdecl *o_retain)(id); extern void (__cdecl *o_release)(id); extern id (__cdecl *o_autorelease)(id);
#define SELOF(n) (o_sel(n))
#define MSG(ret, obj, sel, types, ...) ((ret (__cdecl *) types)o_lookup((id)(obj), (sel)))((id)(obj), (sel), __VA_ARGS__)
#define MSG0(ret, obj, sel) ((ret (__cdecl *)(id, SEL))o_lookup((id)(obj), (sel)))((id)(obj), (sel))
int objc_init(void);
int objc_hook(const char *cls, const char *sel, int meta, void *hook, void *old);
int objc_ivar(const char *cls, const char *name);
id ns_string(const char *utf8);
id ns_data(const void *p, uint32_t n);
const char *utf8(id s);
/* ---- */
extern HMODULE g_me;
const uint8_t *res(int id, uint32_t *len);
uint64_t fnv(const uint8_t *p, uint32_t n);
int text_init(void);     /* text.c */
int font_init(void); void *image_proc(void *real);     /* font.c */
const uint8_t *font_file(const char *name, uint32_t *len);
