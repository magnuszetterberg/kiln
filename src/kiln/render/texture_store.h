#pragma once

#include <nvrhi/nvrhi.h>
#include <cstdint>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <vector>

#include "kiln/assets/texture.h"

namespace kiln {

// The images of materials on the GPU, all bound at once. A large image is first there as one of its
// smaller versions, and the rest follows over the next frames, so that no frame has to wait for it.
// If all images together need too much memory, the largest ones stay smaller.
class TextureStore {
public:
    static constexpr uint32_t kNone = 0xFFFFFFFF;

    explicit TextureStore(nvrhi::IDevice* device);

    nvrhi::IBindingLayout* layout() const { return layout_; }
    nvrhi::IDescriptorTable* table() const { return table_; }

    // Room is how many bytes all images may take. At once means that every image is complete when
    // it is first used.
    void start_frame(uint64_t room, bool at_once);
    struct Slots {
        uint32_t image = kNone;
        uint32_t agreement =
            kNone;  // of the directions in smaller versions, for compressed normals
        // Stays the same when a larger version arrives, unlike the others. 0 without an image.
        uint32_t id = 0;
    };
    // Where shaders find an image, which can be null.
    Slots slots(const std::shared_ptr<const Texture>& texture);
    // Removes what has not been used for a while, and sends the next pieces of large images. Call
    // before the GPU gets the work of the frame.
    void finish_frame();

    uint64_t bytes() const;
    // Whether some images will still get larger.
    bool is_busy() const;

private:
    // An image without its largest levels.
    struct Version {
        uint32_t skipped = 0;
        // The image itself, and for compressed normals how much they agree.
        std::vector<nvrhi::TextureHandle> parts;
        Slots slots;
        explicit operator bool() const { return !parts.empty(); }
    };
    // How much of a version was sent.
    struct Progress {
        size_t part = 0;
        uint32_t level = 0;  // of the version
        uint32_t row = 0;    // in pixels
    };
    struct Entry {
        Version shown;
        Version next;  // on its way
        Progress progress;
        uint32_t wanted = 0;  // levels to skip
        uint32_t id = 0;
        uint64_t last_used = 0;
    };
    struct Retired {
        Version version;
        uint64_t frame = 0;
    };

    struct Staging {
        nvrhi::StagingTextureHandle texture;
        uint64_t frame = 0;  // that used it last
    };

    Version make(const Texture& texture, uint32_t skipped);
    // Sends up to so many bytes, and returns how many it sent. Then the progress is at the end, or
    // there is more to do.
    uint64_t send_piece(const Texture& texture, const Version& version, Progress& progress,
                        uint64_t most);
    void give_slots(Version& version);
    void retire(Version version);
    void remove_retired();
    // Decides how large each image should be.
    void fit();

    // Memory for a piece of any image of this width. Getting some from the system takes long, so it
    // is used again.
    nvrhi::StagingTextureHandle staging(uint32_t width, uint32_t rows, size_t bytes_per_block);
    // For everything that is sent in this frame.
    nvrhi::ICommandList* list();

    nvrhi::IDevice* device_;
    nvrhi::CommandListHandle list_;
    bool is_open_ = false;
    nvrhi::BindingLayoutHandle layout_;
    nvrhi::DescriptorTableHandle table_;
    std::map<std::shared_ptr<const Texture>, Entry> entries_;
    std::vector<uint32_t> free_slots_;
    bool is_full_ = false;  // and that was said
    std::vector<Retired> retired_;
    std::vector<Staging> staging_;
    uint64_t room_ = UINT64_MAX;
    uint64_t frame_ = 0;
    uint32_t next_id_ = 1;
    bool at_once_ = true;
};

}  // namespace kiln
