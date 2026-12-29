#include "Spin.h"

#include <Windows.h>
#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <numbers>

#include <Globals.h>
#include <IModSDK.h>
#include <Logging.h>

#include <Glacier/SGameUpdateEvent.h>
#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZModule.h>
#include <Glacier/ZScene.h>

#include "Perf.h"
#include "SpinPose.h"

namespace Spin {
    namespace {
        // Raw offsets for HITMAN3.exe 3.300.1.0 (docs/specs/spin.md, docs/specs/spin-part-c.md). The spin probe's log
        // from 2026-12-21 shows them holding for 47.
        constexpr uintptr_t c_JobEntity = 0x00;       // SSkinningJobData: ZLinkedEntity*
        constexpr uintptr_t c_PoseTransforms = 0x08;  // count + 1 transforms, then the tail
        constexpr uintptr_t c_PoseCount = 0x10;       // uint32
        constexpr uintptr_t c_PoseHasTail = 0x18;     // uint8
        constexpr size_t c_PoseHeaderBytes = 0x20;    // the game reads nothing of the header past +0x18 (0xe72ee0)
        constexpr uintptr_t c_RigParentBegin = 0x78;  // int32 per bone
        constexpr uintptr_t c_RigParentEnd = 0x80;
        constexpr uintptr_t c_RigBoneMap = 0x128;     // global bone ID -> rig index, as in BoneRead.cpp
        constexpr uintptr_t c_RigVtableRva = 0x1F12268; // ZAnimationBoneData, the type that has that map
        constexpr uintptr_t c_PlayerLinked = 0xC0;    // ZHitman5: its ZLinkedEntity*, inside the SDK's PAD

        // Both checked offline: one match each in .text of the 3.300.1.0 exe (docs/reviews/spin-probe-impl.md).
        constexpr uint8_t c_OuterPattern[] = {
            0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x70, 0x48,
            0x8B, 0xF1, 0x48, 0x8B, 0x09, 0x48, 0x8B, 0x01, 0xFF, 0x90, 0x58, 0x03
        };
        constexpr uint8_t c_InnerPattern[] = {
            0x48, 0x8B, 0xC4, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C,
            0x8B, 0x94, 0x24, 0xB0, 0x00, 0x00, 0x00, 0x4D, 0x8B, 0xD9, 0x45, 0x8B
        };
        constexpr uintptr_t c_OuterRva = 0x11CF7D0;
        constexpr uintptr_t c_InnerRva = 0xE72EE0;

        // ZLinkedEntity::BuildSkinningMatricesJob(SSkinningJobData*). Returns whatever rax holds, passed through.
        using OuterFn = uint64_t (*)(void*);
        // BuildSkinningMatrices: seven slots. The callers write slots 5 (pPose, [rsp+0x20]) and 7 (pTransformBlock,
        // [rsp+0x30]) and never slot 6; the callee reads [rsp+0xb0] and [rsp+0xc0] after an 0x88-byte prologue, i.e.
        // slots 5 and 7. All seven are forwarded as they came.
        using InnerFn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

        // Written under g_HookMutex before the hooks are first enabled; MH_ApplyQueued's thread freeze orders them.
        OuterFn g_OrigOuter = nullptr;
        InnerFn g_OrigInner = nullptr;
        void* g_OuterTarget = nullptr;
        void* g_InnerTarget = nullptr;

        // The player's linked entity, written on the game thread, compared on the render side, never dereferenced.
        std::atomic<uintptr_t> g_TargetEntity { 0 };
        std::atomic<uint32_t> g_InFlight { 0 }; // 47 jobs inside the outer detour right now

        // This frame's and last frame's angle in radians, always published together.
        struct Angles {
            float m_Current;
            float m_Previous;
        };

        static_assert(sizeof(Angles) == sizeof(uint64_t));
        std::atomic<uint64_t> g_Angles { 0 };

        std::atomic<float> g_SpeedDeg { c_DefaultSpeed };
        std::atomic<float> g_LookDownDeg { c_DefaultLookDown };

        // The two boxes. The hooks are on while either is ticked.
        std::atomic<bool> g_SpinTicked { false };
        std::atomic<bool> g_LookDownTicked { false };

