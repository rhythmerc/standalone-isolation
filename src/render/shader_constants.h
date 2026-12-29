#pragma once

#include <SDL3/SDL.h>

#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <utility>
#include <vector>

namespace iso {

// SPIR-V with its specialization constants 0, 1.. set to these (SDL has no way to give them with a pipeline).
inline std::vector<Uint32> with_constants(const unsigned char* code, size_t size, std::initializer_list<Uint32> values) {
    std::vector<Uint32> words(size / 4);
    std::memcpy(words.data(), code, size);
    std::vector<std::pair<Uint32, Uint32>> of; // the constant's name in there, its value
    size_t set = 0;
    for (size_t i = 5; i < words.size() && words[i] >> 16; i += words[i] >> 16) {
        const Uint32 what = words[i] & 0xFFFF;
        if (what == 71 && words[i + 2] == 1 && words[i + 3] < values.size()) of.push_back({words[i + 1], values.begin()[words[i + 3]]}); // (OpDecorate .. SpecId)
        else if (what == 50) for (const auto& [id, value] : of) if (words[i + 2] == id) words[i + 3] = value, set++;                      // (OpSpecConstant)
    }
    if (set != values.size()) throw std::runtime_error("a shader's constants");
    return words;
}

} // namespace iso
