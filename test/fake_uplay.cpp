// Fake uplay_r1_loader64.dll for TestHost: same save functions as Ubisoft's, no real I/O.
// Slot 12 opens "asynchronously" (handle filled in by the first Read) to exercise that path.
// Each function has its own side effect so the linker cannot merge them into one address
// (the real library has distinct functions too).
#include <windows.h>

static unsigned* g_lateHandle = nullptr;
static unsigned g_lateValue = 0;
static volatile unsigned g_calls[5];

extern "C" __declspec(dllexport) int UPLAY_SAVE_Open(unsigned slot, unsigned mode, unsigned* outHandle, void*) {
    ++g_calls[0];
    unsigned h = 1000 + slot * 10 + mode;
    if (slot == 12) {  // async: handle appears later
        *outHandle = 0;
        g_lateHandle = outHandle;
        g_lateValue = h;
    } else {
        *outHandle = h;
    }
    return 1;
}
extern "C" __declspec(dllexport) int UPLAY_SAVE_Read(unsigned, unsigned bytes, unsigned, char**, unsigned* outRead, void*) {
    ++g_calls[1];
    if (g_lateHandle) {
        *g_lateHandle = g_lateValue;
        g_lateHandle = nullptr;
    }
    if (outRead) *outRead = bytes;
    return 1;
}
extern "C" __declspec(dllexport) int UPLAY_SAVE_Write(unsigned, unsigned bytes, char**, void*) {
    g_calls[2] += bytes;
    return 1;
}
extern "C" __declspec(dllexport) int UPLAY_SAVE_Close(unsigned h) {
    g_calls[3] += h;
    return 1;
}
extern "C" __declspec(dllexport) int UPLAY_SAVE_SetName(unsigned h, const char* name) {
    g_calls[4] += h + (name ? name[0] : 0);
    return 1;
}
