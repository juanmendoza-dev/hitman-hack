#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Two colours on one body: the hidden one where something is in front of it, the seen one where nothing is.
//
// The game draws all glows of a view in one call. This hooks it. The game's own call runs first, and our NPCs take no part
// in it. Then the same drawing is called again with only our NPCs in it: once in red, the whole shape and through walls,
// and over that in green, with a type that is drawn only where nothing is in front. So the graphics card cuts the green at
// the wall's edge, in every picture.
//
// It works on the thread that draws. Every type is put back before the hook returns.
namespace SplitDraw {
    constexpr uint8_t c_CoveredType = 24; // what our NPCs have, and the red drawing
    constexpr uint8_t c_VisibleType = 29; // during the green drawings
    constexpr uint8_t c_SilentType = 23;  // has to be hidden (GlowLooks::Hide). Then it takes no mark, and is drawn only as part of a model

    // A drawing has 63 marks. Red takes one for each NPC, green two.
    constexpr size_t c_MostRed = 62;
    constexpr size_t c_MostGreen = 31;
    constexpr size_t c_MostDrawn = 62; // NPCs in a view, the nearest: one red and two green drawings

    struct Counts {
        uint32_t m_Bodies = 0;   // of our NPCs in the last picture
        uint32_t m_Drawn = 0;    // those that got both colours, the others have none
        uint32_t m_Shapes = 0;   // that they are made of
        uint32_t m_Loose = 0;    // parts without their model
        uint32_t m_Drawings = 0; // ours
        float m_WorstTime = 0.f; // milliseconds of the drawing thread in one picture, since the last call of GetCounts
    };

    // What the green is cut with. The game moves the depth picture a little in every picture, but not the glow.
    struct DepthFacts {
        std::array<uint32_t, 2> m_Size {};      // of the glow
        std::array<uint32_t, 2> m_DepthSize {}; // the depth picture, before the game enlarges it. Only with an upscaler
        std::array<int32_t, 2> m_Upscaler {};   // the game's number for it, and what has to be 0 for it to be in use
        std::array<float, 2> m_Shift {};        // in pixels of m_Size, the most there was since the last call
    };

    // These two return null when it worked, otherwise why not.
    const char* CreateHook(uintptr_t p_ModuleBase); // leaves it off. Can be called again
    const char* Start();

    void Stop();
    void Pause(); // any thread: from now on it only passes the game's call on, until the next Start

    // Game thread.
    const char* GetProblem(); // why the last picture wasn't split, null: it was
    Counts GetCounts();
    DepthFacts GetDepthFacts();
}
