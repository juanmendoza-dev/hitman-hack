#include "GlowOverride.h"

#include "GameMemory.h"

using namespace GameMemory;

namespace {
    // ZLinkedEntity, the class of an NPC's model. Offsets from the exe's base.
    constexpr uintptr_t c_Vtable = 0x1F5DB58;
    constexpr uintptr_t c_SetSlot = c_Vtable + 75 * sizeof(uintptr_t);
    constexpr uintptr_t c_ClearSlot = c_Vtable + 76 * sizeof(uintptr_t);
    constexpr uintptr_t c_Set = 0x11C7A60;
    constexpr uintptr_t c_Clear = 0x11C7AA0;

    // In the model.
    constexpr uintptr_t c_TypeBelow = 0x158;
    constexpr uintptr_t c_Type = 0x159;
    constexpr uintptr_t c_Flags = 0x161;
    constexpr uint8_t c_OverrideFlag = 1;
    constexpr uintptr_t c_Node = 0xB8;

    // In the model's render node.
    constexpr uintptr_t c_NodeModel = 0x8; // back to the model
    constexpr uintptr_t c_NodeFlags = 0x10;
    constexpr uintptr_t c_NodeType = 0x61;
    constexpr uintptr_t c_NodeFade = 0x95;
    constexpr uint32_t c_HiddenFlags = 0x1000006; // what the glow pass skips (0x12AE750)

    using Set_t = void (*)(uintptr_t p_Model, uint8_t p_Type);
    using Clear_t = void (*)(uintptr_t p_Model);
}

const char* GlowOverride::Init(uintptr_t p_ModuleBase) {
    m_ModuleBase = IsKnownBuild(p_ModuleBase) ? p_ModuleBase : 0;

    if (m_ModuleBase == 0) {
        return "another game build";
    }

    if (!Holds(m_ModuleBase + c_SetSlot, m_ModuleBase + c_Set) || !Holds(m_ModuleBase + c_ClearSlot, m_ModuleBase + c_Clear)) {
        return "the glow calls are not the known ones";
    }

    return nullptr;
}

// Before every call: the build, what kind of object this is, and that its two slots hold the known functions.
const char* GlowOverride::FindProblem(uintptr_t p_Model) const {
    if (m_ModuleBase == 0) {
        return "another game build";
    }

    if (p_Model == 0) {
        return "it has no model";
    }

    if (!Holds(p_Model, m_ModuleBase + c_Vtable)) {
        return "its model is of an unknown kind";
    }

    if (!Holds(m_ModuleBase + c_SetSlot, m_ModuleBase + c_Set) || !Holds(m_ModuleBase + c_ClearSlot, m_ModuleBase + c_Clear)) {
        return "the glow calls are not the known ones";
    }

    return nullptr;
}

const char* GlowOverride::Read(uintptr_t p_Model, State& p_State) const {
    if (const char* s_Problem = FindProblem(p_Model)) {
        return s_Problem;
    }

    uint8_t s_Flags = 0;

    if (!TryRead(p_Model + c_Type, p_State.m_Type) || !TryRead(p_Model + c_TypeBelow, p_State.m_TypeBelow) ||
        !TryRead(p_Model + c_Flags, s_Flags)) {
        return "its model can't be read";
    }

    p_State.m_IsOn = (s_Flags & c_OverrideFlag) != 0;
    return nullptr;
}

const char* GlowOverride::Set(uintptr_t p_Model, uint8_t p_Type) const {
    const char* s_Problem = FindProblem(p_Model);

    if (!s_Problem) {
        reinterpret_cast<Set_t>(m_ModuleBase + c_Set)(p_Model, p_Type);
    }

    return s_Problem;
}

const char* GlowOverride::Clear(uintptr_t p_Model) const {
    const char* s_Problem = FindProblem(p_Model);

    if (!s_Problem) {
        reinterpret_cast<Clear_t>(m_ModuleBase + c_Clear)(p_Model);
    }

    return s_Problem;
}

bool GlowOverride::ReadDrawn(uintptr_t p_Model, Drawn& p_Drawn) const {
    uintptr_t s_Node = 0;
    uint32_t s_Flags = 0;

    if (FindProblem(p_Model) || !TryRead(p_Model + c_Node, s_Node) || s_Node == 0 || !Holds(s_Node + c_NodeModel, p_Model) ||
        !TryRead(s_Node + c_NodeType, p_Drawn.m_Type) || !TryRead(s_Node + c_NodeFade, p_Drawn.m_Fade) ||
        !TryRead(s_Node + c_NodeFlags, s_Flags)) {
        return false;
    }

    p_Drawn.m_IsHidden = (s_Flags & c_HiddenFlags) != 0;
    return true;
}

uintptr_t GlowOverride::ReadKind(uintptr_t p_Model) const {
    uintptr_t s_Vtable = 0;
    return TryRead(p_Model, s_Vtable) ? s_Vtable - m_ModuleBase : 0;
}
