#include "Capture.h"

#include <Windows.h>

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

using namespace Record;

namespace {
    static_assert(c_SkeletonJointCount == c_JointCount);
    static_assert(static_cast<size_t>(BoneFail::Count) < 0xFF);

    constexpr size_t c_HeadJoint = static_cast<size_t>(SkeletonJoint::Head);
    constexpr float c_ChestHeight = 1.f; // over the feet, where an NPC without readable bones is aimed at

    // The array inside the manager has this many entries. A larger count is not a count.
    constexpr size_t c_MostActors = sizeof(decltype(ZActorManager::m_activatedActors)::m_data) / sizeof(TEntityRef<ZActor>);

    Vec3 ToVec3(const SVector3& p) {
        return { p.x, p.y, p.z };
    }

    Transform ToTransform(const SMatrix43& p_Matrix) {
        return { ToVec3(p_Matrix.XAxis), ToVec3(p_Matrix.YAxis), ToVec3(p_Matrix.ZAxis), ToVec3(p_Matrix.Trans) };
    }

    Vec3 Subtract(const Vec3& a, const Vec3& b) {
        return { a.x - b.x, a.y - b.y, a.z - b.z };
    }

    float Dot(const Vec3& a, const Vec3& b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    float Distance(const Vec3& a, const Vec3& b) {
        const Vec3 s_Offset = Subtract(a, b);
        return std::sqrt(Dot(s_Offset, s_Offset));
    }

    bool IsFinite(const Vec3& p) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    }

    // Looked up once for a pass over all actors: QueryInterface<T>() searches the registry by name each time.
    STypeID* FindSpatialType() {
        return Globals::TypeRegistry && *Globals::TypeRegistry
            ? (*Globals::TypeRegistry)->GetTypeID(ZHMTypeName<ZSpatialEntity>) : nullptr;
    }

    float AngleOff(const Transform& p_Camera, const Vec3& p_Point) {
        const Vec3 s_To = Subtract(p_Point, p_Camera.m_Position);
        const float s_Length = std::sqrt(Dot(s_To, s_To));

        if (!(s_Length > 0.01f)) {
            return 180.f;
        }

        const float s_Cosine = std::clamp(-Dot(s_To, p_Camera.m_Z) / s_Length, -1.f, 1.f);
        return std::acos(s_Cosine) * 57.29578f;
    }

    bool HasJoint(const Npc& p_Npc, size_t p_Joint) {
        return (p_Npc.m_Joints >> p_Joint & 1) != 0 || (p_Joint == c_HeadJoint && p_Npc.m_HasHead);
    }

    Vec3 JointOf(const Npc& p_Npc, size_t p_Joint) {
        return p_Npc.m_Joints >> p_Joint & 1 ? p_Npc.m_Joint[p_Joint] : p_Npc.m_HeadBone;
    }

    Vec3 ChestOf(const Npc& p_Npc) {
        const Vec3& s_Foot = p_Npc.m_Root.m_Position;
        return { s_Foot.x, s_Foot.y, s_Foot.z + c_ChestHeight };
    }

    // The crosshair is on someone when it is near the head, chest or pelvis, whichever is closest.
    float AngleOff(const Transform& p_Camera, const Npc& p_Npc) {
        float s_Angle = 180.f;

        for (const SkeletonJoint s_Joint : { SkeletonJoint::Head, SkeletonJoint::Chest, SkeletonJoint::Pelvis }) {
            if (HasJoint(p_Npc, static_cast<size_t>(s_Joint))) {
                s_Angle = std::min(s_Angle, AngleOff(p_Camera, JointOf(p_Npc, static_cast<size_t>(s_Joint))));
            }
        }

        return p_Npc.m_Joints != 0 ? s_Angle : std::min(s_Angle, AngleOff(p_Camera, ChestOf(p_Npc)));
    }

    // A hit entity and the entities it belongs to, from the inside out.
    struct Lineage {
        std::array<uintptr_t, 4> m_Refs {};
        uint64_t m_EntityId = 0; // the hit entity's own
        bool m_IsRead = false;
    };

