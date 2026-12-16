#include "AimAssist.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <optional>

#include <IconsMaterialDesign.h>
#include <Functions.h>
#include <Globals.h>
#include <Logging.h>

#include <Glacier/ZActor.h>
#include <Glacier/ZCameraEntity.h>
#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZInputActionManager.h>
#include <Glacier/ZRender.h>
#include <Glacier/ZSpatialEntity.h>

namespace {
    constexpr size_t c_MaxActorRows = 15;
    constexpr size_t c_MaxNameLength = 128;
    constexpr float c_MinAxisLength = 1e-6f;
    constexpr auto c_SnapshotMaxAge = std::chrono::milliseconds(500);
    constexpr float c_ForwardMarkerDistance = 10.f;
    constexpr float c_MarkerNameOffset = 12.f;
    const SVector4 c_AliveColor(0.3f, 1.f, 0.3f, 1.f);
    const SVector4 c_DeadColor(1.f, 0.3f, 0.3f, 1.f);
    const SVector4 c_ForwardColor(1.f, 1.f, 0.f, 1.f);

    constexpr float c_EspMinDistance = 10.f;
    constexpr float c_EspMaxDistanceLimit = 200.f;
    constexpr float c_EspBoxHeight = 1.8f;
    constexpr float c_EspBoxWidthRatio = 0.45f;
    constexpr float c_EspMinBoxHeightPixels = 2.f;
    constexpr float c_EspMinPixelsPerMetre = 1e-3f;
    // A box is skipped if any corner re-projects further than this from its target pixel (review F2).
    constexpr float c_EspMaxCornerErrorPixels = 1.f;
    // Shorter than the probe's 0.5 s, so boxes from a mission's last update don't linger on a loading screen.
    constexpr auto c_EspFrameMaxAge = std::chrono::milliseconds(200);

    constexpr size_t c_ActionNameMaxLength = c_ActionNameCapacity - 1;
    constexpr auto c_LookStatsWindow = std::chrono::seconds(1);
    // u_ref needs this many non-zero frames of the horizontal look name before the nudge test can start.
    constexpr uint32_t c_URefMinSamples = 30;
    const ImVec4 c_HistoryNameColor(1.f, 0.85f, 0.2f, 1.f);

    // Analog names the SDK itself blocked while its menu had focus, 2022 to 2023 (commits e21cd642 and bc8862ac).
    constexpr std::string_view c_HistoryLookNames[] = {
        "eIAKBMLookHorizontal", "eIAKBMLookVertical", "TurnCamera", "TiltCamera",
        "eIAStickRightHorizontal_Analog", "eIAStickRightVertical_Analog", "AnalogRightX", "AnalogRightY",
    };
    constexpr std::string_view c_DefaultHorizontalName = "eIAKBMLookHorizontal";
    constexpr std::string_view c_DefaultVerticalName = "eIAKBMLookVertical";

    // Same grammar as FreeCam's bindings (FreeCam.cpp:136-140); mb2 is right mouse (FreeCam.cpp:628, "RMB" at :68).
    constexpr const char* c_AimKeyBindings = "AimAssistInput={AimAssistAimKey=hold(ms,mb2);};";

    // Any thread. Reads at most 47 bytes through the game's pointer, stopping at the first NUL (no strlen on it).
    // Bytes outside printable ASCII become '?', as in ReadActorName.
    ActionName CopyActionName(const char* p_Source) {
        ActionName s_Name;
        uint32_t s_Hash = 2166136261u;
        size_t s_Length = 0;

        while (s_Length < c_ActionNameMaxLength && p_Source[s_Length] != '\0') {
            const auto s_Byte = static_cast<unsigned char>(p_Source[s_Length]);
            const char s_Char = s_Byte >= 0x20 && s_Byte <= 0x7E ? static_cast<char>(s_Byte) : '?';

            s_Name.m_Chars[s_Length++] = s_Char;
            s_Hash = (s_Hash ^ static_cast<unsigned char>(s_Char)) * 16777619u;
        }

        s_Name.m_Length = static_cast<uint32_t>(s_Length);
        s_Name.m_Hash = s_Hash;

        return s_Name;
    }

    bool IsSameName(const ActionName& p_Left, const ActionName& p_Right) {
        return p_Left.m_Hash == p_Right.m_Hash && p_Left.m_Length == p_Right.m_Length &&
            std::memcmp(p_Left.m_Chars, p_Right.m_Chars, p_Left.m_Length) == 0;
    }

    // NaN never replaces the stored value: the comparison is false.
    void StoreMax(std::atomic<float>& p_Target, float p_Value) {
        float s_Current = p_Target.load(std::memory_order_relaxed);

        while (p_Value > s_Current &&
            !p_Target.compare_exchange_weak(s_Current, p_Value, std::memory_order_relaxed)) {}
    }

