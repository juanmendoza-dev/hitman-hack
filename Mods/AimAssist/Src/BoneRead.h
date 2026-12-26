#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

#include "Glacier/ZMath.h"

// Why a head bone read gave no point. The aimbot then aims at foot + head height for that target.
enum class BoneFail : uint8_t {
    None,
    Disabled,          // "Use head bone" unticked
    NotRead,           // a candidate past the per-frame cap of bone reads
    WrongBuild,        // HITMAN3.exe PE timestamp is not 0x6B128685
    NullPointer,
    Unreadable,        // a page not committed and readable, or not resident past the VirtualQuery budget
    VtableMismatch,
    CountMismatch,     // bone count out of 20..400 or not the network array's
    Busy,              // the animation thread was writing the pose
    Torn,              // the pose array changed while it was copied
    TableTooSmall,     // parent table shorter than the bone count
    MapBad,            // global-to-rig map header empty or out of range
    HeadMissing,       // global ID 7 not in the map, or its value out of range
    PelvisMissing,     // global ID 1 likewise
    BadBone,           // a bone on the chain has a non-unit quaternion, or a parent index out of range
    ChainNoPelvis,     // the head's parent chain does not pass the pelvis
    IdentityRig,       // every bone at the origin, or head at the pelvis
    NotFinite,
    ImplausibleHeight, // head below the pelvis, or pelvis to head not a torso length
    ImplausibleOffset, // model head over 10 m out, or world head outside the box around the foot
    Fault,             // an access violation inside the read, caught
    // Skeleton only (TryGetSkeleton, PlaceSkeleton); a head read never returns these.
    ChestMissing,      // neither global ID 4 nor 3 in the map, or its chain bad
    JointTooFar,       // a joint over 2.5 m from the pelvis (model space) or from the foot (world)
    ImplausibleFigure, // head to the farther foot not a body length
    Count,
};

const char* BoneFailName(BoneFail p_Fail);

using BoneFailCounts = std::array<int, static_cast<size_t>(BoneFail::Count)>;

// Page checks made by the reader, counted until the next BeginFrame.
struct BoneReadStats {
    uint32_t m_Calls = 0;          // TryGetHeadBone calls
    uint32_t m_Copies = 0;         // checked copies (block reads, bulk copies, map reads)
    uint32_t m_PageQueries = 0;    // K32QueryWorkingSetEx calls
    uint32_t m_VirtualQueries = 0; // VirtualQuery calls, at most c_BoneVirtualQueryBudget a frame
    uint32_t m_SkeletonCalls = 0;  // TryGetSkeleton calls (not in m_Calls, which the aimbot reports as head reads)
    uint32_t m_PoseCopies = 0;     // bulk pose copies (a skeleton read that reuses a head read's pose adds none)
};

// The stick figure's joints. Global bone IDs (docs/specs/bone-data-research.md table A, BoneId_Enum) in BoneRead.cpp.
enum class SkeletonJoint : uint8_t {
    Pelvis,
    Chest,
    Neck,
    Head,
    LeftUpperArm,
    LeftForearm,
    LeftHand,
    RightUpperArm,
    RightForearm,
    RightHand,
    LeftThigh,
    LeftCalf,
    LeftFoot,
    RightThigh,
    RightCalf,
    RightFoot,
    Count,
};

constexpr size_t c_SkeletonJointCount = static_cast<size_t>(SkeletonJoint::Count);

// Joint positions, model space (metres, Z up, origin at the actor's foot) or world space. Plain values only. Pelvis,
// chest and head are always present in a pose a call returned; any other joint the rig lacks has its bit clear.
struct SkeletonPose {
    std::array<SVector3, c_SkeletonJointCount> m_Joints {};
    uint32_t m_Present = 0; // bit i set: m_Joints[i] is valid

    bool Has(SkeletonJoint p_Joint) const { return (m_Present >> static_cast<uint32_t>(p_Joint) & 1u) != 0; }
};

// World positions of a model pose under p_World (the actor's m_mTransform), with the world sanity tests: matrix and
// joints finite, the head in the head read's box around the foot, every joint within 2.5 m of the foot. Plain maths,
// no memory read. A stored pose goes through this again on each later frame, so it follows the actor's root.
BoneFail PlaceSkeleton(const SkeletonPose& p_Model, const SMatrix43& p_World, SkeletonPose& p_Out);

// Game thread only. Reads the head bone of one NPC through plain, checked memory reads: no game call, no write, no
// pointer kept after a call returns. All buffers are members of fixed size.
class BoneReader {
public:
    // Once, at engine init. Reads the exe's PE timestamp through a checked read: any build but 0x6B128685 turns every
    // TryGetHeadBone into WrongBuild.
    void Init(uintptr_t p_ModuleBase);
    bool IsRightBuild() const { return m_RightBuild; }
    uint32_t PeTimestamp() const { return m_PeTimestamp; }

