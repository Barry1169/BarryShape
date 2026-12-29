// ShapeData.cpp
#include "ShapeData.h"
#include "ParamDefs.h"
#include "ShapeTemplates.h"
#include "ShapeTrack.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <string>

// ---------------------------------------------------------------------------
// Frame size. ProjectExtent is the documented source, but hosts are not
// obliged to fill it in on every action (Resolve often reports 0,0). For a
// Filter effect the region of definition defaults to the Source clip's RoD,
// so ask the clips next. All shape maths needs only a *size* (fractions and
// percents of the frame), never the RoD origin, which is (0,0) at project size.
// ---------------------------------------------------------------------------
bool frameExtent(OfxImageEffectHandle effect, double time, double ext[2])
{
    ext[0] = ext[1] = 0.0;
    if (!effect || !gEffectHost || !gPropHost)
        return false;

    OfxPropertySetHandle eprops = nullptr;
    if (gEffectHost->getPropertySet(effect, &eprops) == kOfxStatOK && eprops) {
        gPropHost->propGetDouble(eprops, kOfxImageEffectPropProjectExtent, 0, &ext[0]);
        gPropHost->propGetDouble(eprops, kOfxImageEffectPropProjectExtent, 1, &ext[1]);
        if (ext[0] > 0.0 && ext[1] > 0.0)
            return true;
    }

    if (gEffectHost->clipGetRegionOfDefinition) {
        const char *names[2] = { kOfxImageEffectSimpleSourceClipName, kOfxImageEffectOutputClipName };
        for (const char *nm : names) {
            OfxImageClipHandle clip = nullptr;
            if (gEffectHost->clipGetHandle(effect, nm, &clip, nullptr) != kOfxStatOK || !clip)
                continue;
            OfxRectD rod = { 0.0, 0.0, 0.0, 0.0 };
            if (gEffectHost->clipGetRegionOfDefinition(clip, time, &rod) == kOfxStatOK) {
                ext[0] = rod.x2 - rod.x1;
                ext[1] = rod.y2 - rod.y1;
                if (ext[0] > 0.0 && ext[1] > 0.0)
                    return true;
            }
        }
    }
    ext[0] = ext[1] = 0.0;
    return false;
}

// ---------------------------------------------------------------------------
// Custom corners: the radius of point slot s lives in the pair parameter "crp<s/2>",
// component s % 2. Two corners share one row of two number boxes.
// ---------------------------------------------------------------------------
static bool cornerPairHandle(OfxParamSetHandle ps, int slot, OfxParamHandle &h)
{
    char nm[16];
    snprintf(nm, sizeof(nm), "crp%d", slot / 2);
    h = nullptr;
    return gParamHost->paramGetHandle(ps, nm, &h, nullptr) == kOfxStatOK && h;
}

// Radius of one slot at a time (percent of frame height). Returns false if the parameter is missing.
static bool readCornerRadius(OfxParamSetHandle ps, int slot, double time, double &v)
{
    OfxParamHandle h;
    if (slot < 0 || slot >= kMaxPts || !cornerPairHandle(ps, slot, h))
        return false;
    double p[2] = { 0.0, 0.0 };
    gParamHost->paramGetValueAtTime(h, time, &p[0], &p[1]);
    v = p[slot & 1];
    return true;
}

// Set the radius of one slot. A pair that has keyframes gets a key at `time`; otherwise one constant.
static void writeCornerRadius(OfxParamSetHandle ps, int slot, double time, double value)
{
    OfxParamHandle h;
    if (slot < 0 || slot >= kMaxPts || !cornerPairHandle(ps, slot, h))
        return;
    double p[2] = { 0.0, 0.0 };
    gParamHost->paramGetValueAtTime(h, time, &p[0], &p[1]);
    p[slot & 1] = value;
    unsigned int nKeys = 0;
    gParamHost->paramGetNumKeys(h, &nKeys);
    if (nKeys > 0)
        gParamHost->paramSetValueAtTime(h, time, p[0], p[1]);
    else
        gParamHost->paramSetValue(h, p[0], p[1]);
}

