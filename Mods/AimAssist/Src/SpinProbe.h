#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

// Spin probe: log only. Two pass-through detours on the skinning path (docs/specs/spin-part-c.md, "Harmless
// logging-only check") record what they see for 47's own job; the game thread drains and logs. Nothing in the game
// is written, copied or rotated.
namespace SpinProbe {
    // One inner call inside 47's job. Plain values; c_Rig is a number to compare, never dereferenced.
    struct Record {
        uint32_t m_ThreadId;
        uint32_t m_JobSerial;   // which 47 job (1-based, g_JobCount after the increment)
        uint32_t m_CallIndex;   // 0, 1, ... within that job
        uint32_t m_BoneCount;   // r8d, nBoneCount
        uint32_t m_PoseCount;   // pPose->m_nCount
        uint8_t m_HasTail;      // pPose->m_bHasTail
        uint8_t m_Block40;      // pTransformBlock byte +0x40
        uint8_t m_Flags;        // c_Flag* below
        uint8_t m_Pad;
        uintptr_t m_Rig;        // pBoneRig (r9), compare only
        float m_Rot[4];         // bone 0 rotation x, y, z, w
        float m_Pos[4];         // bone 0 translation x, y, z, w
    };

    constexpr uint8_t c_FlagPoseIsCurr = 1;      // pPose == *(entity + 0x228)
    constexpr uint8_t c_FlagPoseIsPrev = 2;      // pPose == *(entity + 0x230)
    constexpr uint8_t c_FlagPrevEntry = 4;       // job + 0x10 non-null
    constexpr uint8_t c_FlagPoseNull = 8;
    constexpr uint8_t c_FlagBlockNull = 16;
    constexpr uint8_t c_FlagBone0Read = 32;      // m_Rot / m_Pos hold bone 0
    constexpr uint8_t c_FlagFault = 64;          // a read faulted; the rest of the record is partial

    static_assert(std::is_trivially_copyable_v<Record>);

    // Bounded multi-producer, single-consumer queue (Vyukov's bounded queue, one consumer). 47's job can run on a
    // worker in one frame and on the render-prep thread in the next, so more than one producer is possible. No
    // allocation, no lock: TryPush fails when full and the caller counts the drop.
    template <size_t N>
    class Ring {
        static_assert(N >= 2 && (N & (N - 1)) == 0);

    public:
        Ring() {
            for (uint32_t i = 0; i < N; ++i) {
                m_Slots[i].m_Seq.store(i, std::memory_order_relaxed);
            }
        }

        bool TryPush(const Record& p_Record) {
            uint32_t s_Pos = m_Head.load(std::memory_order_relaxed);

            for (;;) {
                Slot& s_Slot = m_Slots[s_Pos & (N - 1)];
                const uint32_t s_Seq = s_Slot.m_Seq.load(std::memory_order_acquire);
                const int32_t s_Diff = static_cast<int32_t>(s_Seq - s_Pos);

                if (s_Diff == 0) {
                    if (m_Head.compare_exchange_weak(s_Pos, s_Pos + 1, std::memory_order_relaxed)) {
                        s_Slot.m_Record = p_Record;
                        s_Slot.m_Seq.store(s_Pos + 1, std::memory_order_release);
                        return true;
                    }
                }
                else if (s_Diff < 0) {
                    return false;
                }
                else {
                    s_Pos = m_Head.load(std::memory_order_relaxed);
                }
            }
        }

        // One consumer only (the game thread).
        bool TryPop(Record& p_Record) {
            const uint32_t s_Pos = m_Tail;
            Slot& s_Slot = m_Slots[s_Pos & (N - 1)];

            if (s_Slot.m_Seq.load(std::memory_order_acquire) != s_Pos + 1) {
                return false;
            }

            p_Record = s_Slot.m_Record;
            s_Slot.m_Seq.store(s_Pos + static_cast<uint32_t>(N), std::memory_order_release);
            m_Tail = s_Pos + 1;
            return true;
        }

    private:
        struct Slot {
            std::atomic<uint32_t> m_Seq;
            Record m_Record;
        };

        alignas(64) std::atomic<uint32_t> m_Head { 0 };
        alignas(64) uint32_t m_Tail = 0;
        alignas(64) std::array<Slot, N> m_Slots;
    };

    constexpr size_t c_RingSize = 256;

    // Game thread, AimAssist::OnEngineInitialized. Hooks are not created here, only on the first tick.
    void Start(uintptr_t p_ModuleBase, bool p_RightBuild);

    // ~AimAssist. Disables the hooks (never removes them) and waits for any 47 job still inside a detour.
    void Stop();

    // Render thread, ESP tab > Advanced.
    void DrawControls();
}
