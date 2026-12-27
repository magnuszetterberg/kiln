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
// If all images together need too much memory, the largest ones stay smaller. If there is less
// memory than expected, images get smaller too, instead of ending the game.
class TextureStore {
public:
    static constexpr uint32_t kNone = 0xFFFFFFFF;

    // Tests can pretend that the GPU has only so many bytes.
    explicit TextureStore(nvrhi::IDevice* device, uint64_t memory = UINT64_MAX);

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

    // Of all images in the size that they should have.
    uint64_t bytes() const;
    // Also of those that are on their way, or that the GPU may still be using.
    uint64_t bytes_on_gpu() const;
    // Whether some images will still get larger or smaller.
    bool is_busy() const;
    // Whether some images are smaller than they could be, because of memory.
    bool is_limited() const;

private:
    // An image without its largest levels.
    struct Version {
        uint32_t skipped = 0;
        // The image itself, and for compressed normals how much they agree.
        std::vector<nvrhi::TextureHandle> parts;
        Slots slots;
        uint64_t bytes = 0;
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
        // Of the image without so many levels. Adding them up for many images takes long.
        std::vector<uint64_t> bytes;
        // Of the next version, if it is there to save memory, or else 0.
        uint64_t bytes_if_smaller() const { return next.skipped > shown.skipped ? next.bytes : 0; }
    };
    struct Retired {
        Version version;
        uint64_t frame = 0;
        uint64_t smaller = 0;  // bytes of what is there instead, if it was made to save memory
    };

    struct Staging {
        nvrhi::StagingTextureHandle texture;
        uint64_t frame = 0;  // that used it last
    };

    // Empty if there is no memory left.
    Version make(const Texture& texture, uint32_t skipped);
    // Makes the next version of an image if there is memory for it now.
    void make_next(const Texture& texture, Entry& entry);
    // Images may never again take as much as they do now.
    void take_less();
    // Sends up to so many bytes, and returns how many it sent. Then the progress is at the end, or
    // there is more to do.
    uint64_t send_piece(const Texture& texture, const Version& version, Progress& progress,
                        uint64_t most);
    void give_slots(Version& version);
    void retire(Version version, uint64_t smaller = 0);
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
    bool is_full_ = false;     // and that was said
    bool grows_ = false;       // one image did in this frame, and others may follow
    bool lacks_some_ = false;  // in this frame, because there is no memory
    bool said_no_memory_ = false;
    std::vector<Retired> retired_;
    std::vector<Staging> staging_;
    uint64_t memory_;
    uint64_t room_ = UINT64_MAX;
    uint64_t most_ = UINT64_MAX;  // since there was no memory left
    uint64_t on_gpu_ = 0;
    uint64_t shrinking_ = 0;  // bytes of smaller versions next to the ones that they replace
    uint64_t frame_ = 0;
    uint32_t next_id_ = 1;
    bool at_once_ = true;
};

}  // namespace kiln