    bool IsHistoryLookName(std::string_view p_Name) {
        return std::ranges::find(c_HistoryLookNames, p_Name) != std::end(c_HistoryLookNames);
    }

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
    // Keeps printable ASCII only: the marker font (DrawText2D) has no other glyphs and no default character, and
    // DirectXTK throws on a missing glyph, which would crash the render thread on a garbage name.
    std::string ReadActorName(const ZActor& p_Actor) {
        const ZString& s_Name = p_Actor.m_sActorName;

        if (!s_Name.c_str()) {
            return {};
        }

        std::string s_Result(s_Name.c_str(), std::min<size_t>(s_Name.size(), c_MaxNameLength));
        std::ranges::replace_if(
            s_Result,
            [](char p_Char) {
                const auto s_Byte = static_cast<unsigned char>(p_Char);
                return s_Byte < 0x20 || s_Byte > 0x7E;
            },
            '?'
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

    std::optional<SVector3> ReadPlayerPosition() {
        const auto s_Player = SDK()->GetLocalPlayer();

        if (!s_Player) {
            return std::nullopt;
        }

        const auto* s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();

        if (!s_Spatial || !IsFinite(s_Spatial->m_mTransform.Trans)) {
            return std::nullopt;
        }

        return s_Spatial->m_mTransform.Trans;
    }

    static_assert(
        sizeof(decltype(ZActorManager::m_activatedActors)::m_data) / sizeof(TEntityRef<ZActor>) == c_EspMaxTargets,
        "EspFrame must hold the whole actor array"
    );

    // Game thread. One pass over the activated actors, in array order, keeping every alive one in range; the box cap
    // is applied when drawing. Squared distance to the player comes before the IsAlive call. No player, camera or
    // valid actor array: empty frame.
    void CollectEspTargets(float p_MaxDistance, EspFrame& p_Frame) {
        const std::optional<SVector3> s_PlayerPosition = ReadPlayerPosition();
        const ZActorManager* s_Manager = Globals::ActorManager;

        if (!s_PlayerPosition || !Functions::GetCurrentCamera->Call() || !s_Manager) {
            return;
        }

        const auto& s_Actors = s_Manager->m_activatedActors;
        const size_t s_ActorCount = s_Actors.size();

        if (s_ActorCount > s_Actors.capacity()) {
            return;
        }

        const float s_MaxDistanceSquared = p_MaxDistance * p_MaxDistance;

        for (size_t i = 0; i < s_ActorCount && p_Frame.m_Count < p_Frame.m_FootPositions.size(); ++i) {
            const auto& s_Entry = s_Actors[i];
            const ZSpatialEntity* s_Spatial = FindActorSpatial(s_Entry);

            // FindActorSpatial returns null when the entry's ZActor pointer is null, so IsAlive below has an actor.
            if (!s_Spatial || !IsFinite(s_Spatial->m_mTransform.Trans)) {
                continue;
            }

            const SVector3 s_Position = s_Spatial->m_mTransform.Trans;
            const SVector3 s_Offset = s_Position - *s_PlayerPosition;

            if (s_Offset.Dot(s_Offset) > s_MaxDistanceSquared || !s_Entry.m_pInterfaceRef->IsAlive()) {
                continue;
            }

            p_Frame.m_FootPositions[p_Frame.m_Count++] = s_Position;
        }
    }

    std::string FormatVector(const SVector3& p_Vector) {
        return std::format("({:.2f}, {:.2f}, {:.2f})", p_Vector.x, p_Vector.y, p_Vector.z);
    }

    std::optional<SVector2> ProjectToScreen(const SVector3& p_WorldPosition) {
        SVector2 s_Screen;

        if (!SDK()->WorldToScreen(p_WorldPosition, s_Screen)) {
            return std::nullopt;
        }

        return s_Screen;
    }

    std::string FormatScreen(const std::optional<SVector2>& p_Screen) {
        if (!p_Screen) {
            return "off-screen";
        }

        return std::format("({:.0f}, {:.0f})", p_Screen->x, p_Screen->y);
    }

    SVector3 ForwardMarkerPosition(const ProbeSnapshot& p_Snapshot) {
        return p_Snapshot.m_CameraPosition + p_Snapshot.m_CameraForward * c_ForwardMarkerDistance;
    }

    // Render thread. m22 of a perspective projection is cot(fovY / 2). This is the matrix WorldToScreen projects
    // with (DirectXTKRenderer.cpp:118-121), so it is the FOV the markers are drawn with.
    std::optional<float> ReadRenderFovYDeg() {
        const ZRenderManager* s_RenderManager = Globals::RenderManager;

        if (!s_RenderManager || !s_RenderManager->m_pDevice) {
            return std::nullopt;
        }

        const float s_YScale = s_RenderManager->m_pDevice->m_Constants.cameraViewToClip.m22;

        if (!std::isfinite(s_YScale) || s_YScale <= 0.f) {
            return std::nullopt;
        }

        return 2.f * std::atan(1.f / s_YScale) * 180.f / std::numbers::pi_v<float>;
    }

    void AppendCameraLines(const ProbeSnapshot& p_Snapshot, std::vector<std::string>& p_Lines) {
        if (!p_Snapshot.HasCamera()) {
            p_Lines.push_back(std::format("Camera: {}", p_Snapshot.m_CameraProblem));
            return;
        }

        const ImVec2 s_DisplaySize = ImGui::GetIO().DisplaySize;

        p_Lines.push_back("Camera position: " + FormatVector(p_Snapshot.m_CameraPosition));
        p_Lines.push_back(
            std::format(
                "Camera forward: {} (raw |Z| {:.3f}, det {:.3f})",
                FormatVector(p_Snapshot.m_CameraForward),
                p_Snapshot.m_CameraZAxisLength,
                p_Snapshot.m_CameraDeterminant
            )
        );
        p_Lines.push_back(
            std::format(
                "Point 10 m ahead projects to {}, window centre ({:.0f}, {:.0f})",
                FormatScreen(ProjectToScreen(ForwardMarkerPosition(p_Snapshot))),
                s_DisplaySize.x / 2.f,
                s_DisplaySize.y / 2.f
            )
        );
    }

    std::string DescribeActorCounts(const ProbeSnapshot& p_Snapshot) {
        if (!p_Snapshot.m_HasActorManager) {
            return "Actors: no actor data";
        }

        return std::format(
            "Actors: m_activatedActors size {}, NextActorId {}, valid {}, skipped {}",
            p_Snapshot.m_ActorArraySize,
            p_Snapshot.m_NextActorId,
            p_Snapshot.m_ValidActorCount,
            p_Snapshot.m_SkippedActorCount
        );
    }

    std::vector<std::string> DescribeSummary(const ProbeSnapshot& p_Snapshot) {
        std::vector<std::string> s_Lines;

        s_Lines.push_back(
            p_Snapshot.IsLive() ? "Status: live" : "Status: no game update for 0.5 s (main menu, loading or paused)"
        );
        s_Lines.push_back(
            p_Snapshot.m_HasPlayer ? "Player: " + FormatVector(p_Snapshot.m_PlayerPosition) : "Player: no player"
        );

        AppendCameraLines(p_Snapshot, s_Lines);

        const auto s_FovYDeg = ReadRenderFovYDeg();
        s_Lines.push_back(
            s_FovYDeg ? std::format("Vertical FOV (render projection): {:.1f} deg", *s_FovYDeg)
                      : "Vertical FOV: unavailable"
        );
        s_Lines.push_back(DescribeActorCounts(p_Snapshot));

        return s_Lines;
    }

    struct ActorRowText {
        std::string m_Name;
        std::string m_State;
        std::string m_Position;
        std::string m_Distance;
        std::string m_Screen;
    };

    // Spec: without a camera, distance and screen data are skipped.
    ActorRowText DescribeActor(const ProbeActorRow& p_Row, bool p_HasCamera) {
        return {
            p_Row.m_Name.empty() ? "<empty>" : p_Row.m_Name,
            p_Row.m_IsAlive ? "alive" : "dead",
            FormatVector(p_Row.m_Position),
            p_HasCamera ? std::format("{:.2f}", p_Row.m_Distance) : "-",
            p_HasCamera ? FormatScreen(ProjectToScreen(p_Row.m_Position)) : "-"
        };
    }

    void DrawActorTable(const ProbeSnapshot& p_Snapshot) {
        if (p_Snapshot.m_NearestActors.empty()) {
            ImGui::TextUnformatted("Nearest actors: none");
            return;
        }

        ImGui::TextUnformatted(
            p_Snapshot.HasCamera() ? "Nearest actors, by distance to camera:" : "Actors (no camera, array order):"
        );

        if (!ImGui::BeginTable(
            "AimAssistActors", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit
        )) {
            return;
        }

        for (const char* s_Header : { "Name", "State", "Position (m)", "Distance (m)", "Screen (px)" }) {
            ImGui::TableSetupColumn(s_Header);
        }

        ImGui::TableHeadersRow();

        for (const ProbeActorRow& s_Row : p_Snapshot.m_NearestActors) {
            const ActorRowText s_Text = DescribeActor(s_Row, p_Snapshot.HasCamera());

            ImGui::TableNextRow();

            for (const std::string* s_Cell : {
                     &s_Text.m_Name, &s_Text.m_State, &s_Text.m_Position, &s_Text.m_Distance, &s_Text.m_Screen
                 }) {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s_Cell->c_str());
            }
        }

        ImGui::EndTable();
    }

    void LogSnapshot(const ProbeSnapshot& p_Snapshot) {
        Logger::Info("[AimAssist] ---- probe snapshot ----");

        for (const std::string& s_Line : DescribeSummary(p_Snapshot)) {
            Logger::Info("[AimAssist] {}", s_Line);
        }

        if (p_Snapshot.m_NearestActors.empty()) {
            Logger::Info("[AimAssist] Nearest actors: none");
        }

        for (const ProbeActorRow& s_Row : p_Snapshot.m_NearestActors) {
            const ActorRowText s_Text = DescribeActor(s_Row, p_Snapshot.HasCamera());

            Logger::Info(
                "[AimAssist] {} | {} | pos {} | dist {} | screen {}",
                s_Text.m_Name, s_Text.m_State, s_Text.m_Position, s_Text.m_Distance, s_Text.m_Screen
            );
        }
    }

    void DrawProbeWindow(const ProbeSnapshot& p_Snapshot) {
        for (const std::string& s_Line : DescribeSummary(p_Snapshot)) {
            ImGui::TextUnformatted(s_Line.c_str());
        }

        if (ImGui::Button("Dump snapshot to log")) {
            LogSnapshot(p_Snapshot);
        }

        ImGui::Separator();
        DrawActorTable(p_Snapshot);
    }

    // ZString(std::string_view) only points at our NUL-terminated characters. Passing a string literal straight to
    // DrawText2D would pick the allocating ZString constructor, which uses the game's allocator.
    void DrawScreenText(
        IRenderer* p_Renderer, const std::string& p_Text, const SVector2& p_Position, const SVector4& p_Color,
        TextAlignment p_VerticalAlignment
    ) {
        p_Renderer->DrawText2D(
            ZString(std::string_view(p_Text)), p_Position, p_Color, 0.f, 1.f, TextAlignment::Center,
            p_VerticalAlignment
        );
    }

    void DrawActorMarker(IRenderer* p_Renderer, const ProbeActorRow& p_Row) {
        const auto s_Screen = ProjectToScreen(p_Row.m_Position);

        if (!s_Screen) {
            return;
        }

        const SVector4& s_Color = p_Row.m_IsAlive ? c_AliveColor : c_DeadColor;
        const SVector2 s_NamePosition(s_Screen->x, s_Screen->y + c_MarkerNameOffset);

        DrawScreenText(p_Renderer, "+", *s_Screen, s_Color, TextAlignment::Middle);
        DrawScreenText(p_Renderer, p_Row.m_Name, s_NamePosition, s_Color, TextAlignment::Top);
    }

    struct RenderCameraAxes {
        SVector3 m_Right;
        SVector3 m_Up;
    };

    // Render thread. DirectXTKRenderer::OnPresent builds the WorldToScreen view matrix from these same constants
    // (DirectXTKRenderer.cpp:104-121) just before it calls OnDraw3D.
    std::optional<RenderCameraAxes> ReadRenderCameraAxes() {
        const ZRenderManager* s_RenderManager = Globals::RenderManager;

        if (!s_RenderManager || !s_RenderManager->m_pDevice) {
            return std::nullopt;
        }

        const SVector3 s_Right = s_RenderManager->m_pDevice->m_Constants.cameraRight;
        const SVector3 s_Up = s_RenderManager->m_pDevice->m_Constants.cameraUp;

        if (!IsFinite(s_Right) || !IsFinite(s_Up)) {
            return std::nullopt;
        }

        return RenderCameraAxes { s_Right, s_Up };
    }

    // The plane through m_Origin spanned by the render camera's right and up axes. The view matrix maps those axes
    // to view x and y, so the whole plane has the origin's view depth and the projection on it is linear: 1 m along
    // right moves the pixel by m_PixelsPerMetreRight in x, 1 m along up by m_PixelsPerMetreUp in y. ToWorld inverts
    // that. A line between two points on the plane projects to the straight line between their pixels.
    struct ScreenPlane {
        SVector3 m_Origin;
        SVector2 m_OriginPixel;
        RenderCameraAxes m_Axes;
        float m_PixelsPerMetreRight;
        float m_PixelsPerMetreUp;

        SVector3 ToWorld(float p_X, float p_Y) const {
            return m_Origin + m_Axes.m_Right * ((p_X - m_OriginPixel.x) / m_PixelsPerMetreRight) +
                m_Axes.m_Up * ((p_Y - m_OriginPixel.y) / m_PixelsPerMetreUp);
        }
    };

    std::optional<ScreenPlane> MakeScreenPlane(
        const SVector3& p_Origin, const SVector2& p_OriginPixel, const RenderCameraAxes& p_Axes
    ) {
        SVector2 s_RightPixel;
        SVector2 s_UpPixel;

        if (!SDK()->WorldToScreen(p_Origin + p_Axes.m_Right, s_RightPixel) ||
            !SDK()->WorldToScreen(p_Origin + p_Axes.m_Up, s_UpPixel)) {
            return std::nullopt;
        }

        const float s_PixelsPerMetreRight = s_RightPixel.x - p_OriginPixel.x;
        const float s_PixelsPerMetreUp = s_UpPixel.y - p_OriginPixel.y;

        // Written so that NaN fails too.
        if (!(std::fabs(s_PixelsPerMetreRight) > c_EspMinPixelsPerMetre) ||
            !(std::fabs(s_PixelsPerMetreUp) > c_EspMinPixelsPerMetre)) {
            return std::nullopt;
        }

        return ScreenPlane { p_Origin, p_OriginPixel, p_Axes, s_PixelsPerMetreRight, s_PixelsPerMetreUp };
    }

    // ReadRenderCameraAxes reads the camera constants after the SDK built WorldToScreen's view matrix from them. If the
    // game changed them in between, the plane is off and the corners miss their pixels. DrawLine3D rasterises with
    // the same matrices as WorldToScreen, so re-projecting a corner shows where it really lands. Euclidean distance,
    // written so that NaN fails too.
    bool LandsOnPixel(const SVector3& p_Corner, const SVector2& p_Pixel) {
        SVector2 s_Projected;

        if (!SDK()->WorldToScreen(p_Corner, s_Projected)) {
            return false;
        }

        const float s_DeltaX = s_Projected.x - p_Pixel.x;
        const float s_DeltaY = s_Projected.y - p_Pixel.y;

        return s_DeltaX * s_DeltaX + s_DeltaY * s_DeltaY <= c_EspMaxCornerErrorPixels * c_EspMaxCornerErrorPixels;
    }

    // Units are metres and world Z is up: the probe dump on 3.300.1.0 has actor positions at foot level and the camera
    // 1.74 m above the player's position on Z. Foot = actor position, head = foot + 1.8 m on Z. WorldToScreen gives
    // swapchain pixels, x right and y down. h = |y_foot - y_head|, w = 0.45 h, centred on the mean x of the two.
    // DirectXTK has no 2D line, so the edges are DrawLine3D calls between points on the foot's ScreenPlane.
    bool DrawEspBox(
        IRenderer* p_Renderer, const SVector3& p_Foot, const RenderCameraAxes& p_Axes, const SVector4& p_Color
    ) {
        const SVector3 s_Head = p_Foot + SVector3(0.f, 0.f, c_EspBoxHeight);

        // WorldToScreen only fails behind the camera, so the frustum test is what skips off-screen actors. With both
        // points on screen, h can't exceed the screen height, which covers the spec's "h > 3 x screen height" skip.
        if (!p_Renderer->IsPointInsideViewFrustum(p_Foot) || !p_Renderer->IsPointInsideViewFrustum(s_Head)) {
            return false;
        }

        SVector2 s_FootPixel;
        SVector2 s_HeadPixel;

        if (!SDK()->WorldToScreen(p_Foot, s_FootPixel) || !SDK()->WorldToScreen(s_Head, s_HeadPixel)) {
            return false;
        }

        const float s_Height = std::fabs(s_FootPixel.y - s_HeadPixel.y);
        const std::optional<ScreenPlane> s_Plane = MakeScreenPlane(p_Foot, s_FootPixel, p_Axes);

        if (!(s_Height >= c_EspMinBoxHeightPixels) || !s_Plane) {
            return false;
        }

        const float s_HalfWidth = s_Height * c_EspBoxWidthRatio * 0.5f;
        const float s_CentreX = (s_FootPixel.x + s_HeadPixel.x) * 0.5f;
        const float s_Top = std::min(s_FootPixel.y, s_HeadPixel.y);
        const float s_Bottom = std::max(s_FootPixel.y, s_HeadPixel.y);

        const float s_Left = s_CentreX - s_HalfWidth;
        const float s_Right = s_CentreX + s_HalfWidth;
        const SVector2 s_CornerPixels[] = {
            { s_Left, s_Top }, { s_Right, s_Top }, { s_Right, s_Bottom }, { s_Left, s_Bottom }
        };
        SVector3 s_Corners[std::size(s_CornerPixels)];

        for (size_t i = 0; i < std::size(s_Corners); ++i) {
            s_Corners[i] = s_Plane->ToWorld(s_CornerPixels[i].x, s_CornerPixels[i].y);

            // No partial boxes in v1: a box that would be cut off at the left or right screen edge is skipped. So is a
            // box with a corner that misses its pixel, instead of being drawn skewed.
            if (!p_Renderer->IsPointInsideViewFrustum(s_Corners[i]) || !LandsOnPixel(s_Corners[i], s_CornerPixels[i])) {
                return false;
            }
        }

        for (size_t i = 0; i < std::size(s_Corners); ++i) {
            p_Renderer->DrawLine3D(s_Corners[i], s_Corners[(i + 1) % std::size(s_Corners)], p_Color, p_Color);
        }

        return true;
    }
}

AimAssist::~AimAssist() {
    const ZMemberDelegate<AimAssist, void(const SGameUpdateEvent&)> s_Delegate(this, &AimAssist::OnFrameUpdate);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);
}

