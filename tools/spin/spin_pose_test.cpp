// Off-game test of Mods/AimAssist/Src/SpinPose.h against the game's own skinning code.
//
// Maps a copy of HITMAN3.exe (3.300.1.0) into memory by hand, section by section, runs no entry point and resolves no
// import, then calls two functions in it that only do maths on their arguments:
//   0xe71fd0  local pose -> model matrices
//   0xe72ee0  BuildSkinningMatrices: pose header -> skinning matrices (what the mod hooks)
// Usage: spin_pose_test.exe <path to HITMAN3.exe copy>

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <vector>

#include "SpinPose.h"

namespace {
    using ModelFn = void (*)(float* out, uint32_t count, const float* pose, void* unused, const int32_t* parents,
        uint32_t parentCount, const float* tail, uint32_t tailCount);
    using SkinFn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

    constexpr uint32_t c_Bones = 231; // 47's count in the probe log
    constexpr float c_Tolerance = 2e-4f;

    int g_Failed = 0;

    void Check(bool p_Ok, const char* p_What, float p_Error = -1.f) {
        g_Failed += !p_Ok;
        std::printf("%s  %s", p_Ok ? "PASS" : "FAIL", p_What);
        if (p_Error >= 0.f) std::printf("  (largest error %.3g)", p_Error);
        std::printf("\n");
    }

    uint8_t* MapImage(const char* p_Path) {
        std::ifstream s_In(p_Path, std::ios::binary);
        const std::vector<char> s_File((std::istreambuf_iterator<char>(s_In)), {});
        if (s_File.size() < 0x1000) return nullptr;
        const auto* s_Dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(s_File.data());
        const auto* s_Nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(s_File.data() + s_Dos->e_lfanew);
        if (s_Nt->FileHeader.TimeDateStamp != 0x6B128685) {
            std::printf("not HITMAN3.exe 3.300.1.0 (PE timestamp 0x%08lX)\n", s_Nt->FileHeader.TimeDateStamp);
            return nullptr;
        }
        auto* s_Base = static_cast<uint8_t*>(VirtualAlloc(nullptr, s_Nt->OptionalHeader.SizeOfImage,
            MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!s_Base) return nullptr;
        const auto* s_Section = IMAGE_FIRST_SECTION(s_Nt);
        for (int i = 0; i < s_Nt->FileHeader.NumberOfSections; ++i, ++s_Section) {
            std::memcpy(s_Base + s_Section->VirtualAddress, s_File.data() + s_Section->PointerToRawData,
                std::min(s_Section->SizeOfRawData, s_Section->Misc.VirtualSize));
        }
        return s_Base;
    }

    struct Pose {
        std::vector<float> m_Data; // count + 1 transforms, then the tail
        bool m_HasTail = true;
        float* Tail() { return m_Data.data() + (c_Bones + 1) * 8; }
    };

    struct Rig {
        std::vector<int32_t> m_Parents;
        std::vector<float> m_InverseBind; // 12 floats a bone
    };

    std::mt19937 g_Rng(47);
    float Rand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(g_Rng); }

    Rig MakeRig() {
        Rig r;
        r.m_Parents.push_back(-1);
        for (uint32_t i = 1; i < c_Bones; ++i) {
            // Several direct children of the root, the rest in chains up to about 12 deep.
            r.m_Parents.push_back(i < 4 || i % 40 == 0 ? 0 : static_cast<int32_t>(i - 1 - g_Rng() % std::min(i - 1, 3u)));
        }
        for (uint32_t i = 0; i < c_Bones * 12; ++i) r.m_InverseBind.push_back(Rand(-1.f, 1.f));
        return r;
    }

    Pose MakePose(bool p_HasTail) {
        Pose p;
        p.m_HasTail = p_HasTail;
        for (uint32_t i = 0; i <= c_Bones; ++i) {
            float q[4] = { Rand(-1, 1), Rand(-1, 1), Rand(-1, 1), Rand(-1, 1) };
            const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            for (float v : q) p.m_Data.push_back(v / n);
            for (int k = 0; k < 3; ++k) p.m_Data.push_back(Rand(-0.3f, 0.3f));
            p.m_Data.push_back(i % 5 == 0 ? 1.9955f : 1.f); // position w isn't always 1 in the probe log
        }
        if (p_HasTail) for (uint32_t i = 0; i < c_Bones * 3; ++i) p.m_Data.push_back(Rand(0.9f, 1.1f));
        return p;
    }

    std::vector<float> Model(uint8_t* p_Base, Pose& p, const Rig& r) {
        std::vector<float> m(c_Bones * 16);
        reinterpret_cast<ModelFn>(p_Base + 0xe71fd0)(m.data(), c_Bones, p.m_Data.data(), nullptr, r.m_Parents.data(),
            c_Bones, p.m_HasTail ? p.Tail() : nullptr, p.m_HasTail ? c_Bones : 0);
        return m;
    }

    // Through the header and the rig object, exactly what the detour hands over.
    std::vector<float> Skin(uint8_t* p_Base, Pose& p, Rig& r) {
        std::vector<float> m(c_Bones * 12, -777.f);
        alignas(16) std::array<uint8_t, 0x20> h {};
        const float* s_Data = p.m_Data.data();
        std::memcpy(h.data() + 0x08, &s_Data, 8);
        std::memcpy(h.data() + 0x10, &c_Bones, 4);
        h[0x18] = p.m_HasTail;
        std::array<uint8_t, 0x200> b {};
        const auto Put = [&b](size_t at, const void* v) { std::memcpy(b.data() + at, &v, 8); };
        Put(0x78, r.m_Parents.data());
        Put(0x80, r.m_Parents.data() + c_Bones);
        Put(0x150, r.m_InverseBind.data());
        Put(0x158, r.m_InverseBind.data() + r.m_InverseBind.size());
        reinterpret_cast<SkinFn>(p_Base + 0xe72ee0)(0, reinterpret_cast<uint64_t>(m.data()), c_Bones,
            reinterpret_cast<uint64_t>(b.data()), reinterpret_cast<uint64_t>(h.data()), 0, 0);
        return m;
    }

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

    // The skinning output is 3x4, transposed: rows are x, y and z.
    float SkinError(const std::vector<float>& a, const std::vector<float>& b, float p_Angle) {
        const float s = std::sin(p_Angle), c = std::cos(p_Angle);
        float e = 0.f;
        for (uint32_t i = 1; i < c_Bones; ++i) {
            for (int col = 0; col < 4; ++col) {
                const float* v = &a[i * 12 + col];
                const float* t = &b[i * 12 + col];
                e = std::max({ e, std::fabs(v[0] * c - v[4] * s - t[0]), std::fabs(v[0] * s + v[4] * c - t[4]),
                    std::fabs(v[8] - t[8]) });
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
