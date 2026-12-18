#include "tinyregex.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace tre {

namespace {

constexpr int kMaxRepeat = 1000;

// A dangling edge: the `out` (which == 0) or `out1` (which == 1) field of a state.
struct Hole { int state; int which; };

struct Frag {
    int start;
    std::vector<Hole> outs;
};

} // namespace

// Recursive-descent parser that emits NFA fragments directly (Thompson construction).
//   alt    := concat ('|' concat)*
//   concat := repeat*
//   repeat := atom ('*' | '+' | '?' | '{m}' | '{m,}' | '{m,n}')*
//   atom   := char | '.' | '^' | '$' | '(' alt ')' | '[' class ']' | '\' escape
class Compiler {
public:
    Compiler(std::string_view p, bool icase, std::vector<State>& st)
        : p_(p), icase_(icase), st_(st) {}

    int compile() {
        Frag f = alt();
        if (pos_ < p_.size()) {
            if (p_[pos_] == ')') throw RegexError("unmatched ')'", pos_);
            throw RegexError("unexpected character", pos_);
        }
        int m = add(State::Match);
        patch(f.outs, m);
        return f.start;
    }

private:
    std::string_view p_;
    bool icase_;
    std::vector<State>& st_;
    size_t pos_ = 0;

    bool eof() const { return pos_ >= p_.size(); }
    char peek() const { return p_[pos_]; }

    int add(State::Kind k) {
        if (st_.size() > 200000) throw RegexError("pattern too large", pos_);
        State s;
        s.kind = k;
        st_.push_back(s);
        return static_cast<int>(st_.size()) - 1;
    }

    void patch(const std::vector<Hole>& holes, int target) {
        for (auto h : holes) (h.which ? st_[h.state].out1 : st_[h.state].out) = target;
    }

    Frag epsilon() {
        int s = add(State::Split);  // split with a single edge acts as a no-op
        return {s, {{s, 0}}};
    }

    Frag charset(const std::bitset<256>& set) {
        int s = add(State::Char);
        st_[s].set = set;
        if (icase_) {
            for (int c = 0; c < 256; ++c) {
                if (set[c] && std::isalpha(c)) {
                    st_[s].set[std::tolower(c)] = true;
                    st_[s].set[std::toupper(c)] = true;
                }
            }
        }
        return {s, {{s, 0}}};
    }

    Frag literal(unsigned char c) {
        std::bitset<256> b;
        b[c] = true;
        return charset(b);
    }

    Frag cat(Frag a, Frag b) {
        patch(a.outs, b.start);
        return {a.start, std::move(b.outs)};
    }

    Frag alt() {
        Frag left = concat();
        while (!eof() && peek() == '|') {
            ++pos_;
            Frag right = concat();
            int s = add(State::Split);
            st_[s].out = left.start;
            st_[s].out1 = right.start;
            left.outs.insert(left.outs.end(), right.outs.begin(), right.outs.end());
            left = {s, std::move(left.outs)};
        }
        return left;
    }

    Frag concat() {
        std::vector<Frag> parts;
        while (!eof() && peek() != '|' && peek() != ')') parts.push_back(repeat());
        if (parts.empty()) return epsilon();
        Frag f = parts[0];
        for (size_t i = 1; i < parts.size(); ++i) f = cat(f, parts[i]);
        return f;
    }

    Frag star(Frag f) {
        int s = add(State::Split);
        st_[s].out = f.start;
        patch(f.outs, s);
        return {s, {{s, 1}}};
    }

    Frag plus(Frag f) {
        int s = add(State::Split);
        st_[s].out = f.start;
        patch(f.outs, s);
        return {f.start, {{s, 1}}};
    }

    Frag quest(Frag f) {
        int s = add(State::Split);
        st_[s].out = f.start;
        f.outs.push_back({s, 1});
        return {s, std::move(f.outs)};
    }

    bool parse_int(int& v) {
        size_t start = pos_;
        v = 0;
        while (!eof() && std::isdigit(static_cast<unsigned char>(peek()))) {
            v = v * 10 + (peek() - '0');
            if (v > kMaxRepeat) throw RegexError("repeat count too large", start);
            ++pos_;
        }
        return pos_ > start;
    }