// Set every radius to one value as constants (keys cleared).
static void setAllCornerRadii(OfxParamSetHandle ps, double value)
{
    for (int k = 0; k < kMaxPts / 2; ++k) {
        char nm[16];
        snprintf(nm, sizeof(nm), "crp%d", k);
        OfxParamHandle h = nullptr;
        if (gParamHost->paramGetHandle(ps, nm, &h, nullptr) == kOfxStatOK && h) {
            clearParamKeys(h);
            gParamHost->paramSetValue(h, value, value);
        }
    }
}

bool readSlotPoints(OfxParamSetHandle paramSet, double time, std::vector<OfxPointD> &out,
                    std::vector<int> *slotsOut)
{
    out.clear();
    if (slotsOut) slotsOut->clear();
    OfxParamHandle oh = nullptr;
    char *ot = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kOrder, &oh, nullptr) != kOfxStatOK || !oh)
        return false;
    gParamHost->paramGetValueAtTime(oh, time, &ot);
    if (!ot || !*ot)
        return false;


    const char *s = ot;
    while (*s) {
        char *end = nullptr;
        long idx = strtol(s, &end, 10);
        if (end == s) { ++s; continue; }   // skip anything that is not a number
        s = end;
        if (idx >= 0 && idx < kMaxPts) {
            char nm[16];
            snprintf(nm, sizeof(nm), "pt%d", (int) idx);
            OfxParamHandle ph = nullptr;
            double v[2] = { 0.5, 0.5 };
            if (gParamHost->paramGetHandle(paramSet, nm, &ph, nullptr) == kOfxStatOK && ph) {
                gParamHost->paramGetValueAtTime(ph, time, &v[0], &v[1]);
                out.push_back(OfxPointD{ v[0], v[1] });
                if (slotsOut) slotsOut->push_back((int) idx);
            }
        }
    }
    return true;
}

void readCornerMultipliers(OfxParamSetHandle paramSet, double time,
                           const std::vector<int> &slots, std::vector<double> &out)
{
    out.clear();
    OfxParamHandle ph = nullptr;
    int on = 0;
    if (gParamHost->paramGetHandle(paramSet, pname::kPerCornerRadius, &ph, nullptr) != kOfxStatOK || !ph)
        return;
    gParamHost->paramGetValueAtTime(ph, time, &on);
    if (!on)
        return;
    for (int s : slots) {
        double v = 100.0;
        readCornerRadius(paramSet, s, time, v);
        out.push_back(v);
    }
}

static void setShapeKindCustomImpl(OfxParamSetHandle paramSet, double time, bool atTime)
{
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kShapeKind, &h, nullptr) != kOfxStatOK || !h)
        return;
    int v = 0;
    if (atTime)
        gParamHost->paramGetValueAtTime(h, time, &v);
    else
        gParamHost->paramGetValue(h, &v);
    if (v != 0) {
        unsigned int keys = 0;
        if (atTime && gParamHost->paramGetNumKeys(h, &keys) == kOfxStatOK && keys > 0)
            gParamHost->paramSetValueAtTime(h, time, 0);
        else
            gParamHost->paramSetValue(h, 0);
    }

    // Forget which preset was applied last, so picking the same preset again works.
    // shapeDone is bookkeeping, not a user-facing keyframed value.
    OfxParamHandle dh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kShapeDone, &dh, nullptr) == kOfxStatOK && dh) {
        int d = 0;
        gParamHost->paramGetValue(dh, &d);
        if (d != 0)
            gParamHost->paramSetValue(dh, 0);
    }
}

void setShapeKindCustom(OfxParamSetHandle paramSet)
{
    setShapeKindCustomImpl(paramSet, 0.0, false);
}

void setShapeKindCustomAtTime(OfxParamSetHandle paramSet, double time)
{
    setShapeKindCustomImpl(paramSet, time, true);
}

void clearParamKeys(OfxParamHandle ph)
{
    unsigned int nKeys = 0, guard = 0;
    if (gParamHost->paramGetNumKeys(ph, &nKeys) != kOfxStatOK)
        return;
    while (nKeys > 0 && guard++ < 1000) {
        OfxTime kt = 0.0;
        if (gParamHost->paramGetKeyTime(ph, 0, &kt) != kOfxStatOK)
            break;
        if (gParamHost->paramDeleteKey(ph, kt) != kOfxStatOK)
            break;
        if (gParamHost->paramGetNumKeys(ph, &nKeys) != kOfxStatOK)
            break;
    }
}

