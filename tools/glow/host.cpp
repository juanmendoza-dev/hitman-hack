// The game's stand-in process for the glow probe: like tools/perf/host.cpp, but as large as the game's code and data, so
// the parts of the real exe the probe uses can lie at their own addresses in it (see scene.cpp).
#include <Windows.h>
#include <cstdio>

volatile char g_GameSize[0x4A00000];

extern "C" __declspec(dllexport) const volatile void* GameRoom() { return g_GameSize; }

int main(int argc, char** argv) {
    g_GameSize[0] = 0;
    HMODULE s_Sdk = LoadLibraryA("ZHMModSDK.dll");

    if (!s_Sdk) {
        printf("ZHMModSDK.dll not loaded: %lu\n", GetLastError());
        return 1;
    }

    return reinterpret_cast<int (*)(int, char**)>(GetProcAddress(s_Sdk, "RunGlow"))(argc, argv);
}
