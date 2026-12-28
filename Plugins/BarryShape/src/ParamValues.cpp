// ParamValues.cpp - see ParamValues.h. Every function is a thin wrapper
// over the Parameter suite; nothing here knows about shapes, drawing
// or the Inspector's layout.
#include "ParamValues.h"
#include <cstdio>

namespace {

OfxParamHandle getHandle(OfxParamSetHandle ps, const char *name)
{
    OfxParamHandle h = nullptr;
    if (!ps || !name || gParamHost->paramGetHandle(ps, name, &h, nullptr) != kOfxStatOK || !h)
        return nullptr;
    return h;
}

bool hasKeys(OfxParamHandle h)
{
    unsigned int n = 0;
    gParamHost->paramGetNumKeys(h, &n);
    return n > 0;
}

} // namespace

bool paramReadDouble(OfxParamSetHandle ps, const char *name, double time, double &out)
{
    OfxParamHandle h = getHandle(ps, name);
    if (!h)
        return false;
    return gParamHost->paramGetValueAtTime(h, time, &out) == kOfxStatOK;
}

bool paramReadInt(OfxParamSetHandle ps, const char *name, double time, int &out)
{
    OfxParamHandle h = getHandle(ps, name);
    if (!h)
        return false;
    return gParamHost->paramGetValueAtTime(h, time, &out) == kOfxStatOK;
}

bool paramReadBool(OfxParamSetHandle ps, const char *name, double time, bool &out)
{
    int v = out ? 1 : 0;
    if (!paramReadInt(ps, name, time, v))
        return false;
    out = (v != 0);
    return true;
}

void paramSetDouble(OfxParamSetHandle ps, const char *name, double time, double v)
{
    OfxParamHandle h = getHandle(ps, name);
    if (!h)
        return;
    if (hasKeys(h))
        gParamHost->paramSetValueAtTime(h, time, v);
    else
        gParamHost->paramSetValue(h, v);
}

void paramSetBool(OfxParamSetHandle ps, const char *name, double time, bool v)
{
    OfxParamHandle h = getHandle(ps, name);
    if (!h)
        return;
    if (hasKeys(h))
        gParamHost->paramSetValueAtTime(h, time, v ? 1 : 0);
    else
        gParamHost->paramSetValue(h, v ? 1 : 0);
}

void paramWritePointRaw(OfxParamSetHandle ps, double t, int slot, const OfxPointD &p,
                        double extW, double extH)
{
    if (!ps || slot < 0 || slot >= kMaxPts || extW <= 0.0 || extH <= 0.0)
        return;
    char nm[16];
    snprintf(nm, sizeof(nm), "pt%d", slot);
    OfxParamHandle ph = getHandle(ps, nm);
    if (!ph)
        return;
    if (hasKeys(ph))
        gParamHost->paramSetValueAtTime(ph, t, p.x / extW, p.y / extH);
    else
        gParamHost->paramSetValue(ph, p.x / extW, p.y / extH);
}
