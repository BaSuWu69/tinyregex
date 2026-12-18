// Benchmark: the classic pathological pattern a?^n a^n against a^n.
// Backtracking engines (std::regex here) take exponential time; tinyregex stays linear-ish.
#include "tinyregex.hpp"

#include <chrono>
#include <cstdio>
#include <regex>
#include <string>

using Clock = std::chrono::steady_clock;

static double ms_since(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

int main() {
    std::printf("%4s %14s %14s\n", "n", "tinyregex(ms)", "std::regex(ms)");
    for (int n = 4; n <= 28; n += 4) {
        std::string pat, text(n, 'a');
        for (int i = 0; i < n; ++i) pat += "a?";
        pat += text;

        auto t0 = Clock::now();
        bool a = tre::Regex(pat).full_match(text);
        double ours = ms_since(t0);

        double theirs = -1;
        if (n <= 24) {  // beyond this std::regex takes minutes
            t0 = Clock::now();
            bool b = std::regex_match(text, std::regex(pat));
            theirs = ms_since(t0);
            if (a != b) std::printf("result mismatch at n=%d\n", n);
        }
        if (theirs < 0) std::printf("%4d %14.3f %14s\n", n, ours, "(skipped)");
        else std::printf("%4d %14.3f %14.3f\n", n, ours, theirs);
    }

    // Throughput on a large log-like input.
    std::string big;
    for (int i = 0; i < 200000; ++i) big += "user" + std::to_string(i) + "@mail.com GET /api/v1/items 200\n";
    tre::Regex r("\\w+@\\w+\\.com");
    auto t0 = Clock::now();
    size_t hits = r.find_all(big).size();
    double ms = ms_since(t0);
    std::printf("\nfind_all over %.1f MB: %zu matches in %.1f ms (%.1f MB/s)\n",
                big.size() / 1e6, hits, ms, big.size() / 1e3 / ms);
}
