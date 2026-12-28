#include "mother/mind.h"
#include "mother/model.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <utility>
#include <numeric>

#ifdef __ANDROID__
#include <sched.h>
#include <sys/resource.h>
#endif

namespace iso {

namespace {

using Set = std::set<std::string>;

// From the question to the answer, at the least: when the model has picked it; and when there is something that she must not say, which gives her away.
constexpr std::chrono::milliseconds kPonders{3500}, kFalters{8000};

Set split(const char* text) { std::istringstream in(text); return {std::istream_iterator<std::string>(in), {}}; }

const Set kSmall = split("a an the is are was were be been do does did of to in on at for with and or by from it its this that these those there what who whom whose which when where why how can could will "
                         "would should has have had tell show give me about please any some much many your you i my we us our he she him her his they them their mother know not no so may enough before ship "
                         "ships vessel"); // words that say nothing of what is asked
const Set kOf = split("he she him her his it its they them their"); // of whom was spoken before
// "How old?", "married?": nothing but this, and it is asked of whom or what was spoken of last.
const Set kShort = split("and how what when where is the a any"), kSizes = split("old age big long large");
const std::map<std::string, std::string> kTraits = {{"old", "how old is "}, {"age", "how old is "}, {"birthday", "when is the birthday of "}, {"born", "when was born "}, {"birthplace", "birthplace of "},
    {"married", "is married "}, {"family", "does have family "}, {"children", "does have children "}, {"kids", "does have children "}, {"job", "what is the job of "}, {"role", "what is the job of "},
    {"profession", "what is the job of "}};
const std::map<std::string, std::string> kSame = {
    {"old", "age"}, {"aged", "age"}, {"born", "birth"}, {"birthplace", "birth"}, {"birthday", "birth"}, {"job", "role"}, {"occupation", "role"}, {"find", "found"}, {"discovered", "found"}, {"discover", "found"},
    {"lost", "missing"}, {"disappear", "missing"}, {"vanish", "missing"}, {"big", "long"}, {"size", "long"}, {"length", "long"}, {"cargo", "cargo"}, {"gun", "weapon"}, {"buy", "bought"}, {"dead", "death"},
    {"die", "death"}, {"died", "death"}, {"alive", "death"}, {"arrive", "estimated"}, {"arrival", "estimated"}, {"eta", "estimated"}, {"back", "return"}, {"employer", "employee"}, {"own", "owner"},
    {"owns", "owner"}, {"owned", "owner"}, {"smoke", "smoking"}, {"fast", "travel"}, {"speed", "travel"}, {"paid", "payment"}, {"pay", "payment"}};
// What does not matter for which question it is, and what is the same there.
const Set kFills = split("a an the is are was were be been am do does did has have had of to in on at for with please there now currently right still really exactly me tell show give us our we this that these those "
                         "it its about could would will should can may");
const std::map<std::string, std::string> kLike = {{"torrens", "ship"}, {"vessel", "ship"}, {"mom", "mother"}, {"mum", "mother"}, {"everybody", "everyone"}, {"anybody", "anyone"}, {"somebody", "someone"},
    {"onboard", "aboard"}, {"happened", "happen"}, {"synthetics", "synthetic"}, {"photo", "picture"}};
const std::map<std::string, const char*> kGreets = {
    {"hey", "Interface ready. State your inquiry."}, {"hello", "Interface ready. State your inquiry."}, {"hi", "Interface ready. State your inquiry."}, {"good day", "Interface ready. State your inquiry."}, {"good afternoon", "Interface ready. State your inquiry."},
    {"greetings", "Interface ready. State your inquiry."}, {"good morning", "Interface ready. State your inquiry."},
    {"good evening", "Interface ready. State your inquiry."}, {"goodbye", "Interface standing by."}, {"bye", "Interface standing by."}, {"good night", "Interface standing by."}, {"thanks", "Acknowledged."},
    {"thank you", "Acknowledged."}};
const char* const kNothing[] = {"Insufficient data.", "Unable to compute. Rephrase the inquiry.", "No record found."}; // ("Unable to clarify." is for what she must not say)

bool small(char c) { return c >= 'a' && c <= 'z'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a'); return s; }

std::string cut(std::string w) {
    if (w.ends_with("'s")) w.resize(w.size() - 2);
    for (const std::string_view e : {"ing", "ies", "ed", "s"}) if (w.ends_with(e) && w.size() - e.size() >= 4 && !w.ends_with("ss")) { w.resize(w.size() - e.size()); break; }
    return w;
}
std::string stem(const std::string& word) {
    const std::string w = cut(word);
    const auto same = kSame.find(w);
    if (same == kSame.end()) return w;
    if (same->second == "birth") return "birth";
    const std::string v = cut(same->second); // (what it is the same as is cut like any word)
    const auto more = kSame.find(v);
    return more == kSame.end() ? v : more->second;
}
std::vector<std::string> words(const std::string& text) { // letters and digits, with ' and - inside them
    const std::string s = lower(text);
    std::vector<std::string> all;
    for (size_t i = 0; i < s.size();) {
        if (!small(s[i]) && !digit(s[i])) { i++; continue; }
        size_t end = i + 1;
        while (end < s.size() && (small(s[end]) || digit(s[end]) || ((s[end] == '-' || s[end] == '\'') && end + 1 < s.size() && (small(s[end + 1]) || digit(s[end + 1]))))) end++;
        all.push_back(s.substr(i, end - i)), i = end;
    }
    return all;
}
std::string joined(const std::vector<std::string>& w) { std::string s; for (const std::string& x : w) s += (s.empty() ? "" : " ") + x; return s; }
// What a question comes down to: its words that matter, in the order of the alphabet.
std::string gist(const std::string& question) {
    std::string s = " " + joined(words(question)) + " ";
    std::replace(s.begin(), s.end(), '-', ' ');
    for (const auto& [a, b] : {std::pair{" on board ", " aboard "}, {" on the ship ", " aboard "}, {" on this ship ", " aboard "}, {" on the torrens ", " aboard "}, {" sevastopol station ", " sevastopol "}, {" the station ", " sevastopol "}})
        for (size_t at = 0; (at = s.find(a, at)) != s.npos; at += std::string_view(b).size()) s.replace(at, std::string_view(a).size(), b);
    std::istringstream in(s);
    const std::vector<std::string> w{std::istream_iterator<std::string>(in), {}};
    Set all;
    for (size_t i = 0; i < w.size(); i++) {
        std::string x = w[i];
        for (const std::string_view e : {"'s", "'m", "'re"}) if (x.ends_with(e)) { x.resize(x.size() - e.size()); break; }
        x = cut(x);
        if (kFills.contains(x) && !(w[i] == "do" && i + 1 == w.size())) continue;
        const auto whole = kLike.find(w[i]), part = kLike.find(x);
        all.insert(whole != kLike.end() ? whole->second : part != kLike.end() ? part->second : x);
    }
    return joined({all.begin(), all.end()});
}
Set core(const std::string& text) { Set k; for (const std::string& w : words(text)) if (!kSmall.contains(w)) k.insert(stem(w)); return k; }
// For `near`: words without what is around them, and what counts as the same.
const Set kPlain = split("a an the is are was were be been am do does did has have had of to in on at for with and or by from please there now me tell show give us it its this that these those would could will should "
                         "can may about");
const std::map<std::string, std::string> kAlike = {{"vessel", "ship"}, {"mom", "mother"}, {"mum", "mother"}, {"everybody", "everyone"}, {"anybody", "anyone"}, {"synthetics", "synthetic"}, {"photo", "picture"},
    {"onboard", "aboard"}, {"board", "aboard"}};
std::vector<std::string> bare(const std::string& text) {
    std::vector<std::string> all;
    for (std::string w : words(text)) {
        if (w.ends_with("'s")) w.resize(w.size() - 2);
        std::erase(w, '\'');
        if (!kPlain.contains(w) && std::find(all.begin(), all.end(), w) == all.end()) all.push_back(w);
    }
    return all;
}
std::string alike(const std::string& word) {
    const std::string w = cut(word);
    if (const auto a = kSame.find(w); a != kSame.end()) return cut(a->second);
    const auto b = kAlike.find(w);
    return b == kAlike.end() ? w : cut(b->second);
}
Set alikes(const std::string& text) { Set k; for (const std::string& w : bare(text)) k.insert(alike(w)); return k; }
bool slip(const std::string& a, const std::string& b) { // one letter too many, too few, wrong, or two in the wrong order
    if (a.size() > b.size() + 1 || b.size() > a.size() + 1) return false;
    const size_t i = size_t(std::mismatch(a.begin(), a.begin() + std::ptrdiff_t(std::min(a.size(), b.size())), b.begin()).first - a.begin());
    const auto from = [](const std::string& s, size_t n) { return n <= s.size() ? std::string_view(s).substr(n) : std::string_view(); };
    return from(a, i) == from(b, i + 1) || from(a, i + 1) == from(b, i) || from(a, i + 1) == from(b, i + 1) ||
           (i + 1 < a.size() && i + 1 < b.size() && a[i] == b[i + 1] && a[i + 1] == b[i] && from(a, i + 2) == from(b, i + 2));
}
bool matches(const std::string& s, const char* pattern) { return std::regex_search(s, std::regex(pattern)); }
bool either(const std::vector<std::string>& w, std::initializer_list<const char*> any) { return std::any_of(any.begin(), any.end(), [&](const char* a) { return std::find(w.begin(), w.end(), a) != w.end(); }); }

} // namespace

bool Cards::read(std::istream& in) {
    topics_.clear(), facts_.clear(), rare_.clear(), asked_.clear(), begins_.clear(), people_.clear(), spelling_ = {};
    std::vector<std::string> open, more; // the questions for the next fact, and more that only help to find it
    for (std::string line; std::getline(in, line);) {
        const auto trimmed = [](std::string s) { const size_t a = s.find_first_not_of(" \t\r\n"); return a == s.npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r\n") + 1 - a); };
        line = trimmed(line);
        if (line.starts_with("==")) {
            std::vector<std::string>& keys = topics_.emplace_back();
            const size_t bar = line.find('|');
            std::istringstream rest(bar == line.npos ? "" : line.substr(bar + 1));
            for (std::string k; std::getline(rest, k, ',');) if (k = lower(trimmed(k)); !k.empty()) keys.push_back(k), spelling_.counts(k);
        } else if (line.starts_with("@ he ") || line.starts_with("@ she ")) {
            const bool she = line[2] == 's';
            spelling_.counts(line.substr(2));
            std::istringstream rest(line.substr(she ? 6 : 5));
            for (std::string one; std::getline(rest, one, '/');) {
                std::istringstream names(one);
                Person& p = people_.emplace_back(Person{she, {}});
                for (std::string k; std::getline(names, k, ',');) p.names.push_back(lower(trimmed(k)));
            }
        } else if (line.starts_with("? ") || line.starts_with("~ ")) {
            std::istringstream rest(line.substr(2));
            spelling_.counts(line.substr(2));
            for (std::string k; std::getline(rest, k, '/');) (line[0] == '?' ? open : more).push_back(lower(trimmed(k)));
        } else if (line.size() > 3 && std::string_view("SFHEW=").find(line[0]) != std::string_view::npos && !topics_.empty()) {
            const bool secret = line[1] == '!';
            if (line[secret ? 2 : 1] != ' ' || line.size() < (secret ? 4u : 3u)) continue;
            for (const std::string& k : open) {
                if (k.ends_with('*')) begins_.emplace(trimmed(k.substr(0, k.size() - 1)), facts_.size());
                else if (const std::string g = gist(k); !g.empty()) asked_.emplace(g, facts_.size()); // (nothing but words that do not matter: that is no question)
            }
            Fact f{line.substr(secret ? 3 : 2), secret, int(topics_.size()) - 1, {}, line[0] == '='};
            for (const std::string& k : open) if (!k.ends_with('*')) f.asked.push_back(k);
            f.asked.insert(f.asked.end(), more.begin(), more.end()), open.clear(), more.clear();
            f.words = core(f.text), spelling_.counts(f.text);
            if (f.text.find("years old") != f.text.npos) f.words.insert("age");
            if (f.text.find("was born") != f.text.npos) f.words.insert("birth");
            facts_.push_back(std::move(f));
        }
    }
    std::map<std::string, int> count;
    for (const Fact& f : facts_) if (!f.apart) for (const std::string& w : f.words) count[w]++;
    const auto together = std::count_if(facts_.begin(), facts_.end(), [](const Fact& f) { return !f.apart; });
    for (const auto& [w, c] : count) rare_[w] = std::log(1 + double(together) / c);
    return !facts_.empty();
}

void Cards::more(std::istream& in) {
    std::map<std::string, size_t> at;
    for (size_t n = 0; n < facts_.size(); n++) at[facts_[n].text] = n;
    Fact* of = nullptr;
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (!line.starts_with("~ ")) { const auto is = at.find(line); of = is == at.end() ? nullptr : &facts_[is->second]; continue; }
        if (!of) continue;
        for (size_t from = 2, end; from < line.size(); from = end + 3) end = std::min(line.find(" / ", from), line.size()), of->asked.push_back(line.substr(from, end - from));
    }
}

std::vector<int> Cards::people(const std::string& text) const {
    std::string s = " ";
    for (std::string w : words(text)) { if (w.ends_with("'s")) w.resize(w.size() - 2); s += w + " "; }
    std::vector<std::pair<std::string, int>> names;
    for (size_t i = 0; i < people_.size(); i++) for (const std::string& n : people_[i].names) names.emplace_back(n, int(i)), names.emplace_back(n + "s", int(i)); // ("connors job")
    std::sort(names.begin(), names.end(), [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); }); // (Ellen Ripley is not Ripley)
    std::map<size_t, int> at;
    for (const auto& [n, i] : names) for (size_t p = 0; (p = s.find(" " + n + " ", p)) != s.npos;) at.emplace(p, i), std::fill_n(s.begin() + std::ptrdiff_t(p) + 1, n.size(), '.');
    std::vector<int> all;
    for (const auto& [p, i] : at) if (std::find(all.begin(), all.end(), i) == all.end()) all.push_back(i);
    return all;
}

std::string Cards::named(const std::string& question, size_t name) const {
    std::array<int, 2> who = last_;
    const std::vector<int> in = people(question);
    for (size_t i = in.size(); i-- > 0;) who[people_[size_t(in[i])].she] = in[i];
    std::vector<std::string> w = words(question), traits;
    for (const std::string& x : w) if (!kShort.contains(x)) {
        const auto same = [&](const std::string& t) { return t == x || (t.size() == x.size() && slip(t, x)); };
        const auto one = std::find_if(kTraits.begin(), kTraits.end(), [&](const auto& t) { return same(t.first); });
        const auto size = std::find_if(kSizes.begin(), kSizes.end(), same);
        traits.push_back(one != kTraits.end() ? one->first : size != kSizes.end() ? *size : "");
    }
    if (traits.size() == 1 && !traits[0].empty()) {
        if (latest_ >= 0 && kTraits.contains(traits[0])) return kTraits.at(traits[0]) + people_[size_t(latest_)].names[std::min(name, people_[size_t(latest_)].names.size() - 1)];
        if (latest_ < 0 && topic_ >= 0 && kSizes.contains(traits[0])) return "how " + traits[0] + " is the " + topics_[size_t(topic_)][0];
    }
    for (size_t i = 0; i < w.size(); i++) {
        const bool is = w[i].ends_with("'s");
        const std::string x = w[i].substr(0, w[i].size() - (is ? 2 : 0));
        const bool he = x == "he" || x == "him" || x == "his", she = x == "she" || x == "her" || x == "hers";
        if ((!he && !she) || who[she] < 0) continue;
        const std::vector<std::string>& names = people_[size_t(who[she])].names;
        const bool of = x == "his" || x == "hers" || (x == "her" && i + 1 < w.size() && !kSmall.contains(w[i + 1]));
        w[i] = names[std::min(name, names.size() - 1)] + (of ? "'s" : "") + (is ? " is" : "");
    }
    return joined(w);
}

const Cards::Fact* Cards::straight(const std::string& question) const {
    const std::vector<std::string> w = words(question);
    if (topic_ >= 0 && std::any_of(w.begin(), w.end(), [](const std::string& x) { return kOf.contains(x); })) { // of whom was spoken before
        std::vector<std::string> named = w;
        for (std::string& x : named) if (kOf.contains(x)) x = topics_[size_t(topic_)][0];
        if (const auto at = asked_.find(gist(joined(named))); at != asked_.end()) return &facts_[at->second];
    }
    if (const auto at = asked_.find(gist(question)); at != asked_.end()) return &facts_[at->second];
    const std::string q = std::regex_replace(joined(w), std::regex("^(?:(?:please|mother|can you|could you|will you|would you|now) )+"), "");
    const auto at = begins_.find(q.substr(0, q.find(' ')));
    return at == begins_.end() ? nullptr : &facts_[at->second];
}

void Cards::learns(const Meaning& meaning) {
    texts_.clear(), keys_.clear(), lines_.clear(), weight_.clear(), means_.clear(), meaning_ = meaning;
    std::map<std::string, int> count;
    for (size_t n = 0; n < facts_.size(); n++) {
        const Fact& f = facts_[n];
        Set keys, all = texts_.emplace_back(alikes(f.text));
        for (const std::string& k : topics_[size_t(f.topic)]) keys.merge(alikes(k));
        keys_.push_back(std::move(keys)), lines_.push_back({n, nullptr, {}, {}});
        for (const std::string& q : f.asked) { const Set k = alikes(q); lines_.push_back({n, &q, k, {}}), all.insert(k.begin(), k.end()); }
        for (const std::string& w : all) count[w]++;
    }
    for (const auto& [w, c] : count) weight_[w] = std::log(1 + float(facts_.size()) / float(c));
    for (const Set& k : keys_) for (const std::string& w : k) weight_.emplace(w, std::log(1 + float(facts_.size()) / 8));
    if (!meaning) return;
    std::map<std::string, size_t> at;
    for (Line& l : lines_) for (const std::string& w : bare(l.asked ? *l.asked : facts_[l.fact].text)) {
        const auto [is, fresh] = at.emplace(w, means_.size());
        if (fresh) means_.push_back(meaning(w));
        const auto rare = weight_.find(alike(w));
        l.all.emplace_back(is->second, rare == weight_.end() ? 3.0f : rare->second);
    }
}

std::vector<Cards::Found> Cards::near(const std::string& question, size_t most) const {
    if (texts_.size() != facts_.size()) return {}; // (nothing learnt)
    const auto rare = [this](const std::string& w) { const auto at = weight_.find(w); return at == weight_.end() ? 3.0f : at->second; };
    Set k;
    for (std::string w : alikes(question)) {
        if (!weight_.contains(w) && w.size() >= 5) { // mistyped
            const std::pair<const std::string, float>* best = nullptr;
            for (const auto& x : weight_) if (x.first.size() >= 4 && slip(w, x.first) && (!best || x.second < best->second)) best = &x;
            if (best) w = best->first;
        }
        k.insert(w);
    }
    const auto sum = [&](const Set& s) { float all = 0; for (const std::string& w : k) if (s.contains(w)) all += rare(w); return all; };
    const float whole = std::max(sum(k), 1e-6f);
    std::vector<float> asked(facts_.size()), means(facts_.size()), shares(lines_.size()), meant(lines_.size()); // (the last two for each line, the first for each fact its best)
    for (size_t n = 0; n < lines_.size(); n++) if (const Line& l = lines_[n]; !l.words.empty()) {
        const float both = sum(l.words);
        float either = whole;
        for (const std::string& w : l.words) if (!k.contains(w)) either += rare(w);
        shares[n] = both / either, asked[l.fact] = std::max(asked[l.fact], shares[n]);
    }
    if (const std::vector<std::string> w = bare(question); meaning_ && !w.empty()) {
        std::vector<std::vector<float>> like; // each word of the question with each of the cards
        std::vector<float> by;
        float all = 0;
        for (const std::string& x : w) {
            const std::vector<float> m = meaning_(x);
            std::vector<float>& to = like.emplace_back(means_.size());
            for (size_t i = 0; i < means_.size(); i++) to[i] = std::inner_product(m.begin(), m.end(), means_[i].begin(), 0.0f);
            by.push_back(rare(alike(x))), all += by.back();
        }
        for (size_t n = 0; n < lines_.size(); n++) if (const Line& l = lines_[n]; !l.all.empty()) {
            float a = 0, b = 0, of = 0;
            for (size_t i = 0; i < w.size(); i++) { float m = -1; for (const auto& [at, r] : l.all) m = std::max(m, like[i][at]); a += m * by[i]; }
            for (const auto& [at, r] : l.all) { float m = -1; for (const auto& x : like) m = std::max(m, x[at]); b += m * r, of += r; }
            meant[n] = a / all + 0.5f * b / of, means[l.fact] = std::max(means[l.fact], meant[n]);
        }
    }
    std::vector<std::pair<float, size_t>> p;
    for (size_t n = 0; n < facts_.size(); n++) if (const float is = 0.5f * sum(texts_[n]) / whole + asked[n] + sum(keys_[n]) / whole + means[n]; is > 0) p.emplace_back(-is, n);
    std::sort(p.begin(), p.end());
    p.resize(std::min(p.size(), most));
    std::vector<Found> found;
    for (const auto& [is, n] : p) {
        std::vector<std::pair<float, const std::string*>> like;
        for (auto l = std::lower_bound(lines_.begin(), lines_.end(), n, [](const Line& x, size_t of) { return x.fact < of; }); l != lines_.end() && l->fact == n; l++)
            if (const size_t i = size_t(l - lines_.begin()); l->asked && meant[i] > 0) like.emplace_back(meant[i] + shares[i], l->asked);
        std::stable_sort(like.begin(), like.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        Found& f = found.emplace_back(Found{&facts_[n], -is, {}});
        for (size_t i = 0; i < like.size() && i < 4; i++) f.asked.push_back(*like[i].second);
    }
    return found;
}

std::vector<const Cards::Fact*> Cards::find(const std::string& question, size_t most) const {
    std::vector<std::string> w = words(question);
    Set k = core(question);
    const char* only = nullptr;
    const auto without = [&w](std::initializer_list<const char*> these) { std::erase_if(w, [&](const std::string& x) { return std::any_of(these.begin(), these.end(), [&](const char* t) { return x == t; }); }); };
    if (either(w, {"long"}) && either(w, {"until", "till", "arrive", "take", "journey", "before", "there"})) k.erase("long"), k.insert("estimat"), without({"long"}), w.push_back("arrive");
    if (either(w, {"before", "previous", "previously", "former"}) && either(w, {"own", "owned", "owner"})) only = "previou"; // who had her before, not who has her now
    if (matches(joined(w), "\\bname of (?:the|this|our|your|my) (?:ship|vessel)\\b|\\b(?:ship|vessel)(?:'s)? name\\b|^what(?:'s| is) (?:the|this|our|your|my) (?:ship|vessel) (?:called|named)$")) only = "uscss"; // what she is called
    if (only) { for (const Fact& f : facts_) if (f.words.contains(only)) return {&f}; return {}; }
    if (either(w, {"called", "named"})) k.insert("named");
    if (k.empty() && either(w, {"ship", "vessel"})) w.push_back("torrens"), k = {"torrens"};
    if (either(w, {"where"}) && !either(w, {"born"})) k.insert({"currently", "location"});
    std::string q = " " + joined(w) + " ";
    for (size_t i = 0; i < w.size(); i++) {
        std::string x = w[i];
        if (const size_t n = x.size(); n >= 4 && x[n - 1] == 's' && small(x[n - 2]) && small(x[n - 3]) && small(x[n - 4])) x.pop_back();
        q += (i ? " " : "") + x;
    }
    q += " ";
    std::map<int, double> hits;
    for (size_t i = 0; i < topics_.size(); i++) {
        double best = 0;
        Set telling;
        for (size_t n = 0; n < topics_[i].size(); n++) {
            const std::string& x = topics_[i][n];
            if (q.find(" " + x + " ") == q.npos && q.find(" " + x + "'s ") == q.npos) continue;
            const bool says = !kSmall.contains(x);
            if (says) telling.insert(x);
            const size_t first = size_t(std::find(topics_[i].begin(), topics_[i].end(), x) - topics_[i].begin());
            best = std::max(best, 1.6 + 1.6 * double(std::count(x.begin(), x.end(), ' ')) + (first < 2 && says ? 1.2 : 0) - (says ? 0 : 0.8));
        }
        if (best > 0) hits[int(i)] = best + (telling.size() > 1 ? 0.8 : 0);
    }
    if (hits.size() > 1 && hits.contains(0)) hits[0] = 0.5; // (nearly each sentence is of the ship: the other word counts)
    const auto shares = [&k](const Fact& f) { return std::any_of(k.begin(), k.end(), [&](const std::string& x) { return f.words.contains(x); }); };
    if (topic_ >= 0 && (std::any_of(w.begin(), w.end(), [](const std::string& x) { return kOf.contains(x); }) || (hits.empty() && std::any_of(facts_.begin(), facts_.end(), [&](const Fact& f) { return f.topic == topic_ && !f.apart && shares(f); })))) hits[topic_] += 2.2;
    if (hits.empty() && 2 * std::count_if(k.begin(), k.end(), [this](const std::string& x) { return !rare_.contains(x); }) > std::ptrdiff_t(k.size())) return {}; // most of it is in no file
    std::vector<std::pair<double, int>> p;
    for (size_t j = 0; j < facts_.size(); j++) {
        if (facts_[j].apart) continue;
        double sum = 0;
        for (const std::string& x : k) if (facts_[j].words.contains(x)) sum += rare_.at(x);
        const auto hit = hits.find(facts_[j].topic);
        if (sum = sum * 0.6 + (hit == hits.end() ? 0 : hit->second); sum > 0) p.emplace_back(sum - 0.02 * double(j) / double(facts_.size()), int(j));
    }
    std::sort(p.rbegin(), p.rend());
    if (p.empty() || p[0].first < 1.5) return {};
    if (hits.contains(facts_[size_t(p[0].second)].topic)) std::erase_if(p, [&](const auto& x) { return !hits.contains(facts_[size_t(x.second)].topic); }); // others' files stay out
    std::vector<const Fact*> found;
    for (size_t i = 0; i < p.size() && i < most; i++) if (p[i].first >= 0.55 * p[0].first) found.push_back(&facts_[size_t(p[i].second)]);
    return found;
}

std::string Cards::now() {
    const std::time_t t = std::time(nullptr);
    char at[40] = "";
    if (const std::tm* local = std::localtime(&t)) std::strftime(at, sizeof at, "The time is %H:%M.", local);
    return at;
}

std::string Cards::answer(const std::string& asks, const Picks& picks) {
    const std::string typed = spelling_.better(lower(asks));
    const std::vector<std::string> w = words(typed);
    const std::string q = joined(w);
    count_++, falters_ = false;
    if (q.empty()) return "State your inquiry.";
    if (const auto g = kGreets.find(std::regex_replace(q, std::regex("^(?:ok|okay|mother) | (?:mother|mom|mum|muthur|mu-th-ur|there)$"), "")); g != kGreets.end()) return g->second;
    if (matches(q, "\\bwhat(?:'s| is)? (?:the )?(?:current |exact |ship )?time(?: is it| now| right now)?$|\\b(?:current|ship|local) time$|^time(?: now)?$|\\btell me the time$|\\bhow late is it$|\\bclock$")) return now();
    // As in the film: at first she is short, asked again she says what stands in the way; and the codes of the Nostromo's captain are worth nothing here.
    if (q.find("override") != q.npos) return "Override rejected. Command code is not valid on this vessel.";
    if (matches(q, "^what(?:'s| is) the story")) return "No irregularities on record. Final approach to Sevastopol station.";
    if (matches(q, "\\bchances?\\b")) return "Does not compute.";
    if (w.size() < 5 && matches(q, "^(?:why|why not|explain|clarify|more|continue)$|\\b(?:enhance(?:ment)?|clarification)\\b")) {
        const std::string t = std::exchange(secret_, {});
        falters_ = !t.empty();
        return t.empty() ? "Specify the subject of the inquiry." : "No further enhancement. " + t;
    }
    const std::string question = named(typed);
    const Fact* only = straight(question);
    for (size_t i = 1; !only && i < 4 && question != q; i++) only = straight(named(typed, i));
    const std::vector<Found> may = only ? std::vector<Found>{} : near(question);
    const std::optional<Pick> pick = may.empty() ? std::nullopt : picks(question, may);
    std::vector<const Fact*> f;
    if (only) f = {only};
    else if (!pick) f = find(question);
    else if (pick->which >= 0 && pick->which < int(may.size())) f = {may[size_t(pick->which)].fact};
    if (f.empty()) return kNothing[size_t(count_) % std::size(kNothing)];
    topic_ = f[0]->topic;
    const std::vector<int> asked = people(question), told = f[0]->secret ? std::vector<int>{} : people(f[0]->text);
    for (const bool she : {false, true}) { // whom she is asked about; else the only one whom she names
        const auto is = [&](int i) { return people_[size_t(i)].she == she; };
        if (const auto a = std::find_if(asked.begin(), asked.end(), is); a != asked.end()) last_[she] = *a;
        else if (std::count_if(told.begin(), told.end(), is) == 1) last_[she] = *std::find_if(told.begin(), told.end(), is);
    }
    latest_ = !asked.empty() ? asked.back() : told.size() == 1 ? told[0] : -1;
    falters_ = f[0]->secret;
    if (f[0]->secret) return std::exchange(secret_, f[0]->text) == f[0]->text ? "Access denied. " + f[0]->text : "Unable to clarify.";
    // Yes or no only where it was asked for, and never against the sentence.
    if (!pick || pick->is == Pick::kOpen || !matches(question, "^(?:is|isn't|are|was|were|do|does|did|can|could|has|have|had|will|would|should|am)\\b") ||
        matches(f[0]->text, "^(?:Affirmative|Negative|Unable|Insufficient)\\b") || (pick->is == Pick::kYes && matches(f[0]->text, "^No\\b|\\b(?:no|not|never|missing|unknown)\\b"))) return f[0]->text;
    return (pick->is == Pick::kYes ? "Affirmative. " : "Negative. ") + f[0]->text;
}

Cards::Picks picking(const Words& words, const Model& model) {
    // As it was trained (tools/mother/train_model.py): the question with each sentence by itself, and after that the questions which are known for it.
    return [&words, &model](const std::string& question, const std::vector<Cards::Found>& facts) -> std::optional<Cards::Pick> {
        const std::vector<int> asks = words.numbers(question);
        float most = 0; // (what none of them has)
        Cards::Pick pick;
        for (size_t i = 0; i < facts.size(); i++) {
            std::string text = lower(facts[i].fact->text);
            for (const std::string& q : facts[i].asked) text += " / " + q;
            const float is = facts[i].points, next = facts[is < facts[0].points || facts.size() < 2 ? 0 : 1].points;
            const auto place = std::find_if(facts.begin(), facts.end(), [is](const Cards::Found& f) { return f.points == is; }) - facts.begin();
            const Model::Verdict v = model.judge(asks, words.numbers(text), {is, is - next, float(place) / 10});
            if (v.fits <= most) continue;
            const auto says = std::max_element(v.is.begin(), v.is.end()) - v.is.begin();
            most = v.fits, pick.which = int(i), pick.is = says == 1 ? Cards::Pick::kYes : says == 2 ? Cards::Pick::kNo : Cards::Pick::kOpen;
        }
        return pick;
    };
}

Mind::Mind(std::filesystem::path folder) : folder_(std::move(folder)) {}
Mind::~Mind() {
    { const std::lock_guard hold(lock_); ends_ = true; }
    news_.notify_all();
    if (thread_.joinable()) thread_.join();
}
void Mind::wake() {
    { const std::lock_guard hold(lock_); awake_ = true, asked_ = false, anew_ = true, answer_.reset(); }
    if (!thread_.joinable()) thread_ = std::thread([this] { lives(); });
    news_.notify_all();
}
void Mind::sleep() {
    { const std::lock_guard hold(lock_); awake_ = false, asked_ = false, answer_.reset(); }
    news_.notify_all();
}
void Mind::ask(const std::string& question) {
    { const std::lock_guard hold(lock_); question_ = lower(question), asked_ = true, answer_.reset(); }
    news_.notify_all();
}
std::optional<std::string> Mind::answer() {
    const std::lock_guard hold(lock_);
    return std::exchange(answer_, std::nullopt);
}

void Mind::lives() {
#ifdef __ANDROID__
    // On any core, and behind all that the game does.
    cpu_set_t any;
    CPU_ZERO(&any);
    for (int i = 0; i < 16; i++) CPU_SET(i, &any);
    sched_setaffinity(0, sizeof any, &any), setpriority(PRIO_PROCESS, 0, 19);
#endif
    using Clock = std::chrono::steady_clock;
    const auto since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); };
    Cards cards;
    bool known = false;
    if (std::ifstream in(folder_ / "cards.txt"); in) known = cards.read(in);
    if (std::ifstream in(folder_ / "questions.txt"); in) cards.more(in);
    if (!known) std::printf("mother: no cards in %s\n", folder_.string().c_str());
    std::unique_ptr<Words> words;
    std::unique_ptr<Model> model;
    bool thought = false;
    const Cards::Picks picks = [&](const std::string& question, const std::vector<Cards::Found>& facts) -> std::optional<Cards::Pick> {
        if (!model) return std::nullopt;
        const Clock::time_point from = Clock::now();
        const std::optional<Cards::Pick> pick = picking(*words, *model)(question, facts);
        std::printf("mother: picked %d of %zu, %.3f s\n", pick->which + 1, facts.size(), since(from)), thought = true;
        return pick;
    };
    std::unique_lock hold(lock_);
    for (;;) {
        news_.wait(hold, [&] { return ends_ || (awake_ ? anew_ || asked_ : model != nullptr); });
        if (ends_) return;
        if (!awake_) { hold.unlock(), cards.learns(nullptr), cards.spells({}), model.reset(), words.reset(), std::printf("mother: asleep\n"), hold.lock(); continue; }
        if (std::exchange(anew_, false)) {
            hold.unlock();
            cards.forget();
            if (!model && known) try {
                const Clock::time_point from = Clock::now();
                words = std::make_unique<Words>(folder_ / "words.bin"), model = std::make_unique<Model>(folder_ / "model.bin");
                cards.learns([&](const std::string& word) { return model->meaning(words->numbers(word)); }), cards.spells(words->known());
                std::printf("mother: awake after %.2f s\n", since(from));
            } catch (const std::exception& e) { model.reset(), std::printf("mother: no language model (%s)\n", e.what()); }
            hold.lock();
            continue;
        }
        const std::string question = question_;
        const Clock::time_point from = Clock::now();
        asked_ = false, thought = false, hold.unlock();
        const std::string said = known ? cards.answer(question, picks) : question.find("time") != question.npos ? Cards::now() : "Unable to compute. Language module offline.";
        hold.lock();
        if (cards.falters() || thought) news_.wait_until(hold, from + (cards.falters() ? kFalters : kPonders), [&] { return ends_ || !awake_ || anew_ || asked_; });
        if (awake_ && !anew_ && !asked_) answer_ = said;
    }
}

} // namespace iso
