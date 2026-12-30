#pragma once

#include <cstdint>

// The game's own two calls that put a glow type over the one a model has, and take it off again. The game remembers the
// old type itself. Game thread only.
//
// Every function returns null when it worked, otherwise why it did nothing.
class GlowOverride {
public:
    struct State {
        uint8_t m_Type = 0;
        uint8_t m_TypeBelow = 0; // what comes back when the override goes
        bool m_IsOn = false;
    };

    // What the renderer keeps for a model. It says why a glow is missing.
    struct Drawn {
        uint8_t m_Type = 0;
        uint8_t m_Fade = 0;      // 0: the glow wasn't in the last picture, 255: fully
        bool m_IsHidden = false; // by the game. No glow type draws it then
    };

    const char* Init(uintptr_t p_ModuleBase);

    const char* Read(uintptr_t p_Model, State& p_State) const;
    const char* Set(uintptr_t p_Model, uint8_t p_Type) const;
    const char* Clear(uintptr_t p_Model) const;

    // Only reads. False when the renderer doesn't have the model.
    bool ReadDrawn(uintptr_t p_Model, Drawn& p_Drawn) const;

    // Which class a refused model is, for the log: where its vtable is in the exe. 0 when it can't be read.
    uintptr_t ReadKind(uintptr_t p_Model) const;

private:
    const char* FindProblem(uintptr_t p_Model) const;

    uintptr_t m_ModuleBase = 0; // stays 0 on another game build
};