// The SDK removes these detours when the mod unloads (ModLoader::UnloadMod, ClearDetoursWithContext).
void AimAssist::Init() {
    Hooks::ZInputAction_Analog->AddDetour(this, &AimAssist::ZInputAction_Analog);
}

void AimAssist::OnEngineInitialized() {
    const ZMemberDelegate<AimAssist, void(const SGameUpdateEvent&)> s_Delegate(this, &AimAssist::OnFrameUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);

    // Adds our own right-mouse action, the way FreeCam adds its keys (FreeCam.cpp:136-147). AddBindings is the SDK's
    // mechanism for this and writes the input manager's binding state; AddBindings dereferences these three globals.
    if (Globals::InputActionManager && Globals::InputActionManager_BindMem && Globals::InputActionManager_Seq) {
        m_AimKeyBound.store(ZInputActionManager::AddBindings(c_AimKeyBindings));
    }

    Logger::Info("[AimAssist] aim key binding (hold right mouse): {}", m_AimKeyBound.load() ? "added" : "failed");
}

void AimAssist::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_GPS_FIXED " AIM ASSIST PROBE")) {
        m_ShowWindow.store(!m_ShowWindow.load());
    }

    if (ImGui::Button(ICON_MD_CROP_FREE " BOX ESP")) {
        m_ShowEspWindow.store(!m_ShowEspWindow.load());
    }

    if (ImGui::Button(ICON_MD_MOUSE " AIM NUDGE TEST")) {
        m_ShowNudgeWindow.store(!m_ShowNudgeWindow.load());
    }
}

