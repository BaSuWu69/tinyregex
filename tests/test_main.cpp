// Unit tests + differential fuzzing against std::regex.
#include "tinyregex.hpp"

#include <iostream>
#include <random>
#include <regex>
#include <string>

static int failures = 0, checks = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++checks;                                                            \
        if (!(cond)) {                                                       \
            ++failures;                                                      \
            std::cerr << __FILE__ << ":" << __LINE__ << ": FAILED " #cond "\n"; \
        }                                                                    \
    } while (0)

static bool full(const char* p, const char* s, bool ic = false) {
    return tre::Regex(p, ic).full_match(s);
}

static std::string first(const char* p, const char* s) {
    auto m = tre::Regex(p).search(s);
    return m.found ? std::string(s).substr(m.begin, m.end - m.begin) : "<none>";
}

static bool throws(const char* p) {
    try { tre::Regex r(p); } catch (const tre::RegexError&) { return true; }
    return false;
}

static void unit_tests() {
    // literals and concatenation
    CHECK(full("abc", "abc"));
    CHECK(!full("abc", "abd"));
    CHECK(!full("abc", "ab"));
    // operators
    CHECK(full("a*", ""));
    CHECK(full("a*", "aaaa"));
    CHECK(!full("a+", ""));
    CHECK(full("a+", "aaa"));
    CHECK(full("colou?r", "color"));
    CHECK(full("colou?r", "colour"));
    CHECK(full("cat|dog", "dog"));
    CHECK(!full("cat|dog", "cow"));
    CHECK(full("(ab)+", "ababab"));
    CHECK(!full("(ab)+", "aba"));
    CHECK(full("a(b|c)*d", "abcbcd"));
    CHECK(full("(a|)b", "b"));
    // dot and classes
    CHECK(full("a.c", "a#c"));
    CHECK(full("[a-z]+", "hello"));
    CHECK(!full("[a-z]+", "Hello"));
    CHECK(full("[^0-9]+", "abc"));
    CHECK(!full("[^0-9]+", "ab1"));
    CHECK(full("[]a]", "]"));
    CHECK(full("[a-]", "-"));
    CHECK(full("\\d{3}-\\d{4}", "555-1234"));
    CHECK(full("\\w+@\\w+\\.com", "shreyas@example.com"));
    CHECK(full("\\s*x\\s*", "  x\t"));
    CHECK(full("\\D\\W\\S", "1 b") == false);
    CHECK(full("\\D\\W\\S", "a!b"));
    // counted repetition
    CHECK(full("a{3}", "aaa"));
    CHECK(!full("a{3}", "aa"));
    CHECK(full("a{2,}", "aaaaa"));
    CHECK(!full("a{2,}", "a"));
    CHECK(full("a{1,3}", "aa"));
    CHECK(!full("a{1,3}", "aaaa"));
    CHECK(full("(ab){2}c", "ababc"));
    CHECK(full("x{0}y", "y"));
    // escapes
    CHECK(full("a\\.b", "a.b"));
    CHECK(!full("a\\.b", "axb"));
    CHECK(full("\\(\\)", "()"));
    // case insensitive
    CHECK(full("hello", "HeLLo", true));
    CHECK(full("[a-c]+", "ABC", true));
    CHECK(!full("[^a]", "A", true));
    // anchors with search
    CHECK(first("^ab", "abab") == "ab");
    CHECK(first("^b", "ab") == "<none>");
    CHECK(first("b$", "abab") == "b");
    CHECK(first("a$", "ab") == "<none>");
    // leftmost-longest search
    CHECK(first("a+", "baaab") == "aaa");
    CHECK(first("ab|abcd", "xabcdx") == "abcd");
    CHECK(first("\\d+", "order 66 then 123") == "66");
    // find_all
    {
        tre::Regex r("\\d+");
        auto all = r.find_all("a1b22c333");
        CHECK(all.size() == 3);
        CHECK(all.size() == 3 && all[2].begin == 6 && all[2].end == 9);
    }
    {
        tre::Regex r("x*");
        auto all = r.find_all("ab");  // empty matches at 0,1,2
        CHECK(all.size() == 3);
    }
    // errors
    CHECK(throws("("));
    CHECK(throws(")"));
    CHECK(throws("[abc"));
    CHECK(throws("*a"));
    CHECK(throws("a{2"));
    CHECK(throws("a{3,1}"));
    CHECK(throws("\\"));
    CHECK(throws("[z-a]"));
    CHECK(throws("\\q"));
    // pathological pattern stays linear
    {
        std::string pat, text(30, 'a');
        for (int i = 0; i < 30; ++i) pat += "a?";
        pat += text;
        CHECK(tre::Regex(pat).full_match(text));
    }
    CHECK(tre::Regex("(a*)*b").search(std::string(5000, 'a')).found == false);
}

// Random patterns over a small alphabet, compared with std::regex_match.
static std::string rand_pattern(std::mt19937& g, int depth) {
    std::uniform_int_distribution<int> pick(0, 9);
    const char* alpha = "abc";
    if (depth <= 0) {
        int k = pick(g) % 4;
        if (k == 0) return ".";
        if (k == 1) return "[ab]";
        return std::string(1, alpha[pick(g) % 3]);
    }
    int k = pick(g);
    std::string a = rand_pattern(g, depth - 1);
    switch (k) {
        case 0: case 1: return a + rand_pattern(g, depth - 1);
        case 2: return "(" + a + "|" + rand_pattern(g, depth - 1) + ")";
        case 3: return "(" + a + ")*";
        case 4: return "(" + a + ")+";
        case 5: return "(" + a + ")?";
        case 6: return "(" + a + "){1,2}";
        default: return a;
    }
}

static void fuzz() {
    std::mt19937 g(12345);
    int compared = 0, mismatches = 0;
    for (int i = 0; i < 3000; ++i) {
        std::string p = rand_pattern(g, 3);
        std::regex sr(p, std::regex::ECMAScript);
        tre::Regex tr(p);
        for (int j = 0; j < 20; ++j) {
            std::string s;
            int len = g() % 7;
            for (int k = 0; k < len; ++k) s += "abc"[g() % 3];
            bool want = std::regex_match(s, sr);
            bool got = tr.full_match(s);
            ++compared;
            if (want != got) {
                if (++mismatches <= 5)
                    std::cerr << "fuzz mismatch: /" << p << "/ on \"" << s << "\" std=" << want
                              << " tre=" << got << "\n";
            }
        }
    }
    ++checks;
    if (mismatches) ++failures;
    std::cout << "fuzz: " << compared << " comparisons vs std::regex, " << mismatches << " mismatches\n";
}

int main() {
    unit_tests();
    fuzz();
    std::cout << checks - failures << "/" << checks << " checks passed\n";
    return failures ? 1 : 0;
}
