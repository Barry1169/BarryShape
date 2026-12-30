// Plugin.cpp
// BarryShape: an editable, keyframeable polygon shape layer for DaVinci Resolve (OpenFX image effect).
// This file only describes the plugin and sends each action to the right place.
//   Host.*        host pointers and the logger
//   ParamDefs.*   Layer 1 DEFINITIONS: every control's name/type/default/group
//   ParamValues.* Layer 2 VALUES: typed read/write + button classification
//   Overlay.*     Layer 3 VIEWPORT: draw, click, drag (values via ParamValues)
//   Inspector.*   clips + showing / hiding controls
//   ShapeData.*   reading and writing the points, order and presets
//   FrameParams.* every plain parameter, read once per frame
//   Render.*      the pixel loop
//   Fill.h Gradient.h Rounding.h MaskRow.h PixelRows.h Geometry.h   pure maths, no OpenFX types
#include <cstdio>
#include "ParamDefs.h"
#include "ParamValues.h"
#include <cstring>
#include <vector>
#include "Host.h"
#include "Inspector.h"
#include "Overlay.h"
#include "Render.h"
#include "ShapeData.h"
#include "ShapeTemplates.h"

// Called by the host first, before anything else. It may only store the
// pointer; the header forbids calling any OFX function here.
static void setHostFunc(OfxHost *hostStruct)
{
    gHost = hostStruct;
}

// Load: fetch the suites we need from the host.
static OfxStatus onLoad(void)
{
    if (!gHost)
        return kOfxStatErrMissingHostFeature;

    gEffectHost = (OfxImageEffectSuiteV1 *) gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
    gPropHost   = (OfxPropertySuiteV1 *)    gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
    gParamHost  = (OfxParameterSuiteV1 *)   gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);
    gInteractHost = (OfxInteractSuiteV1 *) gHost->fetchSuite(gHost->host, kOfxInteractSuite, 1);

    // The draw suite is optional, so it is not part of the checks below.
    gDrawHost = (OfxDrawSuiteV1 *) gHost->fetchSuite(gHost->host, kOfxDrawSuite, 1);
    logLine(gDrawHost ? "draw suite: available" : "draw suite: NOT available");

    if (!gEffectHost || !gPropHost || !gParamHost)
        return kOfxStatErrMissingHostFeature;

    return kOfxStatOK;
}

// Fetch the suites if Load has not run yet (a host may scan with Describe
// first). Returns false when the host simply does not offer what we need.
static bool ensureSuites(void)
{
    if (gEffectHost && gPropHost && gParamHost)
        return true;
    if (!gHost)
        return false;
    (void) onLoad();
    return gEffectHost && gPropHost && gParamHost;
}

