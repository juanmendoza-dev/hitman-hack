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
    static constexpr std::array<uint8_t, 3> c_Types { 24, 23, 29 }; // the ones that can be written
    static constexpr uint8_t c_ReferenceType = 8;               // contract target, which the game shows in Instinct
    static constexpr float c_FadeNear = 150.f;                  // up to here a painted type has its full colour

    using Color = std::array<float, 4>;

    const char* Init(uintptr_t p_ModuleBase);

    const char* Read(uint8_t p_Type, GlowLook& p_Look) const;
    const char* Paint(uint8_t p_Type, const Color& p_Body, const Color& p_Edge);
    const char* Recolor(uint8_t p_Type, const Color& p_Color); // of a painted one. Colours the game has changed are left alone
    const char* Hide(uint8_t p_Type); // everything is too far away for it, so the game gives it no mark and draws nothing
    const char* PutBack(uint8_t p_Type);

    bool IsPainted(uint8_t p_Type) const;
    bool IsAnyPainted() const;
    bool HasGameChangedAny() const; // since they were painted

    // The settings object may go with the level or stay. PutBack finds out which.
    void OnLevelCleared();

private:
    struct Painted {
        bool m_IsOn = false;
        bool m_IsFromOldLevel = false;
        GlowLook m_Old;
        GlowLook m_Ours;
    };

    const char* FindSettings(uintptr_t& p_Settings) const;
    const char* Change(uint8_t p_Type, const GlowLook& p_Look);
    const char* Write(uint8_t p_Type, const GlowLook& p_Look, size_t p_Properties) const; // the first so many

    uintptr_t m_ModuleBase = 0; // stays 0 when the setters are not the known ones
    std::array<Painted, c_Types.size()> m_Painted {};
};
