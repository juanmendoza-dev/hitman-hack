// Off-game benchmark of the real AimAssist.dll. This file builds a stand-in ZHMModSDK.dll: the few SDK symbols the mod
// imports, over a made-up world of NPCs with the memory layout BoneRead.cpp expects. The mod's own code runs unchanged,
// as compiled for the game. What it can't show: the game's own functions (IsAlive, Digital, the camera call are stubs)
// and the real DrawLine3D (here: the same two frustum tests and vertex writes, no GPU).
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <Windows.h>
#include <intrin.h>
#include <DbgHelp.h>

#include <spdlog/sinks/stdout_sinks.h>

#include <Functions.h>
#include <Globals.h>
#include <Hooks.h>
#include <IModSDK.h>
#include <IPluginInterface.h>
#include <IRenderer.h>
#include <Logging.h>
#include <Glacier/ZActor.h>
#include <Glacier/ZCameraEntity.h>
#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZInputActionManager.h>
#include <Glacier/ZRender.h>
#include <Glacier/ZSpatialEntity.h>
#include <Glacier/ZTypeRegistry.h>

// The fake NPC skeletons of the bone read test.
#define main BoneReadTestMain
#include "../headbone/bone_read_test.cpp"
#undef main

// The mod's class, to tick its boxes and read its state. Must be the header of the DLL under test.
#define private public
#include "AimAssist.h"
#undef private

// ---- The SDK's exports ----

ZGameLoopManager* Globals::GameLoopManager;
ZTypeRegistry** Globals::TypeRegistry;
ZActorManager* Globals::ActorManager;
uint16_t* Globals::NextActorId;
ZRenderManager* Globals::RenderManager;
ZInputActionManager* Globals::InputActionManager;
int* Globals::InputActionManager_BindMem;
int* Globals::InputActionManager_Seq;
ZHitman5Module* Globals::Hitman5Module;
ZCollisionManager** Globals::CollisionManager;
const ZGuid ZGuid::Empty {};

namespace {
    template <class F>
    struct FakeFunction : EngineFunction<F> {
        explicit FakeFunction(void* p_Address) : EngineFunction<F>(p_Address) {}
    };

    // The SDK's HookImpl without MinHook: same lock, same detour list.
    template <class F>
    struct FakeHook;

    template <class R, class... A>
    struct FakeHook<R(A...)> : Hook<R(A...)> {
        std::vector<HookBase::Detour*> m_Detours { nullptr };
        SRWLOCK m_Lock = SRWLOCK_INIT;

        explicit FakeHook(R (*p_Original)(A...)) { this->m_OriginalFunc = reinterpret_cast<void*>(p_Original); }

        void RemoveDetoursWithContext(void* p_Context) override {
            std::erase_if(m_Detours, [&](const HookBase::Detour* d) { return d && d->Context == p_Context; });
        }
        void RemoveAllDetours() override {}
        void AddDetourInternal(void* p_Context, void* p_Detour) override {
            m_Detours.insert(m_Detours.end() - 1, new HookBase::Detour { p_Context, p_Detour });
        }
        void RemoveDetourInternal(void*) override {}
        HookBase::Detour** GetDetours() override { return m_Detours.data(); }
        void LockForCall() override { AcquireSRWLockShared(&m_Lock); }
        void UnlockForCall() override { ReleaseSRWLockShared(&m_Lock); }
        void Remove() override {}
    };

    using FrameDelegate = ZDelegate<void(const SGameUpdateEvent&)>;
    std::vector<FrameDelegate> g_FrameUpdates;
    float g_MouseX = 0.f, g_MouseY = 0.f;
    bool g_AimHeld = false;
    alignas(16) uint8_t g_Camera[0x1000] = {};

    ZCameraEntity* CurrentCamera() { return reinterpret_cast<ZCameraEntity*>(g_Camera); }
    bool ReadDigital(ZInputAction* p_Action, int) {
        return g_AimHeld && std::strcmp(p_Action->m_szName, "AimAssistAimKey") == 0;
    }
    bool ParseAssignment(ZInputActionManager*, ZInputTokenStream*) { return true; }
    float ReadAnalog(ZInputAction* p_Action, int) {
        return std::strcmp(p_Action->m_szName, "eIAKBMLookHorizontal") == 0 ? g_MouseX
            : std::strcmp(p_Action->m_szName, "eIAKBMLookVertical") == 0    ? g_MouseY : 0.f;
    }
    void AddFrameUpdate(ZUpdateEventContainer*, const FrameDelegate& p_Delegate, int, EUpdateMode) {
        g_FrameUpdates.push_back(p_Delegate);
    }
    void RemoveFrameUpdate(ZUpdateEventContainer*, const FrameDelegate&, int, EUpdateMode) {}
    void ClearScene(ZEntitySceneContext*, bool) {}
    void RecoilWeapon(ZHM5WeaponRecoilController*, const TEntityRef<ZHM5ItemWeapon>&) {}

