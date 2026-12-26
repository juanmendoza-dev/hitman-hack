#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// Recoil (docs/specs/recoil.md): the parts with no game in them, tested in tools/recoil.
namespace Recoil {
    using Vec3 = std::array<float, 3>;

    constexpr int c_MinSlider = 0;
    constexpr int c_MaxSlider = 100;
    constexpr int c_NormalSlider = 50; // the game's own recoil, nothing changed

    // Tuning: what every gun reaches at slider 100. The game's own numbers for its .50 AE / magnum pistols (Pistol
    // Striker, El Matador), from the repository in chunk0patch4.rpkg. Degrees and seconds.
    constexpr float c_DeagleRight = 1.f;
    constexpr float c_DeagleUp = 5.f;
    constexpr float c_DeagleMax = 40.f;
    constexpr float c_DeagleKickSeconds = 0.03f;
    constexpr float c_DeagleRecoverySeconds = 0.7f;
    constexpr float c_DeagleRecoveryFraction = 0.6f;

    // The kick the game just set up for one shot. Degrees, x right, y down (up is negative), as the game keeps it.
    struct Kick {
        float m_X = 0.f;
        float m_Y = 0.f;
        float m_AccumulatedX = 0.f; // read only: the offset still on the camera from earlier shots
        float m_AccumulatedY = 0.f;
        float m_Max = 0.f; // read only: the gun's limit on accumulated + kick
        float m_KickSeconds = 0.f;
        float m_RecoverySeconds = 0.f;
        float m_RecoveryFraction = 0.f;
    };

    inline bool IsFinite(const Kick& p_Kick) {
        return std::isfinite(p_Kick.m_X) && std::isfinite(p_Kick.m_Y) && std::isfinite(p_Kick.m_AccumulatedX) &&
            std::isfinite(p_Kick.m_AccumulatedY) && std::isfinite(p_Kick.m_Max) && std::isfinite(p_Kick.m_KickSeconds) &&
            std::isfinite(p_Kick.m_RecoverySeconds) && std::isfinite(p_Kick.m_RecoveryFraction);
    }

    // Applies the slider. False: nothing to write (slider at 50, bad numbers, or a gun that already kicks harder).
    inline bool ApplySlider(int p_Slider, Kick& p_Kick) {
        if (p_Slider == c_NormalSlider || !IsFinite(p_Kick)) {
            return false;
        }

        if (p_Slider < c_NormalSlider) {
            const float s_Scale = static_cast<float>(std::max(p_Slider, c_MinSlider)) / c_NormalSlider;
            p_Kick.m_X *= s_Scale;
            p_Kick.m_Y *= s_Scale;
            return true;
        }

        const float s_Blend =
            static_cast<float>(std::min(p_Slider, c_MaxSlider) - c_NormalSlider) / (c_MaxSlider - c_NormalSlider);
        const bool s_RaiseX = std::fabs(p_Kick.m_X) < c_DeagleRight;
        const bool s_RaiseY = p_Kick.m_Y > -c_DeagleUp;

        if (!s_RaiseX && !s_RaiseY) {
            return false;
        }

        if (s_RaiseX) {
            p_Kick.m_X = std::lerp(p_Kick.m_X, c_DeagleRight, s_Blend);
        }

        if (s_RaiseY) {
            p_Kick.m_Y = std::lerp(p_Kick.m_Y, -c_DeagleUp, s_Blend);
            p_Kick.m_KickSeconds = std::lerp(p_Kick.m_KickSeconds, c_DeagleKickSeconds, s_Blend);
            p_Kick.m_RecoverySeconds = std::lerp(p_Kick.m_RecoverySeconds, c_DeagleRecoverySeconds, s_Blend);
            p_Kick.m_RecoveryFraction = std::lerp(p_Kick.m_RecoveryFraction, c_DeagleRecoveryFraction, s_Blend);
        }

        // The game limits accumulated + kick before we get here, so the new kick needs the same limit.
        const float s_Max = std::max(p_Kick.m_Max, std::lerp(p_Kick.m_Max, c_DeagleMax, s_Blend));
        const float s_TotalX = p_Kick.m_AccumulatedX + p_Kick.m_X;
        const float s_TotalY = p_Kick.m_AccumulatedY + p_Kick.m_Y;
        const float s_Length = std::hypot(s_TotalX, s_TotalY);

        if (s_Length > s_Max) {
            p_Kick.m_X = s_TotalX * (s_Max / s_Length) - p_Kick.m_AccumulatedX;
            p_Kick.m_Y = s_TotalY * (s_Max / s_Length) - p_Kick.m_AccumulatedY;
        }

        return true;
    }

    constexpr float c_MinBulletSpeed = 10.f; // m/s, slower or not a number: no lead
    constexpr float c_MaxFlightSeconds = 0.5f;
    constexpr float c_MinShotDistance = 0.3f;

