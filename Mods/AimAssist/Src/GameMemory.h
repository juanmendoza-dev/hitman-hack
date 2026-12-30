#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// Careful reads of the game's memory: an address that can't be read gives false, not a crash.
namespace GameMemory {
    bool TryCopy(void* p_To, uintptr_t p_From, size_t p_Size);

    template <class T>
    bool TryRead(uintptr_t p_From, T& p_Value) {
        static_assert(std::is_trivially_copyable_v<T>);
        return p_From != 0 && TryCopy(&p_Value, p_From, sizeof(T));
    }

    template <class T>
    bool Holds(uintptr_t p_From, const T& p_Expected) {
        T s_Value;
        return TryRead(p_From, s_Value) && s_Value == p_Expected;
    }

    // Writes one byte, but only over the value it should have. False when it has another, or can't be written.
    bool TryReplace(uintptr_t p_At, uint8_t p_Expected, uint8_t p_New);

    // Everything this mod knows about addresses was read in HITMAN3.exe 3.300.1.0.
    bool IsKnownBuild(uintptr_t p_ModuleBase);
}