    // Plain reads of the entity the game has just named. Guarded: that the field is an entity ref comes from reading the
    // exe, not from a run.
    Lineage ReadLineage(uintptr_t p_EntityRef) {
        Lineage s_Lineage;

        __try {
            ZEntityRef s_Ref(reinterpret_cast<ZEntityType**>(p_EntityRef));

            if (!s_Ref || !s_Ref->GetType()) {
                return s_Lineage;
            }

            s_Lineage.m_EntityId = s_Ref->GetType()->m_nEntityID;

            for (uintptr_t& s_Slot : s_Lineage.m_Refs) {
                if (!s_Ref) {
                    break;
                }

                s_Slot = reinterpret_cast<uintptr_t>(s_Ref.m_pObj);
                s_Ref = s_Ref.GetLogicalParent();
            }

            s_Lineage.m_IsRead = true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            s_Lineage.m_IsRead = false;
        }

        return s_Lineage;
    }

    bool Contains(const Lineage& p_Lineage, uintptr_t p_EntityRef) {
        return p_EntityRef != 0 && std::ranges::find(p_Lineage.m_Refs, p_EntityRef) != p_Lineage.m_Refs.end();
    }
}

void Capture::Init(uintptr_t p_ModuleBase) {
    m_ModuleBase = p_ModuleBase;
    m_Bones.Init(p_ModuleBase);
}

const char* Capture::Reset() {
    m_NpcNumbers.Clear();
    m_ThingNumbers.Clear();
    m_LastRays.fill(0);
    m_IsThingKnown.fill(false);
    m_FrameCount = 0;

    return m_Rays.FindProblem(m_ModuleBase, m_Bones.IsRightBuild());
}

Capture::Target Capture::ReadWorld(Frame& p_Frame) {
    ++m_FrameCount;
    m_Entities = {};
    m_Bones.BeginFrame();

    FrameHead& s_Head = p_Frame.m_Head;
    s_Head.m_Flags |= m_Bones.IsRightBuild() ? FrameFlag::Bones : 0u;
    ReadCamera(s_Head);
    ReadPlayer(s_Head);

    if ((s_Head.m_Flags & FrameFlag::Camera) == 0) {
        return {}; // near and far are from the camera
    }

    ReadNpcs(p_Frame);
    const Target s_Target = FindTarget(p_Frame);
    s_Head.m_CrosshairNpc = s_Target.m_Npc;
    s_Head.m_CrosshairAngle = s_Target.m_Angle;

    return s_Target;
}

void Capture::ReadCamera(FrameHead& p_Head) const {
    const ZCameraEntity* s_Camera = Functions::GetCurrentCamera->Call();

    if (!s_Camera) {
        return;
    }

    p_Head.m_Camera = ToTransform(s_Camera->m_mTransform);

    if (IsFinite(p_Head.m_Camera.m_Position) && IsFinite(p_Head.m_Camera.m_Z)) {
        p_Head.m_Flags |= FrameFlag::Camera;
    }
}

void Capture::ReadPlayer(FrameHead& p_Head) {
    const TEntityRef<ZHitman5> s_Player = SDK()->GetLocalPlayer();

    if (!s_Player) {
        return;
    }

    // m_mTransform itself: GetObjectToWorldMatrix can make the game update it, which writes.
    const ZSpatialEntity* s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();

    if (!s_Spatial) {
        return;
    }

    p_Head.m_Player = ToTransform(s_Spatial->m_mTransform);
    p_Head.m_Flags |= FrameFlag::Player;
    m_Entities.m_Player = reinterpret_cast<uintptr_t>(s_Player.m_entityRef.m_pObj);
}