void writeSlotPoint(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs,
                    int slot, const OfxPointD &p, const char *newOrder)
{
    if (slot < 0 || slot >= kMaxPts)
        return;

    double t = 0.0;
    if (inArgs)
        gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &t);

    double ext[2] = { 0.0, 0.0 };
    if (!frameExtent(effect, t, ext)) {
        logLine("slot write: frame size unknown, point not written");
        return;
    }

    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet(effect, &paramSet);

    char nm[16];
    snprintf(nm, sizeof(nm), "pt%d", slot);
    OfxParamHandle ph = nullptr;
    if (gParamHost->paramGetHandle(paramSet, nm, &ph, nullptr) != kOfxStatOK || !ph)
        return;

    OfxParamHandle ordp = nullptr;
    if (newOrder)
        gParamHost->paramGetHandle(paramSet, pname::kOrder, &ordp, nullptr);

    gParamHost->paramEditBegin(paramSet, newOrder ? "Add point" : "Edit point");

    if (newOrder) {
        // A newly added point must not inherit keys left behind by a deleted point.
        clearParamKeys(ph);

        // It starts with the current Corner radius.
        double g = 0.0;
        OfxParamHandle gh = nullptr;
        if (gParamHost->paramGetHandle(paramSet, pname::kCornerRadius, &gh, nullptr) == kOfxStatOK && gh)
            gParamHost->paramGetValueAtTime(gh, t, &g);
        writeCornerRadius(paramSet, slot, t, g);
    }

    // A point that already has keyframes gets a key at this time; otherwise one constant.
    unsigned int slotKeys = 0;
    gParamHost->paramGetNumKeys(ph, &slotKeys);
    OfxStatus st = (slotKeys > 0)
        ? gParamHost->paramSetValueAtTime(ph, t, p.x / ext[0], p.y / ext[1])
        : gParamHost->paramSetValue(ph, p.x / ext[0], p.y / ext[1]);
    if (newOrder && ordp)
        gParamHost->paramSetValue(ordp, newOrder);
    setShapeKindCustomAtTime(paramSet, t);   // the user is editing by hand: the dropdown says Custom
    gParamHost->paramEditEnd(paramSet);

    if (st != kOfxStatOK) {
        char line[96];
        snprintf(line, sizeof(line), "slot write FAILED: slot %d status %d", slot, (int) st);
        logLine(line);
    }
}

void writeOrderOnly(OfxImageEffectHandle effect, const char *newOrder,
                    OfxPropertySetHandle inArgs)
{
    double time = 0.0;
    if (inArgs)
        gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    OfxParamSetHandle paramSet = nullptr;
    OfxParamHandle ordp = nullptr;
    gEffectHost->getParamSet(effect, &paramSet);
    if (gParamHost->paramGetHandle(paramSet, pname::kOrder, &ordp, nullptr) != kOfxStatOK || !ordp)
        return;

    gParamHost->paramEditBegin(paramSet, "Delete point");
    OfxStatus st = gParamHost->paramSetValue(ordp, newOrder);
    setShapeKindCustomAtTime(paramSet, time);
    gParamHost->paramEditEnd(paramSet);

    if (st != kOfxStatOK) {
        char line[96];
        snprintf(line, sizeof(line), "order write FAILED: status %d", (int) st);
        logLine(line);
    }
}

