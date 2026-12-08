// Kern: Einstieg, dinput8-Weiterleitung, Pfade, Protokoll, Einstellungen, Hooks, Takt.
#include "mod.h"

WCHAR g_gameDir[520];
WCHAR g_modDir[520];
WCHAR g_binDir[520];
HMODULE g_self;
uptr g_exeBase;
bool g_isGame;
HWND g_gameWnd;
DWORD g_mainThread;
volatile bool g_shutdown;
Settings S;

static const u32 EXPECTED_TIMESTAMP = 0x5536698C;   // SSFIV.exe, Steam, Build 834219

// ================================================================ dinput8-Weiterleitung
static HMODULE g_real;
static FARPROC real_proc(const char* name) {
    if (!g_real) {
        WCHAR p[520]; GetSystemDirectoryW(p, 500); wcat(p, L"\\dinput8.dll", 520);
        g_real = LoadLibraryW(p);
    }
    return g_real ? GetProcAddress(g_real, name) : 0;
}
extern "C" HRESULT WINAPI proxy_DirectInput8Create(HINSTANCE h, DWORD v, const GUID* r, void** o, void* u) {
    typedef HRESULT(WINAPI * F)(HINSTANCE, DWORD, const GUID*, void**, void*);
    F f = (F)real_proc("DirectInput8Create");
    return f ? f(h, v, r, o, u) : (HRESULT)0x80004005;
}
extern "C" HRESULT WINAPI proxy_DllCanUnloadNow() {
    typedef HRESULT(WINAPI * F)(); F f = (F)real_proc("DllCanUnloadNow"); return f ? f() : 1;
}
extern "C" HRESULT WINAPI proxy_DllGetClassObject(const GUID* a, const GUID* b, void** c) {
    typedef HRESULT(WINAPI * F)(const GUID*, const GUID*, void**); F f = (F)real_proc("DllGetClassObject");
    return f ? f(a, b, c) : (HRESULT)0x80040111;
}
extern "C" HRESULT WINAPI proxy_DllRegisterServer() { typedef HRESULT(WINAPI * F)(); F f = (F)real_proc("DllRegisterServer"); return f ? f() : (HRESULT)0x80004005; }
extern "C" HRESULT WINAPI proxy_DllUnregisterServer() { typedef HRESULT(WINAPI * F)(); F f = (F)real_proc("DllUnregisterServer"); return f ? f() : (HRESULT)0x80004005; }
extern "C" const void* WINAPI proxy_GetdfDIJoystick() { typedef const void*(WINAPI * F)(); F f = (F)real_proc("GetdfDIJoystick"); return f ? f() : 0; }

// ================================================================ Speicher sicher lesen
bool rd(void* dst, uptr src, size_t n) {
    if (src < 0x10000) { memset(dst, 0, n); return false; }
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (const void*)src, dst, n, &got) || got != n) { memset(dst, 0, n); return false; }
    return true;
}
bool readable(uptr a, size_t n) { u8 b[16]; return rd(b, a, n < 16 ? n : 16) && (n <= 16 || rd(b, a + n - 1, 1)); }
u32 rdd(uptr a) { u32 v = 0; rd(&v, a, 4); return v; }
u16 rdw(uptr a) { u16 v = 0; rd(&v, a, 2); return v; }
u8 rdb(uptr a) { u8 v = 0; rd(&v, a, 1); return v; }
float rdf(uptr a) { float v = 0; rd(&v, a, 4); return v; }

// ================================================================ Pfade
static bool dir_writable(const WCHAR* dir) {
    CreateDirectoryW(dir, 0);
    WCHAR t[600]; wcopy(t, dir, 600); wcat(t, L"schreibtest.tmp", 600);
    HANDLE h = CreateFileW(t, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h); DeleteFileW(t);
    return true;
}
void paths_init() {
    GetModuleFileNameW(0, g_gameDir, 500);
    size_t n = wlen(g_gameDir);
    while (n && g_gameDir[n - 1] != L'\\' && g_gameDir[n - 1] != L'/') n--;
    g_gameDir[n] = 0;
    wcopy(g_binDir, g_gameDir, 520); wcat(g_binDir, L"USF4Access\\", 520);
    wcopy(g_modDir, g_binDir, 520);
    if (!dir_writable(g_modDir)) {
        WCHAR la[400];
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", la, 390)) {
            wcopy(g_modDir, la, 520); wcat(g_modDir, L"\\USF4Access\\", 520);
            CreateDirectoryW(g_modDir, 0);
        }
    }
    WCHAR p[600]; wcopy(p, g_modDir, 600); wcat(p, L"Protokolle", 600); CreateDirectoryW(p, 0);
}

