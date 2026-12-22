#include "BoneRead.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

#include <intrin.h>

#include <Windows.h>
#include <Psapi.h>

// Head bone read, ported from Mods/BoneProbe (branch bonememprobe3, ebfcb510) and
// docs/specs/bone-head-index-research.md (pass 2, HITMAN3.exe 3.300.1.0). The chain, the vtables, the busy and torn
// guard, the map lookup and the conjugate rotation are the probe's, which the user saw line up in game. What changed:
// each object is read as one block instead of field by field, and pages checked once in a call are not checked again,
// so one NPC costs about 12 page checks instead of the probe's 30 or more.
namespace {
    constexpr uint32_t c_ExpectedPeTimestamp = 0x6B128685;

    // RVAs from the module base (RTTI vtables, research pass 1 and 2, probe constants).
    constexpr uintptr_t c_RvaIMorphemeEntityVtable = 0x1F3EBB8;
    constexpr uintptr_t c_RvaMorphemeEntityVtable = 0x1F3EC80;
    constexpr uintptr_t c_RvaNetworkVtable = 0x1F37370;
    constexpr uintptr_t c_RvaBoneDataVtable = 0x1F12268;

    constexpr uintptr_t c_ActorMorphemeIface = 0x90;    // ZHM5BaseCharacter m_pMorphemeEntity.m_pInterfaceRef
    constexpr uintptr_t c_EntityIMorphemeOffset = 0x88; // IMorphemeEntity subobject inside ZMorphemeEntity
    constexpr uintptr_t c_EntityBoneData = 0xE0;
    constexpr uintptr_t c_EntityNetwork = 0x150;
    constexpr size_t c_EntityBlock = 0x158;             // entity [0, 0x158): vtable, iface vtable, bd, network

    constexpr uintptr_t c_NetworkX = 0x18;
    constexpr size_t c_NetworkBlock = 0x20;

    constexpr uintptr_t c_XBlockStart = 0x10C;          // busy flag (int32), then array begin and end
    constexpr size_t c_XBlock = 0x14;
    constexpr size_t c_XBusy = 0x0, c_XBegin = 0x4, c_XEnd = 0xC; // within the X block

    constexpr uintptr_t c_BoneDataParentBegin = 0x78;
    constexpr uintptr_t c_BoneDataParentEnd = 0x80;
    constexpr uintptr_t c_BoneDataCount = 0xB0;
    constexpr uintptr_t c_BoneDataMap = 0x128;          // THashMap<int32, int32>, global bone ID -> rig index
    constexpr uintptr_t c_MapCount = 0x0, c_MapBucketCount = 0x8, c_MapBuckets = 0x10, c_MapNodes = 0x18;
    constexpr size_t c_BoneDataBlock = c_BoneDataMap + 0x20;

    constexpr uint32_t c_MapEmpty = 0xFFFFFFFF;
    constexpr uint32_t c_MapMaxCount = 4096;
    constexpr uint32_t c_MapMaxBuckets = 65536;
    constexpr size_t c_MapMaxChain = 64;
    constexpr uint32_t c_MapMaxNodeIndex = 65536;
    constexpr uintptr_t c_MapNodeSize = 12; // { u32 next; i32 key; i32 value }

    constexpr int32_t c_HeadId = 7;   // GetBoneID("head"), seen in game
    constexpr int32_t c_PelvisId = 1; // research pass 1 table

    constexpr size_t c_MinBones = 20;
    constexpr size_t c_MaxReadBytes = 64 * 1024;
    constexpr uintptr_t c_PageSize = 0x1000;
    constexpr size_t c_MaxReadPages = c_MaxReadBytes / c_PageSize + 1;
    // A page outside the working set needs VirtualQuery, whose cost grows with the region (probe bench: 0.9 ms on 64 MB,
    // 36 ms on 2 GB). At most this many a frame; past it such a page counts as unreadable and the target falls back.
    constexpr uint32_t c_VirtualQueryBudget = 1;

    // Sanity bounds. Model space: metres, Z up, origin at the actor's root (its foot).
    constexpr float c_QuatTolerance = 0.05f;
    constexpr float c_ModelMaxRadius = 10.f;
    constexpr float c_IdentityEpsilon = 1e-4f; // a bone position this close to the origin counts as "at the origin"
    constexpr float c_HeadPelvisMinDistance = 0.01f;
    // Pelvis joint to head joint, 3D. The probe's band was 0.45 to 0.85 m (adult sitting height 0.80 to 0.98 m, less
    // about 0.12 to 0.18 m crown to head joint and 0.08 to 0.12 m seat to pelvis joint); the research's standing NPC had
    // a pelvis at 0.94 m and a chain of about 0.6 m. Widened by 5 cm each side because this one rejects. It holds in any
    // posture: a spine bend changes the direction, not much the length.
    constexpr float c_TorsoMin = 0.40f, c_TorsoMax = 0.90f;
    // Head below the pelvis by more than this: a flipped or garbage pose. Not 0, so an NPC lying flat (head and pelvis
    // at about the same height) still passes. A guess; no lying NPC was measured.
    constexpr float c_HeadBelowPelvisMax = 0.10f;
    // World head against the actor's foot (m_mTransform.Trans). Standing head joint about 1.6 m, seated about 1.2 m
    // (probe bands), crouched lower, lying about 0.1 m; the top is a tall NPC plus margin. A bone array in another space
    // lands outside this box. The lower bound is below the spec's 0.2 m so lying NPCs pass (a guess, unmeasured).
    constexpr float c_HeadMinAboveFoot = 0.05f, c_HeadMaxAboveFoot = 2.2f;
    constexpr float c_HeadMaxHorizontal = 1.2f;