    template <class F, class P>
    EngineFunction<F>* MakeFunction(EngineFunction<F>*, P p_Function) {
        return new FakeFunction<F>(reinterpret_cast<void*>(p_Function));
    }
    template <class F, class P>
    Hook<F>* MakeHook(Hook<F>*, P p_Original) {
        return new FakeHook<F>(p_Original);
    }
}

#define FAKE_FUNCTION(Name, Target) \
    decltype(Functions::Name) Functions::Name = MakeFunction(static_cast<decltype(Functions::Name)>(nullptr), Target)
#define FAKE_HOOK(Name, Target) \
    decltype(Hooks::Name) Hooks::Name = MakeHook(static_cast<decltype(Hooks::Name)>(nullptr), Target)

FAKE_FUNCTION(GetCurrentCamera, &CurrentCamera);
FAKE_FUNCTION(ZInputAction_Digital, &ReadDigital);
FAKE_FUNCTION(ZInputTokenStream_ParseToken, static_cast<void*>(nullptr));
FAKE_FUNCTION(ZInputActionManager_ParseAsignment, &ParseAssignment);
FAKE_HOOK(ZInputAction_Analog, &ReadAnalog);
FAKE_HOOK(ZUpdateEventContainer_AddDelegate, &AddFrameUpdate);
FAKE_HOOK(ZUpdateEventContainer_RemoveDelegate, &RemoveFrameUpdate);
FAKE_HOOK(ZEntitySceneContext_ClearScene, &ClearScene);
FAKE_HOOK(ZHM5WeaponRecoilController_RecoilWeapon, &RecoilWeapon);

ZString::~ZString() { Free(); }
void ZString::Allocate(const char* p_Text, uint32_t p_Size) {
    auto* s_Impl = static_cast<ZImpl*>(std::malloc(sizeof(ZImpl) + p_Size + 1));
    auto* s_Text = reinterpret_cast<char*>(s_Impl + 1);
    s_Impl->m_nRefcount = 1;
    std::memcpy(s_Text, p_Text, p_Size);
    s_Text[p_Size] = 0;
    m_nLength = p_Size;
    m_pChars = s_Text;
}
void ZString::Free() {
    if (IsAllocated() && _InterlockedDecrement(&GetImpl()->m_nRefcount) == 0) std::free(GetImpl());
}

LoggerList GetLoggers() {
    static auto s_Logger = std::make_shared<spdlog::logger>("bench", std::make_shared<spdlog::sinks::stdout_sink_st>());
    static spdlog::logger* s_Raw = s_Logger.get();
    static const bool s_Ready = (s_Logger->set_pattern("  log: %v"), true);
    (void)s_Ready;
    return { &s_Raw, 1 };
}

// Every ImGui import ends here (exports.def): the bench never opens the menu.
extern "C" uint64_t ImGuiStub() {
    printf("an ImGui function was called\n");
    ExitProcess(3);
}

// ---- Interfaces with many methods: a table of do-nothing slots, with the used ones filled in ----

namespace {
    size_t g_CalledSlot = 0;
    constexpr size_t c_Slots = 128;

    template <size_t N>
    uint64_t RecordSlot(void*, uint64_t p_Second) {
        g_CalledSlot = N;
        return p_Second; // where a returned struct goes
    }
    uint64_t DoNothing() { return 0; }

    template <size_t... N>
    std::array<void*, sizeof...(N)> MakeRecorder(std::index_sequence<N...>) {
        return { reinterpret_cast<void*>(&RecordSlot<N>)... };
    }

    template <class I>
    struct FakeInterface {
        std::array<void*, c_Slots> m_Table;
        void* m_Object = nullptr;

        FakeInterface() {
            m_Table.fill(reinterpret_cast<void*>(&DoNothing));
            m_Object = m_Table.data();
        }
        I* Get() { return reinterpret_cast<I*>(&m_Object); }

        // p_Call makes one call to the method p_Function should answer.
        template <class C, class F>
        void Set(C p_Call, F p_Function) {
            static auto s_Recorder = MakeRecorder(std::make_index_sequence<c_Slots> {});
            void* s_Object = s_Recorder.data();
            I* volatile s_Interface = reinterpret_cast<I*>(&s_Object);
            p_Call(s_Interface);
            m_Table[g_CalledSlot] = reinterpret_cast<void*>(p_Function);
        }
    };

    FakeInterface<IModSDK> g_Sdk;
    FakeInterface<IRenderer> g_Renderer;
    bool g_Timing = false;
    bool g_Faults = false;

