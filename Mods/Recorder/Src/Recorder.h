#pragma once

#include "Capture.h"
#include "RecordFormat.h"
#include "RecordWriter.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

#include "IPluginInterface.h"
#include "Glacier/SGameUpdateEvent.h"
#include "Glacier/ZInput.h"

// Records what happens in the game to a file, for the test lab. Reads only: it changes no input and writes no game memory.
// F5 starts and stops. F6, F7 and F8 mark the NPC nearest the crosshair as visible, hidden or partly visible.
class Recorder : public IPluginInterface {
public:
    ~Recorder() override;

    void Init() override;
    void OnEngineInitialized() override;
    void OnDraw3D(IRenderer* p_Renderer) override;

private:
    using Clock = std::chrono::steady_clock;

    enum Key { StartStop, MarkVisible, MarkHidden, MarkPartly, KeyCount };

    // A mark is kept until a frame with it is on its way to the file.
    struct PendingMark {
        Record::Mark m_Mark;
        bool m_HasTarget = false; // set by the first frame after the press, a dropped frame doesn't change it
    };

    // What the renderer drew last. Written on the render thread.
    struct RenderView {
        Record::Transform m_Camera; // right, up, forward, position
        float m_ProjectionX = 0.f;
        float m_ProjectionY = 0.f;
        uint32_t m_Frame = 0;
        Clock::time_point m_Time;
    };

    // What the sign shows. Written on the game thread.
    struct Sign {
        bool m_IsRecording = false;
        float m_Seconds = 0.f;
        uint64_t m_Bytes = 0;
        uint32_t m_Dropped = 0;
        uint32_t m_ErrorCode = 0;
        Record::Writer::State m_State = Record::Writer::State::Idle;
        const char* m_RaysProblem = nullptr;
        bool m_AreBonesFailing = false;
        std::array<char, 80> m_LastMark {};
        uint16_t m_Target = Record::c_NoNpc;
        Record::Vec3 m_TargetPosition;
    };

    void OnPlayUpdate(const SGameUpdateEvent& p_Event);
    void OnUpdate(const SGameUpdateEvent& p_Event);

    bool TakePress(Key p_Key);
    void Start();
    void Finish();
    void AddMark(Record::MarkKind p_Kind);
    void DropOldMarks();
    void AddMarksToFrame(const Capture::Target& p_Target);
    void ForgetKeptMarks();
    void TellLastMark(const Record::Mark& p_Mark);

    void BeginFrame(const SGameUpdateEvent& p_Event);
    void PushFrame();
    void UpdateSign();
    uint64_t MicrosSinceStart() const;

    RenderView ReadRenderView() const;
    void DrawSign(IRenderer* p_Renderer, const Sign& p_Sign) const;

    DECLARE_PLUGIN_DETOUR(Recorder, float, OnAnalog, ZInputAction* th, int32_t p_ControllerId);
    DECLARE_PLUGIN_DETOUR(Recorder, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnloadScene);

    // Game thread.
    Capture m_Capture;
    Record::Writer m_Writer;
    Record::Frame m_Frame;
    bool m_HasCapture = false; // m_Frame was filled by the play-mode update and isn't pushed yet
    std::array<bool, KeyCount> m_WasDown {};
    std::array<PendingMark, Record::c_MaxMarks> m_Marks {};
    size_t m_MarkCount = 0;
    Clock::time_point m_StartTime;
    Clock::time_point m_SignEnd;
    Capture::Target m_Target;
    int m_FramesWithoutBones = 0;
    Sign m_SignDraft;

    // Any thread.
    std::atomic<bool> m_IsRecording { false };
    std::atomic<bool> m_IsSignOn { false };
    std::atomic<int> m_SettleUpdates { 0 }; // left until the level is read again, set when the game clears its scene
    std::atomic<uint16_t> m_Scene { 0 };
    std::atomic<float> m_LookX { 0.f };
    std::atomic<float> m_LookY { 0.f };
    std::atomic<uint32_t> m_LookReadsX { 0 };
    std::atomic<uint32_t> m_LookReadsY { 0 };

    std::mutex m_SharedMutex; // held for a copy only
    RenderView m_RenderView;
    Sign m_Sign;
};

DECLARE_ZHM_PLUGIN(Recorder)