void applyShapeTemplate(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs, int kind)
{
    double t = 0.0;
    if (inArgs)
        gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &t);

    double ext[2] = { 0.0, 0.0 };
    const bool haveExt = frameExtent(effect, t, ext);
    if (!haveExt)
        // Last resort: the preset points are fractions, so they only need the
        // frame aspect. Square aspect still shows the shape (stretched on a
        // wide frame) instead of silently applying nothing at all.
        logLine("template: frame size unknown, using square aspect");

    // The preset points come from ShapeTemplates.h (pure maths, tested on its own).
    ShapeTemplate<OfxPointD> tpl = makeTemplate<OfxPointD>(kind, haveExt ? ext[1] / ext[0] : 1.0);
    if (tpl.pts.empty())
        return;
    const std::vector<OfxPointD> &f = tpl.pts;   // fractions of the frame
    const double radiusPct = tpl.radiusPct;      // Corner radius to set, percent of frame height

    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet(effect, &paramSet);

    gParamHost->paramEditBegin(paramSet, "Apply shape");

    int ptFails = 0, crFails = 0;
    std::string ord;
    for (size_t i = 0; i < f.size(); ++i) {
        char nm[16];
        snprintf(nm, sizeof(nm), "pt%d", (int) i);
        OfxParamHandle ph = nullptr;
        if (gParamHost->paramGetHandle(paramSet, nm, &ph, nullptr) != kOfxStatOK || !ph)
            continue;
        clearParamKeys(ph);
        if (gParamHost->paramSetValue(ph, f[i].x, f[i].y) != kOfxStatOK) ++ptFails;
        if (!ord.empty()) ord += ",";
        ord += std::to_string(i);
    }

    OfxParamHandle crh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kCornerRadius, &crh, nullptr) == kOfxStatOK && crh) {
        clearParamKeys(crh);
        gParamHost->paramSetValue(crh, radiusPct);
    }

    // Every corner starts like the preset's Corner radius, keys cleared.
    setAllCornerRadii(paramSet, radiusPct);

    // The per-corner sliders are now in step with this radius.
    OfxParamHandle baseh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kCornerBase, &baseh, nullptr) == kOfxStatOK && baseh)
        gParamHost->paramSetValue(baseh, radiusPct);

    // Remember which preset is applied, so a repeated change event for the same preset is ignored.
    OfxParamHandle doneh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kShapeDone, &doneh, nullptr) == kOfxStatOK && doneh)
        gParamHost->paramSetValue(doneh, kind + 1);

    OfxParamHandle ordp = nullptr;
    OfxStatus ost = kOfxStatFailed;
    if (gParamHost->paramGetHandle(paramSet, pname::kOrder, &ordp, nullptr) == kOfxStatOK && ordp)
        ost = gParamHost->paramSetValue(ordp, ord.c_str());

    gParamHost->paramEditEnd(paramSet);

    {
        char dl[128];
        snprintf(dl, sizeof(dl), "template %d: point write fails %d, radius write fails %d, order status %d",
                  kind, ptFails, crFails, (int) ost);
        logLine(dl);
    }
    if (ost != kOfxStatOK) {
        char tl[96];
        snprintf(tl, sizeof(tl), "template write FAILED: kind %d status %d", kind, (int) ost);
        logLine(tl);
    }
}

void copyRadiusToAll(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs)
{
    double t = 0.0;
    gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &t);
    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet(effect, &paramSet);

    double g = 0.0;
    OfxParamHandle gh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kCornerRadius, &gh, nullptr) == kOfxStatOK && gh)
        gParamHost->paramGetValueAtTime(gh, t, &g);

    gParamHost->paramEditBegin(paramSet, "Copy radius to all corners");
    OfxParamHandle baseh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kCornerBase, &baseh, nullptr) == kOfxStatOK && baseh)
        gParamHost->paramSetValue(baseh, g);   // the sliders are now in step with this radius
    setAllCornerRadii(paramSet, g);
    gParamHost->paramEditEnd(paramSet);
}

void shiftCornerRadii(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs)
{
    double t = 0.0;
    gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &t);
    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet(effect, &paramSet);

    // Only while Per-corner radius is on.
    int on = 0;
    OfxParamHandle ph = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kPerCornerRadius, &ph, nullptr) == kOfxStatOK && ph)
        gParamHost->paramGetValueAtTime(ph, t, &on);
    if (!on)
        return;

    double g = 0.0, base = 0.0;
    OfxParamHandle gh = nullptr, bh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kCornerRadius, &gh, nullptr) == kOfxStatOK && gh)
        gParamHost->paramGetValueAtTime(gh, t, &g);
    if (gParamHost->paramGetHandle(paramSet, pname::kCornerBase, &bh, nullptr) != kOfxStatOK || !bh)
        return;
    gParamHost->paramGetValue(bh, &base);

    const double delta = g - base;
    if (std::fabs(delta) < 1e-9)
        return;

    gParamHost->paramEditBegin(paramSet, "Corner radius");
    for (int k = 0; k < kMaxPts / 2; ++k) {
        char nm[16];
        snprintf(nm, sizeof(nm), "crp%d", k);
        OfxParamHandle rh = nullptr;
        if (gParamHost->paramGetHandle(paramSet, nm, &rh, nullptr) != kOfxStatOK || !rh)
            continue;
        double p[2] = { 0.0, 0.0 };
        gParamHost->paramGetValueAtTime(rh, t, &p[0], &p[1]);
        double a0 = std::max(0.0, std::min(100.0, p[0] + delta));
        double a1 = std::max(0.0, std::min(100.0, p[1] + delta));
        unsigned int nKeys = 0;
        gParamHost->paramGetNumKeys(rh, &nKeys);
        if (nKeys > 0)
            gParamHost->paramSetValueAtTime(rh, t, a0, a1);   // a keyed pair keeps its keys
        else
            gParamHost->paramSetValue(rh, a0, a1);
    }
    gParamHost->paramSetValue(bh, g);
    gParamHost->paramEditEnd(paramSet);
}

