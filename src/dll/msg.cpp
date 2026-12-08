// Meldungstabellen des Spiels (.m4s): ID -> Text, Text -> ID.
// Aufbau: "#M4S#", Anzahl bei 0x10, Tabelle bei 0x14; je Eintrag zwei relative Versaetze
// (Schluessel ASCII, Text UTF-16), relativ zum Tabelleneintrag.
#include "mod.h"

struct MsgEntry { u32 keyOff; u32 textOff; u32 hText; u32 hKey; };

static Str g_pool;                 // alle Zeichenketten (UTF-8, mit 0)
static Vec<MsgEntry> g_entries;
static int* g_byText;   static int g_byTextCap;
static int* g_byKey;    static int g_byKeyCap;
static volatile LONG g_ready;
static volatile LONG g_loading;
static char g_code[8];
static int g_files;

static u32 hash_str(const char* s) {
    u32 h = 2166136261u;
    for (; *s; s++) h = (h ^ (u8)*s) * 16777619u;
    return h ? h : 1;
}

// Text fuer den Vergleich normalisieren: Zeilenumbrueche und mehrfache Leerzeichen zu einem Leerzeichen
void msg_normalize(const char* in, Str* out) {
    out->clear();
    bool sp = false;
    for (const char* p = in; *p; p++) {
        char c = *p;
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') { sp = true; continue; }
        if (sp && out->n) out->addc(' ');
        sp = false;
        out->addc(c);
    }
}

static void add_file(const WCHAR* path) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD sz = GetFileSize(h, 0), got = 0;
    if (sz < 0x18 || sz > 8 * 1024 * 1024) { CloseHandle(h); return; }
    u8* b = (u8*)mem_alloc(sz + 4);
    ReadFile(h, b, sz, &got, 0);
    CloseHandle(h);
    if (got != sz || memcmp(b, "#M4S#", 5) != 0) { mem_free(b); return; }
    u32 n = *(u32*)(b + 0x10), tab = *(u32*)(b + 0x14);
    Str norm; norm.init();
    for (u32 i = 0; i < n && tab + i * 8 + 8 <= sz; i++) {
        u32 io = *(u32*)(b + tab + i * 8), so = *(u32*)(b + tab + i * 8 + 4);
        u32 ka = tab + i * 8 + io, sa = tab + i * 8 + so;
        if (ka >= sz || sa >= sz) continue;
        u32 ke = ka; while (ke < sz && b[ke]) ke++;
        if (ke >= sz || ke - ka > 120) continue;
        u32 se = sa; while (se + 1 < sz && (b[se] || b[se + 1])) se += 2;
        int wl = (int)(se - sa) / 2;
        WCHAR* w = (WCHAR*)mem_alloc((wl + 1) * 2);
        memcpy(w, b + sa, wl * 2); w[wl] = 0;
        char* u = w_to_utf8(w);
        mem_free(w);
        msg_normalize(u, &norm);
        mem_free(u);
        MsgEntry e;
        e.keyOff = g_pool.n; g_pool.addn((const char*)b + ka, ke - ka); g_pool.addc(0);
        e.textOff = g_pool.n; g_pool.add(norm.c()); g_pool.addc(0);
        g_entries.push(e);
    }
    norm.free_();
    mem_free(b);
    g_files++;
}

