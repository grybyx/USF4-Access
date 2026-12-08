// Kampf: Werte der Kaempfer direkt aus dem Speicher (Adressen nach sf4e, MIT-Lizenz, fuer SSFIV.exe 0x5536698C).
// Battle::System ist ein statisches Objekt; Einheiten bei +0x5c, Figureneinheit = Einheit 0,
// Kaempfer bei Einheit+8 und +0xc. Kampfablauf (BattleFlow) als statische Variable.
#include "mod.h"

const char* chara_name_by_id(int id);

static const uptr RVA_SYSTEM = 0x6a7d70;
static const uptr RVA_FLOW = 0x664994;
static const uptr RVA_FLOW_FRAME = 0x6a9264;

enum { BF_READY = 1, BF_FIGHT = 2, BF_FINISH = 3, BF_ROUND_RESULT = 4, BF_MATCH_RESULT = 5, BF_DRAW_RESULT = 6,
       BF_BTL_START = 10, BF_MATCH_START = 12, BF_ROUND_START = 14, BF_IDLE = 16 };

struct Fighter {
    uptr a;
    float x, y;
    float hp, hpMax;
    float sc, scMax;      // Super-Leiste
    float rv, rvMax;      // Revenge (Ultra-Leiste)
    int id;
};

static bool exe_ptr(uptr p) {
    uptr nt = g_exeBase + rdd(g_exeBase + 0x3c);
    return p >= g_exeBase + 0x1000 && p < g_exeBase + rdd(nt + 0x50);
}
static float fixedp(u32 v) { return (float)(i32)(short)(v >> 16) + (float)(v & 0xffff) / 65536.0f; }
static u32 flow() { return rdd(g_exeBase + RVA_FLOW); }
static uptr actor(int i) {
    uptr unit = rdd(g_exeBase + RVA_SYSTEM + 0x5c);
    if (!unit || !exe_ptr(rdd(unit))) return 0;
    uptr a = rdd(unit + 8 + i * 4);
    if (!a || !exe_ptr(rdd(a))) return 0;
    return a;
}
static bool read_fighter(int i, Fighter* f) {
    memset(f, 0, sizeof(*f));
    f->a = actor(i);
    if (!f->a) return false;
    f->x = rdf(f->a + 0x70); f->y = rdf(f->a + 0x74);
    f->hp = fixedp(rdd(f->a + 0x6c20)); f->hpMax = fixedp(rdd(f->a + 0x6c24));
    f->sc = fixedp(rdd(f->a + 0x6c38)); f->scMax = fixedp(rdd(f->a + 0x6c3c));
    f->rv = fixedp(rdd(f->a + 0x6c4c)); f->rvMax = fixedp(rdd(f->a + 0x6c50));
    f->id = (int)rdd(f->a + 0x2ac);
    if (f->hpMax <= 0 || f->hpMax > 100000 || f->x != f->x) return false;
    return true;
}
static float frac(float v, float m) { return m > 0 ? clampf(v / m, 0, 1) : 0; }

// ------------------------------------------------------------ Online-Erkennung
// Battle::System+0x98 = Request*, Request+0x5bc = isOnlineBattle (sf4e: SetIsOnlineBattle, RVA 0x284620).
static bool g_netMenu, g_onlineSeen;
static bool online_battle_now() {
    uptr req = rdd(g_exeBase + RVA_SYSTEM + 0x98);
    if (!req || !exe_ptr(rdd(req))) return false;
    return rdd(req + 0x5bc) != 0;
}
void battle_set_netmenu(bool on) {
    if (on != g_netMenu || (!on && g_onlineSeen)) logf("Online: Netzwerkmodus-Auswahl %s.", on ? "ja" : "nein");
    g_netMenu = on;
    if (!on) g_onlineSeen = false;
}
bool battle_online() {
    if (!g_onlineSeen && online_battle_now()) { g_onlineSeen = true; logf("Online: Online-Kampf erkannt."); plog("kampf", "Online-Kampf erkannt"); }
    return g_netMenu || g_onlineSeen;
}

// ------------------------------------------------------------ Zustand
static bool g_inBattle, g_fight;
static u32 g_lastFlow = 0xffffffff;
static u64 g_fightAt, g_lastTone, g_frameChangedAt;
static u32 g_lastFrame;
static float g_startDist, g_groundY = 1e9f;
static int g_me = -1;          // Index des eigenen Kaempfers, -1 unbekannt
static int g_score[2];
static float g_prevX[2];
static u64 g_prevXAt, g_sideAt;
static int g_side;             // -1 Gegner links, 1 rechts
static bool g_lowSaid, g_weakSaid, g_superSaid, g_ultraSaid, g_resultSaid;
static float g_lastHp[2];
static int g_round;

