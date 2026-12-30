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

- **CMake 4.2+** for the Visual Studio 18 2026 generator (older CMake
  versions cannot generate that project)
- A C++ compiler — on Windows, **Visual Studio 2026** with
  "Desktop development with C++" (x64)
- The shared **OpenFX SDK**. In the workspace it lives in
  `<workspace>/OpenFX/SDK/` (see `<workspace>/OpenFX/README.md`), or point
  CMake at your existing download with `-DOFX_SDK_DIR=<path>` /
  the `OFX_SDK_DIR` environment variable. A legacy `openfx` folder next to
  the workspace/plugin folder is also still found automatically.

Windows VS2026 build (from the workspace root):

```
set OFX_SDK_DIR=C:\openfx
set BARRY_CMAKE_GENERATOR=Visual Studio 18 2026
cmake -S Plugins/BarryShape -B build -G "%BARRY_CMAKE_GENERATOR%" -A x64 -DOFX_SDK_DIR="%OFX_SDK_DIR%"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

`build-install.bat` in this folder uses those settings by default, runs the
standalone tests, stages the bundle, and installs it. Set
`BARRY_CMAKE_GENERATOR` to override the generator for another toolchain.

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
2. A green triangle appears. Pick another preset in the **Shape** dropdown.
   **Shape geometry** contains the existing Width, Height, Scale, and Rotation
   parameters for every preset; Circle/Heart/Star retain their Corner radius
   controls, and **Custom** also exposes the existing point controls.
3. Use the viewer's **Figma-style transform controls**:
   - Click a shape to select it; drag inside it (or its center handle) to move it.
     Hold **Shift** to constrain movement to the dominant screen axis.
   - Drag a corner or side handle to resize. **Shift** or **Lock proportions**
     keeps a corner resize proportional.
   - Drag the rotation handle to rotate around the shape's bounding-box center.
     Hold **Shift** to snap to 15-degree increments.
   - The viewer includes four working controls in one row at the viewer’s
     lower-left: **RESIZE**, **CROP**, **ADD PT**, and **GUIDES**.
     **CROP** enables independent edge dragging; the old hidden Edge parameter
     remains for saved-project compatibility but has no separate toolbar button.
     **ADD PT** shows a yellow hover marker at the exact edge point that will be
     inserted. **LOCK proportions** and **Show button names** remain Inspector options.
     The panel keeps a constant screen size and stable position while the
     viewer zooms or pans; drawing and pointer hit-testing use the same
     rectangles. It uses the same V1 OpenGL overlay path as BarryBgRemover and
     has an opaque dark background. Controller size/opacity adjust its
     appearance, and **Show button names** switches between full names and
     compact labels. The legacy position value remains readable for saved-project
     compatibility but is ignored; the toolbar is always viewer-fixed when a
     compatible GL viewport is available (otherwise it uses the image-corner
     fallback).

   Resize updates Width/Height and Rotation through the same parameters as the
   Inspector, preserving existing keys and saved settings. The Inspector's
   **Resize mode**, **Crop mode**, **Add-point mode**, **Lock proportions**, and
   **Show viewer handles** controls retain the editing behaviour. **Crop** drags
   one edge independently; for a rectangle, the top edge moves without moving
   the bottom edge. Crop and Add Point are mutually exclusive in the viewer.
   **Add-point mode** is off by default for new effects and
   enables the advanced vertex tools plus edge insertion. Turn **Resize mode**
   off or enable **Add-point mode** in the Inspector when you want to drag
   individual vertices. Alt-delete remains available on Windows. For the legacy
   append-a-point action, use **Shift+click empty canvas** while Add Point is
   enabled; a plain empty-canvas click no longer changes the polygon. Existing
   projects keep their saved mode values.
4. Adjust Fill/Stroke/Corner radius/Transform in the Inspector.
   Keyframe the Shape dropdown (Auto Key on) to morph between presets.

## Windows build with an external OpenFX SDK

From an **x64 Native Tools Command Prompt for VS 2022**, these commands use
`D:\DavinciWorkspace\BarryStroke\DaVinciPlugins` as the workspace and
`D:\DavinciWorkspace\openfx` as the SDK checkout:

```bat
set "WORKSPACE=D:\DavinciWorkspace\BarryStroke\DaVinciPlugins"
set "OFX_SDK_DIR=D:\DavinciWorkspace\openfx"
set "BARRY_CMAKE_GENERATOR=Visual Studio 17 2022"
cd /d "%WORKSPACE%\Plugins\BarryShape"
dir "%OFX_SDK_DIR%\include\ofxImageEffect.h"
build-install.bat
```

Do not run the installer if the `dir` command cannot find that header. The
standalone script configures an x64 Release build, runs the tests, stages the
bundle, and installs it under `%CommonProgramFiles%\OFX\Plugins` (normally
`C:\Program Files\Common Files\OFX\Plugins`). Restart DaVinci Resolve after
installation. If you use Visual Studio 2026 instead, leave
`BARRY_CMAKE_GENERATOR` unset and use CMake 4.2 or newer, as required by that
script.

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
- UI and host diagnostic logging is enabled by default. Rebuild/reinstall,
  restart Resolve, reproduce the viewer issue, then look for `BarryShape.log`
  in your `%TEMP%` folder. Entries prefixed `ui:` cover selection, drawing,
  viewport anchoring, and toolbar hit-testing. Set `OFX_DEBUG_LOG` to `0` in
  `src/Host.cpp` and rebuild to disable file output.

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
