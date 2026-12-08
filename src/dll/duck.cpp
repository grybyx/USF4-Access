// Ducking: nur das Spiel wird leiser (Core-Audio-Sitzungen mit der Prozess-ID des Spiels, alle Ausgabegeraete).
#include "mod.h"

static const GUID CLSID_MMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
static const GUID IID_IMMDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const GUID IID_IAudioSessionManager2 = {0x77AA99A0, 0x1BD6, 0x484F, {0x8B, 0xC7, 0x2C, 0x65, 0x4C, 0x9A, 0x9B, 0x6F}};
static const GUID IID_IAudioSessionControl2 = {0xbfb7ff88, 0x7239, 0x4fc9, {0x8f, 0xa2, 0x07, 0xc9, 0x50, 0xbe, 0x9c, 0x6d}};
static const GUID IID_ISimpleAudioVolume = {0x87CE5498, 0x68D6, 0x44E5, {0x92, 0x15, 0x6D, 0xA4, 0x7E, 0xF8, 0x83, 0xD8}};

typedef HRESULT(WINAPI* QI_t)(void*, const GUID*, void**);
typedef DWORD(WINAPI* Rel_t)(void*);
static void** VT(void* o) { return *(void***)o; }
static void rel(void* o) { if (o) ((Rel_t)VT(o)[2])(o); }

static volatile bool g_wantDuck;
static volatile u64 g_pulseUntil;
static volatile bool g_restoreReq;
static volatile bool g_threadRunning;
static bool g_started;

// Ursprungslautstaerke bei Absturz waehrend des Duckings wiederherstellen
static void crash_file(WCHAR* p) { wcopy(p, g_modDir, 600); wcat(p, L"ducking_aktiv.tmp", 600); }

// Ruft fn fuer jede ISimpleAudioVolume der eigenen Prozess-ID auf; Rueckgabe: Anzahl
template <class F> static int for_each_session(F fn) {
    void* en = 0; int count = 0;
    if (CoCreateInstance(CLSID_MMDeviceEnumerator, 0, 1 | 4, IID_IMMDeviceEnumerator, &en) < 0 || !en) return 0;
    void* coll = 0;
    typedef HRESULT(WINAPI * Enum_t)(void*, int, DWORD, void**);
    if (((Enum_t)VT(en)[3])(en, 0 /*eRender*/, 1 /*ACTIVE*/, &coll) >= 0 && coll) {
        UINT n = 0;
        typedef HRESULT(WINAPI * Cnt_t)(void*, UINT*);
        typedef HRESULT(WINAPI * Item_t)(void*, UINT, void**);
        ((Cnt_t)VT(coll)[3])(coll, &n);
        for (UINT i = 0; i < n && i < 32; i++) {
            void* dev = 0;
            if (((Item_t)VT(coll)[4])(coll, i, &dev) < 0 || !dev) continue;
            void* mgr = 0;
            typedef HRESULT(WINAPI * Act_t)(void*, const GUID*, DWORD, void*, void**);
            if (((Act_t)VT(dev)[3])(dev, &IID_IAudioSessionManager2, 1 | 4, 0, &mgr) >= 0 && mgr) {
                void* sen = 0;
                typedef HRESULT(WINAPI * GSE_t)(void*, void**);
                if (((GSE_t)VT(mgr)[5])(mgr, &sen) >= 0 && sen) {
                    int sn = 0;
                    typedef HRESULT(WINAPI * SCnt_t)(void*, int*);
                    typedef HRESULT(WINAPI * SGet_t)(void*, int, void**);
                    ((SCnt_t)VT(sen)[3])(sen, &sn);
                    for (int k = 0; k < sn && k < 256; k++) {
                        void* ctl = 0;
                        if (((SGet_t)VT(sen)[4])(sen, k, &ctl) < 0 || !ctl) continue;
                        void* ctl2 = 0;
                        if (((QI_t)VT(ctl)[0])(ctl, &IID_IAudioSessionControl2, &ctl2) >= 0 && ctl2) {
                            DWORD pid = 0;
                            typedef HRESULT(WINAPI * Pid_t)(void*, DWORD*);
                            ((Pid_t)VT(ctl2)[14])(ctl2, &pid);
                            if (pid == GetCurrentProcessId()) {
                                void* vol = 0;
                                if (((QI_t)VT(ctl)[0])(ctl, &IID_ISimpleAudioVolume, &vol) >= 0 && vol) {
                                    fn(vol); count++;
                                    rel(vol);
                                }
                            }
                            rel(ctl2);
                        }
                        rel(ctl);
                    }
                    rel(sen);
                }
                rel(mgr);
            }
            rel(dev);
        }
        rel(coll);
    }
    rel(en);
    return count;
}
typedef HRESULT(WINAPI* SetVol_t)(void*, float, const GUID*);
typedef HRESULT(WINAPI* GetVol_t)(void*, float*);

