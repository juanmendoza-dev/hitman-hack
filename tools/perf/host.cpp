// The game's stand-in process: loads the stand-in ZHMModSDK.dll beside it, which does the rest.
#include <Windows.h>
#include <cstdio>

// As large as the game's image: Recoil.cpp compares the code at fixed addresses, which have to exist. All zero, so it
// finds no match and installs no hook.
volatile char g_GameSize[0x2C00000];

int main(int argc, char** argv) {
    g_GameSize[0] = 0;
    HMODULE s_Sdk = LoadLibraryA("ZHMModSDK.dll");

    if (!s_Sdk) {
        printf("ZHMModSDK.dll not loaded: %lu\n", GetLastError());
        return 1;
    }

    return reinterpret_cast<int (*)(int, char**)>(GetProcAddress(s_Sdk, "RunBench"))(argc, argv);
}
