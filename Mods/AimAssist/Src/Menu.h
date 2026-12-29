#pragma once

#include <cstdint>

#include <imgui.h>

#include "MenuWidgets.h"

// The menu window, apart from the game: only imgui.h, so the mod and tools/menu-preview compile the same files. The
// caller fills a Model with the current values every frame, calls Draw, and applies only what Model::Changed reports.
// Writing the rest back could undo a change another thread made meanwhile (the panic key unticks the aimbot).
namespace Menu {
    enum class Tab : int {
        Aimbot = 0,
        Esp = 1,
        Misc = 2,
    };

    constexpr int c_TabCount = 3;

    enum class Control : int {
        Tab,
        Aimbot,
        AimFov,
        AimRange,
        HeadBone,
        BoneOffset,
        HeadHeight,
        LockSpeed,
        Strength,
        Lead,
        HardLock,
        AutoSwitch,
        RetargetDelay,
        Recoil,
        RecoilMode,
        Esp,
        Tracers,
        EspDistance,
        BoxColour,
        Skeleton,
        SkeletonColour,
        SkeletonThickness,
        SkeletonRange,
        Chams,
        ChamsSeen,
        ChamsHidden,
        Spin,
        SpinSpeed,
        LookDown,
        LookDownAngle,
        Accent,
        ResetAccent, // a button: the caller puts the default back
        Opacity,
        Scale,
        ResetUi, // a button: accent, opacity, scale and tracers
        Count,
    };

    template<typename T>
    struct Ranged {
        T m_Value {};
        T m_Min {};
        T m_Max {};
    };

    // Texts are never null, "" = nothing to say. They only have to live until Draw returns.
    struct Model {
        Fonts m_Fonts;
        Tab m_Tab = Tab::Aimbot;

        bool m_Aimbot = false;
        bool m_CanTickAimbot = true; // it can always be unticked
        const char* m_Problem = ""; // why the aimbot doesn't work
        const char* m_ProblemDetail = "";
        Ranged<float> m_AimFov;
        Ranged<float> m_AimRange;
        bool m_HeadBone = false;
        Ranged<float> m_BoneOffset;
        Ranged<float> m_HeadHeight;
        Ranged<float> m_LockSpeed;
        Ranged<float> m_Strength;
        Ranged<float> m_Lead;
        bool m_HardLock = false;
        bool m_AutoSwitch = false;
        Ranged<float> m_RetargetDelay;
        Ranged<int> m_Recoil;
        const char* m_RecoilProblem = "";
        int m_RecoilMode = 0; // 0 = always hit, 1 = wait
        const char* m_RecoilModeProblem = ""; // greys the picker

        bool m_Esp = false;
        bool m_Tracers = false;
        Ranged<float> m_EspDistance;
        float m_BoxColour[4] = {};
        bool m_Skeleton = false;
        float m_SkeletonColour[4] = {};
        Ranged<int> m_SkeletonThickness;
        Ranged<float> m_SkeletonRange;
        bool m_Chams = false;
        float m_ChamsSeen[4] = {};
        float m_ChamsHidden[4] = {};

        bool m_CanTickSpin = true; // both boxes
        bool m_Spin = false;
        const char* m_SpinNote = ""; // why it can't be used or isn't working
        Ranged<float> m_SpinSpeed;
        bool m_LookDown = false;
        const char* m_LookDownNote = "";
        Ranged<float> m_LookDownAngle;

        float m_Accent[3] = {}; // as picked; what is drawn stays within the readable brightness
        Ranged<float> m_Opacity;
        Ranged<float> m_Scale;
        const char* m_Fps = "";
        const char* m_Build = "";

        uint64_t m_Changes = 0; // set by Draw

        bool Changed(Control p_Control) const { return (m_Changes & Bit(p_Control)) != 0; }
        void MarkChanged(Control p_Control) { m_Changes |= Bit(p_Control); }

    private:
        static constexpr uint64_t Bit(Control p_Control) { return 1ull << static_cast<int>(p_Control); }
    };

    static_assert(static_cast<int>(Control::Count) <= 64);

    // Drafts, until one is picked.
    enum class Layout : int {
        Columns, // every setting of a page in two columns
        Gears, // the main settings on one page, the rest behind gears
        Pills, // one short column at a time
        Body, // the figure in the middle, every group of settings tied to the part it changes
    };

    // The parts of the figure that fade in and out.
    enum class Shown : int { Chams, Box, Tracer, Skeleton, HeadBend, AimPoint, Count };

    // What the menu remembers between frames. Fixed size.
    struct State {
        Layout m_Layout = Layout::Columns;
        ControlAnim m_Controls[static_cast<int>(Control::Count)];
        ControlAnim m_Gears[static_cast<int>(Control::Count)];
        ControlAnim m_Tabs[c_TabCount];
        ControlAnim m_Sections[3];
        int m_Section = 0; // the open pill
        float m_Figure[static_cast<int>(Shown::Count)] = {};
        float m_Yaw = -0.55f; // of the figure, radians
        float m_YawRest = 0.f; // seconds until it turns by itself again after a drag
        int m_LastFrame = -1;
        float m_Open = 0.f; // 0 to 1 since the menu opened
        float m_Content = 0.f; // 0 to 1 since the tab changed
        ImVec2 m_Position; // of the window, last frame
        float m_AppliedScale = 1.f; // follows the slider on release, so it doesn't move under the mouse
        bool m_ScaleHeld = false;
        bool m_PlacedOnScreen = false; // done once per launch, so the window can still be dragged anywhere
        bool m_Detached = false; // dragged out of the game window
        float m_PickedAccent[3] = { -1.f, -1.f, -1.f }; // the one m_Theme was worked out for
        Theme m_Theme;
    };

    // Render thread, only while the menu is open. Not calling it is what closes the menu.
    void Draw(Model& p_Model, State& p_State);
}
