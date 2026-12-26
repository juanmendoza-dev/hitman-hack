#pragma once

#include "RecordHeader.h"

#include <array>
#include <cstdint>

// The game's own closest-hit ray, ZCollisionManager::RayCastClosestHit. The one call the recorder makes to ask the game a
// question. Game thread, from the play-mode update, like FreeCam's.
//
// The offsets are HITMAN3.exe 3.300.1.0's, read from the exe (docs/reviews/lab-record-impl.md in the hitman hacks repo).
// The SDK's ZRayQueryOutput has the has-hit flag one byte off, and destroying one can release game resources, so this
// uses its own memory for both structs.
class RayCaster {
public:
    struct Hit {
        bool m_IsHit = false;
        float m_Distance = 0.f; // to the hit, or the whole length
        uint8_t m_Layer = 0;    // ECollidableLayer
        uintptr_t m_EntityRef = 0; // ZEntityRef::m_pObj, this frame only
    };

    // Compares the game's collision manager with what the offsets are for. Null when rays can be cast, else why not.
    const char* FindProblem(uintptr_t p_ModuleBase, bool p_IsRightBuild);
    bool CanCast() const { return m_CanCast && FindManager() != 0; }

    // Which collidable layers each ray layer hits. All 0 when rays can't be cast.
    std::array<uint32_t, Record::c_RayLayerTableSize> ReadLayerMasks() const;

    Hit Cast(const Record::Vec3& p_From, const Record::Vec3& p_To, uint32_t p_Layer);

    // After a frame's last ray: the game drops the references the last hit left in our output.
    void Release();

private:
    struct alignas(16) Input {
        std::array<float, 4> m_From {};
        std::array<float, 4> m_To {};
        uint32_t m_Layer = 0; // 0x20, an ERayLayer
        // Closest hit, no detail, no callback, no flags. The game also reads the byte at 0x52, padding in the SDK's struct.
        std::array<uint8_t, 0x3C> m_Zero {};
    };

    static_assert(sizeof(Input) == 0x60);

    struct alignas(16) Output {
        std::array<uint8_t, 0x24> m_Unused0 {}; // position, normal, T at 0x20
        int32_t m_Material = -1;                // 0x24, resource index, -1 = none
        std::array<uint8_t, 0x28> m_Unused1 {}; // has-hit at 0x2E, entity at 0x30, physics object at 0x38
        int32_t m_Primitive = -1;               // 0x50, resource index
        std::array<uint8_t, 0xAC> m_Unused2 {}; // hit layer at 0x58. The game's struct ends at 0xA0
    };

    static_assert(offsetof(Output, m_Material) == 0x24 && offsetof(Output, m_Primitive) == 0x50 && sizeof(Output) == 0x100);

    uintptr_t FindManager() const;
    bool Call(const Input& p_Input);

    uintptr_t m_ModuleBase = 0;
    bool m_CanCast = false;
    Output m_Output; // one for all rays: the game releases what the last hit left before it writes the next
};