        // Why 47's latest pose was passed through unturned, for the text under the checkbox.
        enum class PoseResult : uint32_t {
            None, // no pose of 47's seen since the tick
            Turned,
            NoPose,
            BadBoneCount,
            BadParentTable,
            NotOneRoot,
            Fault,
        };

        std::atomic<PoseResult> g_PoseResult { PoseResult::None };
        std::atomic<PitchResult> g_PitchResult { PitchResult::None };

        // Trivially initialised, so no dynamic TLS init on the hot path.
        thread_local bool t_InPlayerJob = false;
        thread_local uint32_t t_CallIndex = 0;
        thread_local Angles t_Angles;
        thread_local bool t_LookDown = false;
        thread_local float t_LookDownRadians = 0.f;
        alignas(16) thread_local uint8_t t_Header[c_PoseHeaderBytes];
        alignas(16) thread_local uint8_t t_Pose[PoseBytes(c_MaxBones, true)];

        struct JobScope {
            JobScope() {
                g_InFlight.fetch_add(1, std::memory_order_acquire);
                // Read once, so both calls of a job use one frame's pair, and one look-down angle.
                t_Angles = std::bit_cast<Angles>(g_Angles.load(std::memory_order_relaxed));
                t_LookDown = g_LookDownTicked.load(std::memory_order_relaxed);
                t_LookDownRadians =
                    g_LookDownDeg.load(std::memory_order_relaxed) * (std::numbers::pi_v<float> / 180.f);
                t_CallIndex = 0;
                t_InPlayerJob = true;
            }

            ~JobScope() {
                t_InPlayerJob = false;
                g_InFlight.fetch_sub(1, std::memory_order_release);
            }

            JobScope(const JobScope&) = delete;
            JobScope& operator=(const JobScope&) = delete;
        };

        template <class T>
        T ReadAt(uintptr_t p_Address) {
            return *reinterpret_cast<const T*>(p_Address);
        }

        uintptr_t g_Base = 0;

        // Bends the head in this thread's t_Pose, a checked copy of 47's pose that isn't turned yet. Its own __try, so a
        // bad bone map costs the look-down and not the spin. The bones are looked up every time: the rig can change with
        // a disguise.
        PitchResult BendCopiedPose(uintptr_t p_Rig, const int32_t* p_Parents, uint32_t p_Count) {
            __try {
                if (ReadAt<uintptr_t>(p_Rig) != g_Base + c_RigVtableRva) {
                    return PitchResult::NoMap;
                }

                PitchBones s_Bones;
                const PitchResult s_Found =
                    FindPitchBones(reinterpret_cast<const void*>(p_Rig + c_RigBoneMap), p_Parents, p_Count, s_Bones);

                if (s_Found != PitchResult::Bent) {
                    return s_Found;
                }

                auto* s_Pose = reinterpret_cast<float*>(t_Pose);
                float s_Axis[3];

                return LeftAxis(s_Pose, p_Parents, p_Count, s_Bones.m_LeftThigh, s_Bones.m_RightThigh, s_Axis) &&
                    BendHead(s_Pose, p_Parents, p_Count, s_Bones.m_Neck, s_Bones.m_Head, s_Axis, t_LookDownRadians)
                    ? PitchResult::Bent : PitchResult::BadPose;
            }
            __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                         : EXCEPTION_CONTINUE_SEARCH) {
                return PitchResult::Fault;
            }
        }

