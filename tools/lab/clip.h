#pragma once

// Reads a recording back into the recorder's own Record::Frame, the reverse of EncodeFrame (Mods/Recorder/Src/RecordFormat.h).
// recording.py is the reference: replay.py compares what the mod got from here with what that reader finds in the file.
#include <RecordFormat.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace Clip {
    struct FrameChunk {
        uint32_t m_Sequence = 0;
        size_t m_Start = 0;
        size_t m_Size = 0;
    };

    class Cursor {
    public:
        Cursor(const uint8_t* p_Data, size_t p_Size) : m_Data(p_Data), m_Left(p_Size) {}

        template <class T>
        T Take() {
            T s_Value {};
            if (sizeof(T) > m_Left) {
                m_IsShort = true;
                return s_Value;
            }
            std::memcpy(&s_Value, m_Data, sizeof(T));
            m_Data += sizeof(T);
            m_Left -= sizeof(T);
            return s_Value;
        }

        Record::Vec3 TakePoint(const Record::Vec3& p_Root) {
            const auto s_Packed = Take<std::array<int16_t, 3>>();
            return { p_Root.x + s_Packed[0] / Record::c_JointScale, p_Root.y + s_Packed[1] / Record::c_JointScale,
                     p_Root.z + s_Packed[2] / Record::c_JointScale };
        }

        bool ReadExactlyAll() const { return !m_IsShort && m_Left == 0; }

    private:
        const uint8_t* m_Data;
        size_t m_Left;
        bool m_IsShort = false;
    };

    inline Record::Npc TakeNpc(Cursor& p_Cursor) {
        Record::Npc s_Npc;
        s_Npc.m_Head = p_Cursor.Take<Record::NpcHead>();
        const auto& a = s_Npc.m_Head.m_Axes;
        const auto Row = [&](size_t i) {
            return Record::Vec3 { a[i] / Record::c_AxisScale, a[i + 1] / Record::c_AxisScale, a[i + 2] / Record::c_AxisScale };
        };
        s_Npc.m_Root = { Row(0), Row(3), Row(6), s_Npc.m_Head.m_Position };
        s_Npc.m_HasHead = (s_Npc.m_Head.m_Flags & Record::NpcFlag::Head) != 0;
        if (s_Npc.m_HasHead) s_Npc.m_HeadBone = p_Cursor.TakePoint(s_Npc.m_Head.m_Position);
        if (s_Npc.m_Head.m_Flags & Record::NpcFlag::Skeleton) s_Npc.m_Joints = p_Cursor.Take<uint16_t>();
        for (size_t i = 0; i < Record::c_JointCount; ++i)
            if (s_Npc.m_Joints >> i & 1) s_Npc.m_Joint[i] = p_Cursor.TakePoint(s_Npc.m_Head.m_Position);
        return s_Npc;
    }

    inline Record::RayNpc TakeRayNpc(Cursor& p_Cursor) {
        Record::RayNpc s_Rays;
        s_Rays.m_Head = p_Cursor.Take<Record::RayNpcHead>();
        for (size_t i = 0; i < s_Rays.m_Head.m_JointCount && i < Record::c_RayJointCount; ++i) {
            s_Rays.m_Joints[i].m_Joint = p_Cursor.Take<uint8_t>();
            s_Rays.m_Joints[i].m_Layers = p_Cursor.Take<std::array<Record::RayResult, Record::c_RayLayerCount>>();
        }
        return s_Rays;
    }

    class File {
    public:
        // Finds the frames. What is wrong, empty when nothing is. A recording that was cut off is fine up to there.
        std::string Open(const char* p_Path) {
            if (!ReadWholeFile(p_Path)) return "can't be read";
            Cursor s_Start(m_Data.data(), m_Data.size());
            const auto s_Preamble = s_Start.Take<Record::FilePreamble>();
            if (s_Preamble.m_Magic != Record::c_FileMagic) return "not a recording";
            if (s_Preamble.m_Version != Record::c_FormatVersion) return "another format version";
            FindFrames();
            return m_Frames.empty() ? "no frames in it" : "";
        }

        const std::vector<FrameChunk>& Frames() const { return m_Frames; }

        // False when the frame isn't laid out as expected.
        bool Read(const FrameChunk& p_Chunk, Record::Frame& p_Out) const {
            Cursor s_Cursor(m_Data.data() + p_Chunk.m_Start, p_Chunk.m_Size);
            auto& s_Head = p_Out.m_Head = s_Cursor.Take<Record::FrameHead>();
            if (s_Head.m_NpcCount > p_Out.m_Npcs.size() || s_Head.m_RayNpcCount > p_Out.m_RayNpcs.size() ||
                s_Head.m_ThingCount > p_Out.m_Things.size() || s_Head.m_MarkCount > p_Out.m_Marks.size()) return false;
            for (size_t i = 0; i < s_Head.m_NpcCount; ++i) p_Out.m_Npcs[i] = TakeNpc(s_Cursor);
            for (size_t i = 0; i < s_Head.m_RayNpcCount; ++i) p_Out.m_RayNpcs[i] = TakeRayNpc(s_Cursor);
            for (size_t i = 0; i < s_Head.m_ThingCount; ++i) p_Out.m_Things[i] = s_Cursor.Take<Record::Thing>();
            for (size_t i = 0; i < s_Head.m_MarkCount; ++i) p_Out.m_Marks[i] = s_Cursor.Take<Record::Mark>();
            return s_Cursor.ReadExactlyAll();
        }

    private:
        bool ReadWholeFile(const char* p_Path) {
            FILE* s_File = nullptr;
            if (fopen_s(&s_File, p_Path, "rb") != 0) return false;
            _fseeki64(s_File, 0, SEEK_END);
            m_Data.resize(static_cast<size_t>(_ftelli64(s_File)));
            _fseeki64(s_File, 0, SEEK_SET);
            const bool s_IsWhole = fread(m_Data.data(), 1, m_Data.size(), s_File) == m_Data.size();
            fclose(s_File);
            return s_IsWhole;
        }

        void FindFrames() {
            size_t s_At = sizeof(Record::FilePreamble);
            while (s_At + sizeof(Record::ChunkHead) <= m_Data.size()) {
                const auto s_Head = Cursor(m_Data.data() + s_At, sizeof(Record::ChunkHead)).Take<Record::ChunkHead>();
                s_At += sizeof(Record::ChunkHead);
                if (s_Head.m_Magic != Record::c_ChunkMagic || s_Head.m_Size > m_Data.size() - s_At) return;
                if (s_Head.m_Type == Record::ChunkType::Frame) m_Frames.push_back({ s_Head.m_Sequence, s_At, s_Head.m_Size });
                s_At += s_Head.m_Size;
            }
        }

        std::vector<uint8_t> m_Data;
        std::vector<FrameChunk> m_Frames;
    };

    // The ray results of one NPC, null when no ray was cast at it this frame. Null means not tested, never visible: whoever
    // uses this has to keep the two apart.
    inline const Record::RayNpc* RaysAt(const Record::Frame& p_Frame, uint16_t p_Id) {
        for (size_t i = 0; i < p_Frame.m_Head.m_RayNpcCount; ++i)
            if (p_Frame.m_RayNpcs[i].m_Head.m_Id == p_Id) return &p_Frame.m_RayNpcs[i];
        return nullptr;
    }
}
