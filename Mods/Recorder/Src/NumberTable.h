#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Gives every new key the next number, from 0 on. Fixed size, nothing is ever removed until Clear. A key holds addresses
// as plain numbers: they are compared, never followed.
template <size_t c_Capacity>
class NumberTable {
public:
    static constexpr uint16_t c_Full = 0xFFFF;
    static_assert(c_Capacity < c_Full);

    struct Key {
        uint64_t m_Address = 0;
        uint64_t m_Extra = 0; // tells two things apart that had the same address at different times

        bool operator==(const Key&) const = default;
    };

    void Clear() {
        m_Slots.fill({});
        m_Count = 0;
    }

    uint16_t Number(const Key& p_Key) {
        size_t s_Slot = Hash(p_Key) % m_Slots.size();

        // Ends: at least half of the slots are always empty.
        while (m_Slots[s_Slot].m_IsUsed) {
            if (m_Slots[s_Slot].m_Key == p_Key) {
                return m_Slots[s_Slot].m_Number;
            }

            s_Slot = (s_Slot + 1) % m_Slots.size();
        }

        if (m_Count == c_Capacity) {
            return c_Full;
        }

        m_Slots[s_Slot] = { p_Key, m_Count, true };
        return m_Count++;
    }

private:
    struct Slot {
        Key m_Key;
        uint16_t m_Number = 0;
        bool m_IsUsed = false;
    };

    static size_t Hash(const Key& p_Key) {
        const uint64_t s_Mixed = (p_Key.m_Address ^ p_Key.m_Extra * 0x9E3779B97F4A7C15ull) * 0xFF51AFD7ED558CCDull;
        return static_cast<size_t>(s_Mixed ^ s_Mixed >> 32);
    }

    std::array<Slot, c_Capacity * 2> m_Slots {};
    uint16_t m_Count = 0;
};