// The keyframes of the Shape dropdown, read from the host. False if the host would not say.
static bool readShapeKeys(OfxParamSetHandle ps, std::vector<TrackKey> &keys)
{
    keys.clear();
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(ps, pname::kShapeKind, &h, nullptr) != kOfxStatOK || !h)
        return false;
    unsigned int n = 0;
    static int lastFail = -1;   // log each kind of failure only once
    if (gParamHost->paramGetNumKeys(h, &n) != kOfxStatOK) {
        if (lastFail != 1) { logLine("shape keys: paramGetNumKeys failed"); lastFail = 1; }
        return false;
    }
    for (unsigned int i = 0; i < n; ++i) {
        OfxTime kt = 0.0;
        int v = 0;
        if (gParamHost->paramGetKeyTime(h, i, &kt) != kOfxStatOK) {
            if (lastFail != 2) { logLine("shape keys: paramGetKeyTime failed"); lastFail = 2; }
            return false;
        }
        if (gParamHost->paramGetValueAtTime(h, kt, &v) != kOfxStatOK) {
            if (lastFail != 3) { logLine("shape keys: paramGetValueAtTime at a key failed"); lastFail = 3; }
            return false;
        }
        keys.push_back(TrackKey{ kt, v });
    }
    std::stable_sort(keys.begin(), keys.end(),
                     [](const TrackKey &a, const TrackKey &b) { return a.time < b.time; });
    return true;
}

// The cached text copy of the keyframes (see syncShapeTrack).
static std::vector<TrackKey> cachedShapeKeys(OfxParamSetHandle ps, double time)
{
    OfxParamHandle th = nullptr;
    char *txt = nullptr;
    if (gParamHost->paramGetHandle(ps, pname::kShapeTrack, &th, nullptr) == kOfxStatOK && th)
        gParamHost->paramGetValueAtTime(th, time, &txt);
    return trackParse(txt);
}

void syncShapeTrack(OfxParamSetHandle ps)
{
    std::vector<TrackKey> keys;
    if (!readShapeKeys(ps, keys))
        return;                                  // the host will not list keyframes here: leave the copy alone
    const std::string want = (keys.size() >= 2) ? trackFormat(keys) : std::string();
    OfxParamHandle th = nullptr;
    if (gParamHost->paramGetHandle(ps, pname::kShapeTrack, &th, nullptr) != kOfxStatOK || !th)
        return;
    char *cur = nullptr;
    gParamHost->paramGetValue(th, &cur);
    if (want != (cur ? cur : "")) {
        gParamHost->paramSetValue(th, want.c_str());
        std::string m = "shape keys cached: " + (want.empty() ? std::string("(none)") : want);
        logLine(m.c_str());
    }
}

int shapeKeyCount(OfxParamSetHandle ps)
{
    std::vector<TrackKey> keys;
    if (readShapeKeys(ps, keys))
        return (int) keys.size();
    return (int) cachedShapeKeys(ps, 0.0).size();
}

