// Kleine Laufzeitbibliothek: Speicher, Strings, Formatierung, Vektoren.
#pragma once
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>

// XInput (eigene Deklarationen, damit keine Importbibliothek noetig ist)
#ifndef XINPUT_GAMEPAD_DPAD_UP
#define XINPUT_GAMEPAD_DPAD_UP 0x0001
#define XINPUT_GAMEPAD_DPAD_DOWN 0x0002
#define XINPUT_GAMEPAD_DPAD_LEFT 0x0004
#define XINPUT_GAMEPAD_DPAD_RIGHT 0x0008
#define XINPUT_GAMEPAD_START 0x0010
#define XINPUT_GAMEPAD_BACK 0x0020
#define XINPUT_GAMEPAD_LEFT_THUMB 0x0040
#define XINPUT_GAMEPAD_RIGHT_THUMB 0x0080
#define XINPUT_GAMEPAD_LEFT_SHOULDER 0x0100
#define XINPUT_GAMEPAD_RIGHT_SHOULDER 0x0200
#define XINPUT_GAMEPAD_A 0x1000
#define XINPUT_GAMEPAD_B 0x2000
#define XINPUT_GAMEPAD_X 0x4000
#define XINPUT_GAMEPAD_Y 0x8000
struct XINPUT_GAMEPAD { WORD wButtons; BYTE bLeftTrigger; BYTE bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; };
struct XINPUT_STATE { DWORD dwPacketNumber; XINPUT_GAMEPAD Gamepad; };
#endif

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t i32;
typedef int64_t i64;


void* mem_alloc(size_t n);
void* mem_realloc(void* p, size_t n);
void mem_free(void* p);


int str_cmp(const char* a, const char* b);
int str_icmp(const char* a, const char* b);
bool str_starts(const char* s, const char* pre);
bool str_ends(const char* s, const char* suf);
const char* str_find(const char* s, const char* sub);
size_t wlen(const WCHAR* s);
void wcopy(WCHAR* d, const WCHAR* s, size_t cap);
void wcat(WCHAR* d, const WCHAR* s, size_t cap);
int str_to_int(const char* s, int def);
bool is_digit(char c);

// Formatierung: %d %u %x %X %llx %llu %lld %s %c %f (eine Nachkommastelle) %.2f %p %%
int fmt_v(char* buf, int cap, const char* f, va_list ap);
int fmt(char* buf, int cap, const char* f, ...);

// Dynamischer UTF-8-String
struct Str {
    char* p; int n; int cap;
    void init() { p = 0; n = 0; cap = 0; }
    void free_() { if (p) mem_free(p); p = 0; n = cap = 0; }
    void reserve(int c);
    void clear() { n = 0; if (p) p[0] = 0; }
    void set(const char* s) { clear(); add(s); }
    void setn(const char* s, int len) { clear(); addn(s, len); }
    void add(const char* s) { if (s) addn(s, (int)strlen(s)); }
    void addn(const char* s, int len);
    void addc(char c) { addn(&c, 1); }
    void addf(const char* f, ...);
    const char* c() const { return p ? p : ""; }
    bool eq(const char* s) const { return str_cmp(c(), s ? s : "") == 0; }
    bool empty() const { return n == 0; }
};

template <class T> struct Vec {
    T* d; int n; int cap;
    void init() { d = 0; n = 0; cap = 0; }
    void free_() { if (d) mem_free(d); d = 0; n = cap = 0; }
    void clear() { n = 0; }
    void reserve(int c) {
        if (c <= cap) return;
        int nc = cap ? cap * 2 : 16; while (nc < c) nc *= 2;
        d = (T*)mem_realloc(d, sizeof(T) * nc); cap = nc;
    }
    T& push(const T& v) { reserve(n + 1); memcpy(&d[n], &v, sizeof(T)); return d[n++]; }
    T& operator[](int i) { return d[i]; }
    const T& operator[](int i) const { return d[i]; }
    void remove(int i) { if (i < 0 || i >= n) return; memmove(&d[i], &d[i + 1], sizeof(T) * (n - i - 1)); n--; }
};

// UTF-8 <-> UTF-16 (Ergebnis im Heap; mit mem_free freigeben)
WCHAR* utf8_to_w(const char* s);
char* w_to_utf8(const WCHAR* s);

// Zeit
u64 now_ms();

// Base64
void base64_enc(const u8* src, int n, Str* out);

// Kleinschreibung (ASCII + deutsche Umlaute in UTF-8 werden belassen)
void str_lower_ascii(char* s);

inline float fabsf_(float x) { return x < 0 ? -x : x; }
inline int iabs(int x) { return x < 0 ? -x : x; }
inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
inline float sqrtf_(float x) { return __builtin_sqrtf(x); }
