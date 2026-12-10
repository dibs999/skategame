// Crisp hardware-accelerated TrueType font atlas (stb_truetype -> 512x512 GL_R8)
// with optical vertical centering, precomputed kerning, subtle drop shadow,
// authentic EA Skate 3 italic slant, and zero-crash bitmap fallback.
#pragma once

#include "glcore.h"
#include "math3d.h"
#include <cstddef>

class FontAtlas {
public:
    bool init(const char* ttfPath, float pixelHeight = 42.0f);
    void destroy();

    float measure(const char* text, float sizePx) const;
    float measureN(const char* text, size_t maxBytes, float sizePx) const;

    void draw(QuadBatch& qb, float x, float y, float sizePx, Vec4 color,
              const char* text, bool shadow = true, float italicSkew = 0.0f) const;

    // align: 0 = left, 1 = center, 2 = right
    void drawAligned(QuadBatch& qb, float x, float y, float sizePx, Vec4 color,
                     const char* text, int align, bool shadow = true, float italicSkew = 0.0f) const;

    bool valid() const { return ready_; }
    GLuint textureId() const { return tex_.id; }

private:
    struct Glyph {
        float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
        float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        float xAdvance = 0.0f;
        bool valid = false;
    };

    static constexpr int FIRST_CHAR   = 32;
    static constexpr int ASCII_COUNT  = 95;  // ASCII 32..126
    static constexpr int EXTRA_COUNT  = 8;   // ° · • — ← → ↑ ↓
    static constexpr int TOTAL_GLYPHS = ASCII_COUNT + EXTRA_COUNT;
    static constexpr int ATLAS_W      = 512;
    static constexpr int ATLAS_H      = 512;

    Texture tex_;
    Glyph glyphs_[TOTAL_GLYPHS] = {};
    float kern_[ASCII_COUNT][ASCII_COUNT] = {};
    float bakedHeight_ = 42.0f;
    float baselineRatio_ = 0.84f;
    bool ready_ = false;
    bool isFallback_ = false;

    int glyphIndexForCodepoint(uint32_t cp) const;
    bool bakeFromTTF(const unsigned char* ttfData, size_t ttfSize, float pixelHeight);
    void bakeFallbackBitmap();
};
