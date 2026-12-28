#include "mother/model.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace iso {

namespace {

// Rows of `count` inputs through one layer. (Input by input, so that the compiler makes vectors of the inner loop.)
template <class D> std::vector<float> through(const D& d, const std::vector<float>& x) {
    const size_t from = size_t(d.from), to = size_t(d.to), rows = x.size() / from;
    std::vector<float> y(rows * to);
    for (size_t r = 0; r < rows; r++) {
        float* const out = &y[r * to];
        std::copy_n(d.more, to, out);
        for (size_t i = 0; i < from; i++) {
            const float by = x[r * from + i], *const w = d.weights + i * to;
            for (size_t j = 0; j < to; j++) out[j] += by * w[j];
        }
    }
    return y;
}

} // namespace

Model::Model(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    int32_t head[8] = {};
    if (!in.read(reinterpret_cast<char*>(head), sizeof head) || head[0] != 0x3142544d) throw std::runtime_error("no model in " + file.string());
    words_ = head[1], wide_ = head[2], inner_ = head[3], heads_ = head[5];
    const int layers = head[4], places = head[6];
    if (words_ < 1 || words_ > 1 << 20 || wide_ < 1 || wide_ > 1024 || inner_ < 1 || inner_ > 4096 || layers < 1 || layers > 24 || heads_ < 1 || wide_ % heads_ || places < kLongest || places > 1 << 16)
        throw std::runtime_error("not a model for this");
    const size_t w = size_t(wide_), n = size_t(inner_);
    const auto dense = [](size_t from, size_t to) { return (from + 1) * to; };
    file_.resize((size_t(words_) + size_t(places) + 2 + 2) * w + size_t(layers) * (4 * dense(w, w) + 4 * w + dense(w, n) + dense(n, w)) + dense(w, w) + dense(w, 1) + dense(w, 3) + dense(3, 1));
    if (!in.read(reinterpret_cast<char*>(file_.data()), std::streamsize(file_.size() * 4)) || in.peek() != std::ifstream::traits_type::eof()) throw std::runtime_error("the model is not whole");
    const float* z = file_.data();
    const auto takes = [&z](size_t count) { return std::exchange(z, z + count); };
    const auto layer = [&](int from, int to) { Dense d{from, to, takes(size_t(from) * size_t(to)), nullptr}; d.more = takes(size_t(to)); return d; };
    const auto norm = [&] { Norm x{takes(w), nullptr}; x.more = takes(w); return x; };
    word_ = takes(size_t(words_) * w), place_ = takes(size_t(places) * w), kind_ = takes(2 * w), first_ = norm();
    for (int i = 0; i < layers; i++) {
        Layer& l = layers_.emplace_back();
        l.q = layer(wide_, wide_), l.k = layer(wide_, wide_), l.v = layer(wide_, wide_), l.out = layer(wide_, wide_), l.after = norm();
        l.up = layer(wide_, inner_), l.down = layer(inner_, wide_), l.last = norm();
    }
    whole_ = layer(wide_, wide_), fits_ = layer(wide_, 1), is_ = layer(wide_, 3), found_ = layer(3, 1);
    middle_.resize(w); // (all words lie to one side: what they have in common says nothing)
    for (size_t r = 0; r < size_t(words_); r++) for (size_t i = 0; i < w; i++) middle_[i] += word_[r * w + i];
    for (float& x : middle_) x /= float(words_);
}

void Model::normal(std::vector<float>& x, const Norm& n) const {
    const size_t w = size_t(wide_);
    for (size_t at = 0; at < x.size(); at += w) {
        float mean = 0, wide = 0;
        for (size_t i = 0; i < w; i++) mean += x[at + i];
        mean /= float(w);
        for (size_t i = 0; i < w; i++) wide += (x[at + i] - mean) * (x[at + i] - mean);
        wide = 1 / std::sqrt(wide / float(w) + 1e-12f);
        for (size_t i = 0; i < w; i++) x[at + i] = (x[at + i] - mean) * wide * n.by[i] + n.more[i];
    }
}