    // Once per game frame, before any read: resets the counters and the VirtualQuery budget.
    void BeginFrame();
    const BoneReadStats& FrameStats() const { return m_Frame; }

    // p_Actor: a ZActor address, used only as a number for checked reads (never dereferenced directly). p_World: that
    // actor's m_mTransform this frame. True only if every check and sanity test passed; then p_Head is the head joint
    // in world space (metres, Z up). Never throws; an access violation inside is caught and reported as Fault.
    bool TryGetHeadBone(uintptr_t p_Actor, const SMatrix43& p_World, SVector3& p_Head, BoneFail& p_Why);

    // The stick figure of one actor: the same chain and checks as TryGetHeadBone, then the other joints, their tests,
    // PlaceSkeleton, and a torn guard over the whole pose. If the last read this frame was a good head read of the
    // same actor, its pose copy is reused (no second bulk copy); a torn result on that reused copy is read once more
    // fresh. True only if every test passed; then p_Model and p_World hold the pose. Never throws.
    bool TryGetSkeleton(
        uintptr_t p_Actor, const SMatrix43& p_World, SkeletonPose& p_Model, SkeletonPose& p_WorldPose, BoneFail& p_Why
    );

    // Actor whose pose the reader holds from a good head read this frame, else 0. The skeleton pass reads it first.
    uintptr_t ReusableActor() const { return m_MemoValid && m_MemoFrame == m_FrameSerial ? m_MemoActor : 0; }

    struct Entry {
        float m_Rot[4]; // quaternion x, y, z, w
        float m_Pos[4]; // x, y, z, pad (ignored)
    };

    static constexpr size_t c_MaxBones = 400;

private:
    struct MapView {
        uintptr_t m_Buckets;
        uintptr_t m_Nodes;
        uint32_t m_BucketCount;
    };

    // What Load found, valid until the next Load. Addresses are numbers for checked reads only.
    struct Rig {
        uintptr_t m_Network = 0;
        uintptr_t m_X = 0;
        uintptr_t m_Begin = 0;
        uintptr_t m_End = 0;
        int32_t m_Count = 0;
        MapView m_Map {};
    };

    // Model-space head and pelvis from the copies, after the torso tests.
    struct Torso {
        SVector3 m_Head;
        SVector3 m_Pelvis;
        int32_t m_HeadIndex = -1;
        int32_t m_PelvisIndex = -1;
    };

    BoneFail Load(uintptr_t p_Actor);
    BoneFail CheckTorso(Torso& p_Torso);
    BoneFail CheckStillWhole();
    BoneFail Read(uintptr_t p_Actor, const SMatrix43& p_World, SVector3& p_Head);
    BoneFail ReadGuarded(uintptr_t p_Actor, const SMatrix43& p_World, SVector3* p_Head);
    BoneFail ReadSkeleton(
        uintptr_t p_Actor, const SMatrix43& p_World, bool p_Reuse, SkeletonPose& p_Model, SkeletonPose& p_WorldPose
    );
    BoneFail ReadSkeletonGuarded(
        uintptr_t p_Actor, const SMatrix43* p_World, bool p_Reuse, SkeletonPose* p_Model, SkeletonPose* p_WorldPose
    );
    bool Copy(uintptr_t p_Address, void* p_Out, size_t p_Size);
    struct Range {
        uintptr_t m_Address;
        size_t m_Size;
    };

    bool IsKnownPage(uintptr_t p_Page) const;
    void AskAhead(std::initializer_list<Range> p_Ranges);
    bool CheckPages(uintptr_t p_Address, size_t p_Size);
    BoneFail LookUp(const MapView& p_Map, int32_t p_Id, int32_t p_Count, BoneFail p_Missing, int32_t& p_Index);

    uintptr_t m_Base = 0;
    uint32_t m_PeTimestamp = 0;
    bool m_RightBuild = false;
    BoneReadStats m_Frame;
    uint32_t m_VirtualQueriesLeft = 0;
    uint32_t m_FrameSerial = 0; // BeginFrame count

    Rig m_Rig;
    // The last good head read's actor and frame. Cleared by every Load: the buffers then hold another read.
    bool m_MemoValid = false;
    uintptr_t m_MemoActor = 0;
    uint32_t m_MemoFrame = 0;

    // Pages already checked during the current call, so re-reads (torn guard, the second map lookup) cost no syscall.
    std::array<uintptr_t, 24> m_Pages {};
    size_t m_PageCount = 0;

    std::array<Entry, c_MaxBones> m_Pose {};
    std::array<int32_t, c_MaxBones> m_Parents {};
    std::array<Entry, c_MaxBones> m_PoseAgain {}; // skeleton torn guard: the pose copied a second time
};