    // Unit direction from the bullet's start to where the head will be when it gets there. World space, metres. False:
    // the numbers make no sense and the game's own direction stands.
    inline bool AimAtHead(const Vec3& p_Start, const Vec3& p_Head, const Vec3& p_Velocity, float p_Speed, Vec3& p_Out) {
        const auto s_Offset = [&](float p_Seconds) {
            Vec3 s_To;
            for (size_t i = 0; i < s_To.size(); ++i) {
                s_To[i] = p_Head[i] + p_Velocity[i] * p_Seconds - p_Start[i];
            }
            return s_To;
        };
        const auto s_Length = [](const Vec3& p_Vector) { return std::hypot(p_Vector[0], p_Vector[1], p_Vector[2]); };

        const float s_Distance = s_Length(s_Offset(0.f));
        const float s_Seconds = p_Speed >= c_MinBulletSpeed ? std::min(s_Distance / p_Speed, c_MaxFlightSeconds) : 0.f;
        const Vec3 s_To = s_Offset(s_Seconds);
        const float s_ToLength = s_Length(s_To);

        if (!(s_Distance >= c_MinShotDistance) || !(s_ToLength >= c_MinShotDistance) || !std::isfinite(s_ToLength)) {
            return false;
        }

        for (size_t i = 0; i < p_Out.size(); ++i) {
            p_Out[i] = s_To[i] / s_ToLength;
        }

        return true;
    }

    constexpr float c_OnHeadMetres = 0.1f; // about a head's radius
    constexpr float c_OnHeadMaxDeg = 2.f;

    // Wait mode: the crosshair is within a head's radius of the head. Wider than the aimbot's dead zone (6 cm).
    inline bool IsOnHead(float p_AngleDeg, float p_Distance) {
        constexpr float c_RadiansPerDegree = 0.01745329252f;
        return p_AngleDeg >= 0.f && p_AngleDeg <= c_OnHeadMaxDeg &&
            p_Distance * std::tan(p_AngleDeg * c_RadiansPerDegree) <= c_OnHeadMetres;
    }

    // 47's trigger flags, one byte per hand (0x6eba30).
    constexpr uint8_t c_TriggerHeld = 0x01;
    constexpr uint8_t c_TriggerPressed = 0x04; // this frame
    constexpr uint8_t c_TriggerPending = 0x08; // a click the game hasn't fired yet, kept after the button is let go

    constexpr double c_MaxHoldSeconds = 1.0;
    constexpr double c_MaxHoldGapSeconds = 0.1;

    enum class TriggerAction {
        Pass,   // run the game's trigger code
        Hold,   // skip it this frame: a click stays pending
        Cancel, // forget the pending click, then run it
    };

    struct TriggerInput {
        uint8_t m_Flags = 0;
        bool m_Waiting = false; // Wait mode and locked
        bool m_AimReady = false;
        uintptr_t m_Weapon = 0; // compared only
        double m_Seconds = 0.0;
    };

    // One hand's trigger in Wait mode. A click held back fires when the aim is back, or is forgotten: when the lock ends,
    // the gun changes or a second passes. It never fires later by itself.
    class TriggerHold {
    public:
        TriggerAction Step(const TriggerInput& p_Input) {
            const bool s_Pending = (p_Input.m_Flags & c_TriggerPending) != 0;
            const bool s_Held = (p_Input.m_Flags & c_TriggerHeld) != 0;
            const bool s_Pressed = (p_Input.m_Flags & c_TriggerPressed) != 0;
            TriggerAction s_Action = TriggerAction::Pass;

            if (m_HasClick) {
                const bool s_Expired = !p_Input.m_Waiting || p_Input.m_Weapon != m_Weapon ||
                    p_Input.m_Seconds - m_LastSeconds > c_MaxHoldGapSeconds ||
                    p_Input.m_Seconds - m_FirstSeconds > c_MaxHoldSeconds;

                if (!s_Pending || s_Expired) {
                    m_HasClick = false;

                    if (s_Pending && !s_Held && !s_Pressed) {
                        return TriggerAction::Cancel;
                    }
                }
            }

            if (p_Input.m_Waiting && !p_Input.m_AimReady && (s_Pending || s_Held)) {
                s_Action = TriggerAction::Hold;

                if (s_Pending && !m_HasClick) {
                    m_HasClick = true;
                    m_FirstSeconds = p_Input.m_Seconds;
                    m_Weapon = p_Input.m_Weapon;
                }

                m_LastSeconds = p_Input.m_Seconds;
            }
            else {
                m_HasClick = false;
            }

            return s_Action;
        }

    private:
        bool m_HasClick = false;
        uintptr_t m_Weapon = 0;
        double m_FirstSeconds = 0.0;
        double m_LastSeconds = 0.0;
    };
}
