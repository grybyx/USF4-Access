// Eingabe: Tastatur per Abfrage (funktioniert auch mit JAWS), XInput selbst geladen.
#include "mod.h"

volatile WORD g_padMask;
volatile bool g_blockGamePad;

static const int KEYS[] = {
    VK_BACK, VK_TAB, VK_RETURN, VK_SHIFT, VK_CONTROL, VK_MENU, VK_ESCAPE, VK_SPACE, VK_PRIOR, VK_NEXT, VK_END, VK_HOME,
    VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN, VK_LWIN, VK_RWIN,
    0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x7B,
};
static const int NKEYS = sizeof(KEYS) / sizeof(KEYS[0]);
static u8 g_cur[256], g_prev[256];
static WORD g_pad, g_padPrev;
static float g_lx, g_ly, g_rawLx;
static bool g_padConn;
static u64 g_lastPadLog;

void input_init() {
    memset(g_cur, 0, sizeof(g_cur)); memset(g_prev, 0, sizeof(g_prev));
}

static float axis(short v) {
    float f = v / 32767.0f;
    if (f > 1) f = 1;
    if (f < -1) f = -1;
    if (fabsf_(f) < 0.3f) f = 0;
    return f;
}

void input_update() {
    memcpy(g_prev, g_cur, sizeof(g_cur));
    for (int i = 0; i < NKEYS; i++) g_cur[KEYS[i]] = (GetAsyncKeyState(KEYS[i]) & 0x8000) ? 1 : 0;
    g_padPrev = g_pad;
    WORD b = 0; bool conn = false; float lx = 0, ly = 0, rlx = 0;
    for (DWORD i = 0; i < 4; i++) {
        XINPUT_STATE st; memset(&st, 0, sizeof(st));
        if (real_xinput_get_state(i, &st) == 0) {
            if (!conn || (lx == 0 && ly == 0)) { lx = axis(st.Gamepad.sThumbLX); ly = axis(st.Gamepad.sThumbLY); }
            float r = st.Gamepad.sThumbLX / 32767.0f;
            if (st.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) r = -1;
            if (st.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) r = 1;
            if (fabsf_(r) > fabsf_(rlx)) rlx = r;
            conn = true;
            b |= st.Gamepad.wButtons;
        }
    }
    if (conn != g_padConn) {
        u64 t = now_ms();
        if (t - g_lastPadLog > 2000) { logf("Controller %s.", conn ? "verbunden" : "nicht gefunden"); g_lastPadLog = t; }
        if (conn) for (DWORD i = 0; i < 4; i++) { XINPUT_STATE s2; memset(&s2, 0, sizeof(s2)); if (real_xinput_get_state(i, &s2) == 0) logf("XInput-Platz %u verbunden.", (unsigned)(i + 1)); }
    }
    g_pad = b; g_padConn = conn; g_lx = lx; g_ly = ly; g_rawLx = rlx;
}
bool key_down(int vk) { return g_cur[vk & 0xff] != 0; }
bool key_pressed(int vk) { return g_cur[vk & 0xff] && !g_prev[vk & 0xff]; }
bool key_released(int vk) { return !g_cur[vk & 0xff] && g_prev[vk & 0xff]; }
bool shift_down() { return g_cur[VK_SHIFT] != 0; }
bool ctrl_down() { return g_cur[VK_CONTROL] != 0; }
bool alt_down() { return g_cur[VK_MENU] != 0; }
WORD pad_buttons() { return g_pad; }
WORD pad_pressed() { return g_pad & ~g_padPrev; }
WORD pad_released() { return ~g_pad & g_padPrev; }
float pad_ly() { return g_ly; }
float pad_lx() { return g_lx; }
float pad_raw_lx() { return g_rawLx; }
bool pad_connected() { return g_padConn; }

void input_wait_release() {
    // warten, bis keine Taste und kein Knopf mehr gedrueckt ist (hoechstens 3 s)
    u64 t0 = now_ms();
    while (now_ms() - t0 < 3000) {
        input_update();
        bool any = g_pad != 0 || fabsf_(g_lx) > 0 || fabsf_(g_ly) > 0;
        for (int i = 0; i < NKEYS && !any; i++) if (g_cur[KEYS[i]]) any = true;
        if (!any) break;
        MSG m;
        while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) {
            if ((m.message >= WM_KEYFIRST && m.message <= WM_KEYLAST) || (m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSELAST) || m.message == WM_INPUT) continue;
            if (m.message == WM_QUIT) { PostMessageW(0, WM_QUIT, m.wParam, 0); return; }
            TranslateMessage(&m); DispatchMessageW(&m);
        }
        Sleep(15);
    }
    input_update();
    g_prev[0] = 0;
    memcpy(g_prev, g_cur, sizeof(g_cur));
    g_padPrev = g_pad;
}