// ================================================================ Protokoll
static HANDLE g_log = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_logCs;
static bool g_logCsInit;
static void file_append(HANDLE h, const char* s, int n) { DWORD w; WriteFile(h, s, n, &w, 0); }

void log_init() {
    InitializeCriticalSection(&g_logCs); g_logCsInit = true;
    WCHAR p[600], q[600];
    wcopy(p, g_modDir, 600); wcat(p, L"USF4Access.log", 600);
    wcopy(q, g_modDir, 600); wcat(q, L"USF4Access_vorher.log", 600);
    MoveFileExW(p, q, MOVEFILE_REPLACE_EXISTING);
    g_log = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
}
static void stamp(char* b, int cap) {
    SYSTEMTIME t; GetLocalTime(&t);
    fmt(b, cap, "%02u:%02u:%02u.%03u ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
}
void logf(const char* f, ...) {
    if (g_log == INVALID_HANDLE_VALUE) return;
    char buf[2048]; stamp(buf, 32); int k = (int)strlen(buf);
    va_list ap; va_start(ap, f); int r = fmt_v(buf + k, sizeof(buf) - k - 3, f, ap); va_end(ap);
    int n = k + r; if (n > (int)sizeof(buf) - 3) n = sizeof(buf) - 3;
    buf[n++] = '\r'; buf[n++] = '\n';
    if (g_logCsInit) EnterCriticalSection(&g_logCs);
    file_append(g_log, buf, n);
    if (g_logCsInit) LeaveCriticalSection(&g_logCs);
}
void log_flush() { if (g_log != INVALID_HANDLE_VALUE) FlushFileBuffers(g_log); }

void plog_raw(const char* proto, const char* text) {
    if (!g_logCsInit) return;
    SYSTEMTIME t; GetLocalTime(&t);
    char name[128]; fmt(name, sizeof(name), "Protokolle\\%s_%04u-%02u-%02u.txt", proto, t.wYear, t.wMonth, t.wDay);
    WCHAR* wn = utf8_to_w(name);
    WCHAR p[700]; wcopy(p, g_modDir, 700); wcat(p, wn, 700); mem_free(wn);
    EnterCriticalSection(&g_logCs);
    HANDLE h = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h != INVALID_HANDLE_VALUE) {
        SetFilePointer(h, 0, 0, FILE_END);
        char st[32]; stamp(st, sizeof(st));
        file_append(h, st, (int)strlen(st));
        file_append(h, text, (int)strlen(text));
        file_append(h, "\r\n", 2);
        CloseHandle(h);
    }
    LeaveCriticalSection(&g_logCs);
}
void plog(const char* proto, const char* f, ...) {
    char* buf = (char*)mem_alloc(8192);
    va_list ap; va_start(ap, f); fmt_v(buf, 8192, f, ap); va_end(ap);
    plog_raw(proto, buf);
    mem_free(buf);
}

