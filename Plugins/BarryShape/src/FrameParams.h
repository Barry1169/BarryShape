// FrameParams.h
// Every plain parameter the render needs, read ONCE per frame into one struct.
// Adding a new effect parameter = add a field here and one line in FrameParams.cpp.
#pragma once
#include "Host.h"
#include "Fill.h"

struct FrameParams {
    // Fill
    int    fillOn     = 1;              // Fill checkbox: off = no fill at all
    int    fillType   = kFillSolid;     // 0 None, 1 Solid, 2 Linear gradient
    int    bgMode     = 0;              // 0 Source, 1 Transparent
    double fillRGB[3]  = { 0.0, 1.0, 0.0 };
    double fill2RGB[3] = { 0.0, 0.0, 1.0 };
    double gradAngle  = 0.0;            // degrees
    double opacity    = 100.0;          // percent

    // Stroke
    int    strokeOn   = 0;              // Stroke checkbox: off = no stroke
    double strokeW    = 0.0;            // percent of frame height
    double strokeRGB[3] = { 1.0, 1.0, 1.0 };
    double strokeOpacity = 100.0;       // percent
    int    strokePos  = 0;              // maths numbers: 0 Center, 1 Inside, 2 Outside

    // Transform
    double feather    = 0.0;            // percent of frame height
    double offX       = 0.0;            // percent of frame width
    double offY       = 0.0;            // percent of frame height
    double scalePct   = 100.0;
    double widthPct   = 100.0;          // extra horizontal scale, percent (100 = unchanged)
    double heightPct  = 100.0;          // extra vertical scale, percent (100 = unchanged)
    double rotDeg     = 0.0;
    double cornerPct  = 0.0;            // percent of frame height
    double cornerSmooth = 0.0;          // percent: 0 = circular arcs, 100 = the smoothest corner

    // Old mask leftovers (hidden in the Inspector)
    int    viewMode   = 0;
    int    invertMask = 0;
};

FrameParams readFrameParams(OfxParamSetHandle paramSet, double time);
