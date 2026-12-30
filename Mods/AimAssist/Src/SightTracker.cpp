#include "SightTracker.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include <Functions.h>
#include <Globals.h>
#include <Logging.h>
#include <Glacier/ZCameraEntity.h>
#include <Glacier/ZModule.h>
#include <Glacier/ZScene.h>

#include "AimAssist.h"

static_assert(SightTracker::c_MaxTracked == c_EspMaxTracers + 1);

namespace {
    constexpr uint32_t c_ActorVisibility = 13; // ERayLayer
    // Everyone is asked again within this and a frame, so about 100 ms. After a longer frame all are asked at once.
    constexpr float c_RefreshSeconds = 0.085f;
    constexpr int c_SettleUpdates = 15; // after a level change, as the chams
    constexpr auto c_LogGap = std::chrono::milliseconds(500);

    // A body is a capsule from the feet to the head joint.
    constexpr float c_BodyRadius = 0.25f;
    constexpr float c_StandingHead = 1.65f;
    // The line ends this far before the head, so somebody right behind it isn't in the way.
    constexpr float c_LineEnd = 0.25f;

    struct Line {
        SVector3 m_From;
        SVector3 m_To;
    };

    bool IsFinite(const SVector3& p) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    }

    Record::Vec3 ToVec3(const SVector3& p) {
        return { p.x, p.y, p.z };
    }

    bool IsScenePlaying() {
        const ZHitman5Module* s_Module = Globals::Hitman5Module;
        return s_Module && s_Module->m_pEntitySceneContext &&
            s_Module->m_pEntitySceneContext->m_LoadingStage == ESceneLoadingStage::eLoading_ScenePlaying;
    }

    float ClampedRatio(float p_Value, float p_Whole) {
        return p_Whole > 1e-6f ? std::clamp(p_Value / p_Whole, 0.f, 1.f) : 0.f;
    }

    // Seen from above. Rules out nearly everybody before the full test.
    bool IsFarBeside(const Line& p_Line, const SVector3& p_Foot) {
        const float s_AlongX = p_Line.m_To.x - p_Line.m_From.x, s_AlongY = p_Line.m_To.y - p_Line.m_From.y;
        const float s_ToX = p_Foot.x - p_Line.m_From.x, s_ToY = p_Foot.y - p_Line.m_From.y;
        const float t = ClampedRatio(s_ToX * s_AlongX + s_ToY * s_AlongY, s_AlongX * s_AlongX + s_AlongY * s_AlongY);
        const float s_X = s_ToX - s_AlongX * t, s_Y = s_ToY - s_AlongY * t;
        return s_X * s_X + s_Y * s_Y > c_BodyRadius * c_BodyRadius;
    }

    // Closest points of two segments: Ericson, Real-Time Collision Detection, 5.1.9.
    bool IsThroughBody(const Line& p_Line, const SVector3& p_Foot, const SVector3& p_Head) {
        const SVector3 s_Along = p_Line.m_To - p_Line.m_From, s_Body = p_Head - p_Foot, s_Between = p_Line.m_From - p_Foot;
        const float a = s_Along.Dot(s_Along), e = s_Body.Dot(s_Body), b = s_Along.Dot(s_Body);
        const float c = s_Along.Dot(s_Between), f = s_Body.Dot(s_Between);
        float s = ClampedRatio(b * f - c * e, a * e - b * b);
        const float t = ClampedRatio(b * s + f, e);
        s = ClampedRatio(b * t - c, a);
        const SVector3 s_Gap = s_Between + s_Along * s - s_Body * t;
        return s_Gap.Dot(s_Gap) < c_BodyRadius * c_BodyRadius;
    }

    // Sitting and crouching people are lower than they stand. One whose head can't be read counts as standing.
    bool IsInTheWay(const Line& p_Line, const ActorSample& p_Actor, BoneReader& p_Bones) {
        if (IsFarBeside(p_Line, p_Actor.m_Foot) ||
            !IsThroughBody(p_Line, p_Actor.m_Foot, p_Actor.m_Foot + SVector3(0.f, 0.f, c_StandingHead))) {
            return false;
        }

        SVector3 s_Head;
        BoneFail s_Why;
        return !p_Bones.TryGetHeadBone(p_Actor.m_Id, p_Actor.m_World, s_Head, s_Why) || IsThroughBody(p_Line, p_Actor.m_Foot, s_Head);
    }

    bool IsBehindSomebody(const ActorFrame& p_Actors, size_t p_Target, const SVector3& p_Camera, const SVector3& p_Head, BoneReader& p_Bones) {
        const SVector3 s_Way = p_Head - p_Camera;
        const float s_Length = std::sqrt(s_Way.Dot(s_Way));

        if (!(s_Length > c_LineEnd)) {
            return false;
        }

        const Line s_Line { p_Camera, p_Camera + s_Way * ((s_Length - c_LineEnd) / s_Length) };

        for (size_t i = 0; i < p_Actors.m_Count; ++i) {
            if (i != p_Target && IsInTheWay(s_Line, p_Actors.m_Actors[i], p_Bones)) {
                return true;
            }
        }

        return false;
    }
}

