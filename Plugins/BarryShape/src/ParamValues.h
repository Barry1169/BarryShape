// ParamValues.h
// ---------------------------------------------------------------------------
// LAYER 2 of the UI structure: VALUES - how control values are read/written.
// ---------------------------------------------------------------------------
// Nothing here knows what the controls are (ParamDefs.h/.cpp) or how they
// are drawn (Overlay.cpp). Everything that touches parameter values goes
// through ParamValues so the keyframe rule lives in exactly one place:
// a parameter that already has keyframes gets a key at `time`, otherwise
// one constant (the same rule ShapeData's writeSlotPoint uses for points).
//
// Typical use: bind once per action/frame, then read/write by pname:: name:
//
//     const ParamValues vals(paramSet, time);
//     double w = vals.getDouble(pname::kShapeWidth, 100.0);
//     vals.setDouble(pname::kOffsetX, v);
//
// The free functions below are thin wrappers over the class, kept for
// callers that already had a param set + time at hand.
#pragma once
#include "Host.h"

// Typed access bound to one parameter set at one time. Reads always use
// paramGetValueAtTime (never paramGetValue), so keyframed values are
// honoured everywhere - render, overlay and visibility alike. The one
// exception is Plugin.cpp's InstanceChanged handler, which by design
// reads the *current* value with paramGetValue (correct inside that
// action) and therefore does not use this class for reading.
class ParamValues {
public:
    ParamValues(OfxParamSetHandle ps, double time) noexcept : ps_(ps), time_(time) {}

    bool valid() const noexcept { return ps_ != nullptr && gParamHost != nullptr; }
    double time() const noexcept { return time_; }
    OfxParamHandle handle(const char *name) const noexcept;

    // Read at the bound time. Return false (out preset by the caller is
    // kept) when the parameter is missing or unreadable.
    bool readDouble(const char *name, double &out) const noexcept;
    bool readInt(const char *name, int &out) const noexcept;
    bool readBool(const char *name, bool &out) const noexcept;
    bool readRGB(const char *name, double rgb[3]) const noexcept;

    // Read with fallback: `def` when the parameter cannot be read.
    double getDouble(const char *name, double def) const noexcept;
    int getInt(const char *name, int def) const noexcept;
    bool getBool(const char *name, bool def) const noexcept;

    // Write at the bound time (key when the parameter already has
    // keyframes, otherwise one constant). Callers doing several writes
    // wrap them in one paramEditBegin/paramEditEnd group.
    void setDouble(const char *name, double v) const noexcept;
    void setInt(const char *name, int v) const noexcept;
    void setBool(const char *name, bool v) const noexcept;

    // Write one point slot directly (fractions of a frame of extW x extH).
    // ShapeData::writeSlotPoint opens its own edit group per call, so the
    // overlay's multi-point drags (edge move, box resize) use this inside
    // ONE group instead of nesting groups. The caller still calls
    // setShapeKindCustom(paramSet) inside the group.
    void writePointRaw(int slot, const OfxPointD &p, double extW, double extH) const noexcept;

private:
    OfxParamSetHandle ps_;
    double time_;
};

// --- Free-function wrappers (same behaviour, param set + time passed in) ---
bool paramReadDouble(OfxParamSetHandle ps, const char *name, double time, double &out);
bool paramReadInt(OfxParamSetHandle ps, const char *name, double time, int &out);
bool paramReadBool(OfxParamSetHandle ps, const char *name, double time, bool &out);
void paramSetDouble(OfxParamSetHandle ps, const char *name, double time, double v);
void paramSetBool(OfxParamSetHandle ps, const char *name, double time, bool v);
void paramWritePointRaw(OfxParamSetHandle ps, double t, int slot, const OfxPointD &p,
                        double extW, double extH);

// ---------------------------------------------------------------------------
// Push buttons. Which button was pressed is the wiring layer's business
// (Plugin.cpp), but classifying the parameter name lives here with the
// other value knowledge - one place to update when buttons change.
// ---------------------------------------------------------------------------
enum class ButtonAction : int {
    None = 0,
    ClearShape,
    CopyRadius,
    ShapeTriangle,   // hidden leftovers: old preset buttons, still honoured
    ShapeRectangle,
    ShapeCircle,
    ShapeStar,
};

ButtonAction classifyButton(const char *paramName) noexcept;
