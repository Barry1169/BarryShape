// ParamValues.h
// HOW to read and write control values - nothing about what the controls
// are (that is ParamDefs.h + Inspector.cpp) and nothing about drawing
// (that is Overlay.cpp). The overlay and the render both go through here
// so the keyframe rule lives in exactly one place: a parameter that
// already has keyframes gets a key at `time`, otherwise one constant
// (the same rule ShapeData's writeSlotPoint uses for points).
#pragma once
#include "Host.h"

// Read one parameter at `time` into `out` (preset to the wanted default).
// Returns false, leaving `out` untouched, when the parameter is missing.
bool paramReadDouble(OfxParamSetHandle ps, const char *name, double time, double &out);
bool paramReadInt(OfxParamSetHandle ps, const char *name, double time, int &out);
bool paramReadBool(OfxParamSetHandle ps, const char *name, double time, bool &out);

// Write one parameter (key at `time` when it already has keyframes,
// otherwise a single constant). Callers doing several writes wrap them
// in one paramEditBegin/paramEditEnd group.
void paramSetDouble(OfxParamSetHandle ps, const char *name, double time, double v);
void paramSetBool(OfxParamSetHandle ps, const char *name, double time, bool v);

// Write one point slot directly (fractions of a frame of extW x extH).
// ShapeData::writeSlotPoint opens its own edit group per call, so the
// overlay's multi-point drags (edge move, box resize) use this inside
// ONE group instead of nesting groups. The caller still calls
// setShapeKindCustom(paramSet) inside the group.
void paramWritePointRaw(OfxParamSetHandle ps, double t, int slot, const OfxPointD &p,
                        double extW, double extH);
