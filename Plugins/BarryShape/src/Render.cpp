// Render.cpp
#include "Render.h"
#include "ParamDefs.h"
#include "FrameParams.h"
#include "ShapeData.h"
#include "MaskRow.h"
#include "Fill.h"
#include "Gradient.h"
#include "Rounding.h"
#include "Morph.h"
#include "ShapeTemplates.h"
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <cmath>
#include <algorithm>
#include <vector>

OfxStatus render(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs)
{
    // What to render: the time, and the window (x1, y1, x2, y2) in pixels.
    double time = 0.0;
    int win[4] = { 0, 0, 0, 0 };
    gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    for (int i = 0; i < 4; ++i)
        gPropHost->propGetInt(inArgs, kOfxImageEffectPropRenderWindow, i, &win[i]);

    // Proxy scale: pixels per canonical unit (1.0 = full size).
    double rscale[2] = { 1.0, 1.0 };
    gPropHost->propGetDouble(inArgs, kOfxImageEffectPropRenderScale, 0, &rscale[0]);
    gPropHost->propGetDouble(inArgs, kOfxImageEffectPropRenderScale, 1, &rscale[1]);
    if (rscale[0] <= 0.0) rscale[0] = 1.0;   // never divide by zero
    if (rscale[1] <= 0.0) rscale[1] = 1.0;

    // This instance's two clips, then one image from each.
    OfxImageClipHandle srcClip = nullptr, dstClip = nullptr;
    gEffectHost->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &srcClip, nullptr);
    gEffectHost->clipGetHandle(effect, kOfxImageEffectOutputClipName, &dstClip, nullptr);

    // All plain parameters, read once for this frame.
    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet(effect, &paramSet);
    const FrameParams fp = readFrameParams(paramSet, time);

    // Frame size in canonical units. ProjectExtent first, then the clips' region
    // of definition (see frameExtent in ShapeData.cpp): hosts that leave
    // ProjectExtent at (0,0) used to make every shape vanish here.
    double ext[2] = { 0.0, 0.0 };
    frameExtent(effect, time, ext);

    OfxPropertySetHandle srcImg = nullptr, dstImg = nullptr;
    OfxStatus srcSt = gEffectHost->clipGetImage(srcClip, time, nullptr, &srcImg);
    OfxStatus dstSt = gEffectHost->clipGetImage(dstClip, time, nullptr, &dstImg);
    OfxStatus result = kOfxStatFailed;

    // Last resort: the output image's own bounds (pixels / render scale). If we
    // are rendering, this is a real frame size even when the host gave us none.
    if ((ext[0] <= 0.0 || ext[1] <= 0.0) && dstSt == kOfxStatOK && dstImg) {
        int db[4] = { 0, 0, 0, 0 };
        for (int i = 0; i < 4; ++i)
            gPropHost->propGetInt(dstImg, kOfxImagePropBounds, i, &db[i]);
        if (db[2] > db[0] && db[3] > db[1]) {
            ext[0] = (db[2] - db[0]) / rscale[0];
            ext[1] = (db[3] - db[1]) / rscale[1];
        }
    }

    // The shape: points from the slots (fractions of the frame), per-corner radii in outline order.
    std::vector<OfxPointD> pts;
    std::vector<double> cornerMul;
    {
        std::vector<int> renderSlots;
        readSlotPoints(paramSet, time, pts, &renderSlots);
        readCornerMultipliers(paramSet, time, renderSlots, cornerMul);
    }

    // A new effect shows a Triangle before any points exist: empty shape, dropdown on Triangle, nothing loaded yet.
    if (pts.empty() && ext[0] > 0.0 && ext[1] > 0.0) {
        int kindNow = 0, doneNow = 0;
        OfxParamHandle kh2 = nullptr, dh2 = nullptr;
        if (gParamHost->paramGetHandle(paramSet, pname::kShapeKind, &kh2, nullptr) == kOfxStatOK && kh2)
            gParamHost->paramGetValueAtTime(kh2, time, &kindNow);
        if (gParamHost->paramGetHandle(paramSet, pname::kShapeDone, &dh2, nullptr) == kOfxStatOK && dh2)
            gParamHost->paramGetValueAtTime(dh2, time, &doneNow);
        if (kindNow == 1 && doneNow == 0) {
            ShapeTemplate<OfxPointD> tt = makeTemplate<OfxPointD>(kTplTriangle, ext[1] / ext[0]);
            pts = tt.pts;
        }
    }

    // Units: fractions and percents become frame units. The render scale maps them to pixels.
    double feather = fp.feather;
    double offX = fp.offX, offY = fp.offY;
    double strokeW = fp.strokeW;
    if (ext[0] > 0.0 && ext[1] > 0.0) {
        for (OfxPointD &p : pts) { p.x *= ext[0]; p.y *= ext[1]; }
        offX    *= ext[0] / 100.0;   // Offset X / Y are percent of the frame
        offY    *= ext[1] / 100.0;
        feather *= ext[1] / 100.0;   // Feather is percent of the frame height
    } else {
        pts.clear();
    }
    strokeW *= ext[1] / 100.0;       // stroke width: percent of frame height
    const double opac = std::max(0.0, std::min(1.0, fp.opacity / 100.0));

    // Shape keyframes (shapes picked from the Shape dropdown with Auto Key on): two or more keys means
    // the shape is a blend of the two presets around this frame. Your own corner radius settings are not used then.
    TrackBlend trk;
    const bool trackMode = ext[0] > 0.0 && ext[1] > 0.0 && trackBlend(paramSet, time, ext[0], ext[1], trk);
    if (trackMode)
        pts = trk.a;

    // Scale (uniform Scale x Width/Height) and rotate around the frame center.
    const double sc  = (fp.scalePct  > 0.0) ? fp.scalePct / 100.0 : 1.0;
    const double scx = sc * ((fp.widthPct  > 0.0) ? fp.widthPct / 100.0 : 1.0);
    const double scy = sc * ((fp.heightPct > 0.0) ? fp.heightPct / 100.0 : 1.0);
    const double rotDeg = fp.rotDeg;
    const double rotRad = rotDeg * 3.14159265358979323846 / 180.0;
    const double rcos = std::cos(rotRad), rsin = std::sin(rotRad);
    const double ccx = ext[0] * 0.5, ccy = ext[1] * 0.5;
    auto transformShape = [&](std::vector<OfxPointD> &v) {
        if (scx == 1.0 && scy == 1.0 && rotDeg == 0.0)
            return;
        for (OfxPointD &p : v) {
            double dx = (p.x - ccx) * scx;
            double dy = (p.y - ccy) * scy;
            p.x = ccx + dx * rcos - dy * rsin;
            p.y = ccy + dx * rsin + dy * rcos;
        }
    };
    transformShape(pts);

    // Gradient: measured on the transformed polygon, before the corners are rounded.
    // The gradient angle turns together with the shape's Rotation.
    LinearGrad lg;
    prepareLinear(pts, fp.gradAngle + rotDeg, lg);
    // Radial, angular and diamond gradients (fill types 3, 4, 5 map to kinds 1, 2, 3).
    Grad g2;
    const bool otherGrad = fp.fillType >= kFillRadial && fp.fillType <= kFillDiamond;
    if (otherGrad)
        prepareGrad(fp.fillType - 2, pts, fp.gradAngle + rotDeg, g2);

    // Morph: blend shape A into shape B. The result is already rounded, so it skips the rounding below.
    //   Shape keyframes: A and B are the presets of the two neighbouring keys.
    //   Morph feature:   A is your shape, B is the "Morph to" preset.
    // B gets the same Scale and Rotation as A (Offset is applied per pixel for both).
    bool morphed = false;
    const double morphT = trackMode ? trk.t : 0.0;
    if (trackMode && !trk.hold && pts.size() >= 3 && ext[0] > 0.0 && ext[1] > 0.0) {
        std::vector<OfxPointD> bPts = trk.b;
        std::vector<double> radA = trk.ra, radB = trk.rb;
        transformShape(bPts);

        std::vector<OfxPointD> mo = morph::morphOutline(pts, radA, bPts, radB, morphT, false);
        if (mo.size() >= 3) {
            // The gradient follows the blend: its start and end slide from shape A's to shape B's.
            LinearGrad gb;
            prepareLinear(bPts, fp.gradAngle + rotDeg, gb);
            auto hiOf = [](const LinearGrad &g) { return g.minProj + (g.invRange > 0.0 ? 1.0 / g.invRange : 0.0); };
            const double lo = lg.minProj * (1.0 - morphT) + gb.minProj * morphT;
            const double hi = hiOf(lg) * (1.0 - morphT) + hiOf(gb) * morphT;
            lg.minProj = lo;
            lg.invRange = (hi - lo > 1e-9) ? 1.0 / (hi - lo) : 0.0;
            pts = mo;
            morphed = true;
            if (otherGrad)
                prepareGrad(fp.fillType - 2, pts, fp.gradAngle + rotDeg, g2);
        }
    }

    // Auto Key off with shape keyframes: the shape of the current key, rounded with its own radii.
    if (!morphed && trackMode && trk.hold && pts.size() >= 3 && trk.ra.size() == pts.size()) {
        pts = roundCornersSmooth(pts, 100.0, fp.cornerSmooth / 100.0, &trk.ra);
        morphed = true;   // skip the normal rounding below
    }

    // Corner radius: percent of frame height -> frame units, then round the transformed polygon.
    if (!morphed && (fp.cornerPct > 0.0 || !cornerMul.empty()) && pts.size() >= 3 && ext[1] > 0.0) {
        if (!cornerMul.empty()) {
            // Per-corner radius on: each value becomes that corner's own radius in frame units.
            // Base radius 100 makes every value the radius itself.
            for (double &m : cornerMul)
                m *= ext[1] / 100.0;
            pts = roundCornersSmooth(pts, 100.0, fp.cornerSmooth / 100.0, &cornerMul);
        } else {
            pts = roundCornersSmooth(pts, fp.cornerPct * ext[1] / 100.0, fp.cornerSmooth / 100.0);
        }
    }

    const float strokeOpac = (float) std::max(0.0, std::min(1.0, fp.strokeOpacity / 100.0));
    const float fillF[3]  = { (float) fp.fillRGB[0],  (float) fp.fillRGB[1],  (float) fp.fillRGB[2] };
    const float fill2F[3] = { (float) fp.fill2RGB[0], (float) fp.fill2RGB[1], (float) fp.fill2RGB[2] };

    if (srcSt == kOfxStatOK && dstSt == kOfxStatOK) {
        // Read the pixel pointer, bounds, row stride and depth of both images.
        void *srcData = nullptr, *dstData = nullptr;
        int srcB[4] = { 0, 0, 0, 0 }, dstB[4] = { 0, 0, 0, 0 };
        int srcRow = 0, dstRow = 0;
        char *srcDepth = nullptr, *dstDepth = nullptr;

        gPropHost->propGetPointer(srcImg, kOfxImagePropData, 0, &srcData);
        gPropHost->propGetPointer(dstImg, kOfxImagePropData, 0, &dstData);
        for (int i = 0; i < 4; ++i) {
            gPropHost->propGetInt(srcImg, kOfxImagePropBounds, i, &srcB[i]);
            gPropHost->propGetInt(dstImg, kOfxImagePropBounds, i, &dstB[i]);
        }
        gPropHost->propGetInt(srcImg, kOfxImagePropRowBytes, 0, &srcRow);
        gPropHost->propGetInt(dstImg, kOfxImagePropRowBytes, 0, &dstRow);
        gPropHost->propGetString(srcImg, kOfxImageEffectPropPixelDepth, 0, &srcDepth);
        gPropHost->propGetString(dstImg, kOfxImageEffectPropPixelDepth, 0, &dstDepth);

        // Bytes per pixel: 4 channels (RGBA) times the size of one channel.
        int bpp = 0;
        if (srcDepth && strcmp(srcDepth, kOfxBitDepthFloat) == 0) bpp = 16;
        else if (srcDepth && strcmp(srcDepth, kOfxBitDepthShort) == 0) bpp = 8;
        else if (srcDepth && strcmp(srcDepth, kOfxBitDepthByte) == 0) bpp = 4;

        // TEMP diagnostic: what does the source image look like? Logged once per change.
        {
            static int lastKey = -1;
            int key = (srcB[2] - srcB[0]) * 7 + (dstB[2] - dstB[0]) + bpp;
            if (key != lastKey && bpp == 16 && srcData && srcB[2] > srcB[0] && srcB[3] > srcB[1]) {
                lastKey = key;
                int cx = (srcB[0] + srcB[2]) / 2, cy = (srcB[1] + srcB[3]) / 2;
                const float *c = (const float *) ((const char *) srcData
                    + (std::ptrdiff_t)(cy - srcB[1]) * srcRow + (std::ptrdiff_t)(cx - srcB[0]) * 16);
                char dl[320];
                snprintf(dl, sizeof(dl),
                          "src bounds %d %d %d %d | dst bounds %d %d %d %d | window %d %d %d %d | src centre RGBA %.3f %.3f %.3f %.3f",
                          srcB[0], srcB[1], srcB[2], srcB[3], dstB[0], dstB[1], dstB[2], dstB[3],
                          win[0], win[1], win[2], win[3], c[0], c[1], c[2], c[3]);
                logLine(dl);
            }
        }

        // Work only where the render window and both buffers overlap.
        int x1 = std::max(win[0], std::max(srcB[0], dstB[0]));
        int y1 = std::max(win[1], std::max(srcB[1], dstB[1]));
        int x2 = std::min(win[2], std::min(srcB[2], dstB[2]));
        int y2 = std::min(win[3], std::min(srcB[3], dstB[3]));

        if (srcData && dstData && bpp > 0 && srcDepth && dstDepth && strcmp(srcDepth, dstDepth) == 0) {
            // Once per frame: the edge list. Once per row: the keep-amount and the edge distance.
            std::vector<PolyEdge> edges;
            preparePoly(pts, edges);
            const int rowCount = (x2 > x1) ? (x2 - x1) : 0;
            std::vector<float> maskRow((size_t) rowCount), distRow((size_t) rowCount);
            std::vector<unsigned char> insideRow((size_t) rowCount);
            const double strokeSoft = std::max(feather, 1.0 / rscale[0]);
            const double strokeBand = (strokeW > 0.0 && fp.viewMode != 1 && pts.size() >= 3)
                                      ? (fp.strokePos == 0 ? strokeW * 0.5 : strokeW) + strokeSoft * 0.5 : 0.0;
            for (int y = y1; y < y2; ++y) {
                if (rowCount > 0)
                    buildMaskRow(edges, (y + 0.5) / rscale[1] - offY, (x1 + 0.5) / rscale[0] - offX,
                                 1.0 / rscale[0], rowCount, feather, false, strokeBand,
                                 maskRow.data(), distRow.data(), insideRow.data());
                const char *s = (const char *) srcData
                    + (std::ptrdiff_t)(y - srcB[1]) * srcRow
                    + (std::ptrdiff_t)(x1 - srcB[0]) * bpp;
                char *d = (char *) dstData
                    + (std::ptrdiff_t)(y - dstB[1]) * dstRow
                    + (std::ptrdiff_t)(x1 - dstB[0]) * bpp;
                if (x2 > x1) {
                    // One premultiplied float pixel in, shaded pixel out. Shared by all
                    // three depths, so Byte/Short draw the real fill and stroke instead
                    // of the old leftover mask multiply (which just darkened the picture).
                    auto shadePixel = [&](float px[4], int x, int yy) {
                        // The fill is drawn over the picture (or alone on transparent).
                        // Fewer than 3 points = no shape yet, so nothing is covered.
                        float cover = (pts.size() >= 3) ? maskRow[(size_t) x] : 0.0f;
                        float colr[3] = { fillF[0], fillF[1], fillF[2] };
                        if (fp.fillType >= kFillLinear) {
                            double gpx = (x1 + x + 0.5) / rscale[0] - offX;
                            double gpy = (yy + 0.5) / rscale[1] - offY;
                            float gt = (fp.fillType == kFillLinear) ? linearT(lg, gpx, gpy) : gradT(g2, gpx, gpy);
                            mixColor(fillF, fill2F, gt, colr);
                        }
                        float out[4];
                        compositeFill(px, fp.bgMode == 0, fp.fillType, cover, (float) opac, colr, out);
                        px[0] = out[0]; px[1] = out[1]; px[2] = out[2]; px[3] = out[3];
                        if (strokeBand > 0.0 && distRow[(size_t) x] >= 0.0f) {
                            // Signed distance to the edge: positive inside the shape, negative outside.
                            double sdist = insideRow[(size_t) x] ? (double) distRow[(size_t) x] : -(double) distRow[(size_t) x];
                            // Middle of the stroke: 0 = on the edge, +w/2 = inside, -w/2 = outside.
                            double centre = (fp.strokePos == 1) ? strokeW * 0.5 : (fp.strokePos == 2) ? -strokeW * 0.5 : 0.0;
                            float sa = (float) std::max(0.0, std::min(1.0, 0.5 + (strokeW * 0.5 - std::fabs(sdist - centre)) / strokeSoft));
                            sa *= strokeOpac;
                            if (sa > 0.0f) {
                                px[0] = px[0] * (1.0f - sa) + (float) fp.strokeRGB[0] * sa;
                                px[1] = px[1] * (1.0f - sa) + (float) fp.strokeRGB[1] * sa;
                                px[2] = px[2] * (1.0f - sa) + (float) fp.strokeRGB[2] * sa;
                                px[3] = px[3] * (1.0f - sa) + sa;
                            }
                        }
                    };

                    if (bpp == 16) {
                        // Float RGBA, premultiplied.
                        const float *sp = (const float *) s;
                        float *dp = (float *) d;
                        for (int x = 0; x < x2 - x1; ++x) {
                            float px[4] = { sp[0], sp[1], sp[2], sp[3] };
                            shadePixel(px, x, y);
                            dp[0] = px[0]; dp[1] = px[1]; dp[2] = px[2]; dp[3] = px[3];
                            sp += 4;
                            dp += 4;
                        }
                    } else if (bpp == 8 || bpp == 4) {
                        // Short (0..65535) or Byte (0..255) RGBA, premultiplied: shade in
                        // float 0..1, then convert back. Same fill/stroke as the Float path.
                        const float scale = (bpp == 8) ? 65535.0f : 255.0f;
                        const float invScale = 1.0f / scale;
                        for (int x = 0; x < x2 - x1; ++x) {
                            float px[4];
                            if (bpp == 8) {
                                const unsigned short *sp = (const unsigned short *) s + (size_t) x * 4;
                                for (int c = 0; c < 4; ++c) px[c] = sp[c] * invScale;
                            } else {
                                const unsigned char *sp = (const unsigned char *) s + (size_t) x * 4;
                                for (int c = 0; c < 4; ++c) px[c] = sp[c] * invScale;
                            }
                            shadePixel(px, x, y);
                            for (int c = 0; c < 4; ++c) {
                                float v = std::max(0.0f, std::min(1.0f, px[c])) * scale + 0.5f;
                                if (bpp == 8)
                                    ((unsigned short *) d)[(size_t) x * 4 + c] = (unsigned short) v;
                                else
                                    ((unsigned char *) d)[(size_t) x * 4 + c] = (unsigned char) v;
                            }
                        }
                    } else {
                        // Unknown depth: plain copy.
                        memcpy(d, s, (size_t)(x2 - x1) * (size_t) bpp);
                    }
                }
            }
            result = kOfxStatOK;
        }
    }

    // Every image we fetched must be released before Render returns.
    if (srcSt == kOfxStatOK) gEffectHost->clipReleaseImage(srcImg);
    if (dstSt == kOfxStatOK) gEffectHost->clipReleaseImage(dstImg);
    return result;
}
