// Sprache: Sprachserver (32 Bit, SAPI und Toene) ueber Pipes, Ersatz-SAPI im Spielprozess.
#include "mod.h"

extern WCHAR g_binDir[520];

static HANDLE g_proc, g_in, g_out;
static bool g_serverOk;        // "R" empfangen
static bool g_serverStarted;
static u64 g_startTime;
static volatile bool g_speaking;
static bool g_fallback;
static CRITICAL_SECTION g_cs;
static bool g_csInit;
static Str g_last;
static int g_lastLang;
static u64 g_lastSpeakEnd;

// Stimmenliste
struct Voice { char name[160]; int lang; };
static Vec<Voice> g_voices;

// Eingangszeilen vom Server (Reader-Thread -> Spielthread)
static Vec<char*> g_lines;

const char* lang_code(int l) { return l == LANG_DE ? "de" : "en"; }

// ------------------------------------------------------------ Sprache des Spiels / des Mods
static int windows_lang() {
    WORD l = GetUserDefaultUILanguage();
    return ((l & 0x3ff) == 0x07) ? LANG_DE : LANG_EN;
}
int game_lang() {
    int g = game_lang_raw();
    if (g < 0) return windows_lang();
    return g;
}
int mod_lang() {
    if (S.modLang == 1) return LANG_DE;
    if (S.modLang == 2) return LANG_EN;
    return game_lang();
}
const char* tr(const char* de, const char* en) { return mod_lang() == LANG_DE ? de : en; }

// ------------------------------------------------------------ Server-Kommunikation
static void send_line(const char* s) {
    if (!g_in) return;
    DWORD w;
    if (!WriteFile(g_in, s, (DWORD)strlen(s), &w, 0) || !WriteFile(g_in, "\n", 1, &w, 0)) {
        logf("Sprachserver: Schreiben fehlgeschlagen (%u).", GetLastError());
        CloseHandle(g_in); g_in = 0; g_serverOk = false;
    }
}

static DWORD WINAPI reader_thread(void* arg) {
    HANDLE hOut = (HANDLE)arg;
    char buf[4096]; int have = 0;
    for (;;) {
        DWORD n = 0;
        if (!ReadFile(hOut, buf + have, sizeof(buf) - 1 - have, &n, 0) || n == 0) break;
        have += n;
        int start = 0;
        for (int i = 0; i < have; i++) {
            if (buf[i] == '\n') {
                int len = i - start;
                if (len > 0 && buf[start + len - 1] == '\r') len--;
                if (len == 2 && buf[start] == 'D') {
                    bool sp = buf[start + 1] == '1';
                    g_speaking = sp;
                    if (!sp) g_lastSpeakEnd = now_ms();
                    if (S.duckSpeech) duck_set(sp);
                } else if (len > 0) {
                    char* l = (char*)mem_alloc(len + 1); memcpy(l, buf + start, len); l[len] = 0;
                    EnterCriticalSection(&g_cs); g_lines.push(l); LeaveCriticalSection(&g_cs);
                }
                start = i + 1;
            }
        }
        if (start > 0) { memmove(buf, buf + start, have - start); have -= start; }
        if (have >= (int)sizeof(buf) - 1) have = 0;
    }
    logf("Sprachserver: Verbindung beendet.");
    CloseHandle(hOut);
    if (hOut == g_out) { g_out = 0; g_speaking = false; duck_set(false); }
    return 0;
}