// ================================================================ Einstellungen (INI)
void settings_defaults(Settings* s) {
    memset(s, 0, sizeof(*s));
    s->modLang = 0; s->rate = 0; s->volume = 100;
    s->duckSpeech = 1; s->duckTones = 0; s->duckLevel = 60;
    s->readTexts = 1; s->readDescNames = 1; s->readInBattle = 0;
    s->menuTones = 1; s->toneVolume = 70;
    s->oppTone = 1; s->oppToneVol = 100; s->sideSwitch = 1; s->lowHealth = 1; s->oppWeak = 1;
    s->roundInfo = 1; s->meterInfo = 1; s->fightStartTone = 1; s->playerSide = 0;
    s->padMenuButton = 1; s->padL3Status = 1; s->padR3Repeat = 1;
    s->ctrlStops = 1; s->verbose = 1; s->menuEveryStart = 0;   // 0.1.x: ausfuehrliches Protokoll an (Entwicklung)
    s->firstStartDone = 0; s->menuVersion = 0; s->controlsVersion = 0;
    s->output = 0;
}
struct IniKey { const char* key; int* val; };
static IniKey* ini_keys(int* n) {
    static IniKey k[] = {
        {"ModLang", &S.modLang}, {"Rate", &S.rate}, {"Volume", &S.volume},
        {"DuckSpeech", &S.duckSpeech}, {"DuckTones", &S.duckTones}, {"DuckLevel", &S.duckLevel},
        {"ReadTexts", &S.readTexts}, {"ReadDescNames", &S.readDescNames}, {"ReadInBattle", &S.readInBattle},
        {"MenuTones", &S.menuTones}, {"ToneVolume", &S.toneVolume},
        {"OpponentTone", &S.oppTone}, {"OpponentToneVolume", &S.oppToneVol}, {"SideSwitch", &S.sideSwitch},
        {"LowHealth", &S.lowHealth}, {"OpponentWeak", &S.oppWeak}, {"RoundInfo", &S.roundInfo},
        {"MeterInfo", &S.meterInfo}, {"FightStartTone", &S.fightStartTone}, {"PlayerSide", &S.playerSide},
        {"PadMenuButton", &S.padMenuButton}, {"PadL3Status", &S.padL3Status}, {"PadR3Repeat", &S.padR3Repeat},
        {"CtrlStopsSpeech", &S.ctrlStops}, {"VerboseLog", &S.verbose},
        {"MenuEveryStart", &S.menuEveryStart}, {"FirstStartDone", &S.firstStartDone},
        {"MenuVersion", &S.menuVersion}, {"ControlsVersion", &S.controlsVersion},
        {"Output", &S.output},
    };
    *n = sizeof(k) / sizeof(k[0]);
    return k;
}
static void ini_path(WCHAR* p) { wcopy(p, g_modDir, 600); wcat(p, L"USF4Access.ini", 600); }

void settings_load() {
    settings_defaults(&S);
    WCHAR p[600]; ini_path(p);
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) { logf("Keine INI gefunden, Standardwerte."); return; }
    DWORD sz = GetFileSize(h, 0);
    if (sz > 200000) sz = 200000;
    char* buf = (char*)mem_alloc(sz + 2);
    DWORD rd_ = 0; ReadFile(h, buf, sz, &rd_, 0); CloseHandle(h);
    buf[rd_] = 0;
    char* s = buf;
    if ((u8)s[0] == 0xEF && (u8)s[1] == 0xBB && (u8)s[2] == 0xBF) s += 3;
    int nk; IniKey* keys = ini_keys(&nk);
    while (*s) {
        char* e = s; while (*e && *e != '\n' && *e != '\r') e++;
        char save = *e; *e = 0;
        char* eq = s; while (*eq && *eq != '=') eq++;
        if (*eq == '=' && *s != ';' && *s != '[') {
            *eq = 0; const char* k = s; const char* v = eq + 1;
            bool found = false;
            for (int i = 0; i < nk; i++) if (str_icmp(k, keys[i].key) == 0) { *keys[i].val = str_to_int(v, *keys[i].val); found = true; }
            if (!found) {
                char* dst = 0;
                if (str_icmp(k, "VoiceDe") == 0) dst = S.voiceDe;
                else if (str_icmp(k, "VoiceEn") == 0) dst = S.voiceEn;
                else if (str_icmp(k, "VoiceDeOneCore") == 0) dst = S.voiceDeOC;
                else if (str_icmp(k, "VoiceEnOneCore") == 0) dst = S.voiceEnOC;
                if (dst) { int i = 0; for (; v[i] && i < 159; i++) dst[i] = v[i]; dst[i] = 0; }
            }
        }
        *e = save;
        s = e; while (*s == '\r' || *s == '\n') s++;
    }
    mem_free(buf);
    S.rate = clampi(S.rate, -10, 10); S.volume = clampi(S.volume, 0, 100);
    S.duckLevel = clampi(S.duckLevel, 10, 90); S.toneVolume = clampi(S.toneVolume, 0, 100);
    S.modLang = clampi(S.modLang, 0, 2); S.padMenuButton = clampi(S.padMenuButton, 0, 2);
    S.output = clampi(S.output, 0, 2); S.oppToneVol = clampi(S.oppToneVol, 0, 200);
    S.sideSwitch = clampi(S.sideSwitch, 0, 2); S.playerSide = clampi(S.playerSide, 0, 2);
    if (S.controlsVersion < CONTROLS_VERSION) S.controlsVersion = CONTROLS_VERSION;
    logf("Einstellungen geladen.");
}
void settings_save() {
    Str o; o.init();
    o.add("; USF4Access Einstellungen\r\n[USF4Access]\r\n");
    int nk; IniKey* keys = ini_keys(&nk);
    for (int i = 0; i < nk; i++) o.addf("%s=%d\r\n", keys[i].key, *keys[i].val);
    o.addf("VoiceDe=%s\r\nVoiceEn=%s\r\nVoiceDeOneCore=%s\r\nVoiceEnOneCore=%s\r\n", S.voiceDe, S.voiceEn, S.voiceDeOC, S.voiceEnOC);
    WCHAR p[600]; ini_path(p);
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(h, o.c(), o.n, &w, 0); CloseHandle(h); }
    else logf("INI konnte nicht geschrieben werden (Fehler %u).", (unsigned)GetLastError());
    o.free_();
}

