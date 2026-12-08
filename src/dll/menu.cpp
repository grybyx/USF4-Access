// Gesprochenes Mod-Menue (modal) und Erststart-Fenster.
#include "mod.h"

HWND g_setupWnd;
static bool g_open;
bool modmenu_open() { return g_open; }

enum EType { E_SUB, E_TOGGLE, E_NUM, E_CHOICE, E_VOICE, E_ACTION, E_BACK };
enum Act { A_NONE, A_DONATE, A_GRYBYX, A_SAVE, A_DISCARD, A_TONETEST };
struct Entry {
    EType type;
    const char* de; const char* en;
    const char* hde; const char* hen;
    int* val; int mn, mx, step;
    const char* const* choicesDe; const char* const* choicesEn; int nChoices;
    int sub;      // Untermenue-Index bei E_SUB
    int act;      // Aktion bei E_ACTION
    int sample;   // Ton zum Vorspielen (-1 keiner)
    const char* unitDe; const char* unitEn;
};
struct Page { const char* de; const char* en; Entry e[16]; int n; };

static const char* const LANG_DE_[] = {"Automatisch (wie das Spiel)", "Deutsch", "Englisch"};
static const char* const LANG_EN_[] = {"Automatic (same as the game)", "German", "English"};
static const char* const OUT_DE[] = {"SAPI-Stimmen (32 Bit)", "OneCore-Stimmen (Prism)", "Screenreader (Prism: NVDA, JAWS und andere)"};
static const char* const OUT_EN[] = {"SAPI voices (32 bit)", "OneCore voices (Prism)", "Screen reader (Prism: NVDA, JAWS and others)"};
static const char* const PADMENU_DE[] = {"aus", "Ansicht und R3 zusammen", "Ansicht lange halten"};
static const char* const PADMENU_EN[] = {"off", "View and R3 together", "hold View"};
static const char* const SIDE_DE[] = {"aus", "Glockentöne", "Glockentöne und Sprache"};
static const char* const SIDE_EN[] = {"off", "bells", "bells and speech"};
static const char* const PSIDE_DE[] = {"automatisch erkennen", "Spieler 1, startet links", "Spieler 2, startet rechts"};
static const char* const PSIDE_EN[] = {"detect automatically", "player 1, starts on the left", "player 2, starts on the right"};

static Page P[8];
static int g_nPages;
static int g_voiceDummy;

static Entry mk(EType t, const char* de, const char* en, const char* hde, const char* hen) {
    Entry e; memset(&e, 0, sizeof(e));
    e.type = t; e.de = de; e.en = en; e.hde = hde; e.hen = hen; e.sample = -1;
    return e;
}
static void add(int page, Entry e) { P[page].e[P[page].n++] = e; }
static Entry tog(int* v, const char* de, const char* en, const char* hde, const char* hen) { Entry e = mk(E_TOGGLE, de, en, hde, hen); e.val = v; return e; }
static Entry num(int* v, int mn, int mx, int st, const char* ude, const char* uen, const char* de, const char* en, const char* hde, const char* hen) {
    Entry e = mk(E_NUM, de, en, hde, hen); e.val = v; e.mn = mn; e.mx = mx; e.step = st; e.unitDe = ude; e.unitEn = uen; return e;
}
static Entry sub(int s, const char* de, const char* en, const char* hde, const char* hen) { Entry e = mk(E_SUB, de, en, hde, hen); e.sub = s; return e; }
static Entry act(int a, const char* de, const char* en, const char* hde, const char* hen) { Entry e = mk(E_ACTION, de, en, hde, hen); e.act = a; return e; }
static Entry choice(int* v, const char* const* cde, const char* const* cen, int n, const char* de, const char* en, const char* hde, const char* hen) {
    Entry e = mk(E_CHOICE, de, en, hde, hen); e.val = v; e.choicesDe = cde; e.choicesEn = cen; e.nChoices = n; return e;
}
static Entry back() { return mk(E_BACK, "Zurück", "Back", "Zurück zur vorigen Ebene.", "Back to the previous level."); }

