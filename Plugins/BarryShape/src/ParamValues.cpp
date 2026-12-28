// ParamValues.cpp - see ParamValues.h (Layer 2: VALUES). Every method is
// a thin wrapper over the Parameter suite; nothing here knows about
// shapes, drawing or the Inspector's layout.
#include "ParamValues.h"
#include "ParamDefs.h"
#include <cstring>

namespace {

OfxParamHandle getHandle(OfxParamSetHandle ps, const char *name)
{
    OfxParamHandle h = nullptr;
    if (!ps || !name || !gParamHost || gParamHost->paramGetHandle(ps, name, &h, nullptr) != kOfxStatOK || !h)
        return nullptr;
    return h;
}

bool hasKeys(OfxParamHandle h)
{
    unsigned int n = 0;
    gParamHost->paramGetNumKeys(h, &n);
    return n > 0;
}

void setValue(OfxParamHandle h, double time, double v, bool isDouble)
{
    if (hasKeys(h)) {
        if (isDouble) gParamHost->paramSetValueAtTime(h, time, v);
        else          gParamHost->paramSetValueAtTime(h, time, (int) v);
    } else {
        if (isDouble) gParamHost->paramSetValue(h, v);
        else          gParamHost->paramSetValue(h, (int) v);
    }
}

} // namespace

OfxParamHandle ParamValues::handle(const char *name) const noexcept
{
    return getHandle(ps_, name);
}

bool ParamValues::readDouble(const char *name, double &out) const noexcept
{
    OfxParamHandle h = getHandle(ps_, name);
    if (!h)
        return false;
    return gParamHost->paramGetValueAtTime(h, time_, &out) == kOfxStatOK;
}

bool ParamValues::readInt(const char *name, int &out) const noexcept
{
    OfxParamHandle h = getHandle(ps_, name);
    if (!h)
        return false;
    return gParamHost->paramGetValueAtTime(h, time_, &out) == kOfxStatOK;
}

bool ParamValues::readBool(const char *name, bool &out) const noexcept
{
    int v = out ? 1 : 0;
    if (!readInt(name, v))
        return false;
    out = (v != 0);
    return true;
}

bool ParamValues::readRGB(const char *name, double rgb[3]) const noexcept
{
    OfxParamHandle h = getHandle(ps_, name);
    if (!h)
        return false;
    return gParamHost->paramGetValueAtTime(h, time_, &rgb[0], &rgb[1], &rgb[2]) == kOfxStatOK;
}

double ParamValues::getDouble(const char *name, double def) const noexcept
{
    double v = def;
    readDouble(name, v);
    return v;
}

int ParamValues::getInt(const char *name, int def) const noexcept
{
    int v = def;
    readInt(name, v);
    return v;
}

bool ParamValues::getBool(const char *name, bool def) const noexcept
{
    bool v = def;
    readBool(name, v);
    return v;
}

void ParamValues::setDouble(const char *name, double v) const noexcept
{
    OfxParamHandle h = getHandle(ps_, name);
    if (h)
        setValue(h, time_, v, true);
}

void ParamValues::setInt(const char *name, int v) const noexcept
{
    OfxParamHandle h = getHandle(ps_, name);
    if (h)
        setValue(h, time_, (double) v, false);
}

void ParamValues::setBool(const char *name, bool v) const noexcept
{
    setInt(name, v ? 1 : 0);
}

void ParamValues::writePointRaw(int slot, const OfxPointD &p, double extW, double extH) const noexcept
{
    if (!ps_ || slot < 0 || slot >= kMaxPts || extW <= 0.0 || extH <= 0.0)
        return;
    OfxParamHandle ph = getHandle(ps_, pointParamName(slot).c_str());
    if (!ph)
        return;
    if (hasKeys(ph))
        gParamHost->paramSetValueAtTime(ph, time_, p.x / extW, p.y / extH);
    else
        gParamHost->paramSetValue(ph, p.x / extW, p.y / extH);
}

// --- Free-function wrappers -------------------------------------------------

bool paramReadDouble(OfxParamSetHandle ps, const char *name, double time, double &out)
{
    return ParamValues(ps, time).readDouble(name, out);
}

bool paramReadInt(OfxParamSetHandle ps, const char *name, double time, int &out)
{
    return ParamValues(ps, time).readInt(name, out);
}

bool paramReadBool(OfxParamSetHandle ps, const char *name, double time, bool &out)
{
    return ParamValues(ps, time).readBool(name, out);
}

void paramSetDouble(OfxParamSetHandle ps, const char *name, double time, double v)
{
    ParamValues(ps, time).setDouble(name, v);
}

void paramSetBool(OfxParamSetHandle ps, const char *name, double time, bool v)
{
    ParamValues(ps, time).setBool(name, v);
}

void paramWritePointRaw(OfxParamSetHandle ps, double t, int slot, const OfxPointD &p,
                        double extW, double extH)
{
    ParamValues(ps, t).writePointRaw(slot, p, extW, extH);
}

// --- Buttons ----------------------------------------------------------------

ButtonAction classifyButton(const char *paramName) noexcept
{
    if (!paramName)
        return ButtonAction::None;
    if (strcmp(paramName, pname::kClearShape) == 0)     return ButtonAction::ClearShape;
    if (strcmp(paramName, pname::kCopyRadius) == 0)     return ButtonAction::CopyRadius;
    if (strcmp(paramName, pname::kShapeTriangle) == 0)  return ButtonAction::ShapeTriangle;
    if (strcmp(paramName, pname::kShapeRectangle) == 0) return ButtonAction::ShapeRectangle;
    if (strcmp(paramName, pname::kShapeCircle) == 0)    return ButtonAction::ShapeCircle;
    if (strcmp(paramName, pname::kShapeStar) == 0)      return ButtonAction::ShapeStar;
    return ButtonAction::None;
}