Model::Verdict Model::judge(const std::vector<int>& question, const std::vector<int>& sentence, const std::array<float, 3>& words) const {
    std::vector<int> all{Words::kStart};
    all.insert(all.end(), question.begin(), question.begin() + std::ptrdiff_t(std::min(question.size(), size_t(kLongest / 2)))), all.push_back(Words::kEnd);
    const size_t asked = all.size(), w = size_t(wide_), head = w / size_t(heads_);
    all.insert(all.end(), sentence.begin(), sentence.begin() + std::ptrdiff_t(std::min(sentence.size(), size_t(kLongest) - asked - 1))), all.push_back(Words::kEnd);
    const size_t count = all.size();
    std::vector<float> h(count * w);
    for (size_t t = 0; t < count; t++) for (size_t i = 0; i < w; i++) h[t * w + i] = word_[size_t(all[t]) * w + i] + place_[t * w + i] + kind_[(t >= asked) * w + i];
    normal(h, first_);
    const auto adds = [&h](const std::vector<float>& x) { for (size_t i = 0; i < h.size(); i++) h[i] += x[i]; };
    std::vector<float> much(count);
    for (const Layer& l : layers_) {
        const std::vector<float> q = through(l.q, h), k = through(l.k, h), v = through(l.v, h);
        std::vector<float> looks(count * w);
        for (size_t t = 0; t < count; t++) for (size_t at = 0; at < w; at += head) { // each head for itself: which of the words matter to this one
            float most = -1e30f, sum = 0;
            for (size_t o = 0; o < count; o++) {
                float d = 0;
                for (size_t i = 0; i < head; i++) d += q[t * w + at + i] * k[o * w + at + i];
                much[o] = d / std::sqrt(float(head)), most = std::max(most, much[o]);
            }
            for (float& x : much) sum += x = std::exp(x - most);
            for (size_t o = 0; o < count; o++) for (size_t i = 0; i < head; i++) looks[t * w + at + i] += much[o] / sum * v[o * w + at + i];
        }
        adds(through(l.out, looks)), normal(h, l.after);
        std::vector<float> up = through(l.up, h);
        for (float& x : up) x *= 0.5f * (1 + std::erf(x * 0.70710678f));
        adds(through(l.down, up)), normal(h, l.last);
    }
    std::vector<float> whole = through(whole_, {h.begin(), h.begin() + std::ptrdiff_t(w)});
    for (float& x : whole) x = std::tanh(x);
    const std::vector<float> is = through(is_, whole);
    return {through(fits_, whole)[0] + through(found_, {words.begin(), words.end()})[0], {is[0], is[1], is[2]}};
}

std::vector<float> Model::meaning(const std::vector<int>& numbers) const {
    std::vector<float> is(size_t(wide_), 0.0f);
    for (const int n : numbers) for (size_t i = 0; i < is.size(); i++) is[i] += word_[size_t(n) * is.size() + i] / float(numbers.size());
    float sum = 0;
    for (size_t i = 0; i < is.size(); i++) is[i] -= middle_[i], sum += is[i] * is[i];
    for (float& x : is) x /= std::sqrt(std::max(sum, 1e-12f));
    return is;
}

Words::Words(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    const auto number = [&in] { uint32_t x = 0; in.read(reinterpret_cast<char*>(&x), 4); return x; };
    const auto word = [&in] { std::string s(size_t(std::max(in.get(), 0)), ' '); in.read(s.data(), std::streamsize(s.size())); return s; };
    if (!in || number() != 0x3157544d) throw std::runtime_error("no words in " + file.string());
    const uint32_t words = number(), counted = number();
    if (words > 1u << 20 || counted > 1u << 20) throw std::runtime_error("no words in " + file.string());
    for (uint32_t i = 0; i < words && in; i++) { const std::string w = word(); at_.emplace(w, int(i)); if (!w.starts_with("##") && !w.starts_with("[")) known_.emplace(w, 0); }
    for (uint32_t i = 0; i < counted && in; i++) { const std::string w = word(); known_[w] = int(number()); }
    if (!in) throw std::runtime_error("the words are not whole");
}

std::vector<int> Words::numbers(std::string_view t) const {
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    std::vector<int> to;
    for (size_t i = 0, end; i < t.size(); i = end) {
        end = i + 1;
        if (t[i] <= ' ') continue;
        if (letter(t[i])) while (end < t.size() && letter(t[end])) end++;
        const size_t before = to.size();
        for (size_t at = i, till; at < end; at = till) { // the longest piece that it knows, and on from there
            auto piece = at_.end();
            for (till = end; till > at && (piece = at_.find((at > i ? "##" : "") + std::string(t.substr(at, till - at)))) == at_.end(); till--) {}
            if (till == at) { to.resize(before), to.push_back(100); break; } // (a word that it cannot read)
            to.push_back(piece->second);
        }
    }
    return to;
}

} // namespace iso