    // ---- The camera and the drawing side ----

    constexpr float c_Height = 1080.f;
    float g_Width = 1920.f; // a recording can have another shape of screen
    __m128 g_ViewProjection[4];
    __m128 g_PlaneX[2], g_PlaneY[2], g_PlaneZ[2], g_PlaneW[2];
    float g_Yaw = 0.f, g_Pitch = 0.f; // degrees
    struct LineVertex { float m_Values[7]; };
    std::vector<LineVertex> g_Lines(1 << 16);
    size_t g_LineCount = 0;

    bool WorldToScreen(void*, const SVector3& p, SVector2& p_Out) {
        const __m128 v = _mm_add_ps(
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(p.x), g_ViewProjection[0]), _mm_mul_ps(_mm_set1_ps(p.y), g_ViewProjection[1])),
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(p.z), g_ViewProjection[2]), g_ViewProjection[3]));
        alignas(16) float s[4];
        _mm_store_ps(s, v);
        if (s[3] <= 0.000001f) return false;
        const float s_Inverse = 1.f / s[3];
        p_Out.x = (1.f + s[0] * s_Inverse) * 0.5f * g_Width;
        p_Out.y = (1.f - s[1] * s_Inverse) * 0.5f * c_Height;
        return true;
    }

    bool InFrustum(void*, const SVector3& p) {
        for (int i = 0; i < 2; ++i) {
            const __m128 d = _mm_add_ps(
                _mm_add_ps(_mm_mul_ps(g_PlaneX[i], _mm_set1_ps(p.x)), _mm_mul_ps(g_PlaneY[i], _mm_set1_ps(p.y))),
                _mm_add_ps(_mm_mul_ps(g_PlaneZ[i], _mm_set1_ps(p.z)), g_PlaneW[i]));
            if (_mm_movemask_ps(d)) return false;
        }
        return true;
    }

    void DrawLine(void*, const SVector3& a, const SVector3& b, const SVector4& p_From, const SVector4& p_To) {
        if (!InFrustum(nullptr, a) && !InFrustum(nullptr, b)) return;
        if (g_LineCount + 2 > g_Lines.size()) return;
        g_Lines[g_LineCount++] = { { a.x, a.y, a.z, p_From.x, p_From.y, p_From.z, p_From.w } };
        g_Lines[g_LineCount++] = { { b.x, b.y, b.z, p_To.x, p_To.y, p_To.z, p_To.w } };
    }

    uint8_t* g_RenderManager = nullptr;
    const SVector3 c_CameraPosition(0.f, -2.5f, 1.75f);

    // Camera at p looking along f, with r to its right and u up. The scales are the projection's m11 and m22. The mod's
    // forward is the camera entity's -Z axis.
    void PlaceView(const SVector3& r, const SVector3& u, const SVector3& f, const SVector3& p, float s_ScaleX, float s_ScaleY) {
        auto* s_Camera = CurrentCamera();
        s_Camera->m_mTransform.XAxis = r;
        s_Camera->m_mTransform.YAxis = u;
        s_Camera->m_mTransform.ZAxis = SVector3(-f.x, -f.y, -f.z);
        s_Camera->m_mTransform.Trans = p;

        const auto Dot = [](const SVector3& a, const SVector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
        // clip = (right, up, near / depth, depth), row vectors. Reverse Z as in the game.
        const float m[4][4] = {
            { r.x * s_ScaleX, u.x * s_ScaleY, 0.f, f.x }, { r.y * s_ScaleX, u.y * s_ScaleY, 0.f, f.y },
            { r.z * s_ScaleX, u.z * s_ScaleY, 0.f, f.z }, { -Dot(p, r) * s_ScaleX, -Dot(p, u) * s_ScaleY, 0.1f, -Dot(p, f) }
        };
        for (int i = 0; i < 4; ++i) g_ViewProjection[i] = _mm_loadu_ps(m[i]);

        // Inside: w +- x >= 0, w +- y >= 0, w - z >= 0. Padded to eight planes.
        float s_Planes[8][4];
        for (int i = 0; i < 4; ++i) {
            s_Planes[0][i] = m[i][3] + m[i][0]; s_Planes[1][i] = m[i][3] - m[i][0];
            s_Planes[2][i] = m[i][3] + m[i][1]; s_Planes[3][i] = m[i][3] - m[i][1];
            s_Planes[4][i] = m[i][3] - m[i][2]; s_Planes[5][i] = s_Planes[6][i] = s_Planes[7][i] = s_Planes[4][i];
        }
        for (int i = 0; i < 2; ++i) {
            const auto* q = s_Planes + 4 * i;
            g_PlaneX[i] = _mm_setr_ps(q[0][0], q[1][0], q[2][0], q[3][0]);
            g_PlaneY[i] = _mm_setr_ps(q[0][1], q[1][1], q[2][1], q[3][1]);
            g_PlaneZ[i] = _mm_setr_ps(q[0][2], q[1][2], q[2][2], q[3][2]);
            g_PlaneW[i] = _mm_setr_ps(q[0][3], q[1][3], q[2][3], q[3][3]);
        }

        auto& s_Constants = Globals::RenderManager->m_pDevice->m_Constants;
        s_Constants.cameraRight = r; s_Constants.cameraUp = u; s_Constants.cameraFwd = f; s_Constants.cameraPos = p;
        s_Constants.cameraViewToClip.m11 = s_ScaleX; s_Constants.cameraViewToClip.m22 = s_ScaleY;
    }

    // Looking along p_Yaw and p_Pitch, degrees, without roll.
    void PlaceViewAt(float p_Yaw, float p_Pitch, const SVector3& p_Position, float p_ScaleX, float p_ScaleY) {
        const float s_Yaw = p_Yaw * 3.14159265f / 180.f, s_Pitch = p_Pitch * 3.14159265f / 180.f;
        const SVector3 f(std::cos(s_Pitch) * std::cos(s_Yaw), std::cos(s_Pitch) * std::sin(s_Yaw), std::sin(s_Pitch));
        const SVector3 r(std::sin(s_Yaw), -std::cos(s_Yaw), 0.f);
        const SVector3 u(r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x);
        PlaceView(r, u, f, p_Position, p_ScaleX, p_ScaleY);
    }

    // Camera at c_CameraPosition, 60 deg vertical FOV.
    void PlaceCamera() {
        const float s_ScaleY = 1.f / std::tan(30.f * 3.14159265f / 180.f), s_ScaleX = s_ScaleY * c_Height / g_Width;
        PlaceViewAt(g_Yaw, g_Pitch, c_CameraPosition, s_ScaleX, s_ScaleY);
    }

    // ---- The world ----

    constexpr int c_Types = 12000; // in the registry; a guess at the game's number, sets the cache misses per lookup
    std::vector<Npc> g_Npcs;
    Npc g_Player;
    STypeID* g_SpatialType = nullptr;
    TEntityRef<ZHitman5>* LocalPlayer(void*, TEntityRef<ZHitman5>* p_Out);
    bool AlwaysTrue() { return true; }

    struct RawArray { void* m_Begin; void* m_End; void* m_Capacity; };

    void MakeRegistry() {
        struct Node { int32_t m_Next; ZString m_Name { std::string_view("") }; STypeID* m_Type; };
        static_assert(sizeof(Node) == sizeof(THashMapNode<TPair<ZString, STypeID*>>));
        auto* s_Raw = static_cast<uint8_t*>(std::calloc(1, sizeof(ZTypeRegistry)));
        auto* s_Info = reinterpret_cast<SHashMapInfo<Node>*>(&reinterpret_cast<ZTypeRegistry*>(s_Raw)->m_types.m_info);
        auto* s_Nodes = new Node[c_Types];
        auto* s_Buckets = new uint32_t[c_Types];
        std::fill_n(s_Buckets, c_Types, UINT32_MAX);

        for (int i = 0; i < c_Types; ++i) {
            auto* s_Name = new std::string(i == c_Types / 2 ? "ZSpatialEntity" : "ZSomeEngineType" + std::to_string(i));
            s_Nodes[i].m_Name = ZString(std::string_view(*s_Name));
            s_Nodes[i].m_Type = static_cast<STypeID*>(std::calloc(1, 64));
            const auto s_Bucket = TypeMapHashingPolicy::GetHashCode(s_Nodes[i].m_Name) % c_Types;
            s_Nodes[i].m_Next = static_cast<int32_t>(s_Buckets[s_Bucket]);
            s_Buckets[s_Bucket] = i;
            if (i == c_Types / 2) g_SpatialType = s_Nodes[i].m_Type;
        }

        s_Info->m_nBuckets = c_Types;
        s_Info->m_pBuckets = s_Buckets;
        s_Info->m_pNodes = reinterpret_cast<decltype(s_Info->m_pNodes)>(s_Nodes);
        static ZTypeRegistry* s_Registry = reinterpret_cast<ZTypeRegistry*>(s_Raw);
        Globals::TypeRegistry = &s_Registry;
    }

    // An entity type with 14 interfaces, ZSpatialEntity the sixth (where it really is isn't known).
    ZEntityType* MakeEntityType() {
        auto* s_Interfaces = new SInterfaceData[14];
        for (int i = 0; i < 14; ++i) s_Interfaces[i] = { static_cast<STypeID*>(std::calloc(1, 64)), 8 * i };
        s_Interfaces[5] = { g_SpatialType, -8 };
        auto* s_Type = static_cast<ZEntityType*>(std::calloc(1, sizeof(ZEntityType)));
        s_Type->m_pInterfaceData = reinterpret_cast<TArray<SInterfaceData>*>(
            new RawArray { s_Interfaces, s_Interfaces + 14, s_Interfaces + 14 });
        return s_Type;
    }

    // Turns a skeleton test NPC into an entity the mod's actor pass accepts.
    void MakeEntity(Npc& p_Npc, ZEntityType* p_Type) {
        static std::array<void*, 256> s_Table;
        s_Table.fill(reinterpret_cast<void*>(&AlwaysTrue));
        auto* s_Actor = reinterpret_cast<ZActor*>(p_Npc.m_Mem);
        *reinterpret_cast<void**>(static_cast<IActor*>(s_Actor)) = s_Table.data();
        *reinterpret_cast<ZEntityType**>(p_Npc.m_Mem + 8) = p_Type;
        reinterpret_cast<ZSpatialEntity*>(p_Npc.m_Mem)->m_mTransform = p_Npc.m_World;
    }

    ZEntityRef RefOf(Npc& p_Npc) {
        ZEntityRef s_Ref;
        *reinterpret_cast<void**>(&s_Ref) = p_Npc.m_Mem + 8;
        return s_Ref;
    }

    TEntityRef<ZHitman5>* LocalPlayer(void*, TEntityRef<ZHitman5>* p_Out) {
        p_Out->m_entityRef = RefOf(g_Player);
        p_Out->m_pInterfaceRef = reinterpret_cast<ZHitman5*>(g_Player.m_Mem);
        return p_Out;
    }

    // p_Count NPCs spread evenly over a disc of 100 m around 47, always the same ones.
    void MakeWorld(int p_Count) {
        g_Module = reinterpret_cast<uint8_t*>(GetModuleHandleA(nullptr));
        MakeRegistry();
        Globals::GameLoopManager = static_cast<ZGameLoopManager*>(std::calloc(1, 0x1000));
        Globals::InputActionManager = static_cast<ZInputActionManager*>(std::calloc(1, 0x1000));
        Globals::InputActionManager_BindMem = new int(0);
        Globals::InputActionManager_Seq = new int(0);
        Globals::NextActorId = new uint16_t(0);
        Globals::RenderManager = static_cast<ZRenderManager*>(std::calloc(1, sizeof(ZRenderManager)));
        using Device = std::remove_pointer_t<decltype(ZRenderManager::m_pDevice)>;
        Globals::RenderManager->m_pDevice = static_cast<Device*>(std::calloc(1, sizeof(Device)));
        Globals::ActorManager = static_cast<ZActorManager*>(std::calloc(1, sizeof(ZActorManager)));

        ZEntityType* s_Type = MakeEntityType();
        std::mt19937 s_Random(7);
        const auto Roll = [&] { return static_cast<float>(s_Random() % 100000) / 100000.f; };

        g_Player.Build(Posture::Standing);
        g_Player.m_World.Trans = SVector3(0.f, 0.f, 0.f);
        MakeEntity(g_Player, s_Type);
        g_Npcs.resize(p_Count);
        auto& s_Active = Globals::ActorManager->m_activatedActors;

        for (int i = 0; i < p_Count; ++i) {
            Npc& s_Npc = g_Npcs[i];
            const float s_Radius = 3.f + 97.f * std::sqrt(Roll()), s_Angle = 6.2831853f * Roll();
            s_Npc.Build(i % 4 == 0 ? Posture::Seated : Posture::Standing, 360.f * Roll());
            s_Npc.m_World.Trans = SVector3(s_Radius * std::cos(s_Angle), s_Radius * std::sin(s_Angle), 0.f);
            MakeEntity(s_Npc, s_Type);
            s_Active.data()[i].m_entityRef = RefOf(s_Npc);
            s_Active.data()[i].m_pInterfaceRef = reinterpret_cast<ZActor*>(s_Npc.m_Mem);
        }

        s_Active.m_nSize = p_Count;
    }

    void SetUpInterfaces() {
        using ActorRef = TEntityRef<ZHitman5>;
        static const ZString s_Empty(std::string_view(""));
        g_Sdk.Set([](IModSDK* p) { ActorRef r = p->GetLocalPlayer(); (void)r; }, &LocalPlayer);
        g_Sdk.Set([](IModSDK* p) { SVector2 s; p->WorldToScreen(SVector3(), s); }, &WorldToScreen);
        g_Sdk.Set([](IModSDK* p) { p->GetPluginSettingDouble(nullptr, s_Empty, s_Empty, 0.0); },
            +[](void*, void*, const ZString&, const ZString&, double p_Default) { return p_Default; });
        g_Sdk.Set([](IModSDK* p) { p->GetPluginSettingInt(nullptr, s_Empty, s_Empty, 0); },
            +[](void*, void*, const ZString&, const ZString&, int64 p_Default) { return p_Default; });
        // GetPluginSetting, declared right before GetPluginSettingInt. It returns a string, so it can't be recorded.
        g_Sdk.m_Table[g_CalledSlot - 1] = reinterpret_cast<void*>(
            +[](void*, ZString* p_Out, void*, const ZString&, const ZString&, const ZString& p_Default) {
                return new (p_Out) ZString(p_Default);
            });
        g_Sdk.Set([](IModSDK* p) { p->GetPluginSettingBool(nullptr, s_Empty, s_Empty, false); },
            +[](void*, void*, const ZString&, const ZString& p_Name, bool p_Default) {
                return p_Name.ToStringView() == "timing" ? g_Timing : p_Default;
            });
        g_Renderer.Set([](IRenderer* p) { SVector3 a; SVector4 c; p->DrawLine3D(a, a, c, c); }, &DrawLine);
        g_Renderer.Set([](IRenderer* p) { p->IsPointInsideViewFrustum(SVector3()); }, &InFrustum);
    }

    // ---- Measuring ----

    struct Series {
        std::vector<double> m_Micros;
        void Print(const char* p_Name) {
            std::sort(m_Micros.begin(), m_Micros.end());
            double s_Sum = 0;
            for (double v : m_Micros) s_Sum += v;
            printf("  %-34s median %8.2f us, avg %8.2f, p99 %8.2f\n", p_Name, m_Micros[m_Micros.size() / 2],
                s_Sum / m_Micros.size(), m_Micros[m_Micros.size() * 99 / 100]);
        }
    };

    double Now() {
        static const double s_Scale = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1e6 / f.QuadPart; }();
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return t.QuadPart * s_Scale;
    }

    // The game runs millions of instructions between two of our frames, so ours start with cold caches.
    void FlushCaches() {
        static std::vector<uint8_t> s_Junk(32 << 20);
        for (size_t i = 0; i < s_Junk.size(); i += 64) ++s_Junk[i];
    }

    AimAssist* g_Mod = nullptr;
    ZInputAction g_LookX("eIAKBMLookHorizontal"), g_LookY("eIAKBMLookVertical");

    // One game frame: input reads (the camera turns as the game's would), the mod's frame step, its drawing.
    void RunFrame(Series* p_Game, Series* p_Draw) {
        g_Yaw += -0.06f * Hooks::ZInputAction_Analog->Call(&g_LookX, 0);
        g_Pitch += -0.06f * Hooks::ZInputAction_Analog->Call(&g_LookY, 0);
        PlaceCamera();
        FlushCaches();
        SGameUpdateEvent s_Event {};
        const double s_Start = Now();
        for (auto& s_Update : g_FrameUpdates) s_Update(s_Event);
        const double s_Middle = Now();
        FlushCaches();
        g_LineCount = 0;
        const double s_DrawStart = Now();
        g_Mod->OnDraw3D(g_Renderer.Get());
        const double s_End = Now();
        if (p_Game) p_Game->m_Micros.push_back(s_Middle - s_Start);
        if (p_Draw) p_Draw->m_Micros.push_back(s_End - s_DrawStart);
    }

    uint64_t HashLines() {
        uint64_t s_Hash = 14695981039346656037ull;
        const auto* s_Bytes = reinterpret_cast<const uint8_t*>(g_Lines.data());
        for (size_t i = 0; i < g_LineCount * sizeof(LineVertex); ++i) s_Hash = (s_Hash ^ s_Bytes[i]) * 1099511628211ull;
        return s_Hash;
    }

    void Measure(const char* p_Name, int p_Frames) {
        Series s_Game, s_Draw;
        for (int i = 0; i < 40; ++i) RunFrame(nullptr, nullptr);
        for (int i = 0; i < p_Frames; ++i) RunFrame(&s_Game, &s_Draw);
        printf("%s: %zu lines, hash %016llx\n", p_Name, g_LineCount / 2, static_cast<unsigned long long>(HashLines()));
        s_Game.Print("game thread");
        s_Draw.Print("drawing");
    }

    // Pose pages lose their access and get it back while the mod reads them, so some reads fault after their page check.
    // The DLL has to catch each one itself: a miss ends the process.
    int CheckFaultsAreCaught() {
        std::vector<Npc*> s_Near;
        for (Npc& s_Npc : g_Npcs)
            if (std::hypot(s_Npc.m_World.Trans.x, s_Npc.m_World.Trans.y) < 25.f) s_Near.push_back(&s_Npc);

        std::atomic<bool> s_Stop = false;
        std::vector<std::thread> s_Flippers;
        for (size_t t = 0; t < 3; ++t) {
            s_Flippers.emplace_back([&, t] {
                for (size_t i = t; !s_Stop; i += 3) {
                    auto* s_Pose = reinterpret_cast<volatile uint8_t*>(s_Near[i % s_Near.size()]->Pose());
                    DWORD s_Old;
                    VirtualProtect(const_cast<uint8_t*>(s_Pose), 0x2000, PAGE_NOACCESS, &s_Old);
                    VirtualProtect(const_cast<uint8_t*>(s_Pose), 0x2000, PAGE_READWRITE, &s_Old);
                    // Back in the working set, as the game's own writes would do, or the page check refuses it for good.
                    s_Pose[0] = s_Pose[0];
                    s_Pose[0x1000] = s_Pose[0x1000];
                }
            });
        }
        SGameUpdateEvent s_Event {};
        const double s_End = Now() + 15e6;
        uint32_t s_Faults = 0;
        while (Now() < s_End && s_Faults < 20) {
            for (auto& s_Update : g_FrameUpdates) s_Update(s_Event);
            s_Faults = g_Mod->m_SkeletonFrame.m_FailCounts[static_cast<size_t>(BoneFail::Fault)];
        }
        s_Stop = true;
        for (auto& s_Flipper : s_Flippers) s_Flipper.join();
        const auto& s_Counts = g_Mod->m_SkeletonFrame.m_FailCounts;
        printf("faults caught inside bone reads: %u (%u unreadable, %u torn)\n", s_Faults,
            s_Counts[static_cast<size_t>(BoneFail::Unreadable)], s_Counts[static_cast<size_t>(BoneFail::Torn)]);
        fflush(stdout);
        return s_Faults > 0 ? 0 : 4;
    }

    // One analog read of an action through the hook, caches warm: what the detour adds is this minus "mod idle".
    void MeasureAnalog(const char* p_Name) {
        static const char* c_Names[] = { "eIAKBMLookHorizontal", "eIAKBMLookVertical", "eIAKBMMoveLeft", "eIAKBMZoomIn",
            "eIAPadLeftX", "eIAPadLeftY", "eIAPadRightX", "eIAPadRightY", "eIAGuiPadLeftX", "eIAKBMScrollInventory" };
        std::vector<ZInputAction> s_Actions;
        for (const char* s_Text : c_Names) s_Actions.emplace_back(s_Text);
        double s_Best = 1e9;
        for (int r = 0; r < 30; ++r) {
            const double s_Start = Now();
            for (int i = 0; i < 2000; ++i)
                for (auto& s_Action : s_Actions) Hooks::ZInputAction_Analog->Call(&s_Action, 0);
            s_Best = std::min(s_Best, (Now() - s_Start) * 1000.0 / (2000 * s_Actions.size()));
        }
        printf("  analog read, %-20s %6.1f ns per call\n", p_Name, s_Best);
    }
}