// Game thread. Every game pointer is read and dropped inside this call; only values leave it.
void AimAssist::OnFrameUpdate(const SGameUpdateEvent&) {
    const auto s_Now = std::chrono::steady_clock::now();

    HarvestLookInputs(s_Now);
    ReadAimKey();

    if (m_EspEnabled.load()) {
        UpdateEspFrame();
    }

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

void AimAssist::UpdateEspFrame() {
    EspFrame s_Frame;
    s_Frame.m_Time = std::chrono::steady_clock::now();

    CollectEspTargets(m_EspMaxDistance.load(), s_Frame);

    std::scoped_lock s_Lock(m_EspMutex);
    m_EspFrame = s_Frame;
}

// eUpdatePlayMode stops in menus, loading and pause, so an old snapshot means "no live data".
ProbeSnapshot AimAssist::CopyLiveSnapshot() {
    std::scoped_lock s_Lock(m_SnapshotMutex);

    if (std::chrono::steady_clock::now() - m_Snapshot.m_Time > c_SnapshotMaxAge) {
        return {};
    }

    return m_Snapshot;
}

// The settings live in atomics and behind m_EspMutex because the game and render threads read them.
void AimAssist::DrawEspWindow() {
    bool s_ShowWindow = true;

    ImGui::PushFont(SDK()->GetImGuiBlackFont());
    const bool s_IsExpanded = ImGui::Begin(ICON_MD_CROP_FREE " BOX ESP", &s_ShowWindow);
    ImGui::PushFont(SDK()->GetImGuiRegularFont());

    if (s_IsExpanded) {
        bool s_IsEnabled = m_EspEnabled.load();

        if (ImGui::Checkbox("ESP on", &s_IsEnabled)) {
            m_EspEnabled.store(s_IsEnabled);
        }

        if (s_IsEnabled) {
            ImGui::SameLine();
            ImGui::Text(
                "Alive NPCs in range: %zu, boxes drawn: %zu", m_EspTargetCount.load(), m_EspDrawnCount.load()
            );
        }

        float s_MaxDistance = m_EspMaxDistance.load();

        // A NaN cap would make every squared-distance test false, so IsAlive would run on every actor.
        if (ImGui::SliderFloat(
            "Max distance", &s_MaxDistance, c_EspMinDistance, c_EspMaxDistanceLimit, "%.0f m",
            ImGuiSliderFlags_AlwaysClamp
        ) && std::isfinite(s_MaxDistance)) {
            m_EspMaxDistance.store(s_MaxDistance);
        }

        float s_Color[4];

        {
            std::scoped_lock s_Lock(m_EspMutex);
            std::ranges::copy(m_EspColor, s_Color);
        }

        if (ImGui::ColorEdit4("Box colour", s_Color)) {
            std::scoped_lock s_Lock(m_EspMutex);
            std::ranges::copy(s_Color, m_EspColor);
        }
    }

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopFont();

    if (!s_ShowWindow) {
        m_ShowEspWindow.store(false);
    }
}

void AimAssist::OnDrawUI(bool p_HasFocus) {
    m_UiHasFocus.store(p_HasFocus);

    if (m_ShowEspWindow.load()) {
        DrawEspWindow();
    }

    if (m_ShowNudgeWindow.load()) {
        DrawNudgeWindow();
    }

    if (!m_ShowWindow.load()) {
        return;
    }

    const ProbeSnapshot s_Snapshot = CopyLiveSnapshot();
    bool s_ShowWindow = true;

    ImGui::PushFont(SDK()->GetImGuiBlackFont());
    const bool s_IsExpanded = ImGui::Begin(ICON_MD_GPS_FIXED " AIM ASSIST PROBE", &s_ShowWindow);
    ImGui::PushFont(SDK()->GetImGuiRegularFont());

    if (s_IsExpanded) {
        DrawProbeWindow(s_Snapshot);
    }

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopFont();

    if (!s_ShowWindow) {
        m_ShowWindow.store(false);
    }
}

// Render thread. ModSDK::OnPresent only runs OnDraw3D while the SDK UI is visible, so F11 hides the boxes too.
// ImGui draw lists would also hide with F11, and are faded to 30% alpha while the SDK panel is closed.
void AimAssist::DrawEspBoxes(IRenderer* p_Renderer) {
    if (!m_EspEnabled.load()) {
        return;
    }

    EspFrame s_Frame;
    SVector4 s_Color;

    {
        std::scoped_lock s_Lock(m_EspMutex);
        s_Frame = m_EspFrame;
        s_Color = SVector4(m_EspColor[0], m_EspColor[1], m_EspColor[2], m_EspColor[3]);
    }

    const bool s_IsLive = std::chrono::steady_clock::now() - s_Frame.m_Time <= c_EspFrameMaxAge;
    const std::optional<RenderCameraAxes> s_Axes = s_IsLive ? ReadRenderCameraAxes() : std::nullopt;
    size_t s_DrawnCount = 0;

    if (s_Axes) {
        // The cap counts boxes drawn, so actors off screen or behind the camera don't use up the slots.
        for (size_t i = 0; i < s_Frame.m_Count && s_DrawnCount < c_EspMaxBoxes; ++i) {
            s_DrawnCount += DrawEspBox(p_Renderer, s_Frame.m_FootPositions[i], *s_Axes, s_Color) ? 1 : 0;
        }
    }

    m_EspTargetCount.store(s_IsLive ? s_Frame.m_Count : 0);
    m_EspDrawnCount.store(s_DrawnCount);
}

// Markers are drawn here, not with ImGui, so projection and drawing share the renderer's swapchain pixel space.
void AimAssist::OnDraw3D(IRenderer* p_Renderer) {
    DrawEspBoxes(p_Renderer);

    if (!m_ShowWindow.load()) {
        return;
    }

    const ProbeSnapshot s_Snapshot = CopyLiveSnapshot();

    if (!s_Snapshot.HasCamera()) {
        return;
    }

    for (const ProbeActorRow& s_Row : s_Snapshot.m_NearestActors) {
        DrawActorMarker(p_Renderer, s_Row);
    }

    if (const auto s_ForwardScreen = ProjectToScreen(ForwardMarkerPosition(s_Snapshot))) {
        DrawScreenText(p_Renderer, "o", *s_ForwardScreen, c_ForwardColor, TextAlignment::Middle);
    }
}

// Runs on whatever thread calls ZInputAction::Analog (unknown). Reads only atomics, our own slot table and the
// action's name; calls no other game function and no ImGui. With "Find look inputs" off it returns at once and the
// game's call goes on untouched. Otherwise it returns the original value unchanged.
DEFINE_PLUGIN_DETOUR(AimAssist, float, ZInputAction_Analog, ZInputAction* th, int32_t controllerId) {
    if (!m_FindLookInputs.load(std::memory_order_acquire)) {
        return HookResult<float>(HookAction::Continue());
    }

    if (!th || !th->m_szName) {
        return HookResult<float>(HookAction::Continue());
    }

    const ActionName s_Name = CopyActionName(th->m_szName);
    const float s_Value = p_Hook->CallOriginal(th, controllerId);

    RecordLookInput(s_Name, s_Value);

    return HookResult<float>(HookAction::Return(), s_Value);
}

// Any thread. A name takes a slot on its first non-zero value, so the 64 slots go to names that ever moved. From
// then on every call is counted. NaN never claims a slot and never becomes the peak.
void AimAssist::RecordLookInput(const ActionName& p_Name, float p_Value) {
    const float s_Magnitude = std::fabs(p_Value);
    const int s_Slot = FindOrClaimLookSlot(p_Name, s_Magnitude > 0.f);

    if (s_Slot < 0) {
        return;
    }

    LookInputSlot& s_Entry = m_LookInputs[s_Slot];
    s_Entry.m_Calls.fetch_add(1, std::memory_order_relaxed);
    StoreMax(s_Entry.m_FramePeak, s_Magnitude);
}

// Any thread. Slots fill in order: an empty slot is claimed with one compare-exchange, and a slot another thread is
// still writing ends the search for this call. So a name never gets two slots and there are no gaps.
int AimAssist::FindOrClaimLookSlot(const ActionName& p_Name, bool p_MayClaim) {
    for (size_t i = 0; i < m_LookInputs.size(); ++i) {
        LookInputSlot& s_Slot = m_LookInputs[i];
        auto s_State = s_Slot.m_State.load(std::memory_order_acquire);

        if (s_State == LookInputSlotState::Empty) {
            if (!p_MayClaim) {
                return -1;
            }

            if (s_Slot.m_State.compare_exchange_strong(
                s_State, LookInputSlotState::Writing, std::memory_order_acquire
            )) {
                s_Slot.m_Name = p_Name;
                s_Slot.m_State.store(LookInputSlotState::Ready, std::memory_order_release);
                return static_cast<int>(i);
            }

            // Another thread claimed it first. s_State now holds its state.
        }

        if (s_State != LookInputSlotState::Ready) {
            return -1;
        }

        if (IsSameName(s_Slot.m_Name, p_Name)) {
            return static_cast<int>(i);
        }
    }

    if (p_MayClaim) {
        m_LookInputTableFull.store(true);
    }

    return -1;
}

// Any thread. Null for -1, out of range, or a slot that isn't ready.
const ActionName* AimAssist::FindReadyName(int p_Slot) const {
    if (p_Slot < 0 || p_Slot >= static_cast<int>(m_LookInputs.size())) {
        return nullptr;
    }

    const LookInputSlot& s_Slot = m_LookInputs[p_Slot];

    return s_Slot.m_State.load(std::memory_order_acquire) == LookInputSlotState::Ready ? &s_Slot.m_Name : nullptr;
}

// Game thread, every frame update. Takes the detour's counts since the last update ("one frame"), keeps one-second
// totals per name, publishes them once a second, and feeds u_ref from the chosen horizontal name.
void AimAssist::HarvestLookInputs(std::chrono::steady_clock::time_point p_Now) {
    const int s_HorizontalSlot = m_HorizontalChoice.load();
    const bool s_SampleURef = m_FindLookInputs.load();

    if (s_HorizontalSlot != m_URefSlot) {
        m_URefSlot = s_HorizontalSlot;
        m_URefSampleCount = 0;
        m_URefNextSample = 0;
        m_URef.store(0.f);
        m_URefSamplesUsed.store(0);
    }

    ++m_LookWindowFrames;
    const bool s_WindowDone = p_Now - m_LookWindowStart >= c_LookStatsWindow;

    for (size_t i = 0; i < m_LookInputs.size(); ++i) {
        LookInputSlot& s_Slot = m_LookInputs[i];

        // Slots fill in order and are never cleared, so the first one that isn't ready ends the list.
        if (s_Slot.m_State.load(std::memory_order_acquire) != LookInputSlotState::Ready) {
            break;
        }

        const float s_FramePeak = s_Slot.m_FramePeak.exchange(0.f, std::memory_order_relaxed);
        s_Slot.m_WindowCalls += s_Slot.m_Calls.exchange(0, std::memory_order_relaxed);
        s_Slot.m_WindowPeak = std::max(s_Slot.m_WindowPeak, s_FramePeak);

        if (s_SampleURef && static_cast<int>(i) == s_HorizontalSlot && s_FramePeak > 0.f) {
            AddURefSample(s_FramePeak);
        }

        ChooseDefaultName(static_cast<int>(i), s_Slot.m_Name);

        if (s_WindowDone) {
            s_Slot.m_CallsPerFrame.store(
                static_cast<float>(s_Slot.m_WindowCalls) / static_cast<float>(m_LookWindowFrames)
            );
            s_Slot.m_PeakLastSecond.store(s_Slot.m_WindowPeak);
            s_Slot.m_WindowCalls = 0;
            s_Slot.m_WindowPeak = 0.f;
        }
    }

    if (s_WindowDone) {
        m_LookWindowStart = p_Now;
        m_LookWindowFrames = 0;
    }
}

// Game thread. Picks the two eIAKBMLook* names the first time they are seen, unless a name was picked already.
void AimAssist::ChooseDefaultName(int p_Slot, const ActionName& p_Name) {
    int s_None = -1;

    if (p_Name.View() == c_DefaultHorizontalName) {
        m_HorizontalChoice.compare_exchange_strong(s_None, p_Slot);
    }
    else if (p_Name.View() == c_DefaultVerticalName) {
        m_VerticalChoice.compare_exchange_strong(s_None, p_Slot);
    }
}

// Game thread. u_ref = median of the last 128 non-zero per-frame |values| of the horizontal look name, so a few fast
// flicks don't move it. Fixed arrays, no allocation.
void AimAssist::AddURefSample(float p_Value) {
    m_URefSamples[m_URefNextSample] = p_Value;
    m_URefNextSample = (m_URefNextSample + 1) % m_URefSamples.size();
    m_URefSampleCount = std::min(m_URefSampleCount + 1, m_URefSamples.size());

    std::array<float, c_URefSampleCapacity> s_Sorted = m_URefSamples;
    const auto s_Middle = s_Sorted.begin() + m_URefSampleCount / 2;
    std::nth_element(s_Sorted.begin(), s_Middle, s_Sorted.begin() + m_URefSampleCount);

    m_URefSamplesUsed.store(static_cast<uint32_t>(m_URefSampleCount));
    m_URef.store(m_URefSampleCount >= c_URefMinSamples ? *s_Middle : 0.f);
}

// Game thread. Reads our right-mouse action only while the nudge window is open, so the window can show the key
// before any nudge is armed. Digital is called with our own ZInputAction, never with one of the game's.
bool AimAssist::ReadAimKey() {
    const bool s_Read = m_AimKeyBound.load() && m_ShowNudgeWindow.load();
    const bool s_Held = s_Read && Functions::ZInputAction_Digital->Call(&m_AimKeyAction, -1);

    m_AimKeyState.store(!s_Read ? AimKeyState::NotRead : s_Held ? AimKeyState::Held : AimKeyState::Released);

    return s_Held;
}

// Render thread. Lists every recorded name; picking one stores its slot index.
void AimAssist::DrawNameCombo(const char* p_Label, std::atomic<int>& p_Choice) {
    const int s_Choice = p_Choice.load();
    const ActionName* s_Current = FindReadyName(s_Choice);

    if (!ImGui::BeginCombo(p_Label, s_Current ? s_Current->m_Chars : "<pick a name>")) {
        return;
    }

    for (size_t i = 0; i < m_LookInputs.size(); ++i) {
        const ActionName* s_Name = FindReadyName(static_cast<int>(i));

        if (!s_Name) {
            break;
        }

        const bool s_IsSelected = static_cast<int>(i) == s_Choice;

        ImGui::PushID(static_cast<int>(i));

        if (ImGui::Selectable(s_Name->m_Chars, s_IsSelected)) {
            p_Choice.store(static_cast<int>(i));
        }

        if (s_IsSelected) {
            ImGui::SetItemDefaultFocus();
        }

        ImGui::PopID();
    }

    ImGui::EndCombo();
}

void AimAssist::DrawNudgeControls() {
    DrawNameCombo("Horizontal look name", m_HorizontalChoice);
    DrawNameCombo("Vertical look name", m_VerticalChoice);

    if (!m_AimKeyBound.load()) {
        ImGui::TextUnformatted("Aim key binding failed (see log): the nudge test can't run.");
        return;
    }

    switch (m_AimKeyState.load()) {
        case AimKeyState::Held:
            ImGui::TextUnformatted("Aim key (right mouse) held: yes");
            break;
        case AimKeyState::Released:
            ImGui::TextUnformatted("Aim key (right mouse) held: no");
            break;
        default:
            ImGui::TextUnformatted("Aim key (right mouse) held: not read (no game update)");
            break;
    }
}

// Render thread. Ready slot names never change, so they are read without a lock; everything else is atomics.
void AimAssist::DrawLookInputs() {
    bool s_Find = m_FindLookInputs.load();

    if (ImGui::Checkbox("Find look inputs", &s_Find)) {
        m_FindLookInputs.store(s_Find);
    }

    ImGui::TextUnformatted("Close the panel (Insert) before moving the mouse: while it has focus the game gets no input.");
    ImGui::TextUnformatted("Action names with a non-zero value in the last second (yellow: names from SDK history):");

    size_t s_Recorded = 0;
    size_t s_Listed = 0;

    if (ImGui::BeginTable(
        "AimAssistLookInputs", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit
    )) {
        for (const char* s_Header : { "Action name", "Calls per frame", "Peak |value|, last second" }) {
            ImGui::TableSetupColumn(s_Header);
        }

        ImGui::TableHeadersRow();

        for (const LookInputSlot& s_Slot : m_LookInputs) {
            if (s_Slot.m_State.load(std::memory_order_acquire) != LookInputSlotState::Ready) {
                break;
            }

            ++s_Recorded;
            const float s_Peak = s_Slot.m_PeakLastSecond.load();

            if (!(s_Peak > 0.f)) {
                continue;
            }

            ++s_Listed;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();

            if (IsHistoryLookName(s_Slot.m_Name.View())) {
                ImGui::TextColored(c_HistoryNameColor, "%s", s_Slot.m_Name.m_Chars);
            }
            else {
                ImGui::TextUnformatted(s_Slot.m_Name.m_Chars);
            }

            ImGui::TableNextColumn();
            ImGui::Text("%.1f", s_Slot.m_CallsPerFrame.load());
            ImGui::TableNextColumn();
            ImGui::Text("%.4g", s_Peak);
        }

        ImGui::EndTable();
    }

    if (s_Listed == 0) {
        ImGui::TextUnformatted("none");
    }

    ImGui::Text(
        "%zu of %zu name slots used%s", s_Recorded, m_LookInputs.size(),
        m_LookInputTableFull.load() ? ", table full: later names are not recorded" : ""
    );

    const ActionName* s_Horizontal = FindReadyName(m_HorizontalChoice.load());
    const float s_URef = m_URef.load();
    const uint32_t s_Samples = m_URefSamplesUsed.load();

    if (!s_Horizontal) {
        ImGui::TextUnformatted("u_ref: no horizontal look name picked yet.");
    }
    else if (s_URef > 0.f) {
        ImGui::Text(
            "u_ref: %.4g (median per-frame |value| of %s over its last %u moving frames)", s_URef,
            s_Horizontal->m_Chars, s_Samples
        );
    }
    else {
        ImGui::Text(
            "u_ref: not measured yet (%u of %u moving frames of %s). Move the mouse slowly left and right.", s_Samples,
            c_URefMinSamples, s_Horizontal->m_Chars
        );
    }

    if (ImGui::Button("Dump look inputs to log")) {
        LogLookInputs();
    }
}

// Render thread, on the dump button. Same reads as DrawLookInputs, but lists every recorded name.
void AimAssist::LogLookInputs() {
    Logger::Info("[AimAssist] ---- look inputs ----");
    Logger::Info(
        "[AimAssist] Find look inputs: {}, table full: {}", m_FindLookInputs.load() ? "on" : "off",
        m_LookInputTableFull.load() ? "yes" : "no"
    );

    size_t s_Recorded = 0;

    for (const LookInputSlot& s_Slot : m_LookInputs) {
        if (s_Slot.m_State.load(std::memory_order_acquire) != LookInputSlotState::Ready) {
            break;
        }

        ++s_Recorded;
        Logger::Info(
            "[AimAssist] look input {} | calls/frame {:.1f} | peak |value| last second {:.4g}{}", s_Slot.m_Name.View(),
            s_Slot.m_CallsPerFrame.load(), s_Slot.m_PeakLastSecond.load(),
            IsHistoryLookName(s_Slot.m_Name.View()) ? " | SDK history name" : ""
        );
    }

    Logger::Info("[AimAssist] {} of {} name slots used", s_Recorded, m_LookInputs.size());

    const ActionName* s_Horizontal = FindReadyName(m_HorizontalChoice.load());
    Logger::Info(
        "[AimAssist] u_ref {:.4g} from {} moving frames of {} (0 = not measured)", m_URef.load(),
        m_URefSamplesUsed.load(), s_Horizontal ? s_Horizontal->View() : std::string_view("<none>")
    );
}

void AimAssist::DrawNudgeWindow() {
    bool s_ShowWindow = true;

    ImGui::PushFont(SDK()->GetImGuiBlackFont());
    const bool s_IsExpanded = ImGui::Begin(ICON_MD_MOUSE " AIM NUDGE TEST", &s_ShowWindow);
    ImGui::PushFont(SDK()->GetImGuiRegularFont());

    if (s_IsExpanded) {
        DrawLookInputs();
        ImGui::Separator();
        DrawNudgeControls();
    }

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopFont();

    if (!s_ShowWindow) {
        m_ShowNudgeWindow.store(false);
    }
}

DEFINE_ZHM_PLUGIN(AimAssist);
