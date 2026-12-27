// A program whose coverage is known: "run", "partly" and "never" at the end of a line are what the report has to say about
// it. test_coverage.py compares them. Lines without a word have no code, or it doesn't matter which one they get.
#include <Windows.h>
#include <cstdio>

#include "known.h"

namespace {
    volatile int g_Sum = 0;
    int* volatile g_Null = nullptr;

    int Fault() {
        g_Sum = g_Sum + 1; // run
        g_Sum = *g_Null; // run
        return g_Sum; // blind spot: it crashed on the line above, but this one is shown as run
    }

    int CallsFault() {
        g_Sum = g_Sum + 1; // run
        const int s_Result = Fault(); // partly
        g_Sum = g_Sum + 2; // never
        return s_Result; // never
    }

    int Guarded() {
        __try {
            return CallsFault(); // partly
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 1; // run
        }
    }

    int Branches(int p_X) {
        if (p_X > 100) return 1; // partly
        const auto s_Later = [&] { return p_X + 5; }; // partly
        if (p_X < 0 && s_Later() > 3) { // partly
            return 2; // never
        }
        return p_X ? 3 : 4; // partly
    }

    int InTwoRuns(int p_Runs) {
        return p_Runs > 1 ? 5 : 6; // partly
    }

    template <class T>
    T Twice(T p_X) {
        if (p_X > 50) { // run
            return p_X; // run
        }
        return p_X + p_X; // run
    }

    int Throws() {
        throw 1; // run
    }

    int Catches() {
        try {
            Throws(); // partly
            g_Sum = 0; // never
        } catch (int) {
            g_Sum = 1; // run
        }
        return 1; // run
    }

    int NotCalled() {
        return 7; // never
    }
}

int main(int p_Count, char**) {
    const int s_Results = Guarded() + Branches(1) + InTwoRuns(p_Count) + Twice(60) + static_cast<int>(Twice(2.f)) + Catches(); // run
    printf("PASS  sum %d %d\nALL PASSED\n", s_Results, Thing(3).Used()); // run
    fflush(stdout); // run
    TerminateProcess(GetCurrentProcess(), 0); // run
    return NotCalled(); // never
}
