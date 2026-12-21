#include "SpinProbe.h"

#include <Windows.h>
#include <MinHook.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>

#include <Globals.h>
#include <IModSDK.h>
#include <Logging.h>

#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZModule.h>
#include <Glacier/ZScene.h>

namespace SpinProbe {
    namespace {
        // Raw offsets for HITMAN3.exe 3.300.1.0 from the static spin notes (docs/specs/spin-part-c.md Q5 and its
        // field table, docs/specs/spin-part-a.md). Unverified until the probe's log shows them.
        constexpr uintptr_t c_JobEntity = 0x00;       // SSkinningJobData: ZLinkedEntity*
        constexpr uintptr_t c_JobPrevEntry = 0x10;    // previous pool entry, null when there is none
        constexpr uintptr_t c_EntityCurrPose = 0x228; // ZAnimationBonePose*, current
        constexpr uintptr_t c_EntityPrevPose = 0x230; // ZAnimationBonePose*, previous
        constexpr uintptr_t c_PoseTransforms = 0x08;  // SQV* (32 bytes each: rotation xyzw, translation xyzw)
        constexpr uintptr_t c_PoseCount = 0x10;       // uint32
        constexpr uintptr_t c_PoseHasTail = 0x18;     // uint8
        constexpr uintptr_t c_BlockByte = 0x40;       // pTransformBlock (entity + 0x278) byte read at 0xe726df

        // Both checked offline: one match each in .text of the 3.300.1.0 exe (docs/reviews/spin-probe-impl.md).
        constexpr uint8_t c_OuterPattern[] = {
            0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x70, 0x48,
            0x8B, 0xF1, 0x48, 0x8B, 0x09, 0x48, 0x8B, 0x01, 0xFF, 0x90, 0x58, 0x03
        };
        constexpr uint8_t c_InnerPattern[] = {
            0x48, 0x8B, 0xC4, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C,
            0x8B, 0x94, 0x24, 0xB0, 0x00, 0x00, 0x00, 0x4D, 0x8B, 0xD9, 0x45, 0x8B
        };
        // Game thread reads (spin-part-c.md Q5 step 1, Q6): ZHitman5 + 0xC0 is a cached ZSpatialEntity* inside the SDK's
        // PAD; + 0xD0 is m_pGeomLinkedEntityInterface.m_pInterfaceRef. The pause flag is a byte in .data.
        constexpr uintptr_t c_PlayerLinked = 0xC0;
        constexpr uintptr_t c_PlayerGeomLinked = 0xD0;
        constexpr uintptr_t c_RvaPauseFlag = 0x31977D0;

        // Player -> bone data -> parent table, the chain BoneRead.cpp uses for NPCs (docs/specs/bone-head-index-research.md
        // sections 2 and 3). ZHitman5 is a ZHM5BaseCharacter like ZActor, so m_pMorphemeEntity's interface is at +0x90.
        constexpr uintptr_t c_RvaIMorphemeEntityVtable = 0x1F3EBB8;
        constexpr uintptr_t c_RvaMorphemeEntityVtable = 0x1F3EC80;
        constexpr uintptr_t c_RvaBoneDataVtable = 0x1F12268;
        constexpr uintptr_t c_PlayerMorphemeIface = 0x90;
        constexpr uintptr_t c_EntityIMorphemeOffset = 0x88;
        constexpr uintptr_t c_EntityBoneData = 0xE0;
        constexpr uintptr_t c_BoneDataParentBegin = 0x78; // BuildSkinningMatrices reads [r9 + 0x78] / [r9 + 0x80] too
        constexpr uintptr_t c_BoneDataParentEnd = 0x80;
        constexpr uintptr_t c_BoneDataCount = 0xB0;
        constexpr size_t c_MaxBones = 400;
        constexpr size_t c_MaxRootsListed = 8;

        constexpr size_t c_FirstRecordsLogged = 5;
        constexpr auto c_LogInterval = std::chrono::seconds(1);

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
        std::atomic<uint32_t> g_JobCount { 0 }; // 47 jobs seen by the outer detour
        std::atomic<uint32_t> g_InFlight { 0 }; // 47 jobs inside the outer detour right now
        std::atomic<uint32_t> g_Dropped { 0 };  // records lost to a full ring
        Ring<c_RingSize> g_Ring;

        // Trivially initialised, so no dynamic TLS init on the hot path. t_Entity non-zero: inside 47's job.
        thread_local uintptr_t t_Entity = 0;
        thread_local uintptr_t t_PrevEntry = 0;
        thread_local uint32_t t_JobSerial = 0;
        thread_local uint32_t t_CallIndex = 0;

