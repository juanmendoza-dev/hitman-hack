// The game's stand-in process: loads the stand-in ZHMModSDK.dll beside it, which does the rest.
#include <Windows.h>
#include <cstdio>

int main(int argc, char** argv) {
    HMODULE s_Sdk = LoadLibraryA("ZHMModSDK.dll");

    if (!s_Sdk) {
        printf("ZHMModSDK.dll not loaded: %lu\n", GetLastError());
        return 1;
    }

    return reinterpret_cast<int (*)(int, char**)>(GetProcAddress(s_Sdk, "RunBench"))(argc, argv);
}