// Describe stage 1: what the plugin is. Runs once.
static OfxStatus describe(OfxImageEffectHandle effect)
{
    if (!ensureSuites())
        return kOfxStatErrMissingHostFeature;

    OfxPropertySetHandle effectProps;
    gEffectHost->getPropertySet(effect, &effectProps);

    // Name and category the host shows to the user.
    gPropHost->propSetString(effectProps, kOfxPropLabel, 0, "BarryShape");
    gPropHost->propSetString(effectProps, kOfxImageEffectPluginPropGrouping, 0, "BarryOFXPlugin");

    // A filter: one source clip in, one output clip out.
    gPropHost->propSetString(effectProps, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);

    // Declare three depths. The host picks one; input and output share it.
    gPropHost->propSetString(effectProps, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
    gPropHost->propSetString(effectProps, kOfxImageEffectPropSupportedPixelDepths, 1, kOfxBitDepthShort);
    gPropHost->propSetString(effectProps, kOfxImageEffectPropSupportedPixelDepths, 2, kOfxBitDepthByte);

    gPropHost->propSetInt(effectProps, kOfxImageEffectPropSupportsMultipleClipDepths, 0, 0);

    // Render honours RenderScale and renders any RenderWindow subset, so say so:
    // hosts may otherwise substitute their own defaults in DescribeInContext.
    gPropHost->propSetInt(effectProps, kOfxImageEffectPropSupportsMultiResolution, 0, 1);
    gPropHost->propSetInt(effectProps, kOfxImageEffectPropSupportsTiles, 0, 1);

    // Provide both overlay APIs. DrawSuite hosts use V2; hosts with only the
    // legacy OpenGL overlay use V1. Both share the same geometry and actions.
    gPropHost->propSetPointer(effectProps, kOfxImageEffectPluginPropOverlayInteractV1, 0, (void *) overlayMainV1);
    gPropHost->propSetPointer(effectProps, kOfxImageEffectPluginPropOverlayInteractV2, 0, (void *) overlayMainV2);

    return kOfxStatOK;
}

// A parameter changed: the Shape dropdown, buttons, and the checkboxes that show or hide controls.
static OfxStatus onInstanceChanged(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs)
{
    char *changed = nullptr;
    gPropHost->propGetString(inArgs, kOfxPropName, 0, &changed);
    logLine(changed ? changed : "(instance changed: no name)");
    if (!changed)
        return kOfxStatReplyDefault;

    OfxParamSetHandle ps = nullptr;
    gEffectHost->getParamSet(effect, &ps);
    double changeTime = 0.0;
    gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &changeTime);

    // Shape dropdown: 0 = Custom (do nothing), 1..6 = Triangle, Rectangle, Circle, Star, Heart, Arrow.
    // A preset is loaded only when the dropdown really moves to a DIFFERENT shape than the last one loaded.
    // When the dropdown has two or more keyframes, the keyframes animate the shape and nothing is loaded.
    if (strcmp(changed, pname::kShapeKind) == 0) {
        syncShapeTrack(ps);   // keep the text copy of the keyframes up to date
        OfxParamHandle h = nullptr, dh = nullptr;
        int kind = 0, done = 0;
        if (gParamHost->paramGetHandle(ps, pname::kShapeKind, &h, nullptr) == kOfxStatOK && h)
            gParamHost->paramGetValue(h, &kind);
        if (gParamHost->paramGetHandle(ps, pname::kShapeDone, &dh, nullptr) == kOfxStatOK && dh)
            gParamHost->paramGetValue(dh, &done);
        const int keys = shapeKeyCount(ps);
        char kl[96];
        snprintf(kl, sizeof(kl), "shapeKind event: kind %d, last loaded %d, keys %d", kind, done, keys);
        logLine(kl);

        if (kind == 0) {
            if (done != 0 && dh)
                gParamHost->paramSetValue(dh, 0);
        } else if (keys < 2 && kind >= 1 && kind <= kTemplateCount && kind != done) {
            applyShapeTemplate(effect, inArgs, kind - 1);
        }
        // ShapeKind also controls the geometry/points Inspector rules, including
        // when a keyframed dropdown changes without loading a preset.
        std::vector<OfxPointD> vpts;
        std::vector<int> vslots;
        readSlotPoints(ps, changeTime, vpts, &vslots);
        applyVisibility(ps, vslots, changeTime);
        return kOfxStatOK;
    }

    // Checkboxes and dropdowns that show or hide other controls: re-arrange the Inspector now.
    if (strcmp(changed, pname::kFillOn) == 0 || strcmp(changed, pname::kFillType) == 0 ||
        strcmp(changed, pname::kStrokeOn) == 0 || strcmp(changed, pname::kPerCornerRadius) == 0) {
        if (strcmp(changed, pname::kStrokeOn) == 0) {
            // Turning Stroke on with width 0 would show nothing: give it a small starting width.
            OfxParamHandle on = nullptr, w = nullptr;
            int isOn = 0;
            double width = 0.0;
            if (gParamHost->paramGetHandle(ps, pname::kStrokeOn, &on, nullptr) == kOfxStatOK && on)
                gParamHost->paramGetValue(on, &isOn);
            if (gParamHost->paramGetHandle(ps, pname::kStrokeWidth, &w, nullptr) == kOfxStatOK && w)
                gParamHost->paramGetValue(w, &width);
            if (isOn && w && width <= 0.0)
                gParamHost->paramSetValue(w, 0.4);
        }
        if (strcmp(changed, pname::kPerCornerRadius) == 0) {
            // Ticking Per-corner radius: every corner starts at the current Corner radius.
            OfxParamHandle pc = nullptr;
            int on = 0;
            if (gParamHost->paramGetHandle(ps, pname::kPerCornerRadius, &pc, nullptr) == kOfxStatOK && pc)
                gParamHost->paramGetValue(pc, &on);
            if (on)
                copyRadiusToAll(effect, inArgs);
            setGroupOpen(ps, pname::kRadiiGroup, on != 0);   // open the folder right away
        }
        std::vector<OfxPointD> vpts;
        std::vector<int> vslots;
        readSlotPoints(ps, changeTime, vpts, &vslots);
        applyVisibility(ps, vslots, changeTime);
        return kOfxStatOK;
    }

    // The global Corner radius moved: with Per-corner radius on, the per-corner sliders move with it.
    if (strcmp(changed, pname::kCornerRadius) == 0) {
        shiftCornerRadii(effect, inArgs);
        return kOfxStatOK;
    }

    // Push buttons: Layer 2 classifies the name, this wiring layer acts on it.
    // The old hidden preset buttons still work if an old project triggers them.
    switch (classifyButton(changed)) {
    case ButtonAction::ClearShape:     writeOrderOnly(effect, "", inArgs); return kOfxStatOK;
    case ButtonAction::CopyRadius:     copyRadiusToAll(effect, inArgs); return kOfxStatOK;
    case ButtonAction::ShapeTriangle:  applyShapeTemplate(effect, inArgs, 0); return kOfxStatOK;
    case ButtonAction::ShapeRectangle: applyShapeTemplate(effect, inArgs, 1); return kOfxStatOK;
    case ButtonAction::ShapeCircle:    applyShapeTemplate(effect, inArgs, 2); return kOfxStatOK;
    case ButtonAction::ShapeStar:      applyShapeTemplate(effect, inArgs, 3); return kOfxStatOK;
    case ButtonAction::None:           break;
    }
    return kOfxStatReplyDefault;
}

