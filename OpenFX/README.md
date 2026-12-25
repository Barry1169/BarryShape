# OpenFX SDK (shared, not committed)

All plugins in this workspace share one OpenFX SDK checkout. The SDK is
third-party and is **not committed to this repo** (see `.gitignore`); only
the placeholder `SDK/.gitkeep` is tracked.

Place the SDK in **one** of these ways (CMake tries them in this order):

1. This folder, as `OpenFX/SDK/` — unpack/clone your existing download so
   that `OpenFX/SDK/include/ofxImageEffect.h` exists:

   ```
   git clone https://github.com/AcademySoftwareFoundation/openfx.git OpenFX/SDK
   ```

   (If you already have the SDK downloaded elsewhere, just copy/symlink it
   here — final layout:

   ```
   OpenFX/
   └── SDK/
       ├── include/     ofxImageEffect.h, ofxParam.h, ...
       └── Support/     (from the SDK checkout, if you unpacked the full tree)
   ```

2. Point CMake at your existing download:

   ```
   cmake -S . -B build -A x64 -DOFX_SDK_DIR=<path-to-your-openfx>
   ```

3. Legacy layout: an `openfx` folder next to this workspace folder
   (`<workspace>/../openfx`) — still recognised automatically.
