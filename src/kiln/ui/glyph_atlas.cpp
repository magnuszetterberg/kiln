#include "kiln/ui/glyph_atlas.h"

#include <stb_truetype.h>

#include <algorithm>
#include <stdexcept>
#include <string>

#include "fonts/bold.h"
#include "fonts/regular.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr uint32_t kFirstHeight = 256;
constexpr uint32_t kMaxHeight = 8192;

// Replaces each of `count` pixels that are `step` apart by the average of those around it.
void average(uint8_t* pixels, size_t count, size_t step, size_t radius, std::vector<uint8_t>& row) {
    row.resize(count);
    for (size_t i = 0; i < count; ++i) row[i] = pixels[i * step];
    const size_t window = 2 * radius + 1;
    size_t sum = 0;
    for (size_t i = 0; i < std::min(radius, count); ++i) sum += row[i];
    for (size_t i = 0; i < count; ++i) {
        if (i + radius < count) sum += row[i + radius];
        if (i > radius) sum -= row[i - radius - 1];
        pixels[i * step] = static_cast<uint8_t>(sum / window);
    }
}

// Averaging twice looks close to a Gaussian blur, and costs the same for every radius.
void soften(std::vector<uint8_t>& pixels, size_t width, size_t height, size_t radius) {
    std::vector<uint8_t> row;
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t y = 0; y < height; ++y) average(&pixels[y * width], width, 1, radius, row);
        for (size_t x = 0; x < width; ++x) average(&pixels[x], height, width, radius, row);
    }
    // The thin lines of letters would nearly vanish.
    constexpr int kGain = 3;
    for (uint8_t& pixel : pixels) pixel = static_cast<uint8_t>(std::min(pixel * kGain, 255));
}

}  // namespace

struct GlyphAtlas::Font {
    std::string file;  // stays in memory, because info points into it
    stbtt_fontinfo info;
};

GlyphAtlas::GlyphAtlas() : pixels_(size_t{kWidth} * kFirstHeight) {
    for (const unsigned char* data : {k_font_regular, k_font_bold}) {
        fonts_.push_back(std::make_unique<Font>());
        if (stbtt_InitFont(&fonts_.back()->info, data, 0) == 0) {
            throw std::runtime_error("the built-in fonts are damaged");
        }
    }
}

Result<size_t> GlyphAtlas::load_font(const std::filesystem::path& path) {
    Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    auto font = std::make_unique<Font>();
    font->file = std::move(file.value());
    const auto* data = reinterpret_cast<const unsigned char*>(font->file.data());
    // The reader does not check sizes, so sort out files that are something else.
    const bool usable = font->file.size() > 1000 && stbtt_GetNumberOfFonts(data) > 0 &&
                        stbtt_InitFont(&font->info, data, stbtt_GetFontOffsetForIndex(data, 0));
    if (!usable) {
        return Error{"\"" + path.filename().string() + "\" is not a usable font",
                     "use a .ttf or .otf file"};
    }
    fonts_.push_back(std::move(font));
    return fonts_.size() - 1;
}

GlyphAtlas::~GlyphAtlas() = default;

GlyphAtlas::Metrics GlyphAtlas::metrics(size_t font_number, int size) const {
    const stbtt_fontinfo* font = &fonts_[font_number]->info;
    int ascent = 0;
    int descent = 0;
    int gap = 0;
    stbtt_GetFontVMetrics(font, &ascent, &descent, &gap);
    const float scale = stbtt_ScaleForMappingEmToPixels(font, static_cast<float>(size));
    return {static_cast<float>(ascent) * scale, static_cast<float>(ascent - descent + gap) * scale};
}

float GlyphAtlas::kerning(size_t font_number, int size, char32_t left, char32_t right) const {
    const stbtt_fontinfo* font = &fonts_[font_number]->info;
    const float scale = stbtt_ScaleForMappingEmToPixels(font, static_cast<float>(size));
    return scale * static_cast<float>(stbtt_GetCodepointKernAdvance(font, static_cast<int>(left),
                                                                    static_cast<int>(right)));
}

