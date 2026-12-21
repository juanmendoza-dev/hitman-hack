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
}