// ------------------------------------------------------------ Ersatz-SAPI im Spielprozess
static const GUID CLSID_SpVoice = {0x96749377, 0x3391, 0x11D2, {0x9E, 0xE3, 0x00, 0xC0, 0x4F, 0x79, 0x73, 0x96}};
static const GUID IID_ISpVoice = {0x6C44DF74, 0x72B9, 0x4992, {0xA1, 0xEC, 0xEF, 0x99, 0x6E, 0x04, 0x22, 0xD4}};
static WCHAR* g_fbText;
static volatile bool g_fbStop;
static DWORD WINAPI fallback_thread(void*) {
    CoInitializeEx(0, 0);
    void* voice = 0;
    HRESULT hr = CoCreateInstance(CLSID_SpVoice, 0, 1 | 4, IID_ISpVoice, &voice);
    logf("Ersatz-SAPI im Spielprozess: %s (hr %x)", voice ? "bereit" : "fehlgeschlagen", (unsigned)hr);
    if (!voice) return 0;
    typedef HRESULT(WINAPI * Speak_t)(void*, const WCHAR*, DWORD, DWORD*);
    typedef HRESULT(WINAPI * SetRate_t)(void*, LONG);
    void** vt = *(void***)voice;
    ((SetRate_t)vt[28])(voice, S.rate);
    for (;;) {
        WCHAR* t = 0; bool stop = false;
        EnterCriticalSection(&g_cs);
        t = g_fbText; g_fbText = 0; stop = g_fbStop; g_fbStop = false;
        LeaveCriticalSection(&g_cs);
        if (stop) ((Speak_t)vt[20])(voice, L"", 1 | 2, 0);
        if (t) { ((Speak_t)vt[20])(voice, t, 1 | 2 | 0x10, 0); mem_free(t); }
        Sleep(20);
    }
    return 0;
}
static void start_fallback() {
    if (g_fallback) return;
    g_fallback = true;
    logf("Sprachserver meldet sich nicht - Ersatz-SAPI ohne Toene wird benutzt.");
    CreateThread(0, 0, fallback_thread, 0, 0, 0);
}

// ------------------------------------------------------------ Start/Stopp
static bool g_forceSapi;
static int g_runningOutput = -1;
int speech_output_running() { return g_runningOutput; }
bool speech_output_mismatch() { return !g_forceSapi && g_runningOutput != S.output; }
const char* output_name(int o) {
    if (o == 1) return tr("OneCore-Stimmen", "OneCore voices");
    if (o == 2) return tr("Screenreader", "Screen reader");
    return tr("SAPI-Stimmen", "SAPI voices");
}
void speech_start() {
    if (g_serverStarted) return;
    g_serverStarted = true;
    if (!g_csInit) { InitializeCriticalSection(&g_cs); g_csInit = true; g_voices.init(); g_lines.init(); g_last.init(); }
    duck_init();
    g_startTime = now_ms();
    SECURITY_ATTRIBUTES sa = {sizeof(sa), 0, 1};
    HANDLE inR = 0, inW = 0, outR = 0, outW = 0;
    if (!CreatePipe(&inR, &inW, &sa, 0) || !CreatePipe(&outR, &outW, &sa, 0)) { logf("Pipes fehlgeschlagen."); start_fallback(); return; }
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    int out = g_forceSapi ? 0 : S.output;
    WCHAR exe[600]; wcopy(exe, g_binDir, 600);
    if (out > 0) {
        wcat(exe, L"USF4AccessSpeech64.exe", 600);
        if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) { logf("USF4AccessSpeech64.exe fehlt - SAPI wird benutzt."); out = 0; wcopy(exe, g_binDir, 600); }
    }
    if (out == 0) wcat(exe, L"USF4AccessSpeech.exe", 600);
    g_runningOutput = out;
    WCHAR cmd[1600];
    wcopy(cmd, L"\"", 1600); wcat(cmd, exe, 1600);
    wcat(cmd, out == 1 ? L"\" --mode onecore --data \"" : (out == 2 ? L"\" --mode reader --data \"" : L"\" --mode sapi --data \""), 1600);
    // Datenordner ohne abschliessenden Backslash (sonst maskiert er das Anfuehrungszeichen)
    WCHAR dd[520]; wcopy(dd, g_modDir, 520); size_t n = wlen(dd); if (n && dd[n - 1] == L'\\') dd[n - 1] = 0;
    wcat(cmd, dd, 1600); wcat(cmd, L"\"", 1600);
    STARTUPINFOW si; memset(&si, 0, sizeof(si)); si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = outW;
    PROCESS_INFORMATION pi; memset(&pi, 0, sizeof(pi));
    BOOL ok = CreateProcessW(exe, cmd, 0, 0, 1, CREATE_NO_WINDOW, 0, g_binDir, &si, &pi);
    CloseHandle(inR); CloseHandle(outW);
    if (!ok) {
        logf("Sprachserver konnte nicht gestartet werden (Fehler %u).", GetLastError());
        CloseHandle(inW); CloseHandle(outR);
        start_fallback();
        return;
    }
    CloseHandle(pi.hThread);
    g_proc = pi.hProcess; g_in = inW; g_out = outR;
    CreateThread(0, 0, reader_thread, (void*)outR, 0, 0);
    logf("Sprachserver gestartet (PID %u, Ausgabe %d).", pi.dwProcessId, out);
    speech_apply_settings();
}

