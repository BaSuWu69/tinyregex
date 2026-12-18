// tre — a tiny grep built on tinyregex.
#include "tinyregex.hpp"

#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

void usage() {
    std::cerr <<
        "usage: tre [options] PATTERN [FILE...]\n"
        "  -i       ignore case\n"
        "  -n       print line numbers\n"
        "  -c       print only a count of matching lines\n"
        "  -v       invert match (print non-matching lines)\n"
        "  -o       print only the matched parts\n"
        "  -x       whole line must match\n"
        "  --dot    print the compiled NFA as Graphviz DOT and exit\n"
        "Reads stdin when no FILE is given.\n";
}

const char* RED = "\033[1;31m";
const char* RESET = "\033[0m";

} // namespace

int main(int argc, char** argv) {
    bool icase = false, number = false, count = false, invert = false, only = false,
         whole = false, dot = false, color = false;
    std::vector<std::string> files;
    std::string pattern;
    bool have_pattern = false;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--dot") dot = true;
        else if (a == "--color") color = true;
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else if (a.size() > 1 && a[0] == '-' && !have_pattern) {
            for (size_t j = 1; j < a.size(); ++j) {
                switch (a[j]) {
                    case 'i': icase = true; break;
                    case 'n': number = true; break;
                    case 'c': count = true; break;
                    case 'v': invert = true; break;
                    case 'o': only = true; break;
                    case 'x': whole = true; break;
                    default: std::cerr << "tre: unknown option -" << a[j] << "\n"; usage(); return 2;
                }
            }
        } else if (!have_pattern) { pattern = a; have_pattern = true; }
        else files.push_back(a);
    }
    if (!have_pattern) { usage(); return 2; }

    std::unique_ptr<tre::Regex> re;
    try {
        re = std::make_unique<tre::Regex>(pattern, icase);
    } catch (const tre::RegexError& e) {
        std::cerr << "tre: bad pattern: " << e.what() << "\n  " << pattern << "\n  "
                  << std::string(e.position(), ' ') << "^\n";
        return 2;
    }

    if (dot) { std::cout << re->to_dot(); return 0; }

    long total = 0;
    bool multi = files.size() > 1;
    auto scan = [&](std::istream& in, const std::string& name) {
        std::string line;
        long lineno = 0, hits = 0;
        while (std::getline(in, line)) {
            ++lineno;
            bool matched;
            std::vector<tre::MatchResult> spans;
            if (whole) matched = re->full_match(line);
            else if (only || color) { spans = re->find_all(line); matched = !spans.empty(); }
            else matched = re->search(line).found;
            if (matched == invert) continue;
            ++hits;
            if (count) continue;
            std::string prefix;
            if (multi) prefix += name + ":";
            if (number) prefix += std::to_string(lineno) + ":";
            if (only && !invert) {
                for (auto& m : spans)
                    if (m.end > m.begin) std::cout << prefix << line.substr(m.begin, m.end - m.begin) << "\n";
            } else if (color && !invert && !spans.empty()) {
                std::cout << prefix;
                size_t last = 0;
                for (auto& m : spans) {
                    std::cout << line.substr(last, m.begin - last) << RED
                              << line.substr(m.begin, m.end - m.begin) << RESET;
                    last = m.end;
                }
                std::cout << line.substr(last) << "\n";
            } else {
                std::cout << prefix << line << "\n";
            }
        }
        if (count) std::cout << (multi ? name + ":" : "") << hits << "\n";
        total += hits;
    };

    if (files.empty()) scan(std::cin, "(stdin)");
    for (auto& f : files) {
        std::ifstream in(f);
        if (!in) { std::cerr << "tre: " << f << ": cannot open\n"; continue; }
        scan(in, f);
    }
    return total > 0 ? 0 : 1;
}
