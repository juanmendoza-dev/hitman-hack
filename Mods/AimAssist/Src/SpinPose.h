#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

// The maths of the spin (docs/specs/spin.md), on plain memory. No Windows or SDK types, so tools/spin tests this very
// code against the game's own skinning code off-game.
namespace Spin {
    constexpr uint32_t c_MaxBones = 512;
    constexpr size_t c_TransformBytes = 32; // rotation xyzw, then translation xyzw
    constexpr size_t c_TailBytes = 12;      // one 3-float scale per bone

    // A pose is count + 1 transforms, then the tail if it has one (0xe72f7d..0xe72fc7).
    constexpr size_t PoseBytes(uint32_t p_Count, bool p_HasTail) {
        return (static_cast<size_t>(p_Count) + 1) * c_TransformBytes + (p_HasTail ? p_Count * c_TailBytes : 0);
    }

    // Sine and cosine of half the yaw angle.
    struct HalfYaw {
        float m_Sin;
        float m_Cos;
    };

    inline HalfYaw MakeHalfYaw(float p_Radians) {
        return { std::sin(p_Radians * 0.5f), std::cos(p_Radians * 0.5f) };
    }

    // One bone's local transform followed by the yaw about model Z. The game rotates by the conjugate quaternion, so
    // with y = (0, 0, sin, cos): rotation = rotation * conj(y), position = rotate(y, position). position.w is kept.
    inline void TurnTransform(float* p_Transform, HalfYaw p_Yaw) {
        const float s = p_Yaw.m_Sin;
        const float c = p_Yaw.m_Cos;
        const float x = p_Transform[0];
        const float y = p_Transform[1];
        const float z = p_Transform[2];
        const float w = p_Transform[3];

        p_Transform[0] = x * c - y * s;
        p_Transform[1] = y * c + x * s;
        p_Transform[2] = z * c - w * s;
        p_Transform[3] = w * c + z * s;

        const float s_Sin = 2.f * s * c;
        const float s_Cos = c * c - s * s;
        const float s_X = p_Transform[4];
        const float s_Y = p_Transform[5];

        p_Transform[4] = s_X * s_Cos - s_Y * s_Sin;
        p_Transform[5] = s_X * s_Sin + s_Y * s_Cos;
    }

    // Bone 0 is the only root, and every other parent is in range.
    inline bool HasSingleRoot(const int32_t* p_Parents, uint32_t p_Count) {
        if (p_Count == 0 || p_Parents[0] != -1) {
            return false;
        }

        for (uint32_t i = 1; i < p_Count; ++i) {
            if (p_Parents[i] < 0 || static_cast<uint32_t>(p_Parents[i]) >= p_Count) {
                return false;
            }
        }

        return true;
    }

    // The game sets bone 0's matrix to identity before it composes the rest (0xe71fd0), so turning bone 0 alone moves
    // nothing. Turning bone 0 and its direct children turns everything below them too.
    inline void TurnPose(float* p_Transforms, const int32_t* p_Parents, uint32_t p_Count, HalfYaw p_Yaw) {
        for (uint32_t i = 0; i < p_Count; ++i) {
            if (p_Parents[i] <= 0) {
                TurnTransform(p_Transforms + i * (c_TransformBytes / sizeof(float)), p_Yaw);
            }
        }
    }

    // ---- Look down (docs/specs/anti-aim.md) ----

    // Why 47's head was or wasn't bent.
    enum class PitchResult : uint32_t {
        None, // nothing seen since the tick
        Bent,
        NoMap,
        NoBone,
        BadChain,
        BadPose,
        Fault,
    };

    struct PitchBones {
        int32_t m_Neck; // 0: leave the neck alone, the head takes the whole angle
        int32_t m_Head;
        int32_t m_LeftThigh;
        int32_t m_RightThigh;
    };

    struct Quat {
        float x, y, z, w;
    };

    constexpr Quat Mul(Quat a, Quat b) {
        return {
            a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
        };
    }

    constexpr Quat Conj(Quat q) {
        return { -q.x, -q.y, -q.z, q.w };
    }

    inline Quat RotationOf(const float* p_Transforms, int32_t p_Bone) {
        const float* q = p_Transforms + static_cast<size_t>(p_Bone) * (c_TransformBytes / sizeof(float));
        return { q[0], q[1], q[2], q[3] };
    }

    // The bone's parent, 0 at the top of the chain, -1 if the table is bad. p_Step counts the walk and ends a loop.
    inline int32_t ParentOf(const int32_t* p_Parents, uint32_t p_Count, int32_t p_Bone, uint32_t& p_Step) {
        const int32_t s_Parent = p_Parents[p_Bone];

        if (s_Parent <= 0) {
            return 0;
        }

        return static_cast<uint32_t>(s_Parent) < p_Count && ++p_Step < p_Count ? s_Parent : -1;
    }

