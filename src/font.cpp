// Crisp hardware-accelerated TrueType font atlas using stb_truetype into a 512x512 GL_R8 texture.
#include "font.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {

static constexpr int EXTRA_CODEPOINTS[8] = {
    0x00B0, // ° degree
    0x00B7, // · middle dot
    0x2022, // • bullet
    0x2014, // — em dash
    0x2190, // ← left arrow
    0x2192, // → right arrow
    0x2191, // ↑ up arrow
    0x2193  // ↓ down arrow
};

// Decode one UTF-8 codepoint from [p, end), advancing p.
inline uint32_t nextUtf8(const char*& p, const char* end) {
    unsigned char c0 = static_cast<unsigned char>(*p++);
    if (c0 < 0x80u) return c0;
    if ((c0 & 0xE0u) == 0xC0u && p < end) {
        unsigned char c1 = static_cast<unsigned char>(*p++);
        return ((uint32_t)(c0 & 0x1Fu) << 6) | (uint32_t)(c1 & 0x3Fu);
    }
    if ((c0 & 0xF0u) == 0xE0u && p + 1 < end) {
        unsigned char c1 = static_cast<unsigned char>(*p++);
        unsigned char c2 = static_cast<unsigned char>(*p++);
        return ((uint32_t)(c0 & 0x0Fu) << 12) | ((uint32_t)(c1 & 0x3Fu) << 6) | (uint32_t)(c2 & 0x3Fu);
    }
    if ((c0 & 0xF8u) == 0xF0u && p + 2 < end) {
        unsigned char c1 = static_cast<unsigned char>(*p++);
        unsigned char c2 = static_cast<unsigned char>(*p++);
        unsigned char c3 = static_cast<unsigned char>(*p++);
        return ((uint32_t)(c0 & 0x07u) << 18) | ((uint32_t)(c1 & 0x3Fu) << 12) |
               ((uint32_t)(c2 & 0x3Fu) << 6)  | (uint32_t)(c3 & 0x3Fu);
    }
    return '?';
}

bool readBinaryFile(const char* path, std::vector<unsigned char>& out) {
    if (!path || !path[0]) return false;
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        return false;
    }
    long sz = std::ftell(f);
    if (sz <= 64 || sz > 32 * 1024 * 1024) {
        std::fclose(f);
        return false;
    }
    std::rewind(f);
    out.resize((size_t)sz);
    size_t got = std::fread(out.data(), 1, (size_t)sz, f);
    std::fclose(f);
    return got == (size_t)sz;
}

