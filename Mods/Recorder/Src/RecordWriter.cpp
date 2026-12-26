#include "RecordWriter.h"

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cstring>

namespace Record {
    namespace {
        constexpr std::chrono::milliseconds c_WritePause(20);
        constexpr size_t c_LargestWrite = 1u << 20;

        constexpr std::array<uint32_t, 256> MakeCrcTable() {
            std::array<uint32_t, 256> s_Table {};

            for (uint32_t i = 0; i < s_Table.size(); ++i) {
                uint32_t s_Value = i;

                for (int s_Bit = 0; s_Bit < 8; ++s_Bit) {
                    s_Value = s_Value & 1 ? 0xEDB88320u ^ s_Value >> 1 : s_Value >> 1;
                }

                s_Table[i] = s_Value;
            }

            return s_Table;
        }

        constexpr auto c_CrcTable = MakeCrcTable();

        uint32_t AddToCrc(uint32_t p_Crc, const void* p_Data, size_t p_Size) {
            const auto* s_Bytes = static_cast<const uint8_t*>(p_Data);

            for (size_t i = 0; i < p_Size; ++i) {
                p_Crc = c_CrcTable[(p_Crc ^ s_Bytes[i]) & 0xFF] ^ p_Crc >> 8;
            }

            return p_Crc;
        }

        ChunkHead MakeHead(ChunkType p_Type, uint32_t p_Sequence, const void* p_Payload, size_t p_Size) {
            ChunkHead s_Head;
            s_Head.m_Type = p_Type;
            s_Head.m_Size = static_cast<uint32_t>(p_Size);
            s_Head.m_Sequence = p_Sequence;

            constexpr size_t c_Covered = offsetof(ChunkHead, m_Crc) - offsetof(ChunkHead, m_Type);
            const auto* s_Bytes = reinterpret_cast<const uint8_t*>(&s_Head);
            const uint32_t s_Crc = AddToCrc(0xFFFFFFFFu, s_Bytes + offsetof(ChunkHead, m_Type), c_Covered);
            s_Head.m_Crc = ~AddToCrc(s_Crc, p_Payload, p_Size);

            return s_Head;
        }
    }

    bool Writer::Start(const std::filesystem::path& p_File, std::string p_Header) {
        const State s_State = m_State.load();

        if (s_State == State::Recording || s_State == State::Finishing) {
            return false;
        }

        if (m_Thread.joinable()) {
            m_Thread.join(); // it has already set its last state, so this doesn't wait for the disk
        }

        if (!m_Buffer) {
            m_Buffer = std::make_unique<uint8_t[]>(m_Capacity);
        }

        m_Queued = 0;
        m_Taken = 0;
        m_BytesWritten = 0;
        m_FramesDropped = 0;
        m_ErrorCode = 0;
        m_StopRequested = false;
        m_NextSequence = 1;
        m_FramesQueued = 0;
        m_LastTimeMicros = 0;
        m_State = State::Recording;
        m_Thread = std::thread(&Writer::Run, this, p_File, std::move(p_Header));

        return true;
    }

    bool Writer::Push(Frame& p_Frame) {
        if (m_State.load() != State::Recording || m_StopRequested.load()) {
            return false;
        }

        p_Frame.m_Head.m_Dropped = m_FramesDropped.load();
        const size_t s_Size = EncodeFrame(p_Frame, m_Packed);
        const ChunkHead s_Head = MakeHead(ChunkType::Frame, m_NextSequence++, m_Packed.data(), s_Size);
        m_LastTimeMicros = p_Frame.m_Head.m_TimeMicros;

        if (!Queue(s_Head, m_Packed.data())) {
            ++m_FramesDropped;
            return false;
        }

        ++m_FramesQueued;
        return true;
    }

    bool Writer::Queue(const ChunkHead& p_Head, const uint8_t* p_Payload) {
        const uint64_t s_Queued = m_Queued.load(std::memory_order_relaxed);
        const uint64_t s_Used = s_Queued - m_Taken.load(std::memory_order_acquire);

        if (s_Used + sizeof(p_Head) + p_Head.m_Size > m_Capacity) {
            return false;
        }

        CopyIn(s_Queued, &p_Head, sizeof(p_Head));
        CopyIn(s_Queued + sizeof(p_Head), p_Payload, p_Head.m_Size);
        m_Queued.store(s_Queued + sizeof(p_Head) + p_Head.m_Size, std::memory_order_release);

        return true;
    }