    inline bool IsBelow(const int32_t* p_Parents, uint32_t p_Count, int32_t p_Bone, int32_t p_Ancestor) {
        uint32_t s_Step = 0;

        while ((p_Bone = ParentOf(p_Parents, p_Count, p_Bone, s_Step)) > 0) {
            if (p_Bone == p_Ancestor) {
                return true;
            }
        }

        return false;
    }

    // The game's THashMap<int32, int32> from global bone ID to rig index, with BoneRead.cpp's layout and limits.
    struct BoneMapNode {
        uint32_t m_Next;
        int32_t m_Key;
        int32_t m_Value;
    };

    struct BoneMapHeader {
        uint32_t m_Count;
        int32_t m_Free;
        uint32_t m_BucketCount;
        uint32_t m_Pad;
        const uint32_t* m_Buckets;
        const BoneMapNode* m_Nodes;
    };

    static_assert(sizeof(BoneMapNode) == 12 && sizeof(BoneMapHeader) == 0x20);

    constexpr uint32_t HashBoneId(int32_t p_Id) {
        uint32_t s_Hash = 0x811C9DC5;

        for (int b = 0; b < 4; ++b) {
            s_Hash = (s_Hash ^ ((static_cast<uint32_t>(p_Id) >> (8 * b)) & 0xFF)) * 0x01000193;
        }

        return s_Hash;
    }

    static_assert(HashBoneId(7) == 0x5B1137E2 && HashBoneId(5) == 0xBAB8B9C0); // the game's own inlined hashes

    // The rig index of a global bone ID, 0 if it isn't in the map or isn't a joint of this rig.
    inline int32_t FindRigIndex(const BoneMapHeader& p_Map, int32_t p_Id, uint32_t p_BoneCount) {
        constexpr uint32_t c_MaxNode = 65536;
        constexpr int c_MaxChain = 64;
        uint32_t s_Node = p_Map.m_Buckets[HashBoneId(p_Id) % p_Map.m_BucketCount];

        for (int i = 0; i < c_MaxChain && s_Node <= c_MaxNode; ++i) {
            const BoneMapNode s_Entry = p_Map.m_Nodes[s_Node];

            if (s_Entry.m_Key == p_Id) {
                return s_Entry.m_Value > 0 && static_cast<uint32_t>(s_Entry.m_Value) < p_BoneCount ? s_Entry.m_Value : 0;
            }

            s_Node = s_Entry.m_Next;
        }

        return 0;
    }

    // Bent if every bone the look-down needs is there.
    inline PitchResult FindPitchBones(
        const void* p_Map, const int32_t* p_Parents, uint32_t p_Count, PitchBones& p_Bones
    ) {
        const BoneMapHeader s_Map = *static_cast<const BoneMapHeader*>(p_Map);

        if (s_Map.m_Count == 0 || s_Map.m_Count > 4096 || s_Map.m_BucketCount == 0 || s_Map.m_BucketCount > 65536 ||
            s_Map.m_Buckets == nullptr || s_Map.m_Nodes == nullptr) {
            return PitchResult::NoMap;
        }

        // Global IDs, the SDK's BoneId_Enum.
        const auto Find = [&](int32_t p_Id) { return FindRigIndex(s_Map, p_Id, p_Count); };
        p_Bones = { Find(5), Find(7), Find(8), Find(16) };

        if (p_Bones.m_Neck == 0) {
            p_Bones.m_Neck = Find(6);
        }

        if (p_Bones.m_Neck == 0 || p_Bones.m_Head == 0 || p_Bones.m_LeftThigh == 0 || p_Bones.m_RightThigh == 0) {
            return PitchResult::NoBone;
        }

        if (p_Bones.m_LeftThigh == p_Bones.m_RightThigh || !IsBelow(p_Parents, p_Count, p_Bones.m_Head, p_Bones.m_Neck)) {
            return PitchResult::BadChain;
        }

        // Arms on the neck would be pulled off the gun, so then only the head bends.
        for (const int32_t s_Arm : { Find(25), Find(50) }) {
            if (s_Arm != 0 && IsBelow(p_Parents, p_Count, s_Arm, p_Bones.m_Neck)) {
                p_Bones.m_Neck = 0;
                break;
            }
        }

        return PitchResult::Bent;
    }

    // A bone's position in model space: p = rotate(conj(rot), p) + pos for each parent, as in BoneRead.cpp.
    inline bool ModelPosition(
        const float* p_Transforms, const int32_t* p_Parents, uint32_t p_Count, int32_t p_Bone, float (&p_Out)[3]
    ) {
        Quat s_Pos { 0.f, 0.f, 0.f, 0.f };
        uint32_t s_Step = 0;
        int32_t s_Bone = p_Bone;

        for (; s_Bone > 0; s_Bone = ParentOf(p_Parents, p_Count, s_Bone, s_Step)) {
            if (s_Bone != p_Bone) {
                const Quat q = RotationOf(p_Transforms, s_Bone);
                s_Pos = Mul(Mul(Conj(q), s_Pos), q);
            }

            const float* s_Offset = p_Transforms + static_cast<size_t>(s_Bone) * (c_TransformBytes / sizeof(float)) + 4;
            s_Pos = { s_Pos.x + s_Offset[0], s_Pos.y + s_Offset[1], s_Pos.z + s_Offset[2], 0.f };
        }

        p_Out[0] = s_Pos.x;
        p_Out[1] = s_Pos.y;
        p_Out[2] = s_Pos.z;
        return s_Bone == 0;
    }

