// Plays a recording of the game (Mods/Recorder) into the real AimAssist.dll and writes down what the mod read and did.
// replay.py runs it, compares the result with the recording and explains it.
//
//   bench.exe <AimAssist.dll> <clip> <dump> [first=1] [last=500] [camera=recorded|mouse|steered] [aim=off|recorded|often]
//             [stored=1] [wide=1] [fault=shift|swap|gain|clear|slow|far|low]
//             [press=<first>-<last>] [gain=<degrees per unit>@<fov>] [uref=<units>] [kill=<npc>@<frame>] [lag=1|2] [dump=aim|shot]
//   bench.exe <AimAssist.dll> picture ...   the made-up scenes of picture_scenes.h
//
// camera=recorded  the camera is the clip's
// camera=mouse     the recorded mouse turns the camera through the model below, to show that the model is right
// camera=steered   what the game gets from the mod turns it through the same model
// aim=recorded     the aimbot's button is held when the user held the right mouse button, aim=often: also every few seconds
// stored=1         the mod starts with the gain it stored in the user's own game, else it has to measure one
// wide=1           ESP and skeletons as far as they go, instead of the mod's own settings
// fault=...        a planted mistake in the replay itself, which replay.py has to notice. slow, far and low make the aim worse, for scores.py
//
// For scores.py, which plays one press at a time:
// press=...        the aimbot's button is held in these frames and no others
// gain=, uref=     what the mod finds in its ini at the start. Without gain= it has to measure one
// kill=...         this NPC is dead from that frame on
// lag=2            what the game gets from the mod shows in the camera 2 frames later, not 1
// dump=aim         one AimOut per frame and nothing else
//
// For pictures.py:
// dump=shot        what is on the screen in the last frame, see shot.h, with the tracers on and the screen in the recording's shape
//
// Same stand-in game and fake clock as scenarios.cpp. NPCs only exist while the clip has them.
#include <algorithm>
#include <array>

#include "BoneRead.h" // first, as it is: an SDK function that turns public has another name in the DLL's imports
#define private public
#include "SkeletonEsp.h"
#undef private

#define SCENARIOS_ENTRY RunScenario
#include "scenarios.cpp"

#include "clip.h"

#include <deque>
#include <memory>

namespace {
    constexpr uint32_t Playing = Record::FrameFlag::Playing;

    struct Options {
        uint32_t m_First = 1, m_Last = UINT32_MAX;
        std::string m_Camera = "recorded", m_Aim = "off", m_Fault = "none";
        bool m_IsWide = false, m_HasStoredGain = false, m_IsAimDump = false, m_IsShotDump = false;
        uint32_t m_PressFrom = 0, m_PressTo = 0; // 0: no press of its own
        float m_Gain = 0.f, m_GainFov = 0.f, m_URef = 0.f; // 0: not in the ini
        uint32_t m_KillId = UINT32_MAX, m_KillFrom = 0;
        size_t m_Lag = 1;

        bool UsesAimbot() const { return m_Aim != "off" || m_PressFrom; }
    };

    // How an NPC's bones were given to the mod. Written to the dump, so nobody has to guess it from what the mod says.
    enum class Fed : uint8_t {
        Skeleton = 1,      // the recorded joints
        HeadOnly = 2,      // the recorded head over a made-up pelvis. No chest, so the mod can't take it for a skeleton
        SameFailure = 3,   // the recorded read failed, and the mod's fails for the same reason
        OtherFailure = 4,  // it failed for a reason that can't be staged. The mod gets a busy pose instead
    };

    enum StepFlag : uint8_t {
        UpdateRan = 1,
        CameraModelled = 2, // turned by the model, not the clip's
        CaughtUp = 4,       // camera=mouse only: the camera moved without the mouse, and was put back on the recorded one
        ViewHeld = 8,       // no recorded camera (pause, loading): the last one is still there
    };