void speech_stop_server() {
    if (g_in) { send_line("Q"); CloseHandle(g_in); g_in = 0; }
    if (g_proc) {
        if (WaitForSingleObject(g_proc, 600) != WAIT_OBJECT_0) TerminateProcess(g_proc, 0);
        CloseHandle(g_proc); g_proc = 0;
    }
}

void speech_restart() {
    logf("Sprachausgabe wird neu gestartet (Ausgabe %d).", S.output);
    speech_stop_server();
    g_serverStarted = false; g_serverOk = false; g_speaking = false;
    if (g_fallback) { /* Ersatz-SAPI bleibt als Thread bestehen, wird aber nicht mehr benutzt */ g_fallback = false; }
    g_forceSapi = false;
    speech_start();
}

static void load_voices() {
    g_voices.clear();
    WCHAR p[600]; wcopy(p, g_modDir, 600); wcat(p, L"USF4AccessVoices.txt", 600);
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD sz = GetFileSize(h, 0); if (sz > 100000) sz = 100000;
    char* b = (char*)mem_alloc(sz + 1); DWORD r = 0; ReadFile(h, b, sz, &r, 0); CloseHandle(h); b[r] = 0;
    // Format je Zeile: lang<TAB>name   (lang = de / en / xx)
    char* s = b;
    while (*s) {
        char* e = s; while (*e && *e != '\n') e++;
        char sv = *e; *e = 0;
        char* tab = s; while (*tab && *tab != '\t') tab++;
        if (*tab == '\t') {
            *tab = 0;
            Voice v; memset(&v, 0, sizeof(v));
            v.lang = str_cmp(s, "de") == 0 ? LANG_DE : (str_cmp(s, "en") == 0 ? LANG_EN : -1);
            const char* nm = tab + 1; int i = 0;
            for (; nm[i] && nm[i] != '\r' && i < 159; i++) v.name[i] = nm[i];
            v.name[i] = 0;
            if (v.name[0]) g_voices.push(v);
        }
        *e = sv; s = *e ? e + 1 : e;
    }
    mem_free(b);
    int de = 0, en = 0;
    for (int i = 0; i < g_voices.n; i++) { if (g_voices[i].lang == LANG_DE) de++; if (g_voices[i].lang == LANG_EN) en++; }
    logf("Stimmen: %d gesamt, %d deutsch, %d englisch.", g_voices.n, de, en);
    if (g_voices.n == 0) logf("WARNUNG: 0 Stimmen gefunden!");
}
void speech_reload_voices() { load_voices(); }
int speech_voice_count(int lang) { int c = 0; for (int i = 0; i < g_voices.n; i++) if (g_voices[i].lang == lang) c++; return c; }
const char* speech_voice_name(int lang, int idx) {
    int c = 0;
    for (int i = 0; i < g_voices.n; i++) if (g_voices[i].lang == lang) { if (c == idx) return g_voices[i].name; c++; }
    return 0;
}