        // Fills this thread's t_Header and t_Pose with a turned copy of 47's pose. Only reads game memory, and nothing
        // is used unless every check passes. The header is copied as raw bytes, never as an SDK object.
        PoseResult CopyTurnedPose(uintptr_t p_Pose, uintptr_t p_Rig, uint32_t p_BoneCount, HalfYaw p_Yaw) {
            __try {
                if (p_Pose == 0 || p_Rig == 0) {
                    return PoseResult::NoPose;
                }

                const auto s_Transforms = ReadAt<uintptr_t>(p_Pose + c_PoseTransforms);
                const auto s_Count = ReadAt<uint32_t>(p_Pose + c_PoseCount);
                const bool s_HasTail = ReadAt<uint8_t>(p_Pose + c_PoseHasTail) != 0;

                if (s_Transforms == 0) {
                    return PoseResult::NoPose;
                }

                if (s_Count == 0 || s_Count > c_MaxBones || s_Count != p_BoneCount) {
                    return PoseResult::BadBoneCount;
                }

                // At least one entry per bone; whether the table is exactly that long isn't known, and only the first
                // s_Count are read.
                const auto s_ParentBegin = ReadAt<uintptr_t>(p_Rig + c_RigParentBegin);
                const auto s_ParentEnd = ReadAt<uintptr_t>(p_Rig + c_RigParentEnd);

                if (s_ParentBegin == 0 || s_ParentEnd < s_ParentBegin ||
                    (s_ParentEnd - s_ParentBegin) / sizeof(int32_t) < s_Count) {
                    return PoseResult::BadParentTable;
                }

                const auto* s_Parents = reinterpret_cast<const int32_t*>(s_ParentBegin);

                if (!HasSingleRoot(s_Parents, s_Count)) {
                    return PoseResult::NotOneRoot;
                }

                std::memcpy(t_Header, reinterpret_cast<const void*>(p_Pose), sizeof(t_Header));
                std::memcpy(t_Pose, reinterpret_cast<const void*>(s_Transforms), PoseBytes(s_Count, s_HasTail));

                uint8_t* s_Copy = t_Pose;
                std::memcpy(t_Header + c_PoseTransforms, &s_Copy, sizeof(s_Copy));

                // Before the yaw, or the head would tip sideways as he spins.
                if (t_LookDown) {
                    g_PitchResult.store(BendCopiedPose(p_Rig, s_Parents, s_Count), std::memory_order_relaxed);
                }

                TurnPose(reinterpret_cast<float*>(t_Pose), s_Parents, s_Count, p_Yaw);
                return PoseResult::Turned;
            }
            __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                         : EXCEPTION_CONTINUE_SEARCH) {
                return PoseResult::Fault;
            }
        }

        // 47's job only. Kept out of OuterDetour so the other entities' path has no frame to unwind and ends in a
        // tail jump to the original.
        __declspec(noinline) uint64_t RunPlayerJob(void* p_Job) {
            JobScope s_Scope;
            return g_OrigOuter(p_Job);
        }

        // Every skinned entity, every frame. Not 47's: straight to the original.
        uint64_t OuterDetour(void* p_Job) {
            Perf::Add(Perf::Event::SkinnedEntity);
            const uintptr_t s_Target = g_TargetEntity.load(std::memory_order_acquire);

            if (p_Job != nullptr && s_Target != 0 &&
                *reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(p_Job) + c_JobEntity) == s_Target) {
                return RunPlayerJob(p_Job);
            }

            return g_OrigOuter(p_Job);
        }

        // 47's job only. The pose to hand to the original: this thread's turned copy, or the game's own. Call 0 is the
        // current pose, call 1 the previous one (motion blur; never seen in the probe's log).
        __declspec(noinline) uint64_t PickPose(uint64_t p_Pose, uint64_t p_Rig, uint64_t p_BoneCount) {
            const Perf::Scope s_Timer(Perf::Step::SpinPose);
            const float s_Angle = t_CallIndex++ == 0 ? t_Angles.m_Current : t_Angles.m_Previous;
            const PoseResult s_Result =
                CopyTurnedPose(p_Pose, p_Rig, static_cast<uint32_t>(p_BoneCount), MakeHalfYaw(s_Angle));

            g_PoseResult.store(s_Result, std::memory_order_relaxed);
            return s_Result == PoseResult::Turned ? reinterpret_cast<uint64_t>(&t_Header[0]) : p_Pose;
        }

        // Called only from the outer function (0x11cf827 and 0x11cf99f), so for every skinned entity, every frame. No
        // allocation, lock or log call on any path.
        uint64_t InnerDetour(
            uint64_t p_A1, uint64_t p_A2, uint64_t p_A3, uint64_t p_A4, uint64_t p_A5, uint64_t p_A6, uint64_t p_A7
        ) {
            if (!t_InPlayerJob) {
                return g_OrigInner(p_A1, p_A2, p_A3, p_A4, p_A5, p_A6, p_A7);
            }

            return g_OrigInner(p_A1, p_A2, p_A3, p_A4, PickPose(p_A5, p_A4, p_A3), p_A6, p_A7);
        }

        enum class Status : uint8_t {
            NotStarted,
            WrongBuild,
            Off,
            On,
            PatternMissing,
            PatternAmbiguous,
            HookFailed,
        };

        // MinHook calls and the hook state below happen only under this mutex, from CreateHooksEarly, the UI's tick
        // handler and Stop. The detours never take it.
        std::mutex g_HookMutex;
        bool g_RightBuild = false;
        bool g_Created = false;
        bool g_Stopped = true;
        std::atomic<Status> g_Status { Status::NotStarted };
        std::atomic<bool> g_Enabled { false }; // the hooks are on

        // Number of exact matches of p_Pattern in the main module's .text; p_First gets the first.
        size_t CountMatches(const uint8_t* p_Pattern, size_t p_Size, uintptr_t& p_First) {
            const auto* s_Dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_Base);
            const auto* s_Nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_Base + s_Dos->e_lfanew);
            const IMAGE_SECTION_HEADER* s_Section = IMAGE_FIRST_SECTION(s_Nt);
            size_t s_Count = 0;
            p_First = 0;

            for (WORD i = 0; i < s_Nt->FileHeader.NumberOfSections; ++i, ++s_Section) {
                if (std::memcmp(s_Section->Name, ".text", 6) != 0 || s_Section->Misc.VirtualSize < p_Size) {
                    continue;
                }

                const auto* s_Begin = reinterpret_cast<const uint8_t*>(g_Base + s_Section->VirtualAddress);
                const size_t s_Last = s_Section->Misc.VirtualSize - p_Size;

                for (size_t s_At = 0; s_At <= s_Last; ++s_At) {
                    if (s_Begin[s_At] == p_Pattern[0] && std::memcmp(s_Begin + s_At, p_Pattern, p_Size) == 0) {
                        if (s_Count++ == 0) {
                            p_First = reinterpret_cast<uintptr_t>(s_Begin + s_At);
                        }
                    }
                }
            }

            return s_Count;
        }

        // After MH_ERROR_MEMORY_ALLOC: is there free memory left where MinHook looks for it? It tries every 64K-aligned
        // address within 1 GB of the target (buffer.c, MinHook 1.3.4). p_Error is the last error its call left behind: 0
        // means no allocation was even tried.
        void LogMemoryNear(uintptr_t p_Target, DWORD p_Error) {
            constexpr uintptr_t c_Range = 0x40000000;
            constexpr uintptr_t c_BlockSize = 0x1000;

            SYSTEM_INFO s_System;
            GetSystemInfo(&s_System);

            const uintptr_t s_Step = s_System.dwAllocationGranularity;
            const uintptr_t s_Lowest = std::max(
                reinterpret_cast<uintptr_t>(s_System.lpMinimumApplicationAddress),
                p_Target > c_Range ? p_Target - c_Range : 0
            );
            const uintptr_t s_Highest = std::min(
                reinterpret_cast<uintptr_t>(s_System.lpMaximumApplicationAddress), p_Target + c_Range
            ) - (c_BlockSize - 1);

            size_t s_Regions = 0;
            size_t s_Addresses = 0;
            MEMORY_BASIC_INFORMATION s_Info;

            for (uintptr_t s_At = s_Lowest;
                 s_At <= s_Highest && VirtualQuery(reinterpret_cast<const void*>(s_At), &s_Info, sizeof(s_Info)) != 0;) {
                const uintptr_t s_Next = reinterpret_cast<uintptr_t>(s_Info.BaseAddress) + s_Info.RegionSize;
                const uintptr_t s_First = (s_At + s_Step - 1) / s_Step * s_Step;
                const uintptr_t s_End = std::min(s_Next, s_Highest + 1);

                if (s_Info.State == MEM_FREE && s_First < s_End) {
                    ++s_Regions;
                    s_Addresses += (s_End - 1 - s_First) / s_Step + 1;
                }

                s_At = s_Next;
            }

            Logger::Error(
                "[Spin] within 1 GB of 0x{:X}: {} usable free region(s), {} usable address(es), last error {}", p_Target,
                s_Regions, s_Addresses, p_Error
            );
        }

        // Under g_HookMutex. Creates one hook, disabled, or logs why not.
        bool CreateHook(const char* p_Name, uintptr_t p_Target, void* p_Detour, void** p_Original) {
            SetLastError(0);
            const MH_STATUS s_Result = MH_CreateHook(reinterpret_cast<void*>(p_Target), p_Detour, p_Original);
            const DWORD s_Error = GetLastError();

            if (s_Result == MH_OK) {
                return true;
            }

            Logger::Error("[Spin] MH_CreateHook ({}) failed: {}", p_Name, MH_StatusToString(s_Result));

            if (s_Result == MH_ERROR_MEMORY_ALLOC) {
                LogMemoryNear(p_Target, s_Error);
            }

            return false;
        }

        // Under g_HookMutex. Finds both targets, creates both hooks (disabled) and pins this DLL, or creates nothing.
        // Returns Off when they exist, else what went wrong.
        Status CreateHooks() {
            const auto s_SetupStart = std::chrono::steady_clock::now();
            uintptr_t s_Outer = 0;
            uintptr_t s_Inner = 0;
            const size_t s_OuterCount = CountMatches(c_OuterPattern, sizeof(c_OuterPattern), s_Outer);
            const size_t s_InnerCount = CountMatches(c_InnerPattern, sizeof(c_InnerPattern), s_Inner);

            Logger::Info(
                "[Spin] pattern BuildSkinningMatricesJob: {} match(es), first at RVA 0x{:X} (expected 0x{:X})",
                s_OuterCount, s_Outer ? s_Outer - g_Base : 0, c_OuterRva
            );
            Logger::Info(
                "[Spin] pattern BuildSkinningMatrices: {} match(es), first at RVA 0x{:X} (expected 0x{:X})",
                s_InnerCount, s_Inner ? s_Inner - g_Base : 0, c_InnerRva
            );

            if (s_OuterCount == 0 || s_InnerCount == 0) {
                Logger::Error("[Spin] a pattern was not found; no hook installed");
                return Status::PatternMissing;
            }

            if (s_OuterCount != 1 || s_InnerCount != 1) {
                Logger::Error("[Spin] a pattern matched more than once; no hook installed");
                return Status::PatternAmbiguous;
            }

            // MinHook is linked statically into this DLL (vcpkg triplet x64-windows-zhm), so this is our own copy:
            // MH_OK here, but "already initialised" is fine too. It is never uninitialised.
            const MH_STATUS s_Init = MH_Initialize();

            if (s_Init != MH_OK && s_Init != MH_ERROR_ALREADY_INITIALIZED) {
                Logger::Error("[Spin] MH_Initialize failed: {}", MH_StatusToString(s_Init));
                return Status::HookFailed;
            }

            // Pin first: once a detour has run, a thread may be inside this DLL's code at any time, so FreeLibrary
            // must never unmap it. With the pin, unloading AimAssist leaves this DLL mapped and the hooks disabled.
            HMODULE s_Self = nullptr;

            if (!GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&g_TargetEntity), &s_Self
            )) {
                Logger::Error("[Spin] could not pin AimAssist.dll ({}); no hook installed", GetLastError());
                return Status::HookFailed;
            }

            void* s_OrigOuter = nullptr;
            void* s_OrigInner = nullptr;

            if (!CreateHook("outer", s_Outer, reinterpret_cast<void*>(&OuterDetour), &s_OrigOuter)) {
                return Status::HookFailed;
            }

            // Both or neither, so the next try starts clean. The outer hook was never enabled: nothing runs in it.
            if (!CreateHook("inner", s_Inner, reinterpret_cast<void*>(&InnerDetour), &s_OrigInner)) {
                MH_RemoveHook(reinterpret_cast<void*>(s_Outer));
                return Status::HookFailed;
            }

            g_OrigOuter = reinterpret_cast<OuterFn>(s_OrigOuter);
            g_OrigInner = reinterpret_cast<InnerFn>(s_OrigInner);
            g_OuterTarget = reinterpret_cast<void*>(s_Outer);
            g_InnerTarget = reinterpret_cast<void*>(s_Inner);
            g_Created = true;
            Logger::Info(
                "[Spin] hooks created (disabled) in {:.1f} ms, AimAssist.dll pinned",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s_SetupStart).count()
            );
            return Status::Off;
        }

        // Under g_HookMutex. Both hooks flip in one MH_ApplyQueued (one thread freeze).
        bool ApplyHooks(bool p_Enable) {
            const auto s_Queue = p_Enable ? MH_QueueEnableHook : MH_QueueDisableHook;
            MH_STATUS s_Result = s_Queue(g_OuterTarget);

            if (s_Result == MH_OK) {
                s_Result = s_Queue(g_InnerTarget);
            }

            if (s_Result == MH_OK) {
                s_Result = MH_ApplyQueued();
            }

            if (s_Result != MH_OK) {
                Logger::Error(
                    "[Spin] {} hooks failed: {}", p_Enable ? "enabling" : "disabling", MH_StatusToString(s_Result)
                );
                return false;
            }

            return true;
        }

        // Under g_HookMutex. Switches the hooks on or off. Creates them first if CreateHooksEarly couldn't.
        void SetEnabled(bool p_Enable) {
            if (p_Enable) {
                g_PoseResult.store(PoseResult::None);
            }

            if (p_Enable && !g_Created) {
                const Status s_Result = CreateHooks();

                if (s_Result != Status::Off) {
                    g_Status.store(s_Result);
                    return;
                }
            }

            if (!g_Created) {
                return;
            }

            if (!ApplyHooks(p_Enable)) {
                // Leave both hooks as MinHook reports them: try to disable on any failure.
                if (p_Enable) {
                    ApplyHooks(false);
                }

                g_Status.store(Status::HookFailed);
                g_Enabled.store(false);
                return;
            }

            g_Enabled.store(p_Enable);
            g_Status.store(p_Enable ? Status::On : Status::Off);

            if (!p_Enable) {
                g_TargetEntity.store(0);
            }

            Logger::Info("[Spin] hooks {}", p_Enable ? "enabled" : "disabled");
        }

        // UI tick handler, for either box. The hooks are switched only when the first box goes on or the last one off.
        void SetTicked(std::atomic<bool>& p_Box, bool p_Ticked) {
            std::scoped_lock s_Lock(g_HookMutex);

            if (g_Stopped || !g_RightBuild || p_Ticked == p_Box.load()) {
                return;
            }

            if (&p_Box == &g_LookDownTicked) {
                g_PitchResult.store(PitchResult::None);
            }

            p_Box.store(p_Ticked);
            const bool s_Wanted = g_SpinTicked.load() || g_LookDownTicked.load();

            if (s_Wanted != g_Enabled.load()) {
                SetEnabled(s_Wanted);
            }

            if (!g_Enabled.load()) {
                g_SpinTicked.store(false);
                g_LookDownTicked.store(false);
            }
        }

        // Game thread. 47's linked entity while a scene plays, else 0. The player is looked up only then, so nothing is
        // queried mid-load.
        uintptr_t FindPlayerEntity() {
            if (!Globals::Hitman5Module || !Globals::Hitman5Module->m_pEntitySceneContext ||
                Globals::Hitman5Module->m_pEntitySceneContext->m_LoadingStage !=
                    ESceneLoadingStage::eLoading_ScenePlaying) {
                return 0;
            }

            const TEntityRef<ZHitman5> s_Player = SDK()->GetLocalPlayer();

            return s_Player ? ReadAt<uintptr_t>(reinterpret_cast<uintptr_t>(s_Player.m_pInterfaceRef) + c_PlayerLinked)
                            : 0;
        }

        const char* PoseReason(PoseResult p_Result) {
            switch (p_Result) {
                case PoseResult::None:
                case PoseResult::Turned:
                    return "";
                case PoseResult::NoPose:
                    return "no pose";
                case PoseResult::BadBoneCount:
                    return "unexpected bone count";
                case PoseResult::BadParentTable:
                    return "unexpected bone table";
                case PoseResult::NotOneRoot:
                    return "unexpected skeleton root";
                case PoseResult::Fault:
                    return "the pose couldn't be read";
            }

            return "";
        }

        const char* PitchReason(PitchResult p_Result) {
            switch (p_Result) {
                case PitchResult::None:
                case PitchResult::Bent:
                    return "";
                case PitchResult::NoMap:
                    return "no bone map";
                case PitchResult::NoBone:
                    return "neck, head or hips not found";
                case PitchResult::BadChain:
                    return "unexpected neck and head";
                case PitchResult::BadPose:
                    return "can't tell which way he faces";
                case PitchResult::Fault:
                    return "the bone map couldn't be read";
            }

            return "";
        }

        // A MinHook failure may pass, so the next tick tries again. The rest won't change while the game runs.
        bool CanTick(Status p_Status) {
            return p_Status == Status::Off || p_Status == Status::On || p_Status == Status::HookFailed;
        }

        // Why neither box works, "" when they do.
        const char* UnavailableText(Status p_Status) {
            switch (p_Status) {
                case Status::NotStarted:
                    return "not started yet (engine not initialised)";
                case Status::WrongBuild:
                    return "unavailable: made for HITMAN 3 3.300.1.0 only";
                case Status::Off:
                case Status::On:
                    return "";
                case Status::PatternMissing:
                    return "unavailable: a skinning function was not found (see the log)";
                case Status::PatternAmbiguous:
                    return "unavailable: a skinning pattern matched more than once (see the log)";
                case Status::HookFailed:
                    return "MinHook failed, tick to try again (see the log)";
            }

            return "";
        }

        // Render thread. One box, with why it can't be used or isn't working beside it. Returns whether it's ticked. The
        // boxes are not saved: off on every launch.
        bool DrawBox(
            const char* p_Label, const char* p_Tooltip, std::atomic<bool>& p_Box, const char* p_Doing, const char* p_Reason
        ) {
            const Status s_Status = g_Status.load();
            const char* s_Unavailable = UnavailableText(s_Status);
            bool s_Ticked = p_Box.load();

            ImGui::BeginDisabled(!CanTick(s_Status));

            if (ImGui::Checkbox(p_Label, &s_Ticked)) {
                SetTicked(p_Box, s_Ticked);
            }

            ImGui::SetItemTooltip("%s", p_Tooltip);
            ImGui::EndDisabled();

            if (*s_Unavailable) {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", s_Unavailable);
            }
            else if (p_Box.load() && g_PoseResult.load(std::memory_order_relaxed) == PoseResult::None) {
                ImGui::SameLine();
                ImGui::TextDisabled("on, waiting for 47 to be drawn");
            }
            else if (p_Box.load() && *p_Reason) {
                ImGui::SameLine();
                ImGui::TextDisabled("on, but not %s: %s", p_Doing, p_Reason);
            }

            return p_Box.load();
        }

        class FrameHook {
        public:
            void OnFrameUpdate(const SGameUpdateEvent& p_Event);

        private:
            uintptr_t m_LastEntity = 0;
            float m_Angle = 0.f; // radians, 0 to 2 pi
        };

        FrameHook g_FrameHook;

        // Game thread, every frame (eUpdateAlways, so the entity is dropped in menus and while loading too).
        void FrameHook::OnFrameUpdate(const SGameUpdateEvent& p_Event) {
            const Perf::Scope s_Timer(Perf::Step::SpinFrame);
            const uintptr_t s_Entity = g_Enabled.load(std::memory_order_relaxed) ? FindPlayerEntity() : 0;

            if (s_Entity == 0) {
                g_TargetEntity.store(0);
                m_LastEntity = 0;
                return;
            }

            // Look down alone: no yaw, and a later spin starts as on a new entity.
            if (!g_SpinTicked.load(std::memory_order_relaxed)) {
                m_LastEntity = 0;
                g_Angles.store(std::bit_cast<uint64_t>(Angles { 0.f, 0.f }), std::memory_order_relaxed);
                g_TargetEntity.store(s_Entity);
                return;
            }

            constexpr float c_FullTurn = 2.f * std::numbers::pi_v<float>;
            const float s_Seconds = std::max(static_cast<float>(p_Event.m_GameTimeDelta.ToSeconds()), 0.f);
            const float s_Step = g_SpeedDeg.load(std::memory_order_relaxed) * (c_FullTurn / 360.f) * s_Seconds;
            const float s_Next = std::fmod(m_Angle + s_Step, c_FullTurn);
            // The first frame on this entity has no turned pose before it to blur from.
            const float s_Previous = s_Entity == m_LastEntity ? m_Angle : s_Next;

            m_Angle = s_Next;
            m_LastEntity = s_Entity;
            g_Angles.store(std::bit_cast<uint64_t>(Angles { s_Next, s_Previous }), std::memory_order_relaxed);
            // After the angles, so a job that sees the entity sees them too.
            g_TargetEntity.store(s_Entity);
        }
    }

    void SetSpeed(float p_DegreesPerSecond) {
        g_SpeedDeg.store(p_DegreesPerSecond, std::memory_order_relaxed);
    }

    void SetLookDownAngle(float p_Degrees) {
        g_LookDownDeg.store(p_Degrees, std::memory_order_relaxed);
    }

    void CreateHooksEarly(uintptr_t p_ModuleBase, bool p_RightBuild) {
        std::scoped_lock s_Lock(g_HookMutex);

        // Already created: the mod was unloaded and loaded again, and the pin kept this DLL and its hooks.
        if (!p_RightBuild || g_Created) {
            return;
        }

        g_Base = p_ModuleBase;

        if (CreateHooks() != Status::Off) {
            Logger::Error("[Spin] no hooks yet, ticking a box tries again");
        }
    }

    void Start(uintptr_t p_ModuleBase, bool p_RightBuild) {
        {
            std::scoped_lock s_Lock(g_HookMutex);

            g_Base = p_ModuleBase;
            g_RightBuild = p_RightBuild;
            g_Stopped = false;
            g_Status.store(p_RightBuild ? Status::Off : Status::WrongBuild);
        }

        // A reload after a pinned unload keeps these statics.
        g_FrameHook = FrameHook {};

        const ZMemberDelegate<FrameHook, void(const SGameUpdateEvent&)> s_Delegate(
            &g_FrameHook, &FrameHook::OnFrameUpdate
        );
        Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdateAlways);
    }

    void Stop() {
        const ZMemberDelegate<FrameHook, void(const SGameUpdateEvent&)> s_Delegate(
            &g_FrameHook, &FrameHook::OnFrameUpdate
        );
        Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdateAlways);

        {
            std::scoped_lock s_Lock(g_HookMutex);

            g_Stopped = true;

            if (g_Created && g_Enabled.load()) {
                ApplyHooks(false);
            }

            g_Enabled.store(false);
            g_SpinTicked.store(false);
            g_LookDownTicked.store(false);
            g_TargetEntity.store(0);
            g_Status.store(Status::NotStarted);
        }

        // The DLL is pinned once hooks exist, so this wait is for tidiness, not safety: up to a second for a 47 job
        // already inside the outer detour to leave it.
        for (int i = 0; i < 1000 && g_InFlight.load(std::memory_order_acquire) != 0; ++i) {
            Sleep(1);
        }

        Logger::Info("[Spin] stopped: hooks {}, {} job(s) still inside", g_Created ? "disabled" : "never created",
            g_InFlight.load());
    }

    BoxState ReadBox(Box p_Box) {
        const bool s_IsSpin = p_Box == Box::Spin;
        const Status s_Status = g_Status.load();
        const PoseResult s_Pose = g_PoseResult.load(std::memory_order_relaxed);
        const char* s_Unavailable = UnavailableText(s_Status);
        const char* s_Reason = PoseReason(s_Pose);

        if (!s_IsSpin && !*s_Reason) {
            s_Reason = PitchReason(g_PitchResult.load(std::memory_order_relaxed));
        }

        BoxState s_State;
        s_State.m_CanTick = CanTick(s_Status);
        s_State.m_IsTicked = (s_IsSpin ? g_SpinTicked : g_LookDownTicked).load();

        if (*s_Unavailable) {
            snprintf(s_State.m_Note, sizeof(s_State.m_Note), "%s", s_Unavailable);
        }
        else if (s_State.m_IsTicked && s_Pose == PoseResult::None) {
            snprintf(s_State.m_Note, sizeof(s_State.m_Note), "on, waiting for 47 to be drawn");
        }
        else if (s_State.m_IsTicked && *s_Reason) {
            snprintf(
                s_State.m_Note, sizeof(s_State.m_Note), "on, but not %s: %s", s_IsSpin ? "spinning" : "looking down", s_Reason
            );
        }

        return s_State;
    }

    void TickBox(Box p_Box, bool p_Ticked) {
        SetTicked(p_Box == Box::Spin ? g_SpinTicked : g_LookDownTicked, p_Ticked);
    }

    bool DrawCheckbox() {
        return DrawBox(
            "Spin", "47's body turns in place, only on screen.", g_SpinTicked, "spinning",
            PoseReason(g_PoseResult.load(std::memory_order_relaxed))
        );
    }

    bool DrawLookDownCheckbox() {
        const char* s_Pose = PoseReason(g_PoseResult.load(std::memory_order_relaxed));

        return DrawBox(
            "Look down", "47's head bends to the floor, only on screen.", g_LookDownTicked, "looking down",
            *s_Pose ? s_Pose : PitchReason(g_PitchResult.load(std::memory_order_relaxed))
        );
    }
}
