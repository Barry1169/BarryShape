// ShapeTrackTest.cpp
// Standalone check of ShapeTrack.h. No OpenFX, no Resolve.
// Compile in the x64 Native Tools prompt:
//   cd /d D:\DavinciCoding\OpenfxProject\MyFirstPlugin\tests
//   cl /EHsc /std:c++17 ShapeTrackTest.cpp /Fe:ShapeTrackTest.exe
#include <cstdio>
#include <cmath>
#include "../src/ShapeTrack.h"

static int gFails = 0, gChecks = 0;
static void check(const char *name, bool ok)
{
    ++gChecks;
    if (!ok) { ++gFails; printf("FAIL %s\n", name); }
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

int main()
{
    // ---- parse and format ----
    {
        auto k = trackParse("1.000000:1;4.000000:4;");
        check("parse: two keys", k.size() == 2 && near(k[0].time, 1) && k[0].kind == 1 && near(k[1].time, 4) && k[1].kind == 4);
        check("parse: empty text", trackParse("").empty() && trackParse(nullptr).empty());
        check("parse: junk is skipped", trackParse("abc;;::;x:1;").empty());
        auto j = trackParse("5:2;junk;2:3;");
        check("parse: sorted by time, junk skipped", j.size() == 2 && near(j[0].time, 2) && j[0].kind == 3 && near(j[1].time, 5));
        auto bad = trackParse("1:-3;2:9999;3:2;4:0;");
        check("parse: shape numbers outside 0..1000 are dropped, 0 (Custom) is kept", bad.size() == 2 && bad[0].kind == 2 && bad[1].kind == 0);
        auto round = trackParse(trackFormat(k).c_str());
        check("format then parse gives the same keys", round.size() == 2 && near(round[1].time, 4) && round[1].kind == 4);
        auto frac = trackParse(trackFormat(trackParse("12.5:3;")).c_str());
        check("fractional times survive", frac.size() == 1 && near(frac[0].time, 12.5));
    }

    // ---- insert ----
    {
        std::vector<TrackKey> k;
        trackInsert(k, 10, 2);
        trackInsert(k, 4, 1);
        trackInsert(k, 20, 3);
        check("insert: kept sorted", k.size() == 3 && near(k[0].time, 4) && near(k[1].time, 10) && near(k[2].time, 20));
        trackInsert(k, 10.00001, 5);
        check("insert: same time replaces the shape", k.size() == 3 && k[1].kind == 5);
    }

    // ---- segment ----
    {
        std::vector<TrackKey> k = { { 10, 1 }, { 20, 4 }, { 40, 2 } };
        int a, b;
        double f;
        trackSegment(k, 0, a, b, f);
        check("segment: before the first key holds the first", a == 0 && b == 0 && f == 0.0);
        trackSegment(k, 10, a, b, f);
        check("segment: at the first key", a == 0 && b == 0 && f == 0.0);
        trackSegment(k, 15, a, b, f);
        check("segment: halfway between key 0 and 1", a == 0 && b == 1 && near(f, 0.5));
        trackSegment(k, 20, a, b, f);
        check("segment: exactly on the middle key starts the next piece", a == 1 && b == 2 && near(f, 0.0));
        trackSegment(k, 30, a, b, f);
        check("segment: halfway between key 1 and 2", a == 1 && b == 2 && near(f, 0.5));
        trackSegment(k, 40, a, b, f);
        check("segment: at the last key", a == 2 && b == 2 && f == 0.0);
        trackSegment(k, 99, a, b, f);
        check("segment: after the last key holds the last", a == 2 && b == 2 && f == 0.0);
        std::vector<TrackKey> one = { { 5, 3 } };
        trackSegment(one, 7, a, b, f);
        check("segment: one key", a == 0 && b == 0 && f == 0.0);
    }

    printf("%d checks, %d failures\n", gChecks, gFails);
    printf(gFails == 0 ? "ALL PASSED\n" : "SOME FAILED\n");
    return gFails == 0 ? 0 : 1;
}
