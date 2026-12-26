#pragma once

#include "RecordFormat.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

namespace Record {
    // Takes frames on the game thread and writes them to disk on its own thread, through a buffer of fixed size. The game
    // thread never waits for the disk: a frame that doesn't fit is dropped and counted. No SDK call in here, on either
    // thread: the writer thread is joined while the mod loader holds its lock.
    class Writer {
    public:
        enum class State {
            Idle,        // nothing recorded yet, or the last file is complete
            Recording,
            Finishing,   // stopped, the rest is being written
            OpenFailed,
            DiskFull,
            WriteFailed, // what is in the file up to here can be read
        };

        static constexpr size_t c_BufferSize = 16u << 20; // over 15 s at the largest frame size and 144 fps

        explicit Writer(size_t p_BufferSize = c_BufferSize) : m_Capacity(p_BufferSize) {}
        ~Writer() { StopAndWait(EndReason::ModUnloaded); }
        Writer(const Writer&) = delete;
        Writer& operator=(const Writer&) = delete;

        // The writer thread makes the folder and the file. False while the last recording is still being finished.
        bool Start(const std::filesystem::path& p_File, std::string p_Header);

        // Packs and queues one frame, and sets its drop count. False when it was dropped or nothing is being recorded.
        bool Push(Frame& p_Frame);

        // Doesn't wait: the writer thread writes what is queued, then the end chunk.
        void Stop(EndReason p_Reason);
        void StopAndWait(EndReason p_Reason);

        State GetState() const { return m_State.load(); }
        uint64_t BytesWritten() const { return m_BytesWritten.load(); }
        uint32_t FramesDropped() const { return m_FramesDropped.load(); }
        uint32_t ErrorCode() const { return m_ErrorCode.load(); } // GetLastError of the failed call

    private:
        bool Queue(const ChunkHead& p_Head, const uint8_t* p_Payload);
        void CopyIn(uint64_t p_At, const void* p_Data, size_t p_Size);
        void Run(std::filesystem::path p_File, std::string p_Header);
        bool WriteQueued(void* p_File);
        bool WriteAll(void* p_File, const void* p_Data, size_t p_Size);
        bool WriteChunk(void* p_File, ChunkType p_Type, uint32_t p_Sequence, const void* p_Payload, size_t p_Size);
        void Fail(State p_State);

        const size_t m_Capacity;
        std::unique_ptr<uint8_t[]> m_Buffer; // allocated by the first Start
        std::thread m_Thread;

        // Bytes ever queued and ever written. Each has one writer: the game thread, the writer thread.
        std::atomic<uint64_t> m_Queued { 0 };
        std::atomic<uint64_t> m_Taken { 0 };

        std::atomic<State> m_State { State::Idle };
        std::atomic<bool> m_StopRequested { false };
        std::atomic<uint64_t> m_BytesWritten { 0 };
        std::atomic<uint32_t> m_FramesDropped { 0 };
        std::atomic<uint32_t> m_ErrorCode { 0 };

        // Game thread only. The writer thread reads them after m_StopRequested, when they no longer change.
        FrameBytes m_Packed {};
        uint32_t m_NextSequence = 1;
        uint32_t m_FramesQueued = 0;
        uint64_t m_LastTimeMicros = 0;
        EndReason m_EndReason = EndReason::Key;
    };
}
