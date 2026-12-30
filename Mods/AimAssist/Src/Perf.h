#pragma once

#include <intrin.h>

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>

// How long each part of the mod takes, written to the log every 10 seconds. Only with "timing = true" under [perf] in
// mods\aimassist.ini, read once at load. Off: one branch per timed step.
namespace Perf {
    enum class Step : uint8_t {
        // Game thread
        GameFrame, // all of AimAssist::OnFrameUpdate
        LookInput,
        Nudge,
        Keys,
        Aimbot,
        TypeCheck,
        CollectActors,
        Sights,
        EspFrame,
        Skeleton,
        SpinFrame,
        // Present thread
        Draw3D, // all of AimAssist::OnDraw3D
        DrawBoxes, // with the tracers
        DrawSkeletons,
        DrawMarkers,
        // Window thread
        DrawUi,
        // Animation worker threads
        SpinPose, // 47's turned pose, not the game's own work
        Count,
    };

    // Counted, not timed: a timer costs more than one of these calls. tools\perf times them outside the game.
    enum class Event : uint8_t {
        AnalogRead,
        SkinnedEntity,
        BoneRead, // head and skeleton reads
        PageQuery,
        VirtualQuery,
        Count,
    };

    constexpr size_t c_BucketsPerOctave = 4;
    constexpr size_t c_BucketCount = 40 * c_BucketsPerOctave;

    struct StepStats {
        std::atomic<uint64_t> m_Ticks = 0;
        std::atomic<uint64_t> m_MaxTicks = 0;
        std::atomic<uint32_t> m_ThreadId = 0;
        std::array<std::atomic<uint32_t>, c_BucketCount> m_Buckets {};
    };

    inline bool g_On = false; // set by Start, before any hook or callback is registered
    inline std::array<StepStats, static_cast<size_t>(Step::Count)> g_Steps;
    inline std::array<std::atomic<uint64_t>, static_cast<size_t>(Event::Count)> g_Events {};

    // Four buckets per doubling, so a percentile read from them is at most 25% too high.
    constexpr size_t BucketOf(uint64_t p_Ticks) {
        if (p_Ticks < c_BucketsPerOctave) {
            return static_cast<size_t>(p_Ticks);
        }

        const size_t s_Octave = std::bit_width(p_Ticks) - 1;
        const size_t s_Bucket = (s_Octave - 1) * c_BucketsPerOctave + ((p_Ticks >> (s_Octave - 2)) & 3);

        return s_Bucket < c_BucketCount ? s_Bucket : c_BucketCount - 1;
    }

    // The first tick count past p_Bucket.
    constexpr uint64_t BucketEnd(size_t p_Bucket) {
        if (p_Bucket < c_BucketsPerOctave) {
            return p_Bucket + 1;
        }

        const size_t s_Octave = p_Bucket / c_BucketsPerOctave + 1;
        return (c_BucketsPerOctave + p_Bucket % c_BucketsPerOctave + 1) << (s_Octave - 2);
    }

    // Any thread.
    inline void Record(Step p_Step, uint64_t p_Ticks) {
        StepStats& s_Stats = g_Steps[static_cast<size_t>(p_Step)];
        uint64_t s_Max = s_Stats.m_MaxTicks.load(std::memory_order_relaxed);

        s_Stats.m_Ticks.fetch_add(p_Ticks, std::memory_order_relaxed);
        s_Stats.m_Buckets[BucketOf(p_Ticks)].fetch_add(1, std::memory_order_relaxed);
        s_Stats.m_ThreadId.store(__readgsdword(0x48), std::memory_order_relaxed); // GetCurrentThreadId

        while (p_Ticks > s_Max &&
               !s_Stats.m_MaxTicks.compare_exchange_weak(s_Max, p_Ticks, std::memory_order_relaxed)) {}
    }

    // Any thread.
    inline void Add(Event p_Event, uint64_t p_Count = 1) {
        if (g_On) {
            g_Events[static_cast<size_t>(p_Event)].fetch_add(p_Count, std::memory_order_relaxed);
        }
    }

    class Scope {
    public:
        explicit Scope(Step p_Step) : m_Step(p_Step), m_Start(g_On ? __rdtsc() : 0) {}

        ~Scope() {
            if (g_On) {
                Record(m_Step, __rdtsc() - m_Start);
            }
        }

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        Step m_Step;
        uint64_t m_Start;
    };

    // AimAssist::Init, before anything is hooked.
    void Start(bool p_On);

    // Game thread, once per frame, outside every Scope. Writes the log every 10 seconds.
    void OnFrame();
}