static void build() {
    if (g_nPages) return;
    memset(P, 0, sizeof(P));
    // 0: Hauptebene
    P[0].de = "Mod-Menü"; P[0].en = "Mod menu";
    add(0, sub(1, "Sprache und Stimme", "Language and voice", "Sprachausgabe, Sprache des Mods, Stimme, Tempo, Lautstärke und Ducking.", "Speech output, mod language, voice, rate, volume and ducking."));
    add(0, sub(2, "Vorlesen", "Reading", "Was der Mod von den Texten des Spiels vorliest.", "What the mod reads of the game's texts."));
    add(0, sub(3, "Kampf", "Fight", "Peilton zum Gegner, Seitenwechsel, Energie, Runden und Leisten.", "Opponent tone, side switch, health, rounds and meters."));
    add(0, sub(4, "Töne und Lautstärke", "Tones and volume", "Lautstärke der Töne und Tontest.", "Volume of the tones and tone test."));
    add(0, sub(5, "Controller", "Controller", "Welche Controller-Tasten der Mod benutzt.", "Which controller buttons the mod uses."));
    add(0, sub(6, "Erweitert", "Advanced", "Strg-Taste, Protokoll, Anzeige dieses Menüs beim Start.", "Ctrl key, logging, showing this menu at start."));
    add(0, act(A_DONATE, "Donation", "Donation", "Öffnet die Spendenseite im Browser.", "Opens the donation page in your browser."));
    add(0, act(A_GRYBYX, "Accessibility Mods by Grybyx", "Accessibility Mods by Grybyx", "Öffnet die Seite mit weiteren Zugänglichkeits-Mods.", "Opens the page with more accessibility mods."));
    add(0, act(A_SAVE, "Speichern", "Save", "Speichert alle Einstellungen und schließt das Menü. Auch mit F11 oder Start.", "Saves all settings and closes the menu. Also with F11 or Start."));
    add(0, act(A_DISCARD, "Verwerfen", "Discard", "Schließt das Menü und stellt die Werte von vor dem Öffnen wieder her.", "Closes the menu and restores the values from before it was opened."));
    // 1: Sprache und Stimme
    P[1].de = "Sprache und Stimme"; P[1].en = "Language and voice";
    add(1, choice(&S.output, OUT_DE, OUT_EN, 3, "Sprachausgabe", "Speech output",
        "SAPI: klassische Stimmen. OneCore: die neueren Windows-Stimmen. Screenreader: der Mod spricht über NVDA, JAWS oder einen anderen laufenden Screenreader, auch mit Braille. Beides über die Bibliothek Prism. Die Änderung gilt sofort.",
        "SAPI: classic voices. OneCore: the newer Windows voices. Screen reader: the mod speaks through NVDA, JAWS or another running screen reader, also with braille. Both via the Prism library. Takes effect immediately."));
    add(1, choice(&S.modLang, LANG_DE_, LANG_EN_, 3, "Sprache des Mods", "Mod language",
        "Automatisch folgt der Sprache des Spiels. Bei Sprachen ohne Mod-Texte spricht der Mod Englisch.", "Automatic follows the game language. For languages without mod texts the mod speaks English."));
    { Entry e = mk(E_VOICE, "Stimme", "Voice", "Stimme für die aktuelle Sprache. Standard nimmt die erste passende Stimme.", "Voice for the current language. Default picks the first matching voice.");
      e.val = &g_voiceDummy; add(1, e); }
    add(1, num(&S.rate, -10, 10, 1, "", "", "Sprechtempo", "Speech rate", "Von minus 10 bis 10. 0 ist normal. Im Spiel auch mit F7 schneller und Umschalt+F7 langsamer.", "From minus 10 to 10. 0 is normal. In game also F7 faster and Shift+F7 slower."));
    add(1, num(&S.volume, 0, 100, 5, "Prozent", "percent", "Lautstärke der Sprache", "Speech volume", "Lautstärke der Stimme.", "Volume of the voice."));
    add(1, tog(&S.duckSpeech, "Ducking bei Sprache", "Ducking while speaking", "Das Spiel wird leiser, solange der Mod spricht.", "The game gets quieter while the mod speaks."));
    add(1, tog(&S.duckTones, "Ducking bei Tönen", "Ducking for tones", "Das Spiel wird auch bei Tönen des Mods kurz leiser.", "The game also gets quieter briefly for mod tones."));
    add(1, num(&S.duckLevel, 10, 90, 10, "Prozent", "percent", "Ducking-Pegel", "Ducking level", "So laut bleibt das Spiel beim Ducking.", "Game volume while ducked."));
    add(1, back());
    // 2: Vorlesen
    P[2].de = "Vorlesen"; P[2].en = "Reading";
    add(2, tog(&S.readTexts, "Texte des Spiels vorlesen", "Read the game's texts", "Liest neue Texte des Spiels: Menüs, Beschreibungen, Rückfragen und Meldungen. Erste Fassung, sie wird mit deinen Tests verbessert.",
        "Reads new texts of the game: menus, descriptions, dialogs and messages. First version, it will be improved with your tests."));
    add(2, tog(&S.readDescNames, "Namen zur Beschreibung ansagen", "Announce name with description", "Erscheint die Beschreibung eines Menüpunkts, sagt der Mod zuerst den Namen des Punkts, zum Beispiel: Arcade. Kämpfen Sie im Ein-Spieler-Modus.",
        "When the description of a menu item appears, the mod first says the item's name, for example: Arcade. Fight in single player mode."));
    add(2, tog(&S.readInBattle, "Texte auch im Kampf vorlesen", "Read texts during fights too", "Liest auch während einer laufenden Runde neue Texte. Standard aus, damit nichts vom Kampf ablenkt.",
        "Also reads new texts while a round is running. Off by default so nothing distracts from the fight."));
    add(2, back());
    // 3: Kampf
    P[3].de = "Kampf"; P[3].en = "Fight";
    { Entry e = tog(&S.oppTone, "Peilton zum Gegner", "Opponent tone", "Kurzer Ton aus der Richtung des Gegners. Schneller heißt näher, tiefer heißt weniger Energie, deutlich höher heißt, er springt.",
        "Short tone from the opponent's direction. Faster means closer, lower means less health, clearly higher means jumping."); e.sample = SND_OPP; add(3, e); }
    { Entry e = num(&S.oppToneVol, 0, 200, 10, "Prozent", "percent", "Lautstärke des Peiltons", "Opponent tone volume", "Zusätzliche Lautstärke, damit der Peilton im Kampflärm hörbar bleibt.", "Extra volume so the tone stays audible in the noise of the fight."); e.sample = SND_OPP; add(3, e); }
    { Entry e = choice(&S.sideSwitch, SIDE_DE, SIDE_EN, 3, "Seitenwechsel melden", "Announce side switch", "Wechselt der Gegner die Seite, hörst du drei helle Glockentöne aus seiner neuen Richtung. Auf Wunsch zusätzlich die Ansage Gegner links oder rechts.",
        "When the opponent switches sides you hear three bright bells from the new direction. Optionally also the announcement opponent left or right."); e.sample = SND_SIDE_BELL; add(3, e); }
    { Entry e = tog(&S.fightStartTone, "Ton bei Kampfbeginn", "Tone when the fight starts", "Zwei steigende Töne, sobald du in einer Runde kämpfen kannst.", "Two rising tones as soon as you can fight in a round."); e.sample = SND_FIGHT; add(3, e); }
    { Entry e = tog(&S.lowHealth, "Warnung bei wenig Energie", "Low health warning", "Ton und Ansage, wenn deine Energie unter 25 Prozent fällt.", "Tone and announcement when your health drops below 25 percent."); e.sample = SND_LOW_HEALTH; add(3, e); }
    { Entry e = tog(&S.oppWeak, "Gegner geschwächt melden", "Announce weak opponent", "Ton und Ansage, wenn der Gegner unter 25 Prozent Energie hat.", "Tone and announcement when the opponent is below 25 percent health."); e.sample = SND_OPP_WEAK; add(3, e); }
    { Entry e = tog(&S.roundInfo, "Runden und Kampfende ansagen", "Announce rounds and match end", "Sagt an, ob du eine Runde gewonnen oder verloren hast.", "Announces whether you won or lost a round."); e.sample = SND_ROUND_WON; add(3, e); }
    { Entry e = tog(&S.meterInfo, "Super und Ultra bereit melden", "Announce super and ultra ready", "Ton und Ansage, wenn deine Super-Leiste voll ist oder dein Ultra einsetzbar wird.", "Tone and announcement when your super meter is full or your ultra becomes available."); e.sample = SND_METER; add(3, e); }
    add(3, choice(&S.playerSide, PSIDE_DE, PSIDE_EN, 3, "Deine Seite", "Your side", "Automatisch erkennt der Mod deine Figur daran, welche sich mit deinem Stick bewegt. Klappt das nicht, hier fest einstellen.",
        "Automatically the mod finds your fighter by checking which one moves with your stick. If that fails, set it here."));
    add(3, back());
    // 4: Toene
    P[4].de = "Töne und Lautstärke"; P[4].en = "Tones and volume";
    { Entry e = num(&S.toneVolume, 0, 100, 5, "Prozent", "percent", "Lautstärke der Töne", "Tone volume", "Lautstärke aller Töne des Mods.", "Volume of all mod tones."); e.sample = SND_FIGHT; add(4, e); }
    add(4, tog(&S.menuTones, "Töne im Mod-Menü vorspielen", "Preview tones in the mod menu", "Einträge mit einem Ton spielen ihn nach der Ansage vor.", "Entries with a tone play it after being announced."));
    add(4, act(A_TONETEST, "Alle Töne vorspielen", "Play all tones", "Spielt jeden Ton des Mods mit Erklärung vor.", "Plays every mod tone with an explanation."));
    add(4, back());
    // 5: Controller
    P[5].de = "Controller"; P[5].en = "Controller";
    add(5, choice(&S.padMenuButton, PADMENU_DE, PADMENU_EN, 3, "Mod-Menü am Controller", "Mod menu on the controller",
        "Ansicht und R3 zusammen öffnen das Mod-Menü. Oder Ansicht lange halten; ein kurzer Druck geht dann weiter an das Spiel. Am PlayStation-Controller heißt Ansicht Share oder Create.",
        "View and R3 together open the mod menu. Or hold View; a short press still goes to the game. On a PlayStation controller View is Share or Create."));
    add(5, tog(&S.padL3Status, "L3: Status", "L3: status", "Linken Stick drücken sagt im Kampf Energie, Leisten und Zeit an. Das Spiel bekommt L3 dann nicht.", "Pressing the left stick reads health, meters and time in a fight. The game does not get L3 then."));
    add(5, tog(&S.padR3Repeat, "R3: letzte Ansage wiederholen", "R3: repeat last announcement", "Rechten Stick drücken wiederholt die letzte Ansage. Das Spiel bekommt R3 dann nicht.", "Pressing the right stick repeats the last announcement. The game does not get R3 then."));
    add(5, back());
    // 6: Erweitert
    P[6].de = "Erweitert"; P[6].en = "Advanced";
    add(6, tog(&S.ctrlStops, "Strg stoppt die Sprache", "Ctrl stops speech", "Strg allein bricht jede Ansage ab.", "Ctrl alone stops any announcement."));
    add(6, tog(&S.verbose, "Ausführliches Protokoll", "Verbose logging", "Schreibt zusätzliche Protokolle für die Entwicklung. In Vorabversionen bitte eingeschaltet lassen.", "Writes extra logs for development. Please keep it on in preview versions."));
    add(6, tog(&S.menuEveryStart, "Mod-Menü bei jedem Start zeigen", "Show mod menu at every start", "Zeigt dieses Menü vor jedem Spielstart.", "Shows this menu before every game start."));
    add(6, back());
    g_nPages = 7;
}

