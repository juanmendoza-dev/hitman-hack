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
#include <utility>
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

    // ---- Look down ----

    // The game's THashMap<int32, int32>: header, then buckets of node indices and { next, key, value } nodes.
    struct BoneMap {
        std::vector<uint32_t> m_Buckets;
        std::vector<int32_t> m_Nodes;
        alignas(8) std::array<uint8_t, 0x20> m_Header {};
    };

    uint32_t TestHash(int32_t p_Key) {
        uint32_t h = 0x811C9DC5;
        for (int b = 0; b < 4; ++b) h = (h ^ ((static_cast<uint32_t>(p_Key) >> (8 * b)) & 0xFF)) * 0x01000193;
        return h;
    }

    BoneMap MakeBoneMap(const std::vector<std::pair<int32_t, int32_t>>& p_IdToIndex, uint32_t p_Buckets = 8) {
        BoneMap m;
        m.m_Buckets.assign(p_Buckets, 0xFFFFFFFF);
        for (const auto& [s_Id, s_Index] : p_IdToIndex) {
            uint32_t& s_First = m.m_Buckets[TestHash(s_Id) % p_Buckets];
            const auto s_Node = static_cast<uint32_t>(m.m_Nodes.size() / 3);
            m.m_Nodes.insert(m.m_Nodes.end(), { static_cast<int32_t>(s_First), s_Id, s_Index });
            s_First = s_Node;
        }
        const auto s_Count = static_cast<uint32_t>(p_IdToIndex.size());
        const void* s_BucketsAt = m.m_Buckets.data();
        const void* s_NodesAt = m.m_Nodes.data();
        std::memcpy(m.m_Header.data(), &s_Count, 4);
        std::memcpy(m.m_Header.data() + 0x08, &p_Buckets, 4);
        std::memcpy(m.m_Header.data() + 0x10, &s_BucketsAt, 8);
        std::memcpy(m.m_Header.data() + 0x18, &s_NodesAt, 8);
        return m;
    }

    using Vec = std::array<float, 3>;

    // Textbook rotation about a unit axis (Rodrigues), not the mod's quaternions.
    Vec Turn(const Vec& k, float p_Angle, const Vec& v) {
        const float s = std::sin(p_Angle), c = std::cos(p_Angle);
        const float d = (k[0] * v[0] + k[1] * v[1] + k[2] * v[2]) * (1.f - c);
        return { v[0] * c + (k[1] * v[2] - k[2] * v[1]) * s + k[0] * d, v[1] * c + (k[2] * v[0] - k[0] * v[2]) * s + k[1] * d,
            v[2] * c + (k[0] * v[1] - k[1] * v[0]) * s + k[2] * d };
    }

    Vec TurnAbout(const Vec& p_Joint, const Vec& k, float p_Angle, const Vec& v) {
        const Vec r = Turn(k, p_Angle, { v[0] - p_Joint[0], v[1] - p_Joint[1], v[2] - p_Joint[2] });
        return { r[0] + p_Joint[0], r[1] + p_Joint[1], r[2] + p_Joint[2] };
    }

    bool IsUnder(const Rig& r, int32_t p_Bone, int32_t p_Top) {
        while (p_Bone > 0 && p_Bone != p_Top) p_Bone = r.m_Parents[p_Bone];
        return p_Bone == p_Top;
    }

    Vec Joint(const std::vector<float>& p_Model, int32_t b) {
        return { p_Model[b * 16 + 12], p_Model[b * 16 + 13], p_Model[b * 16 + 14] };
    }

    // Skinning matrices before and after: the head's bones turn half about the head joint, then with the neck's half
    // about the neck joint, then everything by the yaw. p_Neck 0: the head takes it all.
    float LookDownError(const std::vector<float>& a, const std::vector<float>& b, const std::vector<float>& p_Model,
        const Rig& r, int32_t p_Neck, int32_t p_Head, const Vec& p_Axis, float p_Pitch, float p_Yaw) {
        const float s_Share = p_Neck ? p_Pitch * 0.5f : p_Pitch;
        float e = 0.f;
        for (int32_t i = 1; i < static_cast<int32_t>(c_Bones); ++i) {
            for (int col = 0; col < 4; ++col) {
                Vec v { a[i * 12 + col], a[i * 12 + col + 4], a[i * 12 + col + 8] };
                const auto Apply = [&](int32_t p_Joint) {
                    v = col == 3 ? TurnAbout(Joint(p_Model, p_Joint), p_Axis, s_Share, v) : Turn(p_Axis, s_Share, v);
                };
                if (IsUnder(r, i, p_Head)) Apply(p_Head);
                if (p_Neck && IsUnder(r, i, p_Neck)) Apply(p_Neck);
                v = Turn({ 0, 0, 1 }, p_Yaw, v);
                for (int k = 0; k < 3; ++k) e = std::max(e, std::fabs(v[k] - b[i * 12 + col + k * 4]));
                if (!std::isfinite(b[i * 12 + col])) return INFINITY;
            }
        }
        return e;
    }

    // A standing figure from the bone probe's log (NPC 2: pelvis rotation, hip offsets). Local x is up, y the front.
    constexpr int32_t c_Pelvis = 1, c_Spine = 2, c_Neck = 3, c_Neck1 = 4, c_Head = 5, c_Face = 6, c_LeftThigh = 7,
        c_RightThigh = 8, c_LeftArm = 9, c_RightArm = 10;

    Rig MakeFigureRig() {
        Rig r = MakeRig();
        const int32_t s_Parents[] = { -1, 0, c_Pelvis, c_Spine, c_Neck, c_Neck1, c_Head, c_Pelvis, c_Pelvis, c_Spine, c_Spine };
        std::copy(std::begin(s_Parents), std::end(s_Parents), r.m_Parents.begin());
        for (uint32_t i = 11; i < c_Bones; ++i) r.m_Parents[i] = static_cast<int32_t>(1 + i % 10);
        return r;
    }

    Pose MakeFigurePose() {
        Pose p = MakePose(true);
        std::fill(p.m_Data.begin() + (c_Bones + 1) * 8, p.m_Data.end(), 1.f);
        const float s_Bones[11][7] = {
            { 0, 0, 0, -1, 0, 0, 0 }, { 0.70588f, -0.11973f, 0.69805f, 0.01130f, 0.00171f, -0.023f, 0.89508f },
            { 0, 0, 0, 1, 0.0988f, -0.0119f, 0 }, { 0, 0, 0, 1, 0.4f, 0, 0 }, { 0, 0, 0, 1, 0.05f, 0, 0 },
            { 0, 0, 0, 1, 0.05f, 0, 0 }, { 0, 0, 0, 1, 0.08f, 0.12f, 0 }, { 0, 0, 0, 1, 0, 0, 0.0972f },
            { 0, 0, 0, 1, 0, 0, -0.0972f }, { 0, 0, 0, 1, 0.3f, 0, 0.17f }, { 0, 0, 0, 1, 0.3f, 0, -0.17f }
        };
        for (int i = 0; i < 11; ++i) std::copy(s_Bones[i], s_Bones[i] + 7, p.m_Data.begin() + i * 8);
        return p;
    }

    std::vector<std::pair<int32_t, int32_t>> FigureIds() {
        return { { 1, c_Pelvis }, { 5, c_Neck }, { 6, c_Neck1 }, { 7, c_Head }, { 8, c_LeftThigh }, { 16, c_RightThigh },
            { 25, c_LeftArm }, { 50, c_RightArm } };
    }
}
