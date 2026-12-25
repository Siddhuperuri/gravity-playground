#pragma once

#include <string_view>

namespace gravity {

// How well a search matches a name, higher is better; 0 if its letters do not all appear in order.
// Letters that start a word or follow each other count more, so "bs" finds "Bake simulation" first.
inline int FuzzyScore(std::string_view query, std::string_view text) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    int score = 1;
    std::size_t at = 0, previous = std::string_view::npos;
    for (const char q : query) {
        if (q == ' ') continue;
        std::size_t best = std::string_view::npos;
        for (std::size_t i = at; i < text.size(); ++i) {
            if (lower(text[i]) != lower(q)) continue;
            const bool follows = previous != std::string_view::npos && i == previous + 1;
            const bool starts = i == 0 || text[i - 1] == ' ' || text[i - 1] == '-' || text[i - 1] == '(';
            if (best == std::string_view::npos) best = i;
            if (!follows && !starts) continue;
            score += follows ? 8 : 6;
            best = i;
            break;
        }
        if (best == std::string_view::npos) return 0;
        previous = best;
        at = best + 1;
        ++score;
    }
    return score * 100 - static_cast<int>(text.size() < 90 ? text.size() : 90);  // of equals, the shorter name
}

}
