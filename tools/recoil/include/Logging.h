#pragma once
#include <cstdio>
#include <format>
#include <string>

struct Logger {
    static inline std::string g_Last;
    template <class... A>
    static void Info(std::format_string<A...> f, A&&... a) {
        g_Last = std::format(f, std::forward<A>(a)...);
        std::printf("  log: %s\n", g_Last.c_str());
    }
    template <class... A>
    static void Error(std::format_string<A...> f, A&&... a) { Info(f, std::forward<A>(a)...); }
    template <class... A>
    static void Debug(std::format_string<A...> f, A&&... a) { Info(f, std::forward<A>(a)...); }
};
