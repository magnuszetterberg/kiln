#include "kiln/render/texture_store.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#include "kiln/render/gpu_device.h"

namespace kiln {
namespace {

// Vulkan promises room for 500,000.
constexpr uint32_t kMaxTextures = 1u << 16;
// Images that take less than this are always sent at once.
constexpr uint64_t kSmall = uint64_t{1} << 20;
// The first version of the others has no more pixels than this along each side.
constexpr uint32_t kFirstSize = 512;
constexpr uint64_t kPerFrame = uint64_t{12} << 20;
constexpr uint64_t kPiece = uint64_t{2} << 20;
// No image gets smaller than this along its longer side because of memory.
constexpr uint32_t kLeastSize = 256;
// Long enough that no frame that is still being drawn can use something.
constexpr uint64_t kFramesInFlight = 8;
constexpr uint64_t kFramesToKeep = 300;
constexpr uint64_t kStagingToKeep = 60;
// Making an image smaller takes more memory at first. This part of the room is the most that all of
// them take for that at the same time.
constexpr uint64_t kShrinkingShare = 16;

nvrhi::Format format_of(PixelFormat format, bool is_srgb) {
    switch (format) {
        case PixelFormat::kRgba8:
            return is_srgb ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM;
        case PixelFormat::kBc7:
            return is_srgb ? nvrhi::Format::BC7_UNORM_SRGB : nvrhi::Format::BC7_UNORM;
        case PixelFormat::kBc5:
            return nvrhi::Format::BC5_UNORM;
        case PixelFormat::kBc4:
            return nvrhi::Format::BC4_UNORM;
    }
    return nvrhi::Format::UNKNOWN;
}

struct Part {
    const std::vector<std::vector<uint8_t>>* levels;
    PixelFormat format;
};
std::vector<Part> parts_of(const Texture& texture) {
    std::vector<Part> parts = {{&texture.levels, texture.format}};
    if (!texture.agreement.empty()) parts.push_back({&texture.agreement, PixelFormat::kBc4});
    return parts;
}

uint64_t bytes_of(const Texture& texture, uint32_t skipped) {
    uint64_t bytes = 0;
    for (const Part& part : parts_of(texture)) {
        for (size_t i = skipped; i < part.levels->size(); ++i) bytes += (*part.levels)[i].size();
    }
    return bytes;
}

uint32_t longer_side(const Texture& texture, uint32_t skipped) {
    return std::max(texture.width, texture.height) >> skipped;
}

}  // namespace

TextureStore::TextureStore(nvrhi::IDevice* device, uint64_t memory)
    : device_(device), list_(device->createCommandList()), memory_(memory) {
    nvrhi::BindlessLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::AllGraphics;
    layout.maxCapacity = kMaxTextures;
    layout.addRegisterSpace(nvrhi::BindingLayoutItem::Texture_SRV(0));
    layout_ = device_->createBindlessLayout(layout);
    table_ = device_->createDescriptorTable(layout_);
    for (uint32_t slot = kMaxTextures; slot > 0; --slot) free_slots_.push_back(slot - 1);
}

void TextureStore::start_frame(uint64_t room, bool at_once) {
    ++frame_;
    room_ = std::min(room, most_);
    lacks_some_ = false;
    at_once_ = at_once;
}

TextureStore::Version TextureStore::make(const Texture& texture, uint32_t skipped) {
    Version version;
    version.skipped = skipped;
    version.bytes = bytes_of(texture, skipped);
    if (on_gpu_ + version.bytes > memory_) return {};
    for (const Part& part : parts_of(texture)) {
        nvrhi::TextureDesc desc;
        desc.width = std::max(texture.width >> skipped, 1u);
        desc.height = std::max(texture.height >> skipped, 1u);
        desc.mipLevels = static_cast<uint32_t>(part.levels->size()) - skipped;
        desc.format = format_of(part.format, is_color(texture.use));
        desc.debugName = "material image";
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        // Not create_texture, which would end the game. A smaller version may still fit.
        const nvrhi::TextureHandle handle = device_->createTexture(desc);
        if (!handle) return {};
        version.parts.push_back(handle);
    }
    on_gpu_ += version.bytes;
    return version;
}

void TextureStore::take_less() {
    // The rest of the game needs memory too, and cannot make do with less.
    most_ = std::min(most_, on_gpu_ / 10 * 9);
    room_ = std::min(room_, most_);
}

nvrhi::ICommandList* TextureStore::list() {
    if (!is_open_) list_->open();
    is_open_ = true;
    return list_;
}

uint64_t TextureStore::send_piece(const Texture& texture, const Version& version,
                                  Progress& progress, uint64_t most) {
    const std::vector<Part> parts = parts_of(texture);
    uint64_t sent = 0;
    while (progress.part < parts.size() && sent < most) {
        const Part& part = parts[progress.part];
        nvrhi::ITexture* const target = version.parts[progress.part];
        const uint32_t level = progress.level + version.skipped;
        const std::vector<uint8_t>& bytes = (*part.levels)[level];
        const uint32_t width = std::max(texture.width >> level, 1u);
        const uint32_t height = std::max(texture.height >> level, 1u);
        const size_t row = level_size(part.format, width, 1);
        // Only whole blocks can be sent in pieces.
        if (bytes.size() <= kPiece || width % 4 != 0) {
            list()->writeTexture(target, 0, progress.level, bytes.data(), row);
            sent += bytes.size();
            progress.row = height;
        } else {
            const uint32_t block = part.format == PixelFormat::kRgba8 ? 1 : 4;
            const uint32_t rows = std::max(static_cast<uint32_t>(kPiece / row), 1u) * block;
            const uint32_t now = std::min(rows, height - progress.row);
            const size_t size = (now + block - 1) / block * row;
            const nvrhi::StagingTextureHandle piece = staging(width, rows, row / (width / block));
            size_t pitch = 0;
            void* const mapped =
                piece ? device_->mapStagingTexture(piece, nvrhi::TextureSlice(),
                                                   nvrhi::CpuAccessMode::Write, &pitch)
                      : nullptr;
            if (mapped != nullptr) {
                std::memcpy(mapped, bytes.data() + progress.row / block * row, size);
                device_->unmapStagingTexture(piece);
                nvrhi::TextureSlice from;
                from.width = width;
                from.height = now;
                nvrhi::TextureSlice into = from;
                into.mipLevel = progress.level;
                into.y = progress.row;
                list()->copyTexture(target, into, piece, from);
            }
            sent += size;
            progress.row += now;
        }
        if (progress.row < height) continue;
        progress.row = 0;
        if (++progress.level == part.levels->size() - version.skipped) {
            progress.level = 0;
            ++progress.part;
        }
    }
    return sent;
}

nvrhi::StagingTextureHandle TextureStore::staging(uint32_t width, uint32_t rows,
                                                  size_t bytes_per_block) {
    nvrhi::TextureDesc desc;
    desc.width = width;
    desc.height = rows;
    // Only the size of its blocks matters.
    desc.format = bytes_per_block == 16  ? nvrhi::Format::BC7_UNORM
                  : bytes_per_block == 8 ? nvrhi::Format::BC4_UNORM
                                         : nvrhi::Format::RGBA8_UNORM;
    desc.debugName = "piece of an image";
    desc.initialState = nvrhi::ResourceStates::CopySource;
    desc.keepInitialState = true;
    const auto found = std::find_if(staging_.begin(), staging_.end(), [&](const Staging& one) {
        const nvrhi::TextureDesc& other = one.texture->getDesc();
        return one.frame + kFramesInFlight < frame_ && other.width == desc.width &&
               other.height == desc.height && other.format == desc.format;
    });
    if (found != staging_.end()) {
        found->frame = frame_;
        return found->texture;
    }
    const nvrhi::StagingTextureHandle made =
        device_->createStagingTexture(desc, nvrhi::CpuAccessMode::Write);
    if (made) staging_.push_back({made, frame_});
    return made;
}

void TextureStore::give_slots(Version& version) {
    uint32_t* const slots[] = {&version.slots.image, &version.slots.agreement};
    for (size_t i = 0; i < version.parts.size(); ++i) {
        *slots[i] = free_slots_.back();
        free_slots_.pop_back();
        device_->writeDescriptorTable(
            table_, nvrhi::BindingSetItem::Texture_SRV(*slots[i], version.parts[i]));
    }
}

TextureStore::Slots TextureStore::slots(const std::shared_ptr<const Texture>& texture) {
    if (texture == nullptr) return {};
    const auto found = entries_.find(texture);
    if (found != entries_.end()) {
        found->second.last_used = frame_;
        return found->second.shown.slots;
    }
    // For this version, and the one that may follow.
    if (free_slots_.size() < 4) {
        if (!std::exchange(is_full_, true)) {
            std::fprintf(stderr,
                         "error: the game uses more than %u images at the same time, so some "
                         "surfaces have none (let materials share images)\n",
                         kMaxTextures / 2);
        }
        return {};
    }
    Entry entry;
    entry.last_used = frame_;
    const auto most = static_cast<uint32_t>(texture->levels.size()) - 1;
    uint32_t skipped = 0;
    if (!at_once_ && bytes_of(*texture, 0) > kSmall) {
        while (skipped < most && longer_side(*texture, skipped) > kFirstSize) ++skipped;
    }
    // Without room, it does not even start at full size.
    while (skipped < most && longer_side(*texture, skipped) > kLeastSize &&
           bytes() + bytes_of(*texture, skipped) > room_) {
        ++skipped;
        entry.wanted = skipped;
    }
    entry.shown = make(*texture, skipped);
    if (!entry.shown) take_less();
    while (!entry.shown && skipped < most) {
        entry.wanted = ++skipped;
        entry.shown = make(*texture, skipped);
    }
    if (!entry.shown) {
        lacks_some_ = true;
        return {};
    }
    Progress progress;
    send_piece(*texture, entry.shown, progress, UINT64_MAX);
    give_slots(entry.shown);
    entry.id = next_id_++;
    entry.shown.slots.id = entry.id;
    return entries_.emplace(texture, std::move(entry)).first->second.shown.slots;
}

uint64_t TextureStore::bytes_on_gpu() const {
    return on_gpu_;
}

uint64_t TextureStore::bytes() const {
    uint64_t bytes = 0;
    for (const auto& [texture, entry] : entries_) {
        bytes += bytes_of(*texture, std::min(entry.shown.skipped, entry.wanted));
    }
    return bytes;
}

bool TextureStore::is_busy() const {
    // One that is missing has its chance when the GPU gives back what is retired.
    if (grows_ || (lacks_some_ && !retired_.empty())) return true;
    return std::any_of(entries_.begin(), entries_.end(), [](const auto& entry) {
        return entry.second.shown.skipped != entry.second.wanted;
    });
}

bool TextureStore::is_limited() const {
    return std::any_of(entries_.begin(), entries_.end(),
                       [](const auto& entry) { return entry.second.wanted > 0; });
}

void TextureStore::retire(Version version, uint64_t smaller) {
    if (version) retired_.push_back({std::move(version), frame_, smaller});
}

void TextureStore::remove_retired() {
    std::erase_if(retired_, [&](const Retired& retired) {
        if (retired.frame + kFramesInFlight >= frame_) return false;
        for (const uint32_t slot : {retired.version.slots.image, retired.version.slots.agreement}) {
            if (slot != kNone) free_slots_.push_back(slot);
        }
        on_gpu_ -= retired.version.bytes;
        shrinking_ -= retired.smaller;
        return true;
    });
}

void TextureStore::fit() {
    grows_ = false;
    uint64_t total = 0;
    for (const auto& [texture, entry] : entries_) total += bytes_of(*texture, entry.wanted);
    while (total > room_) {
        const std::shared_ptr<const Texture>* largest = nullptr;
        Entry* chosen = nullptr;
        uint64_t most = 0;
        for (auto& [texture, entry] : entries_) {
            const uint64_t bytes = bytes_of(*texture, entry.wanted);
            if (bytes <= most || longer_side(*texture, entry.wanted) <= kLeastSize ||
                entry.wanted + 1 >= texture->levels.size()) {
                continue;
            }
            most = bytes;
            largest = &texture;
            chosen = &entry;
        }
        if (chosen == nullptr) return;
        ++chosen->wanted;
        total -= most - bytes_of(**largest, chosen->wanted);
    }
    // One gets larger again when there is much room, so that nothing goes back and forth.
    const uint64_t safe = room_ / 10 * 9;
    for (auto& [texture, entry] : entries_) {
        if (entry.wanted == 0 || entry.last_used != frame_) continue;
        const uint64_t larger =
            total - bytes_of(*texture, entry.wanted) + bytes_of(*texture, entry.wanted - 1);
        if (larger > safe) continue;
        --entry.wanted;
        grows_ = true;
        return;
    }
}

void TextureStore::make_next(const Texture& texture, Entry& entry) {
    const uint64_t bytes = bytes_of(texture, entry.wanted);
    const bool shrinks = entry.wanted > entry.shown.skipped;
    if (shrinks) {
        // All at once could take the last memory, just when there is little. One is always
        // possible.
        if (shrinking_ > 0 && shrinking_ + bytes > room_ / kShrinkingShare) return;
    } else if (on_gpu_ - entry.shown.bytes + bytes > room_) {
        // Others have to get smaller first.
        return;
    }
    entry.next = make(texture, entry.wanted);
    entry.progress = {};
    if (entry.next) {
        if (shrinks) shrinking_ += bytes;
        return;
    }
    take_less();
    if (!shrinks) {
        entry.wanted = entry.shown.skipped;
    } else if (retired_.empty()) {
        // Nothing can get smaller without some memory. So this one goes, and is made again when the
        // GPU has given it back, in a few frames.
        retire(std::exchange(entry.shown, {}));
    }
}

void TextureStore::finish_frame() {
    // Without room, what is not in use goes at once.
    const uint64_t kept = bytes() > room_ ? kFramesInFlight : kFramesToKeep;
    for (auto entry = entries_.begin(); entry != entries_.end();) {
        if (entry->second.last_used + kept >= frame_) {
            ++entry;
            continue;
        }
        const uint64_t smaller = entry->second.bytes_if_smaller();
        retire(std::move(entry->second.shown));
        retire(std::move(entry->second.next), smaller);
        entry = entries_.erase(entry);
    }
    remove_retired();
    // One in each frame, because giving memory back takes time too.
    const auto idle = std::find_if(staging_.begin(), staging_.end(), [&](const Staging& one) {
        return one.frame + kStagingToKeep < frame_;
    });
    if (idle != staging_.end()) staging_.erase(idle);
    fit();

    uint64_t left = at_once_ ? UINT64_MAX : kPerFrame;
    // Making a large image takes about as long as filling a part of it.
    bool has_made_one = false;
    for (auto& [texture, entry] : entries_) {
        if (left == 0) break;
        if (entry.next && entry.next.skipped != entry.wanted) {
            const uint64_t smaller = entry.bytes_if_smaller();
            retire(std::exchange(entry.next, {}), smaller);
        }
        if (entry.shown.skipped == entry.wanted) continue;
        if (!entry.next) {
            if (free_slots_.size() < 2 || (has_made_one && !at_once_)) continue;
            make_next(*texture, entry);
            if (!entry.next) continue;
            has_made_one = true;
        }
        const uint64_t sent = send_piece(*texture, entry.next, entry.progress, left);
        left -= std::min(left, sent);
        if (entry.progress.part < entry.next.parts.size()) continue;
        give_slots(entry.next);
        entry.next.slots.id = entry.id;
        const uint64_t smaller = entry.bytes_if_smaller();
        retire(std::exchange(entry.shown, std::exchange(entry.next, {})), smaller);
    }
    std::erase_if(entries_, [](const auto& entry) { return !entry.second.shown; });
    if (lacks_some_ && retired_.empty() && !std::exchange(said_no_memory_, true)) {
        std::fprintf(stderr,
                     "error: the GPU has no memory left for some images, so some surfaces have "
                     "none (use smaller images, or close other programs that use the GPU)\n");
    }
    if (is_open_) {
        // Images in the table are not tracked, but at its end, the list makes them readable again.
        list_->close();
        device_->executeCommandList(list_);
        is_open_ = false;
    }
}

}  // namespace kiln