// The single entry point: the host sends every action through here.
static OfxStatus pluginMain(const char *action, const void *handle,
                            OfxPropertySetHandle inArgs, OfxPropertySetHandle /*outArgs*/)
{
    try {
        OfxImageEffectHandle effect = (OfxImageEffectHandle) handle;
        if (strcmp(action, kOfxActionLoad) == 0 ||
            strcmp(action, kOfxActionDescribe) == 0 ||
            strcmp(action, kOfxImageEffectActionDescribeInContext) == 0 ||
            strcmp(action, kOfxActionCreateInstance) == 0 ||
            strcmp(action, kOfxActionDestroyInstance) == 0)
            logLine(action);

        if (strcmp(action, kOfxActionLoad) == 0)
            return onLoad();
        if (strcmp(action, kOfxActionDescribe) == 0)
            return describe(effect);
        // Everything below dereferences the suites; make sure they were fetched.
        if ((strcmp(action, kOfxImageEffectActionDescribeInContext) == 0 ||
             strcmp(action, kOfxImageEffectActionRender) == 0 ||
             strcmp(action, kOfxActionInstanceChanged) == 0) && !ensureSuites())
            return kOfxStatErrMissingHostFeature;
        if (strcmp(action, kOfxImageEffectActionDescribeInContext) == 0)
            return describeInContext(effect, inArgs);
        if (strcmp(action, kOfxActionCreateInstance) == 0) {
            overlayClearInstance(effect);
            return kOfxStatOK;
        }
        if (strcmp(action, kOfxActionDestroyInstance) == 0) {
            overlayClearInstance(effect);
            return kOfxStatOK;
        }
        if (strcmp(action, kOfxImageEffectActionRender) == 0)
            return render(effect, inArgs);
        if (strcmp(action, kOfxActionInstanceChanged) == 0)
            return onInstanceChanged(effect, inArgs);
    }
    catch (...) {
        // Never let an exception cross into the host.
        return kOfxStatErrUnknown;
    }

    // Every action we don't handle: let the host use its default.
    return kOfxStatReplyDefault;
}

// The plugin's identity card, handed to the host by OfxGetPlugin.
// Do NOT change the identifier: saved projects find the plugin by it.
static OfxPlugin gPlugin =
{
    kOfxImageEffectPluginApi,           // pluginApi
    kOfxImageEffectPluginApiVersion,    // apiVersion
    "com.BarryOFXPlugin.BarryShape",    // pluginIdentifier: unique, no spaces
    1,                                  // pluginVersionMajor
    0,                                  // pluginVersionMinor
    setHostFunc,                        // setHost
    pluginMain                          // mainEntry
};

// The two mandatory exports the host looks up by name.
OfxExport OfxPlugin *OfxGetPlugin(int nth)
{
    logLine("OfxGetPlugin called");
    if (nth == 0)
        return &gPlugin;
    return nullptr;
}

OfxExport int OfxGetNumberOfPlugins(void)
{
    logLine("OfxGetNumberOfPlugins called");
    return 1;
}