    Frag repeat() {
        size_t atom_begin = pos_;
        Frag f = atom();
        size_t atom_end = pos_;
        while (!eof()) {
            char c = peek();
            if (c == '*') { ++pos_; f = star(f); }
            else if (c == '+') { ++pos_; f = plus(f); }
            else if (c == '?') { ++pos_; f = quest(f); }
            else if (c == '{') {
                size_t brace = pos_++;
                int lo, hi;
                if (!parse_int(lo)) throw RegexError("expected number in {}", pos_);
                hi = lo;
                bool unbounded = false;
                if (!eof() && peek() == ',') {
                    ++pos_;
                    if (!parse_int(hi)) unbounded = true;
                }
                if (eof() || peek() != '}') throw RegexError("unterminated {", brace);
                ++pos_;
                if (!unbounded && hi < lo) throw RegexError("bad repeat range", brace);
                size_t after = pos_;
                // Counted repetition is expanded by re-parsing the atom's text.
                // Only a bare atom may be counted directly (e.g. a{2}, (ab){3}).
                if (atom_end != brace) throw RegexError("nested quantifier before {", brace);
                auto again = [&]() {
                    size_t save = pos_;
                    pos_ = atom_begin;
                    Frag g = atom();
                    pos_ = save;
                    return g;
                };
                bool used = false;
                auto copy = [&]() {
                    if (!used) { used = true; return f; }
                    return again();
                };
                std::vector<Frag> pieces;
                for (int i = 0; i < lo; ++i) pieces.push_back(copy());
                if (unbounded) pieces.push_back(star(copy()));
                else for (int i = lo; i < hi; ++i) pieces.push_back(quest(copy()));
                if (pieces.empty()) {
                    f = epsilon();  // x{0} matches the empty string
                } else {
                    Frag result = pieces[0];
                    for (size_t i = 1; i < pieces.size(); ++i) result = cat(result, pieces[i]);
                    f = result;
                }
                pos_ = after;
                atom_end = static_cast<size_t>(-1);  // further {} would be ambiguous
            } else break;
        }
        return f;
    }

    static std::bitset<256> class_for(char e) {
        std::bitset<256> b;
        for (int c = 0; c < 256; ++c) {
            bool in = false;
            switch (std::tolower(e)) {
                case 'd': in = std::isdigit(c); break;
                case 'w': in = std::isalnum(c) || c == '_'; break;
                case 's': in = std::isspace(c); break;
            }
            b[c] = in;
        }
        if (std::isupper(static_cast<unsigned char>(e))) b.flip();
        return b;
    }

    static bool is_class_escape(char e) {
        return std::string_view("dDwWsS").find(e) != std::string_view::npos;
    }

    unsigned char escape_char(char e) {
        switch (e) {
            case 'n': return '\n';
            case 't': return '\t';
            case 'r': return '\r';
            case '0': return '\0';
            default:
                if (std::isalnum(static_cast<unsigned char>(e)))
                    throw RegexError(std::string("unknown escape \\") + e, pos_ - 1);
                return static_cast<unsigned char>(e);
        }
    }

    Frag bracket() {
        size_t open = pos_ - 1;
        std::bitset<256> set;
        bool negate = false;
        if (!eof() && peek() == '^') { negate = true; ++pos_; }
        bool first = true;
        while (true) {
            if (eof()) throw RegexError("unterminated [", open);
            char c = peek();
            if (c == ']' && !first) { ++pos_; break; }
            first = false;
            ++pos_;
            unsigned char lo;
            if (c == '\\') {
                if (eof()) throw RegexError("trailing backslash", pos_);
                char e = p_[pos_++];
                if (is_class_escape(e)) { set |= class_for(e); continue; }
                lo = escape_char(e);
            } else {
                lo = static_cast<unsigned char>(c);
            }
            if (pos_ + 1 < p_.size() && peek() == '-' && p_[pos_ + 1] != ']') {
                ++pos_;
                char h = p_[pos_++];
                unsigned char hi = static_cast<unsigned char>(h);
                if (h == '\\') {
                    if (eof()) throw RegexError("trailing backslash", pos_);
                    hi = escape_char(p_[pos_++]);
                }
                if (hi < lo) throw RegexError("bad range in []", pos_ - 1);
                for (int x = lo; x <= hi; ++x) set[x] = true;
            } else {
                set[lo] = true;
            }
        }
        if (icase_) {
            for (int c = 0; c < 256; ++c)
                if (set[c] && std::isalpha(c)) { set[std::tolower(c)] = true; set[std::toupper(c)] = true; }
        }
        if (negate) set.flip();
        bool save = icase_;
        icase_ = false;  // case folding already applied before negation
        Frag f = charset(set);
        icase_ = save;
        return f;
    }

    Frag atom() {
        if (eof()) throw RegexError("unexpected end of pattern", pos_);
        char c = p_[pos_++];
        switch (c) {
            case '(': {
                size_t open = pos_ - 1;
                Frag f = alt();
                if (eof() || peek() != ')') throw RegexError("unmatched '('", open);
                ++pos_;
                return f;
            }
            case '[': return bracket();
            case '.': {
                std::bitset<256> b;
                b.set();
                b['\n'] = false;
                return charset(b);
            }
            case '^': { int s = add(State::Bol); return {s, {{s, 0}}}; }
            case '$': { int s = add(State::Eol); return {s, {{s, 0}}}; }
            case '*': case '+': case '?': case '{':
                throw RegexError(std::string("nothing to repeat before '") + c + "'", pos_ - 1);
            case '\\': {
                if (eof()) throw RegexError("trailing backslash", pos_ - 1);
                char e = p_[pos_++];
                if (is_class_escape(e)) return charset(class_for(e));
                return literal(escape_char(e));
            }
            default:
                return literal(static_cast<unsigned char>(c));
        }
    }
};

Regex::Regex(std::string_view pattern, bool ignore_case)
    : pattern_(pattern), icase_(ignore_case) {
    Compiler c(pattern, ignore_case, states_);
    start_ = c.compile();
}

