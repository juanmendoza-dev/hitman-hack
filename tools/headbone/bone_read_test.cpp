// Off-game test of Mods/AimAssist/Src/BoneRead.cpp: synthetic game memory with the research layout, fake vtables at
// base + RVA, a fake PE header. Not shipped.
#include "BoneRead.h"
#include "SkeletonEsp.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

static int g_Fail = 0;
static int g_Pass = 0;
#define CHECK(cond, ...)                                                                                               \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            ++g_Fail;                                                                                                  \
            printf("FAIL line %d: ", __LINE__);                                                                        \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
        else {                                                                                                         \
            ++g_Pass;                                                                                                  \
        }                                                                                                              \
    } while (0)

struct Q { float x, y, z, w; };
struct V { float x, y, z; };

// Textbook Hamilton product and rotation, written independently of BoneRead.cpp.
Q Mul(Q a, Q b) {
    return { a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
             a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
}
Q Conj(Q q) { return { -q.x, -q.y, -q.z, q.w }; }
V Rotate(Q q, V v) { // q v q*
    Q r = Mul(Mul(q, { v.x, v.y, v.z, 0.f }), Conj(q));
    return { r.x, r.y, r.z };
}
Q AxisAngle(float ax, float ay, float az, float deg) {
    float h = deg * 3.14159265f / 360.f, s = std::sin(h);
    return { ax * s, ay * s, az * s, std::cos(h) };
}

uint32_t Fnv(int32_t k) {
    uint32_t h = 0x811C9DC5;
    for (int b = 0; b < 4; ++b) { h ^= (uint32_t(k) >> (8 * b)) & 0xFF; h *= 0x01000193; }
    return h;
}

constexpr uintptr_t RvaIface = 0x1F3EBB8, RvaEntity = 0x1F3EC80, RvaNetwork = 0x1F37370, RvaBd = 0x1F12268;

uint8_t* g_Module = nullptr;
uintptr_t Base() { return reinterpret_cast<uintptr_t>(g_Module); }

void SetupModule(uint32_t p_Timestamp) {
    if (!g_Module) g_Module = (uint8_t*)VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    std::memset(g_Module, 0, 0x2000);
    g_Module[0] = 'M'; g_Module[1] = 'Z';
    *(int32_t*)(g_Module + 0x3C) = 0x80;
    *(uint32_t*)(g_Module + 0x80 + 8) = p_Timestamp;
}

enum class Posture { Standing, Seated, Lying };

// One NPC in its own 64 KB region: actor 0x0, entity 0x1000, network 0x2000, X 0x3000, bd 0x4000, parents 0x5000,
// buckets 0x6000, nodes 0x7000, pose 0x8000 (231 * 32 bytes).
struct Npc {
    uint8_t* m_Mem = nullptr;
    int n = 231;
    int m_HeadIdx = 40;
    BoneReader::Entry* Pose() { return (BoneReader::Entry*)(m_Mem + 0x8000); }
    int32_t* Parents() { return (int32_t*)(m_Mem + 0x5000); }
    uint8_t* X() { return m_Mem + 0x3000; }
    uint8_t* Bd() { return m_Mem + 0x4000; }
    uint8_t* Entity() { return m_Mem + 0x1000; }
    uintptr_t Actor() { return (uintptr_t)m_Mem; }
    V m_ExpectedModel {};
    SMatrix43 m_World;

    // Global ID -> rig index in the map: identity, except head 7 <-> 40, l_foot 13 <-> 120, r_hand 58 <-> 130.
    int RigOf(int k) const {
        const int s_Pairs[][2] = { { 7, m_HeadIdx }, { 13, 120 }, { 58, 130 } };
        for (const auto& pr : s_Pairs) {
            if (k == pr[0]) return pr[1];
            if (k == pr[1]) return pr[0];
        }
        return k;
    }

    // Textbook model position of rig index i (independent of BoneRead.cpp).
    V ModelOf(int i) {
        BoneReader::Entry* p = Pose();
        int32_t* par = Parents();
        V e { p[i].m_Pos[0], p[i].m_Pos[1], p[i].m_Pos[2] };
        for (int c = i; par[c] > 0; c = par[c]) {
            const auto& a = p[par[c]];
            V r = Rotate(Conj({ a.m_Rot[0], a.m_Rot[1], a.m_Rot[2], a.m_Rot[3] }), e);
            e = { r.x + a.m_Pos[0], r.y + a.m_Pos[1], r.z + a.m_Pos[2] };
        }
        return e;
    }

    V WorldOf(V e) const {
        const SMatrix43& w = m_World;
        return { e.x * w.XAxis.x + e.y * w.YAxis.x + e.z * w.ZAxis.x + w.Trans.x,
                 e.x * w.XAxis.y + e.y * w.YAxis.y + e.z * w.ZAxis.y + w.Trans.y,
                 e.x * w.XAxis.z + e.y * w.YAxis.z + e.z * w.ZAxis.z + w.Trans.z };
    }

    void Build(Posture p_Posture, float p_Yaw = 30.f) {
        if (!m_Mem) m_Mem = (uint8_t*)VirtualAlloc(nullptr, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        std::memset(m_Mem, 0, 0x10000);
        uint8_t* ent = Entity();
        uint8_t* net = m_Mem + 0x2000;
        uint8_t* x = X();
        uint8_t* bd = Bd();
        *(uintptr_t*)(m_Mem + 0x90) = (uintptr_t)ent + 0x88;
        *(uintptr_t*)(ent + 0) = Base() + RvaEntity;
        *(uintptr_t*)(ent + 0x88) = Base() + RvaIface;
        *(uintptr_t*)(ent + 0xE0) = (uintptr_t)bd;
        *(uintptr_t*)(ent + 0x150) = (uintptr_t)net;
        *(uintptr_t*)(net + 0) = Base() + RvaNetwork;
        *(uintptr_t*)(net + 0x18) = (uintptr_t)x;
        *(int32_t*)(x + 0x10C) = 0;
        *(uintptr_t*)(x + 0x110) = (uintptr_t)Pose();
        *(uintptr_t*)(x + 0x118) = (uintptr_t)Pose() + n * 32;
        *(uintptr_t*)(bd + 0) = Base() + RvaBd;
        *(uintptr_t*)(bd + 0x78) = (uintptr_t)Parents();
        *(uintptr_t*)(bd + 0x80) = (uintptr_t)Parents() + (n + 1) * 4;
        *(uint32_t*)(bd + 0xB0) = n;

        // Skeleton: 0 root (0,0,0,-1); 1 pelvis; 2..6 spine; head at rig index 40; the rest hang off the pelvis.
        BoneReader::Entry* p = Pose();
        int32_t* par = Parents();
        auto set = [&](int i, int parent, Q q, V pos) {
            p[i] = { { q.x, q.y, q.z, q.w }, { pos.x, pos.y, pos.z, 1.f } };
            par[i] = parent;
        };
        Q id { 0, 0, 0, 1 };
        set(0, -1, { 0, 0, 0, -1 }, { 0, 0, 0 });
        float pelvisZ = p_Posture == Posture::Standing ? 0.94f : p_Posture == Posture::Seated ? 0.5f : 0.15f;
        Q pelvisRot = p_Posture == Posture::Lying ? AxisAngle(0, 1, 0, 90.f) : AxisAngle(0, 0, 1, 90.f);
        set(1, 0, pelvisRot, { 0.05f, 0.02f, pelvisZ });
        for (int i = 2; i <= 6; ++i) set(i, i - 1, p_Posture == Posture::Lying ? id : AxisAngle(1, 0, 0, 8.f), { 0.01f, 0, 0.1f });
        for (int i = 7; i < n; ++i) set(i, 1, id, { 0.002f * (i % 13), 0.003f * (i % 7), 0.004f * (i % 5) });
        set(m_HeadIdx, 6, id, { 0.02f, 0, 0.1f });
        // Limbs for the skeleton, at rig index = global ID except the swapped ones (RigOf). Lengths of an adult: thigh
        // 0.43, shin 0.42, upper arm 0.28, forearm 0.25. Seated: the knee bends forward 90 deg. Lying: the pelvis is
        // turned 90 deg about y, so the same local "down" lies flat.
        for (int side = 0; side < 2; ++side) {
            const float y = side == 0 ? 0.1f : -0.1f;
            const int thigh = side == 0 ? 8 : 16, calf = side == 0 ? 12 : 20, foot = RigOf(side == 0 ? 13 : 21);
            set(thigh, 1, id, { 0, y, -0.05f });
            set(calf, thigh, id, p_Posture == Posture::Seated ? V { 0.43f, 0, 0 } : V { 0, 0, -0.43f });
            set(foot, calf, id, { 0, 0, -0.42f });
            const int upper = side == 0 ? 25 : 50, fore = side == 0 ? 29 : 54, hand = RigOf(side == 0 ? 33 : 58);
            set(upper, 4, id, { 0, 2 * y, 0.15f });
            set(fore, upper, id, { 0, 0, -0.28f });
            set(hand, fore, id, { 0, 0, -0.25f });
        }
        par[n] = 1; // the extra table entry, never read

        // Expected model head, textbook: p = rotate(conj(q_a), p) + pos_a up the chain.
        V e { p[m_HeadIdx].m_Pos[0], p[m_HeadIdx].m_Pos[1], p[m_HeadIdx].m_Pos[2] };
        for (int c = m_HeadIdx; par[c] > 0; c = par[c]) {
            const auto& a = p[par[c]];
            V r = Rotate(Conj({ a.m_Rot[0], a.m_Rot[1], a.m_Rot[2], a.m_Rot[3] }), e);
            e = { r.x + a.m_Pos[0], r.y + a.m_Pos[1], r.z + a.m_Pos[2] };
        }
        m_ExpectedModel = e;

        // Map: global ID k -> rig index k, except 7 <-> 40 swapped. 64 buckets, chains by insertion.
        uint32_t* buckets = (uint32_t*)(m_Mem + 0x6000);
        uint8_t* nodes = m_Mem + 0x7000;
        const uint32_t nb = 64;
        for (uint32_t b = 0; b < nb; ++b) buckets[b] = 0xFFFFFFFF;
        for (int k = 0; k < n; ++k) {
            int v = RigOf(k);
            uint32_t b = Fnv(k) % nb;
            uint32_t* node = (uint32_t*)(nodes + 12 * k);
            node[0] = buckets[b];
            ((int32_t*)node)[1] = k;
            ((int32_t*)node)[2] = v;
            buckets[b] = k;
        }
        *(uint32_t*)(bd + 0x128) = n;
        *(uint32_t*)(bd + 0x130) = nb;
        *(uintptr_t*)(bd + 0x138) = (uintptr_t)buckets;
        *(uintptr_t*)(bd + 0x140) = (uintptr_t)nodes;

        float c = std::cos(p_Yaw * 3.14159265f / 180.f), s = std::sin(p_Yaw * 3.14159265f / 180.f);
        m_World.XAxis = { c, s, 0 };
        m_World.YAxis = { -s, c, 0 };
        m_World.ZAxis = { 0, 0, 1 };
        m_World.Trans = { 10, 20, 3 };
    }

    V ExpectedWorld() const {
        const V e = m_ExpectedModel;
        const SMatrix43& w = m_World;
        return { e.x * w.XAxis.x + e.y * w.YAxis.x + e.z * w.ZAxis.x + w.Trans.x,
                 e.x * w.XAxis.y + e.y * w.YAxis.y + e.z * w.ZAxis.y + w.Trans.y,
                 e.x * w.XAxis.z + e.y * w.YAxis.z + e.z * w.ZAxis.z + w.Trans.z };
    }

    // Map entry for a global ID: its node (index = ID here).
    int32_t* Node(int id) { return (int32_t*)(m_Mem + 0x7000 + 12 * id); }
};

BoneReader g_Reader;

BoneFail Run(Npc& p_Npc, SVector3* p_Out = nullptr) {
    g_Reader.BeginFrame();
    SVector3 h;
    BoneFail why = BoneFail::Count;
    bool ok = g_Reader.TryGetHeadBone(p_Npc.Actor(), p_Npc.m_World, h, why);
    if (p_Out) *p_Out = h;
    if (ok != (why == BoneFail::None)) { ++g_Fail; printf("FAIL: return value disagrees with reason\n"); }
    return why;
}

void ExpectFail(const char* p_Name, Npc& p_Npc, BoneFail p_Expected) {
    BoneFail why = Run(p_Npc);
    CHECK(why == p_Expected, "%s: got '%s', expected '%s'", p_Name, BoneFailName(why), BoneFailName(p_Expected));
    printf("  %-42s -> %s\n", p_Name, BoneFailName(why));
}

void ExpectHead(const char* p_Name, Npc& p_Npc) {
    SVector3 h;
    BoneFail why = Run(p_Npc, &h);
    V e = p_Npc.ExpectedWorld();
    float err = std::sqrt((h.x - e.x) * (h.x - e.x) + (h.y - e.y) * (h.y - e.y) + (h.z - e.z) * (h.z - e.z));
    CHECK(why == BoneFail::None && err < 1e-4f, "%s: '%s', err %g", p_Name, BoneFailName(why), err);
    printf("  %-42s -> %s, head (%.3f %.3f %.3f), %.3f m above the foot, err %.1e\n", p_Name, BoneFailName(why), h.x,
           h.y, h.z, h.z - p_Npc.m_World.Trans.z, err);
}

#include "skeleton_tests.inc"

int main() {
    SetupModule(0x6B128685);
    g_Reader.Init(Base());
    CHECK(g_Reader.IsRightBuild(), "build gate should pass");

    Npc a;
    printf("Cases:\n");
    a.Build(Posture::Standing); ExpectHead("standing, yaw 30", a);
    a.Build(Posture::Standing, 200.f); ExpectHead("standing, yaw 200", a);
    a.Build(Posture::Seated); ExpectHead("seated", a);
    a.Build(Posture::Lying); ExpectHead("lying flat", a);

    // The conjugate matters: the same pose with plain rotation would put the head elsewhere. Check that the result
    // differs from the plain-rotation answer by more than the tolerance (the spine lean is about x).
    {
        a.Build(Posture::Standing);
        BoneReader::Entry* p = a.Pose();
        int32_t* par = a.Parents();
        V e { p[40].m_Pos[0], p[40].m_Pos[1], p[40].m_Pos[2] };
        for (int c = 40; par[c] > 0; c = par[c]) {
            const auto& q = p[par[c]];
            V r = Rotate({ q.m_Rot[0], q.m_Rot[1], q.m_Rot[2], q.m_Rot[3] }, e);
            e = { r.x + q.m_Pos[0], r.y + q.m_Pos[1], r.z + q.m_Pos[2] };
        }
        float d = std::hypot(e.x - a.m_ExpectedModel.x, e.y - a.m_ExpectedModel.y);
        CHECK(d > 0.05f, "plain and conj should differ, got %g", d);
        printf("  %-42s -> plain vs conj head differ by %.3f m\n", "convention check", d);
    }

    a.Build(Posture::Standing); *(uintptr_t*)(a.m_Mem + 0x90) = 0; ExpectFail("iface null", a, BoneFail::NullPointer);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Entity() + 0xE0) = 0; ExpectFail("bd null", a, BoneFail::NullPointer);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Entity() + 0x150) = 0; ExpectFail("network null", a, BoneFail::NullPointer);
    a.Build(Posture::Standing); *(uintptr_t*)(a.X() + 0x110) = 0; ExpectFail("pose begin null", a, BoneFail::NullPointer);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Bd() + 0x78) = 0; ExpectFail("parent table null", a, BoneFail::NullPointer);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Bd() + 0x138) = 0; ExpectFail("map buckets null", a, BoneFail::MapBad);
    a.Build(Posture::Standing); *(uint32_t*)(a.Bd() + 0x128) = 0; ExpectFail("map empty", a, BoneFail::MapBad);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Entity()) += 8; ExpectFail("entity vtable wrong", a, BoneFail::VtableMismatch);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Entity() + 0x88) += 8; ExpectFail("iface vtable wrong", a, BoneFail::VtableMismatch);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Bd()) += 8; ExpectFail("bd vtable wrong", a, BoneFail::VtableMismatch);
    a.Build(Posture::Standing); *(uint32_t*)(a.Bd() + 0xB0) = 230; ExpectFail("bd count != network count", a, BoneFail::CountMismatch);
    a.Build(Posture::Standing); *(uint32_t*)(a.Bd() + 0xB0) = 10; *(uintptr_t*)(a.X() + 0x118) = (uintptr_t)a.Pose() + 320;
    ExpectFail("n = 10 (under 20)", a, BoneFail::CountMismatch);
    a.Build(Posture::Standing); *(int32_t*)(a.X() + 0x10C) = 1; ExpectFail("busy flag", a, BoneFail::Busy);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Bd() + 0x80) = (uintptr_t)a.Parents() + 4 * 200; ExpectFail("parent table 200 < n", a, BoneFail::TableTooSmall);
    a.Build(Posture::Standing); a.Node(7)[1] = 9999; ExpectFail("head ID 7 not in map", a, BoneFail::HeadMissing);
    a.Build(Posture::Standing); a.Node(7)[2] = 500; ExpectFail("head value out of range", a, BoneFail::HeadMissing);
    a.Build(Posture::Standing); a.Node(1)[1] = 9999; ExpectFail("pelvis ID 1 not in map", a, BoneFail::PelvisMissing);
    a.Build(Posture::Standing);
    {   // bucket chain that loops: the head's node points to itself and its key no longer matches
        a.Node(7)[1] = 9999; a.Node(7)[0] = 7;
        uint32_t* buckets = (uint32_t*)(a.m_Mem + 0x6000);
        buckets[Fnv(7) % 64] = 7;
    }
    ExpectFail("map chain cycle", a, BoneFail::MapBad);
    a.Build(Posture::Standing); a.Parents()[3] = 5; ExpectFail("parent cycle 3->5->4->3", a, BoneFail::BadBone);
    a.Build(Posture::Standing); a.Parents()[6] = 300; ExpectFail("parent index >= n", a, BoneFail::BadBone);
    a.Build(Posture::Standing); a.Parents()[2] = 0; ExpectFail("chain skips the pelvis", a, BoneFail::ChainNoPelvis);
    a.Build(Posture::Standing); a.Pose()[4].m_Rot[3] = 3.f; ExpectFail("non-unit quaternion on chain", a, BoneFail::BadBone);
    a.Build(Posture::Standing); a.Pose()[40].m_Pos[0] = NAN; ExpectFail("NaN head position", a, BoneFail::BadBone);
    a.Build(Posture::Standing);
    for (int i = 0; i < a.n; ++i) { a.Pose()[i].m_Pos[0] = a.Pose()[i].m_Pos[1] = a.Pose()[i].m_Pos[2] = 0; }
    ExpectFail("identity rig (all bones at origin)", a, BoneFail::IdentityRig);
    a.Build(Posture::Standing);
    for (int i = 2; i <= 6; ++i) a.Pose()[i].m_Pos[2] = -0.1f;
    a.Pose()[40].m_Pos[2] = -0.1f; ExpectFail("head below pelvis (flipped)", a, BoneFail::ImplausibleHeight);
    a.Build(Posture::Standing);
    for (int i = 2; i <= 6; ++i) a.Pose()[i].m_Pos[2] = 0.03f;
    ExpectFail("torso 0.25 m (spine bone as head)", a, BoneFail::ImplausibleHeight);
    a.Build(Posture::Standing); a.Pose()[1].m_Pos[2] = 50.f; ExpectFail("pelvis 50 m up", a, BoneFail::ImplausibleOffset);
    a.Build(Posture::Standing); a.m_World.ZAxis = { 0, 0, 3 }; ExpectFail("world matrix scaled x3", a, BoneFail::ImplausibleOffset);
    a.Build(Posture::Standing); a.Pose()[1].m_Pos[0] = 1.5f; ExpectFail("head 1.5 m beside the foot", a, BoneFail::ImplausibleOffset);
    a.Build(Posture::Standing); a.m_World.Trans.x = NAN; ExpectFail("world matrix NaN", a, BoneFail::NotFinite);
    {
        SVector3 h; BoneFail why;
        g_Reader.BeginFrame();
        g_Reader.TryGetHeadBone(0, a.m_World, h, why);
        CHECK(why == BoneFail::NullPointer, "actor 0: %s", BoneFailName(why));
        printf("  %-42s -> %s\n", "actor address 0", BoneFailName(why));
    }

    // Unreadable memory: reserved only, freed, guard page. No crash, Unreadable.
    {
        uint8_t* reserved = (uint8_t*)VirtualAlloc(nullptr, 0x10000, MEM_RESERVE, PAGE_READWRITE);
        a.Build(Posture::Standing); *(uintptr_t*)(a.Entity() + 0xE0) = (uintptr_t)reserved;
        ExpectFail("bd in reserved memory", a, BoneFail::Unreadable);
        uint8_t* freed = (uint8_t*)VirtualAlloc(nullptr, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        VirtualFree(freed, 0, MEM_RELEASE);
        a.Build(Posture::Standing); *(uintptr_t*)(a.Bd() + 0x78) = (uintptr_t)freed;
        *(uintptr_t*)(a.Bd() + 0x80) = (uintptr_t)freed + 4 * 300;
        ExpectFail("parent table in freed memory", a, BoneFail::Unreadable);
        uint8_t* guard = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE | PAGE_GUARD);
        a.Build(Posture::Standing); *(uintptr_t*)(a.Entity() + 0x150) = (uintptr_t)guard;
        ExpectFail("network on a guard page", a, BoneFail::Unreadable);
        MEMORY_BASIC_INFORMATION mbi {};
        VirtualQuery(guard, &mbi, sizeof(mbi));
        CHECK((mbi.Protect & PAGE_GUARD) != 0, "guard flag must still be set (never touched)");
        a.Build(Posture::Standing); *(uintptr_t*)(a.m_Mem + 0x90) = 0xFFFF800000001000ull;
        ExpectFail("iface kernel address", a, BoneFail::Unreadable);
        a.Build(Posture::Standing); *(uintptr_t*)(a.m_Mem + 0x90) = (uintptr_t)reserved + 0x88;
        ExpectFail("entity in reserved memory", a, BoneFail::Unreadable);
    }

    // Pages asked about together (network with bone data; pose header, parent table, map buckets, map nodes): one bad page
    // fails the read and stays untouched, whatever the good pages beside it said. And a good read keeps its answer.
    {
        struct Case { const char* m_Name; std::function<void(Npc&, uintptr_t)> m_Point; };
        const Case s_Cases[] = {
            { "bone data", [](Npc& n, uintptr_t p) { *(uintptr_t*)(n.Entity() + 0xE0) = p; } },
            { "pose header", [](Npc& n, uintptr_t p) { *(uintptr_t*)(*(uintptr_t*)(n.Entity() + 0x150) + 0x18) = p; } },
            { "parent table", [](Npc& n, uintptr_t p) { *(uintptr_t*)(n.Bd() + 0x78) = p; *(uintptr_t*)(n.Bd() + 0x80) = p + 4 * 300; } },
            { "map buckets", [](Npc& n, uintptr_t p) { *(uintptr_t*)(n.Bd() + 0x138) = p; } },
            { "map nodes", [](Npc& n, uintptr_t p) { *(uintptr_t*)(n.Bd() + 0x140) = p; } },
        };
        for (const Case& s_Case : s_Cases) {
            for (DWORD s_Protect : { DWORD(PAGE_READWRITE | PAGE_GUARD), DWORD(PAGE_NOACCESS), DWORD(PAGE_READWRITE | PAGE_NOCACHE) }) {
                // No-cache has to be there from the start: VirtualProtect ignores it on a page in use.
                const bool s_NoCache = (s_Protect & PAGE_NOCACHE) != 0;
                auto* s_Page = (uint8_t*)VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, s_NoCache ? s_Protect : PAGE_READWRITE);
                std::memset(s_Page, 0, 0x2000); // in the working set, so only the protection can fail it
                DWORD s_Old;
                VirtualProtect(s_Page, 0x2000, s_Protect, &s_Old);
                a.Build(Posture::Standing);
                s_Case.m_Point(a, (uintptr_t)s_Page);
                BoneFail s_Why = Run(a);
                MEMORY_BASIC_INFORMATION s_Info {};
                VirtualQuery(s_Page, &s_Info, sizeof(s_Info));
                CHECK(s_Why == BoneFail::Unreadable, "%s, protection 0x%lx: %s", s_Case.m_Name, s_Protect, BoneFailName(s_Why));
                CHECK(s_Info.Protect == s_Protect, "%s: protection was 0x%lx, now 0x%lx", s_Case.m_Name, s_Protect, s_Info.Protect);
                VirtualFree(s_Page, 0, MEM_RELEASE);
            }
            printf("  %-42s -> guard, no-access and no-cache pages refused, untouched\n", s_Case.m_Name);
        }
        a.Build(Posture::Standing);
        ExpectHead("good read after the bad ones", a);
    }

    // VirtualQuery budget: two non-resident pages in one frame, the second fails without a VirtualQuery.
    {
        uint8_t* r1 = (uint8_t*)VirtualAlloc(nullptr, 0x10000, MEM_RESERVE, PAGE_READWRITE);
        Npc b; b.Build(Posture::Standing); *(uintptr_t*)(b.Entity() + 0xE0) = (uintptr_t)r1;
        Npc c; c.Build(Posture::Standing); *(uintptr_t*)(c.Entity() + 0xE0) = (uintptr_t)r1 + 0x8000;
        g_Reader.BeginFrame();
        SVector3 h; BoneFail w1, w2;
        g_Reader.TryGetHeadBone(b.Actor(), b.m_World, h, w1);
        g_Reader.TryGetHeadBone(c.Actor(), c.m_World, h, w2);
        CHECK(g_Reader.FrameStats().m_VirtualQueries == 1, "VirtualQuery budget: %u", g_Reader.FrameStats().m_VirtualQueries);
        printf("  %-42s -> %s / %s, VirtualQuery calls %u\n", "budget: two cold pages in one frame", BoneFailName(w1),
               BoneFailName(w2), g_Reader.FrameStats().m_VirtualQueries);
    }

    // Wrong build: the gate fails every read.
    SetupModule(0x6B128686);
    {
        BoneReader r; r.Init(Base());
        a.Build(Posture::Standing);
        SVector3 h; BoneFail why;
        r.BeginFrame();
        r.TryGetHeadBone(a.Actor(), a.m_World, h, why);
        CHECK(!r.IsRightBuild() && why == BoneFail::WrongBuild, "wrong build: %s", BoneFailName(why));
        printf("  %-42s -> %s (PE 0x%08X)\n", "wrong build", BoneFailName(why), r.PeTimestamp());
    }
    SetupModule(0x6B128685);

    // Torn: a writer thread rewrites the head chain between two valid poses (A: spine straight, B: spine bent), with
    // the busy flag as the game uses it, and sometimes without it. Every accepted head must be exactly A's or B's.
    {
        Npc t; t.Build(Posture::Standing);
        std::vector<BoneReader::Entry> poseA(t.Pose(), t.Pose() + t.n);
        V headA = t.ExpectedWorld();
        for (int i = 2; i <= 6; ++i) { Q q = AxisAngle(1, 0, 0, 25.f); std::memcpy(t.Pose()[i].m_Rot, &q, 16); }
        // recompute B's expected
        Npc tb = t; // shares memory pointer; compute expected by rebuilding math only
        V e { t.Pose()[40].m_Pos[0], t.Pose()[40].m_Pos[1], t.Pose()[40].m_Pos[2] };
        for (int c = 40; t.Parents()[c] > 0; c = t.Parents()[c]) {
            const auto& q = t.Pose()[t.Parents()[c]];
            V r = Rotate(Conj({ q.m_Rot[0], q.m_Rot[1], q.m_Rot[2], q.m_Rot[3] }), e);
            e = { r.x + q.m_Pos[0], r.y + q.m_Pos[1], r.z + q.m_Pos[2] };
        }
        tb.m_ExpectedModel = e;
        V headB = tb.ExpectedWorld();
        std::vector<BoneReader::Entry> poseB(t.Pose(), t.Pose() + t.n);

        // gapMicros 0: adversarial, rewrites as fast as it can (much faster than one read). Otherwise each write is a
        // whole-pose copy in index order, as the game's memcpy at 0xFE521C, then a pause.
        for (int mode = 0; mode < 4; ++mode) {
            const int gapMicros = mode <= 1 ? 200 : mode == 2 ? 20 : 0;
            const bool alwaysFlag = mode == 0;
            std::atomic<bool> stop = false;
            std::atomic<long> writes = 0;
            volatile int32_t* busy = (volatile int32_t*)(t.X() + 0x10C);
            std::thread writer([&] {
                bool useB = false;
                while (!stop) {
                    const auto& src = useB ? poseB : poseA;
                    const bool flag = alwaysFlag || (writes & 3) != 0; // else one write in four without the busy flag
                    if (flag) *busy = 1;
                    const int last = gapMicros == 0 ? 6 : t.n - 1;
                    for (int i = 1; i <= last; ++i) {
                        volatile float* dst = t.Pose()[i].m_Rot;
                        for (int k = 0; k < 4; ++k) dst[k] = src[i].m_Rot[k];
                    }
                    if (flag) *busy = 0;
                    useB = !useB;
                    ++writes;
                    auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(gapMicros);
                    while (gapMicros && std::chrono::steady_clock::now() < until) {}
                }
            });
            int ok = 0, mixed = 0, tornN = 0, busyN = 0, other = 0;
            auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            while (std::chrono::steady_clock::now() < until) {
                SVector3 h; BoneFail why;
                g_Reader.BeginFrame();
                if (g_Reader.TryGetHeadBone(t.Actor(), t.m_World, h, why)) {
                    float da = std::hypot(h.x - headA.x, h.y - headA.y, h.z - headA.z);
                    float db = std::hypot(h.x - headB.x, h.y - headB.y, h.z - headB.z);
                    if (da < 1e-4f || db < 1e-4f) ++ok; else ++mixed;
                }
                else if (why == BoneFail::Torn) ++tornN;
                else if (why == BoneFail::Busy) ++busyN;
                else ++other;
            }
            stop = true;
            writer.join();
            printf("  torn stress, gap %3d us, %s, 2 s: %d exact, %d MIXED, %d torn, %d busy, %d other (%ld writes); "
                   "A-B head %.3f m\n", gapMicros, alwaysFlag ? "always busy flag" : "1 in 4 unflagged", ok, mixed, tornN, busyN, other, writes.load(),
                   std::hypot(headA.x - headB.x, headA.y - headB.y, headA.z - headB.z));
            if (alwaysFlag) CHECK(mixed == 0, "torn stress: %d mixed heads accepted", mixed);
        }
    }

    // Cost: 10 and 30 NPCs, each in its own region. A search frame reads min(16, N) candidates plus the locked one; a
    // tracking frame reads the locked one only.
    printf("\nCost (this machine, all pages resident):\n");
    for (int count : { 10, 30 }) {
        std::vector<Npc> npcs(count);
        for (auto& npc : npcs) npc.Build(Posture::Standing);
        for (int mode = 0; mode < 2; ++mode) {
            const int reads = mode == 0 ? std::min(16, count) + 1 : 1;
            const int frames = 3000;
            double total = 0, worst = 0;
            uint64_t copies = 0, queries = 0, vq = 0;
            for (int f = 0; f < frames; ++f) {
                auto t0 = std::chrono::steady_clock::now();
                g_Reader.BeginFrame();
                for (int k = 0; k < reads; ++k) {
                    Npc& npc = npcs[(k + f) % count];
                    SVector3 h; BoneFail why;
                    if (!g_Reader.TryGetHeadBone(npc.Actor(), npc.m_World, h, why)) { ++g_Fail; break; }
                }
                double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
                total += us; worst = std::max(worst, us);
                copies += g_Reader.FrameStats().m_Copies; queries += g_Reader.FrameStats().m_PageQueries;
                vq += g_Reader.FrameStats().m_VirtualQueries;
            }
            printf("  %2d NPCs, %s: %2d bone reads/frame, %.1f us/frame avg, %.1f worst, %.1f us/read; per read %.1f "
                   "copies, %.1f page queries; VirtualQuery %llu total\n",
                   count, mode == 0 ? "search frame  " : "tracking frame", reads, total / frames, worst,
                   total / frames / reads, double(copies) / frames / reads, double(queries) / frames / reads,
                   (unsigned long long)vq);
        }
    }

    SkeletonTests();
    SchedulerTests();

    printf("\n%d checks passed, %d failed\n", g_Pass, g_Fail);
    return g_Fail == 0 ? 0 : 1;
}