// ================================================================ IAT-Hooks (32 Bit)
static void* patch_iat(uptr base, const char* dll, const char* func, void* repl) {
    uptr nt = base + rdd(base + 0x3c);
    u32 impRva = rdd(nt + 24 + 96 + 8);   // OptionalHeader32: DataDirectory[1]
    if (!impRva) return 0;
    for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(base + impRva); d->Name; d++) {
        const char* name = (const char*)(base + d->Name);
        if (str_icmp(name, dll) != 0) continue;
        u32* thunk = (u32*)(base + d->FirstThunk);
        u32* orig = (u32*)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        for (int i = 0; orig[i]; i++) {
            if (orig[i] >> 31) continue;
            if (str_cmp((const char*)(base + (orig[i] & 0x7fffffff) + 2), func) != 0) continue;
            void* old = (void*)(uptr)thunk[i];
            DWORD op;
            VirtualProtect(&thunk[i], 4, PAGE_READWRITE, &op);
            thunk[i] = (u32)(uptr)repl;
            VirtualProtect(&thunk[i], 4, op, &op);
            return old;
        }
    }
    return 0;
}

void* iat_hook(const char* dll, const char* func, void* repl) { return patch_iat(g_exeBase, dll, func, repl); }

typedef BOOL(WINAPI* PeekMessageW_t)(MSG*, HWND, UINT, UINT, UINT);
typedef HWND(WINAPI* CreateWindowExW_t)(DWORD, const WCHAR*, const WCHAR*, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, void*);
typedef DWORD(WINAPI* XInputGetState_t)(DWORD, XINPUT_STATE*);
static PeekMessageW_t o_PeekMessageW;
static CreateWindowExW_t o_CreateWindowExW;
static XInputGetState_t o_XInputGetState;
static bool g_inTick;
static u64 g_lastTick;
static bool g_firstWindow;
static u64 g_gameWndAt;
static bool g_ticked;
extern HWND g_setupWnd;
void setup_window_destroy();

static void watch_msg(const MSG* m) {
    if (g_shutdown || !m) return;
    if (m->message == WM_QUIT) core_shutdown("WM_QUIT");
    else if (m->message == WM_ENDSESSION && m->wParam) core_shutdown("WM_ENDSESSION");
    else if (m->hwnd && m->hwnd == g_gameWnd) {
        if (m->message == WM_CLOSE) core_shutdown("WM_CLOSE");
        else if (m->message == WM_DESTROY) core_shutdown("WM_DESTROY");
        else if (m->message == WM_SYSCOMMAND && (m->wParam & 0xFFF0) == SC_CLOSE) core_shutdown("SC_CLOSE");
    }
}