namespace {

struct Thread { int state; size_t start; };

// Sparse set (Briggs & Torczon) for O(1) clear and membership.
class StateList {
public:
    explicit StateList(size_t n) : dense_(n), sparse_(n) {}
    bool contains(int s) const {
        size_t i = sparse_[s];
        return i < size_ && dense_[i].state == s;
    }
    void push(Thread t) { sparse_[t.state] = size_; dense_[size_++] = t; }
    void clear() { size_ = 0; }
    size_t size() const { return size_; }
    const Thread& operator[](size_t i) const { return dense_[i]; }
private:
    std::vector<Thread> dense_;
    std::vector<size_t> sparse_;
    size_t size_ = 0;
};

} // namespace

MatchResult Regex::run(std::string_view text, size_t from, bool anchored, bool need_end) const {
    StateList cur(states_.size()), next(states_.size());
    std::vector<int> stack;
    MatchResult best;

    // Follow epsilon edges from `s`, adding every reachable state to `list`.
    auto add = [&](StateList& list, int s0, size_t start, size_t pos) {
        stack.push_back(s0);
        while (!stack.empty()) {
            int s = stack.back();
            stack.pop_back();
            if (s < 0 || list.contains(s)) continue;
            list.push({s, start});
            const State& st = states_[s];
            switch (st.kind) {
                case State::Split:
                    // push out1 first so out is explored first
                    stack.push_back(st.out1);
                    stack.push_back(st.out);
                    break;
                case State::Bol:
                    if (pos == 0) stack.push_back(st.out);
                    break;
                case State::Eol:
                    if (pos == text.size()) stack.push_back(st.out);
                    break;
                default: break;
            }
        }
    };

    for (size_t pos = from;; ++pos) {
        // Inject a new thread at this position unless a match already started earlier.
        if (!best.found && (pos == from || !anchored)) add(cur, start_, pos, pos);

        for (size_t i = 0; i < cur.size(); ++i) {
            const Thread& t = cur[i];
            if (states_[t.state].kind != State::Match) continue;
            if (need_end && pos != text.size()) continue;
            if (!best.found || t.start < best.begin ||
                (t.start == best.begin && pos > best.end)) {
                best = {true, t.start, pos};
            }
        }

        if (pos >= text.size() || cur.size() == 0) {
            if (pos >= text.size() || best.found || anchored) break;
            continue;  // nothing alive yet; next iteration injects a fresh thread
        }

        unsigned char c = static_cast<unsigned char>(text[pos]);
        next.clear();
        for (size_t i = 0; i < cur.size(); ++i) {
            const Thread& t = cur[i];
            // Once we have a match, later-starting threads can never win.
            if (best.found && t.start > best.begin) continue;
            const State& st = states_[t.state];
            if (st.kind == State::Char && st.set[c]) add(next, st.out, t.start, pos + 1);
        }
        std::swap(cur, next);
    }
    return best;
}

bool Regex::full_match(std::string_view text) const {
    return run(text, 0, true, true).found;
}

MatchResult Regex::search(std::string_view text) const {
    return run(text, 0, false, false);
}

std::vector<MatchResult> Regex::find_all(std::string_view text) const {
    std::vector<MatchResult> out;
    size_t from = 0;
    while (from <= text.size()) {
        MatchResult m = run(text, from, false, false);
        if (!m.found) break;
        out.push_back(m);
        from = (m.end == m.begin) ? m.end + 1 : m.end;
    }
    return out;
}

std::string Regex::to_dot() const {
    std::ostringstream o;
    o << "digraph NFA {\n  rankdir=LR;\n  node [shape=circle, fontname=\"Helvetica\"];\n";
    o << "  start [shape=point];\n  start -> " << start_ << ";\n";
    auto label = [](const std::bitset<256>& s) {
        if (s.count() == 1) {
            for (int c = 0; c < 256; ++c)
                if (s[c]) {
                    if (std::isgraph(c) && c != '"' && c != '\\') return std::string(1, char(c));
                    return std::string("0x") + "0123456789abcdef"[c >> 4] + "0123456789abcdef"[c & 15];
                }
        }
        if (s.count() >= 255) return std::string("any");
        return "[" + std::to_string(s.count()) + " chars]";
    };
    for (size_t i = 0; i < states_.size(); ++i) {
        const State& s = states_[i];
        switch (s.kind) {
            case State::Match: o << "  " << i << " [shape=doublecircle];\n"; break;
            case State::Char: o << "  " << i << " -> " << s.out << " [label=\"" << label(s.set) << "\"];\n"; break;
            case State::Bol: o << "  " << i << " -> " << s.out << " [label=\"^\"];\n"; break;
            case State::Eol: o << "  " << i << " -> " << s.out << " [label=\"$\"];\n"; break;
            case State::Split:
                if (s.out >= 0) o << "  " << i << " -> " << s.out << " [label=\"ε\", style=dashed];\n";
                if (s.out1 >= 0) o << "  " << i << " -> " << s.out1 << " [label=\"ε\", style=dashed];\n";
                break;
        }
    }
    o << "}\n";
    return o.str();
}

} // namespace tre
