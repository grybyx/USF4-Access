// Texte und Menues: Das Spiel zeigt alle Menues mit Scaleform GFx. Es schickt Texte ueber
// GFxMovie::SetVariable (Pfad, Wert) und GFxMovie::Invoke (Methode, Argumente) an die Filme,
// die Filme melden sich ueber ExternalInterface zurueck. Alle drei Wege werden abgefangen,
// protokolliert und - soweit es Spieltexte aus den Meldungstabellen sind - vorgelesen.
#include "mod.h"

void msg_normalize(const char* in, Str* out);

// ------------------------------------------------------------ GFxValue (Scaleform 3, 32 Bit): Typ +0, Wert +8
enum { GV_UNDEF = 0, GV_NULL = 1, GV_BOOL = 2, GV_NUM = 3, GV_STR = 4, GV_WSTR = 5, GV_OBJ = 6, GV_ARR = 7, GV_DISP = 8 };

// Schnelles Lesen von Zeichenketten: Seite einmal mit VirtualQuery pruefen, dann direkt lesen
struct PageCache { uptr lo, hi; };
static bool page_ok(PageCache& pc, uptr p) {
    uptr& okLo = pc.lo; uptr& okHi = pc.hi;
    if (p >= okLo && p < okHi) return true;
    if (p < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((void*)p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
    DWORD pr = mbi.Protect & 0xff;
    if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
    if (!(pr & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
    okLo = (uptr)mbi.BaseAddress; okHi = okLo + mbi.RegionSize;
    return true;
}
static int copy_str(uptr p, char* out, int cap) {
    int n = 0; PageCache pc = {0, 0};
    while (n < cap - 1) {
        if (!page_ok(pc, p + n)) break;
        char c = *(const char*)(p + n);
        if (!c) break;
        out[n++] = c;
    }
    out[n] = 0;
    return n;
}
static int copy_wstr(uptr p, WCHAR* out, int cap) {
    int n = 0; PageCache pc = {0, 0};
    while (n < cap - 1) {
        if (!page_ok(pc, p + n * 2) || !page_ok(pc, p + n * 2 + 1)) break;
        WCHAR c = *(const WCHAR*)(p + n * 2);
        if (!c) break;
        out[n++] = c;
    }
    out[n] = 0;
    return n;
}

static void gv_describe(uptr v, Str* out, Str* textOut) {
    u32 type = rdd(v) & 0x8F;
    switch (type) {
    case GV_UNDEF: out->add("undef"); break;
    case GV_NULL: out->add("null"); break;
    case GV_BOOL: out->add(rdb(v + 8) ? "true" : "false"); break;
    case GV_NUM: {
        double d = 0; rd(&d, v + 8, 8);
        long long i = (long long)d;
        if ((double)i == d) out->addf("%lld", i); else out->addf("%.2f", (float)d);
        break;
    }
    case GV_STR: {
        uptr p = rdd(v + 8);
        char buf[600];
        copy_str(p, buf, sizeof(buf));
        out->addc('"'); out->add(buf); out->addc('"');
        if (textOut) textOut->set(buf);
        break;
    }
    case GV_WSTR: {
        uptr p = rdd(v + 8);
        WCHAR w[600];
        copy_wstr(p, w, 600);
        char* u = w_to_utf8(w);
        out->addc('"'); out->add(u); out->addc('"');
        if (textOut) textOut->set(u);
        mem_free(u);
        break;
    }
    default: out->addf("obj%u", (unsigned)type); break;
    }
}

// ------------------------------------------------------------ Ereignisse (aus beliebigen Threads) -> Warteschlange
enum EvKind { EV_SETVAR = 1, EV_INVOKE = 2, EV_EXTIF = 3, EV_ITEM = 4 };
struct UiEvent {
    int kind;
    uptr movie;
    char name[160];     // Pfad bzw. Methode
    char args[700];     // Beschreibung der Argumente
    char text[700];     // erster Text-Wert (UTF-8) oder leer
    double num;         // erste Zahl
    bool hasNum;
    double nums[4];     // alle Zahlen der Reihe nach
    int nNums;
    u64 t;
};
static CRITICAL_SECTION g_cs;
static UiEvent* g_ring;
static const int RING = 256;
static volatile int g_head, g_tail;
static volatile LONG g_dropped;

static void push_event(int kind, uptr movie, const char* name, uptr args, u32 n) {
    if (!g_ring || g_shutdown) return;
    if (n > 12) n = 12;
    Str a; a.init(); Str txt; txt.init();
    double num = 0; bool hasNum = false;
    double nums[4] = {0, 0, 0, 0}; int nNums = 0;
    for (u32 i = 0; i < n; i++) {
        if (i) a.add(", ");
        uptr v = args + i * 16;
        Str t; t.init();
        gv_describe(v, &a, &t);
        if (!t.empty() && txt.empty()) txt.set(t.c());
        if ((rdd(v) & 0x8F) == GV_NUM) {
            double d = 0; rd(&d, v + 8, 8);
            if (!hasNum) { num = d; hasNum = true; }
            if (nNums < 4) nums[nNums++] = d;
        }
        t.free_();
    }
    EnterCriticalSection(&g_cs);
    int next = (g_head + 1) % RING;
    if (next == g_tail) { InterlockedIncrement(&g_dropped); LeaveCriticalSection(&g_cs); a.free_(); txt.free_(); return; }
    UiEvent& e = g_ring[g_head];
    e.kind = kind; e.movie = movie;
    fmt(e.name, sizeof(e.name), "%s", name ? name : "?");
    fmt(e.args, sizeof(e.args), "%s", a.c());
    fmt(e.text, sizeof(e.text), "%s", txt.c());
    e.num = num; e.hasNum = hasNum; e.t = now_ms();
    for (int i = 0; i < 4; i++) e.nums[i] = nums[i];
    e.nNums = nNums;
    g_head = next;
    LeaveCriticalSection(&g_cs);
    a.free_(); txt.free_();
}

static void safe_name(uptr p, char* out, int cap) { copy_str(p, out, cap); }

// ------------------------------------------------------------ Hooks auf die virtuellen Methoden des Films
typedef bool(__thiscall* SetVar_t)(void* self, const char* path, const void* val, int type);
typedef bool(__thiscall* Invoke_t)(void* self, const char* method, void* result, const void* args, u32 n);
typedef void(__thiscall* Callback_t)(void* self, void* movie, const char* method, const void* args, u32 n);

struct VtHook { uptr vtbl; void* orig; };
static VtHook g_setvar[8], g_invoke[8], g_callback[8];
static int g_nSetvar, g_nInvoke, g_nCallback;

static void* find_orig(VtHook* t, int n, uptr vtbl) {
    for (int i = 0; i < n; i++) if (t[i].vtbl == vtbl) return t[i].orig;
    return 0;
}

static bool in_exe(uptr a) {
    uptr nt = g_exeBase + rdd(g_exeBase + 0x3c);
    u32 size = rdd(nt + 0x50);
    return a >= g_exeBase + 0x1000 && a < g_exeBase + size;
}

// ------------------------------------------------------------ Fenster der Menue-Filme auslesen (DynamicWindow)
// Die Filme fuehren den Cursor selbst. Nach einer Eingabe (im selben Thread, nach dem Original) werden
// Cursor, Name, Wert und Hilfetext des Fensters per GetVariable gelesen und als Ereignis weitergegeben.
typedef bool(__thiscall* GetVar_t)(void* self, void* out, const char* path);
static int g_pathStyle;          // 0 unbekannt, 1 "a.3.b", 2 "a[3].b"
static volatile LONG g_polling;

struct GOut { u32 type; u32 iface; union { double d; u32 p; u8 b; } v; };

static bool gv_get(uptr movie, const char* path, GOut* o) {
    memset(o, 0, sizeof(*o));
    GetVar_t f = (GetVar_t)rdd(rdd(movie) + 12 * 4);
    if (!f || !in_exe((uptr)f)) return false;
    bool ok = f((void*)movie, o, path);
    return ok && (o->type & 0x8F) != GV_UNDEF;
}
static bool gv_num(uptr movie, const char* path, double* d) {
    GOut o; if (!gv_get(movie, path, &o)) return false;
    u32 t = o.type & 0x8F;
    if (t == GV_NUM) { *d = o.v.d; return true; }
    if (t == GV_BOOL) { *d = o.v.b ? 1 : 0; return true; }
    return false;
}
static bool gv_str(uptr movie, const char* path, char* out, int cap) {
    out[0] = 0;
    GOut o; if (!gv_get(movie, path, &o)) return false;
    u32 t = o.type & 0x8F;
    uptr p = o.v.p;
    if ((o.type & 0x40) && (t == GV_STR || t == GV_WSTR)) p = rdd(p);   // verwaltete Zeichenkette: Zeiger auf Zeiger
    if (t == GV_STR) { copy_str(p, out, cap); return true; }
    if (t == GV_WSTR) {
        WCHAR w[300]; copy_wstr(p, w, 300);
        char* u = w_to_utf8(w); fmt(out, cap, "%s", u); mem_free(u); return true;
    }
    if (t == GV_NUM) { fmt(out, cap, "%d", (int)o.v.d); return true; }
    if (t == GV_BOOL) { fmt(out, cap, "%s", o.v.b ? "true" : "false"); return true; }
    return false;
}
// Pfad mit Index bauen: base + ".3" + rest bzw. base + "[3]" + rest
static void ipath(char* out, int cap, const char* base, int idx, const char* rest) {
    if (g_pathStyle == 2) fmt(out, cap, "%s[%d]%s", base, idx, rest);
    else fmt(out, cap, "%s.%d%s", base, idx, rest);
}

static const char* WND_CANDIDATES[] = {"dynWnd", "menu_wnd", "menuWnd", "wnd_1p_menu", "wnd_2p_menu", "bakWnd", 0};
static const char* DESC_CANDIDATES[] = {"expWnd.help_tf_.text", "help_wnd.help_tf_.text", "help_text.help_tf_.text", 0};

static void poll_window(uptr movie, int page, const char* why) {
    if (InterlockedExchange(&g_polling, 1)) return;
    char w[64] = "";
    double d;
    if (page >= 0) {
        // Hauptmenue-Film: Seiten in der Liste item_list
        for (int st = 1; st <= 2 && !w[0]; st++) {
            int save = g_pathStyle; if (!g_pathStyle) g_pathStyle = st;
            char p[96]; ipath(p, sizeof(p), "item_list", page, ".item_index_");
            if (gv_num(movie, p, &d)) { ipath(w, sizeof(w), "item_list", page, ""); }
            else if (!save) g_pathStyle = 0;
        }
    } else {
        for (int i = 0; WND_CANDIDATES[i]; i++) {
            char p[96]; fmt(p, sizeof(p), "%s.item_index_", WND_CANDIDATES[i]);
            if (gv_num(movie, p, &d)) { fmt(w, sizeof(w), "%s", WND_CANDIDATES[i]); break; }
        }
    }
    if (!w[0]) { InterlockedExchange(&g_polling, 0); return; }
    int idx = (int)d;
    // Pfadform fuer Listenelemente lernen
    char p[160], name[160] = "", val[200] = "", desc[400] = "";
    if (!g_pathStyle) {
        fmt(p, sizeof(p), "%s.item_list_.%d.name_", w, idx);
        if (gv_str(movie, p, name, sizeof(name))) g_pathStyle = 1;
        else { fmt(p, sizeof(p), "%s.item_list_[%d].name_", w, idx); if (gv_str(movie, p, name, sizeof(name))) g_pathStyle = 2; }
        logf("UI: Pfadform fuer Listen: %d", g_pathStyle);
    }
    char base[96]; fmt(base, sizeof(base), "%s.item_list_", w);
    double n = 0;
    fmt(p, sizeof(p), "%s.length", base); gv_num(movie, p, &n);
    ipath(p, sizeof(p), base, idx, ".name_"); gv_str(movie, p, name, sizeof(name));
    if (!name[0] || !str_starts(name, "ID")) { char t[160]; ipath(p, sizeof(p), base, idx, ".tf_.text"); if (gv_str(movie, p, t, sizeof(t)) && t[0]) fmt(name, sizeof(name), "%s", t); }
    // Wert: Spinbox (spin_ oder sub_), Text, Stufe, Umschalter
    const char* subs[] = {".spin_", ".sub_"};
    for (int s = 0; s < 2 && !val[0]; s++) {
        char sb[64]; fmt(sb, sizeof(sb), "%s", subs[s]);
        double si = 0, sl = 0;
        ipath(p, sizeof(p), base, idx, sb); size_t L = strlen(p);
        fmt(p + L, sizeof(p) - L, ".spin_list_.length");
        if (gv_num(movie, p, &sl) && sl > 0) {
            ipath(p, sizeof(p), base, idx, sb); L = strlen(p); fmt(p + L, sizeof(p) - L, ".index_");
            if (gv_num(movie, p, &si)) {
                char q[200]; ipath(q, sizeof(q), base, idx, sb); L = strlen(q);
                if (g_pathStyle == 2) fmt(q + L, sizeof(q) - L, ".spin_list_[%d]", (int)si); else fmt(q + L, sizeof(q) - L, ".spin_list_.%d", (int)si);
                gv_str(movie, q, val, sizeof(val));
            }
            continue;
        }
        ipath(p, sizeof(p), base, idx, sb); L = strlen(p); fmt(p + L, sizeof(p) - L, ".text_");
        if (gv_str(movie, p, val, sizeof(val)) && val[0]) continue;
        ipath(p, sizeof(p), base, idx, sb); L = strlen(p); fmt(p + L, sizeof(p) - L, ".switch_state_");
        if (gv_str(movie, p, val, sizeof(val)) && val[0]) { char t[64]; fmt(t, sizeof(t), "SWITCH:%s", val); fmt(val, sizeof(val), "%s", t); continue; }
        ipath(p, sizeof(p), base, idx, sb); L = strlen(p); fmt(p + L, sizeof(p) - L, ".index_");
        if (gv_num(movie, p, &si)) fmt(val, sizeof(val), "LEVEL:%d", (int)si);
    }
    double en = 1;
    ipath(p, sizeof(p), base, idx, ".enable_"); gv_num(movie, p, &en);
    // sichtbare Eintraege zaehlen und Position bestimmen
    int vis = 0, pos = 0;
    for (int i = 0; i < (int)n && i < 40; i++) {
        double v = 1;
        ipath(p, sizeof(p), base, i, ".mc_._visible");
        if (gv_num(movie, p, &v) && v == 0) continue;
        vis++;
        if (i == idx) pos = vis;
    }
    if (!pos) { pos = idx + 1; vis = (int)n; }
    for (int i = 0; DESC_CANDIDATES[i]; i++) if (gv_str(movie, DESC_CANDIDATES[i], desc, sizeof(desc)) && desc[0]) break;
    if (!desc[0]) { fmt(p, sizeof(p), "%s.help_tf_.text", w); gv_str(movie, p, desc, sizeof(desc)); }
    // Ereignis: Name|Wert|Beschreibung, Zahlen: Index, Position, Anzahl, aktiv, Seite
    char packed[700];
    fmt(packed, sizeof(packed), "%s\x1f%s\x1f%s", name, val, desc);
    if (g_ring && !g_shutdown) {
        EnterCriticalSection(&g_cs);
        int next = (g_head + 1) % RING;
        if (next != g_tail) {
            UiEvent& e = g_ring[g_head];
            memset(&e, 0, sizeof(e));
            e.kind = EV_ITEM; e.movie = movie;
            fmt(e.name, sizeof(e.name), "%s|%s", w, why);
            fmt(e.text, sizeof(e.text), "%s", packed);
            e.nums[0] = idx; e.nums[1] = pos; e.nums[2] = vis; e.nums[3] = en; e.nNums = 4; e.hasNum = true; e.num = page;
            e.t = now_ms();
            g_head = next;
        }
        LeaveCriticalSection(&g_cs);
    }
    InterlockedExchange(&g_polling, 0);
}

static bool __fastcall hk_setvar(void* self, void*, const char* path, const void* val, int type) {
    SetVar_t o = (SetVar_t)find_orig(g_setvar, g_nSetvar, rdd((uptr)self));
    char nm[160]; safe_name((uptr)path, nm, sizeof(nm));
    push_event(EV_SETVAR, (uptr)self, nm, (uptr)val, 1);
    return o ? o(self, path, val, type) : false;
}

static bool __fastcall hk_invoke(void* self, void*, const char* method, void* result, const void* args, u32 n) {
    Invoke_t o = (Invoke_t)find_orig(g_invoke, g_nInvoke, rdd((uptr)self));
    char nm[160]; safe_name((uptr)method, nm, sizeof(nm));
    push_event(EV_INVOKE, (uptr)self, nm, (uptr)args, n);
    bool r = o ? o(self, method, result, args, n) : false;
    // Nach Eingaben und beim Setzen des Cursors das Fenster auslesen
    if (n >= 1 && (str_cmp(nm, "Input") == 0 || str_cmp(nm, "SetInitialIndex") == 0 || str_cmp(nm, "SetCursorPos") == 0)) {
        uptr last = (uptr)args + (n - 1) * 16;
        u32 lt = rdd(last) & 0x8F;
        char key[16] = "";
        if (lt == GV_STR) copy_str(rdd(last + 8), key, sizeof(key));
        bool nav = str_cmp(nm, "Input") != 0 || !str_cmp(key, "UP") || !str_cmp(key, "DOWN") || !str_cmp(key, "LEFT") || !str_cmp(key, "RIGHT");
        if (nav) {
            int page = -1;
            if ((n >= 2 && (rdd((uptr)args) & 0x8F) == GV_NUM)) { double d = 0; rd(&d, (uptr)args + 8, 8); page = (int)d; }
            if (str_cmp(nm, "SetInitialIndex") == 0) page = -1;
            if (page != 0) poll_window((uptr)self, page, nm);
        }
    }
    return r;
}

static void __fastcall hk_callback(void* self, void*, void* movie, const char* method, const void* args, u32 n) {
    Callback_t o = (Callback_t)find_orig(g_callback, g_nCallback, rdd((uptr)self));
    char nm[160]; safe_name((uptr)method, nm, sizeof(nm));
    push_event(EV_EXTIF, (uptr)movie, nm, (uptr)args, n);
    if (o) o(self, movie, method, args, n);
    // Fenster fertig eingeblendet: aktuellen Eintrag ansagen
    if (str_cmp(nm, "onEndAction") == 0 && n >= 1 && (rdd((uptr)args) & 0x8F) == GV_STR) {
        char a[24]; copy_str(rdd((uptr)args + 8), a, sizeof(a));
        if (!str_cmp(a, "fadein")) poll_window((uptr)movie, -1, "fadein");
    }
}


static bool patch_slot(uptr vtbl, int slot, void* repl, VtHook* tab, int* n, const char* what) {
    if (*n >= 8 || find_orig(tab, *n, vtbl)) return false;
    uptr entry = vtbl + slot * 4;
    uptr cur = rdd(entry);
    if (!in_exe(cur) || cur == (uptr)repl) { logf("%s: Vtable %p Platz %d unplausibel (%p).", what, (void*)vtbl, slot, (void*)cur); return false; }
    DWORD op;
    if (!VirtualProtect((void*)entry, 4, PAGE_EXECUTE_READWRITE, &op)) return false;
    tab[*n].vtbl = vtbl; tab[*n].orig = (void*)cur; (*n)++;
    *(uptr*)entry = (uptr)repl;
    VirtualProtect((void*)entry, 4, op, &op);
    logf("%s: Vtable %p Platz %d -> Original %p umgeleitet.", what, (void*)vtbl, slot, (void*)cur);
    return true;
}

static CRITICAL_SECTION g_hookCs;
static void see_movie(uptr movie) {
    if (!movie || g_shutdown) return;
    uptr vtbl = rdd(movie);
    if (!in_exe(vtbl)) return;
    EnterCriticalSection(&g_hookCs);
    if (!find_orig(g_setvar, g_nSetvar, vtbl)) {
        patch_slot(vtbl, 11, (void*)hk_setvar, g_setvar, &g_nSetvar, "GFx SetVariable");
        patch_slot(vtbl, 18, (void*)hk_invoke, g_invoke, &g_nInvoke, "GFx Invoke");
    }
    uptr handler = rdd(movie + 0x118);
    if (handler) {
        uptr hv = rdd(handler);
        if (in_exe(hv) && !find_orig(g_callback, g_nCallback, hv))
            patch_slot(hv, 1, (void*)hk_callback, g_callback, &g_nCallback, "GFx ExternalInterface");
    }
    LeaveCriticalSection(&g_hookCs);
}

// Einstieg: Hilfsfunktionen des Spiels, die Werte an einen Film schicken; daran werden die Filme gefunden.
typedef void(__thiscall* Wrap_t)(void* self, void* a, void* b);
static void* o_wrapSetVar;   // 0x789990: SetVariable(Pfad, Variante)
static void* o_wrapInvoke;   // 0x789600: Invoke(Methode, Argumente, Anzahl, Ergebnis)

static void __fastcall hk_wrapSetVar(void* self, void*, void* a, void* b) {
    see_movie(rdd(rdd((uptr)self)));
    ((Wrap_t)o_wrapSetVar)(self, a, b);
}
typedef u32(__thiscall* WrapInv_t)(void* self, void* a, void* b, void* c);   // ret 0xc
static u32 __fastcall hk_wrapInvoke(void* self, void*, void* a, void* b, void* c) {
    see_movie(rdd(rdd((uptr)self)));
    return ((WrapInv_t)o_wrapInvoke)(self, a, b, c);
}

// ------------------------------------------------------------ Auswertung im Spielthread
struct Recent { char text[400]; char key[64]; u64 t; };
static Recent g_recent[24];
static int g_nRecent;
static Str g_lastSpoken;
static u64 g_lastSpokenAt;
static Str g_group;          // gesammelte Ansage
static int g_groupCount;
static u64 g_groupStart, g_groupLast;
static Str g_lastScreen;     // letzte vollstaendige Gruppe fuer F2/F3
static Str g_lastSelection;
static int g_events;

struct Target { u32 h; char text[200]; };
static Target g_targets[256];

static u32 h32(const char* s, uptr extra) {
    u32 h = 2166136261u ^ (u32)extra;
    for (; *s; s++) h = (h ^ (u8)*s) * 16777619u;
    return h ? h : 1;
}

// Gleicher Text an dasselbe Ziel wie zuletzt -> nicht noch einmal sagen
static bool same_as_before(uptr movie, const char* name, const char* text) {
    u32 h = h32(name, movie);
    Target& t = g_targets[h & 255];
    bool same = t.h == h && str_cmp(t.text, text) == 0;
    t.h = h; fmt(t.text, sizeof(t.text), "%s", text);
    return same;
}

static bool has_letters(const char* s) {
    int n = 0;
    for (const u8* p = (const u8*)s; *p; p++) if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p >= 0xC3) n++;
    return n >= 2;
}

static bool icontains(const char* s, const char* sub) {
    Str a; a.init(); a.set(s); str_lower_ascii(a.p ? a.p : (char*)"");
    bool r = str_find(a.c(), sub) != 0;
    a.free_();
    return r;
}

// Code der Figur -> Anzeigename (westliche Namen)
static const char* chara_name(int id) {
    static const char* names[] = {
        "Ryu", "Ken", "Chun-Li", "E. Honda", "Blanka", "Zangief", "Guile", "Dhalsim", "Balrog", "Vega", "Sagat", "M. Bison",
        "C. Viper", "Rufus", "El Fuerte", "Abel", "Seth", "Akuma", "Gouken", "T. Hawk", "Cammy", "Fei Long", "Dee Jay",
        "Sakura", "Rose", "Gen", "Dan", "Guy", "Cody", "Ibuki", "Makoto", "Dudley", "Adon", "Hakan", "Juri", "Yun", "Yang",
        "Evil Ryu", "Oni", "Rolento", "Elena", "Poison", "Hugo", "Decapre" };
    if (id < 0 || id >= (int)(sizeof(names) / sizeof(names[0]))) return 0;
    return names[id];
}
const char* chara_name_by_id(int id) { return chara_name(id); }

static void group_add(const char* text) {
    if (!text || !*text) return;
    // Dubletten innerhalb der Gruppe vermeiden
    if (g_group.n && str_find(g_group.c(), text)) return;
    if (g_group.n) g_group.add(". ");
    g_group.add(text);
    g_groupCount++;
    u64 t = now_ms();
    if (!g_groupStart) g_groupStart = t;
    g_groupLast = t;
}

static void remember(const char* text, const char* key) {
    Recent& r = g_recent[g_nRecent % 24];
    fmt(r.text, sizeof(r.text), "%s", text);
    fmt(r.key, sizeof(r.key), "%s", key ? key : "");
    r.t = now_ms();
    g_nRecent++;
}

// Beschreibung (z. B. ID_MEN_1100) -> Name des Eintrags (ID_MEN_1000), wenn es ihn gibt
static const char* label_for_desc(const char* key, const char* text) {
    if (!key || !S.readDescNames) return 0;
    int l = (int)strlen(key);
    if (l < 5 || l > 60) return 0;
    int i = l; while (i > 0 && is_digit(key[i - 1])) i--;
    if (l - i != 4) return 0;
    int num = str_to_int(key + i, -1);
    if (num < 100 || (int)strlen(text) < 40) return 0;
    char k2[72]; char pre[64]; fmt(pre, sizeof(pre), "%s", key); pre[i] = 0;
    fmt(k2, sizeof(k2), "%s%04d", pre, num - 100);
    const char* lab = msg_text_for_key(k2);
    if (!lab || strlen(lab) > 40 || !has_letters(lab)) return 0;
    return lab;
}

// ------------------------------------------------------------ Hilfen fuer einzelne Bildschirme

// Figuren-Code (RYU, KEN, ...) -> Name
static const char* chara_name_code(const char* code) {
    static const char* codes[] = {"RYU","KEN","CNL","HND","BLK","ZGF","GUL","DSM","BSN","BLR","SGT","VEG","AGL","CHB","RIC","JHA",
        "BOS","GKI","GKN","HWK","CMY","FLN","DJY","SKR","ROS","GEN","DAN","GUY","CDY","IBK","MKT","DDL","ADN","HKN","JRI","YUN",
        "YAN","RYX","GKX","RLN","ELN","PSN","HUG","DCP"};
    for (int i = 0; i < (int)(sizeof(codes) / sizeof(codes[0])); i++) if (str_icmp(code, codes[i]) == 0) return chara_name(i);
    if (str_icmp(code, "RND") == 0) return tr("Zufall", "Random");
    return 0;
}

// Titel der Seiten im Hauptmenue (der Film bekommt Kennwoerter statt IDs)
static const char* title_text(const char* tok) {
    static const struct { const char* tok; const char* key; } map[] = {
        {"MAIN_MENU", "ID_MEN_2000"}, {"ARCADE", "ID_MEN_2001"}, {"VERSUS", "ID_MEN_2002"}, {"NETWORK", "ID_MEN_2003"},
        {"NETWORK_MODE", "ID_MEN_2003"}, {"CHALLENGE", "ID_MEN_2005"}, {"TRAINING", "ID_MEN_2006"}, {"PLAYER_DATA", "ID_MEN_2007"},
        {"OPTION", "ID_MEN_2008"}, {"OPTIONS", "ID_MEN_2008"}};
    for (auto& m : map) if (str_icmp(tok, m.tok) == 0) return msg_text_for_key(m.key);
    return 0;
}

// Hauptmenue: Der Film fuehrt den Cursor selbst. Das Spiel schickt Input(Seite, Richtung); ein Cursorton
// (RequestSound 5) bestaetigt die Bewegung. SetCursorPos(Seite, Index) setzt den Cursor.
static uptr g_mmMovie;          // Film des Hauptmenues
static int g_mmPage = -1, g_mmIdx[8];
static int g_mmPendDir;         // -1 hoch, 1 runter, -2 links, 2 rechts
static int g_mmPendPage;
static u64 g_mmPendAt;
static const int MM_N = 8;
static const char* MM_ITEM[MM_N] = {"ID_MEN_1000", "ID_MEN_1001", "ID_MEN_1002", "ID_MEN_1004", "ID_MEN_1005", "ID_MEN_1006", "ID_MEN_1007", "ID_MEN_1008"};
static const char* MM_DESC[MM_N] = {"ID_MEN_1100", "ID_MEN_1101", "ID_MEN_1102", "ID_MEN_1103", "ID_MEN_1104", "ID_MEN_1105", "ID_MEN_1106", "ID_MEN_1107"};

static void mm_say_item(bool withPos) {
    if (g_mmPage != 0) return;
    int i = g_mmIdx[0];
    if (i < 0 || i >= MM_N) return;
    battle_set_netmenu(i == 2);   // MEHRSPIELERKAMPF ausgewaehlt
    const char* n = msg_text_for_key(MM_ITEM[i]);
    const char* d = S.readDescNames ? msg_text_for_key(MM_DESC[i]) : 0;
    Str s; s.init();
    s.add(n ? n : MM_ITEM[i]);
    if (withPos) s.addf(tr(", %d von %d", ", %d of %d"), i + 1, MM_N);
    if (d) { s.add(". "); s.add(d); }
    group_add(s.c());
    remember(s.c(), MM_ITEM[i]);
    plog("ui", "  -> Hauptmenue Eintrag %d: %s", i, n ? n : "?");
    s.free_();
}

// Tastenleiste des Spiels (SetItem("ID_NAV_1000,ID_NAV_0000,...")): fuer F4 merken
static Str g_helpBar;
static void parse_helpbar(const char* list) {
    g_helpBar.clear();
    const char* p = list;
    char tok[64];
    char btn[64] = "";
    while (*p) {
        int n = 0;
        while (*p && *p != ',' && n < 63) tok[n++] = *p++;
        tok[n] = 0;
        if (*p == ',') p++;
        if (!str_starts(tok, "ID_NAV_")) continue;
        int num = str_to_int(tok + 7, -1);
        if (num >= 1000) { fmt(btn, sizeof(btn), "%s", num == 1000 ? "A" : num == 1001 ? "B" : ""); continue; }
        const char* lab = msg_text_for_key(tok);
        if (!lab) continue;
        if (g_helpBar.n) g_helpBar.add(", ");
        if (btn[0]) g_helpBar.addf("%s: ", btn);
        g_helpBar.add(lab);
        btn[0] = 0;
    }
}
bool text_helpbar() {
    if (!g_helpBar.n) return false;
    Str s; s.init(); s.add(tr("Tasten des Spiels: ", "Game keys: ")); s.add(g_helpBar.c());
    speak_game(s.c(), true);
    s.free_();
    return true;
}

// ------------------------------------------------------------ Ausgelesene Fenster ansagen
struct WndState { uptr movie; char w[40]; int idx; char name[160]; char val[200]; u64 t; };
static WndState g_wnds[8];
static int g_nextWnd;

static WndState* wnd_state(uptr movie, const char* w) {
    for (auto& s : g_wnds) if (s.movie == movie && str_cmp(s.w, w) == 0) return &s;
    WndState& s = g_wnds[g_nextWnd++ % 8];
    memset(&s, 0, sizeof(s)); s.movie = movie; fmt(s.w, sizeof(s.w), "%s", w); s.idx = -1;
    return &s;
}

// Wert oder Name aus dem Film in sprechbaren Text wandeln
static void tr_value(const char* in, Str* out) {
    out->clear();
    if (!in || !*in) return;
    if (str_starts(in, "SWITCH:")) {
        const char* v = in + 7;
        if (!str_icmp(v, "jp") || !str_icmp(v, "jpn")) out->add(tr("Japanisch", "Japanese"));
        else if (!str_icmp(v, "en") || !str_icmp(v, "us") || !str_icmp(v, "eng")) out->add(tr("Englisch", "English"));
        else out->add(v);
        return;
    }
    if (str_starts(in, "LEVEL:")) { out->addf(tr("Stufe %s", "level %s"), in + 6); return; }
    const char* t = msg_text_for_key(in);
    Str n; n.init(); msg_normalize(t ? t : in, &n);
    out->add(n.c());
    n.free_();
}

static void handle_item(UiEvent& e) {
    char* f[3] = {e.text, 0, 0};
    for (int i = 1; i < 3; i++) { char* q = f[i - 1] ? (char*)str_find(f[i - 1], "\x1f") : 0; if (q) { *q = 0; f[i] = q + 1; } }
    const char* name = f[0]; const char* val = f[1] ? f[1] : ""; const char* desc = f[2] ? f[2] : "";
    int idx = (int)e.nums[0], pos = (int)e.nums[1], cnt = (int)e.nums[2]; bool en = e.nums[3] != 0;
    char w[64]; fmt(w, sizeof(w), "%s", e.name); char* bar = (char*)str_find(w, "|"); const char* why = bar ? bar + 1 : ""; if (bar) *bar = 0;
    plog("ui", "  -> Fenster %s (%s): Eintrag %d (%d von %d) Name '%s' Wert '%s' Hilfe '%s'%s", w, why, idx, pos, cnt, name, val, desc, en ? "" : " (gesperrt)");
    if (!S.readTexts) return;
    WndState* st = wnd_state(e.movie, w);
    bool sameItem = st->idx == idx && str_cmp(st->name, name) == 0;
    bool sameVal = str_cmp(st->val, val) == 0;
    st->idx = idx; fmt(st->name, sizeof(st->name), "%s", name); fmt(st->val, sizeof(st->val), "%s", val); st->t = e.t;
    Str nm, vv, dd, s; nm.init(); vv.init(); dd.init(); s.init();
    tr_value(name, &nm); tr_value(val, &vv); tr_value(desc, &dd);
    if (sameItem) {
        if (sameVal || !vv.n) { nm.free_(); vv.free_(); dd.free_(); s.free_(); return; }
        s.add(vv.c());                     // nur der neue Wert
    } else {
        s.add(nm.n ? nm.c() : tr("Eintrag", "Item"));
        if (vv.n) { s.add(": "); s.add(vv.c()); }
        if (!en) s.add(tr(", nicht verfügbar", ", not available"));
        if (cnt > 1) s.addf(tr(", %d von %d", ", %d of %d"), pos, cnt);
        if (dd.n && S.readDescNames && !str_find(dd.c(), nm.c())) { s.add(". "); s.add(dd.c()); }
    }
    group_add(s.c());
    remember(s.c(), name);
    nm.free_(); vv.free_(); dd.free_(); s.free_();
}

// Kostuem-Fenster der Figurenauswahl (Zeilen: Kleidung, Farbe, Provozieren, Kommentar, Edition)
static const char* CUS_COSTUME[] = {"ID_BTL_3200","ID_BTL_3201","ID_BTL_3202","ID_TU2_BTL_0000","ID_TU2_BTL_0001","ID_TU4_BTL_0000","ID_TU4_BTL_0001","ID_TU4_BTL_0002","ID_TU4_BTL_0003"};
static const char* CUS_APPEAL[] = {"ID_BTL_3225","ID_BTL_3215","ID_BTL_3216","ID_BTL_3217","ID_BTL_3218","ID_BTL_3219","ID_BTL_3220","ID_BTL_3221","ID_BTL_3222","ID_BTL_3223","ID_BTL_3224"};
static const char* CUS_COMMENT[] = {"ID_BTL_3238","ID_BTL_3226","ID_BTL_3227","ID_BTL_3228","ID_BTL_3229","ID_BTL_3230","ID_BTL_3231","ID_BTL_3232","ID_BTL_3233","ID_BTL_3234","ID_BTL_3235","ID_BTL_3236"};
static const char* CUS_VERSION[] = {"ID_BTL_V01","ID_BTL_V02","ID_BTL_V03","ID_BTL_V04","ID_BTL_V05","ID_BTL_V06","ID_BTL_V07","ID_BTL_V08","ID_BTL_V09","ID_BTL_V10","ID_BTL_V11","ID_BTL_V12"};
static const char* CUS_ROW[] = {"ID_BTL_3101","ID_BTL_3102","ID_BTL_3103","ID_BTL_3104","ID_VERSION"};
static uptr g_cusMovie; static int g_cusRow, g_cusVal[5]; static bool g_cusShown;
static uptr g_ucMovie; static int g_ucCsr, g_ucN; static char g_ucText[4][120]; static bool g_ucShown;

static void key_text(const char* key, Str* out, int fallbackNum) {
    const char* t = key ? msg_text_for_key(key) : 0;
    if (t) { Str n; n.init(); msg_normalize(t, &n); out->add(n.c()); n.free_(); }
    else out->addf("%d", fallbackNum + 1);
}
static void cus_value(int row, Str* out) {
    int v = g_cusVal[row];
    #define TBL(a) ((v >= 0 && v < (int)(sizeof(a) / sizeof(a[0]))) ? a[v] : 0)
    switch (row) {
    case 0: key_text(TBL(CUS_COSTUME), out, v); break;
    case 1: { char k[16]; if (v < 12) fmt(k, sizeof(k), "ID_BTL_%04d", 3203 + v); else fmt(k, sizeof(k), "ID_BTL_Q%02d", v + 1); key_text(k, out, v); break; }
    case 2: key_text(TBL(CUS_APPEAL), out, v); break;
    case 3: key_text(TBL(CUS_COMMENT), out, v); break;
    case 4: key_text(TBL(CUS_VERSION), out, v); break;
    }
    #undef TBL
}
static void cus_say(bool withTitle, bool onlyValue) {
    if (!S.readTexts) return;
    Str s; s.init();
    if (withTitle) { key_text("ID_BTL_3100", &s, 0); s.add(". "); }
    if (!onlyValue) { key_text(CUS_ROW[g_cusRow], &s, g_cusRow); s.add(": "); }
    cus_value(g_cusRow, &s);
    speak_game(s.c(), true); g_lastSelection.set(s.c()); remember(s.c(), "CUSTOM");
    s.free_();
}
static void uc_say(bool withTitle) {
    if (!S.readTexts || g_ucCsr < 0 || g_ucCsr >= 4) return;
    Str s; s.init();
    if (withTitle) { key_text("ID_BTL_3106", &s, 0); s.add(". "); }
    s.add(g_ucText[g_ucCsr][0] ? g_ucText[g_ucCsr] : "?");
    if (g_ucN > 1) s.addf(tr(", %d von %d", ", %d of %d"), g_ucCsr + 1, g_ucN);
    speak_game(s.c(), true); g_lastSelection.set(s.c()); remember(s.c(), "ULTRA");
    s.free_();
}

// Ereignisse der Figurenauswahl-Fenster; true = erledigt
static bool handle_select_windows(UiEvent& e) {
    if (e.kind != EV_INVOKE || !str_starts(e.name, "this.wnd.") && !str_starts(e.name, "this.gotoAndPlay")) return false;
    const char* m = str_starts(e.name, "this.wnd.") ? e.name + 9 : e.name;
    int a0 = e.nNums > 0 ? (int)e.nums[0] : 0;
    // Kostuem-Fenster
    int row = !str_cmp(m, "setCostume") ? 0 : !str_cmp(m, "setColor") ? 1 : !str_cmp(m, "setAppeal") ? 2 : !str_cmp(m, "setComment") ? 3 : !str_cmp(m, "setVersion") ? 4 : -1;
    if (row >= 0) {
        if (g_cusMovie != e.movie) { g_cusMovie = e.movie; g_cusRow = 0; g_cusShown = false; }
        g_cusVal[row] = a0;
        if (g_cusShown && row == g_cusRow) cus_say(false, true);
        return true;
    }
    if (e.movie == g_cusMovie && !str_cmp(m, "SetCsr")) { g_cusRow = a0 >= 0 && a0 < 5 ? a0 : 0; if (g_cusShown) cus_say(false, false); return true; }
    if (e.movie == g_cusMovie && !str_cmp(e.name, "this.gotoAndPlay")) {
        if (!str_cmp(e.text, "framein")) { g_cusShown = true; cus_say(true, false); }
        else if (!str_cmp(e.text, "frameout")) g_cusShown = false;
        return true;
    }
    // Ultra-Fenster
    if (!str_cmp(m, "SetText") && e.hasNum && e.text[0] && e.movie != g_cusMovie) {
        if (g_ucMovie != e.movie) { g_ucMovie = e.movie; g_ucN = 0; g_ucShown = false; memset(g_ucText, 0, sizeof(g_ucText)); }
        if (a0 >= 0 && a0 < 4) {
            Str t; t.init(); tr_value(e.text, &t); fmt(g_ucText[a0], sizeof(g_ucText[a0]), "%s", t.c()); t.free_();
            if (a0 + 1 > g_ucN) g_ucN = a0 + 1;
        }
        return true;
    }
    if (e.movie == g_ucMovie && !str_cmp(m, "Initialize")) { g_ucN = 0; return true; }
    if (e.movie == g_ucMovie && !str_cmp(m, "SetCsr")) { g_ucCsr = a0; if (g_ucShown) uc_say(false); return true; }
    if (e.movie == g_ucMovie && !str_cmp(e.name, "this.gotoAndPlay")) {
        if (!str_cmp(e.text, "framein")) { g_ucShown = true; uc_say(true); }
        else if (!str_cmp(e.text, "frameout")) g_ucShown = false;
        return true;
    }
    if (!str_cmp(m, "SetCharaId") || !str_cmp(m, "SetCsr")) return true;   // nicht ansagen
    return false;
}

static bool noisy(const UiEvent& e) {
    return str_cmp(e.name, "CHARA_IMAGE") == 0 || str_ends(e.name, "SetCsrState") || str_ends(e.name, "wnd.Update") ||
           str_cmp(e.name, "IsWait") == 0 || str_cmp(e.name, "GetMessage") == 0 ||
           (str_cmp(e.name, "Input") == 0 && e.text[0] == 0);
}

static void say_text(UiEvent& e, const char* t, const char* key) {
    if (same_as_before(e.movie, e.name, t)) return;
    const char* lab = label_for_desc(key, t);
    if (lab) { Str s; s.init(); s.addf("%s: %s", lab, t); group_add(s.c()); remember(s.c(), key); s.free_(); }
    else { group_add(t); remember(t, key); }
}

static void handle_event(UiEvent& e) {
    g_events++;
    // Wert ist eine Text-ID des Spiels? Dann deren Text, sonst umgekehrt den Text einer ID suchen
    const char* idText = e.text[0] ? msg_text_for_key(e.text) : 0;
    const char* key = idText ? e.text : (e.text[0] ? msg_key_for_text(e.text) : 0);
    const char* kind = e.kind == EV_SETVAR ? "SetVar" : e.kind == EV_INVOKE ? "Invoke" : "ExtIF";
    {
        static int quiet;
        if (noisy(e) && !S.verbose) quiet++;
        else if (noisy(e)) {
            // haeufige Ereignisse nur alle 2 Sekunden einmal
            static u64 lastNoisy;
            if (e.t - lastNoisy > 2000) { lastNoisy = e.t; plog("ui", "%s %p %s(%s) (haeufig, gekuerzt)", kind, (void*)e.movie, e.name, e.args); }
        } else {
            static u32 lastH; static int rep; static u64 lastT;
            u32 h = h32(e.name, e.movie) ^ h32(e.args, e.kind);
            if (h == lastH && e.t - lastT < 3000) { rep++; lastT = e.t; }
            else {
                if (rep) plog("ui", "  (%d mal wiederholt)", rep);
                rep = 0; lastH = h; lastT = e.t;
                plog("ui", "%s %p %s(%s)%s%s%s%s%s", kind, (void*)e.movie, e.name, e.args, key ? " [" : "", key ? key : "", key ? "]" : "",
                     idText ? " = " : "", idText ? idText : "");
            }
        }
    }
    if (noisy(e)) return;
    if (e.kind == EV_ITEM) { handle_item(e); return; }
    if (handle_select_windows(e)) return;

    // ---- Hauptmenue
    if (e.kind == EV_INVOKE && str_cmp(e.name, "SetArcadeSettings") == 0) g_mmMovie = e.movie;
    if (e.movie == g_mmMovie && g_mmMovie) {
        if (e.kind == EV_INVOKE && str_cmp(e.name, "SetCursorPos") == 0 && e.nNums >= 2) {
            int pg = (int)e.nums[0], ix = (int)e.nums[1];
            bool changed = pg != g_mmPage;
            g_mmPage = pg;
            if (pg >= 0 && pg < 8) g_mmIdx[pg] = ix;
            if (changed && pg == 0 && S.readTexts) mm_say_item(true);
            return;
        }
        if (e.kind == EV_INVOKE && str_cmp(e.name, "Input") == 0 && e.hasNum) {
            const char* d = e.text;
            g_mmPendDir = !str_cmp(d, "UP") ? -1 : !str_cmp(d, "DOWN") ? 1 : !str_cmp(d, "LEFT") ? -2 : !str_cmp(d, "RIGHT") ? 2 : 0;
            g_mmPendPage = (int)e.num; g_mmPendAt = e.t;
            return;
        }
        if (e.kind == EV_EXTIF && str_cmp(e.name, "RequestSound") == 0 && e.hasNum && (int)e.num == 5 && g_mmPendDir && e.t - g_mmPendAt < 200) {
            int pg = g_mmPendPage;
            if (pg == 0 && (g_mmPendDir == -1 || g_mmPendDir == 1)) {
                g_mmPage = 0;
                g_mmIdx[0] = (g_mmIdx[0] + g_mmPendDir + MM_N) % MM_N;
                if (S.readTexts) mm_say_item(false);
            } else plog("ui", "  -> Hauptmenue Seite %d: Bewegung %d (noch keine Ansage)", pg, g_mmPendDir);
            g_mmPendDir = 0;
            return;
        }
    }

    // ---- Figurenauswahl: Code der Figur unter dem Cursor
    if (e.kind == EV_INVOKE && str_ends(e.name, "moveCsrCode") && e.hasNum && e.text[0]) {
        const char* n = chara_name_code(e.text);
        char tag[32]; fmt(tag, sizeof(tag), "csr%d", (int)e.num);
        if (n && !same_as_before(e.movie, tag, n) && S.readTexts) {
            speak_game(n, true); g_lastSelection.set(n); remember(n, e.text);
            plog("ui", "  -> Cursor %d: %s", (int)e.num + 1, n);
        }
        return;
    }
    // ---- Tastenleiste
    if (e.kind == EV_INVOKE && str_cmp(e.name, "SetItem") == 0 && str_starts(e.text, "ID_NAV_")) { parse_helpbar(e.text); return; }
    // ---- Seitentitel des Hauptmenues
    if (e.kind == EV_INVOKE && str_cmp(e.name, "SetTitle") == 0 && e.text[0] && !idText) {
        const char* t = title_text(e.text);
        if (t && S.readTexts && !(battle_fighting() && !S.readInBattle)) say_text(e, t, e.text);
        return;
    }

    if (!e.text[0] || !S.readTexts) return;
    if (battle_fighting() && !S.readInBattle) return;
    // Gesprochen wird nur, was sicher ein Text des Spiels ist (ID aus den Meldungstabellen oder deren Text)
    if (!key) return;
    // Listen fuellen (Methode mit Index und Text, z. B. SetItemName(3, ...)) wird nicht vorgelesen; das Fenster sagt den Eintrag an
    if (e.kind == EV_INVOKE && e.nNums >= 1 && (str_find(e.name, "Item") || str_find(e.name, "SetText") || str_find(e.name, "setIcon"))) return;
    Str norm; norm.init(); msg_normalize(idText ? idText : e.text, &norm);
    const char* t = norm.c();
    if (has_letters(t) && !str_find(t, "\xC2\xA9") && !icontains(t, "all rights reserved") && !icontains(t, "esrb"))
        say_text(e, t, key);
    norm.free_();
}

static void flush_group(bool force) {
    if (!g_groupCount) return;
    u64 t = now_ms();
    if (!force && t - g_groupLast < 120 && t - g_groupStart < 600) return;
    // Sehr grosse Gruppen (neuer Bildschirm mit vielen Feldern): kuerzen, F2 liest alles
    g_lastScreen.set(g_group.c());
    Str say; say.init();
    if (g_groupCount > 5) {
        int dots = 0; const char* p = g_group.c(); const char* cut = 0;
        for (; *p; p++) if (p[0] == '.' && p[1] == ' ' && ++dots == 4) { cut = p; break; }
        if (cut) say.setn(g_group.c(), (int)(cut - g_group.c())); else say.set(g_group.c());
        say.add(tr(". F2 liest alles.", ". F2 reads everything."));
    } else say.set(g_group.c());
    if (!(say.eq(g_lastSpoken.c()) && t - g_lastSpokenAt < 1500)) {
        speak_game(say.c(), true);
        g_lastSpoken.set(say.c()); g_lastSpokenAt = t;
        g_lastSelection.set(g_group.c());
    }
    say.free_();
    g_group.clear(); g_groupCount = 0; g_groupStart = g_groupLast = 0;
}

void text_init() {
    g_helpBar.init();
    InitializeCriticalSection(&g_cs);
    InitializeCriticalSection(&g_hookCs);
    g_ring = (UiEvent*)VirtualAlloc(0, sizeof(UiEvent) * RING, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_group.init(); g_lastScreen.init(); g_lastSpoken.init(); g_lastSelection.init();
    static const u8 expSet[] = {0x55, 0x8b, 0xec, 0x8b, 0x01, 0x8b, 0x4d, 0x0c};
    static const u8 expInv[] = {0x55, 0x8b, 0xec, 0x81, 0xec, 0x54, 0x04, 0x00, 0x00};
    o_wrapSetVar = hook_install(g_exeBase + 0x389990, expSet, sizeof(expSet), (void*)hk_wrapSetVar, "GFx-Hilfe SetVariable");
    o_wrapInvoke = hook_install(g_exeBase + 0x389600, expInv, sizeof(expInv), (void*)hk_wrapInvoke, "GFx-Hilfe Invoke");
}

void text_tick(bool inFight) {
    (void)inFight;
    for (int guard = 0; guard < 200; guard++) {
        UiEvent e;
        EnterCriticalSection(&g_cs);
        if (g_tail == g_head) { LeaveCriticalSection(&g_cs); break; }
        e = g_ring[g_tail];
        g_tail = (g_tail + 1) % RING;
        LeaveCriticalSection(&g_cs);
        handle_event(e);
    }
    if (g_dropped) { logf("UI-Ereignisse verworfen: %d", (int)g_dropped); InterlockedExchange(&g_dropped, 0); }
    flush_group(false);
}

void text_read_recent() {
    if (g_lastScreen.n) speak_game(g_lastScreen.c(), true);
    else speak(tr("Noch kein Text des Spiels erkannt.", "No game text recognized yet."), true);
}

void text_repeat() {
    if (g_lastSelection.n) speak_game(g_lastSelection.c(), true);
    else speak(tr("Keine Auswahl erkannt.", "No selection recognized."), true);
}

void text_mark() {
    Str s; s.init();
    s.addf("UI: %d Ereignisse, Hooks SetVariable %d, Invoke %d, ExternalInterface %d, Meldungen %d.",
           g_events, g_nSetvar, g_nInvoke, g_nCallback, msg_count());
    logf("%s", s.c());
    int n = g_nRecent < 24 ? g_nRecent : 24;
    for (int i = 0; i < n; i++) {
        Recent& r = g_recent[(g_nRecent - 1 - i) % 24];
        logf("  zuletzt %d: [%s] %s", i + 1, r.key, r.text);
    }
    s.free_();
}
