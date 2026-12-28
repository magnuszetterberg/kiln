#pragma once

#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace kiln {

// All components of one type, stored contiguously and looked up by entity index.
class ComponentStorageBase {
public:
    virtual ~ComponentStorageBase() = default;
    virtual void* add(uint32_t entity) = 0;
    virtual void* get(uint32_t entity) = 0;
    virtual void remove(uint32_t entity) = 0;
    virtual const std::vector<uint32_t>& owners() const = 0;
};

template <typename T>
class ComponentStorage final : public ComponentStorageBase {
public:
    // Returns the existing component if the entity already has one.
    void* add(uint32_t entity) override {
        if (void* existing = get(entity)) return existing;
        if (entity >= slots_.size()) slots_.resize(size_t{entity} + 1, kEmpty);
        slots_[entity] = static_cast<uint32_t>(items_.size());
        owners_.push_back(entity);
        return &items_.emplace_back();
    }

    void* get(uint32_t entity) override {
        if (entity >= slots_.size() || slots_[entity] == kEmpty) return nullptr;
        return &items_[slots_[entity]];
    }

    void remove(uint32_t entity) override {
        if (get(entity) == nullptr) return;
        const uint32_t slot = slots_[entity];
        slots_[owners_.back()] = slot;
        if (slot + 1 != items_.size()) items_[slot] = std::move(items_.back());
        owners_[slot] = owners_.back();
        items_.pop_back();
        owners_.pop_back();
        slots_[entity] = kEmpty;
    }

    const std::vector<uint32_t>& owners() const override { return owners_; }

private:
    static constexpr uint32_t kEmpty = std::numeric_limits<uint32_t>::max();

    std::vector<uint32_t> slots_;
    std::vector<uint32_t> owners_;
    std::vector<T> items_;
};

}  // namespace kiln