    // 47's left, level, from his right hip to his left. The one place that decides which way is down: model space is
    // right-handed with Z up, so a positive turn about left takes up towards the front, which is looking down.
    inline bool LeftAxis(
        const float* p_Transforms, const int32_t* p_Parents, uint32_t p_Count, int32_t p_LeftThigh, int32_t p_RightThigh,
        float (&p_Axis)[3]
    ) {
        float s_Left[3];
        float s_Right[3];

        if (!ModelPosition(p_Transforms, p_Parents, p_Count, p_LeftThigh, s_Left) ||
            !ModelPosition(p_Transforms, p_Parents, p_Count, p_RightThigh, s_Right)) {
            return false;
        }

        const float x = s_Left[0] - s_Right[0];
        const float y = s_Left[1] - s_Right[1];
        const float s_Length = std::sqrt(x * x + y * y);

        // Hips are about 0.2 m apart. Under 2 cm level distance he is on his side, or the pose is garbage.
        if (!std::isfinite(s_Length) || s_Length < 0.02f) {
            return false;
        }

        p_Axis[0] = x / s_Length;
        p_Axis[1] = y / s_Length;
        p_Axis[2] = 0.f;
        return true;
    }

    // The bone's new local rotation, so that in model space it is the old one followed by p_Turn:
    // rot * Qp * conj(turn) * conj(Qp), with Qp the parent's model rotation.
    inline bool BentRotation(
        const float* p_Transforms, const int32_t* p_Parents, uint32_t p_Count, int32_t p_Bone, Quat p_Turn, Quat& p_Out
    ) {
        Quat s_Parent { 0.f, 0.f, 0.f, 1.f };
        uint32_t s_Step = 0;
        int32_t s_Bone = p_Bone;

        while ((s_Bone = ParentOf(p_Parents, p_Count, s_Bone, s_Step)) > 0) {
            s_Parent = Mul(s_Parent, RotationOf(p_Transforms, s_Bone));
        }

        const float s_Length = std::sqrt(
            s_Parent.x * s_Parent.x + s_Parent.y * s_Parent.y + s_Parent.z * s_Parent.z + s_Parent.w * s_Parent.w
        );

        if (s_Bone < 0 || !std::isfinite(s_Length) || s_Length < 0.5f) {
            return false;
        }

        s_Parent = { s_Parent.x / s_Length, s_Parent.y / s_Length, s_Parent.z / s_Length, s_Parent.w / s_Length };
        p_Out = Mul(Mul(Mul(RotationOf(p_Transforms, p_Bone), s_Parent), Conj(p_Turn)), Conj(s_Parent));
        return std::isfinite(p_Out.x + p_Out.y + p_Out.z + p_Out.w);
    }

    // Bends the head by p_Radians about p_Axis (unit, model space), half of it in the neck. Call before TurnPose. Both
    // rotations come from the pose as it was, and nothing is written unless both are good.
    inline bool BendHead(
        float* p_Transforms, const int32_t* p_Parents, uint32_t p_Count, int32_t p_Neck, int32_t p_Head,
        const float* p_Axis, float p_Radians
    ) {
        if (p_Radians == 0.f) {
            return true;
        }

        const float s_Half = p_Radians * (p_Neck != 0 ? 0.25f : 0.5f);
        const float s = std::sin(s_Half);
        const Quat s_Turn { p_Axis[0] * s, p_Axis[1] * s, p_Axis[2] * s, std::cos(s_Half) };
        const auto Write = [p_Transforms](int32_t p_Bone, Quat q) {
            float* s_Out = p_Transforms + static_cast<size_t>(p_Bone) * (c_TransformBytes / sizeof(float));
            s_Out[0] = q.x;
            s_Out[1] = q.y;
            s_Out[2] = q.z;
            s_Out[3] = q.w;
        };
        Quat s_Head;
        Quat s_Neck {};

        if (!BentRotation(p_Transforms, p_Parents, p_Count, p_Head, s_Turn, s_Head) ||
            (p_Neck != 0 && !BentRotation(p_Transforms, p_Parents, p_Count, p_Neck, s_Turn, s_Neck))) {
            return false;
        }

        Write(p_Head, s_Head);

        if (p_Neck != 0) {
            Write(p_Neck, s_Neck);
        }

        return true;
    }
}
