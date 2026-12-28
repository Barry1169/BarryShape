// Inspector.cpp
// ---------------------------------------------------------------------------
// The Inspector's runtime half: DescribeInContext declares the clips and
// then asks Layer 1 (ParamDefs::defineParameters) to create every control.
// This file also owns SHOWING and HIDING controls while the plugin runs:
// one visibility table ("this parameter is visible when ...") below.
// Reading the checkbox values those rules use goes through Layer 2
// (ParamValues), never the param suite directly. See ParamDefs.h for the
// full three-layer UI structure and how to add a control.
// ---------------------------------------------------------------------------
#include "Inspector.h"
#include "ParamDefs.h"
#include "ParamValues.h"
#include "Fill.h"
#include <string>

std::string gVisSig;

// Show or hide one parameter while the plugin runs (the Secret property).
namespace {

void setParamHidden(OfxParamSetHandle paramSet, const char *name, bool hidden)
{
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(paramSet, name, &h, nullptr) != kOfxStatOK || !h)
        return;
    OfxPropertySetHandle props = nullptr;
    if (gParamHost->paramGetPropertySet(h, &props) != kOfxStatOK || !props)
        return;
    gPropHost->propSetInt(props, kOfxParamPropSecret, 0, hidden ? 1 : 0);
}

int readInt(OfxParamSetHandle ps, const char *name, int def)
{
    return ParamValues(ps, 0.0).getInt(name, def);
}

} // namespace

// ---------------------------------------------------------------------------
// Visibility rules. ONE table: "this parameter is visible when ...".
// To hide or show a new control, add one row. Anything the table can hide
// must start hidden in its ParamDef row when its default state says so,
// otherwise Reset leaves it showing.
// ---------------------------------------------------------------------------
namespace {

struct UiState {
    bool fillOn;
    int  fillType;      // 0 None, 1 Solid, 2 Linear, 3 Radial, 4 Angular, 5 Diamond
    bool strokeOn;
    bool perCorner;
    bool hasPoints;
    bool used[kMaxPts]; // slot is in the outline
};

struct Rule {
    const char *param;
    bool (*visible)(const UiState &);
};

const Rule kRules[] = {
    // Fill
    { pname::kFillGroup,    [](const UiState &s) { return s.fillOn; } },
    { pname::kFillType,     [](const UiState &s) { return s.fillOn; } },
    { pname::kShapeOpacity, [](const UiState &s) { return s.fillOn && s.fillType != kFillNone; } },
    { pname::kFillColor,    [](const UiState &s) { return s.fillOn && s.fillType != kFillNone; } },
    { pname::kFillColor2,   [](const UiState &s) { return s.fillOn && s.fillType >= kFillLinear; } },
    // Radial has no direction, so no angle. Linear, angular and diamond use it.
    { pname::kGradAngle,    [](const UiState &s) { return s.fillOn && s.fillType >= kFillLinear && s.fillType != kFillRadial; } },
    // Stroke
    { pname::kStrokeGroup,  [](const UiState &s) { return s.strokeOn; } },
    { pname::kStrokeWidth,  [](const UiState &s) { return s.strokeOn; } },
    { pname::kStrokeAlign,  [](const UiState &s) { return s.strokeOn; } },
    { pname::kStrokeColor,  [](const UiState &s) { return s.strokeOn; } },
    { pname::kStrokeOpacity, [](const UiState &s) { return s.strokeOn; } },
    // Corner radii folder
    { pname::kRadiiGroup,   [](const UiState &s) { return s.perCorner && s.hasPoints; } },
};

UiState readUiState(OfxParamSetHandle ps, const std::vector<int> &slots)
{
    UiState s;
    s.fillOn    = readInt(ps, pname::kFillOn, 1) != 0;
    s.fillType  = readInt(ps, pname::kFillType, kFillSolid);
    s.strokeOn  = readInt(ps, pname::kStrokeOn, 0) != 0;
    s.perCorner = readInt(ps, pname::kPerCornerRadius, 0) != 0;
    s.hasPoints = !slots.empty();
    for (int i = 0; i < kMaxPts; ++i) s.used[i] = false;
    for (int sl : slots)
        if (sl >= 0 && sl < kMaxPts) s.used[sl] = true;
    return s;
}

} // namespace

void applyVisibility(OfxParamSetHandle paramSet, const std::vector<int> &slots)
{
    const UiState s = readUiState(paramSet, slots);
    for (const Rule &r : kRules)
        setParamHidden(paramSet, r.param, !r.visible(s));
    // One row per two point slots: shown only if Custom corners is on and one of its two points is in the outline.
    for (int k = 0; k < kMaxPts / 2; ++k)
        setParamHidden(paramSet, cornerRadiusParamName(k).c_str(), !(s.perCorner && (s.used[2 * k] || s.used[2 * k + 1])));
}

void setGroupOpen(OfxParamSetHandle paramSet, const char *name, bool open)
{
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(paramSet, name, &h, nullptr) != kOfxStatOK || !h)
        return;
    OfxPropertySetHandle props = nullptr;
    if (gParamHost->paramGetPropertySet(h, &props) != kOfxStatOK || !props)
        return;
    gPropHost->propSetInt(props, kOfxParamPropGroupOpen, 0, open ? 1 : 0);
}

void syncVisibility(OfxParamSetHandle paramSet, const void *instKey, const std::vector<int> &slots)
{
    const UiState s = readUiState(paramSet, slots);
    std::string sig = std::to_string((unsigned long long)(size_t) instKey) + "|"
                    + (s.fillOn ? "F" : "f") + std::to_string(s.fillType)
                    + (s.strokeOn ? "S" : "s") + (s.perCorner ? "C" : "c") + "|";
    for (int sl : slots)
        sig += std::to_string(sl) + ",";
    if (sig == gVisSig)
        return;
    gVisSig = sig;
    applyVisibility(paramSet, slots);
}

// ---------------------------------------------------------------------------
// DescribeInContext: the clips, then every parameter from the Layer 1
// table (ParamDefs.cpp - names, labels, types, defaults, ranges, groups,
// Inspector order). This file no longer defines controls itself.
// ---------------------------------------------------------------------------
OfxStatus describeInContext(OfxImageEffectHandle effect, OfxPropertySetHandle /*inArgs*/)
{
    if (!gEffectHost || !gPropHost || !gParamHost)
        return kOfxStatErrMissingHostFeature;

    OfxPropertySetHandle clipProps;

    // The output clip: we produce RGBA.
    gEffectHost->clipDefine(effect, kOfxImageEffectOutputClipName, &clipProps);
    gPropHost->propSetString(clipProps, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

    // The source clip: we accept RGBA.
    gEffectHost->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &clipProps);
    gPropHost->propSetString(clipProps, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

    OfxParamSetHandle ps = nullptr;
    gEffectHost->getParamSet(effect, &ps);
    defineParameters(ps);

    return kOfxStatOK;
}