// ------------------------------------------------------------ Stimmenauswahl
static char* voice_setting(int lang) { bool oc = speech_output_running() == 1; return lang == LANG_DE ? (oc ? S.voiceDeOC : S.voiceDe) : (oc ? S.voiceEnOC : S.voiceEn); }
static int voice_index(int lang) {
    const char* cur = voice_setting(lang);
    if (!cur[0]) return 0;
    int n = speech_voice_count(lang);
    for (int i = 0; i < n; i++) if (str_cmp(speech_voice_name(lang, i), cur) == 0) return i + 1;
    return 0;
}

// ------------------------------------------------------------ Ansagen
static int g_page, g_sel;
static int g_stackPage[8], g_stackSel[8], g_depth;

static void entry_value(const Entry& e, Str* o) {
    bool de = mod_lang() == LANG_DE;
    switch (e.type) {
    case E_TOGGLE: o->add(*e.val ? (de ? "an" : "on") : (de ? "aus" : "off")); break;
    case E_NUM: o->addf("%d", *e.val); if (e.unitDe && e.unitDe[0]) o->addf(" %s", de ? e.unitDe : e.unitEn); break;
    case E_CHOICE: { int v = clampi(*e.val, 0, e.nChoices - 1); o->add(de ? e.choicesDe[v] : e.choicesEn[v]); break; }
    case E_VOICE: {
        if (speech_output_running() == 2) { o->add(de ? "vom Screenreader bestimmt" : "set by the screen reader"); break; }
        int l = mod_lang(); int i = voice_index(l);
        if (i == 0) o->add(de ? "Standard" : "default");
        else o->add(speech_voice_name(l, i - 1));
        break;
    }
    default: break;
    }
}
static void announce(bool withTitle) {
    Page& p = P[g_page]; Entry& e = p.e[g_sel];
    bool de = mod_lang() == LANG_DE;
    Str o; o.init();
    if (withTitle) o.addf("%s. ", de ? p.de : p.en);
    if (e.type == E_VOICE) o.addf(de ? "Stimme für %s" : "Voice for %s", mod_lang() == LANG_DE ? (de ? "Deutsch" : "German") : (de ? "Englisch" : "English"));
    else o.add(de ? e.de : e.en);
    if (e.type == E_TOGGLE || e.type == E_NUM || e.type == E_CHOICE || e.type == E_VOICE) { o.add(": "); entry_value(e, &o); }
    if (e.type == E_SUB) o.add(de ? ", Untermenü" : ", submenu");
    o.addf(de ? ". %d von %d" : ". %d of %d", g_sel + 1, p.n);
    speak(o.c(), true);
    o.free_();
    if (S.menuTones && e.sample >= 0) play((Sample)e.sample);
}
static void help() {
    Entry& e = P[g_page].e[g_sel];
    speak(mod_lang() == LANG_DE ? e.hde : e.hen, true);
}

