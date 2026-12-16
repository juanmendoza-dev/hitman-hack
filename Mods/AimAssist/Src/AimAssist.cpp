#include "AimAssist.h"

#include <algorithm>
#include <cmath>

#include <IconsMaterialDesign.h>
#include <Functions.h>
#include <Globals.h>

#include <Glacier/ZActor.h>
#include <Glacier/ZCameraEntity.h>
#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZSpatialEntity.h>

namespace {
    constexpr size_t c_MaxActorRows = 15;
    constexpr size_t c_MaxNameLength = 128;
    constexpr float c_MinAxisLength = 1e-6f;
    constexpr auto c_SnapshotMaxAge = std::chrono::milliseconds(500);

    struct ActorCandidate {
        ZActor* m_Actor;
        SVector3 m_Position;
        float m_Distance;
    };

    bool IsFinite(const SVector3& p_Vector) {
        return std::isfinite(p_Vector.x) && std::isfinite(p_Vector.y) && std::isfinite(p_Vector.z);
    }

    // Transforms are read straight from ZSpatialEntity::m_mTransform. GetObjectToWorldMatrix() would call the
    // game's cache refresh when the dirty bit is set, which writes game memory; the cached value can lag one update.
    void ReadPlayer(ProbeSnapshot& p_Snapshot) {
        const auto s_Player = SDK()->GetLocalPlayer();

        if (!s_Player) {
            return;
        }

        const auto* s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();

        if (!s_Spatial) {
            return;
        }

        p_Snapshot.m_HasPlayer = true;
        p_Snapshot.m_PlayerPosition = s_Spatial->m_mTransform.Trans;
    }

    void ReadCamera(ProbeSnapshot& p_Snapshot) {
        // Conventions, read from the SDK source (not yet confirmed in-game):
        // - Units are metres. World Z is up: DebugMod.cpp:206-209 puts head labels at the top of the bounds on z.
        // - m_mTransform (SMatrix43) stores the object's local axes in world space as rows XAxis, YAxis, ZAxis plus
        //   Trans, applied to row vectors (SMatrix::WVectorTransform in ZMath.h).
        // - Camera local axes: X = right, Y = up, Z = backward, so forward = -ZAxis and up = +YAxis. Sources:
        //   ZMath.h:665-669 names the camera rows CameraRight, CameraUp, CameraBackward; DirectXTKRenderer.cpp:110-115
        //   builds the render camera-to-world matrix from rows right, up, -cameraFwd; Noclip.cpp:109 moves forward
        //   along -ZAxis (its "Up" alias).
        // - Right-handed: right x up = backward. ViewFrustum.cpp:30 rebuilds the projection with
        //   MatrixPerspectiveFovRH. The determinant of the 3x3 is shown: about +1 means a right-handed rotation.
        // - Assumes a finite matrix with a non-zero Z axis. Otherwise the camera is reported invalid for this update:
        //   no forward vector, no distances, and nothing is divided by a near-zero length.
        const ZCameraEntity* s_Camera = Functions::GetCurrentCamera->Call();

        if (!s_Camera) {
            return;
        }

        const SMatrix43& s_Transform = s_Camera->m_mTransform;
        const float s_ZAxisLength = s_Transform.ZAxis.Length();

        if (!IsFinite(s_Transform.XAxis) || !IsFinite(s_Transform.YAxis) || !IsFinite(s_Transform.ZAxis) ||
            !IsFinite(s_Transform.Trans) || !std::isfinite(s_ZAxisLength)) {
            p_Snapshot.m_CameraProblem = "camera matrix is not finite";
            return;
        }

        if (s_ZAxisLength < c_MinAxisLength) {
            p_Snapshot.m_CameraProblem = "camera Z axis has zero length";
            return;
        }

        p_Snapshot.m_CameraProblem = nullptr;
        p_Snapshot.m_CameraPosition = s_Transform.Trans;
        p_Snapshot.m_CameraForward = -s_Transform.ZAxis / s_ZAxisLength;
        p_Snapshot.m_CameraZAxisLength = s_ZAxisLength;
        p_Snapshot.m_CameraDeterminant = s_Transform.XAxis.Cross(s_Transform.YAxis).Dot(s_Transform.ZAxis);
    }

    // Reads m_sActorName by reference: copying a ZString bumps the game's refcount.
    std::string ReadActorName(const ZActor& p_Actor) {
        const ZString& s_Name = p_Actor.m_sActorName;

        if (!s_Name.c_str()) {
            return {};
        }

        std::string s_Result(s_Name.c_str(), std::min<size_t>(s_Name.size(), c_MaxNameLength));
        std::ranges::replace_if(
            s_Result, [](char p_Char) { return static_cast<unsigned char>(p_Char) < 0x20 || p_Char == 0x7F; }, '?'
        );

        return s_Result;
    }

