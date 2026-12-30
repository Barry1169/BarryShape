// Inspector.h
// The Inspector: clips in DescribeInContext, then showing/hiding controls
// while the plugin runs. Parameter DEFINITIONS live in ParamDefs.* (Layer 1).
#pragma once
#include <string>
#include <vector>
#include "Host.h"

// DescribeInContext: clips and all parameters, in Inspector order.
OfxStatus describeInContext(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs);

// Show or hide every conditional parameter, from the current values at `time`.
// slots = the point slots that are in the outline (decides which corner radius
// sliders show). The default time is useful to non-overlay callers.
void applyVisibility(OfxParamSetHandle paramSet, const std::vector<int> &slots, double time = 0.0);

// Called from the overlay on every Draw and PenDown. The signature cache is
// per effect instance: two BarryShape nodes must not hide each other's UI.
void syncVisibility(OfxParamSetHandle paramSet, const void *instKey,
                    const std::vector<int> &slots, double time = 0.0);

// Forget a destroyed instance's cache entry.
void clearVisibility(const void *instKey);

// Open or close a folder while the plugin runs.
void setGroupOpen(OfxParamSetHandle paramSet, const char *name, bool open);
