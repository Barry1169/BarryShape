// PixelRows.h
// Pure pixel maths for one row of RGBA pixels. No OpenFX types, so a
// standalone test program can include it.
#pragma once

// 16-bit RGBA. mask[i] is the keep-amount (0..1) for pixel i.
// R, G, B and alpha are all multiplied by it (premultiplied output).
// Assumes channels use the full range 0..65535 (unverified).
static void processRowShort(const unsigned short *sp, unsigned short *dp,
                            int count, const float *mask)
{
    for (int x = 0; x < count; ++x) {
        float a = mask[x];
        for (int c = 0; c < 4; ++c) {
            float v = sp[c] / 65535.0f;
            dp[c] = (unsigned short)(v * a * 65535.0f + 0.5f);
        }
        sp += 4;
        dp += 4;
    }
}

// 8-bit RGBA, channels 0..255.
static void processRowByte(const unsigned char *sp, unsigned char *dp,
                           int count, const float *mask)
{
    for (int x = 0; x < count; ++x) {
        float a = mask[x];
        for (int c = 0; c < 4; ++c) {
            float v = sp[c] / 255.0f;
            dp[c] = (unsigned char)(v * a * 255.0f + 0.5f);
        }
        sp += 4;
        dp += 4;
    }
}