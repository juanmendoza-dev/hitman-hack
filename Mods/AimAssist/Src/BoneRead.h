#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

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
};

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

    BoneFail Read(uintptr_t p_Actor, const SMatrix43& p_World, SVector3& p_Head);
    BoneFail ReadGuarded(uintptr_t p_Actor, const SMatrix43& p_World, SVector3* p_Head);
    bool Copy(uintptr_t p_Address, void* p_Out, size_t p_Size);
    bool CheckPages(uintptr_t p_Address, size_t p_Size);
    BoneFail LookUp(const MapView& p_Map, int32_t p_Id, int32_t p_Count, BoneFail p_Missing, int32_t& p_Index);

    uintptr_t m_Base = 0;
    uint32_t m_PeTimestamp = 0;
    bool m_RightBuild = false;
    BoneReadStats m_Frame;
    uint32_t m_VirtualQueriesLeft = 0;

    // Pages already checked during the current call, so re-reads (torn guard, the second map lookup) cost no syscall.
    std::array<uintptr_t, 24> m_Pages {};
    size_t m_PageCount = 0;

    std::array<Entry, c_MaxBones> m_Pose {};
    std::array<int32_t, c_MaxBones> m_Parents {};
};