        // Restores the thread's previous state (not just "off"), so a nested job could not clear an outer one.
        struct JobScope {
            uintptr_t m_Entity = t_Entity;
            uintptr_t m_PrevEntry = t_PrevEntry;
            uint32_t m_JobSerial = t_JobSerial;
            uint32_t m_CallIndex = t_CallIndex;

            JobScope(uintptr_t p_Entity, uintptr_t p_PrevEntry, uint32_t p_JobSerial) {
                t_Entity = p_Entity;
                t_PrevEntry = p_PrevEntry;
                t_JobSerial = p_JobSerial;
                t_CallIndex = 0;
            }

            ~JobScope() {
                t_Entity = m_Entity;
                t_PrevEntry = m_PrevEntry;
                t_JobSerial = m_JobSerial;
                t_CallIndex = m_CallIndex;
                g_InFlight.fetch_sub(1, std::memory_order_release);
            }

            JobScope(const JobScope&) = delete;
            JobScope& operator=(const JobScope&) = delete;
        };

        // Reads only what the game hands to BuildSkinningMatrices (pPose, its transforms, pTransformBlock) and two
        // pointer-sized fields of the entity the game handed to the job, compared and never followed. A fault is
        // recorded, not thrown; the game's own read of the same address would follow.
        void ReadForRecord(Record& p_Record, uintptr_t p_Pose, uintptr_t p_Block) {
            __try {
                if (t_PrevEntry != 0) {
                    p_Record.m_Flags |= c_FlagPrevEntry;
                }

                if (p_Pose == 0) {
                    p_Record.m_Flags |= c_FlagPoseNull;
                }
                else {
                    if (p_Pose == *reinterpret_cast<const uintptr_t*>(t_Entity + c_EntityCurrPose)) {
                        p_Record.m_Flags |= c_FlagPoseIsCurr;
                    }

                    if (p_Pose == *reinterpret_cast<const uintptr_t*>(t_Entity + c_EntityPrevPose)) {
                        p_Record.m_Flags |= c_FlagPoseIsPrev;
                    }

                    p_Record.m_PoseCount = *reinterpret_cast<const uint32_t*>(p_Pose + c_PoseCount);
                    p_Record.m_HasTail = *reinterpret_cast<const uint8_t*>(p_Pose + c_PoseHasTail);

                    const uintptr_t s_Transforms = *reinterpret_cast<const uintptr_t*>(p_Pose + c_PoseTransforms);

                    if (s_Transforms != 0 && p_Record.m_PoseCount > 0) {
                        std::memcpy(p_Record.m_Rot, reinterpret_cast<const void*>(s_Transforms), sizeof(p_Record.m_Rot));
                        std::memcpy(
                            p_Record.m_Pos, reinterpret_cast<const void*>(s_Transforms + sizeof(p_Record.m_Rot)),
                            sizeof(p_Record.m_Pos)
                        );
                        p_Record.m_Flags |= c_FlagBone0Read;
                    }

                    // The game loads slot 7 only past its own pose-null and count-0 early outs (0xe72eff, 0xe72f0c).
                    if (p_Record.m_PoseCount > 0) {
                        if (p_Block == 0) {
                            p_Record.m_Flags |= c_FlagBlockNull;
                        }
                        else {
                            p_Record.m_Block40 = *reinterpret_cast<const uint8_t*>(p_Block + c_BlockByte);
                        }
                    }
                }
            }
            __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                         : EXCEPTION_CONTINUE_SEARCH) {
                p_Record.m_Flags |= c_FlagFault;
            }
        }

        // 47's job only. No allocation, lock, log or file call: one record into the ring, or a dropped count.
        void Capture(uint64_t p_BoneCount, uint64_t p_Rig, uint64_t p_Pose, uint64_t p_Block) {
            Record s_Record {};
            s_Record.m_ThreadId = GetCurrentThreadId();
            s_Record.m_JobSerial = t_JobSerial;
            s_Record.m_CallIndex = t_CallIndex++;
            s_Record.m_BoneCount = static_cast<uint32_t>(p_BoneCount);
            s_Record.m_Rig = static_cast<uintptr_t>(p_Rig);

            ReadForRecord(s_Record, static_cast<uintptr_t>(p_Pose), static_cast<uintptr_t>(p_Block));

            if (!g_Ring.TryPush(s_Record)) {
                g_Dropped.fetch_add(1, std::memory_order_relaxed);
            }
        }

