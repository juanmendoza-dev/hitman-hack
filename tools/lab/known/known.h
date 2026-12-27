#pragma once

inline int NeverCalled(int p_X) {
    return p_X + 1;
}

struct Thing {
    int m_Value;

    explicit Thing(int p_Value) : m_Value { p_Value } {} // run
    int Used() const { return m_Value; } // run
    int Unused() const { return 2; }
};

template <class T>
T NeverMade(T p_X) {
    return p_X * 2;
}
