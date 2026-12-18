# test
line2
# tinyregex

A small regular-expression engine in modern C++17, built from scratch on **Thompson's NFA construction**, plus `tre`, a grep-style command-line tool that uses it.

Backtracking engines (PCRE, Python's `re`, `std::regex`) can take **exponential time** on certain patterns. tinyregex simulates every possible path at once, so matching is always **O(n · m)**: input length times pattern size. No catastrophic backtracking, ever.

```
   n  tinyregex(ms) std::regex(ms)
   4          0.010          0.011
   8          0.007          0.010
  12          0.006          0.132
  16          0.008          2.816
  20          0.010         53.910
  24          0.025       1014.978     <- ~40,000x slower
  28          0.023      (skipped)
```
<sub>Pattern `a?ⁿaⁿ` matched against `aⁿ` (`bench/bench.cpp`, g++ 13, -O3).</sub>

## Features

| Syntax | Meaning |
|---|---|
| `abc` | literals, concatenation |
| `a\|b` | alternation |
| `*` `+` `?` | zero-or-more, one-or-more, optional |
| `{m}` `{m,}` `{m,n}` | counted repetition |
| `( … )` | grouping |
| `.` | any character except newline |
| `[a-z0-9_]` `[^…]` | character classes, ranges, negation |
| `\d \w \s \D \W \S` | shorthand classes (also inside `[]`) |
| `^` `$` | start / end anchors |
| `\. \( \n \t` … | escapes |
| `-i` flag | case-insensitive matching |

Search semantics are **leftmost-longest** (POSIX style).

## How it works

```
pattern ──► recursive-descent parser ──► NFA fragments ──► state-set simulation
            (Thompson construction)      (Char / Split /    (sparse-set thread lists,
                                          Match / ^ / $)     one pass over input)
```

1. **Parsing → NFA.** A recursive-descent parser (`alt → concat → repeat → atom`) emits NFA *fragments* directly. Each fragment is a start state plus a list of dangling edges ("holes") that get patched when fragments are combined. `*`, `+`, `?` and `|` each add a single `Split` state with two ε-edges. Counted repetition `x{m,n}` is expanded by re-parsing the atom's text.
2. **Simulation.** Instead of trying one path and backtracking, the matcher keeps the *set* of all NFA states it could be in. For each input byte it advances every state at once, following ε-edges with an explicit stack. State sets are **sparse sets** (Briggs–Torczon), so clearing and membership checks are O(1).
3. **Leftmost-longest search.** Each thread remembers where it started. New threads are injected at each position only until a match is found; after that, threads starting later are discarded, and the longest match from the leftmost start wins.

Character sets are stored as a 256-bit `std::bitset`, so `[a-z]`, `\w` and `.` all cost one transition.

## Build

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build        # or ./build/tre_tests
./build/tre_bench
```

## Usage

```bash
# grep-style search
./build/tre -n 'error \d{3}' server.log
./build/tre -i -c 'warning' *.log
./build/tre -o '\w+@\w+\.(com|in)' contacts.txt
cat words.txt | ./build/tre -x '[a-z]{5}'

# highlight matches
./build/tre --color 'TODO|FIXME' src/*.cpp

# draw the compiled NFA
./build/tre --dot 'a(b|c)*d' | dot -Tpng -o nfa.png
```

| Flag | Effect |
|---|---|
| `-i` | ignore case |
| `-n` | line numbers |
| `-c` | count matching lines |
| `-v` | invert match |
| `-o` | print only matched parts |
| `-x` | whole line must match |
| `--color` | highlight matches |
| `--dot` | print the NFA as Graphviz DOT |

Bad patterns get a pointer to the problem:

```
$ tre 'a(b'
tre: bad pattern: unmatched '(' at position 1
  a(b
   ^
```

## Library API

```cpp
#include "tinyregex.hpp"

tre::Regex re("\\d{3}-\\d{4}");
re.full_match("555-1234");          // true
auto m = re.search("call 555-1234"); // m.begin = 5, m.end = 13
auto all = re.find_all("1 22 333");  // three matches
std::string dot = re.to_dot();       // Graphviz of the NFA
```

## Testing

`tests/test_main.cpp` has 60+ unit tests (operators, classes, anchors, counted repetition, error reporting, pathological inputs) and a **differential fuzzer**: it generates 3,000 random patterns, matches each against 20 random strings, and compares the result with `std::regex`. Current result: **60,000 comparisons, 0 mismatches.** CI runs the full suite on every push.

## Project layout

```
include/tinyregex.hpp   public API
src/tinyregex.cpp       parser, NFA construction, simulation
src/main.cpp            `tre` command-line tool
tests/test_main.cpp     unit tests + differential fuzzer
bench/bench.cpp         pathological-pattern and throughput benchmark
```

## Not supported (by design)

Backreferences (`\1`) and lookaround need backtracking or other machinery and break the linear-time guarantee, so they are left out. RE2 and Rust's `regex` crate make the same trade-off. Capture groups are not reported (matching only).

## References

- Ken Thompson, *Regular Expression Search Algorithm* (CACM, 1968)
- Russ Cox, [*Regular Expression Matching Can Be Simple And Fast*](https://swtch.com/~rsc/regexp/regexp1.html)