static int me() {
    if (S.playerSide == 1) return 0;
    if (S.playerSide == 2) return 1;
    return g_me >= 0 ? g_me : 0;
}
bool battle_fighting() { return g_fight; }
bool battle_active() { return g_inBattle; }

static void speak_mod(const char* t) { speak(t, false); }

static void round_reset() {
    g_lowSaid = g_weakSaid = g_resultSaid = false;
    g_side = 0;
    g_startDist = 0;
}

// Wer ist der Spieler? Der Kaempfer, der sich mit dem eigenen Stick bewegt.
static void learn_side(Fighter* f) {
    if (S.playerSide != 0 || g_me >= 0) return;
    u64 t = now_ms();
    if (t - g_prevXAt < 120) return;
    float lx = pad_raw_lx();
    int dir = lx > 0.6f ? 1 : (lx < -0.6f ? -1 : 0);
    if (key_down(VK_LEFT)) dir = -1; else if (key_down(VK_RIGHT)) dir = 1;
    if (g_prevXAt && dir) {
        for (int i = 0; i < 2; i++) {
            float dx = f[i].x - g_prevX[i];
            if (dx * dir > 0.01f) g_score[i]++;
            else if (dx * dir < -0.01f) g_score[i]--;
        }
        if (g_score[0] - g_score[1] >= 5 || g_score[1] - g_score[0] >= 5) {
            g_me = g_score[0] > g_score[1] ? 0 : 1;
            logf("Kampf: eigener Kaempfer erkannt: Spieler %d (Punkte %d/%d).", g_me + 1, g_score[0], g_score[1]);
            plog("kampf", "Eigener Kaempfer: Spieler %d", g_me + 1);
        }
    }
    g_prevX[0] = f[0].x; g_prevX[1] = f[1].x; g_prevXAt = t;
}

static void on_flow_change(u32 from, u32 to, Fighter* f, bool ok) {
    plog("kampf", "Ablauf %u -> %u", from, to);
    if (to == BF_MATCH_START || to == BF_BTL_START) {
        if (S.playerSide == 0) { g_me = -1; g_score[0] = g_score[1] = 0; g_prevXAt = 0; }
        g_round = 0;
    }
    if (to == BF_ROUND_START || to == BF_READY) round_reset();
    if (to == BF_FIGHT && from != BF_FIGHT) {
        g_round++;
        g_fight = true; g_fightAt = now_ms();
        if (S.fightStartTone) play(SND_FIGHT, 0);
        if (ok) {
            float d = fabsf_(f[0].x - f[1].x);
            g_startDist = d > 0.2f ? d : 2.0f;
            g_side = f[1 - me()].x >= f[me()].x ? 1 : -1;
            plog("kampf", "Runde %d beginnt (online %d): P1 x %.2f y %.2f id %d LP %.0f/%.0f, P2 x %.2f y %.2f id %d LP %.0f/%.0f",
                 g_round, online_battle_now() ? 1 : 0, f[0].x, f[0].y, f[0].id, f[0].hp, f[0].hpMax, f[1].x, f[1].y, f[1].id, f[1].hp, f[1].hpMax);
        }
    }
    if (from == BF_FIGHT && to != BF_FIGHT) g_fight = false;
    if ((to == BF_ROUND_RESULT || to == BF_MATCH_RESULT || to == BF_DRAW_RESULT || to == BF_FINISH) && ok && !g_resultSaid && S.roundInfo) {
        if (to == BF_FINISH) return;   // erst beim Ergebnis entscheiden (Werte stehen dann fest)
        g_resultSaid = true;
        int m = me();
        float mine = frac(f[m].hp, f[m].hpMax), opp = frac(f[1 - m].hp, f[1 - m].hpMax);
        plog("kampf", "Ergebnis: eigene Energie %.3f, Gegner %.3f, Ablauf %u", mine, opp, to);
        if (to == BF_DRAW_RESULT || mine == opp) { speak_mod(tr("Unentschieden.", "Draw.")); return; }
        bool won = mine > opp;
        play(won ? SND_ROUND_WON : SND_ROUND_LOST, 0);
        Str s; s.init();
        s.add(won ? tr("Runde gewonnen", "Round won") : tr("Runde verloren", "Round lost"));
        if (won && mine >= 0.999f) s.add(tr(", perfekt", ", perfect"));
        if (to == BF_MATCH_RESULT) s.add(won ? tr(". Kampf gewonnen.", ". Match won.") : tr(". Kampf verloren.", ". Match lost."));
        else s.add(".");
        speak_mod(s.c());
        s.free_();
    }
}