        // 47's job only. Kept out of OuterDetour so the other entities' path has no frame to unwind and ends in a
        // tail jump to the original.
        __declspec(noinline) uint64_t RunPlayerJob(void* p_Job, uintptr_t p_Target) {
            g_InFlight.fetch_add(1, std::memory_order_acquire);
            const uint32_t s_Serial = g_JobCount.fetch_add(1, std::memory_order_relaxed) + 1;
            const auto s_PrevEntry =
                *reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(p_Job) + c_JobPrevEntry);
            JobScope s_Scope(p_Target, s_PrevEntry, s_Serial);

            return g_OrigOuter(p_Job);
        }

        // Every skinned entity, every frame. Not 47's: straight to the original.
        uint64_t OuterDetour(void* p_Job) {
            const uintptr_t s_Target = g_TargetEntity.load(std::memory_order_relaxed);

            if (p_Job != nullptr && s_Target != 0 &&
                *reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(p_Job) + c_JobEntity) == s_Target) {
                return RunPlayerJob(p_Job, s_Target);
            }

            return g_OrigOuter(p_Job);
        }

        // Called only from the outer function (0x11cf827 and 0x11cf99f), so for every skinned entity, every frame.
        uint64_t InnerDetour(
            uint64_t p_A1, uint64_t p_A2, uint64_t p_A3, uint64_t p_A4, uint64_t p_A5, uint64_t p_A6, uint64_t p_A7
        ) {
            if (t_Entity == 0) {
                return g_OrigInner(p_A1, p_A2, p_A3, p_A4, p_A5, p_A6, p_A7);
            }

            Capture(p_A3, p_A4, p_A5, p_A7);
            return g_OrigInner(p_A1, p_A2, p_A3, p_A4, p_A5, p_A6, p_A7);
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

        // MinHook calls and the hook state below happen only under this mutex, from the UI's tick handler and from
        // Stop. The detours never take it.
        std::mutex g_HookMutex;
        uintptr_t g_Base = 0;
        bool g_RightBuild = false;
        bool g_Created = false;
        bool g_Stopped = true;
        std::atomic<Status> g_Status { Status::NotStarted };
        std::atomic<bool> g_Enabled { false };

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

        // Under g_HookMutex. Finds both targets, creates both hooks (disabled) and pins this DLL, or creates nothing.
        bool CreateHooks() {
            uintptr_t s_Outer = 0;
            uintptr_t s_Inner = 0;
            const size_t s_OuterCount = CountMatches(c_OuterPattern, sizeof(c_OuterPattern), s_Outer);
            const size_t s_InnerCount = CountMatches(c_InnerPattern, sizeof(c_InnerPattern), s_Inner);

            Logger::Info(
                "[SpinProbe] pattern BuildSkinningMatricesJob: {} match(es), first at RVA 0x{:X} (expected 0x{:X})",
                s_OuterCount, s_Outer ? s_Outer - g_Base : 0, c_OuterRva
            );
            Logger::Info(
                "[SpinProbe] pattern BuildSkinningMatrices: {} match(es), first at RVA 0x{:X} (expected 0x{:X})",
                s_InnerCount, s_Inner ? s_Inner - g_Base : 0, c_InnerRva
            );

            if (s_OuterCount == 0 || s_InnerCount == 0) {
                g_Status.store(Status::PatternMissing);
                Logger::Error("[SpinProbe] a pattern was not found; no hook installed");
                return false;
            }

            if (s_OuterCount != 1 || s_InnerCount != 1) {
                g_Status.store(Status::PatternAmbiguous);
                Logger::Error("[SpinProbe] a pattern matched more than once; no hook installed");
                return false;
            }

            // MinHook is linked statically into this DLL (vcpkg triplet x64-windows-zhm), so this is our own copy:
            // MH_OK here, but "already initialised" is fine too. It is never uninitialised.
            const MH_STATUS s_Init = MH_Initialize();

            if (s_Init != MH_OK && s_Init != MH_ERROR_ALREADY_INITIALIZED) {
                g_Status.store(Status::HookFailed);
                Logger::Error("[SpinProbe] MH_Initialize failed: {}", static_cast<int>(s_Init));
                return false;
            }

            // Pin first: once a detour has run, a thread may be inside this DLL's code at any time, so FreeLibrary
            // must never unmap it. With the pin, unloading AimAssist leaves this DLL mapped and the hooks disabled.
            HMODULE s_Self = nullptr;

            if (!GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&g_Ring), &s_Self
            )) {
                g_Status.store(Status::HookFailed);
                Logger::Error("[SpinProbe] could not pin AimAssist.dll ({}); no hook installed", GetLastError());
                return false;
            }

            void* s_OrigOuter = nullptr;
            void* s_OrigInner = nullptr;
            const MH_STATUS s_OuterResult = MH_CreateHook(
                reinterpret_cast<void*>(s_Outer), reinterpret_cast<void*>(&OuterDetour), &s_OrigOuter
            );

            if (s_OuterResult != MH_OK) {
                g_Status.store(Status::HookFailed);
                Logger::Error("[SpinProbe] MH_CreateHook (outer) failed: {}", static_cast<int>(s_OuterResult));
                return false;
            }

            // The outer hook stays created but disabled if this fails; it is never enabled alone.
            const MH_STATUS s_InnerResult = MH_CreateHook(
                reinterpret_cast<void*>(s_Inner), reinterpret_cast<void*>(&InnerDetour), &s_OrigInner
            );

            if (s_InnerResult != MH_OK) {
                g_Status.store(Status::HookFailed);
                Logger::Error("[SpinProbe] MH_CreateHook (inner) failed: {}", static_cast<int>(s_InnerResult));
                return false;
            }

            g_OrigOuter = reinterpret_cast<OuterFn>(s_OrigOuter);
            g_OrigInner = reinterpret_cast<InnerFn>(s_OrigInner);
            g_OuterTarget = reinterpret_cast<void*>(s_Outer);
            g_InnerTarget = reinterpret_cast<void*>(s_Inner);
            g_Created = true;
            Logger::Info("[SpinProbe] hooks created (disabled), AimAssist.dll pinned");
            return true;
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
                Logger::Error("[SpinProbe] {} hooks failed: {}", p_Enable ? "enabling" : "disabling", static_cast<int>(s_Result));
                return false;
            }

            return true;
        }

        // UI tick handler. Creates the hooks on the first tick, enables them while ticked, disables on untick.
        void SetEnabled(bool p_Enable) {
            std::scoped_lock s_Lock(g_HookMutex);

            if (g_Stopped || !g_RightBuild || p_Enable == g_Enabled.load()) {
                return;
            }

            if (p_Enable && !g_Created) {
                // One-off, on the thread that ticked the box: two scans of .text and creating the hooks.
                const auto s_SetupStart = std::chrono::steady_clock::now();
                const bool s_Created = CreateHooks();
                Logger::Info(
                    "[SpinProbe] setup took {:.1f} ms (one time, first tick only)",
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s_SetupStart).count()
                );

                if (!s_Created) {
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

            Logger::Info("[SpinProbe] hooks {}", p_Enable ? "enabled" : "disabled");
        }

        // Everything below runs on the game thread only (the eUpdateAlways frame update).
        struct GameState {
            uint32_t m_ThreadId = 0;
            uint8_t m_PauseFlag = 0;
            int32_t m_LoadingStage = -1; // -1: no scene context
            bool m_HasPlayer = false;
            uintptr_t m_Player = 0;      // ZHitman5*, game thread only
            uintptr_t m_Linked = 0;      // [player + 0xC0]
            uintptr_t m_GeomLinked = 0;  // [player + 0xD0]

            bool operator==(const GameState&) const = default;
        };

        // Record totals between two state lines.
        struct RecordStats {
            uint32_t m_Records = 0;
            uint32_t m_Call0 = 0;
            uint32_t m_Call0Curr = 0;
            uint32_t m_Call1 = 0;
            uint32_t m_Call1Prev = 0;
            uint32_t m_Call1NoPrevEntry = 0;
            uint32_t m_CallMore = 0;
            uint32_t m_GameThread = 0;
            uint32_t m_OtherThreadId = 0;
            uint32_t m_PoseCountIsBones = 0;
            uint32_t m_TailSet = 0;
            uint32_t m_Bone0Identity = 0;
            uint32_t m_Bone0Read = 0;
            uint32_t m_Faults = 0;
            uint32_t m_RigChanges = 0;
        };

        struct Drain {
            bool m_Active = false;
            GameState m_Last;
            RecordStats m_Stats;
            std::chrono::steady_clock::time_point m_NextStateLine;
            std::chrono::steady_clock::time_point m_NextRecordLine;
            size_t m_RecordsLogged = 0;
            uint32_t m_JobsAtLastLine = 0;
            uint32_t m_Frames = 0;
            uint32_t m_DroppedReported = 0;
            uintptr_t m_Rig = 0;            // pBoneRig from the latest record
            uintptr_t m_RigCheckedFor = 0;  // linked entity the rig check last ran for
            uintptr_t m_CheckedBoneData = 0;
        };

        Drain g_Drain;

        // Bone 0 rotation about (0, 0, 0, +-1) and a finite translation: the C3 "identity-like" test.
        bool IsIdentityLike(const Record& p_Record) {
            const float* q = p_Record.m_Rot;
            return std::fabs(q[0]) < 1e-3f && std::fabs(q[1]) < 1e-3f && std::fabs(q[2]) < 1e-3f &&
                std::fabs(std::fabs(q[3]) - 1.f) < 1e-3f;
        }

        GameState ReadGameState() {
            GameState s_State;
            s_State.m_ThreadId = GetCurrentThreadId();
            s_State.m_PauseFlag = *reinterpret_cast<const volatile uint8_t*>(g_Base + c_RvaPauseFlag);

            if (Globals::Hitman5Module && Globals::Hitman5Module->m_pEntitySceneContext) {
                s_State.m_LoadingStage =
                    static_cast<int32_t>(Globals::Hitman5Module->m_pEntitySceneContext->m_LoadingStage);
            }

            // The player is looked up only while the scene plays, so nothing is queried mid-load.
            if (s_State.m_LoadingStage != static_cast<int32_t>(ESceneLoadingStage::eLoading_ScenePlaying)) {
                return s_State;
            }

            const TEntityRef<ZHitman5> s_Player = SDK()->GetLocalPlayer();

            if (!s_Player) {
                return s_State;
            }

            const auto s_Base = reinterpret_cast<uintptr_t>(s_Player.m_pInterfaceRef);
            s_State.m_HasPlayer = true;
            s_State.m_Player = s_Base;
            s_State.m_Linked = *reinterpret_cast<const uintptr_t*>(s_Base + c_PlayerLinked);
            s_State.m_GeomLinked = *reinterpret_cast<const uintptr_t*>(s_Base + c_PlayerGeomLinked);
            return s_State;
        }

        bool CopyGuarded(uintptr_t p_Address, void* p_Out, size_t p_Size) {
            __try {
                std::memcpy(p_Out, reinterpret_cast<const void*>(p_Address), p_Size);
                return true;
            }
            __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                         : EXCEPTION_CONTINUE_SEARCH) {
                return false;
            }
        }

        // Game thread, rare (tick and disguise change): every region the range spans must be committed and readable.
        bool ReadChecked(uintptr_t p_Address, void* p_Out, size_t p_Size) {
            if (p_Address < 0x10000 || p_Size == 0 || p_Address + p_Size < p_Address) {
                return false;
            }

            for (uintptr_t s_At = p_Address; s_At < p_Address + p_Size;) {
                MEMORY_BASIC_INFORMATION s_Region {};

                if (VirtualQuery(reinterpret_cast<const void*>(s_At), &s_Region, sizeof(s_Region)) == 0 ||
                    s_Region.State != MEM_COMMIT || (s_Region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 ||
                    (s_Region.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                        PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0) {
                    return false;
                }

                s_At = reinterpret_cast<uintptr_t>(s_Region.BaseAddress) + s_Region.RegionSize;
            }

            return CopyGuarded(p_Address, p_Out, p_Size);
        }

        template <class T>
        bool ReadValue(uintptr_t p_Address, T& p_Out) {
            return ReadChecked(p_Address, &p_Out, sizeof(T));
        }

        // Claim 1: how many of 47's bones have parent -1, and which. Plain checked reads, nothing written. Returns the
        // bone data address (the render side's pBoneRig should equal it), or 0 when the chain could not be read.
        uintptr_t CheckRig(uintptr_t p_Player) {
            static std::array<int32_t, c_MaxBones> s_Parents {};
            uintptr_t s_Iface = 0;
            uintptr_t s_EntityVtable = 0;
            uintptr_t s_IfaceVtable = 0;
            uintptr_t s_BoneData = 0;
            uintptr_t s_BoneDataVtable = 0;
            uintptr_t s_ParentBegin = 0;
            uintptr_t s_ParentEnd = 0;
            uint32_t s_Count = 0;

            if (!ReadValue(p_Player + c_PlayerMorphemeIface, s_Iface) || s_Iface < c_EntityIMorphemeOffset) {
                Logger::Warn("[SpinProbe] rig check skipped: morpheme interface unreadable or null");
                return 0;
            }

            const uintptr_t s_Entity = s_Iface - c_EntityIMorphemeOffset;

            if (!ReadValue(s_Entity, s_EntityVtable) || !ReadValue(s_Iface, s_IfaceVtable) ||
                s_EntityVtable != g_Base + c_RvaMorphemeEntityVtable ||
                s_IfaceVtable != g_Base + c_RvaIMorphemeEntityVtable) {
                Logger::Warn("[SpinProbe] rig check skipped: morpheme entity vtables unreadable or not as expected");
                return 0;
            }

            if (!ReadValue(s_Entity + c_EntityBoneData, s_BoneData) || s_BoneData == 0 ||
                !ReadValue(s_BoneData, s_BoneDataVtable) || s_BoneDataVtable != g_Base + c_RvaBoneDataVtable) {
                Logger::Warn("[SpinProbe] rig check skipped: bone data unreadable or its vtable not as expected");
                return 0;
            }

            if (!ReadValue(s_BoneData + c_BoneDataCount, s_Count) ||
                !ReadValue(s_BoneData + c_BoneDataParentBegin, s_ParentBegin) ||
                !ReadValue(s_BoneData + c_BoneDataParentEnd, s_ParentEnd) || s_Count == 0 || s_Count > c_MaxBones ||
                s_ParentBegin == 0 || s_ParentEnd < s_ParentBegin ||
                (s_ParentEnd - s_ParentBegin) / sizeof(int32_t) < s_Count ||
                !ReadChecked(s_ParentBegin, s_Parents.data(), s_Count * sizeof(int32_t))) {
                Logger::Warn(
                    "[SpinProbe] rig check skipped: bone count {} or parent table 0x{:X}..0x{:X} not readable",
                    s_Count, s_ParentBegin, s_ParentEnd
                );
                return 0;
            }

            uint32_t s_Roots = 0;
            uint32_t s_OtherNegative = 0;
            uint32_t s_NotBefore = 0;
            uint32_t s_OutOfRange = 0;
            std::string s_RootList;

            for (uint32_t i = 0; i < s_Count; ++i) {
                const int32_t s_Parent = s_Parents[i];

                if (s_Parent == -1) {
                    if (s_Roots++ < c_MaxRootsListed) {
                        s_RootList += (s_RootList.empty() ? "" : ", ") + std::to_string(i);
                    }
                }
                else if (s_Parent < -1) {
                    ++s_OtherNegative;
                }
                else if (static_cast<uint32_t>(s_Parent) >= s_Count) {
                    ++s_OutOfRange;
                }
                else if (static_cast<uint32_t>(s_Parent) >= i) {
                    ++s_NotBefore;
                }
            }

            Logger::Info(
                "[SpinProbe] rig check: bone data 0x{:X}, {} bones, {} with parent -1 at [{}{}], other negative {}, "
                "out of range {}, parent not before child {}",
                s_BoneData, s_Count, s_Roots, s_RootList, s_Roots > c_MaxRootsListed ? ", ..." : "", s_OtherNegative,
                s_OutOfRange, s_NotBefore
            );
            return s_BoneData;
        }

        void Tally(RecordStats& p_Stats, const Record& p_Record, uint32_t p_GameThread) {
            const bool s_Curr = (p_Record.m_Flags & c_FlagPoseIsCurr) != 0;
            const bool s_Prev = (p_Record.m_Flags & c_FlagPoseIsPrev) != 0;
            const bool s_PrevEntry = (p_Record.m_Flags & c_FlagPrevEntry) != 0;

            ++p_Stats.m_Records;

            if (p_Record.m_CallIndex == 0) {
                ++p_Stats.m_Call0;
                p_Stats.m_Call0Curr += s_Curr;
            }
            else if (p_Record.m_CallIndex == 1) {
                ++p_Stats.m_Call1;
                p_Stats.m_Call1Prev += s_Prev;
                p_Stats.m_Call1NoPrevEntry += !s_PrevEntry;
            }
            else {
                ++p_Stats.m_CallMore;
            }

            if (p_Record.m_ThreadId == p_GameThread) {
                ++p_Stats.m_GameThread;
            }
            else {
                p_Stats.m_OtherThreadId = p_Record.m_ThreadId;
            }

            p_Stats.m_PoseCountIsBones += p_Record.m_PoseCount == p_Record.m_BoneCount;
            p_Stats.m_TailSet += p_Record.m_HasTail != 0;

            if ((p_Record.m_Flags & c_FlagBone0Read) != 0) {
                ++p_Stats.m_Bone0Read;
                p_Stats.m_Bone0Identity += IsIdentityLike(p_Record);
            }

            p_Stats.m_Faults += (p_Record.m_Flags & c_FlagFault) != 0;
        }

        void LogRecord(const Record& p_Record, uint32_t p_GameThread) {
            const uint8_t f = p_Record.m_Flags;
            Logger::Info(
                "[SpinProbe] record: job {} call {} thread {} ({}), pose==[e+0x228] {}, pose==[e+0x230] {}, "
                "prev entry {}, nBoneCount {}, pose m_nCount {}, m_bHasTail {}, block+0x40 {}{}, rig 0x{:X}, "
                "bone0 rot ({:.4f}, {:.4f}, {:.4f}, {:.4f}) pos ({:.4f}, {:.4f}, {:.4f}, {:.4f}){}{}",
                p_Record.m_JobSerial, p_Record.m_CallIndex, p_Record.m_ThreadId,
                p_Record.m_ThreadId == p_GameThread ? "game thread" : "not the game thread",
                (f & c_FlagPoseIsCurr) != 0, (f & c_FlagPoseIsPrev) != 0, (f & c_FlagPrevEntry) != 0,
                p_Record.m_BoneCount, p_Record.m_PoseCount, p_Record.m_HasTail, p_Record.m_Block40,
                (f & c_FlagBlockNull) != 0 ? " (block null)" : "", p_Record.m_Rig,
                p_Record.m_Rot[0], p_Record.m_Rot[1], p_Record.m_Rot[2], p_Record.m_Rot[3],
                p_Record.m_Pos[0], p_Record.m_Pos[1], p_Record.m_Pos[2], p_Record.m_Pos[3],
                (f & c_FlagBone0Read) != 0 ? "" : " (bone 0 not read: pose null or empty)",
                (f & c_FlagFault) != 0 ? " (a read faulted)" : ""
            );
        }

        void LogState(const char* p_Why, const GameState& p_State, Drain& p_Drain) {
            const uint32_t s_Jobs = g_JobCount.load(std::memory_order_relaxed);
            const uint32_t s_Dropped = g_Dropped.load(std::memory_order_relaxed);
            const RecordStats& s = p_Drain.m_Stats;

            Logger::Info(
                "[SpinProbe] state ({}): game thread {}, pause flag {}, loading stage {}, player {}, +0xC0 0x{:X}, "
                "+0xD0 0x{:X}, equal {}, 47 jobs {} over {} frames, render rig 0x{:X} vs checked bone data 0x{:X} ({})",
                p_Why, p_State.m_ThreadId, p_State.m_PauseFlag, p_State.m_LoadingStage, p_State.m_HasPlayer,
                p_State.m_Linked, p_State.m_GeomLinked, p_State.m_Linked == p_State.m_GeomLinked,
                s_Jobs - p_Drain.m_JobsAtLastLine, p_Drain.m_Frames, p_Drain.m_Rig, p_Drain.m_CheckedBoneData,
                p_Drain.m_Rig == 0 || p_Drain.m_CheckedBoneData == 0 ? "not both known"
                : p_Drain.m_Rig == p_Drain.m_CheckedBoneData ? "same" : "different"
            );
            Logger::Info(
                "[SpinProbe] records: {} | call 0: {} (pose==[e+0x228] {}) | call 1: {} (pose==[e+0x230] {}, without "
                "prev entry {}) | call 2+: {} | on game thread {}, other thread id {} | m_nCount==nBoneCount {} | "
                "tail set {} | bone 0 read {}, identity-like {} | faults {} | rig changes {} | dropped {} (new {})",
                s.m_Records, s.m_Call0, s.m_Call0Curr, s.m_Call1, s.m_Call1Prev, s.m_Call1NoPrevEntry, s.m_CallMore,
                s.m_GameThread, s.m_OtherThreadId, s.m_PoseCountIsBones, s.m_TailSet, s.m_Bone0Read,
                s.m_Bone0Identity, s.m_Faults, s.m_RigChanges, s_Dropped, s_Dropped - p_Drain.m_DroppedReported
            );

            p_Drain.m_Stats = {};
            p_Drain.m_JobsAtLastLine = s_Jobs;
            p_Drain.m_Frames = 0;
            p_Drain.m_DroppedReported = s_Dropped;
        }

        void DrainRecords(Drain& p_Drain, uint32_t p_GameThread, std::chrono::steady_clock::time_point p_Now) {
            Record s_Record;

            while (g_Ring.TryPop(s_Record)) {
                Tally(p_Drain.m_Stats, s_Record, p_GameThread);

                if (s_Record.m_Rig != p_Drain.m_Rig) {
                    p_Drain.m_Stats.m_RigChanges += p_Drain.m_Rig != 0;
                    p_Drain.m_Rig = s_Record.m_Rig;
                }

                if (p_Drain.m_RecordsLogged < c_FirstRecordsLogged) {
                    ++p_Drain.m_RecordsLogged;
                    LogRecord(s_Record, p_GameThread);
                }
                else if (p_Now >= p_Drain.m_NextRecordLine) {
                    p_Drain.m_NextRecordLine = p_Now + c_LogInterval;
                    LogRecord(s_Record, p_GameThread);
                }
            }
        }

        class FrameHook {
        public:
            void OnFrameUpdate(const SGameUpdateEvent&);
        };

        FrameHook g_FrameHook;

        // Game thread, every frame (eUpdateAlways, so pause, menus and loading too). Box off: one atomic load.
        void FrameHook::OnFrameUpdate(const SGameUpdateEvent&) {
            Drain& d = g_Drain;
            const bool s_Enabled = g_Enabled.load(std::memory_order_relaxed);

            if (!s_Enabled && !d.m_Active) {
                return;
            }

            const auto s_Now = std::chrono::steady_clock::now();
            const GameState s_State = ReadGameState();

            if (s_Enabled && !d.m_Active) {
                // A 47 job that ended after the last untick's drain may have left records; they belong to no session.
                Record s_Stale;

                while (g_Ring.TryPop(s_Stale)) {}

                d = Drain {};
                d.m_Active = true;
                d.m_JobsAtLastLine = g_JobCount.load(std::memory_order_relaxed);
                d.m_DroppedReported = g_Dropped.load(std::memory_order_relaxed);
                d.m_Last = s_State;
                d.m_NextStateLine = s_Now + c_LogInterval;
                g_TargetEntity.store(s_State.m_Linked);
                LogState("ticked", s_State, d);
                return;
            }

            if (!s_Enabled) {
                g_TargetEntity.store(0);
                DrainRecords(d, s_State.m_ThreadId, s_Now);
                LogState("unticked", s_State, d);
                d.m_Active = false;
                return;
            }

            // Compare-only value for the outer detour, refreshed here and nowhere else.
            g_TargetEntity.store(s_State.m_Linked);
            ++d.m_Frames;
            DrainRecords(d, s_State.m_ThreadId, s_Now);

            // On tick (the drain starts with m_RigCheckedFor 0) and on every change of the linked entity.
            if (s_State.m_HasPlayer && s_State.m_Linked != 0 && s_State.m_Linked != d.m_RigCheckedFor) {
                d.m_RigCheckedFor = s_State.m_Linked;
                d.m_CheckedBoneData = CheckRig(s_State.m_Player);
            }

            if (!(s_State == d.m_Last)) {
                const bool s_EntityChanged = s_State.m_Linked != d.m_Last.m_Linked;
                d.m_Last = s_State;
                d.m_NextStateLine = s_Now + c_LogInterval;
                LogState(s_EntityChanged ? "changed, linked entity" : "changed", s_State, d);
            }
            else if (s_Now >= d.m_NextStateLine) {
                d.m_NextStateLine = s_Now + c_LogInterval;
                LogState("1 s", s_State, d);
            }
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

        // A reload after a pinned unload keeps these statics; start the drain clean.
        g_Drain = Drain {};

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
            g_TargetEntity.store(0);
            g_Status.store(Status::NotStarted);
        }

        // The DLL is pinned once hooks exist, so this wait is for tidiness, not safety: up to a second for a 47 job
        // already inside the outer detour to leave it.
        for (int i = 0; i < 1000 && g_InFlight.load(std::memory_order_acquire) != 0; ++i) {
            Sleep(1);
        }

        Logger::Info("[SpinProbe] stopped: hooks {}, {} job(s) still inside", g_Created ? "disabled" : "never created",
            g_InFlight.load());
    }

    // Render thread. Not saved: the box is off on every launch.
    void DrawControls() {
        const Status s_Status = g_Status.load();
        const bool s_Usable = s_Status == Status::Off || s_Status == Status::On;
        bool s_Ticked = g_Enabled.load();

        ImGui::BeginDisabled(!s_Usable);

        if (ImGui::Checkbox("Spin probe (log only)", &s_Ticked)) {
            SetEnabled(s_Ticked);
        }

        ImGui::EndDisabled();
        ImGui::SameLine();

        switch (s_Status) {
            case Status::NotStarted:
                ImGui::TextDisabled("not started yet (engine not initialised)");
                break;
            case Status::WrongBuild:
                ImGui::TextDisabled("unavailable: not HITMAN 3 3.300.1.0, the offsets are for that build");
                break;
            case Status::Off:
                ImGui::TextDisabled("off, no hook active");
                break;
            case Status::On:
                ImGui::TextDisabled("on: logging to ZHMModLoader.log, lines start with [SpinProbe]");
                break;
            case Status::PatternMissing:
                ImGui::TextDisabled("unavailable: a skinning function was not found (see the log)");
                break;
            case Status::PatternAmbiguous:
                ImGui::TextDisabled("unavailable: a skinning pattern matched more than once (see the log)");
                break;
            case Status::HookFailed:
                ImGui::TextDisabled("unavailable: MinHook failed (see the log)");
                break;
        }

        if (s_Status == Status::On) {
            ImGui::Text(
                "47 jobs seen: %u, records dropped: %u", g_JobCount.load(std::memory_order_relaxed),
                g_Dropped.load(std::memory_order_relaxed)
            );
        }
    }
}