IModSDK* SDK() { return g_Sdk.Get(); }

// Names the functions on the stack when the mod touches something the stand-ins don't provide.
LONG WINAPI PrintCrash(EXCEPTION_POINTERS* p_Info) {
    HANDLE s_Process = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    SymInitialize(s_Process, nullptr, TRUE);
    printf("crash %08lx, address %llx\n", p_Info->ExceptionRecord->ExceptionCode,
        static_cast<unsigned long long>(p_Info->ExceptionRecord->ExceptionInformation[1]));
    CONTEXT s_Context = *p_Info->ContextRecord;
    STACKFRAME64 s_Frame {};
    s_Frame.AddrPC = { s_Context.Rip, 0, AddrModeFlat };
    s_Frame.AddrFrame = { s_Context.Rbp, 0, AddrModeFlat };
    s_Frame.AddrStack = { s_Context.Rsp, 0, AddrModeFlat };
    for (int i = 0; i < 12 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, s_Process, GetCurrentThread(), &s_Frame, &s_Context,
        nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr); ++i) {
        alignas(SYMBOL_INFO) char s_Buffer[sizeof(SYMBOL_INFO) + 256] = {};
        auto* s_Symbol = reinterpret_cast<SYMBOL_INFO*>(s_Buffer);
        s_Symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        s_Symbol->MaxNameLen = 255;
        IMAGEHLP_LINE64 s_Line { sizeof(s_Line) };
        DWORD64 s_Offset = 0;
        DWORD s_Column = 0;
        SymFromAddr(s_Process, s_Frame.AddrPC.Offset, &s_Offset, s_Symbol);
        SymGetLineFromAddr64(s_Process, s_Frame.AddrPC.Offset, &s_Column, &s_Line);
        printf("  %s (%s:%lu)\n", s_Symbol->Name, s_Line.FileName ? s_Line.FileName : "?", s_Line.LineNumber);
    }
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}

