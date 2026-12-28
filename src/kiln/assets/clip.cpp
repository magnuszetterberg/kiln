#include "kiln/assets/clip.h"

#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr uint64_t kMaxDecodedFrames = uint64_t{kSampleRate} * 10;
// Together a bit less than a second.
constexpr size_t kWindowFrames = 4096;
constexpr size_t kWindowBlocks = 10;

}  // namespace

float middle_of(const float* samples, uint32_t channels, size_t frame) {
    if (channels == 1) return samples[frame];
    return (samples[frame * 2] + samples[frame * 2 + 1]) * 0.5f;
}

struct ClipReader::Decoder {
    ma_decoder state{};
    bool open = false;

    // The file must stay in memory while the decoder is used. With 0 channels, uses as many as the
    // file has.
    Decoder(const std::string& file, uint32_t channels) {
        const ma_decoder_config config =
            ma_decoder_config_init(ma_format_f32, channels, kSampleRate);
        open = ma_decoder_init_memory(file.data(), file.size(), &config, &state) == MA_SUCCESS;
    }
    ~Decoder() {
        if (open) ma_decoder_uninit(&state);
    }
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    size_t read(float* samples, size_t frames) {
        ma_uint64 count = 0;
        if (open) ma_decoder_read_pcm_frames(&state, samples, frames, &count);
        // Files can hold any number, and one that is not finite would silence the whole mix.
        for (size_t i = 0; i < count * state.outputChannels; ++i) {
            if (!(std::abs(samples[i]) <= 16.0f)) samples[i] = 0.0f;
        }
        return static_cast<size_t>(count);
    }
};

ClipReader::ClipReader(std::shared_ptr<const Clip> clip) : clip_(std::move(clip)) {
    if (clip_->samples.empty()) {
        decoder_ = std::make_unique<Decoder>(clip_->encoded, clip_->channels);
    }
}
ClipReader::~ClipReader() = default;
ClipReader::ClipReader(ClipReader&&) noexcept = default;
ClipReader& ClipReader::operator=(ClipReader&&) noexcept = default;

size_t ClipReader::read(float* samples, size_t frames) {
    if (decoder_) return decoder_->read(samples, frames);
    const size_t count = static_cast<size_t>(std::min<uint64_t>(frames, clip_->frames - position_));
    std::copy_n(clip_->samples.data() + position_ * clip_->channels, count * clip_->channels,
                samples);
    position_ += count;
    return count;
}

void ClipReader::seek(uint64_t frame) {
    position_ = std::min(frame, clip_->frames);
    if (decoder_ && decoder_->open) ma_decoder_seek_to_pcm_frame(&decoder_->state, position_);
}

ClipWindow::ClipWindow(std::shared_ptr<const Clip> clip) : clip_(clip), reader_(std::move(clip)) {}

const ClipWindow::Block& ClipWindow::block_at(uint64_t first) {
    ++reads_;
    const auto known = std::find_if(blocks_.begin(), blocks_.end(),
                                    [&](const Block& block) { return block.first == first; });
    if (known != blocks_.end()) {
        known->used = reads_;
        return *known;
    }
    if (blocks_.size() < kWindowBlocks) blocks_.emplace_back();
    Block& block =
        *std::min_element(blocks_.begin(), blocks_.end(),
                          [](const Block& a, const Block& b) { return a.used < b.used; });
    if (next_ != first) reader_.seek(first);
    std::vector<float> read(kWindowFrames * clip_->channels);
    size_t count = 0;
    while (count < kWindowFrames) {
        const size_t more =
            reader_.read(read.data() + count * clip_->channels, kWindowFrames - count);
        if (more == 0) break;
        count += more;
    }
    next_ = first + count;
    block = {first, reads_, std::vector<float>(kWindowFrames)};
    for (size_t i = 0; i < count; ++i)
        block.samples[i] = middle_of(read.data(), clip_->channels, i);
    return block;
}

void ClipWindow::read(uint64_t first, float* samples, size_t frames) {
    if (!clip_->samples.empty()) {
        for (size_t i = 0; i < frames; ++i) {
            samples[i] = middle_of(clip_->samples.data(), clip_->channels, first + i);
        }
        return;
    }
    while (frames > 0) {
        const size_t skipped = static_cast<size_t>(first % kWindowFrames);
        const size_t count = std::min(frames, kWindowFrames - skipped);
        const Block& block = block_at(first - skipped);
        std::copy_n(block.samples.data() + skipped, count, samples);
        first += count;
        samples += count;
        frames -= count;
    }
}

const std::vector<std::string>& clip_suffixes() {
    static const std::vector<std::string> suffixes = {".wav", ".ogg", ".mp3", ".flac"};
    return suffixes;
}

bool is_clip_file(const std::string& path) {
    return std::any_of(clip_suffixes().begin(), clip_suffixes().end(),
                       [&](const std::string& suffix) { return path.ends_with(suffix); });
}

Result<std::shared_ptr<const Clip>> load_clip(const std::filesystem::path& path) {
    Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    auto clip = std::make_shared<Clip>();
    clip->encoded = std::move(file.value());

    using Decoder = ClipReader::Decoder;
    auto decoder = std::make_unique<Decoder>(clip->encoded, 0);
    if (decoder->open && decoder->state.outputChannels > 2) {
        decoder = std::make_unique<Decoder>(clip->encoded, 2);
    }
    if (!decoder->open) {
        return Error{"this is not a sound file that Kiln can read",
                     "save it as .wav, .ogg, .mp3, or .flac", path.generic_string()};
    }
    clip->channels = decoder->state.outputChannels;
    ma_uint64 length = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder->state, &length);
    if (length > kMaxDecodedFrames) {
        clip->frames = length;
        return std::shared_ptr<const Clip>(std::move(clip));
    }

    std::vector<float> block(size_t{4096} * clip->channels);
    while (const size_t count = decoder->read(block.data(), 4096)) {
        clip->frames += count;
        // Some files do not say how long they are.
        if (clip->frames > kMaxDecodedFrames) {
            clip->samples = {};
        } else {
            const auto end = block.begin() + static_cast<std::ptrdiff_t>(count * clip->channels);
            clip->samples.insert(clip->samples.end(), block.begin(), end);
        }
    }
    if (clip->frames == 0) {
        return Error{"this sound file is empty", "export it again", path.generic_string()};
    }
    decoder.reset();
    if (!clip->samples.empty()) clip->encoded = {};
    return std::shared_ptr<const Clip>(std::move(clip));
}

}  // namespace kiln
