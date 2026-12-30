#pragma once

#include <algorithm>
#include <cstdio>

#include "Menu.h"

// Stands in for AimAssist: the same defaults and ranges (AimAssist.h/.cpp, Ui.h, Spin.h, Recoil), values that only live
// here, and the states the game can put the menu in.
struct FakeGame {
    Menu::Model m_Model;

    // The states, set from the preview's own window.
    bool m_AimKeyBound = true;
    int m_Problem = 0;
    int m_Spin = 0;
    int m_Chams = 0;
    bool m_RecoilSliderBroken = false;
    bool m_RecoilModesBroken = false;
    char m_Fps[16] = "144 fps";

    static constexpr const char* c_Problems[] = {
        "None", "Not ready (long, two lines)", "Not ready, needs movement", "Stopped: camera jumped", "No target",
    };
    static constexpr const char* c_Spins[] = {
        "Works", "Waiting for 47", "Pose can't be read", "MinHook failed", "Wrong game version",
    };
    static constexpr const char* c_Chams[] = { "Work", "Waiting (pause, loading)", "Failed, can try again", "Wrong game version" };
    static constexpr const char* c_ChamsNotes[] = {
        "", "waiting for the game to go on", "not working, tick to try again: the game's glow drawing is not the known one",
        "unavailable: another game build",
    };

    FakeGame() {
        Menu::Model& m = m_Model;
        m.m_AimFov = { 15.f, 2.f, 60.f };
        m.m_AimRange = { 50.f, 10.f, 200.f };
        m.m_HeadBone = true;
        m.m_BoneOffset = { 0.06f, -0.05f, 0.2f };
        m.m_HeadHeight = { 1.65f, 1.2f, 1.9f };
        m.m_LockSpeed = { 720.f, 60.f, 1440.f };
        m.m_Strength = { 0.4f, 0.05f, 0.5f };
        m.m_Lead = { 1.f, 0.f, 1.f };
        m.m_HardLock = true;
        m.m_AutoSwitch = true;
        m.m_RetargetDelay = { 0.15f, 0.f, 0.5f };
        m.m_Recoil = { 50, 0, 100 };
        m.m_EspDistance = { 60.f, 10.f, 200.f };
        m.m_SkeletonThickness = { 1, 1, 4 };
        m.m_SkeletonRange = { 40.f, 5.f, 100.f };
        m.m_HasChams = true;
        m.m_SpinSpeed = { 720.f, 90.f, 1800.f };
        m.m_LookDownAngle = { 60.f, 0.f, 80.f };
        m.m_Build = "AimAssist built " __DATE__ " " __TIME__ ", for HITMAN 3 3.300.1.0";
        SetColour(m.m_BoxColour, 1.f, 0.f, 0.f);
        SetColour(m.m_SkeletonColour, 1.f, 1.f, 1.f);
        SetColour(m.m_ChamsSeen, 0.10f, 0.85f, 0.30f);
        SetColour(m.m_ChamsHidden, 0.95f, 0.15f, 0.12f);
        ResetUi();
    }

    void ResetAccent() {
        constexpr float c_Red[3] = { 0.85f, 0.15f, 0.15f };
        std::copy_n(c_Red, 3, m_Model.m_Accent);
    }

    void ResetUi() {
        ResetAccent();
        m_Model.m_Opacity = { 0.95f, 0.5f, 1.f };
        m_Model.m_Scale = { 1.f, 0.75f, 1.5f };
        m_Model.m_Tracers = false;
        m_Model.m_ActiveTrack = 0;
        m_Model.m_ChamsRange = { 100.f, 5.f, 100.f };
    }

    // Before Menu::Draw: the texts and disabled states, as the game would set them.
    void Update() {
        Menu::Model& m = m_Model;
        m.m_CanTickAimbot = m_AimKeyBound;
        m.m_Problem = m.m_ProblemDetail = "";

        if (!m_AimKeyBound) {
            m.m_Problem = "aim key binding failed (see log)";
            m.m_ProblemDetail = "the aimbot can't run";
        }
        else if (m.m_Aimbot) {
            switch (m_Problem) {
                case 1:
                    m.m_Problem = "not ready: move the mouse sideways, then hold right mouse";
                    m.m_ProblemDetail = "close this menu first, the mouse hasn't been seen yet";
                    break;
                case 2:
                    m.m_Problem = "not ready: move the mouse sideways, then hold right mouse";
                    m.m_ProblemDetail = "close this menu first, it needs a little more sideways movement";
                    break;
                case 3:
                    m.m_Problem = "stopped: camera jumped";
                    break;
                case 4:
                    m.m_Problem = "no target";
                    break;
                default:
                    break;
            }
        }

        constexpr const char* c_Unavailable = "unavailable: made for HITMAN 3 3.300.1.0 only";
        constexpr const char* c_HookFailed = "MinHook failed, tick to try again (see the log)";
        m.m_CanTickSpin = m_Spin != 4;
        m.m_SpinNote = SpinNote(m.m_Spin, "on, but not spinning: the pose couldn't be read", c_Unavailable, c_HookFailed);
        m.m_LookDownNote =
            SpinNote(m.m_LookDown, "on, but not looking down: the pose couldn't be read", c_Unavailable, c_HookFailed);
        m.m_CanTickChams = m_Chams != 3;
        m.m_ChamsNote = c_ChamsNotes[m_Chams];
        m.m_RecoilProblem = m_RecoilSliderBroken ? "not applied: this gun's recoil data looks wrong (see the log)" : "";
        m.m_RecoilModeProblem = m_RecoilModesBroken ? "unavailable: the weapon hooks failed (see the log)" : "";
        m.m_Fps = m_Fps;
    }

    // After Menu::Draw. The two reset buttons are the only changes that aren't already in the model.
    void Apply() {
        if (m_Model.Changed(Menu::Control::ResetAccent)) {
            ResetAccent();
        }

        if (m_Model.Changed(Menu::Control::ResetUi)) {
            ResetUi();
        }
    }

private:
    static void SetColour(float (&p_Out)[4], float p_R, float p_G, float p_B) {
        p_Out[0] = p_R;
        p_Out[1] = p_G;
        p_Out[2] = p_B;
        p_Out[3] = 1.f;
    }

    const char* SpinNote(bool p_Ticked, const char* p_BadPose, const char* p_Unavailable, const char* p_HookFailed) const {
        switch (m_Spin) {
            case 1:
                return p_Ticked ? "on, waiting for 47 to be drawn" : "";
            case 2:
                return p_Ticked ? p_BadPose : "";
            case 3:
                return p_HookFailed;
            case 4:
                return p_Unavailable;
            default:
                return "";
        }
    }
};
