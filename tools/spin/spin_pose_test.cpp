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

namespace {
    Vec RandomAxis() {
        const Vec v { Rand(-1, 1), Rand(-1, 1), Rand(-1, 1) };
        const float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        return { v[0] / n, v[1] / n, v[2] / n };
    }

    void TestLookDown(uint8_t* p_Base) {
        enum { NoTail, OnesTail, EvenTail, LowerTail, RandomTail };
        for (const int s_Tail : { NoTail, OnesTail, EvenTail, LowerTail, RandomTail }) {
            std::printf("\nlook down, %s, 200 random rigs, poses, axes and angles\n",
                s_Tail == NoTail ? "no tail" : s_Tail == OnesTail ? "all scales 1" :
                s_Tail == EvenTail ? "random scales, x = y = z" :
                s_Tail == LowerTail ? "uneven scales, but not on the head or above it" : "uneven scales everywhere");
            float s_Bent = 0.f, s_HeadOnly = 0.f, s_Control = INFINITY, s_WrongOrder = INFINITY;
            bool s_OthersSame = true, s_ZeroSame = true;

            for (int n = 0; n < 200; ++n) {
                Rig r = MakeRig();
                Pose p = MakePose(s_Tail != NoTail);
                if (s_Tail == OnesTail) std::fill(p.m_Data.begin() + (c_Bones + 1) * 8, p.m_Data.end(), 1.f);
                // Odd runs have a bone between neck and head, like neck1.
                int32_t s_Head = 0, s_Neck = 0;
                while (s_Neck <= 0) {
                    s_Head = static_cast<int32_t>(20 + g_Rng() % 200);
                    s_Neck = r.m_Parents[s_Head];
                    if (n % 2 && s_Neck > 0) s_Neck = r.m_Parents[s_Neck];
                }
                for (int32_t b = 0; b < static_cast<int32_t>(c_Bones) && p.m_HasTail; ++b) {
                    float* t = p.Tail() + b * 3;
                    if (s_Tail == EvenTail) t[1] = t[2] = t[0];
                    if (s_Tail == LowerTail && IsUnder(r, s_Head, b)) t[0] = t[1] = t[2] = 1.f;
                }
                const Vec k = RandomAxis();
                const float s_Pitch = Rand(0.2f, 1.4f), s_Yaw = Rand(-3.f, 3.f);
                const Spin::HalfYaw y = Spin::MakeHalfYaw(s_Yaw);
                const auto m = Model(p_Base, p, r);
                const auto a = Skin(p_Base, p, r);

                Pose s_SpinOnly = p;
                Spin::TurnPose(s_SpinOnly.m_Data.data(), r.m_Parents.data(), c_Bones, y);
                const auto s_Spun = Skin(p_Base, s_SpinOnly, r);

                Pose t = p;
                bool s_Ok = Spin::BendHead(t.m_Data.data(), r.m_Parents.data(), c_Bones, s_Neck, s_Head, k.data(), s_Pitch);
                Spin::TurnPose(t.m_Data.data(), r.m_Parents.data(), c_Bones, y);
                const auto b = Skin(p_Base, t, r);
                s_Bent = std::max(s_Bent, s_Ok ? LookDownError(a, b, m, r, s_Neck, s_Head, k, s_Pitch, s_Yaw) : INFINITY);
                s_Control = std::min(s_Control, LookDownError(a, s_Spun, m, r, s_Neck, s_Head, k, s_Pitch, s_Yaw));
                s_WrongOrder = std::min(s_WrongOrder, LookDownError(a, b, m, r, s_Neck, s_Head, k, -s_Pitch, s_Yaw));
                for (int32_t i = 0; i < static_cast<int32_t>(c_Bones); ++i) {
                    s_OthersSame = s_OthersSame && (IsUnder(r, i, s_Neck) || std::memcmp(&b[i * 12], &s_Spun[i * 12], 48) == 0);
                }

                Pose h = p;
                s_Ok = Spin::BendHead(h.m_Data.data(), r.m_Parents.data(), c_Bones, 0, s_Head, k.data(), s_Pitch);
                s_HeadOnly = std::max(s_HeadOnly,
                    s_Ok ? LookDownError(a, Skin(p_Base, h, r), m, r, 0, s_Head, k, s_Pitch, 0.f) : INFINITY);

                Pose z = p;
                Spin::BendHead(z.m_Data.data(), r.m_Parents.data(), c_Bones, s_Neck, s_Head, k.data(), 0.f);
                s_ZeroSame = s_ZeroSame && z.m_Data == p.m_Data;
            }

            Check(s_OthersSame, "bones not under the neck: bit-identical to spin only");
            Check(s_ZeroSame, "angle 0 leaves the pose bit-identical");
            if (s_Tail == RandomTail) {
                std::printf("INFO  uneven scales: largest difference from a rigid bend %.3g\n", s_Bent);
                continue;
            }
            Check(s_Bent < c_Tolerance, "neck, head and all below = original bent about the joints, then yaw", s_Bent);
            Check(s_HeadOnly < c_Tolerance, "no neck: the head takes the whole angle", s_HeadOnly);
            Check(s_Control > 0.01f, "control: spin only fails the same comparison (smallest)", s_Control);
            Check(s_WrongOrder > 0.01f, "control: the opposite angle fails (smallest)", s_WrongOrder);
        }

        std::printf("\nlook down, standing figure\n");
        Rig r = MakeFigureRig();
        Pose p = MakeFigurePose();
        const auto* s_Parents = r.m_Parents.data();
        const auto m = Model(p_Base, p, r);
        float k[3] = {};
        Check(Spin::LeftAxis(p.m_Data.data(), s_Parents, c_Bones, c_LeftThigh, c_RightThigh, k) && k[2] == 0.f,
            "left axis found, level");
        const Vec l = Joint(m, c_LeftThigh), q = Joint(m, c_RightThigh);
        const float d = std::hypot(l[0] - q[0], l[1] - q[1]);
        const float e = std::max(std::fabs((l[0] - q[0]) / d - k[0]), std::fabs((l[1] - q[1]) / d - k[1]));
        Check(e < 1e-5f, "left axis = the game's own hip positions, right to left", e);

        const auto Face = [&](const std::vector<float>& v) {
            return Vec { v[c_Head * 16 + 4], v[c_Head * 16 + 5], v[c_Head * 16 + 6] };
        };
        const Vec s_Before = Face(m);
        Pose t = p;
        Check(Spin::BendHead(t.m_Data.data(), s_Parents, c_Bones, c_Neck, c_Head, k, 1.0471976f), "60 degrees applied");
        const auto n = Model(p_Base, t, r);
        const Vec s_After = Face(n);
        const auto Pitch = [](const Vec& v) { return std::asin(v[2]) * 57.29578f; };
        std::printf("  face direction (%.2f, %.2f, %.2f) -> (%.2f, %.2f, %.2f), %.1f -> %.1f deg\n", s_Before[0], s_Before[1],
            s_Before[2], s_After[0], s_After[1], s_After[2], Pitch(s_Before), Pitch(s_After));
        Check(Pitch(s_Before) - Pitch(s_After) > 55.f, "the face turns down, not up");
        float s_Drop = 1e9f;
        for (int i = 0; i < 1000; ++i) {
            Pose u = p;
            for (uint32_t j = 0; j < c_Bones * 3; ++j) u.Tail()[j] = Rand(0.9f, 1.1f);
            const Vec s_Was = Face(Model(p_Base, u, r));
            Spin::BendHead(u.m_Data.data(), s_Parents, c_Bones, c_Neck, c_Head, k, 1.0471976f);
            const Vec s_Is = Face(Model(p_Base, u, r));
            const auto Slope = [](const Vec& v) { return std::atan2(v[2], std::hypot(v[0], v[1])) * 57.29578f; };
            s_Drop = std::min(s_Drop, Slope(s_Was) - Slope(s_Is));
        }
        Check(s_Drop > 45.f, "still down with every scale 10% off unevenly");
        std::printf("  smallest drop there %.1f of 60 deg\n", s_Drop);
        const Vec h0 = Joint(m, c_Head), h1 = Joint(n, c_Head);
        Check(h1[2] < h0[2] && (h1[0] - h0[0]) * s_Before[0] + (h1[1] - h0[1]) * s_Before[1] > 0.01f,
            "the head moves forward and down");

        std::printf("\nlook down, refusals\n");
        const auto Refuses = [&](const Rig& p_Rig, int32_t p_Neck, int32_t p_Head, const Pose& p_Pose) {
            Pose c = p_Pose;
            const bool s_Ok = Spin::BendHead(c.m_Data.data(), p_Rig.m_Parents.data(), c_Bones, p_Neck, p_Head, k, 1.f);
            return !s_Ok && std::memcmp(c.m_Data.data(), p_Pose.m_Data.data(), c.m_Data.size() * 4) == 0;
        };
        Rig s_Loop = r;
        s_Loop.m_Parents[c_Pelvis] = c_Spine;
        Check(Refuses(s_Loop, c_Neck, c_Head, p), "a loop in the parents: refused, pose untouched");
        Check(!Spin::LeftAxis(p.m_Data.data(), s_Loop.m_Parents.data(), c_Bones, c_LeftThigh, c_RightThigh, k),
            "a loop above the hips: no axis");
        Rig s_Range = r;
        s_Range.m_Parents[c_Spine] = 9999;
        Check(Refuses(s_Range, c_Neck, c_Head, p), "a parent out of range: refused, pose untouched");
        Pose s_Nan = p;
        s_Nan.m_Data[c_Spine * 8] = NAN;
        Check(Refuses(r, c_Neck, c_Head, s_Nan), "a NaN rotation above the neck: refused, pose untouched");
        Pose s_Zero = p;
        std::fill_n(s_Zero.m_Data.begin() + c_Neck * 8, 4, 0.f);
        Check(Refuses(r, c_Neck, c_Head, s_Zero), "a zero rotation: refused, pose untouched");
        Check(!Spin::LeftAxis(p.m_Data.data(), s_Parents, c_Bones, c_LeftThigh, c_LeftThigh, k), "hips on one spot: no axis");

        Spin::PitchBones f;
        const auto Find = [&](const BoneMap& p_Map, const Rig& p_Rig) {
            return Spin::FindPitchBones(p_Map.m_Header.data(), p_Rig.m_Parents.data(), c_Bones, f);
        };
        std::printf("\nbone lookup\n");
        const BoneMap s_Map = MakeBoneMap(FigureIds(), 3);
        Check(Find(s_Map, r) == Spin::PitchResult::Bent && f.m_Neck == c_Neck && f.m_Head == c_Head &&
            f.m_LeftThigh == c_LeftThigh && f.m_RightThigh == c_RightThigh, "neck, head and thighs found");
        const auto Without = [](int32_t p_Id) {
            auto v = FigureIds();
            std::erase_if(v, [p_Id](const auto& x) { return x.first == p_Id; });
            return v;
        };
        Check(Find(MakeBoneMap(Without(5)), r) == Spin::PitchResult::Bent && f.m_Neck == c_Neck1, "no ID 5: neck is ID 6");
        Check(Find(MakeBoneMap(Without(7)), r) == Spin::PitchResult::NoBone, "no head ID: refused");
        Check(Find(MakeBoneMap(Without(8)), r) == Spin::PitchResult::NoBone, "no thigh ID: refused");
        auto s_Same = Without(5);
        s_Same.emplace_back(5, c_Head);
        Check(Find(MakeBoneMap(s_Same), r) == Spin::PitchResult::BadChain, "neck and head the same bone: refused");
        s_Same.back().second = c_LeftArm;
        Check(Find(MakeBoneMap(s_Same), r) == Spin::PitchResult::BadChain, "neck not above the head: refused");
        for (const int32_t s_Bad : { 0, -1, static_cast<int32_t>(c_Bones) }) {
            s_Same = Without(7);
            s_Same.emplace_back(7, s_Bad);
            Check(Find(MakeBoneMap(s_Same), r) == Spin::PitchResult::NoBone, "head index out of range: refused");
        }
        Rig s_Arms = r;
        s_Arms.m_Parents[c_RightArm] = c_Neck;
        Check(Find(s_Map, s_Arms) == Spin::PitchResult::Bent && f.m_Neck == 0 && f.m_Head == c_Head,
            "an arm hanging off the neck: head only, so the hands stay on the gun");

        BoneMap s_Ring = MakeBoneMap(FigureIds(), 1);
        s_Ring.m_Nodes[0] = 0;
        s_Ring.m_Nodes[1] = 999;
        Check(Find(s_Ring, r) != Spin::PitchResult::Fault, "a looping chain ends");
        BoneMap s_Empty = MakeBoneMap({});
        Check(Find(s_Empty, r) == Spin::PitchResult::NoMap, "empty map: refused");
        BoneMap s_Huge = MakeBoneMap(FigureIds());
        std::memset(s_Huge.m_Header.data() + 0x08, 0xFF, 4);
        Check(Find(s_Huge, r) == Spin::PitchResult::NoMap, "absurd bucket count: refused");
        BoneMap s_Null = MakeBoneMap(FigureIds());
        std::memset(s_Null.m_Header.data() + 0x18, 0, 8);
        Check(Find(s_Null, r) == Spin::PitchResult::NoMap, "null nodes: refused");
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

    TestLookDown(s_Base);

    std::printf("\n%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    return g_Failed != 0;
}
