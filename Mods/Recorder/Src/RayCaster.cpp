#include "RayCaster.h"

#include <cmath>
#include <cstring>

#include "Globals.h"

namespace {
    constexpr uintptr_t c_VtableRva = 0x1F55810;
    constexpr uintptr_t c_RayCastRva = 0x10FB100;
    constexpr size_t c_RayCastSlot = 20;
    constexpr size_t c_LayerMasks = 0x1E0; // in ZCollisionManager, uint32 per ray layer

    // In the output.
    constexpr size_t c_HitFraction = 0x20;
    constexpr size_t c_HitEntity = 0x30;
    constexpr size_t c_HitLayer = 0x58;

    using RayCastClosestHit_t = bool (*)(uintptr_t p_Manager, const void* p_Input, void* p_Output);

    template <class T>
    T ReadAt(const void* p_Base, size_t p_Offset) {
        T s_Value;
        std::memcpy(&s_Value, static_cast<const uint8_t*>(p_Base) + p_Offset, sizeof(T));
        return s_Value;
    }

    template <class T>
    T ReadAt(uintptr_t p_Address) {
        return ReadAt<T>(reinterpret_cast<const void*>(p_Address), 0);
    }
}

uintptr_t RayCaster::FindManager() const {
    return Globals::CollisionManager ? reinterpret_cast<uintptr_t>(*Globals::CollisionManager) : 0;
}

const char* RayCaster::FindProblem(uintptr_t p_ModuleBase, bool p_IsRightBuild) {
    m_ModuleBase = p_ModuleBase;
    m_CanCast = false;

    if (!p_IsRightBuild) {
        return "another game build";
    }

    const uintptr_t s_Manager = FindManager();

    if (s_Manager == 0) {
        return "no collision manager";
    }

    const auto s_Vtable = ReadAt<uintptr_t>(s_Manager);

    if (s_Vtable != p_ModuleBase + c_VtableRva) {
        return "unknown collision manager";
    }

    if (ReadAt<uintptr_t>(s_Vtable + c_RayCastSlot * sizeof(uintptr_t)) != p_ModuleBase + c_RayCastRva) {
        return "unknown ray function";
    }

    m_CanCast = true;
    return nullptr;
}

std::array<uint32_t, Record::c_RayLayerTableSize> RayCaster::ReadLayerMasks() const {
    using Masks = std::array<uint32_t, Record::c_RayLayerTableSize>;
    return CanCast() ? ReadAt<Masks>(FindManager() + c_LayerMasks) : Masks {};
}

bool RayCaster::Call(const Input& p_Input) {
    return reinterpret_cast<RayCastClosestHit_t>(m_ModuleBase + c_RayCastRva)(FindManager(), &p_Input, &m_Output);
}

RayCaster::Hit RayCaster::Cast(const Record::Vec3& p_From, const Record::Vec3& p_To, uint32_t p_Layer) {
    Input s_Input;
    s_Input.m_From = { p_From.x, p_From.y, p_From.z, 1.f };
    s_Input.m_To = { p_To.x, p_To.y, p_To.z, 1.f };
    s_Input.m_Layer = p_Layer;

    Hit s_Hit;
    s_Hit.m_Distance = std::hypot(p_To.x - p_From.x, p_To.y - p_From.y, p_To.z - p_From.z);
    s_Hit.m_IsHit = Call(s_Input);

    if (s_Hit.m_IsHit) {
        s_Hit.m_Distance *= ReadAt<float>(&m_Output, c_HitFraction);
        s_Hit.m_Layer = static_cast<uint8_t>(ReadAt<uint32_t>(&m_Output, c_HitLayer));
        s_Hit.m_EntityRef = ReadAt<uintptr_t>(&m_Output, c_HitEntity);
    }

    return s_Hit;
}

// The game empties the output first and then sees that the ray has no length.
void RayCaster::Release() {
    Call(Input {});
}