    SVector3 ToGame(const Record::Vec3& v) { return { v.x, v.y, v.z }; }
    float Dot(const SVector3& a, const SVector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    SVector3 Cross(const SVector3& a, const SVector3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

    // ---- NPCs ----

    // The mod knows an NPC by address, so each recorded id keeps its own 64 KB for the whole replay.
    constexpr size_t c_MaxIds = 4096, c_NpcSize = 0x10000;
    constexpr size_t c_LockedMemory = 256u << 20;
    uint8_t* g_Pool = nullptr;
    std::array<Npc, c_MaxIds> g_Bodies;

    struct JointBone {
        int m_BoneId; // the game's, as BoneRead.cpp looks them up
        int m_Parent; // joint number, -1: the root
    };
    constexpr std::array<JointBone, Record::c_JointCount> c_JointBones { {
        { 1, -1 }, { 4, 0 }, { 5, 1 }, { 7, 2 }, { 25, 1 }, { 29, 4 }, { 33, 5 }, { 50, 1 }, { 54, 7 }, { 58, 8 },
        { 8, 0 }, { 12, 10 }, { 13, 11 }, { 16, 0 }, { 20, 13 }, { 21, 14 },
    } };
    constexpr size_t c_Pelvis = 0, c_Head = 3;
    constexpr uint16_t c_HeadAndPelvis = 1 << c_Head | 1 << c_Pelvis;
    constexpr float c_MadeUpTorso = 0.6f;   // metres, only for NPCs whose head is all there is
    constexpr float c_FarPelvis = 50.f;     // metres up: the mod calls that an implausible offset
    constexpr int c_NoBone = -1;

    void ShowBone(Npc& p_Npc, int p_BoneId, bool p_IsThere) { p_Npc.Node(p_BoneId)[1] = p_IsThere ? p_BoneId : c_NoBone; }

    // False when Windows won't keep the memory in place: a page that is moved out reads as unreadable, now and then.
    bool MakeBody(uint16_t p_Id) {
        static std::array<void*, 256> s_Table;
        s_Table.fill(reinterpret_cast<void*>(&IsAlive));
        Npc& s_Npc = g_Bodies[p_Id];
        auto* s_Memory = static_cast<uint8_t*>(VirtualAlloc(g_Pool + p_Id * c_NpcSize, c_NpcSize, MEM_COMMIT, PAGE_READWRITE));
        if (!s_Memory || !VirtualLock(s_Memory, c_NpcSize)) return false;
        s_Npc.m_Mem = s_Memory;
        s_Npc.Build(Posture::Standing);
        MakeEntity(s_Npc, g_EntityType);
        *reinterpret_cast<void**>(static_cast<IActor*>(reinterpret_cast<ZActor*>(s_Memory))) = s_Table.data();
        for (int i = 1; i < s_Npc.n; ++i) s_Npc.Pose()[i].m_Rot[0] = s_Npc.Pose()[i].m_Rot[1] = s_Npc.Pose()[i].m_Rot[2] = 0.f;
        for (int i = 1; i < s_Npc.n; ++i) s_Npc.Pose()[i].m_Rot[3] = 1.f;
        // The spine bones between the recorded joints add nothing, and the mod's second choices for chest and neck aren't there.
        for (const int i : { 2, 3, 6 }) std::fill_n(s_Npc.Pose()[i].m_Pos, 3, 0.f);
        ShowBone(s_Npc, 3, false);
        ShowBone(s_Npc, 6, false);
        return true;
    }

    // A world position in the axes the mod will turn it back with, whatever rounding did to them.
    SVector3 ToModel(const SMatrix43& w, const Record::Vec3& p_World) {
        const SVector3 s_Offset = ToGame(p_World) - w.Trans;
        const float s_Volume = Dot(w.XAxis, Cross(w.YAxis, w.ZAxis));
        return { Dot(s_Offset, Cross(w.YAxis, w.ZAxis)) / s_Volume, Dot(s_Offset, Cross(w.ZAxis, w.XAxis)) / s_Volume,
                 Dot(s_Offset, Cross(w.XAxis, w.YAxis)) / s_Volume };
    }

    void FeedJoints(Npc& p_Npc, const Record::Npc& p_Recorded) {
        std::array<SVector3, Record::c_JointCount> s_Model {};
        const uint16_t s_Joints = p_Recorded.m_Joints | c_HeadAndPelvis;
        for (size_t i = 0; i < s_Model.size(); ++i) s_Model[i] = ToModel(p_Npc.m_World, p_Recorded.m_Joint[i]);
        s_Model[c_Head] = ToModel(p_Npc.m_World, p_Recorded.m_HeadBone);
        if (!(p_Recorded.m_Joints >> c_Pelvis & 1)) s_Model[c_Pelvis] = s_Model[c_Head] - SVector3(0.f, 0.f, c_MadeUpTorso);

        for (size_t i = 0; i < s_Model.size(); ++i) {
            const auto [s_BoneId, s_Parent] = c_JointBones[i];
            const bool s_IsThere = s_Joints >> i & 1;
            const SVector3 s_ParentAt = s_Parent < 0 ? SVector3(0.f, 0.f, 0.f) : s_Model[s_Parent];
            if (!s_IsThere) s_Model[i] = s_ParentAt; // the joints below it hang on where its parent is
            const SVector3 s_Offset = s_Model[i] - s_ParentAt;
            float* s_Position = p_Npc.Pose()[p_Npc.RigOf(s_BoneId)].m_Pos;
            s_Position[0] = s_Offset.x, s_Position[1] = s_Offset.y, s_Position[2] = s_Offset.z;
            ShowBone(p_Npc, s_BoneId, s_IsThere);
        }
    }

    Fed FeedFailure(Npc& p_Npc, BoneFail p_Recorded) {
        if (p_Recorded == BoneFail::ImplausibleOffset) {
            p_Npc.Pose()[p_Npc.RigOf(c_JointBones[c_Pelvis].m_BoneId)].m_Pos[2] = c_FarPelvis;
            return Fed::SameFailure;
        }
        BreakBones(p_Npc, true);
        return p_Recorded == BoneFail::Busy ? Fed::SameFailure : Fed::OtherFailure;
    }

    Fed FeedBones(Npc& p_Npc, const Record::Npc& p_Recorded) {
        BreakBones(p_Npc, false);
        if (!p_Recorded.m_HasHead) return FeedFailure(p_Npc, static_cast<BoneFail>(p_Recorded.m_Head.m_HeadFail));
        FeedJoints(p_Npc, p_Recorded);
        return p_Recorded.m_Joints ? Fed::Skeleton : Fed::HeadOnly;
    }

    // Puts this NPC's recorded root and bones into the body of p_Id.
    std::optional<Fed> PlaceNpc(uint16_t p_Id, const Record::Npc& p_Recorded) {
        if (p_Id >= c_MaxIds || (!g_Bodies[p_Id].m_Mem && !MakeBody(p_Id))) return std::nullopt;
        Npc& s_Npc = g_Bodies[p_Id];
        s_Npc.m_World.XAxis = ToGame(p_Recorded.m_Root.m_X);
        s_Npc.m_World.YAxis = ToGame(p_Recorded.m_Root.m_Y);
        s_Npc.m_World.ZAxis = ToGame(p_Recorded.m_Root.m_Z);
        MoveTo(s_Npc, ToGame(p_Recorded.m_Root.m_Position));
        if (!(p_Recorded.m_Head.m_Flags & Record::NpcFlag::Alive)) Kill(s_Npc);
        const Fed s_Fed = FeedBones(s_Npc, p_Recorded);
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        auto& s_Entry = s_Active.data()[s_Active.m_nSize++];
        s_Entry.m_entityRef = RefOf(s_Npc);
        s_Entry.m_pInterfaceRef = reinterpret_cast<ZActor*>(s_Npc.m_Mem);
        return s_Fed;
    }

    uint16_t IdOf(uintptr_t p_Actor) { return static_cast<uint16_t>((p_Actor - reinterpret_cast<uintptr_t>(g_Pool)) / c_NpcSize); }

    // ---- The camera model ----

    struct Angles {
        double m_Yaw = 0., m_Pitch = 0.; // degrees
    };

    // Measured in the three clips of 2026-12-27: a unit of look input turns the camera by 0.06875 degrees at a vertical FOV
    // of 40, in proportion at others, one frame later. It never pitches past these two limits by itself.
    constexpr double c_TurnPerUnitAndFov = -0.06875 / 40.;
    constexpr double c_LowestPitch = -70., c_HighestPitch = 45.;
    constexpr double c_WrongGain = 1.1;
    // The camera keeps its place relative to a point over 47's root, in its own axes.
    const SVector3 c_Pivot(0.f, 0.f, 1.7f);
    // camera=mouse goes back to the recorded camera after more than this, in degrees: it wasn't the mouse that moved it.
    constexpr double c_Unexplained = 0.02;  // in one frame
    constexpr double c_MaxDrift = 0.05;     // added up, for a slow pan
    constexpr size_t c_OldOffset = 30;      // frames. camera=mouse takes the distance to 47 from then, not the answer itself

    Angles AnglesOf(const Record::Transform& p_Camera) {
        const auto& z = p_Camera.m_Z;
        constexpr double c_Degrees = 180. / 3.14159265358979;
        return { std::atan2(-z.y, -z.x) * c_Degrees, std::asin(std::clamp(-z.z, -1.f, 1.f)) * c_Degrees };
    }

    double FovOf(const Record::FrameHead& p_Head) { return 2. * std::atan(1. / p_Head.m_ProjectionY) * 180. / 3.14159265358979; }

    // A script may hold the camera past the limits: the mouse then can't push it further out, but doesn't snap it back.
    Angles Turn(const Angles& p_From, float p_LookX, float p_LookY, double p_Fov, double p_Gain = 1.) {
        const double s_PerUnit = c_TurnPerUnitAndFov * p_Fov * p_Gain;
        return { p_From.m_Yaw + s_PerUnit * p_LookX,
                 std::clamp(p_From.m_Pitch + s_PerUnit * p_LookY, std::min(c_LowestPitch, p_From.m_Pitch), std::max(c_HighestPitch, p_From.m_Pitch)) };
    }

    Angles Difference(const Angles& a, const Angles& b) { return { std::remainder(a.m_Yaw - b.m_Yaw, 360.), a.m_Pitch - b.m_Pitch }; }

    double Largest(const Angles& a) { return std::max(std::fabs(a.m_Yaw), std::fabs(a.m_Pitch)); }

    class CameraModel {
    public:
        explicit CameraModel(const Options& p_Options) :
            m_IsSteered(p_Options.m_Camera == "steered"), m_Gain(p_Options.m_Fault == "gain" ? c_WrongGain : 1.), m_Lag(p_Options.m_Lag) {}

        void Forget() {
            m_HasLast = false;
            m_Sent = {};
            m_Offsets.clear();
        }

        // The camera of this playing frame. True when it had to be put back on the recorded one.
        bool Step(const Record::FrameHead& p_Head) {
            const Angles s_Recorded = AnglesOf(p_Head.m_Camera);
            const double s_Fov = FovOf(p_Head);
            bool s_HasCaughtUp = false;

            if (m_HasLast) {
                const Angles s_Rest = Difference(s_Recorded, Turn(m_LastRecorded, m_RecordedX, m_RecordedY, s_Fov));
                m_Now = Turn(m_Now, m_Sent[m_Lag - 1].m_X, m_Sent[m_Lag - 1].m_Y, s_Fov, m_Gain);
                s_HasCaughtUp = !m_IsSteered && (Largest(s_Rest) > c_Unexplained || Largest(Difference(s_Recorded, m_Now)) > c_MaxDrift);
                // Recoil, cutscenes and the like. Steered: added to where the mod has turned the camera.
                if (m_IsSteered) m_Now = { m_Now.m_Yaw + s_Rest.m_Yaw, m_Now.m_Pitch + s_Rest.m_Pitch };
            }

            if (!m_HasLast || s_HasCaughtUp) m_Now = s_Recorded;
            m_LastRecorded = s_Recorded;
            m_HasLast = true;
            RememberOffset(p_Head);
            return s_HasCaughtUp;
        }

        // What the game read this frame: from the clip, and after the mod had its say.
        void TakeLook(const Record::FrameHead& p_Head, float p_GameX, float p_GameY) {
            m_RecordedX = p_Head.m_LookReadsX ? p_Head.m_LookX : 0.f;
            m_RecordedY = p_Head.m_LookReadsY ? p_Head.m_LookY : 0.f;
            m_Sent = { Look { p_GameX, p_GameY }, m_Sent[0] };
        }

        void Place(const Record::FrameHead& p_Head, float p_ScaleX, float p_ScaleY) const {
            const auto s_Yaw = static_cast<float>(m_Now.m_Yaw), s_Pitch = static_cast<float>(m_Now.m_Pitch);
            PlaceViewAt(s_Yaw, s_Pitch, SVector3(0.f, 0.f, 0.f), p_ScaleX, p_ScaleY); // for its axes
            const SMatrix43 s_Turned = CurrentCamera()->m_mTransform;
            const SVector3 o = m_IsSteered ? m_Offsets.back() : m_Offsets.front();
            const SVector3 s_Position = ToGame(p_Head.m_Player.m_Position) + c_Pivot + s_Turned.XAxis * o.x + s_Turned.YAxis * o.y + s_Turned.ZAxis * o.z;
            PlaceViewAt(s_Yaw, s_Pitch, s_Position, p_ScaleX, p_ScaleY);
        }

    private:
        struct Look {
            float m_X = 0.f, m_Y = 0.f;
        };

        void RememberOffset(const Record::FrameHead& p_Head) {
            const auto& c = p_Head.m_Camera;
            const SVector3 s_FromPivot = ToGame(c.m_Position) - ToGame(p_Head.m_Player.m_Position) - c_Pivot;
            m_Offsets.push_back({ Dot(s_FromPivot, ToGame(c.m_X)), Dot(s_FromPivot, ToGame(c.m_Y)), Dot(s_FromPivot, ToGame(c.m_Z)) });
            if (m_Offsets.size() > c_OldOffset + 1) m_Offsets.pop_front();
        }

        bool m_IsSteered;
        double m_Gain;
        size_t m_Lag;
        bool m_HasLast = false;
        Angles m_Now, m_LastRecorded;
        float m_RecordedX = 0.f, m_RecordedY = 0.f;
        std::array<Look, 2> m_Sent {}; // what the game got in the last frames, the newest first
        std::deque<SVector3> m_Offsets; // the camera's place from the pivot, in its own axes, oldest first
    };

    // ---- The dump ---- (replay.py has the same layouts)

#pragma pack(push, 1)
    struct StepOut {
        uint32_t m_Sequence;
        uint8_t m_Flags;
        uint8_t m_AimHeld;
        uint8_t m_AimbotPhase;
        uint8_t m_HeadSource;
        uint16_t m_TargetId;
        uint16_t m_Npcs;
        uint16_t m_Seen;
        uint16_t m_Figures;
        uint32_t m_SeenByProbe;
        uint32_t m_FailsSinceClear;
        uint32_t m_Lines;
        uint64_t m_LineHash;
        std::array<float, 3> m_CameraPosition, m_CameraForward, m_Player;
        std::array<float, 2> m_GameLook;
        std::array<float, 3> m_AimPoint;
        std::array<float, 3> m_Gain; // the mod's: degrees per unit to the side and up, and the FOV they are for. NaN: none yet
    };
    struct NpcOut {
        uint16_t m_Id;
        Fed m_Fed;
        uint8_t m_HeadFail; // of a head read by the mod's reader, compiled into this program
        std::array<float, 3> m_Head;
        uint8_t m_RayJoints; // 0: no ray was cast at it this frame
    };
    struct SeenOut {
        uint16_t m_Id;
        std::array<float, 3> m_Foot;
    };
    struct FigureOut {
        uint16_t m_Id;
        uint8_t m_Age;
        uint8_t m_WasRead; // this frame, else its pose or its failure is from an earlier one
        uint8_t m_LastRead;
        uint8_t m_IsDrawable;
        uint32_t m_Present;
        std::array<std::array<float, 3>, Record::c_JointCount> m_Joints;
    };
    // dump=aim. aim_score.py has the same layout.
    struct AimOut {
        uint32_t m_Sequence;
        uint8_t m_AimHeld;
        uint8_t m_AimbotPhase;
        uint16_t m_TargetId;
        std::array<float, 3> m_CameraPosition, m_CameraForward; // the stand-in game's own, not what the mod read
        std::array<float, 3> m_Gain; // as in StepOut
    };
#pragma pack(pop)

    // The Python side knows the phases by number.
    static_assert(static_cast<int>(AimbotPhase::Calibrating) == 2 && static_cast<int>(AimbotPhase::Tracking) == 3 &&
        static_cast<int>(AimbotPhase::Stopped) == 5, "the mod's phases have other numbers: update replay_aim.py and aim_score.py");

    std::array<float, 3> Numbers(const SVector3& v) { return { v.x, v.y, v.z }; }

    std::vector<uint8_t> g_Dump;
    template <class T>
    void Put(const T& p_Value) {
        const auto* s_Bytes = reinterpret_cast<const uint8_t*>(&p_Value);
        g_Dump.insert(g_Dump.end(), s_Bytes, s_Bytes + sizeof(T));
    }

    // ---- Playing ----

    bool g_FireHeld = false;

    bool ReplayDigital(ZInputAction* p_Action, int p_Controller) {
        return std::strcmp(p_Action->m_szName, "eIAKBMShoot") == 0 ? g_FireHeld : Digital(p_Action, p_Controller);
    }

    constexpr uint16_t c_Nobody = Record::c_NoNpc;
    // aim=often: the button is held for the last part of each round, whoever is in front of the camera then.
    constexpr double c_AimRound = 2.5, c_AimFrom = 0.8; // seconds
    constexpr float c_TooFar = 2.5f; // fault=far: the camera turns so much more than the mod asked for. It copes up to about 2.3

    class Replay {
    public:
        Replay(const Clip::File& p_Clip, const Options& p_Options) : m_Clip(p_Clip), m_Options(p_Options), m_Camera(p_Options) {}

        // What stopped it, empty when the whole range was played.
        std::string Run() {
            const auto& s_Chunks = m_Clip.Frames();
            for (size_t i = 0; i < s_Chunks.size(); ++i) {
                if (s_Chunks[i].m_Sequence < m_Options.m_First || s_Chunks[i].m_Sequence > m_Options.m_Last) continue;
                if (m_Played == 0 && !m_Clip.Read(s_Chunks[i], *m_Now)) return Unreadable(s_Chunks[i]);
                m_HasNext = i + 1 < s_Chunks.size();
                if (m_HasNext && !m_Clip.Read(s_Chunks[i + 1], *m_Next)) return Unreadable(s_Chunks[i + 1]);
                if (!Step(s_Chunks[i].m_Sequence)) return "an NPC has no room in memory, frame " + std::to_string(s_Chunks[i].m_Sequence);
                ++m_Played;
                std::swap(m_Before, m_Now);
                std::swap(m_Now, m_Next);
            }
            return m_Played ? "" : "no frames in that range";
        }

        int Played() const { return m_Played; }

    private:
        static std::string Unreadable(const Clip::FrameChunk& p_Chunk) { return "frame " + std::to_string(p_Chunk.m_Sequence) + " can't be read"; }

        bool Step(uint32_t p_Sequence) {
            const Record::FrameHead& s_Head = m_Now->m_Head;
            const bool s_IsPlaying = s_Head.m_Flags & Playing;
            m_Sequence = p_Sequence;
            g_Ticks = m_StartTicks + static_cast<int64_t>(s_Head.m_TimeMicros * (g_TicksPerSecond / 1e6));
            if (m_Played && s_Head.m_Scene != m_Before->m_Head.m_Scene) ClearScene();
            m_Flags = s_IsPlaying ? UpdateRan : ViewHeld;
            m_Fed.clear();
            if (s_IsPlaying && !PlaceNpcs()) return false;
            if (s_IsPlaying) PlaceCameraAndPlayer();
            HoldButtons();
            ReadLook();
            if (s_IsPlaying) RunUpdate();
            Draw();
            if (m_Options.m_IsShotDump) WriteShot();
            else if (m_Options.m_IsAimDump) WriteAim(p_Sequence);
            else WriteStep(p_Sequence);
            SayWhyItStopped(p_Sequence);
            return true;
        }

        void ClearScene() {
            if (m_Options.m_Fault != "clear") Hooks::ZEntitySceneContext_ClearScene->Call(nullptr, true);
            m_Camera.Forget();
        }

        bool PlaceNpcs() {
            const bool s_IsLate = m_Options.m_Fault == "shift" && m_Played && m_Before->m_Head.m_Flags & Playing;
            const Record::Frame& s_Frame = s_IsLate ? *m_Before : *m_Now;
            Globals::ActorManager->m_activatedActors.m_nSize = 0;
            g_Dead.clear();
            for (size_t i = 0; i < s_Frame.m_Head.m_NpcCount; ++i) {
                const bool s_IsSwapped = m_Options.m_Fault == "swap" && i < 2 && s_Frame.m_Head.m_NpcCount > 1;
                const auto s_Fed = PlaceNpc(s_Frame.m_Npcs[i].m_Head.m_Id, s_Frame.m_Npcs[s_IsSwapped ? 1 - i : i]);
                if (!s_Fed) return false;
                m_Fed.push_back(*s_Fed);
                const uint16_t s_Id = s_Frame.m_Npcs[i].m_Head.m_Id;
                if (s_Id == m_Options.m_KillId && m_Sequence >= m_Options.m_KillFrom) Kill(g_Bodies[s_Id]);
            }
            return true;
        }

        void PlaceCameraAndPlayer() {
            const Record::FrameHead& s_Head = m_Now->m_Head;
            g_HasCamera = s_Head.m_Flags & Record::FrameFlag::Camera;
            g_HasPlayer = s_Head.m_Flags & Record::FrameFlag::Player;
            g_Player.m_World.XAxis = ToGame(s_Head.m_Player.m_X);
            g_Player.m_World.YAxis = ToGame(s_Head.m_Player.m_Y);
            g_Player.m_World.ZAxis = ToGame(s_Head.m_Player.m_Z);
            MoveTo(g_Player, ToGame(s_Head.m_Player.m_Position));
            if (!g_HasCamera || !g_HasPlayer) return m_Camera.Forget();

            // The renderer's numbers are from the last picture, so this frame's projection is in the next one.
            const Record::FrameHead& s_Lens = m_HasNext && m_Next->m_Head.m_Flags & Record::FrameFlag::Render ? m_Next->m_Head : s_Head;
            if (m_Options.m_IsShotDump && s_Lens.m_ProjectionX > 0.f) g_Width = std::round(c_Height * s_Lens.m_ProjectionY / s_Lens.m_ProjectionX);
            if (m_Options.m_Camera == "recorded") {
                const auto& c = s_Head.m_Camera;
                const SVector3 s_Forward(-c.m_Z.x, -c.m_Z.y, -c.m_Z.z);
                PlaceView(ToGame(c.m_X), ToGame(c.m_Y), s_Forward, ToGame(c.m_Position), s_Lens.m_ProjectionX, s_Lens.m_ProjectionY);
                return;
            }
            m_Flags |= CameraModelled;
            if (m_Camera.Step(s_Head)) m_Flags |= CaughtUp;
            m_Camera.Place(s_Head, s_Lens.m_ProjectionX, s_Lens.m_ProjectionY);
        }

        void HoldButtons() {
            const Record::FrameHead& s_Head = m_Now->m_Head;
            const bool s_WasHeld = s_Head.m_Flags & Record::FrameFlag::AimButton;
            const bool s_IsRound = m_Options.m_Aim == "often" && std::fmod(s_Head.m_TimeMicros / 1e6, c_AimRound) > c_AimFrom;
            g_AimHeld = m_Options.m_Aim != "off" && (s_WasHeld || s_IsRound);
            if (m_Options.m_PressFrom) g_AimHeld = m_Sequence >= m_Options.m_PressFrom && m_Sequence <= m_Options.m_PressTo;
            g_FireHeld = s_Head.m_Flags & Record::FrameFlag::FireButton;
        }

        void ReadLook() {
            const Record::FrameHead& s_Head = m_Now->m_Head;
            g_MouseX = s_Head.m_LookX;
            g_MouseY = s_Head.m_LookY;
            g_GameX = g_GameY = 0.f;
            for (int i = 0; i < s_Head.m_LookReadsX; ++i) g_GameX = Hooks::ZInputAction_Analog->Call(&g_LookX, 0);
            for (int i = 0; i < s_Head.m_LookReadsY; ++i) g_GameY = Hooks::ZInputAction_Analog->Call(&g_LookY, 0);
            if (m_Options.m_Fault == "far" && g_AimHeld) g_GameX *= c_TooFar, g_GameY *= c_TooFar;
            // What is read in a pause goes to the menu.
            if (s_Head.m_Flags & Playing) m_Camera.TakeLook(s_Head, g_GameX, g_GameY);
        }

        static void RunUpdate() {
            SGameUpdateEvent s_Event {};
            for (auto& s_Update : g_FrameUpdates) s_Update(s_Event);
        }

        // The aimbot's own words, for replay.py.
        void SayWhyItStopped(uint32_t p_Sequence) {
            const auto& s_Status = g_Mod->m_Aimbot.m_Status;
            const bool s_WasStopped = std::exchange(m_IsStopped, s_Status.m_Phase == AimbotPhase::Stopped);
            if (m_IsStopped && !s_WasStopped) printf("STOPPED %u %s | %s\n", p_Sequence, s_Status.m_Message, s_Status.m_Detail);
        }

        static uint16_t Target() { return g_Mod->m_Aimbot.m_Status.m_HasTarget ? IdOf(g_Mod->m_Aimbot.m_TargetId) : c_Nobody; }

        static std::array<float, 3> Gain() { return { g_Mod->m_GainCache.m_Yaw, g_Mod->m_GainCache.m_Pitch, g_Mod->m_GainCache.m_FovDeg }; }

        static void WriteAim(uint32_t p_Sequence) {
            const SMatrix43& s_Camera = CurrentCamera()->m_mTransform;
            Put(AimOut { p_Sequence, g_AimHeld, static_cast<uint8_t>(g_Mod->m_Aimbot.m_Status.m_Phase), Target(), Numbers(s_Camera.Trans),
                { -s_Camera.ZAxis.x, -s_Camera.ZAxis.y, -s_Camera.ZAxis.z }, Gain() });
        }

        // Of the last frame only.
        void WriteShot() const {
            if (m_Sequence != m_Options.m_Last) return;
            Shot::WatchRenderer();
            Shot::Writer s_Shot("");
            for (size_t i = 0; i < m_Fed.size(); ++i) s_Shot.AddBody(g_Bodies[m_Now->m_Npcs[i].m_Head.m_Id]);
            const std::string s_Text = s_Shot.Finish();
            g_Dump.assign(s_Text.begin(), s_Text.end());
        }

        void WriteStep(uint32_t p_Sequence) const {
            const auto& s_Probe = g_Mod->m_Snapshot;
            const auto& s_Status = g_Mod->m_Aimbot.m_Status;
            const auto& s_Skeletons = g_Mod->m_SkeletonFrame;
            StepOut s_Out {};
            s_Out.m_Sequence = p_Sequence;
            s_Out.m_Flags = m_Flags;
            s_Out.m_AimHeld = g_AimHeld;
            s_Out.m_AimbotPhase = static_cast<uint8_t>(s_Status.m_Phase);
            s_Out.m_HeadSource = static_cast<uint8_t>(s_Status.m_Result.m_HeadSource);
            s_Out.m_TargetId = Target();
            s_Out.m_Lines = static_cast<uint32_t>(g_LineCount / 2);
            s_Out.m_LineHash = HashLines();
            s_Out.m_CameraPosition = Numbers(s_Probe.m_CameraPosition);
            s_Out.m_CameraForward = Numbers(s_Probe.m_CameraForward);
            s_Out.m_Player = Numbers(s_Probe.m_PlayerPosition);
            s_Out.m_GameLook = { g_GameX, g_GameY };
            s_Out.m_AimPoint = Numbers(s_Status.m_Head);
            s_Out.m_Gain = Gain();
            if (m_Flags & UpdateRan) {
                s_Out.m_Npcs = static_cast<uint16_t>(m_Fed.size());
                s_Out.m_Seen = static_cast<uint16_t>(g_Mod->m_EspFrame.m_Count);
                s_Out.m_Figures = static_cast<uint16_t>(s_Skeletons.m_Count);
                s_Out.m_SeenByProbe = static_cast<uint32_t>(s_Probe.m_ValidActorCount);
                for (const int s_Count : s_Skeletons.m_FailCounts) s_Out.m_FailsSinceClear += s_Count;
            }
            Put(s_Out);
            if (m_Flags & UpdateRan) WriteWhatItSaw();
        }

        void WriteWhatItSaw() const {
            g_Reader.BeginFrame();
            for (size_t i = 0; i < m_Fed.size(); ++i) {
                const uint16_t s_Id = m_Now->m_Npcs[i].m_Head.m_Id;
                const Npc& s_Body = g_Bodies[s_Id];
                const Record::RayNpc* s_Rays = Clip::RaysAt(*m_Now, s_Id);
                SVector3 s_Head(0.f, 0.f, 0.f);
                BoneFail s_Fail = BoneFail::NullPointer;
                if (s_Body.m_Mem) g_Reader.TryGetHeadBone(reinterpret_cast<uintptr_t>(s_Body.m_Mem), s_Body.m_World, s_Head, s_Fail);
                Put(NpcOut { s_Id, m_Fed[i], static_cast<uint8_t>(s_Fail), Numbers(s_Head), s_Rays ? s_Rays->m_Head.m_JointCount : uint8_t(0) });
                if (!s_Rays) continue;
                for (size_t j = 0; j < s_Rays->m_Head.m_JointCount; ++j) Put(s_Rays->m_Joints[j]);
            }
            for (size_t i = 0; i < g_Mod->m_EspFrame.m_Count; ++i)
                Put(SeenOut { IdOf(g_Mod->m_ActorFrame.m_Actors[i].m_Id), Numbers(g_Mod->m_EspFrame.m_FootPositions[i]) });
            for (size_t i = 0; i < g_Mod->m_SkeletonFrame.m_Count; ++i) {
                const SkeletonFigure& s_Figure = g_Mod->m_SkeletonFrame.m_Figures[i];
                const auto& s_Slot = g_Mod->m_Skeleton.m_Slots[i];
                FigureOut s_Out { IdOf(s_Slot.m_Id), s_Figure.m_Age, s_Slot.m_TriedFrame == g_Mod->m_Skeleton.m_Frame,
                    static_cast<uint8_t>(s_Figure.m_LastRead), s_Figure.m_Drawable, s_Figure.m_World.m_Present };
                for (size_t j = 0; j < s_Out.m_Joints.size(); ++j) s_Out.m_Joints[j] = Numbers(s_Figure.m_World.m_Joints[j]);
                Put(s_Out);
            }
        }

        const Clip::File& m_Clip;
        const Options& m_Options;
        CameraModel m_Camera;
        const int64_t m_StartTicks = g_Ticks;
        std::unique_ptr<Record::Frame> m_Before = std::make_unique<Record::Frame>(), m_Now = std::make_unique<Record::Frame>(),
                                       m_Next = std::make_unique<Record::Frame>();
        bool m_HasNext = false;
        uint32_t m_Sequence = 0;
        int m_Played = 0;
        bool m_IsStopped = false;
        uint8_t m_Flags = 0;
        std::vector<Fed> m_Fed; // in the order of the frame's NPCs
    };

    // False for an argument this program doesn't know.
    bool ParseOption(std::string_view p_Argument, Options& p_Options) {
        const auto s_At = p_Argument.find('=');
        if (s_At == std::string_view::npos) return false;
        const std::string_view s_Name = p_Argument.substr(0, s_At);
        const std::string s_Value(p_Argument.substr(s_At + 1));
        const auto OneOf = [&](std::string& p_Out, std::initializer_list<std::string_view> p_Known) {
            p_Out = s_Value;
            return std::find(p_Known.begin(), p_Known.end(), s_Value) != p_Known.end();
        };
        if (s_Name == "first") return (p_Options.m_First = std::strtoul(s_Value.c_str(), nullptr, 10)) > 0;
        if (s_Name == "last") return (p_Options.m_Last = std::strtoul(s_Value.c_str(), nullptr, 10)) > 0;
        if (s_Name == "wide") return (p_Options.m_IsWide = s_Value == "1");
        if (s_Name == "stored") return (p_Options.m_HasStoredGain = s_Value == "1");
        if (s_Name == "camera") return OneOf(p_Options.m_Camera, { "recorded", "mouse", "steered" });
        if (s_Name == "aim") return OneOf(p_Options.m_Aim, { "off", "recorded", "often" });
        if (s_Name == "fault") return OneOf(p_Options.m_Fault, { "shift", "swap", "gain", "clear", "slow", "far", "low" });
        if (s_Name == "press") return sscanf_s(s_Value.c_str(), "%u-%u", &p_Options.m_PressFrom, &p_Options.m_PressTo) == 2 && p_Options.m_PressFrom;
        if (s_Name == "gain") return sscanf_s(s_Value.c_str(), "%f@%f", &p_Options.m_Gain, &p_Options.m_GainFov) == 2;
        if (s_Name == "uref") return sscanf_s(s_Value.c_str(), "%f", &p_Options.m_URef) == 1;
        if (s_Name == "kill") return sscanf_s(s_Value.c_str(), "%u@%u", &p_Options.m_KillId, &p_Options.m_KillFrom) == 2;
        if (s_Name == "lag") return (p_Options.m_Lag = std::strtoul(s_Value.c_str(), nullptr, 10)) == 1 || p_Options.m_Lag == 2;
        if (s_Name == "dump") return (p_Options.m_IsAimDump = s_Value == "aim") || (p_Options.m_IsShotDump = s_Value == "shot");
        return false;
    }

    // The mod's own [gain] entry from the game, measured while aiming a pistol.
    constexpr float c_StoredGain = -0.0430f, c_StoredFov = 25.f;

    void FillIni(const Options& p_Options) {
        if (p_Options.m_HasStoredGain) {
            g_Ini["gain/stored"] = GainLine(c_StoredGain, c_StoredGain, "6B128685", c_StoredFov);
            g_Ini["gain/uref"] = c_StoredURef;
        }
        if (p_Options.m_Gain != 0.f) g_Ini["gain/stored"] = GainLine(p_Options.m_Gain, p_Options.m_Gain, "6B128685", p_Options.m_GainFov);
        if (p_Options.m_URef != 0.f) g_Ini["gain/uref"] = "u1|6B128685|" + std::to_string(p_Options.m_URef) + "|eIAKBMLookHorizontal";
    }

    // fault=slow and low: an aim that has to score worse, with the mod's own settings.
    void SpoilAim(const std::string& p_Fault) {
        if (p_Fault == "slow") g_Mod->m_AimbotStrength = 0.05f;
        if (p_Fault == "low") g_Mod->m_AimbotBoneOffset = -0.14f; // 20 cm under where it aims
    }

    void TickBoxes(const Options& p_Options) {
        // The probe, for the camera, 47 and the NPC count as the mod reads them. It writes names on the screen, which the game never shows.
        g_Mod->m_ShowWindow = !p_Options.m_IsShotDump;
        g_Mod->m_Ui.m_Tracers = p_Options.m_IsShotDump;
        g_Mod->m_EspEnabled = true;
        g_Mod->m_SkeletonEnabled = true;
        g_Mod->m_AimbotEnabled = p_Options.UsesAimbot();
        SpoilAim(p_Options.m_Fault);
        if (!p_Options.m_IsWide) return;
        g_Mod->m_EspMaxDistance = 200.f;
        g_Mod->m_SkeletonRange = 100.f;
        g_Mod->m_SkeletonReads = c_SkeletonMaxReads;
    }

    bool SaveDump(const char* p_Path) {
        FILE* s_File = nullptr;
        if (fopen_s(&s_File, p_Path, "wb") != 0) return false;
        const bool s_IsWhole = fwrite(g_Dump.data(), 1, g_Dump.size(), s_File) == g_Dump.size();
        return fclose(s_File) == 0 && s_IsWhole;
    }
}

extern "C" __declspec(dllexport) int RunBench(int argc, char** argv) {
    if (argc > 2 && std::string_view(argv[2]) == "picture") return RunScenario(argc, argv);

    Options s_Options;
    for (int i = 4; i < argc; ++i)
        if (!ParseOption(argv[i], s_Options)) return printf("unknown argument %s\n", argv[i]), 2;
    if (argc < 4) return printf("bench.exe <AimAssist.dll> <clip> <dump> [options]\n"), 2;

    Clip::File s_Clip;
    if (const std::string s_Problem = s_Clip.Open(argv[2]); !s_Problem.empty()) return printf("clip: %s\n", s_Problem.c_str()), 2;

    SetUnhandledExceptionFilter(&PrintCrash);
    SetProcessWorkingSetSize(GetCurrentProcess(), c_LockedMemory, 2 * c_LockedMemory);
    g_Pool = static_cast<uint8_t*>(VirtualAlloc(nullptr, c_MaxIds * c_NpcSize, MEM_RESERVE, PAGE_READWRITE));
    FakeGameBuild();
    SetUpInterfaces();
    SetUpGame();
    Functions::ZInputAction_Digital = MakeFunction(Functions::ZInputAction_Digital, &ReplayDigital);
    MakeWorld(0);
    g_EntityType = *reinterpret_cast<ZEntityType**>(g_Player.m_Mem + 8);
    g_Reader.Init(Base());
    PlaceCamera();
    FillIni(s_Options);
    if (!StartMod(argv[1], &TakeClock)) return 1;
    TickBoxes(s_Options);

    Replay s_Replay(s_Clip, s_Options);
    const std::string s_Problem = s_Replay.Run();
    const bool s_IsSaved = SaveDump(argv[3]);
    if (!s_Problem.empty()) printf("stopped: %s\n", s_Problem.c_str());
    if (!s_IsSaved) printf("the dump can't be written\n");
    if (s_Problem.empty() && s_IsSaved) printf("REPLAYED %d frames\n", s_Replay.Played());
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_Failed != 0 || !s_Problem.empty() || !s_IsSaved);
    return 0;
}
