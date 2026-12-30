// Host.cpp
#include "Host.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Diagnostic log. Enabled for viewer/UI troubleshooting; set this to 0 to
// disable file output. BarryShape.log is written to TEMP (Resolve's own
// folders are usually not writable).
#ifndef OFX_DEBUG_LOG
#define OFX_DEBUG_LOG 1
#endif

OfxHost               *gHost       = nullptr;
OfxImageEffectSuiteV1 *gEffectHost = nullptr;
OfxPropertySuiteV1    *gPropHost   = nullptr;
OfxParameterSuiteV1   *gParamHost  = nullptr;
OfxInteractSuiteV1    *gInteractHost = nullptr;
OfxDrawSuiteV1        *gDrawHost   = nullptr;

#if OFX_DEBUG_LOG
namespace {

// TEMP on Windows / TMPDIR elsewhere, falling back to the working folder.
void logPath(char *buf, size_t size)
{
#if defined(_WIN32)
    const char *dir = std::getenv("TEMP");
    char sep = '\\';
#else
    const char *dir = std::getenv("TMPDIR");
    char sep = '/';
#endif
    if (dir && *dir) {
        // Avoid a doubled separator when the variable already ends with one.
        size_t len = std::strlen(dir);
        if (len > 0 && (dir[len - 1] == '/' || dir[len - 1] == '\\'))
            sep = '\0';
        if (sep)
            std::snprintf(buf, size, "%s%cBarryShape.log", dir, sep);
        else
            std::snprintf(buf, size, "%sBarryShape.log", dir);
    } else {
        std::snprintf(buf, size, "BarryShape.log");
    }
}

} // namespace
#endif

void logLine(const char *text)
{
#if OFX_DEBUG_LOG
    char path[512];
    logPath(path, sizeof(path));
    FILE *f = std::fopen(path, "a");
    if (f) {
        std::fprintf(f, "%s\n", text);
        std::fclose(f);
    }
#else
    (void) text;
#endif
}
