// tinyregex — a small regex engine built on Thompson's NFA construction.
// Matching runs in O(n * m) time (n = input length, m = pattern size),
// so it never blows up on patterns that make backtracking engines exponential.
#pragma once

#include <bitset>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace tre {

class RegexError : public std::runtime_error {
public:
    RegexError(const std::string& msg, size_t pos)
        : std::runtime_error(msg + " at position " + std::to_string(pos)), pos_(pos) {}
    size_t position() const { return pos_; }
private:
    size_t pos_;
};

// One NFA state. Split states have two epsilon edges (out, out1);
// char states consume one byte that is in `set`; Match accepts.
struct State {
    enum Kind : uint8_t { Char, Split, Match, Bol, Eol };
    Kind kind;
    std::bitset<256> set;   // used when kind == Char
    int out = -1;
    int out1 = -1;
};

struct MatchResult {
    bool found = false;
    size_t begin = 0;
    size_t end = 0;
};

class Regex {
public:
    explicit Regex(std::string_view pattern, bool ignore_case = false);

    // Whole input must match the pattern.
    bool full_match(std::string_view text) const;
    // Leftmost-longest match anywhere in the input.
    MatchResult search(std::string_view text) const;
    // All non-overlapping matches, left to right.
    std::vector<MatchResult> find_all(std::string_view text) const;

    size_t state_count() const { return states_.size(); }
    const std::string& pattern() const { return pattern_; }
    // Graphviz DOT dump of the compiled NFA.
    std::string to_dot() const;

private:
    std::string pattern_;
    bool icase_;
    std::vector<State> states_;
    int start_ = -1;

    MatchResult run(std::string_view text, size_t from, bool anchored, bool need_end) const;
    friend class Compiler;
};

} // namespace tre
