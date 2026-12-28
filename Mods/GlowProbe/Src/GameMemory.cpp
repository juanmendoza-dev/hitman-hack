#include "GameMemory.h"

#include <cstring>

#include <Windows.h>

namespace {
    constexpr uint32_t c_KnownTimestamp = 0x6B128685; // in the exe's header
}

bool GameMemory::TryCopy(void* p_To, uintptr_t p_From, size_t p_Size) {
    __try {
        std::memcpy(p_To, reinterpret_cast<const void*>(p_From), p_Size);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool GameMemory::IsKnownBuild(uintptr_t p_ModuleBase) {
    IMAGE_DOS_HEADER s_Dos;
    IMAGE_NT_HEADERS64 s_Nt;

    return TryRead(p_ModuleBase, s_Dos) && s_Dos.e_magic == IMAGE_DOS_SIGNATURE &&
        TryRead(p_ModuleBase + s_Dos.e_lfanew, s_Nt) && s_Nt.Signature == IMAGE_NT_SIGNATURE &&
        s_Nt.FileHeader.TimeDateStamp == c_KnownTimestamp;
}
