#pragma once

// Mistyped words, as the word that was most likely meant: a key beside the right one, two in the wrong order, one too many or too few, a space too many or none at all. What is
// likely is told by how often a word stands in the cards and in the questions that players are thought to ask.

#include <map>
#include <string>
#include <string_view>

namespace iso {

class Spelling {
public:
    void counts(std::string_view text); // its words can be meant
    void knows(const std::map<std::string, int>& words); // the language, and how often each was asked with; without it nothing is changed
    void forgets() { often_ = own_, known_.clear(), all_ = 0; }
    std::string better(const std::string& question) const;

private:
    std::string word(const std::string& w) const;
    double rare(const std::string& w) const;
    bool whole(const std::string& w) const { return often_.contains(w) || (known_.contains(w) && (w.size() > 4 || known_.at(w) > 0)); }
    std::map<std::string, int> own_, often_, known_;
    double all_ = 0;
};

} // namespace iso
