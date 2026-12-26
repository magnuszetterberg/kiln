#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace kiln {

// Combines a number with one that stands for everything before it.
inline uint64_t mix_hash(uint64_t hash, uint64_t value) {
    // The steps of splitmix64, which spread every bit over the whole number.
    uint64_t x = (hash ^ value) + 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

// Tells apart the contents of memory. Not safe against somebody who wants two to be the same.
inline uint64_t hash_bytes(uint64_t hash, const void* data, size_t size) {
    const auto* bytes = static_cast<const std::byte*>(data);
    for (; size >= sizeof(uint64_t); size -= sizeof(uint64_t), bytes += sizeof(uint64_t)) {
        uint64_t word = 0;
        std::memcpy(&word, bytes, sizeof(word));
        hash = mix_hash(hash, word);
    }
    uint64_t rest = size;
    std::memcpy(reinterpret_cast<std::byte*>(&rest) + 1, bytes, size);
    return mix_hash(hash, rest);
}

}  // namespace kiln
