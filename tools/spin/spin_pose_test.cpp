// Off-game test of Mods/AimAssist/Src/SpinPose.h against the game's own skinning code.
//
// Maps a copy of HITMAN3.exe (3.300.1.0) into memory by hand, section by section, runs no entry point and resolves no
// import, then calls two functions in it that only do maths on their arguments:
//   0xe71fd0  local pose -> model matrices
//   0xe72ee0  BuildSkinningMatrices: pose header -> skinning matrices (what the mod hooks)
// Usage: spin_pose_test.exe <path to HITMAN3.exe copy>

#include "game_image.h"
#include "SpinPose.h"

namespace {
    // Row vectors (the model matrices): M * yaw. Counter-clockwise seen from +Z.
    float ModelError(const std::vector<float>& a, const std::vector<float>& b, float p_Angle, uint32_t p_First) {
        const float s = std::sin(p_Angle), c = std::cos(p_Angle);
        float e = 0.f;
        for (uint32_t i = p_First; i < c_Bones; ++i) {
            for (int row = 0; row < 4; ++row) {
                const float* v = &a[i * 16 + row * 4];
                const float* t = &b[i * 16 + row * 4];
                e = std::max({ e, std::fabs(v[0] * c - v[1] * s - t[0]), std::fabs(v[0] * s + v[1] * c - t[1]),
                    std::fabs(v[2] - t[2]) });
            }
        }
        return std::isfinite(e) ? e : INFINITY;
    }

    // The order the first plan had: y * rot.
    void TurnWrongOrder(Pose& p, const Rig& r, Spin::HalfYaw y) {
        for (uint32_t i = 0; i < c_Bones; ++i) {
            if (r.m_Parents[i] > 0) continue;
            float* q = &p.m_Data[i * 8];
            const float o[4] = { q[0], q[1], q[2], q[3] };
            Spin::TurnTransform(q, y);
            q[0] = y.m_Cos * o[0] - y.m_Sin * o[1];
            q[1] = y.m_Cos * o[1] + y.m_Sin * o[0];
            q[2] = y.m_Cos * o[2] + y.m_Sin * o[3];
            q[3] = y.m_Cos * o[3] - y.m_Sin * o[2];
        }
    }
}

int main(int argc, char** argv) {
    uint8_t* s_Base = argc > 1 ? MapImage(argv[1]) : nullptr;
    if (!s_Base) {
        std::printf("could not map the exe\n");
        return 2;
    }

    uint32_t s_Sign[4];
    std::memcpy(s_Sign, s_Base + 0x1d50e30, 16);
    std::printf("sign constant at 0x141d50e30: %08X %08X %08X %08X\n", s_Sign[0], s_Sign[1], s_Sign[2], s_Sign[3]);

    for (const bool s_Tail : { true, false }) {
        std::printf("\n%s tail, %u bones, 200 random rigs, poses and angles\n", s_Tail ? "with" : "without", c_Bones);
        float s_Model = 0.f, s_Bone0 = 0.f, s_Skin = 0.f, s_Moved = 0.f, s_Wrong = INFINITY, s_RootOnly = 0.f;

        for (int n = 0; n < 200; ++n) {
            Rig r = MakeRig();
            Pose p = MakePose(s_Tail);
            const float a = n == 0 ? 0.f : Rand(-6.2832f, 6.2832f);
            const Spin::HalfYaw y = Spin::MakeHalfYaw(a);
            const auto m = Model(s_Base, p, r);
            const auto k = Skin(s_Base, p, r);

            Pose t = p;
            Spin::TurnPose(t.m_Data.data(), r.m_Parents.data(), c_Bones, y);
            const auto tm = Model(s_Base, t, r);
            s_Model = std::max(s_Model, ModelError(m, tm, a, 1));
            s_Bone0 = std::max(s_Bone0, ModelError(m, tm, a, 0));
            s_Skin = std::max(s_Skin, SkinError(k, Skin(s_Base, t, r), a));

            if (std::fabs(std::sin(a)) > 0.3f) {
                s_Moved = std::max(s_Moved, SkinError(k, k, a));
                Pose w = p;
                TurnWrongOrder(w, r, y);
                s_Wrong = std::min(s_Wrong, ModelError(m, Model(s_Base, w, r), a, 1));
                Pose o = p;
                Spin::TurnTransform(o.m_Data.data(), y);
                const auto om = Model(s_Base, o, r);
                for (uint32_t i = 16; i < c_Bones * 16; ++i) s_RootOnly = std::max(s_RootOnly, std::fabs(om[i] - m[i]));
            }
        }

        Check(s_Model < c_Tolerance, "0xe71fd0: every bone but 0 = original then yaw", s_Model);
        Check(s_Bone0 < c_Tolerance, "0xe71fd0: bone 0 too", s_Bone0);
        Check(s_Skin < c_Tolerance, "0xe72ee0: every skinning matrix but 0 = original then yaw", s_Skin);
        Check(s_Moved > 0.1f, "control: an unturned pose fails the same comparison", s_Moved);
        Check(s_Wrong > 0.1f, "control: y * rot fails (smallest over all runs)", s_Wrong);
        Check(s_RootOnly == 0.f, "bone 0 alone moves no other bone", s_RootOnly);
    }

    std::printf("\nother checks\n");
    {
        Rig r = MakeRig();
        Pose p = MakePose(true);
        const auto k = Skin(s_Base, p, r);
        const float i[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
        Check(std::memcmp(k.data(), i, sizeof(i)) == 0, "0xe72ee0 writes identity for bone 0 whatever the pose says");

        Pose t = p;
        Spin::TurnPose(t.m_Data.data(), r.m_Parents.data(), c_Bones, Spin::MakeHalfYaw(1.f));
        bool s_Kept = std::memcmp(t.Tail(), p.Tail(), c_Bones * 12) == 0;
        for (uint32_t b = 0; b <= c_Bones; ++b) {
            s_Kept = s_Kept && t.m_Data[b * 8 + 6] == p.m_Data[b * 8 + 6] && t.m_Data[b * 8 + 7] == p.m_Data[b * 8 + 7];
            if (b == c_Bones || r.m_Parents[b] > 0) {
                s_Kept = s_Kept && std::memcmp(&t.m_Data[b * 8], &p.m_Data[b * 8], 32) == 0;
            }
        }
        Check(s_Kept, "tail, position z and w, extra slot and deeper bones unchanged");

        // The tail starts where PoseBytes says: a changed last tail float must reach the output.
        Pose q = p;
        q.m_Data[Spin::PoseBytes(c_Bones, true) / 4 - 1] *= 2.f;
        Check(q.m_Data.size() * 4 == Spin::PoseBytes(c_Bones, true) && Skin(s_Base, q, r) != k,
            "PoseBytes ends at the last tail float, and the game reads it");
    }
    {
        std::vector<int32_t> p = { -1, 0, 1, 0 };
        bool s_Ok = Spin::HasSingleRoot(p.data(), 4) && !Spin::HasSingleRoot(p.data(), 0);
        p[2] = -1;
        s_Ok = s_Ok && !Spin::HasSingleRoot(p.data(), 4);
        p[2] = 4;
        s_Ok = s_Ok && !Spin::HasSingleRoot(p.data(), 4);
        p[2] = 1;
        p[0] = 0;
        s_Ok = s_Ok && !Spin::HasSingleRoot(p.data(), 4);
        Check(s_Ok, "HasSingleRoot: rejects a second root, an out-of-range parent, a rooted bone 0, an empty rig");
    }

    std::printf("\n%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    return g_Failed != 0;
}
