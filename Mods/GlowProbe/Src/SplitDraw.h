#pragma once

#include <cstddef>
#include <cstdint>

// Two colours on one body. The game draws the glow of our NPCs as always: the whole shape, through walls. Right after
// that this calls the same drawing again, with only our NPCs in it and another type on them for that one call, a type
// that the game draws only where nothing is in front. So the visible part gets the second colour, cut at the wall's edge
// by the graphics card in every picture.
//
// It hooks one function of the game, on the thread that draws. Everything is put back before the hook returns.
namespace SplitDraw {
    constexpr uint8_t c_WholeType = 24;   // on the NPCs
    constexpr uint8_t c_VisibleType = 29; // during the second drawing only

    struct Counts {
        uint32_t m_Shapes = 0;   // in the last picture. An NPC can have more than one
        uint32_t m_Drawings = 0; // ours, in the last picture
        const char* m_Problem = nullptr;
    };

    // These two return null when it worked, otherwise why not.
    const char* CreateHook(uintptr_t p_ModuleBase); // leaves it off. Can be called again
    const char* Start();

    void Stop();
    Counts GetCounts();
}
