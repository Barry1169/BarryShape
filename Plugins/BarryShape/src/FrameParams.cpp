// FrameParams.cpp
#include "FrameParams.h"
#include "ParamDefs.h"

namespace {

// Read one parameter at the given time. If the parameter is missing, the value is left as it was.
void getDouble(OfxParamSetHandle ps, const char *name, double t, double &v)
{
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(ps, name, &h, nullptr) == kOfxStatOK && h)
        gParamHost->paramGetValueAtTime(h, t, &v);
}

void getInt(OfxParamSetHandle ps, const char *name, double t, int &v)
{
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(ps, name, &h, nullptr) == kOfxStatOK && h)
        gParamHost->paramGetValueAtTime(h, t, &v);
}

void getRGB(OfxParamSetHandle ps, const char *name, double t, double *v)
{
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(ps, name, &h, nullptr) == kOfxStatOK && h)
        gParamHost->paramGetValueAtTime(h, t, &v[0], &v[1], &v[2]);
}

} // namespace

FrameParams readFrameParams(OfxParamSetHandle ps, double t)
{
    FrameParams p;

    getInt   (ps, pname::kFillOn,       t, p.fillOn);
    getInt   (ps, pname::kFillType,     t, p.fillType);
    int bgT = 0;                         // "Transparent background" checkbox
    getInt   (ps, pname::kBgTransparent, t, bgT);
    p.bgMode = bgT ? 1 : 0;
    getRGB   (ps, pname::kFillColor,    t, p.fillRGB);
    getRGB   (ps, pname::kFillColor2,   t, p.fill2RGB);
    getDouble(ps, pname::kGradAngle,    t, p.gradAngle);
    getDouble(ps, pname::kShapeOpacity, t, p.opacity);

    getInt   (ps, pname::kStrokeOn,     t, p.strokeOn);
    getDouble(ps, pname::kStrokeWidth,  t, p.strokeW);
    getRGB   (ps, pname::kStrokeColor,  t, p.strokeRGB);
    getDouble(ps, pname::kStrokeOpacity, t, p.strokeOpacity);
    // strokeAlign order is Inside, Center, Outside. The stroke maths uses 0 Center, 1 Inside, 2 Outside.
    int align = 1;
    getInt(ps, pname::kStrokeAlign, t, align);
    p.strokePos = (align == 0) ? 1 : (align == 1) ? 0 : 2;

    getDouble(ps, pname::kFeather,       t, p.feather);
    getDouble(ps, pname::kOffsetX,       t, p.offX);
    getDouble(ps, pname::kOffsetY,       t, p.offY);
    getDouble(ps, pname::kShapeScale,    t, p.scalePct);
    getDouble(ps, pname::kShapeWidth,    t, p.widthPct);
    getDouble(ps, pname::kShapeHeight,   t, p.heightPct);
    getDouble(ps, pname::kShapeRotation, t, p.rotDeg);
    getDouble(ps, pname::kCornerRadius,  t, p.cornerPct);
    getDouble(ps, pname::kCornerSmoothing, t, p.cornerSmooth);

    getInt(ps, pname::kViewMode,   t, p.viewMode);
    getInt(ps, pname::kInvertMask, t, p.invertMask);
    // The checkboxes switch whole features off.
    if (!p.fillOn)   p.fillType = kFillNone;
    if (!p.strokeOn) p.strokeW = 0.0;
    return p;
}