    void Writer::CopyIn(uint64_t p_At, const void* p_Data, size_t p_Size) {
        const size_t s_Offset = static_cast<size_t>(p_At % m_Capacity);
        const size_t s_UntilEnd = std::min(p_Size, m_Capacity - s_Offset);
        std::memcpy(m_Buffer.get() + s_Offset, p_Data, s_UntilEnd);
        std::memcpy(m_Buffer.get(), static_cast<const uint8_t*>(p_Data) + s_UntilEnd, p_Size - s_UntilEnd);
    }

    void Writer::Stop(EndReason p_Reason) {
        State s_Expected = State::Recording;
        m_EndReason = p_Reason;

        // Fails when the writer thread has just reported an error: that state has to stay.
        m_State.compare_exchange_strong(s_Expected, State::Finishing);
        m_StopRequested = true;
    }

    void Writer::StopAndWait(EndReason p_Reason) {
        if (!m_Thread.joinable()) {
            return;
        }

        if (!m_StopRequested.load()) {
            Stop(p_Reason);
        }

        m_Thread.join();
    }

    void Writer::Fail(State p_State) {
        m_ErrorCode = GetLastError();
        const bool s_IsFull = m_ErrorCode == ERROR_DISK_FULL || m_ErrorCode == ERROR_HANDLE_DISK_FULL;
        m_State = s_IsFull ? State::DiskFull : p_State;
    }

    // Writer thread.
    void Writer::Run(std::filesystem::path p_File, std::string p_Header) {
        std::error_code s_Ignored; // a missing folder shows up as OpenFailed
        std::filesystem::create_directories(p_File.parent_path(), s_Ignored);

        const HANDLE s_File = CreateFileW(
            p_File.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr
        );

        if (s_File == INVALID_HANDLE_VALUE) {
            Fail(State::OpenFailed);
            return;
        }

        const FilePreamble s_Preamble;
        bool s_IsGood = WriteAll(s_File, &s_Preamble, sizeof(s_Preamble)) &&
            WriteChunk(s_File, ChunkType::Header, 0, p_Header.data(), p_Header.size());

        while (s_IsGood) {
            // Read before the queue: everything queued before the stop is then written below.
            const bool s_IsLast = m_StopRequested.load();
            s_IsGood = WriteQueued(s_File);

            if (s_IsLast) {
                break;
            }

            std::this_thread::sleep_for(c_WritePause);
        }

        if (s_IsGood) {
            const EndChunk s_End { m_EndReason, m_FramesQueued, m_FramesDropped.load(), m_LastTimeMicros };
            s_IsGood = WriteChunk(s_File, ChunkType::End, m_NextSequence, &s_End, sizeof(s_End));
        }

        if (!s_IsGood) {
            Fail(State::WriteFailed);
        }

        CloseHandle(s_File);

        if (s_IsGood) {
            m_State = State::Idle;
        }
    }

    bool Writer::WriteQueued(void* p_File) {
        uint64_t s_Taken = m_Taken.load(std::memory_order_relaxed);
        const uint64_t s_Queued = m_Queued.load(std::memory_order_acquire);

        while (s_Taken < s_Queued) {
            const size_t s_Offset = static_cast<size_t>(s_Taken % m_Capacity);
            const size_t s_Size = std::min({ static_cast<size_t>(s_Queued - s_Taken), m_Capacity - s_Offset, c_LargestWrite });

            if (!WriteAll(p_File, m_Buffer.get() + s_Offset, s_Size)) {
                return false;
            }

            s_Taken += s_Size;
            m_Taken.store(s_Taken, std::memory_order_release);
        }

        return true;
    }

    bool Writer::WriteAll(void* p_File, const void* p_Data, size_t p_Size) {
        DWORD s_Written = 0;

        if (!WriteFile(p_File, p_Data, static_cast<DWORD>(p_Size), &s_Written, nullptr)) {
            return false;
        }

        m_BytesWritten += s_Written;

        if (s_Written != p_Size) {
            SetLastError(ERROR_DISK_FULL);
            return false;
        }

        return true;
    }

    bool Writer::WriteChunk(void* p_File, ChunkType p_Type, uint32_t p_Sequence, const void* p_Payload, size_t p_Size) {
        const ChunkHead s_Head = MakeHead(p_Type, p_Sequence, p_Payload, p_Size);
        return WriteAll(p_File, &s_Head, sizeof(s_Head)) && WriteAll(p_File, p_Payload, p_Size);
    }
}
