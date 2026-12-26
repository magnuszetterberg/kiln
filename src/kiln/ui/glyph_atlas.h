#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string_view>
#include <tuple>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

// Letters drawn at their exact pixel size and packed into one image, for sharp text.
class GlyphAtlas {
public:
    struct Glyph {
        // Place in the atlas. Empty for spaces.
        uint32_t x = 0;
        uint32_t y = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        // From the pen position on the baseline to the top left corner.
        float left = 0.0f;
        float top = 0.0f;
        float advance = 0.0f;
    };
    struct Metrics {
        float ascent = 0.0f;
        float line_height = 0.0f;
    };

    static constexpr uint32_t kWidth = 1024;
    static constexpr int kMaxSize = 512;

    GlyphAtlas();
    ~GlyphAtlas();
    GlyphAtlas(const GlyphAtlas&) = delete;
    GlyphAtlas& operator=(const GlyphAtlas&) = delete;

    // Fonts have a number. These two are built in.
    static constexpr size_t kRegular = 0;
    static constexpr size_t kBold = 1;
    // Returns the number of a font file, or fails if it cannot be used.
    Result<size_t> load_font(const std::filesystem::path& path);

    Metrics metrics(size_t font, int size) const;
    float kerning(size_t font, int size, char32_t left, char32_t right) const;
    Glyph glyph(size_t font, int size, char32_t character);
    // The same letter with soft edges, reaching twice the radius further to every side.
    Glyph soft_glyph(size_t font, int size, char32_t character, int radius);

    // Empties the atlas if it ran out of room. Call between frames, when no glyphs are in use.
    void begin_frame();

    // One byte of coverage per pixel. The version changes whenever the pixels do.
    const std::vector<uint8_t>& pixels() const { return pixels_; }
    uint32_t height() const { return static_cast<uint32_t>(pixels_.size() / kWidth); }
    uint64_t version() const { return version_; }

private:
    struct Font;

    Glyph make_glyph(size_t font, int size, char32_t character, int radius);
    bool reserve(uint32_t width, uint32_t height, uint32_t& x, uint32_t& y);

    std::vector<std::unique_ptr<Font>> fonts_;
    // By font, size, character, and radius.
    std::map<std::tuple<size_t, int, char32_t, int>, Glyph> glyphs_;
    std::vector<uint8_t> pixels_;
    uint64_t version_ = 0;
    uint32_t next_x_ = 0;
    uint32_t row_y_ = 0;
    uint32_t row_height_ = 0;
    bool full_ = false;
};

// Reads the next character of UTF-8 text and moves the offset past it. Invalid bytes become U+FFFD.
char32_t next_character(std::string_view text, size_t& offset);

}  // namespace kiln
