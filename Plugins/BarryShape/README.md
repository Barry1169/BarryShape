# BarryShape

An editable, keyframeable polygon shape layer for **DaVinci Resolve**,
built as an OpenFX (OFX) image-effect plugin. Drop it on a clip and you get
a shape (triangle by default) with fill/gradient, stroke, corner radius,
feather, transform, per-corner radii, presets (triangle, rectangle, circle,
star, heart, arrow) and shape-keyframe morphing.

This folder (`Plugins/BarryShape/`) is one plugin inside the
**DaVinciPlugins** workspace. It builds both as part of the workspace
(recommended — see the root `README.md`) and standalone.

## Build

You need:

- **CMake** 3.15+
- A C++ compiler — on Windows, **Visual Studio 2022** with
  "Desktop development with C++" (x64)
- The shared **OpenFX SDK**. In the workspace it lives in
  `<workspace>/OpenFX/SDK/` (see `<workspace>/OpenFX/README.md`), or point
  CMake at your existing download with `-DOFX_SDK_DIR=<path>` /
  the `OFX_SDK_DIR` environment variable. A legacy `openfx` folder next to
  the workspace/plugin folder is also still found automatically.

Workspace build (from the workspace root, builds BarryShape):

```
cmake -S . -B build -A x64        # Windows/MSVC; drop -A x64 elsewhere
cmake --build build --config Release
ctest --test-dir build            # standalone maths tests (no Resolve needed)
```

Standalone build (only this plugin, from anywhere):

```
cmake -S Plugins/BarryShape -B build-barry -A x64   (from the workspace root)
cmake --build build-barry --config Release
```

64-bit is mandatory — Resolve and other current OFX hosts are 64-bit and
silently ignore 32-bit plugins.

The build stages a ready-to-install plugin bundle:

```
build/bundle/BarryShape.ofx.bundle/
    Contents/Info.plist
    Contents/Win64/BarryShape.ofx        (Contents/MacOS or Contents/Linux elsewhere)
```

(`build/` is the build folder you configured — the workspace root build
folder, or the standalone one above.)

## Install

Windows: run `build-install.bat` in the **workspace root** (builds all
enabled plugins) or the copy in **this folder** (builds only BarryShape).
Either way it configures (if needed), builds Release, and copies the bundle
to `%CommonProgramFiles%\OFX\Plugins\BarryShape.ofx.bundle`
(`C:\Program Files\Common Files\OFX\Plugins\...`).
Override with the `OFX_PLUGIN_DIR` environment variable.

Manually, copy `BarryShape.ofx.bundle` into your host's OFX Plugins folder:

| Host/OS | Folder |
| --- | --- |
| Resolve / Windows | `C:\Program Files\Common Files\OFX\Plugins\` |
| Resolve / macOS | `/Library/OFX/Plugins/` (or `~/Library/OFX/Plugins/`) |
| Linux (Resolve/Nuke) | `/usr/OFX/Plugins/` (or `~/.local/OFX/Plugins/`) |

**Restart the host after installing.** Resolve (and most OFX hosts) scan
for plugins only at startup, so a plugin installed while Resolve is running
will not appear until you quit and relaunch it.

## Use

1. In Resolve's **Effects** library open **OFX > BarryOFXPlugin** and drag
   **BarryShape** onto a clip (or use it as a node effect in Fusion).
2. A green triangle appears. Pick another preset in the **Shape** dropdown,
   or switch it to **Custom** and click in the viewer to add points
   (click a point and drag to move it; Alt-click a point to delete it —
   Windows; in Resolve, edit the raw points under **Points (advanced)**).
3. Adjust Fill/Stroke/Corner radius/Transform in the Inspector.
   Keyframe the Shape dropdown (Auto Key on) to morph between presets.

## Troubleshooting

**BarryShape does not appear in Resolve at all**

- Restart Resolve after installing (see above).
- Check the bundle layout really is
  `BarryShape.ofx.bundle\Contents\Win64\BarryShape.ofx` **plus**
  `Contents\Info.plist` — a bare `.ofx` file dropped in the Plugins folder
  is ignored.
- Make sure you built **64-bit** (`-A x64` on Windows) and picked up the
  newest build: delete any older `BarryShape.ofx.bundle` in the Plugins
  folder before re-installing.
- Run `build-install.bat` instead of copying files by hand; it derives
  every path from its own location.

**It appears but draws nothing**

- A new effect shows a triangle — if you cleared the shape, re-pick one in
  the Shape dropdown.
- Turn on the debug log to see what the host reports: set `OFX_DEBUG_LOG`
  to `1` in `src/Host.cpp`, rebuild/reinstall, restart Resolve, then look
  for `BarryShape.log` in your `%TEMP%` folder.

**Build errors**

- *"OpenFX SDK not found"* — put the SDK in `<workspace>/OpenFX/SDK/` or
  pass `-DOFX_SDK_DIR=<path>` (see `<workspace>/OpenFX/README.md`).
- *"must be built as 64-bit"* — reconfigure with `-A x64` (Windows).

## Layout (relative to this folder)

| File | What it does |
| --- | --- |
| `src/Plugin.cpp` | Plugin identity (`OfxGetPlugin`) and action dispatch |
| `src/Inspector.cpp` | Parameter definitions and show/hide logic |
| `src/Overlay.cpp` | Viewer overlay (draw, click, drag) |
| `src/ShapeData.cpp` | Points/order/presets storage, frame-size lookup |
| `src/FrameParams.cpp` | Reads all plain parameters once per frame |
| `src/Render.cpp` | The per-pixel render loop |
| `src/*.h` (Fill, Gradient, Rounding, Morph, MaskRow, …) | Pure maths, no OpenFX types — covered by `tests/` |
| `resources/Info.plist.in` | Bundle `Info.plist` template |
| `build-install.bat` | Windows one-click standalone build + install |
| `CMakeLists.txt` | Thin wrapper: prefixed tests + SDK lookup + one `barry_add_plugin(BarryShape ...)` call (`Shared/cmake/BarryPlugin.cmake` defines the target and stages the bundle) |


## Simple single-folder install (for users who only want BarryShape)

This `BarryShape` folder is **self-contained** - it does not need the
rest of the DaVinciPlugins workspace:

1. Copy this one folder anywhere (or unzip a release zip of it).
2. Paste the OpenFX SDK into this folder's `SDK\` subfolder, so that
   `SDK\include\ofxImageEffect.h` exists (see `SDK\README.md`).
   Only this one step is manual; everything else is automatic.
3. Double-click `build-install.bat` (needs Visual Studio 2022 with
   "Desktop development with C++" and CMake, as in the workspace README).
4. Restart DaVinci Resolve; BarryShape appears under
   Effects > Open FX > BarryOFXPlugin.

Maintainers publish that single folder with `make-simple-package.bat`
in the workspace root: it zips `Plugins\BarryShape\` (the package's
home) into `Distribution\BarryShape.zip`.