static BOOL WINAPI hk_PeekMessageW(MSG* m, HWND h, UINT a, UINT b, UINT r) {
    // Ersatz: kommt 3 s nach dem Spielfenster kein Takt, den Thread uebernehmen, der PeekMessageW ruft
    if (!g_shutdown && !g_ticked && g_gameWnd && now_ms() - g_gameWndAt > 3000 && GetCurrentThreadId() != g_mainThread) {
        logf("Kein Takt im Fensterthread %u - Takt jetzt ueber Thread %u.", (unsigned)g_mainThread, (unsigned)GetCurrentThreadId());
        g_mainThread = GetCurrentThreadId(); g_gameWndAt = now_ms();
    }
    if (!g_shutdown && !g_inTick && g_mainThread && GetCurrentThreadId() == g_mainThread) {
        if (!g_ticked) { g_ticked = true; logf("Erster Mod-Takt im Thread %u.", (unsigned)g_mainThread); }
        u64 t = now_ms();
        if (t - g_lastTick >= 10) {
            g_lastTick = t; g_inTick = true;
            core_tick();
            g_inTick = false;
        }
    }
    BOOL ok = o_PeekMessageW(m, h, a, b, r);
    if (ok && (r & PM_REMOVE)) watch_msg(m);
    return ok;
}

static void before_first_window() {
    speech_start();
    bool show = !S.firstStartDone || S.menuEveryStart || S.menuVersion < MENU_VERSION;
    logf("Erststart-Pruefung: FirstStartDone=%d MenuEveryStart=%d MenuVersion=%d -> %s",
         S.firstStartDone, S.menuEveryStart, S.menuVersion, show ? "Mod-Menue vor dem Spiel" : "direkt ins Spiel");
    if (show) modmenu_run(true);
}

static HWND WINAPI hk_CreateWindowExW(DWORD ex, const WCHAR* cls, const WCHAR* title, DWORD style, int x, int y, int w, int h,
                                      HWND parent, HMENU menu, HINSTANCE inst, void* param) {
    char cname[128] = "?";
    if ((uptr)cls < 0x10000) fmt(cname, sizeof(cname), "#%u", (unsigned)(uptr)cls);
    else { char* c = w_to_utf8(cls); fmt(cname, sizeof(cname), "%s", c); mem_free(c); }
    bool ours = str_cmp(cname, "USF4AccessSetup") == 0;
    if (!ours && !g_firstWindow && !g_shutdown) {
        g_firstWindow = true;
        before_first_window();
    }
    HWND r = o_CreateWindowExW(ex, cls, title, style, x, y, w, h, parent, menu, inst, param);
    if (!ours) {
        logf("Fenster erstellt: Klasse %s, Stil %x, Eltern %p -> %p (Thread %u)", cname, (unsigned)style, parent, r, (unsigned)GetCurrentThreadId());
        if (r && !g_gameWnd && !(style & WS_CHILD)) {
            g_gameWnd = r; g_mainThread = GetCurrentThreadId(); g_gameWndAt = now_ms();
            logf("Spielfenster erkannt, Takt ueber PeekMessageW im Thread %u.", (unsigned)g_mainThread);
            if (g_setupWnd) setup_window_destroy();
        }
    }
    return r;
}

// Kurze Druecke der Ansicht-Taste an das Spiel weiterreichen (Modus "lange halten")
volatile u64 g_injectBackUntil;
static DWORD WINAPI hk_XInputGetState(DWORD idx, XINPUT_STATE* st) {
    DWORD r = o_XInputGetState(idx, st);
    if (r == 0 && st) {
        if (g_blockGamePad) {
            memset(&st->Gamepad, 0, sizeof(st->Gamepad));
        } else {
            st->Gamepad.wButtons &= (WORD)~g_padMask;
            if (g_injectBackUntil && now_ms() < g_injectBackUntil) st->Gamepad.wButtons |= XINPUT_GAMEPAD_BACK;
        }
    }
    return r;
}