void battle_init() {
    logf("Kampf: Ablauf-Variable %p, System %p.", (void*)(g_exeBase + RVA_FLOW), (void*)(g_exeBase + RVA_SYSTEM));
}

void battle_tick() {
    u32 fl = flow();
    Fighter f[2];
    bool ok = read_fighter(0, &f[0]) && read_fighter(1, &f[1]);
    g_inBattle = ok && fl <= BF_IDLE;
    if (fl != g_lastFlow) {
        u32 from = g_lastFlow; g_lastFlow = fl;
        on_flow_change(from, fl, f, ok);
    }
    if (!ok) { g_fight = false; return; }
    if (!g_fight) return;

    u64 t = now_ms();
    // Pause erkennen: Der Bildzaehler des Kampfablaufs steht still
    u32 frame = rdd(g_exeBase + RVA_FLOW_FRAME);
    if (frame != g_lastFrame) { g_lastFrame = frame; g_frameChangedAt = t; }
    bool paused = t - g_frameChangedAt > 250;
    if (paused) return;

    learn_side(f);
    int m = me(), o = 1 - m;
    Fighter& mine = f[m];
    Fighter& opp = f[o];
    if (opp.y < g_groundY) g_groundY = opp.y;
    if (mine.y < g_groundY) g_groundY = mine.y;
    float dx = opp.x - mine.x;
    float dist = fabsf_(dx);

    // Seitenwechsel
    // Hysterese 0,3 und mindestens 350 ms zwischen zwei Wechseln (kein Bimmeln bei Ueberkreuzungen)
    int side = dx > 0.3f ? 1 : (dx < -0.3f ? -1 : g_side);
    if (side != g_side && g_side != 0 && t - g_sideAt < 350) side = g_side;
    if (side != g_side && g_side != 0 && t - g_fightAt > 500) {
        g_sideAt = t;
        if (S.sideSwitch >= 1) play(SND_SIDE_BELL, side > 0 ? 1.0f : -1.0f);
        if (S.sideSwitch == 2) speak(side > 0 ? tr("Gegner rechts", "Opponent right") : tr("Gegner links", "Opponent left"), true);
        plog("kampf", "Seitenwechsel: Gegner jetzt %s (dx %.2f)", side > 0 ? "rechts" : "links", dx);
    }
    g_side = side;

    // Peilton
    if (S.oppTone && !speech_busy()) {
        float rel = g_startDist > 0 ? dist / g_startDist : 1;
        int interval = (int)(60 + 300 * clampf(rel, 0, 1.5f));
        if (interval > 1000) interval = 1000;
        if (t - g_lastTone >= (u64)interval) {
            g_lastTone = t;
            float pan = dx >= 0 ? 1 : -1;
            float mag = clampf(dist / 1.2f, 0.45f, 1.0f);
            pan *= mag;
            float k = 0.65f + 1.05f * frac(opp.hp, opp.hpMax);
            bool air = opp.y - g_groundY > 0.35f;
            play_ex(air ? SND_OPP_AIR : SND_OPP, pan, k, S.oppToneVol / 100.0f);
        }
    }

    // Energie
    float mf = frac(mine.hp, mine.hpMax), of = frac(opp.hp, opp.hpMax);
    if (S.lowHealth && !g_lowSaid && mf > 0 && mf < 0.25f) {
        g_lowSaid = true; play(SND_LOW_HEALTH, 0); speak(tr("Wenig Energie", "Low health"), false);
    }
    if (S.oppWeak && !g_weakSaid && of > 0 && of < 0.25f) {
        g_weakSaid = true; play(SND_OPP_WEAK, dx >= 0 ? 0.8f : -0.8f); speak(tr("Gegner geschwächt", "Opponent weak"), false);
    }
    // Leisten
    if (S.meterInfo) {
        bool sup = mine.scMax > 0 && mine.sc >= mine.scMax;
        bool ult = mine.rvMax > 0 && mine.rv >= mine.rvMax * 0.5f;
        if (sup && !g_superSaid) { play(SND_METER, 0); speak(tr("Super bereit", "Super ready"), false); }
        if (ult && !g_ultraSaid) { play(SND_METER, 0); speak(tr("Ultra bereit", "Ultra ready"), false); }
        g_superSaid = sup; g_ultraSaid = ult;
    }
    // Rohdaten fuer die Kalibrierung (Energieaenderungen)
    for (int i = 0; i < 2; i++) {
        if (f[i].hp != g_lastHp[i]) {
            if (S.verbose) plog("kampf", "P%d Energie %.1f/%.1f x %.2f y %.2f, P%d x %.2f y %.2f",
                                i + 1, f[i].hp, f[i].hpMax, f[i].x, f[i].y, 2 - i, f[1 - i].x, f[1 - i].y);
            g_lastHp[i] = f[i].hp;
        }
    }
}

