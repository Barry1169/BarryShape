// ShapeData.h
// Reading and writing the shape: the point slots pt0..pt15, the "order" string,
// the per-corner radii, and the preset buttons.
#pragma once
#include <vector>
#include "Host.h"

// Frame size in canonical units at a time: ProjectExtent first, then the Source
// (then Output) clip's region of definition. Some hosts (Resolve included) leave
// ProjectExtent at (0,0); trusting only it made every shape silently vanish.
// Returns false when no positive size could be found anywhere.
bool frameExtent(OfxImageEffectHandle effect, double time, double ext[2]);

// Parse "order" and read each point slot at the given time. Points come back as FRACTIONS of the frame.
// Returns false when "order" is empty. slotsOut (optional) gets the slot number of each point.
bool readSlotPoints(OfxParamSetHandle paramSet, double time, std::vector<OfxPointD> &out,
                    std::vector<int> *slotsOut = nullptr);

// Per-corner radius: one value per point (percent of frame height), in outline order.
// Empty list when the "Per-corner radius" checkbox is off.
void readCornerMultipliers(OfxParamSetHandle paramSet, double time,
                           const std::vector<int> &slots, std::vector<double> &out);

// Set the Shape dropdown back to Custom (call inside an edit group when the user changes the shape by hand).
void setShapeKindCustom(OfxParamSetHandle paramSet);
// Time-aware variant for canvas edits. If Shape already has keys, Custom is
// written at `time`; otherwise it remains a constant as before.
void setShapeKindCustomAtTime(OfxParamSetHandle paramSet, double time);

// Remove every keyframe of one parameter.
void clearParamKeys(OfxParamHandle ph);

// Write one point into its slot (Auto Key decides keyframe or constant). newOrder (optional) adds the point.
void writeSlotPoint(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs,
                    int slot, const OfxPointD &p, const char *newOrder = nullptr);

// Write only the "order" string (delete a point, clear the shape). When
// inArgs is supplied, Shape Custom is written at that action's time.
void writeOrderOnly(OfxImageEffectHandle effect, const char *newOrder,
                    OfxPropertySetHandle inArgs = nullptr);

// kind: 0 = Triangle, 1 = Rectangle, 2 = Circle, 3 = Star, 4 = Heart, 5 = Arrow (see ShapeTemplates.h).
void applyShapeTemplate(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs, int kind);

// Copy the current Corner radius into all 16 per-corner sliders.
void copyRadiusToAll(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs);

// The global Corner radius changed while Per-corner radius is on: move every per-corner slider by the
// same amount, so a corner that was 2 above the global stays 2 above it.
void shiftCornerRadii(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs);

// ---------------------------------------------------------------------------
// Shape keyframes. You keyframe the Shape dropdown with Resolve's own diamond. With two or more keys,
// the plugin morphs between the shapes of the two keys around the current frame.
// A key whose shape is Custom stands for your own points.
// ---------------------------------------------------------------------------
struct TrackBlend {
    std::vector<OfxPointD> a, b;   // the two shapes, in frame units (not yet scaled or rotated)
    std::vector<double> ra, rb;    // corner radius of every point of a and b, in frame units
    double t = 0.0;                // 0 = shape a, 1 = shape b
    bool hold = false;             // Auto Key off: no blend, shape a is used as it is
};

// True when shape keyframes are in use at this time (two or more keys on the Shape dropdown).
bool trackBlend(OfxParamSetHandle paramSet, double time, double extW, double extH, TrackBlend &out);

// Keep a text copy of the dropdown's keyframes in a hidden value, for the moments when the host will not
// list keyframes (while rendering). Call it from the overlay and from InstanceChanged. Cheap when nothing changed.
void syncShapeTrack(OfxParamSetHandle paramSet);

// A new effect starts as a Triangle: if the shape is empty, the dropdown says Triangle and nothing was loaded yet, load it.
void ensureDefaultShape(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs);

// How many keyframes the Shape dropdown has (0 if the host would not say).
int shapeKeyCount(OfxParamSetHandle paramSet);