static void walk(const WCHAR* dir, int depth, const char* code, bool inLocalize) {
    if (depth > 9) return;
    WCHAR pat[600]; wcopy(pat, dir, 600); wcat(pat, L"*", 600);
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW(pat, &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    WCHAR wcode[8]; for (int i = 0; i < 8; i++) wcode[i] = (WCHAR)code[i];
    do {
        if (fd.cFileName[0] == '.') continue;
        WCHAR p[600]; wcopy(p, dir, 600); wcat(p, fd.cFileName, 600);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            char* n = w_to_utf8(fd.cFileName);
            bool isLoc = str_icmp(n, "localize") == 0;
            bool skip = str_icmp(n, "movie") == 0 || str_icmp(n, "sound") == 0 || str_icmp(n, "stage") == 0 ||
                        str_icmp(n, "chara") == 0 || str_icmp(n, "USF4Access") == 0;
            bool otherLang = inLocalize && str_icmp(n, code) != 0;
            mem_free(n);
            if (skip || otherLang) continue;
            wcat(p, L"\\", 600);
            walk(p, depth + 1, code, isLoc || inLocalize);
        } else if (inLocalize) {
            size_t l = wlen(fd.cFileName);
            if (l > 4 && (fd.cFileName[l - 4] == '.') && (fd.cFileName[l - 3] | 32) == 'm' && fd.cFileName[l - 2] == '4' && (fd.cFileName[l - 1] | 32) == 's') {
                // nur Dateien im Ordner der Sprache (…\localize\<CODE>\datei.m4s)
                WCHAR* last = p; for (WCHAR* q = p; *q; q++) if (*q == '\\') last = q;
                WCHAR* prev = p; for (WCHAR* q = p; q < last; q++) if (*q == '\\') prev = q + 1;
                bool ok = true;
                for (int i = 0; code[i]; i++) if ((prev[i] | 32) != (wcode[i] | 32)) ok = false;
                if (ok) add_file(p);
            }
        }
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}

static void build_index() {
    int n = g_entries.n;
    int cap = 64; while (cap < n * 2 + 16) cap *= 2;
    g_byText = (int*)mem_alloc(sizeof(int) * cap); g_byTextCap = cap;
    g_byKey = (int*)mem_alloc(sizeof(int) * cap); g_byKeyCap = cap;
    for (int i = 0; i < cap; i++) { g_byText[i] = -1; g_byKey[i] = -1; }
    for (int i = 0; i < n; i++) {
        MsgEntry& e = g_entries[i];
        e.hText = hash_str(g_pool.p + e.textOff);
        e.hKey = hash_str(g_pool.p + e.keyOff);
        // Text -> erster Eintrag (spaetere Dateien desselben Schluessels ueberschreiben beim Schluessel)
        u32 k = e.hText & (cap - 1);
        while (g_byText[k] >= 0 && str_cmp(g_pool.p + g_entries[g_byText[k]].textOff, g_pool.p + e.textOff) != 0) k = (k + 1) & (cap - 1);
        if (g_byText[k] < 0) g_byText[k] = i;
        k = e.hKey & (cap - 1);
        while (g_byKey[k] >= 0 && str_cmp(g_pool.p + g_entries[g_byKey[k]].keyOff, g_pool.p + e.keyOff) != 0) k = (k + 1) & (cap - 1);
        g_byKey[k] = i;   // spaetere Dateien (Patches) gewinnen
    }
}

static DWORD WINAPI load_thread(void*) {
    u64 t0 = now_ms();
    g_pool.init(); g_entries.init(); g_files = 0;
    walk(g_gameDir, 0, g_code, false);
    build_index();
    logf("Meldungstabellen %s: %d Dateien, %d Eintraege, %d ms.", g_code, g_files, g_entries.n, (int)(now_ms() - t0));
    InterlockedExchange(&g_ready, 1);
    InterlockedExchange(&g_loading, 0);
    return 0;
}

void msg_load_async(const char* code) {
    if (g_loading || (g_ready && str_icmp(code, g_code) == 0)) return;
    if (g_ready) {
        // Sprache gewechselt: alte Tabellen bleiben im Speicher (selten), neue laden
        InterlockedExchange(&g_ready, 0);
    }
    fmt(g_code, sizeof(g_code), "%s", code);
    InterlockedExchange(&g_loading, 1);
    HANDLE h = CreateThread(0, 0, load_thread, 0, 0, 0);
    if (h) CloseHandle(h); else InterlockedExchange(&g_loading, 0);
}

bool msg_ready() { return g_ready != 0; }
int msg_count() { return g_ready ? g_entries.n : 0; }

const char* msg_key_for_text(const char* utf8) {
    if (!g_ready || !utf8 || !*utf8) return 0;
    Str n; n.init(); msg_normalize(utf8, &n);
    const char* r = 0;
    if (n.n) {
        u32 h = hash_str(n.c());
        for (u32 k = h & (g_byTextCap - 1); g_byText[k] >= 0; k = (k + 1) & (g_byTextCap - 1)) {
            MsgEntry& e = g_entries[g_byText[k]];
            if (e.hText == h && str_cmp(g_pool.p + e.textOff, n.c()) == 0) { r = g_pool.p + e.keyOff; break; }
        }
    }
    n.free_();
    return r;
}

const char* msg_text_for_key(const char* key) {
    if (!g_ready || !key) return 0;
    u32 h = hash_str(key);
    for (u32 k = h & (g_byKeyCap - 1); g_byKey[k] >= 0; k = (k + 1) & (g_byKeyCap - 1)) {
        MsgEntry& e = g_entries[g_byKey[k]];
        if (e.hKey == h && str_cmp(g_pool.p + e.keyOff, key) == 0) return g_pool.p + e.textOff;
    }
    return 0;
}