static void add_meters(Str* s, Fighter& f) {
    if (f.scMax > 0) {
        int bars = (int)(f.sc / (f.scMax / 4.0f) + 0.001f);
        s->addf(tr(", Super %d von 4", ", super %d of 4"), bars);
    }
    if (f.rvMax > 0) s->addf(tr(", Ultra %d Prozent", ", ultra %d percent"), (int)(frac(f.rv, f.rvMax) * 100 + 0.5f));
}

void battle_status() {
    Fighter f[2];
    if (!(read_fighter(0, &f[0]) && read_fighter(1, &f[1])) || !g_inBattle) {
        speak(tr("Gerade kein Kampf.", "No fight right now."), true);
        return;
    }
    int m = me(), o = 1 - m;
    Str s; s.init();
    const char* nm = chara_name_by_id(f[m].id);
    const char* no = chara_name_by_id(f[o].id);
    s.addf(tr("Du%s%s: %d Prozent", "You%s%s: %d percent"), nm ? ", " : "", nm ? nm : "", (int)(frac(f[m].hp, f[m].hpMax) * 100 + 0.5f));
    add_meters(&s, f[m]);
    s.addf(tr(". Gegner%s%s: %d Prozent", ". Opponent%s%s: %d percent"), no ? ", " : "", no ? no : "", (int)(frac(f[o].hp, f[o].hpMax) * 100 + 0.5f));
    float dx = f[o].x - f[m].x;
    char d[32]; float ad = fabsf_(dx);
    int whole = (int)ad, dec = (int)((ad - whole) * 10 + 0.5f); if (dec == 10) { whole++; dec = 0; }
    fmt(d, sizeof(d), "%d,%d", whole, dec);
    s.addf(tr(", %s, Abstand %s", ", %s, distance %s"), dx >= 0 ? tr("rechts", "right") : tr("links", "left"), d);
    uptr gm = rdd(g_exeBase + RVA_SYSTEM + 0x94);
    if (gm) {
        float tm = fixedp(rdd(gm + 0x458));
        if (tm > 0 && tm < 10000) s.addf(tr(". Zeit %d", ". Time %d"), (int)(tm > 99.5f ? tm / 60.0f : tm));
    }
    if (S.playerSide == 0 && g_me < 0) s.add(tr(". Deine Seite ist noch nicht erkannt, bewege dich kurz.", ". Your side is not detected yet, move briefly."));
    s.add(".");
    speak(s.c(), true);
    plog("kampf", "Status: %s (Ablauf %u, P1 id %d P2 id %d)", s.c(), flow(), f[0].id, f[1].id);
    s.free_();
}

void battle_mark(Str* o) {
    Fighter f[2];
    bool ok0 = read_fighter(0, &f[0]), ok1 = read_fighter(1, &f[1]);
    o->addf("Kampf: Ablauf %u, im Kampf %d, Kampf laeuft %d, ich P%d (Punkte %d/%d), Boden %.2f",
            flow(), g_inBattle, g_fight, me() + 1, g_score[0], g_score[1], g_groundY);
    for (int i = 0; i < 2; i++) {
        if (!(i ? ok1 : ok0)) { o->addf("; P%d nicht lesbar", i + 1); continue; }
        o->addf("; P%d %p id %d x %.2f y %.2f LP %.1f/%.1f Super %.1f/%.1f Revenge %.1f/%.1f Seite %u",
                i + 1, (void*)f[i].a, f[i].id, f[i].x, f[i].y, f[i].hp, f[i].hpMax, f[i].sc, f[i].scMax, f[i].rv, f[i].rvMax,
                rdd(f[i].a + 0x6e6c));
    }
}