    // Skeleton. Global bone IDs from docs/specs/bone-data-research.md table A (= the SDK's BoneId_Enum), the ones the
    // research's pass 2 section 3 lists for a skeleton. Pelvis (1) and head (7) come from the head read's own lookups.
    // Chest: spine2 (4), else spine1 (3). Neck: neck (5), else neck1 (6). The second ID is tried only when the first is
    // not in the map.
    struct JointIds {
        SkeletonJoint m_Joint;
        int32_t m_Ids[2];
    };

    constexpr JointIds c_JointIds[] = {
        { SkeletonJoint::Chest, { 4, 3 } },
        { SkeletonJoint::Neck, { 5, 6 } },
        { SkeletonJoint::LeftUpperArm, { 25, 0 } },
        { SkeletonJoint::LeftForearm, { 29, 0 } },
        { SkeletonJoint::LeftHand, { 33, 0 } },
        { SkeletonJoint::RightUpperArm, { 50, 0 } },
        { SkeletonJoint::RightForearm, { 54, 0 } },
        { SkeletonJoint::RightHand, { 58, 0 } },
        { SkeletonJoint::LeftThigh, { 8, 0 } },
        { SkeletonJoint::LeftCalf, { 12, 0 } },
        { SkeletonJoint::LeftFoot, { 13, 0 } },
        { SkeletonJoint::RightThigh, { 16, 0 } },
        { SkeletonJoint::RightCalf, { 20, 0 } },
        { SkeletonJoint::RightFoot, { 21, 0 } },
    };
    static_assert(std::size(c_JointIds) == c_SkeletonJointCount - 2, "every joint but pelvis and head");
    static_assert(c_SkeletonJointCount <= 32, "m_Present is 32 bits");

    // LookUp's "not in the map" for an optional joint: never returned by anything else.
    constexpr BoneFail c_JointAbsent = BoneFail::Count;

    // A hand at full reach is about 0.8 m from the shoulder and 1.3 m from the pelvis; a foot about 1 m. 2.5 m is the
    // prompt's bound: only a joint from another space or a broken chain gets that far.
    constexpr float c_JointMaxFromPelvis = 2.5f;
    // World: no joint more than 2.5 m from the actor's foot (m_mTransform.Trans). A raised hand on a standing NPC is
    // about 2.1 m up.
    constexpr float c_JointMaxFromFoot = 2.5f;
    // Head joint to the farther foot, 3D (not height, so a lying NPC passes): standing about 1.5 m, seated about 1.1,
    // crouched about 0.8, lying about 1.5. Bounds are guesses with margin; none were measured in game.
    constexpr float c_FigureMin = 0.5f, c_FigureMax = 2.4f;

    constexpr DWORD c_ReadableProtect = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
        PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

    bool IsReadableProtect(DWORD p_Protect) {
        return (p_Protect & (PAGE_GUARD | PAGE_NOCACHE)) == 0 && (p_Protect & 0xFF & c_ReadableProtect) != 0;
    }

    // Non-null and inside the x64 user range. Anything else is not even asked about.
    bool IsUserAddress(uintptr_t p_Address) {
        return p_Address >= 0x10000 && p_Address <= 0x7FFFFFFEFFFF;
    }

    void Prefetch(uintptr_t p_Address, size_t p_Size) {
        for (size_t i = 0; i < p_Size; i += 64) {
            _mm_prefetch(reinterpret_cast<const char*>(p_Address + i), _MM_HINT_T0);
        }
    }

    template <class T>
    T At(const uint8_t* p_Block, size_t p_Offset) {
        T s_Value;
        std::memcpy(&s_Value, p_Block + p_Offset, sizeof(T));
        return s_Value;
    }

    constexpr uint32_t Fnv1a32(int32_t p_Key) {
        const auto s_Key = static_cast<uint32_t>(p_Key);
        uint32_t s_Hash = 0x811C9DC5;

        for (int b = 0; b < 4; ++b) {
            s_Hash ^= (s_Key >> (8 * b)) & 0xFF;
            s_Hash *= 0x01000193;
        }

        return s_Hash;
    }

    // The hashes the game inlines (research row "map hash").
    static_assert(Fnv1a32(7) == 0x5B1137E2 && Fnv1a32(4) == 0x0AE4F8D1 && Fnv1a32(5) == 0xBAB8B9C0);
    static_assert(Fnv1a32(13) == 0x3C1AB248 && Fnv1a32(21) == 0xBD7CAAD0);

    // ---- Maths ----
    // Conventions (research section 4, emulated from the game's own SSE code):
    // - Entry: rot = quaternion (x, y, z, w), pos = (x, y, z, pad); pad ignored. pose[i] is relative to its parent.
    // - Model position of bone i: p = pos[i], then for each ancestor a, stopping at parent <= 0 (bone 0 is the identity
    //   root): p = RotConj(rot[a], p) + pos[a], where RotConj is rotate(conj(q), v), as the game computes it.
    // - World, row vectors: world = p.x * W.XAxis + p.y * W.YAxis + p.z * W.ZAxis + W.Trans, W = the actor's
    //   m_mTransform (the frame the probe's overlay used and the user saw line up).
    // - Metres, Z up. Assumed valid by the callers: n in [20, 400], m_Pose and m_Parents [0, n) copied this call. Every
    //   index, parent value and float is checked here.
    struct V3 {
        float x, y, z;
    };