static void tone_test() {
    Str o; o.init();
    speak(tr("Tontest. Jeder Ton wird mit Erklärung vorgespielt.", "Tone test. Every tone is played with an explanation."), true);
    for (int s = 0; s < SND_COUNT; s++) {
        // warten, bis die Sprache ruhig ist
        u64 t0 = now_ms();
        Sleep(250);
        while (speech_busy() && now_ms() - t0 < 8000) { speech_poll(); Sleep(30); }
        o.clear(); o.addf("%s. %s", sample_name((Sample)s), sample_desc((Sample)s));
        speak(o.c(), false);
        t0 = now_ms(); Sleep(250);
        while (speech_busy() && now_ms() - t0 < 10000) { speech_poll(); Sleep(30); }
        play((Sample)s);
        Sleep(700);
    }
    o.free_();
}

void open_url(const char* url) {
    WCHAR* w = utf8_to_w(url);
    ShellExecuteW(0, L"open", w, 0, 0, SW_SHOWNORMAL);
    mem_free(w);
    Str o; o.init();
    o.addf(tr("Öffne %s im Browser. Mit Alt und Tab kommst du zurück ins Spiel.", "Opening %s in the browser. Use Alt and Tab to come back to the game."), url);
    speak(o.c(), true);
    o.free_();
}