void speech_apply_settings() {
    char b[600];
    const char* vde = g_runningOutput == 1 ? S.voiceDeOC : S.voiceDe;
    const char* ven = g_runningOutput == 1 ? S.voiceEnOC : S.voiceEn;
    fmt(b, sizeof(b), "C rate %d", S.rate); send_line(b);
    fmt(b, sizeof(b), "C volume %d", S.volume); send_line(b);
    Str e; e.init();
    if (vde[0]) { base64_enc((const u8*)vde, (int)strlen(vde), &e); fmt(b, sizeof(b), "C voice de %s", e.c()); send_line(b); }
    else send_line("C voice de -");
    e.clear();
    if (ven[0]) { base64_enc((const u8*)ven, (int)strlen(ven), &e); fmt(b, sizeof(b), "C voice en %s", e.c()); send_line(b); }
    else send_line("C voice en -");
    e.free_();
}

void speech_poll() {
    if (!g_csInit) return;
    // Rueckmeldungen
    for (;;) {
        char* l = 0;
        EnterCriticalSection(&g_cs);
        if (g_lines.n) { l = g_lines[0]; g_lines.remove(0); }
        LeaveCriticalSection(&g_cs);
        if (!l) break;
        if (l[0] == 'R' && (l[1] == ' ' || l[1] == 0)) {
            g_serverOk = true;
            logf("Sprachserver bereit: %s", l);
            load_voices();
        } else if (l[0] == 'E' && l[1] == ' ') {
            logf("Sprachserver: %s", l + 2);
            if (str_find(l, "kein Screenreader")) speak(tr("Kein Screenreader gefunden, es spricht eine Stimme über Prism.", "No screen reader found, a voice via Prism is speaking."), false);
        } else if (l[0] == 'M' && l[1] == ' ') {
            logf("Sprachausgabe: %s", l + 2);
            if (str_starts(l + 2, "none") && g_runningOutput > 0) {
                logf("Prism nicht verfuegbar - zurueck zu SAPI.");
                speech_stop_server();
                g_serverStarted = false; g_serverOk = false; g_forceSapi = true;
                speech_start();
                speak(tr("Prism nicht verfügbar, SAPI-Stimmen werden benutzt.", "Prism not available, SAPI voices are used."), false);
                mem_free(l);
                continue;
            }
        } else {
            logf("Sprachserver meldet: %s", l);
        }
        mem_free(l);
    }
    if (g_serverStarted && !g_serverOk && !g_fallback && now_ms() - g_startTime > 8000) start_fallback();
    if (g_proc && !g_fallback) {
        DWORD code = 0;
        if (GetExitCodeProcess(g_proc, &code) && code != 259) {
            logf("Sprachserver beendet (Code %u).", code);
            CloseHandle(g_proc); g_proc = 0;
            if (g_in) { CloseHandle(g_in); g_in = 0; }
            g_serverOk = false;
            start_fallback();
        }
    }
}

// ------------------------------------------------------------ Sprechen
static void do_speak(const char* text, bool interrupt, int lang) {
    if (!text || !*text) return;
    if (!g_csInit) return;
    if (lang < 0) lang = mod_lang();
    g_last.set(text); g_lastLang = lang;
    if (S.verbose) plog("ansagen", "%s%s", interrupt ? "" : "+ ", text);
    if (g_fallback || !g_in) {
        if (g_fallback) {
            WCHAR* w = utf8_to_w(text);
            EnterCriticalSection(&g_cs);
            if (g_fbText && !interrupt) {
                // anhaengen
                size_t a = wlen(g_fbText), b = wlen(w);
                WCHAR* c = (WCHAR*)mem_alloc((a + b + 4) * 2);
                wcopy(c, g_fbText, a + 1); wcat(c, L". ", a + 4); wcat(c, w, a + b + 4);
                mem_free(g_fbText); mem_free(w); g_fbText = c;
            } else { if (g_fbText) mem_free(g_fbText); g_fbText = w; }
            LeaveCriticalSection(&g_cs);
        }
        return;
    }
    Str c; c.init();
    c.addf("S %c %s ", interrupt ? 'i' : 'q', lang_code(lang));
    base64_enc((const u8*)text, (int)strlen(text), &c);
    send_line(c.c());
    c.free_();
}
void speak(const char* text, bool interrupt, int lang) { do_speak(text, interrupt, lang); }
void speak_game(const char* text, bool interrupt) { do_speak(text, interrupt, game_lang()); }
void speech_silence() {
    if (g_fallback) { EnterCriticalSection(&g_cs); g_fbStop = true; if (g_fbText) { mem_free(g_fbText); g_fbText = 0; } LeaveCriticalSection(&g_cs); }
    else send_line("X");
}
bool speech_busy() { return g_speaking; }
void speech_repeat() { if (g_last.n) { char* t = (char*)mem_alloc(g_last.n + 1); memcpy(t, g_last.c(), g_last.n + 1); do_speak(t, true, g_lastLang); mem_free(t); } }
const char* speech_last() { return g_last.c(); }

