// Inspector.h
// The Inspector: clips in DescribeInContext, then showing/hiding controls
// while the plugin runs. Parameter DEFINITIONS live in ParamDefs.* (Layer 1).
#pragma once
#include <string>
#include <vector>
#include "Host.h"

// DescribeInContext: clips and all parameters, in Inspector order.
OfxStatus describeInContext(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs);

// What the Inspector was last arranged for. Empty = arrange it again at the next chance.
extern std::string gVisSig;

// Show or hide every conditional parameter, from the current checkbox / dropdown values.
// slots = the point slots that are in the outline (decides which corner radius sliders show).
void applyVisibility(OfxParamSetHandle paramSet, const std::vector<int> &slots);

// Called from the overlay on every Draw and PenDown. Touches the Inspector only when something changed.
void syncVisibility(OfxParamSetHandle paramSet, const void *instKey, const std::vector<int> &slots);

// Open or close a folder while the plugin runs.
void setGroupOpen(OfxParamSetHandle paramSet, const char *name, bool open);