// ------------------------------------------------------------ Erststart-Fenster (Steam Input braucht ein Fenster im Vordergrund)
static LRESULT WINAPI setup_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_SYSCOMMAND && (w & 0xFFF0) == SC_KEYMENU) return 0;
    if (m == WM_CLOSE) return 0;
    return DefWindowProcW(h, m, w, l);
}
static void bring_front(HWND h) {
    HWND fg = GetForegroundWindow();
    DWORD fgT = fg ? GetWindowThreadProcessId(fg, 0) : 0, me = GetCurrentThreadId();
    if (fgT && fgT != me) AttachThreadInput(me, fgT, 1);
    ShowWindow(h, SW_SHOW); BringWindowToTop(h); SetForegroundWindow(h); SetActiveWindow(h); SetFocus(h);
    if (fgT && fgT != me) AttachThreadInput(me, fgT, 0);
    if (GetForegroundWindow() != h) {
        keybd_event(VK_MENU, 0, 0, 0x5A5A); keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0x5A5A);
        SetForegroundWindow(h);
    }
}
static void setup_window_create() {
    static bool reg;
    HINSTANCE inst = (HINSTANCE)g_self;
    if (!reg) {
        WNDCLASSEXW wc; memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc); wc.lpfnWndProc = setup_proc; wc.hInstance = inst;
        wc.lpszClassName = L"USF4AccessSetup"; wc.hCursor = LoadCursorW(0, (const WCHAR*)32512);
        RegisterClassExW(&wc);
        reg = true;
    }
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    g_setupWnd = CreateWindowExW(WS_EX_APPWINDOW, L"USF4AccessSetup", L"USF4Access - Einrichtung / Setup", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 sw / 4, sh / 4, sw / 2, sh / 2, 0, 0, inst, 0);
    if (g_setupWnd) { UpdateWindow(g_setupWnd); bring_front(g_setupWnd); }
    logf("Einrichtungsfenster %s.", g_setupWnd ? "erstellt" : "konnte nicht erstellt werden");
}
void setup_window_destroy() {
    if (g_setupWnd) { DestroyWindow(g_setupWnd); g_setupWnd = 0; logf("Einrichtungsfenster geschlossen."); }
}

