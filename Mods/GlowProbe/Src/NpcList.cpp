#include "NpcList.h"

#include <algorithm>
#include <cmath>

#include "Functions.h"
#include "Globals.h"
#include "IModSDK.h"
#include "Glacier/ZActor.h"
#include "Glacier/ZCameraEntity.h"
#include "Glacier/ZHitman5.h"
#include "Glacier/ZSpatialEntity.h"
#include "Glacier/ZTypeRegistry.h"

namespace {
    static_assert(sizeof(decltype(ZActorManager::m_activatedActors)::m_data) / sizeof(TEntityRef<ZActor>) == NpcList::c_MostNpcs);

    constexpr float c_AimAngle = 10.f;     // degrees
    constexpr float c_AimDistance = 100.f; // metres
    constexpr float c_ChestHeight = 1.f;   // over the feet, standing
    constexpr float c_HeadHeight = 1.6f;

    // Looked up once for a pass over all NPCs: QueryInterface<T>() searches the registry by name each time.
    STypeID* FindSpatialType() {
        return Globals::TypeRegistry && *Globals::TypeRegistry
            ? (*Globals::TypeRegistry)->GetTypeID(ZHMTypeName<ZSpatialEntity>) : nullptr;
    }

    struct Offset {
        float x, y, z;

        float Length() const { return std::sqrt(x * x + y * y + z * z); }
    };

    Offset FromCamera(const SMatrix43& p_Camera, const SVector3& p_Foot, float p_Height) {
        return { p_Foot.x - p_Camera.Trans.x, p_Foot.y - p_Camera.Trans.y, p_Foot.z + p_Height - p_Camera.Trans.z };
    }

    float AngleOff(const SMatrix43& p_Camera, const Offset& p_To) {
        const float s_Length = p_To.Length();

        if (!(s_Length > 0.01f)) { // true for a NaN
            return 180.f;
        }

        const SVector3& s_Back = p_Camera.ZAxis;
        const float s_Cosine = -(p_To.x * s_Back.x + p_To.y * s_Back.y + p_To.z * s_Back.z) / s_Length;
        return std::acos(std::clamp(s_Cosine, -1.f, 1.f)) * 57.29578f;
    }

    uintptr_t ModelOf(const ZActor& p_Actor) {
        const TEntityRef<ZLinkedEntity>& s_Model = p_Actor.m_pGeomLinkedEntityInterface;
        const auto s_Address = reinterpret_cast<uintptr_t>(s_Model.m_pInterfaceRef);

        return s_Address == reinterpret_cast<uintptr_t>(s_Model.m_entityRef.GetEntity()) ? s_Address : 0;
    }
}

void NpcList::Read() {
    m_Count = 0;

    const ZActorManager* s_Manager = Globals::ActorManager;
    const ZCameraEntity* s_Camera = Functions::GetCurrentCamera->Call();
    STypeID* const s_SpatialType = FindSpatialType();

    if (!s_Manager || !s_Camera || !s_SpatialType) {
        return;
    }

    const auto& s_Actors = s_Manager->m_activatedActors;
    const size_t s_ActorCount = s_Actors.size();

    if (s_ActorCount > c_MostNpcs) {
        return; // not a count
    }

    const TEntityRef<ZHitman5> s_Player = SDK()->GetLocalPlayer();
    const SMatrix43& s_CameraMatrix = s_Camera->m_mTransform;

    for (size_t i = 0; i < s_ActorCount; ++i) {
        const TEntityRef<ZActor>& s_Entry = s_Actors[i];
        ZActor* const s_Actor = s_Entry.m_pInterfaceRef;
        const ZSpatialEntity* s_Spatial = s_Actor ? s_Entry.m_entityRef.QueryInterface<ZSpatialEntity>(s_SpatialType) : nullptr;

        if (!s_Spatial || s_Entry.m_entityRef.m_pObj == s_Player.m_entityRef.m_pObj) {
            continue;
        }

        NpcSight& s_Npc = m_Npcs[m_Count++];
        s_Npc.m_Key = { s_Actor->m_nActorRuntimeId, reinterpret_cast<uintptr_t>(s_Actor), reinterpret_cast<uintptr_t>(s_Entry.m_entityRef.m_pObj) };
        s_Npc.m_Model = ModelOf(*s_Actor);
        s_Npc.m_Foot = s_Spatial->m_mTransform.Trans;
        s_Npc.m_IsAlive = s_Actor->IsAlive();

        const Offset s_Chest = FromCamera(s_CameraMatrix, s_Npc.m_Foot, c_ChestHeight);
        const Offset s_Head = FromCamera(s_CameraMatrix, s_Npc.m_Foot, c_HeadHeight);
        s_Npc.m_Distance = s_Chest.Length();
        s_Npc.m_Angle = std::min(AngleOff(s_CameraMatrix, s_Chest), AngleOff(s_CameraMatrix, s_Head));
    }
}

const NpcSight* NpcList::Find(const NpcKey& p_Key) const {
    const auto s_All = All();
    const auto s_Found = std::ranges::find(s_All, p_Key, &NpcSight::m_Key);
    return s_Found == s_All.end() ? nullptr : &*s_Found;
}

const NpcSight* NpcList::FindAimed() const {
    const NpcSight* s_Best = nullptr;

    for (const NpcSight& s_Npc : All()) {
        const bool s_IsNear = s_Npc.m_Angle <= c_AimAngle && s_Npc.m_Distance <= c_AimDistance; // false for a NaN

        if (s_IsNear && (!s_Best || s_Npc.m_Angle < s_Best->m_Angle)) {
            s_Best = &s_Npc;
        }
    }

    return s_Best;
}
