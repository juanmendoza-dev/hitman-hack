#include "RecordFormat.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Record {
    namespace {
        class Packer {
        public:
            explicit Packer(FrameBytes& p_Out) : m_Out(p_Out) {}

            template <class T>
            void Add(const T& p_Value) {
                if (m_Size + sizeof(T) > m_Out.size()) {
                    return;
                }

                std::memcpy(m_Out.data() + m_Size, &p_Value, sizeof(T));
                m_Size += sizeof(T);
            }

            size_t Size() const { return m_Size; }

        private:
            FrameBytes& m_Out;
            size_t m_Size = 0;
        };

        using PackedPoint = std::array<int16_t, 3>;

        int16_t PackAxis(float p_Value) {
            const float s_Scaled = std::round(p_Value * c_AxisScale);
            return std::isfinite(s_Scaled) ? static_cast<int16_t>(std::clamp(s_Scaled, -32768.f, 32767.f)) : 0;
        }

        // False when the point is too far from the root for 16 bits, or not a number.
        bool PackPoint(const Vec3& p_Point, const Vec3& p_Root, PackedPoint& p_Out) {
            const float s_Offsets[] = { p_Point.x - p_Root.x, p_Point.y - p_Root.y, p_Point.z - p_Root.z };

            for (size_t i = 0; i < p_Out.size(); ++i) {
                const float s_Scaled = std::round(s_Offsets[i] * c_JointScale);

                if (!(std::fabs(s_Scaled) <= 32767.f)) {
                    return false;
                }

                p_Out[i] = static_cast<int16_t>(s_Scaled);
            }

            return true;
        }

        std::array<int16_t, 9> PackAxes(const Transform& p_Root) {
            return {
                PackAxis(p_Root.m_X.x), PackAxis(p_Root.m_X.y), PackAxis(p_Root.m_X.z),
                PackAxis(p_Root.m_Y.x), PackAxis(p_Root.m_Y.y), PackAxis(p_Root.m_Y.z),
                PackAxis(p_Root.m_Z.x), PackAxis(p_Root.m_Z.y), PackAxis(p_Root.m_Z.z),
            };
        }

        void AddNpc(Packer& p_Packer, const Npc& p_Npc, bool p_SkeletonAllowed) {
            NpcHead s_Head = p_Npc.m_Head;
            s_Head.m_Position = p_Npc.m_Root.m_Position;
            s_Head.m_Axes = PackAxes(p_Npc.m_Root);
            s_Head.m_Flags &= NpcFlag::Alive;

            PackedPoint s_HeadBone {};

            if (p_Npc.m_HasHead) {
                s_Head.m_Flags |= PackPoint(p_Npc.m_HeadBone, s_Head.m_Position, s_HeadBone) ? NpcFlag::Head : NpcFlag::JointTooFar;
            }

            std::array<PackedPoint, c_JointCount> s_Joints {};
            uint16_t s_Mask = 0;

            for (size_t i = 0; i < c_JointCount && p_SkeletonAllowed; ++i) {
                if ((p_Npc.m_Joints >> i & 1) == 0) {
                    continue;
                }

                if (PackPoint(p_Npc.m_Joint[i], s_Head.m_Position, s_Joints[i])) {
                    s_Mask |= static_cast<uint16_t>(1 << i);
                }
                else {
                    s_Head.m_Flags |= NpcFlag::JointTooFar;
                }
            }

            if (s_Mask != 0) {
                s_Head.m_Flags |= NpcFlag::Skeleton;
            }

            p_Packer.Add(s_Head);

            if (s_Head.m_Flags & NpcFlag::Head) {
                p_Packer.Add(s_HeadBone);
            }

            if (s_Mask == 0) {
                return;
            }

            p_Packer.Add(s_Mask);

            for (size_t i = 0; i < c_JointCount; ++i) {
                if (s_Mask >> i & 1) {
                    p_Packer.Add(s_Joints[i]);
                }
            }
        }

        void AddRayNpc(Packer& p_Packer, const RayNpc& p_Npc) {
            RayNpcHead s_Head = p_Npc.m_Head;
            s_Head.m_JointCount = std::min<uint8_t>(s_Head.m_JointCount, c_RayJointCount);
            p_Packer.Add(s_Head);

            for (size_t i = 0; i < s_Head.m_JointCount; ++i) {
                p_Packer.Add(p_Npc.m_Joints[i].m_Joint);
                p_Packer.Add(p_Npc.m_Joints[i].m_Layers);
            }
        }
    }

    size_t EncodeFrame(const Frame& p_Frame, FrameBytes& p_Out) {
        FrameHead s_Head = p_Frame.m_Head;
        s_Head.m_NpcCount = std::min<uint16_t>(s_Head.m_NpcCount, c_MaxNpcs);
        s_Head.m_RayNpcCount = std::min<uint8_t>(s_Head.m_RayNpcCount, c_MaxRayNpcs);
        s_Head.m_ThingCount = std::min<uint8_t>(s_Head.m_ThingCount, c_MaxThings);
        s_Head.m_MarkCount = std::min<uint8_t>(s_Head.m_MarkCount, c_MaxMarks);

        Packer s_Packer(p_Out);
        s_Packer.Add(s_Head);

        size_t s_Skeletons = 0;

        for (size_t i = 0; i < s_Head.m_NpcCount; ++i) {
            const Npc& s_Npc = p_Frame.m_Npcs[i];
            const bool s_HasSkeleton = s_Npc.m_Joints != 0 && s_Skeletons < c_MaxSkeletons;
            AddNpc(s_Packer, s_Npc, s_HasSkeleton);
            s_Skeletons += s_HasSkeleton;
        }

        for (size_t i = 0; i < s_Head.m_RayNpcCount; ++i) {
            AddRayNpc(s_Packer, p_Frame.m_RayNpcs[i]);
        }

        for (size_t i = 0; i < s_Head.m_ThingCount; ++i) {
            s_Packer.Add(p_Frame.m_Things[i]);
        }

        for (size_t i = 0; i < s_Head.m_MarkCount; ++i) {
            s_Packer.Add(p_Frame.m_Marks[i]);
        }

        return s_Packer.Size();
    }
}