// One of the two shapes of a blend, in frame units. kind 0 = your own points.
static bool shapeForKind(OfxParamSetHandle ps, int kind, double time, double extW, double extH,
                         std::vector<OfxPointD> &pts, std::vector<double> &rad)
{
    pts.clear();
    rad.clear();
    if (kind >= 1 && kind <= kTemplateCount) {
        ShapeTemplate<OfxPointD> tpl = makeTemplate<OfxPointD>(kind - 1, extH / extW);
        if (tpl.pts.size() < 3)
            return false;
        for (OfxPointD &p : tpl.pts) { p.x *= extW; p.y *= extH; }
        pts = tpl.pts;
        // The preset's own radius (Circle, Heart) or your Corner radius, whichever is larger.
        double slider = 0.0;
        OfxParamHandle sh = nullptr;
        if (gParamHost->paramGetHandle(ps, pname::kCornerRadius, &sh, nullptr) == kOfxStatOK && sh)
            gParamHost->paramGetValueAtTime(sh, time, &slider);
        rad.assign(pts.size(), std::max(tpl.radiusPct, std::max(0.0, slider)) * extH / 100.0);
        return true;
    }
    if (kind != 0)
        return false;

    // Custom: the points you drew, with your Corner radius settings.
    std::vector<int> slots;
    if (!readSlotPoints(ps, time, pts, &slots) || pts.size() < 3)
        return false;
    for (OfxPointD &p : pts) { p.x *= extW; p.y *= extH; }
    double cr = 0.0;
    OfxParamHandle ch = nullptr;
    if (gParamHost->paramGetHandle(ps, pname::kCornerRadius, &ch, nullptr) == kOfxStatOK && ch)
        gParamHost->paramGetValueAtTime(ch, time, &cr);
    rad.assign(pts.size(), std::max(0.0, cr) * extH / 100.0);
    std::vector<double> mul;
    readCornerMultipliers(ps, time, slots, mul);
    if (mul.size() == pts.size())
        for (size_t i = 0; i < pts.size(); ++i)
            rad[i] = mul[i] * extH / 100.0;
    return true;
}

bool trackBlend(OfxParamSetHandle paramSet, double time, double extW, double extH, TrackBlend &out)
{
    if (extW <= 0.0 || extH <= 0.0)
        return false;

    // The keyframes: straight from the host when it lists them, else the cached copy.
    std::vector<TrackKey> keys;
    static int lastSource = -1;   // log where the keys came from, once per change
    int source = 0;
    if (!readShapeKeys(paramSet, keys) || keys.size() < 2) {
        keys = cachedShapeKeys(paramSet, time);
        source = 1;
    }
    if (source != lastSource) {
        logLine(source == 0 ? "shape keys: read from the host" : "shape keys: read from the cached copy");
        lastSource = source;
    }
    if (keys.size() < 2)
        return false;

    int ia = 0, ib = 0;
    double f = 0.0;
    trackSegment(keys, time, ia, ib, f);

    // Auto Key off: the shape switches at each keyframe (no blend), like a dropdown does.
    int blend = 1;
    OfxParamHandle akh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, pname::kAutoKey, &akh, nullptr) == kOfxStatOK && akh)
        gParamHost->paramGetValueAtTime(akh, time, &blend);
    out.hold = (blend == 0);

    if (!shapeForKind(paramSet, keys[(size_t) ia].kind, time, extW, extH, out.a, out.ra))
        return false;
    if (out.hold) {
        out.b = out.a;
        out.rb = out.ra;
        out.t = 0.0;
        return true;
    }
    if (!shapeForKind(paramSet, keys[(size_t) ib].kind, time, extW, extH, out.b, out.rb))
        return false;
    out.t = f;
    return true;
}

void ensureDefaultShape(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs)
{
    OfxParamSetHandle ps = nullptr;
    gEffectHost->getParamSet(effect, &ps);
    logLine("ensureDefaultShape: called");
    OfxParamHandle oh = nullptr, kh = nullptr, dh = nullptr;
    if (gParamHost->paramGetHandle(ps, pname::kOrder, &oh, nullptr) != kOfxStatOK || !oh)
        return;
    char *ot = nullptr;
    gParamHost->paramGetValue(oh, &ot);
    if (ot && *ot)
    { logLine("ensureDefaultShape: order already has points"); return; }
    int kind = 0, done = 0;
    if (gParamHost->paramGetHandle(ps, pname::kShapeKind, &kh, nullptr) == kOfxStatOK && kh)
        gParamHost->paramGetValue(kh, &kind);
    if (gParamHost->paramGetHandle(ps, pname::kShapeDone, &dh, nullptr) == kOfxStatOK && dh)
        gParamHost->paramGetValue(dh, &done);
    {
        char dl[128];
        snprintf(dl, sizeof(dl), "default shape check: order empty, kind %d, done %d", kind, done);
        logLine(dl);
    }
    if (kind != 1 || done != 0)                   // only: dropdown on Triangle, nothing loaded yet
        return;
    if (shapeKeyCount(ps) >= 2)
        return;
    applyShapeTemplate(effect, inArgs, 0);
}
