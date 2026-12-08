// Spielanbindung: Sprache des Spiels, Takt fuer Texte und Kampf, F-Tasten.
#include "mod.h"

void* iat_hook(const char* dll, const char* func, void* repl);

// ------------------------------------------------------------ Sprache des Spiels ueber die geladenen Dateien
// Das Spiel laedt Texte aus ...\localize\<CODE>\... (GER, ENG, FRA, ...). Der Code ist die Spielsprache.
static volatile LONG g_codeSeen;     // 3 Buchstaben gepackt
static char g_code[8];
static int g_langRaw = -1;
static u64 g_codeSince;
static u32 g_pendingCode;
static u64 g_startAt;

static u32 pack3(const char* c) { return (u32)(u8)c[0] | ((u32)(u8)c[1] << 8) | ((u32)(u8)c[2] << 16); }

static void check_path_a(const char* p) {
    if (!p) return;
    const char* q = 0;
    for (const char* s = p; *s; s++) {
        if ((s[0] == '\\' || s[0] == '/') && (s[1] | 32) == 'l' && (s[2] | 32) == 'o' && (s[3] | 32) == 'c' && (s[4] | 32) == 'a' &&
            (s[5] | 32) == 'l' && (s[6] | 32) == 'i' && (s[7] | 32) == 'z' && (s[8] | 32) == 'e' && (s[9] == '\\' || s[9] == '/')) { q = s + 10; break; }
    }
    if (!q) return;
    if (!q[0] || !q[1] || !q[2] || (q[3] != '\\' && q[3] != '/')) return;
    char c[4] = {(char)(q[0] & ~32), (char)(q[1] & ~32), (char)(q[2] & ~32), 0};
    InterlockedExchange(&g_codeSeen, (LONG)pack3(c));
}

typedef HANDLE(WINAPI* CreateFileA_t)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE(WINAPI* CreateFileW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static CreateFileA_t o_CreateFileA;
static CreateFileW_t o_CreateFileW;

static HANDLE WINAPI hk_CreateFileA(LPCSTR n, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t) {
    check_path_a(n);
    return o_CreateFileA(n, a, s, sa, c, f, t);
}
static HANDLE WINAPI hk_CreateFileW(LPCWSTR n, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t) {
    if (n) {
        char b[600]; int i = 0;
        for (; n[i] && i < 599; i++) b[i] = n[i] < 128 ? (char)n[i] : '?';
        b[i] = 0;
        check_path_a(b);
    }
    return o_CreateFileW(n, a, s, sa, c, f, t);
}

int game_lang_raw() { return g_langRaw; }

static const char* lang_name(const char* code) {
    if (!str_icmp(code, "GER")) return "Deutsch";
    if (!str_icmp(code, "ENG")) return "English";
    return code;
}

static void lang_tick() {
    u32 c = (u32)g_codeSeen;
    if (!c) return;
    u64 t = now_ms();
    if (c != g_pendingCode) { g_pendingCode = c; g_codeSince = t; return; }
    if (t - g_codeSince < 1200) return;
    char code[4] = {(char)(c & 0xff), (char)((c >> 8) & 0xff), (char)((c >> 16) & 0xff), 0};
    if (str_cmp(code, g_code) == 0) return;
    bool first = g_code[0] == 0;
    fmt(g_code, sizeof(g_code), "%s", code);
    g_langRaw = !str_cmp(code, "GER") ? LANG_DE : LANG_EN;
    logf("Spielsprache: %s (%s)%s", code, g_langRaw == LANG_DE ? "Deutsch" : "Englisch fuer Mod-Texte", first ? "" : " - gewechselt");
    msg_load_async(code);
    if (!first && t - g_startAt > 15000) {
        char b[96]; fmt(b, sizeof(b), "%s: %s", tr("Sprache des Spiels", "Game language"), lang_name(code));
        speak(b, true);
        if (speech_voice_count(g_langRaw) == 0) speak(tr("Für diese Sprache gibt es keine Stimme.", "There is no voice for this language."), false);
    }
}

// ------------------------------------------------------------ Schnittstelle zum Kern
void game_init() {
    g_startAt = now_ms();
    o_CreateFileA = (CreateFileA_t)iat_hook("KERNEL32.dll", "CreateFileA", (void*)hk_CreateFileA);
    o_CreateFileW = (CreateFileW_t)iat_hook("KERNEL32.dll", "CreateFileW", (void*)hk_CreateFileW);
    logf("Spracherkennung ueber Dateizugriffe: CreateFileA %s, CreateFileW %s", o_CreateFileA ? "ok" : "FEHLT", o_CreateFileW ? "ok" : "FEHLT");
    if (!o_CreateFileA) o_CreateFileA = CreateFileA;
    if (!o_CreateFileW) o_CreateFileW = CreateFileW;
    text_init();
    battle_init();
}

void game_tick() {
    lang_tick();
    battle_tick();
    text_tick(battle_fighting());
}

void game_on_shutdown() {}

void game_read_screen() { text_read_recent(); }
void game_repeat_menu() { text_repeat(); }
void game_status() { battle_status(); }

bool text_helpbar();
void game_keyhelp() {
    if (!(GetAsyncKeyState(VK_SHIFT) & 0x8000) && text_helpbar()) return;
    speak(tr("Strg: Sprache stoppen. F2: Bildschirm vorlesen. F3: Auswahl wiederholen. F5: Kampfstatus. "
             "F7 und Umschalt F7: Tempo. F9: Wiederholen. F11: Mod-Menü. F12: Markierung. F4: Tasten des Spiels, Umschalt F4: diese Hilfe. "
             "Controller: L3 Kampfstatus, R3 Wiederholen, Ansicht und R3 zusammen: Mod-Menü.",
             "Control: stop speech. F2: read screen. F3: repeat selection. F5: fight status. "
             "F7 and shift F7: rate. F9: repeat. F11: mod menu. F12: marker. F4: game keys, shift F4: this help. "
             "Controller: L3 fight status, R3 repeat, View and R3 together: mod menu."), true);
}

void game_mark(bool full) {
    play(SND_MARK, 0);
    static int n;
    n++;
    logf("==== Markierung %d%s ====", n, full ? " (vollstaendig)" : "");
    Str s; s.init();
    battle_mark(&s);
    logf("%s", s.c());
    plog("kampf", "Markierung %d: %s", n, s.c());
    plog("ui", "==== Markierung %d ====", n);
    s.free_();
    text_mark();
    log_flush();
    char b[64]; fmt(b, sizeof(b), "%s %d", tr("Markierung", "Marker"), n);
    speak(b, true);
}
