// PixelRowsTest.cpp
// Standalone check of the Short and Byte pixel maths. No OpenFX, no Resolve.
#include <cstdio>
#include <cstdlib>
#include "../src/PixelRows.h"

static int gFails = 0;

// Compare with a tolerance of 1: float rounding can land on either side of .5.
static void check(const char *name, int got, int want)
{
    bool ok = std::abs(got - want) <= 1;
    printf("%s %-34s got %5d  want %5d\n", ok ? "PASS" : "FAIL", name, got, want);
    if (!ok) ++gFails;
}

int main()
{
    // ---- Short: one pixel R=65535 G=0 B=32768 A=65535 ----
    const unsigned short s[4] = { 65535, 0, 32768, 65535 };
    unsigned short d[4];
    float m;

    m = 1.0f;   processRowShort(s, d, 1, &m);   // keep all: unchanged
    check("short mask1 R", d[0], 65535);
    check("short mask1 G", d[1], 0);
    check("short mask1 B", d[2], 32768);
    check("short mask1 A", d[3], 65535);

    m = 0.25f;  processRowShort(s, d, 1, &m);   // quarter mask scales all four channels
    check("short mask0.25 R", d[0], 16384);
    check("short mask0.25 G", d[1], 0);
    check("short mask0.25 B", d[2], 8192);
    check("short mask0.25 A", d[3], 16384);

    m = 0.5f;   processRowShort(s, d, 1, &m);   // half mask
    check("short mask0.5 R", d[0], 32768);
    check("short mask0.5 A", d[3], 32768);

    m = 0.0f;   processRowShort(s, d, 1, &m);   // mask 0 cuts everything
    check("short mask0 R", d[0], 0);
    check("short mask0 A", d[3], 0);

    // ---- Byte: one pixel R=255 G=0 B=128 A=255 ----
    const unsigned char bs[4] = { 255, 0, 128, 255 };
    unsigned char bd[4];

    m = 1.0f;   processRowByte(bs, bd, 1, &m);
    check("byte mask1 R", bd[0], 255);
    check("byte mask1 B", bd[2], 128);

    m = 0.25f;  processRowByte(bs, bd, 1, &m);
    check("byte mask0.25 R", bd[0], 64);
    check("byte mask0.25 G", bd[1], 0);
    check("byte mask0.25 B", bd[2], 32);
    check("byte mask0.25 A", bd[3], 64);

    m = 0.5f;   processRowByte(bs, bd, 1, &m);
    check("byte mask0.5 R", bd[0], 128);
    check("byte mask0.5 A", bd[3], 128);

    m = 0.0f;   processRowByte(bs, bd, 1, &m);
    check("byte mask0 A", bd[3], 0);

    // ---- Two pixels in one row: the pointers must advance by 4 ----
    const unsigned char two[8] = { 255, 255, 255, 255,   0, 0, 0, 255 };
    unsigned char two_d[8];
    const float masks[2] = { 1.0f, 0.0f };
    processRowByte(two, two_d, 2, masks);
    check("byte row px0 R (kept)", two_d[0], 255);
    check("byte row px1 A (cut)",  two_d[7], 0);

    printf("\n%s (%d failure%s)\n", gFails == 0 ? "ALL PASSED" : "SOME FAILED",
           gFails, gFails == 1 ? "" : "s");
    return gFails == 0 ? 0 : 1;
}