void SightTracker::OnSceneCleared() {
    m_SettleUpdates = c_SettleUpdates;
}

bool SightTracker::IsLevelReady() {
    if (!IsScenePlaying()) {
        m_SettleUpdates = c_SettleUpdates;
    }
    else if (m_SettleUpdates > 0) {
        --m_SettleUpdates;
    }

    return m_SettleUpdates == 0;
}

// Every update, not once: the collision manager can come and go.
bool SightTracker::CanCast(bool p_IsRightBuild) {
    const char* const s_Problem = m_Rays.FindProblem(m_ModuleBase, p_IsRightBuild);

    if (s_Problem != m_Problem) {
        m_Problem = s_Problem;
        Logger::Info("[Track] rays: {}", s_Problem ? s_Problem : "ok");
    }

    return !s_Problem;
}

void SightTracker::Update(const Request& p_Request, ActorFrame& p_Actors, BoneReader& p_Bones) {
    if (p_Request.m_Track == ActiveTrack::Off || !p_Actors.m_Valid || !IsLevelReady() || !CanCast(p_Bones.IsRightBuild())) {
        Forget();
        return;
    }

    const ZCameraEntity* s_Camera = Functions::GetCurrentCamera->Call();

    if (!s_Camera || !IsFinite(s_Camera->m_mTransform.Trans)) {
        Forget();
        return;
    }

    const View s_View { p_Actors, p_Bones, s_Camera->m_mTransform.Trans };
    const size_t s_LockedCount = Select(p_Request, p_Actors);
    const size_t s_Others = m_Count - s_LockedCount;
    ++m_Serial;

    if (s_LockedCount) {
        Entry& s_Locked = m_Entries[0];
        LogLocked(s_Locked, Ask(s_View, s_Locked), p_Request.m_Now);
    }

    const float s_Share = std::clamp(p_Request.m_FrameSeconds / c_RefreshSeconds, 0.f, 1.f);
    AskOldest(s_View, std::min(s_Others, static_cast<size_t>(std::ceil(static_cast<float>(s_Others) * s_Share))));

    if (m_Count) {
        m_Rays.Release();
    }

    for (size_t i = 0; i < m_Count; ++i) {
        p_Actors.m_Actors[m_Entries[i].m_Actor].m_Sight = m_Entries[i].m_Sight;
    }
}