void Capture::ReadNpcs(Frame& p_Frame) {
    struct Near {
        float m_Distance;
        uint16_t m_Index;
    };

    const ZActorManager* s_Manager = Globals::ActorManager;
    STypeID* const s_SpatialType = FindSpatialType();
    FrameHead& s_Head = p_Frame.m_Head;

    if (!s_Manager || !s_SpatialType) {
        return;
    }

    const auto& s_Actors = s_Manager->m_activatedActors;
    const size_t s_ActorCount = s_Actors.size();

    if (s_ActorCount > c_MostActors) {
        return;
    }

    s_Head.m_Flags |= FrameFlag::Actors;
    s_Head.m_ActiveNpcs = static_cast<uint16_t>(s_ActorCount);

    std::array<Near, c_MostActors> s_Near;
    size_t s_NearCount = 0;

    const auto FindSpatial = [&](size_t p_Index) -> const ZSpatialEntity* {
        const TEntityRef<ZActor>& s_Entry = s_Actors[p_Index];
        return s_Entry.m_pInterfaceRef ? s_Entry.m_entityRef.QueryInterface<ZSpatialEntity>(s_SpatialType) : nullptr;
    };

    for (size_t i = 0; i < s_ActorCount; ++i) {
        const ZSpatialEntity* s_Spatial = FindSpatial(i);

        if (!s_Spatial || reinterpret_cast<uintptr_t>(s_Actors[i].m_entityRef.m_pObj) == m_Entities.m_Player) {
            continue;
        }

        const float s_Distance = Distance(ToVec3(s_Spatial->m_mTransform.Trans), s_Head.m_Camera.m_Position);

        if (s_Distance <= c_NpcRange) { // false for a NaN
            s_Near[s_NearCount++] = { s_Distance, static_cast<uint16_t>(i) };
        }
    }

    const size_t s_Count = std::min(s_NearCount, c_MaxNpcs);
    std::partial_sort(
        s_Near.begin(), s_Near.begin() + s_Count, s_Near.begin() + s_NearCount,
        [](const Near& a, const Near& b) { return a.m_Distance < b.m_Distance; }
    );

    s_Head.m_NpcsInRange = static_cast<uint16_t>(s_NearCount);
    s_Head.m_NpcCount = static_cast<uint16_t>(s_Count);
    s_Head.m_SkeletonsTried = static_cast<uint16_t>(std::min(s_Count, c_MaxSkeletons));

    for (size_t i = 0; i < s_Count; ++i) {
        const TEntityRef<ZActor>& s_Entry = s_Actors[s_Near[i].m_Index];
        const ZSpatialEntity* s_Spatial = FindSpatial(s_Near[i].m_Index); // not null, it was found above
        const auto s_Actor = reinterpret_cast<uintptr_t>(s_Entry.m_pInterfaceRef);
        Npc& s_Npc = p_Frame.m_Npcs[i];

        s_Npc.m_Root = ToTransform(s_Spatial->m_mTransform);
        s_Npc.m_Head.m_RuntimeId = s_Entry.m_pInterfaceRef->m_nActorRuntimeId;
        s_Npc.m_Head.m_Flags = s_Entry.m_pInterfaceRef->IsAlive() ? NpcFlag::Alive : 0;
        const uint64_t s_Extra = static_cast<uint64_t>(s_Head.m_Scene) << 32 | static_cast<uint32_t>(s_Npc.m_Head.m_RuntimeId);
        s_Npc.m_Head.m_Id = m_NpcNumbers.Number({ s_Actor, s_Extra });
        m_Entities.m_Npcs[i] = reinterpret_cast<uintptr_t>(s_Entry.m_entityRef.m_pObj);
        ReadBones(s_Actor, i < c_MaxSkeletons, s_Npc);
    }
}

void Capture::ReadBones(uintptr_t p_Actor, bool p_WantsSkeleton, Npc& p_Npc) {
    const Transform& r = p_Npc.m_Root;
    SMatrix43 s_World;
    s_World.XAxis = SVector3(r.m_X.x, r.m_X.y, r.m_X.z);
    s_World.YAxis = SVector3(r.m_Y.x, r.m_Y.y, r.m_Y.z);
    s_World.ZAxis = SVector3(r.m_Z.x, r.m_Z.y, r.m_Z.z);
    s_World.Trans = SVector3(r.m_Position.x, r.m_Position.y, r.m_Position.z);

    SVector3 s_Head;
    BoneFail s_Why = BoneFail::None;
    p_Npc.m_HasHead = m_Bones.TryGetHeadBone(p_Actor, s_World, s_Head, s_Why);
    p_Npc.m_HeadBone = ToVec3(s_Head);
    p_Npc.m_Head.m_HeadFail = static_cast<uint8_t>(p_Npc.m_HasHead ? BoneFail::None : s_Why);
    p_Npc.m_Head.m_SkeletonFail = static_cast<uint8_t>(BoneFail::NotRead);
    p_Npc.m_Joints = 0;

    if (!p_WantsSkeleton) {
        return;
    }

    SkeletonPose s_Model;
    SkeletonPose s_Pose;
    s_Why = BoneFail::None;

    if (!m_Bones.TryGetSkeleton(p_Actor, s_World, s_Model, s_Pose, s_Why)) {
        p_Npc.m_Head.m_SkeletonFail = static_cast<uint8_t>(s_Why);
        return;
    }

    p_Npc.m_Head.m_SkeletonFail = static_cast<uint8_t>(BoneFail::None);
    p_Npc.m_Joints = static_cast<uint16_t>(s_Pose.m_Present);
    std::ranges::transform(s_Pose.m_Joints, p_Npc.m_Joint.begin(), ToVec3);
}