DWORD real_xinput_get_state(DWORD idx, XINPUT_STATE* st) {
    static XInputGetState_t f;
    static bool tried;
    if (!tried) {
        tried = true;
        HMODULE m = LoadLibraryW(L"xinput1_4.dll");
        if (!m) m = LoadLibraryW(L"xinput1_3.dll");
        if (!m) m = LoadLibraryW(L"xinput9_1_0.dll");
        if (m) f = (XInputGetState_t)GetProcAddress(m, "XInputGetState");
        logf("XInput fuer den Mod: %s", f ? "geladen" : "nicht verfuegbar");
    }
    if (!f) return 1167;
    return f(idx, st);
}

static void install_hooks() {
    uptr b = g_exeBase;
    o_PeekMessageW = (PeekMessageW_t)patch_iat(b, "USER32.dll", "PeekMessageW", (void*)hk_PeekMessageW);
    o_CreateWindowExW = (CreateWindowExW_t)patch_iat(b, "USER32.dll", "CreateWindowExW", (void*)hk_CreateWindowExW);
    o_XInputGetState = (XInputGetState_t)patch_iat(b, "XINPUT9_1_0.dll", "XInputGetState", (void*)hk_XInputGetState);
    logf("Hooks: PeekMessageW %s, CreateWindowExW %s, XInputGetState %s",
         o_PeekMessageW ? "ok" : "FEHLT", o_CreateWindowExW ? "ok" : "FEHLT", o_XInputGetState ? "ok" : "FEHLT");
    if (!o_PeekMessageW) logf("WARNUNG: Ohne PeekMessageW-Hook kein Mod-Takt.");
}

// ================================================================ Takt
static u64 g_backDown;
static bool g_backUsed;
static u64 g_l3Down, g_r3Down;
static bool g_chordUsed;

static bool foreground_is_ours() {
    HWND f = GetForegroundWindow();
    if (!f) return false;
    DWORD pid = 0; GetWindowThreadProcessId(f, &pid);
    return pid == GetCurrentProcessId();
}

static void update_pad_mask() {
    WORD m = 0;
    if (S.padMenuButton == 2) m |= XINPUT_GAMEPAD_BACK;
    if (S.padL3Status) m |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (S.padR3Repeat || S.padMenuButton == 1) m |= XINPUT_GAMEPAD_RIGHT_THUMB;
    g_padMask = m;
}