// The build check reads the exe's timestamp: makes this process look like 3.300.1.0.
void FakeGameBuild() {
    auto* s_Base = reinterpret_cast<uint8_t*>(GetModuleHandleA(nullptr));
    auto* s_Timestamp = reinterpret_cast<uint32_t*>(s_Base + *reinterpret_cast<int32_t*>(s_Base + 0x3C) + 8);
    DWORD s_Old;
    VirtualProtect(s_Timestamp, 4, PAGE_READWRITE, &s_Old);
    *s_Timestamp = 0x6B128685;
    VirtualProtect(s_Timestamp, 4, s_Old, &s_Old);
}

// p_BeforeStart runs once the DLL is loaded, before any of the mod's own start code.
bool StartMod(const char* p_Path, void (*p_BeforeStart)(HMODULE) = nullptr) {
    HMODULE s_Mod = LoadLibraryA(p_Path);
    if (!s_Mod) { printf("mod not loaded: %lu\n", GetLastError()); return false; }
    if (p_BeforeStart) p_BeforeStart(s_Mod);
    auto* s_Plugin = reinterpret_cast<GetPluginInterface_t>(GetProcAddress(s_Mod, "GetPluginInterface"))();
    g_Mod = static_cast<AimAssist*>(s_Plugin);
    s_Plugin->Init();
    s_Plugin->OnEngineInitialized();
    if (!g_Mod->m_Bones.IsRightBuild() || g_Mod->m_EspMaxDistance != 60.f) { printf("wrong header for this DLL\n"); return false; }
    return true;
}

