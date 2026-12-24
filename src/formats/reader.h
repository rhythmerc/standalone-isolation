#pragma once

#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace iso {

// Reads within its bytes, or throws.
struct Reader {
    const std::vector<uint8_t>& bytes;
    size_t at = 0;

    template <typename T> T get() {
        if (at > bytes.size() || bytes.size() - at < sizeof(T)) throw std::runtime_error("read past the end of a file");
        T value;
        std::memcpy(&value, bytes.data() + at, sizeof(T));
        at += sizeof(T);
        return value;
    }
    uint32_t big() { return __builtin_bswap32(get<uint32_t>()); }
    void skip(size_t n) { at += n; }
    std::string text() {
        std::string s;
        while (const char c = get<char>()) s += c;
        return s;
    }
};

} // namespace iso
