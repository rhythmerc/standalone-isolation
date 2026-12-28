#include "mother/spelling.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <set>
#include <sstream>
#include <vector>

namespace iso {

namespace {

bool small(char c) { return c >= 'a' && c <= 'z'; }

// Short words that are meant as they are, however rare. (The model knows many more of up to four letters, but most of them are of other languages, and here only slips.)
bool brief(const std::string& w) {
    static const auto all = [] {
        std::istringstream in("ad ads aged ah ai aid ali ann ant art ate aye bag bat bay bet bin bind bit borg bow bug cab cam car cart cast chip cm crop dan dare dies dj doom "
                              "dose dr drew ear eyed fake fan far fare fat fear fell foe fog fold fond ford fore fort ft fuel funk gay gear gig gold ha hay herd hers hi hood horn "
                              "hour hp hq hr ii ion iv jade jake jane jars jon jr kgb kong lane lb lime luke lust mace marc mare mere mg mm mob mode mon mono moon mp mr ms neat nest "
                              "net nod noon nor oh owen ox pc pike pm rake rate rid rook rot sat seed sees shed shy sir sr sue sued tale tame tar tear thus tile tour tram uh um user "
                              "uss van vile vs wax wed whip whoa won worm yell yo");
        return std::set<std::string>{std::istream_iterator<std::string>(in), {}};
    }();
    return all.contains(w);
}

// Two keys side by side on her keyboard (viewer/prompt_picture.h): in the same row, or above or below each other.
bool beside(char a, char b) {
    static const auto places = [] {
        std::array<std::pair<int, int>, 26> p;
        int row = 0;
        for (const std::string_view keys : {"qwertyuiop", "asdfghjkl", "zxcvbnm"}) { for (size_t i = 0; i < keys.size(); i++) p[size_t(keys[i] - 'a')] = {int(i), row}; row++; }
        return p;
    }();
    const auto [x, y] = places[size_t(a - 'a')];
    const auto [u, v] = places[size_t(b - 'a')];
    return a != b && std::abs(x - u) <= 1 && std::abs(y - v) <= 1;
}

// How far what was typed is from a word, in slips: the likely ones are half a slip each.
float far(const std::string& typed, const std::string& word) {
    const size_t n = typed.size(), m = word.size();
    std::vector<std::vector<float>> d(n + 1, std::vector<float>(m + 1));
    for (size_t i = 0; i <= n; i++) d[i][0] = float(i);
    for (size_t j = 0; j <= m; j++) d[0][j] = float(j);
    for (size_t i = 1; i <= n; i++) {
        const char c = typed[i - 1];
        const auto also = [&](size_t k) { return typed[k] == c || beside(typed[k], c); }; // hit together with its neighbour
        const float much = (i > 1 && also(i - 2)) || (i < n && also(i)) ? 0.5f : 1.0f;
        for (size_t j = 1; j <= m; j++) {
            const char w = word[j - 1];
            d[i][j] = std::min({d[i - 1][j] + much, d[i][j - 1] + (j > 1 && w == word[j - 2] ? 0.5f : 1.0f), d[i - 1][j - 1] + (c == w ? 0.0f : beside(c, w) ? 0.5f : 1.0f)});
            if (i > 1 && j > 1 && c == word[j - 2] && typed[i - 2] == w) d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 0.5f);
        }
    }
    return d[n][m];
}
int unlike(const std::string& a, const std::string& b) { // letters that are not in both: quick
    std::array<int, 26> n{};
    for (const char c : a) n[size_t(c - 'a')]++;
    for (const char c : b) n[size_t(c - 'a')]--;
    int all = 0;
    for (const int x : n) all += std::abs(x);
    return all;
}

} // namespace

void Spelling::counts(std::string_view text) {
    std::string w;
    for (size_t i = 0; i <= text.size(); i++) {
        const char c = i < text.size() ? text[i] >= 'A' && text[i] <= 'Z' ? char(text[i] - 'A' + 'a') : text[i] : ' ';
        if (small(c)) w += c; else if (!w.empty()) own_[w]++, w.clear();
    }
}

void Spelling::knows(const std::map<std::string, int>& words) {
    forgets();
    for (const auto& [w, times] : words) {
        if (!std::all_of(w.begin(), w.end(), small)) continue;
        known_.emplace(w, times);
        if (times > 0) often_[w] += times;
    }
    for (const auto& [w, times] : often_) all_ += times;
}

double Spelling::rare(const std::string& w) const { const auto at = often_.find(w); return std::log(all_ / (1 + (at == often_.end() ? 0 : at->second))); }

std::string Spelling::word(const std::string& x) const {
    if (x.size() < 2 || whole(x) || brief(x)) return x;
    const size_t n = x.size();
    const bool other = known_.contains(x); // (a short word of the language, or of another one: only if it is very near to one that is common)
    std::pair<double, std::string> best{1e9, x};
    for (const auto& [v, times] : often_) {
        const size_t m = v.size();
        if (m < 2 || m > n + 2 || n > m + 2 || (n < 3 && times < 40) || (other && times < 40) || unlike(x, v) > 4) continue;
        const float k = far(x, v);
        if (k <= (n < 6 ? 1 : 2) && (!other || k <= (n < 3 ? 1 : 0.5f))) best = std::min(best, {4 * double(k) + (x[0] != v[0]) + rare(v), v}); // how unlikely the slip is, and how rare the word
    }
    // Words without a space between them.
    const std::function<void(size_t, int, double, const std::string&)> parts = [&](size_t from, int more, double sum, const std::string& before) {
        for (size_t end = from + 1; end <= n; end++) {
            if (end < n && more == 0) continue;
            const std::string w = x.substr(from, end - from);
            const auto at = often_.find(w);
            if (at == often_.end() || (w.size() == 1 && w != "a" && w != "i") || (w.size() < 4 && at->second < 8)) continue;
            const double now = sum + rare(w);
            if (end < n) parts(end, more - 1, now + 2, before + w + " "); else if (from > 0) best = std::min(best, {now, before + w});
        }
    };
    if (n > 4) parts(0, 3, 0, "");
    return best.second;
}

std::string Spelling::better(const std::string& question) const {
    if (known_.empty()) return question;
    std::vector<std::string> t; // words, and what is between them
    for (const char c : question) if (t.empty() || small(c) != small(t.back()[0])) t.emplace_back(1, c); else t.back() += c;
    const auto has = [this](const std::string& w) { return often_.contains(w); };
    for (size_t k = 0; k + 2 < t.size();) { // a space inside a word
        if (small(t[k][0]) && t[k + 1] == " " && has(t[k] + t[k + 2]) && !(has(t[k]) && has(t[k + 2])) && !(k + 4 < t.size() && t[k + 3] == " " && has(t[k + 2] + t[k + 4])))
            t[k] += t[k + 2], t.erase(t.begin() + std::ptrdiff_t(k) + 1, t.begin() + std::ptrdiff_t(k) + 3);
        else k++;
    }
    std::string all;
    for (size_t k = 0; k < t.size(); k++) { // (what stands around the ' of "i've" and "won't" is no word)
        const bool part = (k > 0 && t[k - 1] == "'") || (k + 2 < t.size() && t[k + 1] == "'" && t[k + 2] == "t");
        all += small(t[k][0]) && !part ? word(t[k]) : t[k];
    }
    return all;
}

} // namespace iso