Capture::Target Capture::FindTarget(const Frame& p_Frame) const {
    const Transform& s_Camera = p_Frame.m_Head.m_Camera;
    Target s_Target;
    s_Target.m_Angle = s_Target.m_RunnerUpAngle = c_MarkAngle;

    for (size_t i = 0; i < p_Frame.m_Head.m_NpcCount; ++i) {
        const Npc& s_Npc = p_Frame.m_Npcs[i];
        const float s_Angle = AngleOff(s_Camera, s_Npc);

        if (s_Angle < s_Target.m_Angle) {
            s_Target.m_RunnerUp = s_Target.m_Npc;
            s_Target.m_RunnerUpAngle = s_Target.m_Angle;
            s_Target.m_Npc = s_Npc.m_Head.m_Id;
            s_Target.m_Angle = s_Angle;
            s_Target.m_Distance = Distance(s_Npc.m_Root.m_Position, s_Camera.m_Position);
            s_Target.m_Position = HasJoint(s_Npc, c_HeadJoint) ? JointOf(s_Npc, c_HeadJoint) : ChestOf(s_Npc);
        }
        else if (s_Angle < s_Target.m_RunnerUpAngle) {
            s_Target.m_RunnerUp = s_Npc.m_Head.m_Id;
            s_Target.m_RunnerUpAngle = s_Angle;
        }
    }

    return s_Target;
}

void Capture::CastRays(Frame& p_Frame, std::span<const uint16_t> p_Marked) {
    const bool s_CanCast = m_Rays.CanCast();
    FrameHead& s_Head = p_Frame.m_Head;
    s_Head.m_Flags |= s_CanCast ? FrameFlag::Rays : 0u;

    for (size_t i = 0; i < s_Head.m_NpcCount; ++i) {
        Npc& s_Npc = p_Frame.m_Npcs[i];
        const bool s_IsNear = Distance(s_Npc.m_Root.m_Position, s_Head.m_Camera.m_Position) <= c_RayRange;
        const bool s_HasJoint = std::ranges::any_of(c_RayJoints, [&](uint8_t p_Joint) { return HasJoint(s_Npc, p_Joint); });
        s_Npc.m_Head.m_RayState = !s_CanCast ? RayState::RaysOff : !s_HasJoint ? RayState::NoBones
            : !s_IsNear ? RayState::TooFar : RayState::NotItsTurn;
    }

    const auto IsWaiting = [&](size_t p_Npc) { return p_Frame.m_Npcs[p_Npc].m_Head.m_RayState == RayState::NotItsTurn; };

    const auto CastAtNumber = [&](uint16_t p_Number, RayPick p_Pick) {
        for (size_t i = 0; i < s_Head.m_NpcCount && s_Head.m_RayNpcCount < c_MaxRayNpcs; ++i) {
            if (p_Frame.m_Npcs[i].m_Head.m_Id == p_Number && p_Number != c_NoNpc && IsWaiting(i)) {
                CastAt(p_Frame, i, p_Pick);
            }
        }
    };

    for (const uint16_t s_Number : p_Marked) {
        CastAtNumber(s_Number, RayPick::Marked);
    }

    CastAtNumber(s_Head.m_CrosshairNpc, RayPick::Crosshair);

    const auto LastRays = [&](size_t p_Npc) {
        const uint16_t s_Number = p_Frame.m_Npcs[p_Npc].m_Head.m_Id;
        return s_Number < m_LastRays.size() ? m_LastRays[s_Number] : UINT32_MAX;
    };

    while (s_Head.m_RayNpcCount < c_MaxRayNpcs) {
        size_t s_Next = c_MaxNpcs;

        for (size_t i = 0; i < s_Head.m_NpcCount; ++i) {
            if (IsWaiting(i) && (s_Next == c_MaxNpcs || LastRays(i) < LastRays(s_Next))) {
                s_Next = i;
            }
        }

        if (s_Next == c_MaxNpcs) {
            break;
        }

        CastAt(p_Frame, s_Next, RayPick::Turn);
    }

    if (s_Head.m_RayNpcCount > 0) {
        m_Rays.Release();
    }

    m_Entities = {};
}