    constexpr V3 Add(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    constexpr V3 Sub(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    constexpr V3 Scale(V3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
    constexpr V3 Cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    constexpr bool Near(float a, float b) { return a - b < 1e-5f && b - a < 1e-5f; }

    // rotate(conj(q), v), literally as the game computes it: c = 2 * cross(v, u); v + w * c + cross(c, u).
    constexpr V3 RotConj(const float* q, V3 v) {
        const V3 u { q[0], q[1], q[2] };
        const V3 c = Scale(Cross(v, u), 2.f);
        return Add(Add(v, Scale(c, q[3])), Cross(c, u));
    }

    // 90 degrees about z applied to x: the conjugate gives -y (plain rotate would give +y).
    constexpr float c_TestQuat[4] = { 0.f, 0.f, 0.70710678f, 0.70710678f };
    static_assert(Near(RotConj(c_TestQuat, { 1.f, 0.f, 0.f }).x, 0.f) && Near(RotConj(c_TestQuat, { 1.f, 0.f, 0.f }).y, -1.f));

    bool IsFinite(V3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
    bool IsFinite(const SVector3& p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
    float Length(V3 p) { return std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z); }
    V3 ToV3(const SVector3& p) { return { p.x, p.y, p.z }; }
    SVector3 ToSVector3(V3 p) { return SVector3(p.x, p.y, p.z); }

    V3 ToWorld(const SMatrix43& w, V3 p) {
        return Add(
            Add(Scale(ToV3(w.XAxis), p.x), Scale(ToV3(w.YAxis), p.y)), Add(Scale(ToV3(w.ZAxis), p.z), ToV3(w.Trans))
        );
    }

    bool IsSaneEntry(const BoneReader::Entry& p_Entry) {
        const float* q = p_Entry.m_Rot;

        for (size_t i = 0; i < 4; ++i) {
            if (!std::isfinite(q[i])) {
                return false;
            }
        }

        for (size_t i = 0; i < 3; ++i) {
            if (!std::isfinite(p_Entry.m_Pos[i])) {
                return false;
            }
        }

        return std::fabs(std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]) - 1.f) <= c_QuatTolerance;
    }

    // Model-space position of bone p_Index from the local copies. The walk is capped at n steps; p_PassesPelvis is set
    // when p_Pelvis is one of the ancestors.
    BoneFail ModelPosition(
        const BoneReader::Entry* p_Pose, const int32_t* p_Parents, int32_t n, int32_t p_Index, int32_t p_Pelvis,
        V3& p_Out, bool& p_PassesPelvis
    ) {
        p_PassesPelvis = false;

        if (p_Index <= 0 || p_Index >= n || !IsSaneEntry(p_Pose[p_Index])) {
            return BoneFail::BadBone;
        }

        const float* s_Pos = p_Pose[p_Index].m_Pos;
        V3 p { s_Pos[0], s_Pos[1], s_Pos[2] };
        int32_t s_Current = p_Index;

        for (int32_t s_Depth = 0;; ++s_Depth) {
            const int32_t s_Parent = p_Parents[s_Current];

            if (s_Parent <= 0) {
                break;
            }

            if (s_Parent >= n || s_Depth >= n || !IsSaneEntry(p_Pose[s_Parent])) {
                return BoneFail::BadBone;
            }

            p_PassesPelvis = p_PassesPelvis || s_Parent == p_Pelvis;

            const BoneReader::Entry& a = p_Pose[s_Parent];
            p = Add(RotConj(a.m_Rot, p), { a.m_Pos[0], a.m_Pos[1], a.m_Pos[2] });
            s_Current = s_Parent;
        }

        p_Out = p;
        return IsFinite(p) ? BoneFail::None : BoneFail::NotFinite;
    }

    // The head read's world tests: matrix finite, world head finite, and inside the box around the foot.
    BoneFail PlaceHead(const SMatrix43& p_World, V3 p_HeadModel, V3& p_Out) {
        if (!IsFinite(p_World.XAxis) || !IsFinite(p_World.YAxis) || !IsFinite(p_World.ZAxis) ||
            !IsFinite(p_World.Trans)) {
            return BoneFail::NotFinite;
        }

        const V3 s_World = ToWorld(p_World, p_HeadModel);

        if (!IsFinite(s_World)) {
            return BoneFail::NotFinite;
        }

        const V3 s_FromFoot = Sub(s_World, ToV3(p_World.Trans));

        if (!(std::sqrt(s_FromFoot.x * s_FromFoot.x + s_FromFoot.y * s_FromFoot.y) < c_HeadMaxHorizontal) ||
            !(s_FromFoot.z >= c_HeadMinAboveFoot) || !(s_FromFoot.z <= c_HeadMaxAboveFoot)) {
            return BoneFail::ImplausibleOffset;
        }

        p_Out = s_World;
        return BoneFail::None;
    }
}

const char* BoneFailName(BoneFail p_Fail) {
    switch (p_Fail) {
        case BoneFail::None: return "ok";
        case BoneFail::Disabled: return "head bone off";
        case BoneFail::NotRead: return "not read (over 16 bone reads this frame)";
        case BoneFail::WrongBuild: return "wrong game build";
        case BoneFail::NullPointer: return "null pointer";
        case BoneFail::Unreadable: return "unreadable memory";
        case BoneFail::VtableMismatch: return "vtable mismatch";
        case BoneFail::CountMismatch: return "bone count mismatch";
        case BoneFail::Busy: return "pose busy";
        case BoneFail::Torn: return "pose torn";
        case BoneFail::TableTooSmall: return "parent table too small";
        case BoneFail::MapBad: return "bone map empty or bad";
        case BoneFail::HeadMissing: return "head ID missing";
        case BoneFail::PelvisMissing: return "pelvis ID missing";
        case BoneFail::BadBone: return "bad bone on the chain";
        case BoneFail::ChainNoPelvis: return "chain does not reach pelvis";
        case BoneFail::IdentityRig: return "identity or empty rig";
        case BoneFail::NotFinite: return "not finite";
        case BoneFail::ImplausibleHeight: return "implausible height";
        case BoneFail::ImplausibleOffset: return "implausible offset";
        case BoneFail::Fault: return "fault (caught)";
        case BoneFail::ChestMissing: return "chest ID missing";
        case BoneFail::JointTooFar: return "joint over 2.5 m out";
        case BoneFail::ImplausibleFigure: return "head to foot not a body length";
        default: return "?";
    }
}

void BoneReader::Init(uintptr_t p_ModuleBase) {
    m_Base = p_ModuleBase;
    m_RightBuild = false;
    m_PeTimestamp = 0;
    m_PageCount = 0;
    m_VirtualQueriesLeft = 2;

    int32_t s_PeOffset = 0;

    if (Copy(p_ModuleBase + 0x3C, &s_PeOffset, sizeof(s_PeOffset)) && s_PeOffset > 0 && s_PeOffset < 0x1000 &&
        Copy(p_ModuleBase + s_PeOffset + 8, &m_PeTimestamp, sizeof(m_PeTimestamp))) {
        m_RightBuild = m_PeTimestamp == c_ExpectedPeTimestamp;
    }

    m_Frame = BoneReadStats {};
    m_VirtualQueriesLeft = c_VirtualQueryBudget;
}

void BoneReader::BeginFrame() {
    ++m_FrameSerial;
    m_Frame = BoneReadStats {};
    m_VirtualQueriesLeft = c_VirtualQueryBudget;
}

bool BoneReader::IsKnownPage(uintptr_t p_Page) const {
    for (size_t i = 0; i < m_PageCount; ++i) {
        if (m_Pages[i] == p_Page) {
            return true;
        }
    }

    return false;
}

// True if every page of [p_Address, p_Address + p_Size) is committed and readable. The probe's cheap check: one
// K32QueryWorkingSetEx call for the pages not yet checked in this call (0.4 us flat in the probe's bench). A page it
// reports as valid must have readable protection, with no guard or no-cache. A page it reports as not valid is outside
// the working set (guard, no-access, reserved, never touched, or trimmed); only then VirtualQuery decides, with the same
// rule, within the frame's budget.
bool BoneReader::CheckPages(uintptr_t p_Address, size_t p_Size) {
    if (!IsUserAddress(p_Address) || p_Size == 0 || p_Size > c_MaxReadBytes || p_Address + p_Size < p_Address ||
        !IsUserAddress(p_Address + p_Size - 1)) {
        return false;
    }

    const uintptr_t s_First = p_Address & ~(c_PageSize - 1);
    const uintptr_t s_Last = (p_Address + p_Size - 1) & ~(c_PageSize - 1);
    std::array<PSAPI_WORKING_SET_EX_INFORMATION, c_MaxReadPages> s_Info; // only the entries asked about are set
    size_t s_Asked = 0;

    for (uintptr_t s_Page = s_First; s_Page <= s_Last && s_Asked < s_Info.size(); s_Page += c_PageSize) {
        if (!IsKnownPage(s_Page)) {
            s_Info[s_Asked++] = { reinterpret_cast<void*>(s_Page), {} };
        }
    }

    if (s_Asked == 0) {
        return true;
    }

    ++m_Frame.m_PageQueries;

    if (!K32QueryWorkingSetEx(
        GetCurrentProcess(), s_Info.data(), static_cast<DWORD>(s_Asked * sizeof(PSAPI_WORKING_SET_EX_INFORMATION))
    )) {
        return false;
    }

    for (size_t i = 0; i < s_Asked; ++i) {
        const auto& s_Attributes = s_Info[i].VirtualAttributes;

        if (s_Attributes.Valid) {
            if (!IsReadableProtect(static_cast<DWORD>(s_Attributes.Win32Protection))) {
                return false;
            }
        }
        else {
            if (m_VirtualQueriesLeft == 0) {
                return false;
            }

            --m_VirtualQueriesLeft;
            ++m_Frame.m_VirtualQueries;

            MEMORY_BASIC_INFORMATION s_Region {};

            if (VirtualQuery(s_Info[i].VirtualAddress, &s_Region, sizeof(s_Region)) == 0 ||
                s_Region.State != MEM_COMMIT || !IsReadableProtect(s_Region.Protect)) {
                return false;
            }
        }

        if (m_PageCount < m_Pages.size()) {
            m_Pages[m_PageCount++] = reinterpret_cast<uintptr_t>(s_Info[i].VirtualAddress);
        }
    }

    return true;
}

// Asks about the pages of several ranges in one call, which costs little more than asking about one page. Only a page
// that passes CheckPages' own test (valid, readable protection, no guard or no-cache) is noted as checked. Any other is
// left alone: the Copy that needs it asks again and decides, VirtualQuery budget included. So this never turns a page
// down or lets one through that CheckPages would not.
void BoneReader::AskAhead(std::initializer_list<Range> p_Ranges) {
    std::array<PSAPI_WORKING_SET_EX_INFORMATION, 16> s_Info; // only the entries asked about are set
    size_t s_Asked = 0;

    for (const Range& s_Range : p_Ranges) {
        if (!IsUserAddress(s_Range.m_Address) || s_Range.m_Size == 0 || s_Range.m_Size > c_MaxReadBytes ||
            !IsUserAddress(s_Range.m_Address + s_Range.m_Size - 1)) {
            continue;
        }

        const uintptr_t s_Last = (s_Range.m_Address + s_Range.m_Size - 1) & ~(c_PageSize - 1);

        for (uintptr_t s_Page = s_Range.m_Address & ~(c_PageSize - 1); s_Page <= s_Last && s_Asked < s_Info.size();
             s_Page += c_PageSize) {
            if (!IsKnownPage(s_Page)) {
                s_Info[s_Asked++] = { reinterpret_cast<void*>(s_Page), {} };
            }
        }
    }

    if (s_Asked == 0) {
        return;
    }

    ++m_Frame.m_PageQueries;

    if (!K32QueryWorkingSetEx(
        GetCurrentProcess(), s_Info.data(), static_cast<DWORD>(s_Asked * sizeof(PSAPI_WORKING_SET_EX_INFORMATION))
    )) {
        return;
    }

    for (size_t i = 0; i < s_Asked && m_PageCount < m_Pages.size(); ++i) {
        const auto& s_Attributes = s_Info[i].VirtualAttributes;

        if (s_Attributes.Valid && IsReadableProtect(static_cast<DWORD>(s_Attributes.Win32Protection))) {
            m_Pages[m_PageCount++] = reinterpret_cast<uintptr_t>(s_Info[i].VirtualAddress);
        }
    }
}

bool BoneReader::Copy(uintptr_t p_Address, void* p_Out, size_t p_Size) {
    ++m_Frame.m_Copies;

    if (!CheckPages(p_Address, p_Size)) {
        return false;
    }

    std::memcpy(p_Out, reinterpret_cast<const void*>(p_Address), p_Size);
    return true;
}

// Global ID -> rig index through the map (research section 3), checked reads, chain capped. The game's own lookup at
// 0x10FD0B0 is never called: it dereferences null on a miss. p_BucketCount is checked non-zero by the caller.
BoneFail BoneReader::LookUp(const MapView& p_Map, int32_t p_Id, int32_t p_Count, BoneFail p_Missing, int32_t& p_Index) {
    if (p_Map.m_BucketCount == 0) {
        return BoneFail::MapBad;
    }

    uint32_t s_Node = 0;

    if (!Copy(p_Map.m_Buckets + 4ull * (Fnv1a32(p_Id) % p_Map.m_BucketCount), &s_Node, sizeof(s_Node))) {
        return BoneFail::Unreadable;
    }

    for (size_t s_Steps = 0; s_Node != c_MapEmpty; ++s_Steps) {
        if (s_Steps >= c_MapMaxChain || s_Node > c_MapMaxNodeIndex) {
            return BoneFail::MapBad;
        }

        uint8_t s_Entry[c_MapNodeSize];

        if (!Copy(p_Map.m_Nodes + c_MapNodeSize * s_Node, s_Entry, sizeof(s_Entry))) {
            return BoneFail::Unreadable;
        }

        if (At<int32_t>(s_Entry, 4) == p_Id) {
            const int32_t s_Value = At<int32_t>(s_Entry, 8);

            // 0 is the root, never a real joint.
            if (s_Value <= 0 || s_Value >= p_Count) {
                return p_Missing;
            }

            p_Index = s_Value;
            return BoneFail::None;
        }

        s_Node = At<uint32_t>(s_Entry, 0);
    }

    return p_Missing;
}

// The chain from the actor to the pose and parent copies and the map header (research sections 2 and 3), shared by the
// head and skeleton reads. Every Load overwrites the buffers, so it ends any reuse of an earlier head read's pose.
BoneFail BoneReader::Load(uintptr_t p_Actor) {
    m_MemoValid = false;
    m_Rig = Rig {};

    if (!m_RightBuild) {
        return BoneFail::WrongBuild;
    }

    if (p_Actor == 0) {
        return BoneFail::NullPointer;
    }

    m_PageCount = 0;

    // Actor -> IMorphemeEntity interface -> ZMorphemeEntity: its vtable, the interface's vtable, bone data and network.
    uintptr_t s_Iface = 0;

    if (!Copy(p_Actor + c_ActorMorphemeIface, &s_Iface, sizeof(s_Iface))) {
        return BoneFail::Unreadable;
    }

    if (s_Iface == 0) {
        return BoneFail::NullPointer;
    }

    const uintptr_t s_Entity = s_Iface - c_EntityIMorphemeOffset;
    uint8_t s_EntityBlock[c_EntityBlock];

    if (s_Iface < c_EntityIMorphemeOffset || !Copy(s_Entity, s_EntityBlock, sizeof(s_EntityBlock))) {
        return BoneFail::Unreadable;
    }

    if (At<uintptr_t>(s_EntityBlock, 0) != m_Base + c_RvaMorphemeEntityVtable ||
        At<uintptr_t>(s_EntityBlock, c_EntityIMorphemeOffset) != m_Base + c_RvaIMorphemeEntityVtable) {
        return BoneFail::VtableMismatch;
    }

    const auto s_BoneData = At<uintptr_t>(s_EntityBlock, c_EntityBoneData);
    const auto s_Network = At<uintptr_t>(s_EntityBlock, c_EntityNetwork);

    if (s_BoneData == 0 || s_Network == 0) {
        return BoneFail::NullPointer;
    }

    uint8_t s_NetworkBlock[c_NetworkBlock];
    uint8_t s_BoneDataBlock[c_BoneDataBlock];

    AskAhead({ { s_Network, sizeof(s_NetworkBlock) }, { s_BoneData, sizeof(s_BoneDataBlock) } });

    if (!Copy(s_Network, s_NetworkBlock, sizeof(s_NetworkBlock)) ||
        !Copy(s_BoneData, s_BoneDataBlock, sizeof(s_BoneDataBlock))) {
        return BoneFail::Unreadable;
    }

    if (At<uintptr_t>(s_NetworkBlock, 0) != m_Base + c_RvaNetworkVtable ||
        At<uintptr_t>(s_BoneDataBlock, 0) != m_Base + c_RvaBoneDataVtable) {
        return BoneFail::VtableMismatch;
    }

    const auto s_X = At<uintptr_t>(s_NetworkBlock, c_NetworkX);

    if (s_X == 0) {
        return BoneFail::NullPointer;
    }

    const auto s_Count = At<uint32_t>(s_BoneDataBlock, c_BoneDataCount);
    const auto s_ParentBegin = At<uintptr_t>(s_BoneDataBlock, c_BoneDataParentBegin);
    const uint8_t* s_Map = s_BoneDataBlock + c_BoneDataMap;
    const MapView s_View {
        At<uintptr_t>(s_Map, c_MapBuckets), At<uintptr_t>(s_Map, c_MapNodes), At<uint32_t>(s_Map, c_MapBucketCount)
    };
    const auto s_MapCount = At<uint32_t>(s_Map, c_MapCount);
    uint8_t s_XBlock[c_XBlock];

    // Nothing read so far is checked yet, but a page can be asked about at any address. Every value is tested below,
    // before the memory it points at is read.
    AskAhead({
        { s_X + c_XBlockStart, sizeof(s_XBlock) },
        { s_ParentBegin, std::min<size_t>(s_Count, c_MaxBones) * sizeof(int32_t) },
        { s_View.m_Buckets, std::min<size_t>(s_View.m_BucketCount, c_MaxBones) * sizeof(uint32_t) },
        { s_View.m_Nodes, std::min<size_t>(s_MapCount, c_MaxBones) * c_MapNodeSize },
    });

    // The joint lookups hop around the map, so its memory is asked for now. A hint, it can't fault.
    Prefetch(s_View.m_Buckets, std::min<size_t>(s_View.m_BucketCount, c_MaxBones) * sizeof(uint32_t));
    Prefetch(s_View.m_Nodes, std::min<size_t>(s_MapCount, c_MaxBones) * c_MapNodeSize);
    Prefetch(s_ParentBegin, std::min<size_t>(s_Count, c_MaxBones) * sizeof(int32_t));

    if (!Copy(s_X + c_XBlockStart, s_XBlock, sizeof(s_XBlock))) {
        return BoneFail::Unreadable;
    }

    // Another thread writes the array while the flag is 1 (the game spins on it at 0xFE50C2).
    if (At<int32_t>(s_XBlock, c_XBusy) == 1) {
        return BoneFail::Busy;
    }

    const auto s_Begin = At<uintptr_t>(s_XBlock, c_XBegin);
    const auto s_End = At<uintptr_t>(s_XBlock, c_XEnd);

    if (s_Begin == 0) {
        return BoneFail::NullPointer;
    }

    if (s_End <= s_Begin || (s_End - s_Begin) % sizeof(Entry) != 0 || (s_End - s_Begin) / sizeof(Entry) != s_Count ||
        s_Count < c_MinBones || s_Count > c_MaxBones) {
        return BoneFail::CountMismatch;
    }

    // One bulk copy of entries [0, n); the entry at n is never read.
    ++m_Frame.m_PoseCopies;

    if (s_Begin % alignof(float) != 0 || !Copy(s_Begin, m_Pose.data(), s_Count * sizeof(Entry))) {
        return BoneFail::Unreadable;
    }

    // Parent table, one bulk copy of [0, n) (the table may be n + 1 long; the extra entry is never read).
    const auto s_ParentEnd = At<uintptr_t>(s_BoneDataBlock, c_BoneDataParentEnd);

    if (s_ParentBegin == 0) {
        return BoneFail::NullPointer;
    }

    if (s_ParentEnd < s_ParentBegin || s_ParentBegin % alignof(int32_t) != 0 ||
        (s_ParentEnd - s_ParentBegin) / sizeof(int32_t) < s_Count) {
        return BoneFail::TableTooSmall;
    }

    if (!Copy(s_ParentBegin, m_Parents.data(), s_Count * sizeof(int32_t))) {
        return BoneFail::Unreadable;
    }

    // Map header from the bone data block.
    if (s_MapCount == 0 || s_MapCount > c_MapMaxCount || s_View.m_BucketCount == 0 ||
        s_View.m_BucketCount > c_MapMaxBuckets || s_View.m_Buckets == 0 || s_View.m_Nodes == 0) {
        return BoneFail::MapBad;
    }

    m_Rig = Rig { s_Network, s_X, s_Begin, s_End, static_cast<int32_t>(s_Count), s_View };
    return BoneFail::None;
}

// Head and pelvis from the copies (map lookups, parent walks), then the model-space torso tests. Needs a good Load.
BoneFail BoneReader::CheckTorso(Torso& p_Torso) {
    const int32_t n = m_Rig.m_Count;
    const MapView& s_View = m_Rig.m_Map;
    int32_t s_Head = -1;
    int32_t s_Pelvis = -1;

    if (const BoneFail s_Fail = LookUp(s_View, c_HeadId, n, BoneFail::HeadMissing, s_Head); s_Fail != BoneFail::None) {
        return s_Fail;
    }

    if (const BoneFail s_Fail = LookUp(s_View, c_PelvisId, n, BoneFail::PelvisMissing, s_Pelvis);
        s_Fail != BoneFail::None) {
        return s_Fail;
    }

    // From here on only the local copies are used.
    V3 s_HeadModel {};
    V3 s_PelvisModel {};
    bool s_HeadPassesPelvis = false;
    bool s_Unused = false;

    if (const BoneFail s_Fail =
            ModelPosition(m_Pose.data(), m_Parents.data(), n, s_Head, s_Pelvis, s_HeadModel, s_HeadPassesPelvis);
        s_Fail != BoneFail::None) {
        return s_Fail;
    }

    if (!s_HeadPassesPelvis) {
        return BoneFail::ChainNoPelvis;
    }

    if (const BoneFail s_Fail =
            ModelPosition(m_Pose.data(), m_Parents.data(), n, s_Pelvis, s_Pelvis, s_PelvisModel, s_Unused);
        s_Fail != BoneFail::None) {
        return s_Fail;
    }

    if (!(Length(s_HeadModel) < c_ModelMaxRadius) || !(Length(s_PelvisModel) < c_ModelMaxRadius)) {
        return BoneFail::ImplausibleOffset;
    }

    bool s_AllAtOrigin = true;

    for (int32_t i = 1; i < n && s_AllAtOrigin; ++i) {
        const float* p = m_Pose[i].m_Pos;
        s_AllAtOrigin = std::fabs(p[0]) < c_IdentityEpsilon && std::fabs(p[1]) < c_IdentityEpsilon &&
            std::fabs(p[2]) < c_IdentityEpsilon;
    }

    const float s_Torso = Length(Sub(s_HeadModel, s_PelvisModel));

    if (s_AllAtOrigin || !(s_Torso > c_HeadPelvisMinDistance)) {
        return BoneFail::IdentityRig;
    }

    if (!(s_HeadModel.z > s_PelvisModel.z - c_HeadBelowPelvisMax) || !(s_Torso >= c_TorsoMin) ||
        !(s_Torso <= c_TorsoMax)) {
        return BoneFail::ImplausibleHeight;
    }

    p_Torso = Torso { ToSVector3(s_HeadModel), ToSVector3(s_PelvisModel), s_Head, s_Pelvis };
    return BoneFail::None;
}

// The probe's torn check: [net+0x18] is still X, the busy flag is not 1, and the array did not move. All these pages
// were checked by Load: no new page query.
BoneFail BoneReader::CheckStillWhole() {
    uintptr_t s_XAfter = 0;
    uint8_t s_XBlockAfter[c_XBlock];

    if (!Copy(m_Rig.m_Network + c_NetworkX, &s_XAfter, sizeof(s_XAfter)) || s_XAfter != m_Rig.m_X ||
        !Copy(m_Rig.m_X + c_XBlockStart, s_XBlockAfter, sizeof(s_XBlockAfter)) ||
        At<int32_t>(s_XBlockAfter, c_XBusy) == 1 || At<uintptr_t>(s_XBlockAfter, c_XBegin) != m_Rig.m_Begin ||
        At<uintptr_t>(s_XBlockAfter, c_XEnd) != m_Rig.m_End) {
        return BoneFail::Torn;
    }

    return BoneFail::None;
}

BoneFail BoneReader::Read(uintptr_t p_Actor, const SMatrix43& p_World, SVector3& p_Head) {
    if (const BoneFail s_Fail = Load(p_Actor); s_Fail != BoneFail::None) {
        return s_Fail;
    }

    Torso s_Torso;

    if (const BoneFail s_Fail = CheckTorso(s_Torso); s_Fail != BoneFail::None) {
        return s_Fail;
    }

    V3 s_World {};

    if (const BoneFail s_Fail = PlaceHead(p_World, ToV3(s_Torso.m_Head), s_World); s_Fail != BoneFail::None) {
        return s_Fail;
    }

    // Torn guard. The probe's check (CheckStillWhole) misses a whole write (flag 0, 1, 0) during the copy, so first the
    // entries the head was built from (its chain, which holds the pelvis's) are read again and must be byte-equal to
    // the copy. All these pages were checked above: no new page query.
    const int32_t n = m_Rig.m_Count;
    int32_t s_Index = s_Torso.m_HeadIndex;

    for (int32_t s_Steps = 0; s_Index > 0 && s_Index < n && s_Steps <= n; ++s_Steps) {
        Entry s_Again;

        if (!Copy(m_Rig.m_Begin + static_cast<uintptr_t>(s_Index) * sizeof(Entry), &s_Again, sizeof(s_Again)) ||
            std::memcmp(&s_Again, &m_Pose[s_Index], sizeof(Entry)) != 0) {
            return BoneFail::Torn;
        }

        s_Index = m_Parents[s_Index];
    }

    if (const BoneFail s_Fail = CheckStillWhole(); s_Fail != BoneFail::None) {
        return s_Fail;
    }

    p_Head = SVector3(s_World.x, s_World.y, s_World.z);
    return BoneFail::None;
}

// MSVC SEH: no objects with destructors may live in this function (C2712), so it only forwards plain data.
BoneFail BoneReader::ReadGuarded(uintptr_t p_Actor, const SMatrix43& p_World, SVector3* p_Head) {
    __try {
        return Read(p_Actor, p_World, *p_Head);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return BoneFail::Fault;
    }
}

bool BoneReader::TryGetHeadBone(uintptr_t p_Actor, const SMatrix43& p_World, SVector3& p_Head, BoneFail& p_Why) {
    ++m_Frame.m_Calls;
    SVector3 s_Head;
    p_Why = ReadGuarded(p_Actor, p_World, &s_Head);

    if (p_Why != BoneFail::None) {
        return false;
    }

    // The buffers now hold this actor's checked pose, until the next Load. A skeleton read of it this frame reuses it.
    m_MemoValid = true;
    m_MemoActor = p_Actor;
    m_MemoFrame = m_FrameSerial;

    p_Head = s_Head;
    return true;
}

// The head read's chain and tests, then the other joints, the figure tests, PlaceSkeleton and a torn guard over the
// whole pose. p_Reuse: the buffers already hold this actor's pose from a good head read this frame (checked by the
// caller through ReusableActor), so Load is skipped.
BoneFail BoneReader::ReadSkeleton(
    uintptr_t p_Actor, const SMatrix43& p_World, bool p_Reuse, SkeletonPose& p_Model, SkeletonPose& p_WorldPose
) {
    if (!p_Reuse) {
        if (const BoneFail s_Fail = Load(p_Actor); s_Fail != BoneFail::None) {
            return s_Fail;
        }
    }

    Torso s_Torso;

    if (const BoneFail s_Fail = CheckTorso(s_Torso); s_Fail != BoneFail::None) {
        return s_Fail;
    }

    const int32_t n = m_Rig.m_Count;
    SkeletonPose s_Model;
    const auto s_Set = [&s_Model](SkeletonJoint p_Joint, V3 p_Position) {
        s_Model.m_Joints[static_cast<size_t>(p_Joint)] = ToSVector3(p_Position);
        s_Model.m_Present |= 1u << static_cast<uint32_t>(p_Joint);
    };

    s_Set(SkeletonJoint::Pelvis, ToV3(s_Torso.m_Pelvis));
    s_Set(SkeletonJoint::Head, ToV3(s_Torso.m_Head));

    // The other joints. A broken map (MapBad, Unreadable) fails the figure. A joint the rig lacks, or whose chain has a
    // bad bone, is left out: its lines are not drawn. The chest is needed (arms and spine hang on it).
    for (const JointIds& s_Joint : c_JointIds) {
        for (const int32_t s_Id : s_Joint.m_Ids) {
            int32_t s_Index = -1;

            if (s_Id <= 0) {
                continue;
            }

            if (const BoneFail s_Fail = LookUp(m_Rig.m_Map, s_Id, n, c_JointAbsent, s_Index); s_Fail == c_JointAbsent) {
                continue;
            }
            else if (s_Fail != BoneFail::None) {
                return s_Fail;
            }

            V3 s_Position {};
            bool s_Unused = false;

            if (ModelPosition(m_Pose.data(), m_Parents.data(), n, s_Index, -1, s_Position, s_Unused) == BoneFail::None) {
                s_Set(s_Joint.m_Joint, s_Position);
            }

            break;
        }
    }

    if (!s_Model.Has(SkeletonJoint::Chest)) {
        return BoneFail::ChestMissing;
    }

    // Model-space figure tests. Every joint near the pelvis; the head a body length from the farther foot.
    const V3 s_Pelvis = ToV3(s_Torso.m_Pelvis);
    const V3 s_Head = ToV3(s_Torso.m_Head);
    float s_HeadToFoot = -1.f;

    for (size_t i = 0; i < c_SkeletonJointCount; ++i) {
        if (!s_Model.Has(static_cast<SkeletonJoint>(i))) {
            continue;
        }

        const V3 s_Joint = ToV3(s_Model.m_Joints[i]);

        if (!(Length(Sub(s_Joint, s_Pelvis)) <= c_JointMaxFromPelvis)) {
            return BoneFail::JointTooFar;
        }

        if (static_cast<SkeletonJoint>(i) == SkeletonJoint::LeftFoot ||
            static_cast<SkeletonJoint>(i) == SkeletonJoint::RightFoot) {
            s_HeadToFoot = std::max(s_HeadToFoot, Length(Sub(s_Head, s_Joint)));
        }
    }

    if (s_HeadToFoot >= 0.f && (!(s_HeadToFoot >= c_FigureMin) || !(s_HeadToFoot <= c_FigureMax))) {
        return BoneFail::ImplausibleFigure;
    }

    SkeletonPose s_World;

    if (const BoneFail s_Fail = PlaceSkeleton(s_Model, p_World, s_World); s_Fail != BoneFail::None) {
        return s_Fail;
    }

    // Torn guard: the whole pose copied again must be byte-equal to the first copy (its pages were checked by Load, so
    // no new page query), then the probe's check. Stronger than re-reading the 16 chains, and one memcpy.
    const size_t s_Bytes = static_cast<size_t>(n) * sizeof(Entry);

    if (!Copy(m_Rig.m_Begin, m_PoseAgain.data(), s_Bytes) || std::memcmp(m_PoseAgain.data(), m_Pose.data(), s_Bytes) != 0) {
        return BoneFail::Torn;
    }

    if (const BoneFail s_Fail = CheckStillWhole(); s_Fail != BoneFail::None) {
        return s_Fail;
    }

    p_Model = s_Model;
    p_WorldPose = s_World;
    return BoneFail::None;
}

// MSVC SEH: plain data only (C2712), as ReadGuarded.
BoneFail BoneReader::ReadSkeletonGuarded(
    uintptr_t p_Actor, const SMatrix43* p_World, bool p_Reuse, SkeletonPose* p_Model, SkeletonPose* p_WorldPose
) {
    __try {
        return ReadSkeleton(p_Actor, *p_World, p_Reuse, *p_Model, *p_WorldPose);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return BoneFail::Fault;
    }
}

bool BoneReader::TryGetSkeleton(
    uintptr_t p_Actor, const SMatrix43& p_World, SkeletonPose& p_Model, SkeletonPose& p_WorldPose, BoneFail& p_Why
) {
    ++m_Frame.m_SkeletonCalls;

    const bool s_Reuse = p_Actor != 0 && ReusableActor() == p_Actor;
    SkeletonPose s_Model;
    SkeletonPose s_World;
    p_Why = ReadSkeletonGuarded(p_Actor, &p_World, s_Reuse, &s_Model, &s_World);

    // The reused copy is older than this call: a write since then reads as torn. One fresh read decides.
    if (p_Why == BoneFail::Torn && s_Reuse) {
        p_Why = ReadSkeletonGuarded(p_Actor, &p_World, false, &s_Model, &s_World);
    }

    if (p_Why != BoneFail::None) {
        return false;
    }

    p_Model = s_Model;
    p_WorldPose = s_World;
    return true;
}

BoneFail PlaceSkeleton(const SkeletonPose& p_Model, const SMatrix43& p_World, SkeletonPose& p_Out) {
    constexpr uint32_t c_Needed = 1u << static_cast<uint32_t>(SkeletonJoint::Pelvis) |
        1u << static_cast<uint32_t>(SkeletonJoint::Chest) | 1u << static_cast<uint32_t>(SkeletonJoint::Head);

    if ((p_Model.m_Present & c_Needed) != c_Needed) {
        return BoneFail::ChestMissing;
    }

    SkeletonPose s_Out;
    V3 s_Head {};

    // The head read's own world tests, so a figure never draws a head the aimbot would reject.
    if (const BoneFail s_Fail = PlaceHead(p_World, ToV3(p_Model.m_Joints[static_cast<size_t>(SkeletonJoint::Head)]), s_Head);
        s_Fail != BoneFail::None) {
        return s_Fail;
    }

    const V3 s_Foot = ToV3(p_World.Trans);

    for (size_t i = 0; i < c_SkeletonJointCount; ++i) {
        if (!p_Model.Has(static_cast<SkeletonJoint>(i))) {
            continue;
        }

        const V3 s_Joint = ToWorld(p_World, ToV3(p_Model.m_Joints[i]));

        if (!IsFinite(s_Joint)) {
            return BoneFail::NotFinite;
        }

        if (!(Length(Sub(s_Joint, s_Foot)) <= c_JointMaxFromFoot)) {
            return BoneFail::JointTooFar;
        }

        s_Out.m_Joints[i] = ToSVector3(s_Joint);
    }

    s_Out.m_Present = p_Model.m_Present;
    p_Out = s_Out;
    return BoneFail::None;
}
