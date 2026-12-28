#pragma once

#include <array>
#include <cstdint>

// How a glow type looks, in the order the game keeps it.
struct GlowLook {
    std::array<float, 4> m_Color {};
    std::array<float, 4> m_OutlineColor {};
    float m_OutlineWidth = 0.f;
    int32_t m_FadeSpeed = 0; // 0: the glow never comes up
    std::array<float, 2> m_VignetteRadii {};
    float m_FadeNear = 0.f;
    float m_FadeFar = 0.f; // metres, nothing is drawn beyond it

    bool operator==(const GlowLook&) const = default;
};

static_assert(sizeof(GlowLook) == 0x38);

// The level's glow settings: one object of the game that holds the colours and distances of every type. They are
// written with the game's own property setters, which also tell the renderer. Game thread only.
//
// The object is looked up for every use and never kept. Functions return null when it worked, otherwise why not.
class GlowLooks {
public:
    static constexpr std::array<uint8_t, 3> c_Types { 24, 23, 19 }; // the ones that can be written
    static constexpr uint8_t c_ReferenceType = 8;                   // contract target, which the game shows in Instinct

    const char* Init(uintptr_t p_ModuleBase);

    const char* Read(uint8_t p_Type, GlowLook& p_Look) const;
    const char* MakeBright(uint8_t p_Type);
    const char* PutBack(uint8_t p_Type);

    bool IsBright(uint8_t p_Type) const;
    bool IsAnyBright() const;

    // After a level change: forgets the types the game has given its own look again.
    void ForgetReplaced();

private:
    struct Change {
        bool m_IsOn = false;
        GlowLook m_Old;
        GlowLook m_Ours;
    };

    const char* FindSettings(uintptr_t& p_Settings) const;
    const char* Write(uint8_t p_Type, const GlowLook& p_Look) const;

    uintptr_t m_ModuleBase = 0; // stays 0 when the setters are not the known ones
    std::array<Change, c_Types.size()> m_Changes {};
};
