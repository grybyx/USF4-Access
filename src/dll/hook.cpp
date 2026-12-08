// Einfache Inline-Hooks fuer 32 Bit: Die ersten Bytes werden nur ersetzt, wenn sie genau den erwarteten
// Befehlen entsprechen (ganze Befehle, keine relativen Spruenge). Der Trampolin fuehrt sie aus und springt zurueck.
#include "mod.h"

void* hook_install(uptr addr, const u8* expect, int len, void* repl, const char* name) {
    if (len < 5 || len > 16) { logf("Hook %s: ungueltige Laenge %d.", name, len); return 0; }
    u8 cur[16];
    if (!rd(cur, addr, len)) { logf("Hook %s: Adresse %p nicht lesbar.", name, (void*)addr); return 0; }
    if (memcmp(cur, expect, len) != 0) {
        char hex[64]; int k = 0;
        for (int i = 0; i < len && k < 60; i++) k += fmt(hex + k, 64 - k, "%02x", cur[i]);
        logf("Hook %s: unerwartete Bytes an %p (%s) - nicht gesetzt.", name, (void*)addr, hex);
        return 0;
    }
    u8* tr = (u8*)VirtualAlloc(0, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tr) { logf("Hook %s: kein Speicher fuer Trampolin.", name); return 0; }
    memcpy(tr, cur, len);
    tr[len] = 0xE9;
    *(i32*)(tr + len + 1) = (i32)((addr + len) - ((uptr)tr + len + 5));
    DWORD op;
    if (!VirtualProtect((void*)addr, len, PAGE_EXECUTE_READWRITE, &op)) { logf("Hook %s: VirtualProtect fehlgeschlagen.", name); return 0; }
    u8 patch[16];
    patch[0] = 0xE9;
    *(i32*)(patch + 1) = (i32)((uptr)repl - (addr + 5));
    for (int i = 5; i < len; i++) patch[i] = 0x90;
    memcpy((void*)addr, patch, len);
    VirtualProtect((void*)addr, len, op, &op);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, len);
    logf("Hook %s an %p gesetzt.", name, (void*)addr);
    return tr;
}