void Capture::CastAt(Frame& p_Frame, size_t p_Npc, RayPick p_Pick) {
    Npc& s_Npc = p_Frame.m_Npcs[p_Npc];
    RayNpc& s_Rays = p_Frame.m_RayNpcs[p_Frame.m_Head.m_RayNpcCount++];
    s_Rays.m_Head = { s_Npc.m_Head.m_Id, p_Pick, 0 };
    s_Npc.m_Head.m_RayState = RayState::Tested;

    if (s_Npc.m_Head.m_Id < m_LastRays.size()) {
        m_LastRays[s_Npc.m_Head.m_Id] = m_FrameCount;
    }

    for (const uint8_t s_Joint : c_RayJoints) {
        if (!HasJoint(s_Npc, s_Joint)) {
            continue;
        }

        RayJoint& s_Result = s_Rays.m_Joints[s_Rays.m_Head.m_JointCount++];
        s_Result.m_Joint = s_Joint;

        for (size_t i = 0; i < c_RayLayers.size(); ++i) {
            const auto s_Hit = m_Rays.Cast(p_Frame.m_Head.m_Camera.m_Position, JointOf(s_Npc, s_Joint), c_RayLayers[i]);
            s_Result.m_Layers[i] = Identify(s_Hit, p_Npc, p_Frame);
        }
    }
}

RayResult Capture::Identify(const RayCaster::Hit& p_Hit, size_t p_Target, Frame& p_Frame) {
    RayResult s_Result;
    s_Result.m_Distance = p_Hit.m_Distance;

    if (!p_Hit.m_IsHit) {
        return s_Result;
    }

    s_Result.m_Kind = HitKind::Unidentified;
    s_Result.m_HitLayer = p_Hit.m_Layer;
    const Lineage s_Lineage = ReadLineage(p_Hit.m_EntityRef);

    if (!s_Lineage.m_IsRead) {
        return s_Result;
    }

    if (Contains(s_Lineage, m_Entities.m_Player)) {
        s_Result.m_Kind = HitKind::Player;
        return s_Result;
    }

    for (size_t i = 0; i < p_Frame.m_Head.m_NpcCount; ++i) {
        if (Contains(s_Lineage, m_Entities.m_Npcs[i])) {
            s_Result.m_Kind = i == p_Target ? HitKind::Target : HitKind::OtherNpc;
            s_Result.m_Npc = p_Frame.m_Npcs[i].m_Head.m_Id;
            return s_Result;
        }
    }

    s_Result.m_Kind = HitKind::Something;
    s_Result.m_Thing = FindThing(p_Hit.m_EntityRef, s_Lineage.m_EntityId, p_Frame);

    return s_Result;
}

uint16_t Capture::FindThing(uintptr_t p_EntityRef, uint64_t p_EntityId, Frame& p_Frame) {
    const uint16_t s_Number = m_ThingNumbers.Number({ p_EntityRef, p_EntityId });
    uint8_t& s_Count = p_Frame.m_Head.m_ThingCount;

    if (s_Number >= m_IsThingKnown.size() || m_IsThingKnown[s_Number] || s_Count == c_MaxThings) {
        return s_Number; // with a full list it is said the next time it is hit
    }

    const auto s_End = p_Frame.m_Things.begin() + s_Count;

    if (std::find_if(p_Frame.m_Things.begin(), s_End, [&](const Thing& t) { return t.m_Number == s_Number; }) == s_End) {
        p_Frame.m_Things[s_Count++] = { s_Number, p_EntityId, p_EntityRef };
    }

    return s_Number;
}

void Capture::OnFrameKept(const Frame& p_Frame) {
    for (size_t i = 0; i < p_Frame.m_Head.m_ThingCount; ++i) {
        m_IsThingKnown[p_Frame.m_Things[i].m_Number] = true;
    }
}