// Compact 5x7 uppercase/ASCII bitmap fallback (used ONLY if every .ttf path fails to load)
const uint8_t* fallbackGlyph5x7(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    static const uint8_t BLANK[7] = {0,0,0,0,0,0,0};
    static const struct { char ch; uint8_t rows[7]; } kTable[] = {
        {'0', {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}},
        {'1', {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}},
        {'2', {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}},
        {'3', {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}},
        {'4', {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}},
        {'5', {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}},
        {'6', {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}},
        {'7', {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}},
        {'8', {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}},
        {'9', {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}},
        {'A', {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}},
        {'B', {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}},
        {'C', {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}},
        {'D', {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}},
        {'E', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}},
        {'F', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
        {'G', {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}},
        {'H', {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}},
        {'I', {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}},
        {'J', {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}},
        {'K', {0x11,0x12,0x14,0x18,0x14,0x12,0x11}},
        {'L', {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}},
        {'M', {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}},
        {'N', {0x11,0x19,0x15,0x13,0x11,0x11,0x11}},
        {'O', {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}},
        {'P', {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}},
        {'Q', {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}},
        {'R', {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
        {'S', {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}},
        {'T', {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}},
        {'U', {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}},
        {'V', {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}},
        {'W', {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}},
        {'X', {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
        {'Y', {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}},
        {'Z', {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}},
        {'.', {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}},
        {',', {0x00,0x00,0x00,0x00,0x04,0x04,0x08}},
        {':', {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}},
        {'-', {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}},
        {'+', {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}},
        {'/', {0x01,0x02,0x02,0x04,0x08,0x08,0x10}},
        {'%', {0x19,0x19,0x02,0x04,0x08,0x13,0x13}},
        {'!', {0x04,0x04,0x04,0x04,0x04,0x00,0x04}},
        {'?', {0x0E,0x11,0x01,0x06,0x04,0x00,0x04}},
        {'(', {0x02,0x04,0x08,0x08,0x08,0x04,0x02}},
        {')', {0x08,0x04,0x02,0x02,0x02,0x04,0x08}},
        {'[', {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}},
        {']', {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}},
        {'<', {0x02,0x04,0x08,0x10,0x08,0x04,0x02}},
        {'>', {0x08,0x04,0x02,0x01,0x02,0x04,0x08}},
        {'&', {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}},
        {'|', {0x04,0x04,0x04,0x04,0x04,0x04,0x04}},
        {'_', {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}},
        {'\'',{0x04,0x04,0x08,0x00,0x00,0x00,0x00}},
        {'#', {0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00}},
        {'*', {0x00,0x0A,0x04,0x1F,0x04,0x0A,0x00}}
    };
    for (const auto& e : kTable) {
        if (e.ch == c) return e.rows;
    }
    return BLANK;
}

} // namespace

int FontAtlas::glyphIndexForCodepoint(uint32_t cp) const {
    if (cp >= (uint32_t)FIRST_CHAR && cp < (uint32_t)(FIRST_CHAR + ASCII_COUNT)) {
        return (int)(cp - (uint32_t)FIRST_CHAR);
    }
    for (int i = 0; i < EXTRA_COUNT; ++i) {
        if ((uint32_t)EXTRA_CODEPOINTS[i] == cp) {
            int idx = ASCII_COUNT + i;
            if (glyphs_[idx].valid) return idx;
            // Clean ASCII fallbacks if glyph wasn't present in font
            switch (i) {
                case 0: return 'o' - FIRST_CHAR;
                case 1:
                case 2: return '.' - FIRST_CHAR;
                case 3: return '-' - FIRST_CHAR;
                case 4: return '<' - FIRST_CHAR;
                case 5: return '>' - FIRST_CHAR;
                case 6: return '^' - FIRST_CHAR;
                case 7: return 'v' - FIRST_CHAR;
                default: break;
            }
        }
    }
    // En-dash / minus / multiplication / curly quotes -> crisp ASCII equivalents
    if (cp == 0x2013u || cp == 0x2212u) return '-' - FIRST_CHAR;
    if (cp == 0x00D7u) return 'X' - FIRST_CHAR;
    if (cp == 0x2018u || cp == 0x2019u) return '\'' - FIRST_CHAR;
    if (cp == 0x201Cu || cp == 0x201Du) return '"' - FIRST_CHAR;
    // Map common German umlauts gracefully if ever rendered
    if (cp == 0x00C4u || cp == 0x00E4u) return (cp == 0x00C4u ? 'A' : 'a') - FIRST_CHAR;
    if (cp == 0x00D6u || cp == 0x00F6u) return (cp == 0x00D6u ? 'O' : 'o') - FIRST_CHAR;
    if (cp == 0x00DCu || cp == 0x00FCu) return (cp == 0x00DCu ? 'U' : 'u') - FIRST_CHAR;
    if (cp == 0x00DFu) return 's' - FIRST_CHAR;
    return '?' - FIRST_CHAR;
}

bool FontAtlas::bakeFromTTF(const unsigned char* ttfData, size_t ttfSize, float pixelHeight) {
    if (!ttfData || ttfSize < 64) return false;

    int fontOffset = stbtt_GetFontOffsetForIndex(ttfData, 0);
    if (fontOffset < 0) return false;

    stbtt_fontinfo info{};
    if (!stbtt_InitFont(&info, ttfData, fontOffset)) return false;

    bakedHeight_ = clampf(pixelHeight, 16.0f, 64.0f);
    std::vector<unsigned char> atlas((size_t)ATLAS_W * (size_t)ATLAS_H, 0u);
    stbtt_packedchar packedAscii[ASCII_COUNT];
    stbtt_packedchar packedExtra[EXTRA_COUNT];

    auto tryPack = [&](unsigned int overX, unsigned int overY, float hPx) -> bool {
        std::fill(atlas.begin(), atlas.end(), 0u);
        std::memset(packedAscii, 0, sizeof(packedAscii));
        std::memset(packedExtra, 0, sizeof(packedExtra));

        stbtt_pack_context pc{};
        if (!stbtt_PackBegin(&pc, atlas.data(), ATLAS_W, ATLAS_H, 0, 2, nullptr)) {
            return false;
        }
        stbtt_PackSetOversampling(&pc, overX, overY);

        stbtt_pack_range ranges[2]{};
        ranges[0].font_size = hPx;
        ranges[0].first_unicode_codepoint_in_range = FIRST_CHAR;
        ranges[0].array_of_unicode_codepoints = nullptr;
        ranges[0].num_chars = ASCII_COUNT;
        ranges[0].chardata_for_range = packedAscii;

        ranges[1].font_size = hPx;
        ranges[1].first_unicode_codepoint_in_range = 0;
        ranges[1].array_of_unicode_codepoints = const_cast<int*>(EXTRA_CODEPOINTS);
        ranges[1].num_chars = EXTRA_COUNT;
        ranges[1].chardata_for_range = packedExtra;

        int ok = stbtt_PackFontRanges(&pc, ttfData, 0, ranges, 2);
        stbtt_PackEnd(&pc);
        return ok != 0;
    };

    // Prefer 2x1 oversampling for razor-sharp condensed verticals, gracefully stepping down if needed
    bool packed = tryPack(2, 1, bakedHeight_);
    if (!packed) packed = tryPack(1, 1, bakedHeight_);
    if (!packed) {
        bakedHeight_ = 34.0f;
        packed = tryPack(1, 1, bakedHeight_);
    }
    if (!packed) return false;

    const float invW = 1.0f / (float)ATLAS_W;
    const float invH = 1.0f / (float)ATLAS_H;

    for (int i = 0; i < ASCII_COUNT; ++i) {
        const stbtt_packedchar& c = packedAscii[i];
        Glyph& g = glyphs_[i];
        g.u0 = c.x0 * invW;
        g.v0 = c.y0 * invH;
        g.u1 = c.x1 * invW;
        g.v1 = c.y1 * invH;
        g.x0 = c.xoff;
        g.y0 = c.yoff;
        g.x1 = c.xoff2;
        g.y1 = c.yoff2;
        g.xAdvance = c.xadvance;
        g.valid = (c.xadvance > 0.0f) || (c.x1 > c.x0);
    }

    for (int i = 0; i < EXTRA_COUNT; ++i) {
        const stbtt_packedchar& c = packedExtra[i];
        Glyph& g = glyphs_[ASCII_COUNT + i];
        int gid = stbtt_FindGlyphIndex(&info, EXTRA_CODEPOINTS[i]);
        g.u0 = c.x0 * invW;
        g.v0 = c.y0 * invH;
        g.u1 = c.x1 * invW;
        g.v1 = c.y1 * invH;
        g.x0 = c.xoff;
        g.y0 = c.yoff;
        g.x1 = c.xoff2;
        g.y1 = c.yoff2;
        g.xAdvance = c.xadvance;
        g.valid = (gid != 0) && (c.x1 > c.x0 && c.y1 > c.y0);
    }

    // Compute optical vertical centering ratio using capital 'H'
    float scale = stbtt_ScaleForPixelHeight(&info, bakedHeight_);
    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    float capH = (float)ascent * scale * 0.76f;
    const Glyph& gH = glyphs_['H' - FIRST_CHAR];
    if (gH.valid && (-gH.y0) > 4.0f) {
        capH = -gH.y0;
    }
    baselineRatio_ = clampf(0.5f * (1.0f + capH / bakedHeight_), 0.72f, 0.90f);

    // Precompute ASCII kerning pairs (zero runtime overhead in draw/measure)
    std::memset(kern_, 0, sizeof(kern_));
    for (int a = 0; a < ASCII_COUNT; ++a) {
        for (int b = 0; b < ASCII_COUNT; ++b) {
            int k = stbtt_GetCodepointKernAdvance(&info, FIRST_CHAR + a, FIRST_CHAR + b);
            kern_[a][b] = (float)k * scale;
        }
    }

    tex_ = Texture::createAlphaMask(ATLAS_W, ATLAS_H, atlas.data(), true);
    ready_ = (tex_.id != 0);
    isFallback_ = false;
    return ready_;
}

void FontAtlas::bakeFallbackBitmap() {
    bakedHeight_ = 36.0f;
    baselineRatio_ = 0.86f;
    for (auto& g : glyphs_) g = Glyph{};
    std::memset(kern_, 0, sizeof(kern_));

    std::vector<unsigned char> atlas((size_t)ATLAS_W * (size_t)ATLAS_H, 0u);
    const int cellW = 32;
    const int cellH = 36;
    const int cols = ATLAS_W / cellW; // 16
    const int pixScale = 4;           // 5*4 = 20px wide, 7*4 = 28px tall

    const float invW = 1.0f / (float)ATLAS_W;
    const float invH = 1.0f / (float)ATLAS_H;

    for (int i = 0; i < ASCII_COUNT; ++i) {
        int col = i % cols;
        int row = i / cols;
        int bx = col * cellW + 4;
        int by = row * cellH + 4;

        char ch = (char)(FIRST_CHAR + i);
        const uint8_t* rows = fallbackGlyph5x7(ch);
        for (int r = 0; r < 7; ++r) {
            uint8_t bits = rows[r];
            for (int c = 0; c < 5; ++c) {
                if ((bits >> (4 - c)) & 1u) {
                    for (int dy = 0; dy < pixScale; ++dy) {
                        for (int dx = 0; dx < pixScale; ++dx) {
                            int px = bx + c * pixScale + dx;
                            int py = by + r * pixScale + dy;
                            if (px >= 0 && px < ATLAS_W && py >= 0 && py < ATLAS_H) {
                                atlas[(size_t)py * (size_t)ATLAS_W + (size_t)px] = 255u;
                            }
                        }
                    }
                }
            }
        }

        Glyph& g = glyphs_[i];
        g.u0 = (bx - 1) * invW;
        g.v0 = (by - 1) * invH;
        g.u1 = (bx + 5 * pixScale + 1) * invW;
        g.v1 = (by + 7 * pixScale + 1) * invH;
        g.x0 = 0.0f;
        g.y0 = -28.0f;
        g.x1 = (float)(5 * pixScale + 2);
        g.y1 = 2.0f;
        g.xAdvance = (ch == ' ') ? 13.0f : 23.0f;
        g.valid = true;
    }

    tex_ = Texture::createAlphaMask(ATLAS_W, ATLAS_H, atlas.data(), true);
    ready_ = (tex_.id != 0);
    isFallback_ = true;
}

bool FontAtlas::init(const char* ttfPath, float pixelHeight) {
    destroy();

    const char* candidates[] = {
        ttfPath,
        "assets/fonts/ui_bold.ttf",
        "../assets/fonts/ui_bold.ttf",
        "/assets/fonts/ui_bold.ttf",
        "assets/fonts/RobotoCondensed-Bold.ttf",
        "../assets/fonts/RobotoCondensed-Bold.ttf",
        "/assets/fonts/RobotoCondensed-Bold.ttf",
        "assets/fonts/Roboto-Black.ttf",
        "../assets/fonts/Roboto-Black.ttf",
#ifdef _WIN32
        "C:/Windows/Fonts/arialbd.ttf",
        "C:/Windows/Fonts/segoeuib.ttf",
#endif
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
    };

    std::vector<unsigned char> data;
    for (const char* path : candidates) {
        if (!path || !path[0]) continue;
        if (readBinaryFile(path, data)) {
            if (bakeFromTTF(data.data(), data.size(), pixelHeight)) {
                return true;
            }
        }
    }

    // Never crash or render blank UI if fonts are absent
    bakeFallbackBitmap();
    return ready_;
}

void FontAtlas::destroy() {
    tex_.destroy();
    ready_ = false;
    isFallback_ = false;
}

float FontAtlas::measureN(const char* text, size_t maxBytes, float sizePx) const {
    if (!ready_ || !text || maxBytes == 0 || sizePx <= 0.1f) return 0.0f;
    const float scale = sizePx / bakedHeight_;
    const char* p = text;
    const char* end = text + maxBytes;
    float penX = 0.0f;
    int prevAscii = -1;

    while (p < end && *p != '\0') {
        uint32_t cp = nextUtf8(p, end);
        if (cp == '\n' || cp == '\r') break;
        int idx = glyphIndexForCodepoint(cp);
        if (prevAscii >= 0 && prevAscii < ASCII_COUNT && idx >= 0 && idx < ASCII_COUNT) {
            penX += kern_[prevAscii][idx] * scale;
        }
        penX += glyphs_[idx].xAdvance * scale;
        prevAscii = (idx < ASCII_COUNT) ? idx : -1;
    }
    return penX;
}

float FontAtlas::measure(const char* text, float sizePx) const {
    if (!text) return 0.0f;
    return measureN(text, std::strlen(text), sizePx);
}

void FontAtlas::draw(QuadBatch& qb, float x, float y, float sizePx, Vec4 color,
                     const char* text, bool shadow, float italicSkew) const {
    if (!ready_ || !text || !text[0] || sizePx <= 0.5f || color.w <= 0.004f) return;

    const size_t len = std::strlen(text);
    const char* end = text + len;
    const float scale = sizePx / bakedHeight_;
    const float baselineY = y + sizePx * baselineRatio_;

    qb.setTexture(tex_.id, true);

    auto emitPass = [&](float ox, float oy, const Vec4& col) {
        const char* p = text;
        float penX = x + ox;
        const float base = baselineY + oy;
        int prevAscii = -1;

        while (p < end && *p != '\0') {
            uint32_t cp = nextUtf8(p, end);
            if (cp == '\n' || cp == '\r') break;
            int idx = glyphIndexForCodepoint(cp);
            if (prevAscii >= 0 && prevAscii < ASCII_COUNT && idx >= 0 && idx < ASCII_COUNT) {
                penX += kern_[prevAscii][idx] * scale;
            }
            const Glyph& g = glyphs_[idx];
            if (g.valid && (g.u1 > g.u0) && (g.v1 > g.v0)) {
                float gx0 = penX + g.x0 * scale;
                float gy0 = base + g.y0 * scale;
                float gx1 = penX + g.x1 * scale;
                float gy1 = base + g.y1 * scale;

                if (std::fabs(italicSkew) < 1e-4f) {
                    qb.texturedRect(gx0, gy0, gx1 - gx0, gy1 - gy0,
                                    g.u0, g.v0, g.u1, g.v1, col);
                } else {
                    float skTop = italicSkew * (base - gy0);
                    float skBot = italicSkew * (base - gy1);
                    QuadVert2D v0{gx0 + skTop, gy0, col.x, col.y, col.z, col.w, g.u0, g.v0};
                    QuadVert2D v1{gx1 + skTop, gy0, col.x, col.y, col.z, col.w, g.u1, g.v0};
                    QuadVert2D v2{gx1 + skBot, gy1, col.x, col.y, col.z, col.w, g.u1, g.v1};
                    QuadVert2D v3{gx0 + skBot, gy1, col.x, col.y, col.z, col.w, g.u0, g.v1};
                    qb.verts.push_back(v0);
                    qb.verts.push_back(v1);
                    qb.verts.push_back(v2);
                    qb.verts.push_back(v0);
                    qb.verts.push_back(v2);
                    qb.verts.push_back(v3);
                }
            }
            penX += g.xAdvance * scale;
            prevAscii = (idx < ASCII_COUNT) ? idx : -1;
        }
    };

    if (shadow) {
        float off = std::max(1.1f, sizePx * 0.055f);
        emitPass(off, off * 1.15f, Vec4(0.01f, 0.015f, 0.025f, color.w * 0.72f));
    }
    emitPass(0.0f, 0.0f, color);
}

void FontAtlas::drawAligned(QuadBatch& qb, float x, float y, float sizePx, Vec4 color,
                            const char* text, int align, bool shadow, float italicSkew) const {
    if (!text || !text[0]) return;
    float drawX = x;
    if (align == 1) {
        drawX = x - measure(text, sizePx) * 0.5f;
    } else if (align == 2) {
        drawX = x - measure(text, sizePx);
    }
    draw(qb, drawX, y, sizePx, color, text, shadow, italicSkew);
}
