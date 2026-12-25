// Fill.h       
// Pure maths for filling a shape. No OpenFX types, so a standalone test program can include it.
#pragma once
#include <algorithm>

enum FillType { kFillNone = 0, kFillSolid = 1, kFillLinear = 2, kFillRadial = 3, kFillAngular = 4, kFillDiamond = 5 };

// src     = the picture pixel, premultiplied RGBA (4 floats)
// showSource = true: draw the shape over the picture. false: the shape alone on transparent.
// coverage = how much of this pixel the shape covers, 0..1 (soft edge comes from Feather)
// opacity  = 0..1
// fillRGB  = the fill colour, straight (not premultiplied), 3 floats
// out      = premultiplied RGBA result. out may be the same array as src.
static inline void compositeFill(const float *src, bool showSource, int fillType,
                                 float coverage, float opacity, const float *fillRGB, float *out)
{
    float cov = std::max(0.0f, std::min(1.0f, coverage));
    float opa = std::max(0.0f, std::min(1.0f, opacity));
    float alpha = (fillType == kFillNone) ? 0.0f : cov * opa;

    float bg[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (showSource) {
        bg[0] = src[0]; bg[1] = src[1]; bg[2] = src[2]; bg[3] = src[3];
    }

    float inv = 1.0f - alpha;
    out[0] = fillRGB[0] * alpha + bg[0] * inv;
    out[1] = fillRGB[1] * alpha + bg[1] * inv;
    out[2] = fillRGB[2] * alpha + bg[2] * inv;
    out[3] = alpha + bg[3] * inv;
}