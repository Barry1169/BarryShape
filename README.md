# BarryShape

An editable, keyframeable polygon shape layer for **DaVinci Resolve**,
built as an OpenFX (OFX) image-effect plugin. Drop it on a clip and you get
a shape (triangle by default) with fill/gradient, stroke, corner radius,
feather, transform, per-corner radii, presets (triangle, rectangle, circle,
star, heart, arrow) and shape-keyframe morphing.

## Build

You need:

- **CMake** 3.15+
- A C++ compiler — on Windows, **Visual Studio 2022** with
  "Desktop development with C++" (x64)
- The **OpenFX SDK headers**. Clone them next to this repo:

  ```
  git clone https://github.com/AcademySoftwareFoundation/openfx.git openfx
  ```

  (i.e. this repo at `...\BarryShape\` and the SDK at `...\openfx\`), or
  point CMake at an SDK elsewhere with `-DOFX_SDK_DIR=<path>` /
  the `OFX_SDK_DIR` environment variable.

Then configure and build (64-bit is mandatory — Resolve and other current
OFX hosts are 64-bit and silently ignore 32-bit plugins):

```
cmake -S . -B build -A x64        # Windows/MSVC; drop -A x64 elsewhere
cmake --build build --config Release
```

Running:

```
ctest --test-dir build            # standalone maths tests (no Resolve needed)
```

The build stages a ready-to-install plugin bundle:

```
build/bundle/BarryShape.ofx.bundle/
    Contents/Info.plist
    Contents/Win64/BarryShape.ofx        (Contents/MacOS or Contents/Linux elsewhere)
```

## Install

Windows, from this folder:

```
build-install.bat
```

That configures (if needed), builds Release, and copies the bundle to
`%CommonProgramFiles%\OFX\Plugins\BarryShape.ofx.bundle`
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
- Run `build-install.bat` in this repo instead of copying files by hand;
  it derives every path from its own location.

**It appears but draws nothing**

- A new effect shows a triangle — if you cleared the shape, re-pick one in
  the Shape dropdown.
- Turn on the debug log to see what the host reports: set `OFX_DEBUG_LOG`
  to `1` in `src/Host.cpp`, rebuild/reinstall, restart Resolve, then look
  for `BarryShape.log` in your `%TEMP%` folder.

**Build errors**

- *"OpenFX SDK headers not found"* — clone the SDK as above or pass
  `-DOFX_SDK_DIR=<path>`.
- *"must be built as 64-bit"* — reconfigure with `-A x64` (Windows).

## Layout

| File | What it does |
| --- | --- |
| `src/Plugin.cpp` | Plugin identity (`OfxGetPlugin`) and action dispatch |
| `src/Inspector.cpp` | Parameter definitions and show/hide logic |
| `src/Overlay.cpp` | Viewer overlay (draw, click, drag) |
| `src/ShapeData.cpp` | Points/order/presets storage, frame-size lookup |
| `src/FrameParams.cpp` | Reads all plain parameters once per frame |
| `src/Render.cpp` | The per-pixel render loop |
| `src/*.h` (Fill, Gradient, Rounding, Morph, MaskRow, …) | Pure maths, no OpenFX types — covered by `tests/` |
| `packaging/Info.plist.in` | Bundle `Info.plist` template |
| `build-install.bat` | Windows one-click build + install |
