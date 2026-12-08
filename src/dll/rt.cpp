#include "rt.h"

static HANDLE g_heap;
void* mem_alloc(size_t n) { if (!g_heap) g_heap = GetProcessHeap(); return HeapAlloc(g_heap, 8 /*HEAP_ZERO_MEMORY*/, n ? n : 1); }
void* mem_realloc(void* p, size_t n) { if (!g_heap) g_heap = GetProcessHeap(); if (!p) return mem_alloc(n); return HeapReAlloc(g_heap, 8, p, n ? n : 1); }
void mem_free(void* p) { if (p) HeapFree(g_heap ? g_heap : GetProcessHeap(), 0, p); }

int str_cmp(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return (u8)*a - (u8)*b;
}
static char lc(char c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int str_icmp(const char* a, const char* b) {
    while (*a && lc(*a) == lc(*b)) { a++; b++; }
    return (u8)lc(*a) - (u8)lc(*b);
}
bool str_starts(const char* s, const char* pre) { while (*pre) { if (*s++ != *pre++) return false; } return true; }
bool str_ends(const char* s, const char* suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && str_cmp(s + a - b, suf) == 0;
}
const char* str_find(const char* s, const char* sub) {
    size_t n = strlen(sub);
    if (!n) return s;
    for (; *s; s++) if (memcmp(s, sub, n) == 0) return s;
    return 0;
}
size_t wlen(const WCHAR* s) { size_t n = 0; while (s[n]) n++; return n; }
void wcopy(WCHAR* d, const WCHAR* s, size_t cap) { size_t i = 0; for (; s[i] && i + 1 < cap; i++) d[i] = s[i]; d[i] = 0; }
void wcat(WCHAR* d, const WCHAR* s, size_t cap) { size_t n = wlen(d); if (n < cap) wcopy(d + n, s, cap - n); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
int str_to_int(const char* s, int def) {
    if (!s) return def;
    while (*s == ' ') s++;
    bool neg = false;
    if (*s == '-') { neg = true; s++; } else if (*s == '+') s++;
    if (!is_digit(*s)) return def;
    int v = 0;
    while (is_digit(*s)) { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}
void str_lower_ascii(char* s) { for (; *s; s++) *s = lc(*s); }

// ---------------------------------------------------------------- Formatierung
struct Out { char* b; int cap; int n; void put(char c) { if (n + 1 < cap) b[n] = c; n++; } };
static void put_u(Out& o, u64 v, int base, bool upper, int width, char pad) {
    char t[32]; int k = 0;
    const char* dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do { t[k++] = dg[v % base]; v /= base; } while (v && k < 31);
    while (k < width) t[k++] = pad;
    while (k) o.put(t[--k]);
}
int fmt_v(char* buf, int cap, const char* f, va_list ap) {
    Out o{buf, cap, 0};
    for (; *f; f++) {
        if (*f != '%') { o.put(*f); continue; }
        f++;
        char pad = ' '; int width = 0; int prec = -1; int lng = 0;
        while (*f == '-' || *f == '+' || *f == '#') f++;   // Flags werden ignoriert
        if (*f == '0') { pad = '0'; f++; }
        if (*f == '*') { width = va_arg(ap, int); f++; }
        while (is_digit(*f)) { width = width * 10 + (*f - '0'); f++; }
        if (*f == '.') { f++; prec = 0; while (is_digit(*f)) { prec = prec * 10 + (*f - '0'); f++; } }
        while (*f == 'l') { lng++; f++; }
        if (*f == 'z') { lng = 2; f++; }
        switch (*f) {
        case 'd': {
            i64 v = lng ? va_arg(ap, i64) : va_arg(ap, int);
            if (v < 0) { o.put('-'); v = -v; }
            put_u(o, (u64)v, 10, false, width, pad); break;
        }
        case 'u': { u64 v = lng ? va_arg(ap, u64) : va_arg(ap, unsigned); put_u(o, v, 10, false, width, pad); break; }
        case 'x': case 'X': { u64 v = lng ? va_arg(ap, u64) : va_arg(ap, unsigned); put_u(o, v, 16, *f == 'X', width, pad); break; }
        case 'p': { u64 v = (u64)va_arg(ap, void*); put_u(o, v, 16, false, 1, '0'); break; }
        case 'c': o.put((char)va_arg(ap, int)); break;
        case 's': {
            const char* s = va_arg(ap, const char*); if (!s) s = "(null)";
            int len = 0; while (s[len] && (prec < 0 || len < prec)) len++;
            for (int k = len; k < width; k++) o.put(' ');
            for (int k = 0; k < len; k++) o.put(s[k]);
            break;
        }
        case 'f': {
            double v = va_arg(ap, double);
            if (prec < 0) prec = 1;
            if (v != v) { o.put('n'); o.put('a'); o.put('n'); break; }
            if (v < 0) { o.put('-'); v = -v; }
            if (v > 1e15) v = 1e15;
            u64 mul = 1; for (int i = 0; i < prec; i++) mul *= 10;
            u64 iv = (u64)(v * (double)mul + 0.5);
            put_u(o, iv / mul, 10, false, 1, '0');
            if (prec > 0) { o.put('.'); put_u(o, iv % mul, 10, false, prec, '0'); }
            break;
        }
        case '%': o.put('%'); break;
        default: o.put('%'); o.put(*f); break;
        }
        if (!*f) break;
    }
    if (cap > 0) buf[o.n < cap ? o.n : cap - 1] = 0;
    return o.n;
}
int fmt(char* buf, int cap, const char* f, ...) {
    va_list ap; va_start(ap, f); int r = fmt_v(buf, cap, f, ap); va_end(ap); return r;
}

// ---------------------------------------------------------------- Str
void Str::reserve(int c) {
    if (c + 1 <= cap) return;
    int nc = cap ? cap * 2 : 32; while (nc < c + 1) nc *= 2;
    p = (char*)mem_realloc(p, nc); cap = nc;
}
void Str::addn(const char* s, int len) {
    if (len <= 0) { if (!p) { reserve(1); p[0] = 0; } return; }
    reserve(n + len);
    memcpy(p + n, s, len); n += len; p[n] = 0;
}
void Str::addf(const char* f, ...) {
    char tmp[1024];
    va_list ap; va_start(ap, f); int r = fmt_v(tmp, sizeof(tmp), f, ap); va_end(ap);
    if (r >= (int)sizeof(tmp)) r = sizeof(tmp) - 1;
    addn(tmp, r);
}

WCHAR* utf8_to_w(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, 0, 0);
    if (n <= 0) { WCHAR* w = (WCHAR*)mem_alloc(2); w[0] = 0; return w; }
    WCHAR* w = (WCHAR*)mem_alloc(sizeof(WCHAR) * (n + 1));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
char* w_to_utf8(const WCHAR* s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, 0, 0, 0, 0);
    if (n <= 0) { char* c = (char*)mem_alloc(1); c[0] = 0; return c; }
    char* c = (char*)mem_alloc(n + 1);
    WideCharToMultiByte(CP_UTF8, 0, s, -1, c, n, 0, 0);
    return c;
}

u64 now_ms() { return GetTickCount64(); }

void base64_enc(const u8* src, int n, Str* out) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < n; i += 3) {
        u32 v = src[i] << 16;
        if (i + 1 < n) v |= src[i + 1] << 8;
        if (i + 2 < n) v |= src[i + 2];
        out->addc(t[(v >> 18) & 63]);
        out->addc(t[(v >> 12) & 63]);
        out->addc(i + 1 < n ? t[(v >> 6) & 63] : '=');
        out->addc(i + 2 < n ? t[v & 63] : '=');
    }
}
