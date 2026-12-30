// Overlay.h
// The viewer overlay: draws the shape and handles clicks and drags.
#pragma once
#include "Host.h"

OfxStatus overlayMainV2(const char *action, const void *handle,
                        OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs);
OfxStatus overlayMainV1(const char *action, const void *handle,
                        OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs);

// Release per-instance overlay and Inspector caches on instance teardown.
void overlayClearInstance(const void *inst);