bool GlyphAtlas::reserve(uint32_t width, uint32_t height, uint32_t& x, uint32_t& y) {
    // One empty pixel around each glyph keeps neighbors apart.
    if (next_x_ + width + 1 > kWidth) {
        row_y_ += row_height_ + 1;
        next_x_ = 0;
        row_height_ = 0;
    }
    uint32_t needed = this->height();
    while (row_y_ + height + 1 > needed) needed *= 2;
    if (width + 1 > kWidth || needed > kMaxHeight) return false;
    // Rows are stored one after another, so adding more keeps every glyph in place.
    pixels_.resize(size_t{kWidth} * needed);
    x = next_x_;
    y = row_y_;
    next_x_ += width + 1;
    row_height_ = std::max(row_height_, height);
    return true;
}

GlyphAtlas::Glyph GlyphAtlas::glyph(size_t font, int size, char32_t character) {
    return soft_glyph(font, size, character, 0);
}

GlyphAtlas::Glyph GlyphAtlas::soft_glyph(size_t font, int size, char32_t character, int radius) {
    const auto key = std::tuple(font, size, character, radius);
    const auto found = glyphs_.find(key);
    if (found != glyphs_.end()) return found->second;
    return glyphs_.emplace(key, make_glyph(font, size, character, radius)).first->second;
}

GlyphAtlas::Glyph GlyphAtlas::make_glyph(size_t font_number, int size, char32_t character,
                                         int radius) {
    const stbtt_fontinfo* font = &fonts_[font_number]->info;
    const float scale = stbtt_ScaleForMappingEmToPixels(font, static_cast<float>(size));
    const int index = stbtt_FindGlyphIndex(font, static_cast<int>(character));
    int advance = 0;
    int bearing = 0;
    stbtt_GetGlyphHMetrics(font, index, &advance, &bearing);
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    stbtt_GetGlyphBitmapBox(font, index, scale, scale, &left, &top, &right, &bottom);

    Glyph glyph;
    glyph.advance = static_cast<float>(advance) * scale;
    if (right <= left || bottom <= top) return glyph;

    const int border = 2 * radius;
    const int width = right - left + 2 * border;
    const int height = bottom - top + 2 * border;
    if (!reserve(static_cast<uint32_t>(width), static_cast<uint32_t>(height), glyph.x, glyph.y)) {
        full_ = true;
        return glyph;
    }
    glyph.left = static_cast<float>(left - border);
    glyph.top = static_cast<float>(top - border);
    glyph.width = static_cast<uint32_t>(width);
    glyph.height = static_cast<uint32_t>(height);
    std::vector<uint8_t> letter(size_t{glyph.width} * glyph.height);
    stbtt_MakeGlyphBitmap(font, &letter[static_cast<size_t>(border * width + border)], right - left,
                          bottom - top, width, scale, scale, index);
    if (radius > 0) soften(letter, glyph.width, glyph.height, static_cast<size_t>(radius));
    for (size_t y = 0; y < glyph.height; ++y) {
        std::copy_n(&letter[y * glyph.width], glyph.width,
                    &pixels_[(glyph.y + y) * kWidth + glyph.x]);
    }
    ++version_;
    return glyph;
}

void GlyphAtlas::begin_frame() {
    if (!full_) return;
    glyphs_.clear();
    pixels_.assign(size_t{kWidth} * kFirstHeight, 0);
    next_x_ = 0;
    row_y_ = 0;
    row_height_ = 0;
    full_ = false;
    ++version_;
}

char32_t next_character(std::string_view text, size_t& offset) {
    constexpr char32_t kInvalid = 0xFFFD;
    const auto byte = [&](size_t i) { return static_cast<uint8_t>(text[i]); };
    const uint8_t first = byte(offset++);
    if (first < 0x80) return first;
    const int extra = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : 1;
    if (first < 0xC2 || first > 0xF4) return kInvalid;
    char32_t value = first & (0x3Fu >> extra);
    for (int i = 0; i < extra; ++i) {
        if (offset >= text.size() || (byte(offset) & 0xC0) != 0x80) return kInvalid;
        value = (value << 6) | (byte(offset++) & 0x3Fu);
    }
    constexpr char32_t kSmallest[] = {0, 0x80, 0x800, 0x10000};
    const bool surrogate = value >= 0xD800 && value <= 0xDFFF;
    return value < kSmallest[extra] || value > 0x10FFFF || surrogate ? kInvalid : value;
}

}  // namespace kiln