static DWORD WINAPI duck_thread(void*) {
    CoInitializeEx(0, 0);
    g_threadRunning = true;
    float orig = -1;       // Lautstaerke vor dem Ducking
    float applied = 1;     // angewandter Faktor
    // Reste eines Absturzes
    {
        WCHAR p[600]; crash_file(p);
        HANDLE h = CreateFileW(p, GENERIC_READ, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        if (h != INVALID_HANDLE_VALUE) {
            char b[32] = {0}; DWORD r = 0; ReadFile(h, b, 31, &r, 0); CloseHandle(h);
            int pm = str_to_int(b, -1);
            if (pm > 0 && pm <= 1000) {
                float v = pm / 1000.0f;
                // warten, bis das Spiel eine Audiositzung hat (hoechstens 60 s)
                for (int i = 0; i < 600; i++) {
                    int n = for_each_session([&](void* vol) { ((SetVol_t)VT(vol)[3])(vol, v, 0); });
                    if (n) { logf("Ducking: Lautstaerke nach Absturz wiederhergestellt (%d Promille).", pm); break; }
                    Sleep(100);
                }
            }
            DeleteFileW(p);
        }
    }
    u64 lastLog = 0;
    for (;;) {
        bool want = (g_wantDuck || now_ms() < g_pulseUntil) && !g_restoreReq;
        float target = want ? S.duckLevel / 100.0f : 1.0f;
        if (target != applied) {
            if (applied == 1.0f && orig < 0) {
                // Ausgangslautstaerke merken
                float cur = -1;
                for_each_session([&](void* vol) { float f = 1; if (((GetVol_t)VT(vol)[4])(vol, &f) >= 0 && cur < 0) cur = f; });
                orig = cur > 0 ? cur : 1.0f;
                WCHAR p[600]; crash_file(p);
                HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
                if (h != INVALID_HANDLE_VALUE) { char b[16]; int n = fmt(b, 16, "%d", (int)(orig * 1000)); DWORD w; WriteFile(h, b, n, &w, 0); CloseHandle(h); }
            }
            // sanft: runter in etwa 100 ms, hoch in etwa 400 ms
            float step = target < applied ? 0.08f : 0.025f;
            if (applied < target) { applied += step; if (applied > target) applied = target; }
            else { applied -= step; if (applied < target) applied = target; }
            float v = orig * applied;
            int n = for_each_session([&](void* vol) { ((SetVol_t)VT(vol)[3])(vol, v, 0); });
            if (S.verbose && now_ms() - lastLog > 3000) { logf("Ducking: Faktor %.2f auf %d Sitzungen.", (double)applied, n); lastLog = now_ms(); }
            if (applied == 1.0f) {
                orig = -1;
                WCHAR p[600]; crash_file(p); DeleteFileW(p);
                if (g_restoreReq) g_restoreReq = false;
            }
        } else if (g_restoreReq && applied == 1.0f) g_restoreReq = false;
        Sleep(20);
    }
    return 0;
}

void duck_init() {
    if (g_started) return;
    g_started = true;
    CreateThread(0, 0, duck_thread, 0, 0, 0);
}
void duck_set(bool speaking) { g_wantDuck = speaking; }
void duck_pulse(int ms) { u64 t = now_ms() + (u64)(ms > 0 ? ms : 50); if (t > g_pulseUntil) g_pulseUntil = t; }
void duck_restore_all() {
    if (!g_threadRunning) return;
    g_wantDuck = false; g_pulseUntil = 0; g_restoreReq = true;
    for (int i = 0; i < 40 && g_restoreReq; i++) Sleep(20);
}
