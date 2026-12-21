#pragma once

// Shared by the two spin tests: the exe mapping, random rigs and poses, and the comparison with a yaw.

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
        std::memcpy(s_Base, s_File.data(), s_Nt->OptionalHeader.SizeOfHeaders);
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
    struct SkinArgs {
        alignas(16) std::array<uint8_t, 0x20> h {};
        std::array<uint8_t, 0x200> b {};
    };

    SkinArgs MakeSkinArgs(Pose& p, Rig& r) {
        SkinArgs a;
        auto& h = a.h;
        const float* s_Data = p.m_Data.data();
        std::memcpy(h.data() + 0x08, &s_Data, 8);
        std::memcpy(h.data() + 0x10, &c_Bones, 4);
        h[0x18] = p.m_HasTail;
        auto& b = a.b;
        const auto Put = [&b](size_t at, const void* v) { std::memcpy(b.data() + at, &v, 8); };
        Put(0x78, r.m_Parents.data());
        Put(0x80, r.m_Parents.data() + c_Bones);
        Put(0x150, r.m_InverseBind.data());
        Put(0x158, r.m_InverseBind.data() + r.m_InverseBind.size());
        return a;
    }

    std::vector<float> Skin(uint8_t* p_Base, Pose& p, Rig& r) {
        std::vector<float> m(c_Bones * 12, -777.f);
        SkinArgs a = MakeSkinArgs(p, r);
        reinterpret_cast<SkinFn>(p_Base + 0xe72ee0)(0, reinterpret_cast<uint64_t>(m.data()), c_Bones,
            reinterpret_cast<uint64_t>(a.b.data()), reinterpret_cast<uint64_t>(a.h.data()), 0, 0);
        return m;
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
}
