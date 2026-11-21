// GradientKindsTest.cpp
// Standalone check of the radial, angular and diamond gradients in Gradient.h. No OpenFX, no Resolve.
// Compile in the x64 Native Tools prompt:
//   cd /d D:\DavinciCoding\OpenfxProject\MyFirstPlugin\tests
//   cl /EHsc /std:c++17 GradientKindsTest.cpp /Fe:GradientKindsTest.exe
#include <cstdio>
#include <cmath>
#include <vector>
#include "../src/Gradient.h"

struct Pt { double x, y; };

static int gFails = 0, gChecks = 0;
static void check(const char *name, bool ok)
{
    ++gChecks;
    if (!ok) { ++gFails; printf("FAIL %s\n", name); }
}
static bool near(double a, double b, double tol = 1e-5) { return std::fabs(a - b) <= tol; }

int main()
{
    // A 400 x 200 rectangle with its centre at (500, 300).
    std::vector<Pt> rect = { { 300, 200 }, { 700, 200 }, { 700, 400 }, { 300, 400 } };

    // ---- radial ----
    {
        Grad g;
        prepareGrad(kGradRadial, rect, 0.0, g);
        check("radial: centre is the bounding box centre", near(g.cx, 500) && near(g.cy, 300));
        check("radial: t = 0 at the centre", near(gradT(g, 500, 300), 0.0));
        check("radial: t = 1 at the farthest corner", near(gradT(g, 700, 400), 1.0));
        double a = gradT(g, 550, 300), b = gradT(g, 600, 300);
        check("radial: grows with distance", a > 0.0 && b > a && b < 1.0);
        check("radial: same distance, same t", near(gradT(g, 600, 300), gradT(g, 400, 300)) && near(gradT(g, 500, 400), gradT(g, 500, 200)));
        check("radial: clamps outside", near(gradT(g, 5000, 5000), 1.0));
    }

    // ---- angular ----
    {
        Grad g;
        prepareGrad(kGradAngular, rect, 0.0, g);
        check("angular: t = 0 just after the start angle (to the right)", gradT(g, 600, 300 + 0.001) < 0.001);
        check("angular: t = 0.25 straight up (counter-clockwise, y up)", near(gradT(g, 500, 400), 0.25));
        check("angular: t = 0.5 to the left", near(gradT(g, 400, 300), 0.5));
        check("angular: t = 0.75 straight down", near(gradT(g, 500, 200), 0.75));
        check("angular: just before the seam is almost 1", gradT(g, 600, 300 - 0.001) > 0.999);

        Grad g90;
        prepareGrad(kGradAngular, rect, 90.0, g90);
        check("angular 90: the start is straight up", gradT(g90, 500, 400 + 0.0) < 0.001 || gradT(g90, 500, 400) > 0.999);
        check("angular 90: left is a quarter turn on", near(gradT(g90, 400, 300), 0.25));
        check("angular: centre gives 0", near(gradT(g, 500, 300), 0.0));
    }

    // ---- diamond ----
    {
        Grad g;
        prepareGrad(kGradDiamond, rect, 0.0, g);
        check("diamond: t = 0 at the centre", near(gradT(g, 500, 300), 0.0));
        check("diamond: t = 1 at the corners", near(gradT(g, 700, 400), 1.0) && near(gradT(g, 300, 200), 1.0));
        // Half-way along the long axis is half-way in "diamond distance" : |u|/hu = 0.5, so t = 0.25.
        check("diamond: halfway along the long axis", near(gradT(g, 600, 300), 0.25));
        check("diamond: halfway along the short axis", near(gradT(g, 500, 350), 0.25));
        check("diamond: lines of equal colour are diamonds", near(gradT(g, 600, 300), gradT(g, 550, 325)));
        check("diamond: symmetric", near(gradT(g, 600, 350), gradT(g, 400, 250)));

        // Turned by 90 degrees the long and short axes swap roles.
        Grad g90;
        prepareGrad(kGradDiamond, rect, 90.0, g90);
        check("diamond 90: still 0 at the centre and 1 at the corners",
              near(gradT(g90, 500, 300), 0.0) && near(gradT(g90, 700, 400), 1.0));
    }

    // ---- follows the shape: move and scale it, the gradient follows ----
    {
        std::vector<Pt> moved, scaled;
        for (const Pt &p : rect) { moved.push_back({ p.x + 1000, p.y - 50 }); scaled.push_back({ 500 + (p.x - 500) * 2, 300 + (p.y - 300) * 2 }); }
        for (int kind = kGradRadial; kind <= kGradDiamond; ++kind) {
            Grad a, b, c;
            prepareGrad(kind, rect, 30.0, a);
            prepareGrad(kind, moved, 30.0, b);
            prepareGrad(kind, scaled, 30.0, c);
            bool ok = near(gradT(a, 650, 330), gradT(b, 1650, 280)) && near(gradT(a, 650, 330), gradT(c, 800, 360));
            char nm[64]; sprintf(nm, "kind %d follows a move and a scale", kind);
            check(nm, ok);
        }
    }

    // ---- bad input ----
    {
        std::vector<Pt> none;
        Grad g;
        prepareGrad(kGradDiamond, none, 0.0, g);
        check("empty shape: no crash, t is finite", std::isfinite(gradT(g, 1, 1)));
        std::vector<Pt> dot = { { 5, 5 }, { 5, 5 }, { 5, 5 } };
        for (int kind = kGradRadial; kind <= kGradDiamond; ++kind) {
            prepareGrad(kind, dot, 0.0, g);
            check("one-point shape: finite", std::isfinite(gradT(g, 6, 6)));
        }
    }

    printf("%d checks, %d failures\n", gChecks, gFails);
    printf(gFails == 0 ? "ALL PASSED\n" : "SOME FAILED\n");
    return gFails == 0 ? 0 : 1;
}
