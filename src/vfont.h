// Crisp Skate 3 geometric vector stroke font for the HUD.
// All glyphs are defined on a 4x6 design grid (y=0 top, y=6 bottom) and rendered
// exclusively via QuadBatch::line(...) triangulated quads (WebGL2/GLES3 safe,
// zero glLineWidth or legacy GL_LINES VBOs).
#pragma once

#include "glcore.h"
#include "math3d.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

namespace vfont {

struct Stroke {
    float x1, y1, x2, y2;
};

struct Glyph {
    const Stroke* strokes;
    int count;
    float advance; // in grid units (includes inter-glyph spacing)
};

// Every stroke verified on a [0..4] x [0..6] grid (y increases downward).
inline const Glyph& getGlyph(char raw) {
    unsigned char uc = static_cast<unsigned char>(raw);
    char c = static_cast<char>(std::toupper(uc));

    // ---- Uppercase A-Z ----
    static constexpr Stroke sA[] = {
        {0.0f, 6.0f, 1.5f, 0.0f}, {1.5f, 0.0f, 2.5f, 0.0f},
        {2.5f, 0.0f, 4.0f, 6.0f}, {0.65f, 3.9f, 3.35f, 3.9f}
    };
    static constexpr Stroke sB[] = {
        {0.0f, 0.0f, 0.0f, 6.0f},
        {0.0f, 0.0f, 2.9f, 0.0f}, {2.9f, 0.0f, 3.8f, 0.8f},
        {3.8f, 0.8f, 3.8f, 2.0f}, {3.8f, 2.0f, 2.9f, 2.8f}, {2.9f, 2.8f, 0.0f, 2.8f},
        {2.9f, 2.8f, 4.0f, 3.6f}, {4.0f, 3.6f, 4.0f, 5.1f},
        {4.0f, 5.1f, 3.1f, 6.0f}, {3.1f, 6.0f, 0.0f, 6.0f}
    };
    static constexpr Stroke sC[] = {
        {4.0f, 1.1f, 3.0f, 0.0f}, {3.0f, 0.0f, 1.0f, 0.0f},
        {1.0f, 0.0f, 0.0f, 1.1f}, {0.0f, 1.1f, 0.0f, 4.9f},
        {0.0f, 4.9f, 1.0f, 6.0f}, {1.0f, 6.0f, 3.0f, 6.0f},
        {3.0f, 6.0f, 4.0f, 4.9f}
    };
    static constexpr Stroke sD[] = {
        {0.0f, 0.0f, 0.0f, 6.0f}, {0.0f, 0.0f, 2.8f, 0.0f},
        {2.8f, 0.0f, 4.0f, 1.2f}, {4.0f, 1.2f, 4.0f, 4.8f},
        {4.0f, 4.8f, 2.8f, 6.0f}, {2.8f, 6.0f, 0.0f, 6.0f}
    };
    static constexpr Stroke sE[] = {
        {3.8f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 6.0f},
        {0.0f, 6.0f, 3.8f, 6.0f}, {0.0f, 2.9f, 3.2f, 2.9f}
    };
    static constexpr Stroke sF[] = {
        {3.8f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 6.0f},
        {0.0f, 2.9f, 3.1f, 2.9f}
    };
    static constexpr Stroke sG[] = {
        {4.0f, 1.1f, 3.0f, 0.0f}, {3.0f, 0.0f, 1.0f, 0.0f},
        {1.0f, 0.0f, 0.0f, 1.1f}, {0.0f, 1.1f, 0.0f, 4.9f},
        {0.0f, 4.9f, 1.0f, 6.0f}, {1.0f, 6.0f, 3.1f, 6.0f},
        {3.1f, 6.0f, 4.0f, 5.0f}, {4.0f, 5.0f, 4.0f, 3.3f},
        {4.0f, 3.3f, 2.1f, 3.3f}
    };
    static constexpr Stroke sH[] = {
        {0.0f, 0.0f, 0.0f, 6.0f}, {4.0f, 0.0f, 4.0f, 6.0f},
        {0.0f, 2.9f, 4.0f, 2.9f}
    };
    static constexpr Stroke sI[] = {
        {0.2f, 0.0f, 2.2f, 0.0f}, {1.2f, 0.0f, 1.2f, 6.0f},
        {0.2f, 6.0f, 2.2f, 6.0f}
    };
    static constexpr Stroke sJ[] = {
        {3.8f, 0.0f, 3.8f, 4.8f}, {3.8f, 4.8f, 2.8f, 6.0f},
        {2.8f, 6.0f, 1.0f, 6.0f}, {1.0f, 6.0f, 0.0f, 4.9f},
        {0.0f, 4.9f, 0.0f, 4.1f}
    };
    static constexpr Stroke sK[] = {
        {0.0f, 0.0f, 0.0f, 6.0f}, {4.0f, 0.0f, 0.2f, 3.3f},
        {1.4f, 2.3f, 4.0f, 6.0f}
    };
    static constexpr Stroke sL[] = {
        {0.0f, 0.0f, 0.0f, 6.0f}, {0.0f, 6.0f, 3.8f, 6.0f}
    };
    static constexpr Stroke sM[] = {
        {0.0f, 6.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.3f, 3.5f},
        {2.3f, 3.5f, 4.6f, 0.0f}, {4.6f, 0.0f, 4.6f, 6.0f}
    };
    static constexpr Stroke sN[] = {
        {0.0f, 6.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 4.0f, 6.0f},
        {4.0f, 6.0f, 4.0f, 0.0f}
    };
    static constexpr Stroke sO[] = {
        {1.0f, 0.0f, 3.0f, 0.0f}, {3.0f, 0.0f, 4.0f, 1.0f},
        {4.0f, 1.0f, 4.0f, 5.0f}, {4.0f, 5.0f, 3.0f, 6.0f},
        {3.0f, 6.0f, 1.0f, 6.0f}, {1.0f, 6.0f, 0.0f, 5.0f},
        {0.0f, 5.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 0.0f}
    };
    static constexpr Stroke sP[] = {
        {0.0f, 6.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 3.0f, 0.0f},
        {3.0f, 0.0f, 4.0f, 0.9f}, {4.0f, 0.9f, 4.0f, 2.3f},
        {4.0f, 2.3f, 3.0f, 3.2f}, {3.0f, 3.2f, 0.0f, 3.2f}
    };
    static constexpr Stroke sQ[] = {
        {1.0f, 0.0f, 3.0f, 0.0f}, {3.0f, 0.0f, 4.0f, 1.0f},
        {4.0f, 1.0f, 4.0f, 5.0f}, {4.0f, 5.0f, 3.0f, 6.0f},
        {3.0f, 6.0f, 1.0f, 6.0f}, {1.0f, 6.0f, 0.0f, 5.0f},
        {0.0f, 5.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 0.0f},
        {2.5f, 4.3f, 4.1f, 6.1f}
    };
    static constexpr Stroke sR[] = {
        {0.0f, 6.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 3.0f, 0.0f},
        {3.0f, 0.0f, 4.0f, 0.9f}, {4.0f, 0.9f, 4.0f, 2.3f},
        {4.0f, 2.3f, 3.0f, 3.2f}, {3.0f, 3.2f, 0.0f, 3.2f},
        {2.3f, 3.2f, 4.0f, 6.0f}
    };
    static constexpr Stroke sS[] = {
        {4.0f, 0.9f, 3.1f, 0.0f}, {3.1f, 0.0f, 0.9f, 0.0f},
        {0.9f, 0.0f, 0.0f, 0.9f}, {0.0f, 0.9f, 0.0f, 2.1f},
        {0.0f, 2.1f, 0.9f, 2.9f}, {0.9f, 2.9f, 3.1f, 3.1f},
        {3.1f, 3.1f, 4.0f, 3.9f}, {4.0f, 3.9f, 4.0f, 5.1f},
        {4.0f, 5.1f, 3.1f, 6.0f}, {3.1f, 6.0f, 0.9f, 6.0f},
        {0.9f, 6.0f, 0.0f, 5.1f}
    };
    static constexpr Stroke sT[] = {
        {0.0f, 0.0f, 4.0f, 0.0f}, {2.0f, 0.0f, 2.0f, 6.0f}
    };
    static constexpr Stroke sU[] = {
        {0.0f, 0.0f, 0.0f, 5.0f}, {0.0f, 5.0f, 1.0f, 6.0f},
        {1.0f, 6.0f, 3.0f, 6.0f}, {3.0f, 6.0f, 4.0f, 5.0f},
        {4.0f, 5.0f, 4.0f, 0.0f}
    };
    static constexpr Stroke sV[] = {
        {0.0f, 0.0f, 2.0f, 6.0f}, {2.0f, 6.0f, 4.0f, 0.0f}
    };
    static constexpr Stroke sW[] = {
        {0.0f, 0.0f, 1.0f, 6.0f}, {1.0f, 6.0f, 2.4f, 2.3f},
        {2.4f, 2.3f, 3.8f, 6.0f}, {3.8f, 6.0f, 4.8f, 0.0f}
    };
    static constexpr Stroke sX[] = {
        {0.0f, 0.0f, 4.0f, 6.0f}, {4.0f, 0.0f, 0.0f, 6.0f}
    };
    static constexpr Stroke sY[] = {
        {0.0f, 0.0f, 2.0f, 3.0f}, {4.0f, 0.0f, 2.0f, 3.0f},
        {2.0f, 3.0f, 2.0f, 6.0f}
    };
    static constexpr Stroke sZ[] = {
        {0.0f, 0.0f, 4.0f, 0.0f}, {4.0f, 0.0f, 0.0f, 6.0f},
        {0.0f, 6.0f, 4.0f, 6.0f}
    };

    // ---- Digits 0-9 (tabular 5.0 advance so live counters never jitter) ----
    static constexpr Stroke s0[] = {
        {1.0f, 0.0f, 3.0f, 0.0f}, {3.0f, 0.0f, 4.0f, 1.0f},
        {4.0f, 1.0f, 4.0f, 5.0f}, {4.0f, 5.0f, 3.0f, 6.0f},
        {3.0f, 6.0f, 1.0f, 6.0f}, {1.0f, 6.0f, 0.0f, 5.0f},
        {0.0f, 5.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 0.0f},
        {0.9f, 4.6f, 3.1f, 1.4f}
    };
    static constexpr Stroke s1[] = {
        {1.0f, 1.2f, 2.3f, 0.0f}, {2.3f, 0.0f, 2.3f, 6.0f},
        {0.8f, 6.0f, 3.7f, 6.0f}
    };
    static constexpr Stroke s2[] = {
        {0.0f, 1.1f, 1.0f, 0.0f}, {1.0f, 0.0f, 3.0f, 0.0f},
        {3.0f, 0.0f, 4.0f, 1.0f}, {4.0f, 1.0f, 4.0f, 2.2f},
        {4.0f, 2.2f, 0.0f, 5.7f}, {0.0f, 5.7f, 0.0f, 6.0f},
        {0.0f, 6.0f, 4.0f, 6.0f}
    };
    static constexpr Stroke s3[] = {
        {0.0f, 0.9f, 0.9f, 0.0f}, {0.9f, 0.0f, 3.1f, 0.0f},
        {3.1f, 0.0f, 4.0f, 0.9f}, {4.0f, 0.9f, 4.0f, 2.0f},
        {4.0f, 2.0f, 3.0f, 2.9f}, {1.3f, 2.9f, 3.0f, 2.9f},
        {3.0f, 2.9f, 4.0f, 3.8f}, {4.0f, 3.8f, 4.0f, 5.1f},
        {4.0f, 5.1f, 3.1f, 6.0f}, {3.1f, 6.0f, 0.9f, 6.0f},
        {0.9f, 6.0f, 0.0f, 5.1f}
    };
    static constexpr Stroke s4[] = {
        {3.1f, 6.0f, 3.1f, 0.0f}, {3.1f, 0.0f, 0.0f, 4.0f},
        {0.0f, 4.0f, 4.0f, 4.0f}
    };
    static constexpr Stroke s5[] = {
        {3.9f, 0.0f, 0.2f, 0.0f}, {0.2f, 0.0f, 0.2f, 2.6f},
        {0.2f, 2.6f, 3.0f, 2.6f}, {3.0f, 2.6f, 4.0f, 3.5f},
        {4.0f, 3.5f, 4.0f, 5.1f}, {4.0f, 5.1f, 3.0f, 6.0f},
        {3.0f, 6.0f, 0.9f, 6.0f}, {0.9f, 6.0f, 0.0f, 5.1f}
    };
    static constexpr Stroke s6[] = {
        {3.7f, 0.7f, 2.9f, 0.0f}, {2.9f, 0.0f, 1.1f, 0.0f},
        {1.1f, 0.0f, 0.0f, 1.1f}, {0.0f, 1.1f, 0.0f, 5.0f},
        {0.0f, 5.0f, 1.0f, 6.0f}, {1.0f, 6.0f, 3.0f, 6.0f},
        {3.0f, 6.0f, 4.0f, 5.0f}, {4.0f, 5.0f, 4.0f, 3.6f},
        {4.0f, 3.6f, 3.0f, 2.7f}, {3.0f, 2.7f, 0.0f, 2.7f}
    };
    static constexpr Stroke s7[] = {
        {0.0f, 0.0f, 4.0f, 0.0f}, {4.0f, 0.0f, 1.4f, 6.0f}
    };
    static constexpr Stroke s8[] = {
        {0.9f, 0.0f, 3.1f, 0.0f}, {3.1f, 0.0f, 4.0f, 0.9f},
        {4.0f, 0.9f, 4.0f, 2.0f}, {4.0f, 2.0f, 3.1f, 2.9f},
        {3.1f, 2.9f, 0.9f, 2.9f}, {0.9f, 2.9f, 0.0f, 2.0f},
        {0.0f, 2.0f, 0.0f, 0.9f}, {0.0f, 0.9f, 0.9f, 0.0f},
        {3.1f, 2.9f, 4.0f, 3.8f}, {4.0f, 3.8f, 4.0f, 5.1f},
        {4.0f, 5.1f, 3.1f, 6.0f}, {3.1f, 6.0f, 0.9f, 6.0f},
        {0.9f, 6.0f, 0.0f, 5.1f}, {0.0f, 5.1f, 0.0f, 3.8f},
        {0.0f, 3.8f, 0.9f, 2.9f}
    };
    static constexpr Stroke s9[] = {
        {0.3f, 5.3f, 1.1f, 6.0f}, {1.1f, 6.0f, 2.9f, 6.0f},
        {2.9f, 6.0f, 4.0f, 4.9f}, {4.0f, 4.9f, 4.0f, 1.0f},
        {4.0f, 1.0f, 3.0f, 0.0f}, {3.0f, 0.0f, 1.0f, 0.0f},
        {1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 2.4f},
        {0.0f, 2.4f, 1.0f, 3.3f}, {1.0f, 3.3f, 4.0f, 3.3f}
    };

    // ---- Punctuation & Symbols ----
    static constexpr Stroke sPlus[]  = {
        {1.8f, 1.3f, 1.8f, 4.7f}, {0.1f, 3.0f, 3.5f, 3.0f}
    };
    static constexpr Stroke sMinus[] = {
        {0.3f, 3.0f, 3.1f, 3.0f}
    };
    static constexpr Stroke sSlash[] = {
        {0.2f, 6.0f, 3.4f, 0.0f}
    };
    static constexpr Stroke sBSlash[] = {
        {0.2f, 0.0f, 3.4f, 6.0f}
    };
    static constexpr Stroke sColon[] = {
        {0.8f, 1.7f, 0.8f, 2.3f}, {0.8f, 4.3f, 0.8f, 4.9f}
    };
    static constexpr Stroke sSemi[] = {
        {0.8f, 1.7f, 0.8f, 2.3f}, {0.8f, 4.3f, 0.8f, 4.9f},
        {0.8f, 4.9f, 0.2f, 5.9f}
    };
    static constexpr Stroke sDot[] = {
        {0.8f, 5.3f, 0.8f, 6.0f}
    };
    static constexpr Stroke sComma[] = {
        {0.9f, 5.1f, 0.9f, 5.8f}, {0.9f, 5.8f, 0.2f, 6.6f}
    };
    static constexpr Stroke sExcl[] = {
        {0.8f, 0.0f, 0.8f, 4.0f}, {0.8f, 5.3f, 0.8f, 6.0f}
    };
    static constexpr Stroke sQuest[] = {
        {0.2f, 1.1f, 1.0f, 0.0f}, {1.0f, 0.0f, 3.0f, 0.0f},
        {3.0f, 0.0f, 3.8f, 0.9f}, {3.8f, 0.9f, 3.8f, 2.0f},
        {3.8f, 2.0f, 2.0f, 3.1f}, {2.0f, 3.1f, 2.0f, 4.1f},
        {2.0f, 5.3f, 2.0f, 6.0f}
    };
    static constexpr Stroke sLParen[] = {
        {2.2f, 0.0f, 0.8f, 1.3f}, {0.8f, 1.3f, 0.8f, 4.7f},
        {0.8f, 4.7f, 2.2f, 6.0f}
    };
    static constexpr Stroke sRParen[] = {
        {0.4f, 0.0f, 1.8f, 1.3f}, {1.8f, 1.3f, 1.8f, 4.7f},
        {1.8f, 4.7f, 0.4f, 6.0f}
    };
    static constexpr Stroke sLBrack[] = {
        {2.2f, 0.0f, 0.6f, 0.0f}, {0.6f, 0.0f, 0.6f, 6.0f},
        {0.6f, 6.0f, 2.2f, 6.0f}
    };
    static constexpr Stroke sRBrack[] = {
        {0.4f, 0.0f, 2.0f, 0.0f}, {2.0f, 0.0f, 2.0f, 6.0f},
        {2.0f, 6.0f, 0.4f, 6.0f}
    };
    static constexpr Stroke sLt[] = {
        {3.2f, 0.8f, 0.4f, 3.0f}, {0.4f, 3.0f, 3.2f, 5.2f}
    };
    static constexpr Stroke sGt[] = {
        {0.4f, 0.8f, 3.2f, 3.0f}, {3.2f, 3.0f, 0.4f, 5.2f}
    };
    static constexpr Stroke sPct[] = {
        {0.4f, 5.8f, 4.0f, 0.2f},
        {0.2f, 0.2f, 1.5f, 0.2f}, {1.5f, 0.2f, 1.5f, 1.6f},
        {1.5f, 1.6f, 0.2f, 1.6f}, {0.2f, 1.6f, 0.2f, 0.2f},
        {2.9f, 4.4f, 4.2f, 4.4f}, {4.2f, 4.4f, 4.2f, 5.8f},
        {4.2f, 5.8f, 2.9f, 5.8f}, {2.9f, 5.8f, 2.9f, 4.4f}
    };
    static constexpr Stroke sStar[] = {
        {1.8f, 0.7f, 1.8f, 4.3f},
        {0.2f, 1.6f, 3.4f, 3.4f},
        {0.2f, 3.4f, 3.4f, 1.6f}
    };
    static constexpr Stroke sEq[] = {
        {0.3f, 2.0f, 3.3f, 2.0f}, {0.3f, 4.0f, 3.3f, 4.0f}
    };
    static constexpr Stroke sPipe[] = {
        {0.8f, 0.0f, 0.8f, 6.0f}
    };
    static constexpr Stroke sHash[] = {
        {1.3f, 0.4f, 0.9f, 5.6f}, {3.3f, 0.4f, 2.9f, 5.6f},
        {0.1f, 2.0f, 4.1f, 2.0f}, {0.0f, 4.0f, 4.0f, 4.0f}
    };
    static constexpr Stroke sUnder[] = {
        {0.0f, 6.0f, 3.8f, 6.0f}
    };
    static constexpr Stroke sQuote[] = {
        {0.7f, 0.0f, 0.7f, 1.7f}
    };
    static constexpr Stroke sDQuote[] = {
        {0.5f, 0.0f, 0.5f, 1.7f}, {1.9f, 0.0f, 1.9f, 1.7f}
    };
    static constexpr Stroke sAmp[] = {
        {3.8f, 6.0f, 0.6f, 2.1f}, {0.6f, 2.1f, 0.6f, 0.9f},
        {0.6f, 0.9f, 1.4f, 0.0f}, {1.4f, 0.0f, 2.4f, 0.0f},
        {2.4f, 0.0f, 3.0f, 0.8f}, {3.0f, 0.8f, 3.0f, 1.6f},
        {3.0f, 1.6f, 0.2f, 3.7f}, {0.2f, 3.7f, 0.2f, 5.0f},
        {0.2f, 5.0f, 1.2f, 6.0f}, {1.2f, 6.0f, 2.5f, 6.0f},
        {2.5f, 6.0f, 4.0f, 3.5f}
    };

#define VF_G(arr, adv) static const Glyph g{arr, (int)(sizeof(arr)/sizeof(arr[0])), adv}; return g
    switch (c) {
        case 'A': { VF_G(sA, 5.0f); }
        case 'B': { VF_G(sB, 5.0f); }
        case 'C': { VF_G(sC, 5.0f); }
        case 'D': { VF_G(sD, 5.0f); }
        case 'E': { VF_G(sE, 4.8f); }
        case 'F': { VF_G(sF, 4.6f); }
        case 'G': { VF_G(sG, 5.0f); }
        case 'H': { VF_G(sH, 5.0f); }
        case 'I': { VF_G(sI, 3.3f); }
        case 'J': { VF_G(sJ, 4.8f); }
        case 'K': { VF_G(sK, 5.0f); }
        case 'L': { VF_G(sL, 4.6f); }
        case 'M': { VF_G(sM, 5.6f); }
        case 'N': { VF_G(sN, 5.0f); }
        case 'O': { VF_G(sO, 5.0f); }
        case 'P': { VF_G(sP, 5.0f); }
        case 'Q': { VF_G(sQ, 5.0f); }
        case 'R': { VF_G(sR, 5.0f); }
        case 'S': { VF_G(sS, 5.0f); }
        case 'T': { VF_G(sT, 5.0f); }
        case 'U': { VF_G(sU, 5.0f); }
        case 'V': { VF_G(sV, 5.0f); }
        case 'W': { VF_G(sW, 5.8f); }
        case 'X': { VF_G(sX, 5.0f); }
        case 'Y': { VF_G(sY, 5.0f); }
        case 'Z': { VF_G(sZ, 5.0f); }
        case '0': { VF_G(s0, 5.0f); }
        case '1': { VF_G(s1, 5.0f); }
        case '2': { VF_G(s2, 5.0f); }
        case '3': { VF_G(s3, 5.0f); }
        case '4': { VF_G(s4, 5.0f); }
        case '5': { VF_G(s5, 5.0f); }
        case '6': { VF_G(s6, 5.0f); }
        case '7': { VF_G(s7, 5.0f); }
        case '8': { VF_G(s8, 5.0f); }
        case '9': { VF_G(s9, 5.0f); }
        case '+': { VF_G(sPlus, 4.6f); }
        case '-': { VF_G(sMinus, 4.2f); }
        case '/': { VF_G(sSlash, 4.4f); }
        case '\\':{ VF_G(sBSlash, 4.4f); }
        case ':': { VF_G(sColon, 2.4f); }
        case ';': { VF_G(sSemi, 2.4f); }
        case '.': { VF_G(sDot, 2.4f); }
        case ',': { VF_G(sComma, 2.4f); }
        case '!': { VF_G(sExcl, 2.4f); }
        case '?': { VF_G(sQuest, 4.8f); }
        case '(': { VF_G(sLParen, 3.2f); }
        case ')': { VF_G(sRParen, 3.2f); }
        case '[': { VF_G(sLBrack, 3.2f); }
        case ']': { VF_G(sRBrack, 3.2f); }
        case '<': { VF_G(sLt, 4.2f); }
        case '>': { VF_G(sGt, 4.2f); }
        case '%': { VF_G(sPct, 5.2f); }
        case '*': { VF_G(sStar, 4.6f); }
        case '=': { VF_G(sEq, 4.4f); }
        case '|': { VF_G(sPipe, 2.4f); }
        case '#': { VF_G(sHash, 5.1f); }
        case '_': { VF_G(sUnder, 4.6f); }
        case '\'':{ VF_G(sQuote, 2.0f); }
        case '"': { VF_G(sDQuote, 3.2f); }
        case '&': { VF_G(sAmp, 5.0f); }
        case ' ': {
            static const Glyph g{nullptr, 0, 3.0f};
            return g;
        }
        default: {
            static const Glyph g{nullptr, 0, 3.4f};
            return g;
        }
    }
#undef VF_G
}

inline float measureTextWidth(const char* text, float scale) {
    if (!text || !*text) return 0.0f;
    float w = 0.0f;
    bool any = false;
    for (const char* p = text; *p; ++p) {
        w += getGlyph(*p).advance;
        any = true;
    }
    if (any) w = std::max(0.0f, w - 0.9f); // strip trailing inter-glyph padding
    return w * scale;
}

inline float measureTextWidth(const std::string& text, float scale) {
    return measureTextWidth(text.c_str(), scale);
}

inline float measureTextHeight(float scale) {
    return 6.0f * scale;
}

inline void drawText(QuadBatch& qb, float x, float y, float scale,
                     const Vec4& color, const char* text,
                     float thickness = 0.0f, bool shadow = true) {
    if (!text || !*text || color.w <= 0.001f) return;
    float t = (thickness > 0.0f) ? thickness : std::max(1.35f, scale * 0.62f);

    if (shadow) {
        float off = std::max(1.0f, t * 0.72f);
        Vec4 scol(0.02f, 0.03f, 0.05f, color.w * 0.68f);
        float st = t * 1.12f;
        float cx = x + off;
        float cy = y + off;
        for (const char* p = text; *p; ++p) {
            const Glyph& g = getGlyph(*p);
            for (int i = 0; i < g.count; ++i) {
                const Stroke& s = g.strokes[i];
                qb.line({cx + s.x1 * scale, cy + s.y1 * scale},
                        {cx + s.x2 * scale, cy + s.y2 * scale}, st, scol);
            }
            cx += g.advance * scale;
        }
    }

    float cx = x;
    for (const char* p = text; *p; ++p) {
        const Glyph& g = getGlyph(*p);
        for (int i = 0; i < g.count; ++i) {
            const Stroke& s = g.strokes[i];
            qb.line({cx + s.x1 * scale, y + s.y1 * scale},
                    {cx + s.x2 * scale, y + s.y2 * scale}, t, color);
        }
        cx += g.advance * scale;
    }
}

inline void drawText(QuadBatch& qb, float x, float y, float scale,
                     const Vec4& color, const std::string& text,
                     float thickness = 0.0f, bool shadow = true) {
    drawText(qb, x, y, scale, color, text.c_str(), thickness, shadow);
}

inline void drawText(QuadBatch& qb, float x, float y, float scale,
                     const Vec3& color, const char* text,
                     float thickness = 0.0f, bool shadow = true) {
    drawText(qb, x, y, scale, Vec4(color, 1.0f), text, thickness, shadow);
}

inline void drawText(QuadBatch& qb, float x, float y, float scale,
                     const Vec3& color, const std::string& text,
                     float thickness = 0.0f, bool shadow = true) {
    drawText(qb, x, y, scale, Vec4(color, 1.0f), text.c_str(), thickness, shadow);
}

} // namespace vfont

// Convenience top-level aliases matching the public vfont API
using vfont::drawText;
using vfont::measureTextWidth;
using vfont::measureTextHeight;

struct VFont {
    float textWidth(const std::string& s, float scale) const {
        return vfont::measureTextWidth(s, scale);
    }
    void draw(QuadBatch& qb, const std::string& s, float x, float y, float scale,
              const Vec3& col, float alpha = 1.0f, float thickness = 0.0f, bool shadow = true) const {
        vfont::drawText(qb, x, y, scale, Vec4(col, alpha), s, thickness, shadow);
    }
    void drawBold(QuadBatch& qb, const std::string& s, float x, float y, float scale,
                  const Vec3& col, float alpha = 1.0f, bool shadow = true) const {
        vfont::drawText(qb, x, y, scale, Vec4(col, alpha), s, std::max(1.8f, scale * 0.82f), shadow);
    }
};