// ------------------------------------------------------------ Hauptschleife
static bool pump() {
    MSG m;
    while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) { PostMessageW(0, WM_QUIT, m.wParam, 0); return false; }
        if ((m.message >= WM_KEYFIRST && m.message <= WM_KEYLAST) || (m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSELAST) || m.message == WM_INPUT) continue;
        TranslateMessage(&m); DispatchMessageW(&m);
    }
    return true;
}

static void change(int dir) {
    Entry& e = P[g_page].e[g_sel];
    switch (e.type) {
    case E_TOGGLE: *e.val = !*e.val; play(*e.val ? SND_TOGGLE_ON : SND_TOGGLE_OFF); break;
    case E_NUM: {
        int v = *e.val + dir * e.step;
        if (v < e.mn || v > e.mx) { play(SND_MENU_EDGE); return; }
        *e.val = v;
        if (e.val == &S.rate || e.val == &S.volume) speech_apply_settings();
        break;
    }
    case E_CHOICE: {
        int v = *e.val + dir; if (v < 0) v = e.nChoices - 1; if (v >= e.nChoices) v = 0; *e.val = v;
        if (e.val == &S.output) {
            speech_restart();
            Str o; o.init(); entry_value(e, &o); speak(o.c(), true); o.free_();
            return;
        }
        break;
    }
    case E_VOICE: {
        if (speech_output_running() == 2) { speak(tr("Die Stimme bestimmt der Screenreader.", "The screen reader sets the voice."), true); return; }
        int l = mod_lang(); int n = speech_voice_count(l);
        if (n == 0) { speak(tr("Keine Stimme für diese Sprache gefunden.", "No voice found for this language."), true); return; }
        int i = voice_index(l) + dir;
        if (i < 0) i = n; if (i > n) i = 0;
        char* dst = voice_setting(l);
        if (i == 0) dst[0] = 0;
        else { const char* nm = speech_voice_name(l, i - 1); int k = 0; for (; nm[k] && k < 159; k++) dst[k] = nm[k]; dst[k] = 0; }
        speech_apply_settings();
        break;
    }
    default: return;
    }
    Str o; o.init(); entry_value(e, &o); speak(o.c(), true); o.free_();
    if (S.menuTones && e.sample >= 0) play((Sample)e.sample);
}

