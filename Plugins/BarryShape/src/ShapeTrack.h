// ShapeTrack.h
// Pure bookkeeping for "shape keyframes": a list of (time, shape) pairs made when you pick a shape
// from the Shape dropdown with Auto Key on. No OpenFX types.
//
// The list is stored as text, "time:shape;time:shape;", sorted by time.
// shape is the number the Shape dropdown has (0 = Custom, 1 = Triangle ... 6 = Arrow).
#pragma once
#include <vector>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cmath>

struct TrackKey {
    double time;
    int    kind;
};

// Read "time:shape;time:shape;". Anything it cannot read is skipped. The result is sorted by time.
static inline std::vector<TrackKey> trackParse(const char *s)
{
    std::vector<TrackKey> out;
    while (s && *s) {
        char *end = nullptr;
        double t = strtod(s, &end);
        if (end == s) { ++s; continue; }
        s = end;
        if (*s != ':') continue;
        ++s;
        long k = strtol(s, &end, 10);
        if (end == s) continue;
        s = end;
        if (k >= 0 && k <= 1000)
            out.push_back(TrackKey{ t, (int) k });
        while (*s == ';' || *s == ' ') ++s;
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const TrackKey &a, const TrackKey &b) { return a.time < b.time; });
    return out;
}

static inline std::string trackFormat(const std::vector<TrackKey> &keys)
{
    std::string s;
    char buf[64];
    for (const TrackKey &k : keys) {
        snprintf(buf, sizeof(buf), "%.6f:%d;", k.time, k.kind);
        s += buf;
    }
    return s;
}

// Add a key. A key at (almost) the same time is replaced.
static inline void trackInsert(std::vector<TrackKey> &keys, double time, int kind)
{
    for (TrackKey &k : keys)
        if (std::fabs(k.time - time) < 1e-4) { k.kind = kind; return; }
    keys.push_back(TrackKey{ time, kind });
    std::stable_sort(keys.begin(), keys.end(),
                     [](const TrackKey &a, const TrackKey &b) { return a.time < b.time; });
}

// Which two keys surround `time`, and how far between them (0..1).
// Before the first key: a = b = first, f = 0. After the last: a = b = last, f = 0.
// Needs at least one key.
static inline void trackSegment(const std::vector<TrackKey> &keys, double time, int &a, int &b, double &f)
{
    const int n = (int) keys.size();
    a = b = 0;
    f = 0.0;
    if (n == 0)
        return;
    if (time <= keys[0].time) { a = b = 0; return; }
    if (time >= keys[n - 1].time) { a = b = n - 1; return; }
    for (int i = 0; i + 1 < n; ++i) {
        if (time >= keys[i].time && time < keys[i + 1].time) {
            a = i;
            b = i + 1;
            double span = keys[i + 1].time - keys[i].time;
            f = (span > 1e-9) ? (time - keys[i].time) / span : 0.0;
            f = std::max(0.0, std::min(1.0, f));
            return;
        }
    }
}
