#pragma once
#include <cstdio>
#include <format>
#include <string>

struct Logger {
    template <class... A>
    static void Info(std::format_string<A...> f, A&&... a) { std::printf("  log: %s\n", std::format(f, std::forward<A>(a)...).c_str()); }
    template <class... A>
    static void Error(std::format_string<A...> f, A&&... a) { Info(f, std::forward<A>(a)...); }
};