    // Uses the entry's own entity ref instead of the GetID() virtual call.
    const ZSpatialEntity* FindActorSpatial(const TEntityRef<ZActor>& p_Entry) {
        if (!p_Entry.m_pInterfaceRef) {
            return nullptr;
        }

        return p_Entry.m_entityRef.QueryInterface<ZSpatialEntity>();
    }

    std::vector<ActorCandidate> FindActorCandidates(const ZActorManager& p_Manager, ProbeSnapshot& p_Snapshot) {
        const auto& s_Actors = p_Manager.m_activatedActors;
        const size_t s_Count = std::min(s_Actors.size(), s_Actors.capacity());

        std::vector<ActorCandidate> s_Candidates;
        s_Candidates.reserve(s_Count);

        for (size_t i = 0; i < s_Count; ++i) {
            const auto& s_Entry = s_Actors[i];
            const ZSpatialEntity* s_Spatial = FindActorSpatial(s_Entry);

            if (!s_Spatial || !IsFinite(s_Spatial->m_mTransform.Trans)) {
                ++p_Snapshot.m_SkippedActorCount;
                continue;
            }

            const SVector3 s_Position = s_Spatial->m_mTransform.Trans;
            const float s_Distance = p_Snapshot.HasCamera()
                                         ? (s_Position - p_Snapshot.m_CameraPosition).Length()
                                         : 0.f;

            s_Candidates.push_back({ s_Entry.m_pInterfaceRef, s_Position, s_Distance });
        }

        return s_Candidates;
    }

    void ReadActors(ProbeSnapshot& p_Snapshot) {
        const ZActorManager* s_Manager = Globals::ActorManager;

        if (!s_Manager) {
            return;
        }

        p_Snapshot.m_HasActorManager = true;
        p_Snapshot.m_ActorArraySize = s_Manager->m_activatedActors.m_nSize;

        if (Globals::NextActorId) {
            p_Snapshot.m_NextActorId = *Globals::NextActorId;
        }

        auto s_Candidates = FindActorCandidates(*s_Manager, p_Snapshot);
        const size_t s_RowCount = std::min(s_Candidates.size(), c_MaxActorRows);

        p_Snapshot.m_ValidActorCount = s_Candidates.size();

        if (p_Snapshot.HasCamera()) {
            std::ranges::partial_sort(
                s_Candidates, s_Candidates.begin() + s_RowCount,
                [](const ActorCandidate& a, const ActorCandidate& b) { return a.m_Distance < b.m_Distance; }
            );
        }

        for (size_t i = 0; i < s_RowCount; ++i) {
            const ActorCandidate& s_Candidate = s_Candidates[i];

            p_Snapshot.m_NearestActors.push_back(
                {
                    ReadActorName(*s_Candidate.m_Actor),
                    s_Candidate.m_Actor->IsAlive(),
                    s_Candidate.m_Position,
                    s_Candidate.m_Distance
                }
            );
        }
    }
}

AimAssist::~AimAssist() {
    const ZMemberDelegate<AimAssist, void(const SGameUpdateEvent&)> s_Delegate(this, &AimAssist::OnFrameUpdate);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);
}

void AimAssist::OnEngineInitialized() {
    const ZMemberDelegate<AimAssist, void(const SGameUpdateEvent&)> s_Delegate(this, &AimAssist::OnFrameUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);
}

void AimAssist::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_GPS_FIXED " AIM ASSIST PROBE")) {
        m_ShowWindow.store(!m_ShowWindow.load());
    }
}

// Game thread. Every game pointer is read and dropped inside this call; only values leave it.
void AimAssist::OnFrameUpdate(const SGameUpdateEvent&) {
    if (!m_ShowWindow.load()) {
        return;
    }

    ProbeSnapshot s_Snapshot;
    s_Snapshot.m_Time = std::chrono::steady_clock::now();

    ReadPlayer(s_Snapshot);
    ReadCamera(s_Snapshot);
    ReadActors(s_Snapshot);

    std::scoped_lock s_Lock(m_SnapshotMutex);
    m_Snapshot = std::move(s_Snapshot);
}

// eUpdatePlayMode stops in menus, loading and pause, so an old snapshot means "no live data".
ProbeSnapshot AimAssist::CopyLiveSnapshot() {
    std::scoped_lock s_Lock(m_SnapshotMutex);

    if (std::chrono::steady_clock::now() - m_Snapshot.m_Time > c_SnapshotMaxAge) {
        return {};
    }

    return m_Snapshot;
}

void AimAssist::OnDrawUI(bool) {
    if (!m_ShowWindow.load()) {
        return;
    }

    bool s_ShowWindow = true;

    ImGui::PushFont(SDK()->GetImGuiBlackFont());
    ImGui::Begin(ICON_MD_GPS_FIXED " AIM ASSIST PROBE", &s_ShowWindow);
    ImGui::PushFont(SDK()->GetImGuiRegularFont());

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopFont();

    if (!s_ShowWindow) {
        m_ShowWindow.store(false);
    }
}

DEFINE_ZHM_PLUGIN(AimAssist);