// Builds this update's entries, the locked NPC first, with the results of those that were there before. Returns 1 with a
// locked NPC, else 0.
size_t SightTracker::Select(const Request& p_Request, const ActorFrame& p_Actors) {
    const auto s_Old = m_Entries;
    const auto s_OldEnd = s_Old.begin() + m_Count;
    m_Count = 0;

    const auto s_Add = [&](uint16_t p_Actor) {
        const int32_t s_Id = p_Actors.m_Actors[p_Actor].m_RuntimeId;
        const auto s_Known = std::find_if(s_Old.begin(), s_OldEnd, [&](const Entry& e) { return e.m_Id == s_Id; });
        Entry& s_Entry = m_Entries[m_Count++];
        s_Entry = s_Known == s_OldEnd ? Entry { s_Id } : *s_Known;
        s_Entry.m_Actor = p_Actor;
    };

    std::array<uint16_t, c_EspMaxTargets> s_Order;
    size_t s_Count = 0;

    for (uint16_t i = 0; i < p_Actors.m_Count; ++i) {
        if (p_Request.m_LockedActor && p_Actors.m_Actors[i].m_Id == p_Request.m_LockedActor) {
            s_Add(i);
        }
        else {
            s_Order[s_Count++] = i;
        }
    }

    const size_t s_LockedCount = m_Count;

    if (p_Request.m_Track != ActiveTrack::Everyone) {
        return s_LockedCount;
    }

    if (s_Count > c_EspMaxTracers) {
        std::nth_element(s_Order.begin(), s_Order.begin() + c_EspMaxTracers, s_Order.begin() + s_Count, [&](uint16_t a, uint16_t b) {
            return p_Actors.m_Actors[a].m_PlayerDistanceSquared < p_Actors.m_Actors[b].m_PlayerDistanceSquared;
        });
        s_Count = c_EspMaxTracers;
    }

    std::for_each_n(s_Order.begin(), s_Count, s_Add);
    return s_LockedCount;
}

void SightTracker::AskOldest(const View& p_View, size_t p_Quota) {
    std::array<uint16_t, c_MaxTracked> s_Order;
    std::iota(s_Order.begin(), s_Order.begin() + m_Count, uint16_t { 0 });

    if (p_Quota < m_Count) {
        std::nth_element(s_Order.begin(), s_Order.begin() + p_Quota, s_Order.begin() + m_Count, [&](uint16_t a, uint16_t b) {
            return m_Entries[a].m_AskedAt < m_Entries[b].m_AskedAt;
        });
    }

    std::for_each_n(s_Order.begin(), p_Quota, [&](uint16_t i) { Ask(p_View, m_Entries[i]); });
}

SightTracker::Answer SightTracker::Ask(const View& p_View, Entry& p_Entry) {
    const Answer s_Answer = Look(p_View, p_Entry.m_Actor);
    p_Entry.m_Sight = s_Answer.m_Sight;
    p_Entry.m_AskedAt = m_Serial;
    return s_Answer;
}

SightTracker::Answer SightTracker::Look(const View& p_View, size_t p_Actor) {
    const ActorSample& s_Actor = p_View.m_Actors.m_Actors[p_Actor];
    SVector3 s_Head;
    BoneFail s_Why;

    if (!p_View.m_Bones.TryGetHeadBone(s_Actor.m_Id, s_Actor.m_World, s_Head, s_Why)) {
        return {};
    }

    const RayCaster::Hit s_Hit = m_Rays.Cast(ToVec3(p_View.m_Camera), ToVec3(s_Head), c_ActorVisibility);

    if (s_Hit.m_IsHit) {
        return { Sight::Hidden, "the level is in the way", s_Hit.m_Layer, s_Hit.m_Distance };
    }

    if (IsBehindSomebody(p_View.m_Actors, p_Actor, p_View.m_Camera, s_Head, p_View.m_Bones)) {
        return { Sight::Hidden, "somebody is in the way", -1, s_Hit.m_Distance };
    }

    return { Sight::Open, "open", -1, s_Hit.m_Distance };
}

// Says what decided the locked NPC's colour, when that changes. For the places where the colour looks wrong.
void SightTracker::LogLocked(const Entry& p_Entry, const Answer& p_Answer, std::chrono::steady_clock::time_point p_Now) {
    if ((p_Entry.m_Id == m_LoggedId && p_Answer.m_Reason == m_LoggedReason) || p_Now < m_NextLog) {
        return;
    }

    m_LoggedId = p_Entry.m_Id;
    m_LoggedReason = p_Answer.m_Reason;
    m_NextLog = p_Now + c_LogGap;
    Logger::Info("[Track] locked NPC {}: {}, layer {}, {:.1f} m", p_Entry.m_Id, p_Answer.m_Reason, p_Answer.m_Layer, p_Answer.m_Distance);
}
