// FrameParams.cpp - every plain parameter, read once per frame into a
// FrameParams struct. All reading goes through Layer 2 (ParamValues bound
// at `t`); the struct fields' initializers are the fallbacks when a
// parameter cannot be read. Adding a new effect parameter = add a field
// in FrameParams.h and one read line below.
#include "FrameParams.h"
#include "ParamDefs.h"
#include "ParamValues.h"

FrameParams readFrameParams(OfxParamSetHandle ps, double t)
{
    FrameParams p;
    const ParamValues vals(ps, t);

    vals.readInt(pname::kFillOn, p.fillOn);
    vals.readInt(pname::kFillType, p.fillType);
    int bgT = 0;                         // "Transparent background" checkbox
    vals.readInt(pname::kBgTransparent, bgT);
    p.bgMode = bgT ? 1 : 0;
    vals.readRGB(pname::kFillColor, p.fillRGB);
    vals.readRGB(pname::kFillColor2, p.fill2RGB);
    vals.readDouble(pname::kGradAngle, p.gradAngle);
    vals.readDouble(pname::kShapeOpacity, p.opacity);

    vals.readInt(pname::kStrokeOn, p.strokeOn);
    vals.readDouble(pname::kStrokeWidth, p.strokeW);
    vals.readRGB(pname::kStrokeColor, p.strokeRGB);
    vals.readDouble(pname::kStrokeOpacity, p.strokeOpacity);
    // strokeAlign order is Inside, Center, Outside. The stroke maths uses 0 Center, 1 Inside, 2 Outside.
    int align = 1;
    vals.readInt(pname::kStrokeAlign, align);
    p.strokePos = (align == 0) ? 1 : (align == 1) ? 0 : 2;

    vals.readDouble(pname::kFeather, p.feather);
    vals.readDouble(pname::kOffsetX, p.offX);
    vals.readDouble(pname::kOffsetY, p.offY);
    vals.readDouble(pname::kShapeScale, p.scalePct);
    vals.readDouble(pname::kShapeWidth, p.widthPct);
    vals.readDouble(pname::kShapeHeight, p.heightPct);
    vals.readDouble(pname::kShapeRotation, p.rotDeg);
    vals.readDouble(pname::kCornerRadius, p.cornerPct);
    vals.readDouble(pname::kCornerSmoothing, p.cornerSmooth);

    vals.readInt(pname::kViewMode, p.viewMode);
    vals.readInt(pname::kInvertMask, p.invertMask);
    // The checkboxes switch whole features off.
    if (!p.fillOn)   p.fillType = kFillNone;
    if (!p.strokeOn) p.strokeW = 0.0;
    return p;
}
