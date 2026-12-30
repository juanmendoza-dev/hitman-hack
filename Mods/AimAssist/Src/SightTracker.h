#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

#include "Glacier/ZMath.h"

#include "BoneRead.h"
#include "RayCaster.h"

struct ActorFrame;

// Whose tracers show whether the head can be shot at. The menu's picker, in its order.
enum class ActiveTrack : uint8_t {
    Off,
    Aimed, // the aimbot's locked NPC only
    Everyone,
};

enum class Sight : uint8_t {
    Unknown, // not tracked, or the head or the ray couldn't be read
    Open,
    Hidden,
};

// Asks the game which heads the camera has a clear line to. Game thread only, from the play-mode update.
//
// Open means: the game's own "can an NPC see this" ray reaches the head, and no other NPC's body is on the way. That ray
// passes glass, and it passes people too, so the bodies are ours. Measured on recordings: docs/reviews/active-track-impl.md.
class SightTracker {
public:
    // The tracers' nearest, and the locked NPC when he isn't one of them.
    static constexpr size_t c_MaxTracked = 101;

    struct Request {
        ActiveTrack m_Track = ActiveTrack::Off;
        uintptr_t m_LockedActor = 0; // ActorSample::m_Id, 0 = nobody
        std::chrono::steady_clock::time_point m_Now;
        float m_FrameSeconds = 0.f;
    };

    void Init(uintptr_t p_ModuleBase) { m_ModuleBase = p_ModuleBase; }

    // Fills in m_Sight of the tracked actors.
    void Update(const Request& p_Request, ActorFrame& p_Actors, BoneReader& p_Bones);

    // While Update isn't called: the results get old.
    void Forget() { m_Count = 0; }
    // No rays until the next level has settled.
    void OnSceneCleared();

private:
    struct Entry {
        int32_t m_Id = 0; // ZActor::m_nActorRuntimeId
        uint16_t m_Actor = 0; // in this frame's ActorFrame
        Sight m_Sight = Sight::Unknown;
        uint64_t m_AskedAt = 0; // m_Serial, 0 = never
    };

    // What stands in the way, for the log.
    struct Answer {
        Sight m_Sight = Sight::Unknown;
        const char* m_Reason = "the head can't be read";
        int m_Layer = -1; // ECollidableLayer
        float m_Distance = 0.f;
    };

    // One update's view of the game.
    struct View {
        const ActorFrame& m_Actors;
        BoneReader& m_Bones;
        SVector3 m_Camera;
    };

    bool IsLevelReady();
    bool CanCast(bool p_IsRightBuild);
    size_t Select(const Request& p_Request, const ActorFrame& p_Actors);
    void AskOldest(const View& p_View, size_t p_Quota);
    Answer Ask(const View& p_View, Entry& p_Entry);
    Answer Look(const View& p_View, size_t p_Actor);
    void LogLocked(const Entry& p_Entry, const Answer& p_Answer, std::chrono::steady_clock::time_point p_Now);

    RayCaster m_Rays;
    uintptr_t m_ModuleBase = 0;
    const char* m_Problem = "not checked yet";
    int m_SettleUpdates = 0;
    uint64_t m_Serial = 0;

    std::array<Entry, c_MaxTracked> m_Entries; // rebuilt every update: who left, died or isn't tracked any more drops out
    size_t m_Count = 0;

    int32_t m_LoggedId = -1;
    const char* m_LoggedReason = nullptr;
    std::chrono::steady_clock::time_point m_NextLog;
};