void tone(float freq, int ms, float pan, float vol, int wave, float endFreq, int delayMs) {
    if (!g_in || g_fallback) return;
    float v = vol * (S.toneVolume / 100.0f);
    if (v <= 0.001f) return;
    char b[200];
    fmt(b, sizeof(b), "B %.1f %d %.3f %.3f %d %.1f %d", (double)freq, ms, (double)clampf(pan, -1, 1), (double)v, wave, (double)(endFreq > 0 ? endFreq : freq), delayMs);
    send_line(b);
    if (S.duckTones) duck_pulse(ms + delayMs);
}

// ------------------------------------------------------------ Toene (alle an einer Stelle)
// Wellenformen: 0 Sinus, 1 Dreieck, 2 Rechteck, 3 Rauschen, 4 Glocke
void play_ex(Sample s, float pan, float k, float vol) {
    switch (s) {
    case SND_CLICK: tone(1000, 25, pan, 0.35f * vol, 0); break;
    case SND_MENU_EDGE: tone(300, 60, pan, 0.4f * vol, 1, 250); break;
    case SND_TOGGLE_ON: tone(660, 60, pan, 0.45f * vol, 0); tone(990, 80, pan, 0.45f * vol, 0, 0, 60); break;
    case SND_TOGGLE_OFF: tone(990, 60, pan, 0.45f * vol, 0); tone(660, 80, pan, 0.45f * vol, 0, 0, 60); break;
    case SND_MARK: tone(1500, 50, 0, 0.5f * vol, 2); break;
    case SND_OPP: tone(400 * k, 45, pan, 0.5f * vol, 0, 380 * k); break;               // Peilton zum Gegner (k: Tonhoehe)
    case SND_OPP_AIR: tone(400 * k * 1.5f, 45, pan, 0.5f * vol, 0, 380 * k * 1.5f); break; // Gegner in der Luft
    case SND_SIDE_BELL:                                                                  // Seitenwechsel: drei Glockentoene
        tone(1568, 260, pan, 0.45f * vol, 4); tone(1568, 260, pan, 0.45f * vol, 4, 0, 170); tone(1568, 260, pan, 0.45f * vol, 4, 0, 340); break;
    case SND_FIGHT: tone(523, 70, 0, 0.45f * vol, 1); tone(784, 110, 0, 0.45f * vol, 1, 0, 70); break;
    case SND_LOW_HEALTH: tone(110, 150, 0, 0.6f * vol, 2, 100); tone(110, 150, 0, 0.6f * vol, 2, 100, 220); break;
    case SND_OPP_WEAK: tone(660, 160, pan, 0.45f * vol, 1, 330); break;
    case SND_ROUND_WON: tone(523, 90, 0, 0.5f * vol, 0); tone(659, 90, 0, 0.5f * vol, 0, 0, 90); tone(784, 160, 0, 0.5f * vol, 0, 0, 180); break;
    case SND_ROUND_LOST: tone(392, 110, 0, 0.5f * vol, 1); tone(330, 110, 0, 0.5f * vol, 1, 0, 110); tone(262, 220, 0, 0.5f * vol, 1, 0, 220); break;
    case SND_METER: tone(1046, 60, 0, 0.4f * vol, 0); tone(1318, 90, 0, 0.4f * vol, 0, 0, 60); break;
    default: break;
    }
}
void play(Sample s, float pan) { play_ex(s, pan, 1.0f, 1.0f); }
const char* sample_name(Sample s) {
    switch (s) {
    case SND_CLICK: return tr("Menü-Klick", "Menu click");
    case SND_MENU_EDGE: return tr("Menü-Ende", "Menu edge");
    case SND_TOGGLE_ON: return tr("Eingeschaltet", "Switched on");
    case SND_TOGGLE_OFF: return tr("Ausgeschaltet", "Switched off");
    case SND_MARK: return tr("Markierung", "Marker");
    case SND_OPP: return tr("Peilton zum Gegner", "Opponent tone");
    case SND_OPP_AIR: return tr("Gegner in der Luft", "Opponent in the air");
    case SND_SIDE_BELL: return tr("Seitenwechsel", "Side switch");
    case SND_FIGHT: return tr("Kampf beginnt", "Fight starts");
    case SND_LOW_HEALTH: return tr("Wenig Energie", "Low health");
    case SND_OPP_WEAK: return tr("Gegner geschwächt", "Opponent weak");
    case SND_ROUND_WON: return tr("Runde gewonnen", "Round won");
    case SND_ROUND_LOST: return tr("Runde verloren", "Round lost");
    case SND_METER: return tr("Leiste bereit", "Meter ready");
    default: return "";
    }
}
const char* sample_desc(Sample s) {
    switch (s) {
    case SND_CLICK: return tr("Kurzer Klick beim Blättern im Mod-Menü.", "Short click when moving through the mod menu.");
    case SND_MENU_EDGE: return tr("Tiefer Ton: Anfang oder Ende des Mod-Menüs erreicht.", "Low tone: start or end of the mod menu reached.");
    case SND_TOGGLE_ON: return tr("Steigender Zweiklang: Schalter eingeschaltet.", "Rising two-tone: switch turned on.");
    case SND_TOGGLE_OFF: return tr("Fallender Zweiklang: Schalter ausgeschaltet.", "Falling two-tone: switch turned off.");
    case SND_MARK: return tr("Harter kurzer Ton: Markierung im Protokoll gesetzt.", "Short hard tone: marker written to the log.");
    case SND_OPP: return tr("Kurzer Ton aus der Richtung des Gegners. Schneller heißt näher. Tiefer heißt, der Gegner hat weniger Energie.",
                            "Short tone from the opponent's direction. Faster means closer. Lower means the opponent has less health.");
    case SND_OPP_AIR: return tr("Derselbe Ton, deutlich höher: Der Gegner ist in der Luft, er springt.", "The same tone, clearly higher: the opponent is in the air, jumping.");
    case SND_SIDE_BELL: return tr("Drei helle Glockentöne aus der neuen Richtung: Der Gegner hat die Seite gewechselt.", "Three bright bells from the new direction: the opponent switched sides.");
    case SND_FIGHT: return tr("Zwei steigende Töne: Die Runde beginnt, du kannst kämpfen.", "Two rising tones: the round begins, you can fight.");
    case SND_LOW_HEALTH: return tr("Zwei tiefe harte Töne: Deine Energie ist knapp.", "Two low hard tones: your health is low.");
    case SND_OPP_WEAK: return tr("Fallender Ton von der Seite des Gegners: Der Gegner hat nur noch wenig Energie.", "Falling tone from the opponent's side: the opponent is low on health.");
    case SND_ROUND_WON: return tr("Drei steigende Töne: Runde gewonnen.", "Three rising tones: round won.");
    case SND_ROUND_LOST: return tr("Drei fallende Töne: Runde verloren.", "Three falling tones: round lost.");
    case SND_METER: return tr("Heller Zweiklang: Super- oder Ultra-Leiste ist bereit.", "Bright two-tone: super or ultra meter is ready.");
    default: return "";
    }
}