void modmenu_run(bool firstStart) {
    if (g_open) return;
    // Das Mod-Menue haelt das Spiel an; online wuerde das zu Verzoegerung oder Verbindungsabbruch fuehren.
    if (!firstStart && battle_online()) {
        speak(tr("Mod-Menü im Online-Modus gesperrt. Bitte außerhalb des Mehrspielerkampfs öffnen.",
                 "Mod menu is locked in online mode. Please open it outside of online play."), true);
        logf("Mod-Menue: online gesperrt.");
        return;
    }
    build();
    g_open = true;
    g_blockGamePad = true;
    Settings snapshot; memcpy(&snapshot, &S, sizeof(S));
    if (firstStart) setup_window_create();
    logf("Mod-Menue geoeffnet%s.", firstStart ? " (Erststart)" : "");
    g_page = 0; g_sel = 0; g_depth = 0;
    input_wait_release();
    Str o; o.init();
    if (firstStart) {
        o.addf(tr("%s Version %s. Einrichtung vor dem Spielstart. Pfeiltasten oder Steuerkreuz wählen, Eingabe oder A ändert, F1 oder Y erklärt, Speichern startet das Spiel. ",
                  "%s version %s. Setup before the game starts. Arrow keys or D-pad to choose, Enter or A to change, F1 or Y explains, Save starts the game. "), MOD_NAME, MOD_VERSION);
        if (S.menuVersion > 0 && S.menuVersion < MENU_VERSION) o.add(tr("Das Menü hat neue Einträge. ", "The menu has new entries. "));
    } else o.add(tr("Mod-Menü, das Spiel ist angehalten. ", "Mod menu, the game is paused. "));
    speak(o.c(), true);
    o.free_();
    // Erste Ansage nach der Begruessung
    announce(false);

    bool done = false, save = false;
    u64 lastStick = 0; int stickDir = 0;
    while (!done) {
        if (!pump()) { done = true; save = false; break; }
        if (g_shutdown) break;
        if (firstStart && g_setupWnd && GetForegroundWindow() != g_setupWnd) {
            static u64 lastFront; if (now_ms() - lastFront > 1500) { bring_front(g_setupWnd); lastFront = now_ms(); }
        }
        input_update();
        speech_poll();
        WORD pr = pad_pressed();
        // Stick als Steuerkreuz mit Wiederholung
        int sd = pad_ly() > 0.5f ? 1 : (pad_ly() < -0.5f ? 2 : (pad_lx() < -0.5f ? 3 : (pad_lx() > 0.5f ? 4 : 0)));
        bool sUp = false, sDown = false, sLeft = false, sRight = false;
        u64 t = now_ms();
        if (sd && (sd != stickDir || t - lastStick > 350)) {
            sUp = sd == 1; sDown = sd == 2; sLeft = sd == 3; sRight = sd == 4; lastStick = t;
        }
        stickDir = sd;
        bool up = key_pressed(VK_UP) || (pr & PB_UP) || sUp;
        bool down = key_pressed(VK_DOWN) || (pr & PB_DOWN) || sDown;
        bool left = key_pressed(VK_LEFT) || (pr & PB_LEFT) || sLeft;
        bool right = key_pressed(VK_RIGHT) || (pr & PB_RIGHT) || sRight;
        bool enter = key_pressed(VK_RETURN) || key_pressed(VK_SPACE) || (pr & PB_A);
        bool backk = key_pressed(VK_BACK) || key_pressed(VK_ESCAPE) || (pr & PB_B);
        bool hlp = key_pressed(VK_F1) || (pr & PB_Y);
        bool saveKey = key_pressed(VK_F1 + 10) || (pr & PB_START) || (S.padMenuButton == 2 && (pr & PB_BACK));
        if (S.ctrlStops && key_pressed(VK_CONTROL)) speech_silence();
        if (key_pressed(VK_HOME)) { g_sel = 0; announce(false); }
        if (key_pressed(VK_END)) { g_sel = P[g_page].n - 1; announce(false); }
        if (up) { if (g_sel > 0) { g_sel--; play(SND_CLICK); } else play(SND_MENU_EDGE); announce(false); }
        if (down) { if (g_sel < P[g_page].n - 1) { g_sel++; play(SND_CLICK); } else play(SND_MENU_EDGE); announce(false); }
        if (left) change(-1);
        if (right) change(1);
        if (hlp) help();
        if (saveKey) { done = true; save = true; break; }
        if (backk) {
            if (g_depth > 0) { g_depth--; g_page = g_stackPage[g_depth]; g_sel = g_stackSel[g_depth]; announce(true); }
            else if (firstStart) { speak(tr("Zum Starten Speichern wählen oder F11 drücken.", "Choose Save or press F11 to start."), true); }
            else { done = true; save = false; break; }
        }
        if (enter) {
            Entry& e = P[g_page].e[g_sel];
            switch (e.type) {
            case E_SUB:
                if (g_depth < 7) { g_stackPage[g_depth] = g_page; g_stackSel[g_depth] = g_sel; g_depth++; g_page = e.sub; g_sel = 0; announce(true); }
                break;
            case E_BACK:
                if (g_depth > 0) { g_depth--; g_page = g_stackPage[g_depth]; g_sel = g_stackSel[g_depth]; announce(true); }
                break;
            case E_TOGGLE: case E_CHOICE: case E_VOICE: change(1); break;
            case E_NUM: change(1); break;
            case E_ACTION:
                if (e.act == A_SAVE) { done = true; save = true; }
                else if (e.act == A_DISCARD) { done = true; save = false; }
                else if (e.act == A_DONATE) open_url("https://buymeacoffee.com/blindretrogamer/");
                else if (e.act == A_GRYBYX) open_url("https://github.com/grybyx/");
                else if (e.act == A_TONETEST) tone_test();
                break;
            default: break;
            }
        }
        Sleep(15);
    }
    if (save) {
        S.firstStartDone = 1;
        S.menuVersion = MENU_VERSION;
        settings_save();
        speech_apply_settings();
        speak(firstStart ? tr("Gespeichert. Das Spiel startet.", "Saved. The game starts.") : tr("Gespeichert. Weiter im Spiel.", "Saved. Back to the game."), true);
        logf("Mod-Menue: gespeichert.");
    } else {
        memcpy(&S, &snapshot, sizeof(S));
        speech_apply_settings();
        if (firstStart) { S.firstStartDone = 1; S.menuVersion = MENU_VERSION; settings_save(); }
        speak(tr("Verworfen.", "Discarded."), true);
        logf("Mod-Menue: verworfen.");
    }
    if (speech_output_mismatch()) speech_restart();
    input_wait_release();
    g_blockGamePad = false;
    g_open = false;
}
