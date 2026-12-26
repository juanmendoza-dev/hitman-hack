#include "RecordHeader.h"

#include <format>

namespace Record {
    namespace {
        constexpr const char* c_JointNames =
            "Pelvis,Chest,Neck,Head,LeftUpperArm,LeftForearm,LeftHand,RightUpperArm,RightForearm,RightHand,"
            "LeftThigh,LeftCalf,LeftFoot,RightThigh,RightCalf,RightFoot";

        constexpr const char* c_RayLayerNames = "13:ACTOR_VISIBILITY,5:ACTOR_LINE_OF_FIRE,3:HERO_FIRE";

        // ECollidableLayer
        constexpr const char* c_CollidableLayerNames =
            "ALL,STATIC,DYNAMIC,STAIRS,SHOT_ONLY,TRASH,KINEMATIC,STATIC_TRANSPARENT,DYNAMIC_TRANSPARENT,"
            "KINEMATIC_TRANSPARENT,STAIRS_STEPS,STAIRS_SLOPE,HERO_PROXY,ACTOR_PROXY,HERO_VR,CLIP,ACTOR_RAGDOLL,"
            "CROWD_RAGDOLL,LEDGE_ANCHOR,ACTOR_DYN_BODY,HERO_DYN_BODY,ITEMS,WEAPONS,VOLUME_HITMAN_ON,VOLUME_HITMAN_OFF,"
            "DYNAMIC_NO_CHARACTER,DYNAMIC_NO_CHARACTER_TRANSPARENT,STATIC_ONLY,AI_VISION_BLOCKER,AI_VISION_BLOCKER_AMBIENT";

        std::string JoinMasks(const std::array<uint32_t, c_RayLayerTableSize>& p_Masks) {
            std::string s_Text;

            for (const uint32_t s_Mask : p_Masks) {
                s_Text += std::format("{}{:08x}", s_Text.empty() ? "" : ",", s_Mask);
            }

            return s_Text;
        }
    }

    std::string MakeHeader(const HeaderInfo& p_Info) {
        std::string s_Text = std::format(
            "recorder=1\nstarted={}\ngame_timestamp={:08X}\naimassist_loaded={}\nrays={}\n", p_Info.m_Started,
            p_Info.m_GameTimestamp, p_Info.m_HasAimAssist ? "yes" : "no", p_Info.m_RaysProblem.empty() ? "on" : p_Info.m_RaysProblem
        );
        s_Text += std::format(
            "npc_range={}\nray_range={}\nmark_angle={}\nambiguous_angle={}\nmax_npcs={}\nmax_skeletons={}\nmax_ray_npcs={}\n",
            p_Info.m_NpcRange, p_Info.m_RayRange, p_Info.m_MarkAngle, p_Info.m_AmbiguousAngle, c_MaxNpcs, c_MaxSkeletons, c_MaxRayNpcs
        );
        s_Text += std::format(
            "joints={}\nray_layers={}\ncollidable_layers={}\nlayer_masks={}\nbone_fails={}\n", c_JointNames, c_RayLayerNames,
            c_CollidableLayerNames, JoinMasks(p_Info.m_LayerMasks), p_Info.m_BoneFailNames
        );
        s_Text += std::format(
            "sizes=FrameHead:{},NpcHead:{},RayNpcHead:{},RayResult:{},Thing:{},Mark:{},EndChunk:{}\n", sizeof(FrameHead),
            sizeof(NpcHead), sizeof(RayNpcHead), sizeof(RayResult), sizeof(Thing), sizeof(Mark), sizeof(EndChunk)
        );

        return s_Text;
    }
}
