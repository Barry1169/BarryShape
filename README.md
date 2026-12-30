# DaVinciPlugins

Workspace for Barry's DaVinci Resolve **OpenFX plugins**, sharing one
OpenFX SDK. Currently implemented: **BarryShape**.

```
DaVinciPlugins/
|
+-- OpenFX/
|   +-- README.md               external SDK setup (SDK is not stored here)
|
+-- Plugins/
|   +-- BarryShape/              implemented plugin
|   |   +-- src/
|   |   +-- resources/           Info.plist.in
|   |   +-- tests/
|   |   +-- CMakeLists.txt       builds standalone and in the workspace
|   |   +-- build-install.bat    standalone build + install
|   |   +-- README.md
|
+-- Shared/
|   +-- cmake/                       shared CMake helpers
|   +-- README.md
|
+-- build/                       generated (git-ignored)
+-- Distribution/                packaged bundles for release (git-ignored
|                                except README.md)
+-- CMakeLists.txt               workspace build; enables BarryShape only
+-- build-install.bat            build all enabled plugins + install BarryShape
+-- .gitignore
+-- README.md
```

## Prerequisites

- **Visual Studio 2022** with "Desktop development with C++" (x64), and
  **CMake** 3.15+ (on Windows, use the "x64 Native Tools Command Prompt
  for VS 2022", or pass `-G "Visual Studio 17 2022" -A x64`).
- **OpenFX SDK** — set `OFX_SDK_DIR` to your SDK checkout. For this Windows
  layout, use `D:\DavinciWorkspace\openfx` with
  `include\ofxImageEffect.h`. The SDK is not stored in this repository.

## Build (Visual Studio 2022)

From the workspace root, in an x64 Native Tools prompt (or any prompt with
`cmake` in PATH):

```bat
set "OFX_SDK_DIR=D:\DavinciWorkspace\openfx"
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

This generates a Visual Studio solution in `build/` (`DaVinciPlugins.sln`)
with the **BarryShape** project (plus its maths tests). Each build stages:

```
build/bundle/BarryShape.ofx.bundle/
    Contents/Info.plist
    Contents/Win64/BarryShape.ofx
```

## Install in DaVinci Resolve

From the repository root in the same x64 prompt:

```bat
set "OFX_SDK_DIR=D:\DavinciWorkspace\openfx"
build-install.bat
ctest --test-dir build -C Release --output-on-failure
```

Restart Resolve, then open **Effects → OFX → BarryOFXPlugin**.

## Building one plugin standalone

Every plugin keeps its own `CMakeLists.txt` and can be configured on its
own (same SDK lookup, same staged bundle under its build folder):

```
cmake -S Plugins/BarryShape -B build-barry -A x64
cmake --build build-barry --config Release
```

`Plugins/BarryShape/build-install.bat` does this plus the install step.

## Adding a new plugin

Full guide (the BarryShape pattern + everything a new plugin can
reuse from the shared layer): **[docs/ADDING-A-PLUGIN.md](docs/ADDING-A-PLUGIN.md)**.
In short: one folder per plugin under `Plugins/<Name>/` with its own
`src/`, prefixed test targets and a unique plugin ID, reusing the
shared OpenFX SDK, `Shared/cmake/` helpers (`barry_find_openfx_sdk`,
`barry_add_plugin`), the root build/install script and `Distribution/`.

1. Create `Plugins/<Name>/` following the BarryShape layout
   (`src/`, `resources/Info.plist.in`, `CMakeLists.txt`, `README.md`).
   The plugin `CMakeLists.txt` must work both standalone and via
   `add_subdirectory()` — copy BarryShape's structure: SDK lookup via
   `Shared/cmake/BarryOpenFXSDK.cmake`, the plugin target via one
   `barry_add_plugin(<Name> VERSION 1.0.0 SOURCES ...)` call
   (`Shared/cmake/BarryPlugin.cmake` — do not copy target/bundle logic
   per plugin), and test targets prefixed with the plugin name
   (`<Name><something>Test`) so they cannot collide in a workspace build.
2. Enable it in workspace builds (nothing else changes):

   ```
   cmake -S . -B build -A x64 -DBARRY_ENABLED_PLUGINS="BarryShape;<Name>"
   cmake --build build --config Release
   ```

   (`BARRY_ENABLED_PLUGINS` in the root `CMakeLists.txt` defaults to
   `BarryShape` only; other plugins join by adding their folder under
   `Plugins/` and enabling them here — see docs/ADDING-A-PLUGIN.md.)

## Notes / status

- Shared CMake and installer logic stays in one place; plugin-specific
  behaviour remains under `Plugins/BarryShape`.
- Plugin target/bundle logic lives once in
  `Shared/cmake/BarryPlugin.cmake` (`barry_add_plugin()`); per-plugin
  `CMakeLists.txt` files stay short and cannot drift apart. The root
  `build-install.bat` installs every staged bundle in `build/bundle/`,
  so enabling a new plugin needs no script change.
- In a workspace build, one broken plugin fails the overall build step;
  build just one target (`cmake --build build --target BarryShape`),
  drop it from `BARRY_ENABLED_PLUGINS`, or use its standalone build.
- Build outputs/bundles and local ZIP/patch delivery artifacts are git-ignored;
  the OpenFX SDK remains external to this repository.
