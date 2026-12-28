#pragma once

// A small BERT (two layers of 128) on the processor, for MU-TH-UR: it says how well a sentence of her cards answers a question. One thread, no library; its two files are made by
// tools/mother/pack_model.py. It can only judge, and makes no text.

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace iso {

// Text in small letters to the numbers that the model reads. (ASCII; what else is there is left out.)
class Words {
public:
    static constexpr int kStart = 101, kEnd = 102; // before all that it reads; after the question and after the sentence
    explicit Words(const std::filesystem::path& file);
    std::vector<int> numbers(std::string_view text) const;
    // The words of the language, and how often they were in the questions it learnt from. (For mother/spelling.h.)
    const std::map<std::string, int>& known() const { return known_; }

private:
    std::unordered_map<std::string, int> at_; // (a piece that goes on with a word has ## before it)
    std::map<std::string, int> known_;
};

class Model {
public:
    static constexpr int kLongest = 128; // numbers in all
    struct Verdict { float fits; std::array<float, 3> is; }; // more than 0: it is an answer; and whether that is neither yes nor no, a yes, or a no
    explicit Model(const std::filesystem::path& file);
    // `words`: how well the sentence was found by its words, how much better than the next one, and which place it had, by tens.
    Verdict judge(const std::vector<int>& question, const std::vector<int>& sentence, const std::array<float, 3>& words) const;
    // What some numbers mean, as a direction: two that point the same way are of the same matter.
    std::vector<float> meaning(const std::vector<int>& numbers) const;

private:
    struct Dense { int from = 0, to = 0; const float *weights = nullptr, *more = nullptr; }; // (the weights of each input side by side)
    struct Norm { const float *by = nullptr, *more = nullptr; };
    struct Layer { Dense q, k, v, out; Norm after; Dense up, down; Norm last; };
    void normal(std::vector<float>& x, const Norm& n) const;
    int words_ = 0, wide_ = 0, inner_ = 0, heads_ = 0;
    std::vector<float> file_, middle_;
    const float *word_ = nullptr, *place_ = nullptr, *kind_ = nullptr;
    Norm first_;
    std::vector<Layer> layers_;
    Dense whole_, fits_, is_, found_;
};

} // namespace iso
