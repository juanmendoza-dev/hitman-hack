#include "Perf.h"

#include <algorithm>
#include <chrono>

#include <Logging.h>

namespace Perf {
    namespace {
        using Clock = std::chrono::steady_clock;

        constexpr auto c_LogInterval = std::chrono::seconds(10);

        constexpr std::array<const char*, static_cast<size_t>(Step::Count)> c_StepNames {
            "game frame, total", "- look input", "- nudge test", "- keys", "- aimbot", "- actor type check",
            "- actor pass (ESP)", "- active track", "- ESP frame copy", "- skeleton reads", "spin, frame step", "3D drawing, total",
            "- boxes and tracers", "- skeletons", "- markers", "menu window", "spin, 47's pose",
        };

        constexpr std::array<const char*, static_cast<size_t>(Event::Count)> c_EventNames {
            "analog input reads", "skinned entities (spin on)", "bone reads", "page queries", "VirtualQuery calls",
        };

        // Game thread only.
        Clock::time_point g_WindowStart;
        uint64_t g_WindowStartTicks = 0;
        uint32_t g_Frames = 0;

        void RestartWindow(Clock::time_point p_Now) {
            g_WindowStart = p_Now;
            g_WindowStartTicks = __rdtsc();
            g_Frames = 0;
        }

        void LogStep(size_t p_Index, double p_TicksPerMicro, double p_Frames) {
            StepStats& s_Stats = g_Steps[p_Index];
            std::array<uint32_t, c_BucketCount> s_Buckets;
            uint64_t s_Calls = 0;

            for (size_t i = 0; i < c_BucketCount; ++i) {
                s_Buckets[i] = s_Stats.m_Buckets[i].exchange(0, std::memory_order_relaxed);
                s_Calls += s_Buckets[i];
            }

            const uint64_t s_Ticks = s_Stats.m_Ticks.exchange(0, std::memory_order_relaxed);
            const uint64_t s_Max = s_Stats.m_MaxTicks.exchange(0, std::memory_order_relaxed);

            if (s_Calls == 0) {
                return;
            }

            const uint64_t s_Wanted = s_Calls - s_Calls / 100;
            uint64_t s_Seen = 0;
            size_t s_Bucket = 0;

            while (s_Bucket < c_BucketCount && (s_Seen += s_Buckets[s_Bucket]) < s_Wanted) {
                ++s_Bucket;
            }

            Logger::Info(
                "[Perf] {:<22} {:>6.2f} calls/frame, avg {:>8.2f} us, p99 {:>8.2f}, max {:>8.2f} (thread {})",
                c_StepNames[p_Index], s_Calls / p_Frames, s_Ticks / p_TicksPerMicro / s_Calls,
                std::min(BucketEnd(s_Bucket), s_Max) / p_TicksPerMicro, s_Max / p_TicksPerMicro,
                s_Stats.m_ThreadId.load(std::memory_order_relaxed)
            );
        }
    }

    void Start(bool p_On) {
        g_On = p_On;

        if (p_On) {
            Logger::Info("[Perf] timing on, a table every 10 s (timing under [perf] in aimassist.ini)");
        }
    }

    void OnFrame() {
        if (!g_On) {
            return;
        }

        const auto s_Now = Clock::now();

        if (g_WindowStartTicks == 0) {
            RestartWindow(s_Now);
            return;
        }

        ++g_Frames;

        if (s_Now - g_WindowStart < c_LogInterval) {
            return;
        }

        const double s_Micros = std::chrono::duration<double, std::micro>(s_Now - g_WindowStart).count();
        const double s_TicksPerMicro = static_cast<double>(__rdtsc() - g_WindowStartTicks) / s_Micros;

        Logger::Info("[Perf] {} frames in {:.1f} s, {:.2f} ms per frame", g_Frames, s_Micros / 1e6,
            s_Micros / 1e3 / g_Frames);

        for (size_t i = 0; i < g_Steps.size(); ++i) {
            LogStep(i, s_TicksPerMicro, g_Frames);
        }

        for (size_t i = 0; i < g_Events.size(); ++i) {
            if (const uint64_t s_Count = g_Events[i].exchange(0, std::memory_order_relaxed)) {
                Logger::Info("[Perf] {:<26} {:>8.1f} per frame", c_EventNames[i], double(s_Count) / g_Frames);
            }
        }

        RestartWindow(s_Now);
    }
}