// bench.exe <AimAssist.dll> [npcs] [frames] [timing | faults]
extern "C" __declspec(dllexport) int RunBench(int argc, char** argv) {
    const int s_Count = argc > 2 ? std::atoi(argv[2]) : 300;
    const int s_Frames = argc > 3 ? std::atoi(argv[3]) : 1000;
    g_Timing = argc > 4 && std::strcmp(argv[4], "timing") == 0;
    g_Faults = argc > 4 && std::strcmp(argv[4], "faults") == 0;
    SetUnhandledExceptionFilter(&PrintCrash);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    FakeGameBuild();
    SetUpInterfaces();
    MakeWorld(s_Count);
    PlaceCamera();

    if (!StartMod(argv[1])) return 1;

    if (g_Faults) {
        g_Mod->m_EspEnabled = true;
        g_Mod->m_SkeletonEnabled = true;
        g_Mod->m_SkeletonReads = 32;
        TerminateProcess(GetCurrentProcess(), CheckFaultsAreCaught());
    }

    printf("\n%d NPCs in 100 m, %d frames each\n", s_Count, s_Frames);
    MeasureAnalog("all off");
    Measure("all off", s_Frames);
    g_Mod->m_EspEnabled = true;
    Measure("boxes 60 m", s_Frames);
    g_Mod->m_Ui.m_Tracers = true;
    Measure("+ tracers", s_Frames);
    g_Mod->m_SkeletonEnabled = true;
    Measure("+ skeletons 40 m", s_Frames);
    g_Mod->m_EspMaxDistance = 200.f;
    g_Mod->m_SkeletonRange = 100.f;
    g_Mod->m_SkeletonThickness = 4;
    Measure("ESP 200 m, skeletons 100 m, 4 px", s_Frames);
    g_Mod->m_EspMaxDistance = 60.f;
    g_Mod->m_SkeletonRange = 40.f;
    g_Mod->m_SkeletonThickness = 1;

    // Tick the aimbot, move the mouse sideways, then hold right mouse on the NPC nearest the crosshair.
    g_Mod->m_AimbotEnabled = true;
    g_MouseX = 5.f;
    for (int i = 0; i < 60; ++i) RunFrame(nullptr, nullptr);
    g_MouseX = 0.f;
    MeasureAnalog("aimbot ticked");
    g_Yaw = g_Pitch = 0.f;
    Measure("+ aimbot ticked", s_Frames);
    g_AimHeld = true;
    for (int i = 0; i < 200; ++i) RunFrame(nullptr, nullptr);
    Measure("+ aimbot tracking", s_Frames);
    const auto& s_Status = g_Mod->m_Aimbot.m_Status;
    printf("  aimbot: phase %d (%s %s), error %.3f %.3f deg, bone reads %d\n", static_cast<int>(s_Status.m_Phase),
        s_Status.m_Message, s_Status.m_Detail, s_Status.m_Result.m_ErrorYaw, s_Status.m_Result.m_ErrorPitch,
        s_Status.m_Result.m_BoneReadsLastFrame);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), s_Status.m_Phase == AimbotPhase::Tracking ? 0 : 2);
    return 0;
}