void core_tick() {
    if (g_shutdown) return;
    input_update();
    speech_poll();
    update_pad_mask();
    bool fg = foreground_is_ours();
    u64 t = now_ms();

    if (fg) {
        bool ctrl = ctrl_down(), shift = shift_down(), alt = alt_down();
        // Strg allein: Sprache stoppen
        if (S.ctrlStops && key_pressed(VK_CONTROL) && !shift && !alt) speech_silence();
        if (key_pressed(VK_F11) && !ctrl && !alt) { modmenu_run(false); return; }
        if (key_pressed(VK_F9) && !alt) speech_repeat();
        if (key_pressed(VK_F10) && !alt) speech_silence();
        if (key_pressed(VK_F2) && !alt) game_read_screen();
        if (key_pressed(VK_F3) && !alt) game_repeat_menu();
        if (key_pressed(VK_F4) && !alt) game_keyhelp();            // nicht Alt+F4
        if (key_pressed(VK_F5) && !alt && !shift) game_status();
        if (key_pressed(VK_F12) && !alt) game_mark(ctrl);
        if (key_pressed(VK_F7) && !alt && !ctrl) {
            int r = S.rate + (shift ? -1 : 1);
            if (r >= -10 && r <= 10) { S.rate = r; speech_apply_settings(); settings_save(); }
            char b[64]; fmt(b, sizeof(b), "%s %d", tr("Tempo", "Rate"), S.rate); speak(b, true);
        }
    }

    if (!fg) {
        g_backDown = 0; g_l3Down = g_r3Down = 0; g_chordUsed = false;
        game_tick();
        return;
    }
    WORD down = pad_buttons(), rel = pad_released();
    bool back = (down & XINPUT_GAMEPAD_BACK) != 0;
    bool l3 = (down & XINPUT_GAMEPAD_LEFT_THUMB) != 0, r3 = (down & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;

    // Mod-Menue am Controller
    if (S.padMenuButton == 1) {
        // Ansicht + R3 zusammen (Ansicht geht weiter an das Spiel, R3 nicht)
        if (back && r3 && !g_chordUsed) {
            g_chordUsed = true; g_r3Down = 0;
            modmenu_run(false);
            return;
        }
    } else if (S.padMenuButton == 2) {
        if (back) {
            if (!g_backDown) { g_backDown = t; g_backUsed = false; }
            else if (!g_backUsed && t - g_backDown >= 700) {
                g_backUsed = true;
                modmenu_run(false);
                g_backDown = 0;
                return;
            }
        } else if (g_backDown) {
            if (!g_backUsed) g_injectBackUntil = t + 90;   // kurzer Druck gehoert dem Spiel
            g_backDown = 0;
        }
    }
    if (!r3 && !back) g_chordUsed = false;

    // L3 und R3: Entscheidung erst beim Loslassen
    if (l3 && !g_l3Down) g_l3Down = t;
    if (r3 && !g_r3Down && !g_chordUsed) g_r3Down = t;
    if ((rel & XINPUT_GAMEPAD_LEFT_THUMB) && g_l3Down) { if (S.padL3Status) game_status(); g_l3Down = 0; }
    if ((rel & XINPUT_GAMEPAD_RIGHT_THUMB) && g_r3Down) { if (S.padR3Repeat && !g_chordUsed && !back) speech_repeat(); g_r3Down = 0; }
    if (g_chordUsed) g_r3Down = 0;

    game_tick();

    // Nach einem Update mit neuen Eintraegen das Menue einmal zeigen
    if (S.firstStartDone && S.menuVersion < MENU_VERSION && g_gameWnd) {
        static u64 shownAt;
        if (!shownAt) shownAt = t;
        else if (shownAt != ~0ull && t - shownAt > 4000 && !battle_online()) { shownAt = ~0ull; modmenu_run(false); }
    }
}

void core_shutdown(const char* why) {
    if (g_shutdown) return;
    g_shutdown = true;
    logf("Spiel wird beendet (%s). Mod stoppt.", why);
    game_on_shutdown();
    duck_restore_all();
    speech_stop_server();
    log_flush();
}

// ================================================================ Einstieg
static bool is_game_process() {
    WCHAR p[520]; GetModuleFileNameW(0, p, 500);
    char* u = w_to_utf8(p);
    str_lower_ascii(u);
    bool r = str_ends(u, "\\ssfiv.exe") || str_ends(u, "/ssfiv.exe");
    mem_free(u);
    return r;
}

extern "C" BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = (HMODULE)h;
        if (!is_game_process()) return 1;   // in fremden Prozessen passiv bleiben
        g_isGame = true;
        g_exeBase = (uptr)GetModuleHandleW(0);
        paths_init();
        log_init();
        SYSTEMTIME t; GetLocalTime(&t);
        logf("%s %s gestartet am %02u.%02u.%04u", MOD_NAME, MOD_VERSION, t.wDay, t.wMonth, t.wYear);
        u32 ts = rdd(g_exeBase + rdd(g_exeBase + 0x3c) + 8);
        logf("SSFIV.exe Basis %p, Zeitstempel %x (%s)", (void*)g_exeBase, ts,
             ts == EXPECTED_TIMESTAMP ? "bekannte Version" : "UNBEKANNTE Version - Adressen werden einzeln geprueft");
        {
            char* d = w_to_utf8(g_modDir); logf("Datenordner: %s", d); mem_free(d);
        }
        settings_load();
        input_init();
        game_init();
        install_hooks();
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_isGame && !g_shutdown) {
            g_shutdown = true;
            logf("DLL wird entladen.");
            log_flush();
        }
    }
    return 1;
}
