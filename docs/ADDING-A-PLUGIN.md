# Adding a new plugin — the BarryShape pattern

This workspace is built so a new plugin reuses the shared infrastructure
and only writes what is unique to itself. BarryShape is the reference
implementation: copy its **layout and wiring**, not its feature code.

## 1. The pattern (per-plugin folder layout)

```
Plugins/<Name>/
├── CMakeLists.txt          ← short: maths tests + ONE barry_add_plugin() call
├── build-install.bat       ← standalone build+install (copy BarryShape's)
├── README.md
├── resources/
│   └── Info.plist.in       ← bundle Info.plist template (copy BarryShape's)
├── src/
│   ├── Plugin.cpp          ← OFX entry point + Describe/DescribeInContext
│   ├── Host.cpp/.h         ← OFX suite handles (param/prop/effect/draw suites)
│   ├── Inspector.cpp/.h    ← parameter definitions (grouped, one-liners)
│   ├── FrameParams.cpp/.h  ← plain params read once per frame
│   ├── Render.cpp/.h       ← the effect's image rendering
│   └── …                   ← feature code (e.g. BarryShape: Overlay, ShapeData)
└── tests/
    └── <Name>SomethingTest.cpp   ← prefixed test target names, always
```

Rules that keep plugins from colliding:

- **Private `src/`**: headers like `Host.h`/`FrameParams.h` exist per
  plugin with different contents. Never add another plugin's `src/` to
  your include path — each target includes only its own `src/` and the SDK.
- **Prefixed target names**: every CMake target/test starts with the
  plugin name (`<Name>…Test`). Target names are global across the
  workspace build; unprefixed names collide eventually.
- **Unique identities**: plugin ID (`com.BarryOFXPlugin.<Name>` — the
  default bundle identifier in `barry_add_plugin()` derives from the
  folder/target name) and bundle folder `<Name>.ofx.bundle`.
- **Works both ways**: the plugin `CMakeLists.txt` must build standalone
  (`cmake -S Plugins/<Name>`) *and* via the root `add_subdirectory()`.
  BarryShape's file shows how (project() only when top-level, SDK helper
  included only if the function is not already defined).

## 2. Shared things every plugin can use (do not copy these)

| Shared thing | Where | What you get |
|---|---|---|
| OpenFX SDK (one copy) | `OpenFX/SDK/` | Single SDK checkout for all plugins; resolved via `-DOFX_SDK_DIR` / `OFX_SDK_DIR` env / `OpenFX/SDK` |
| SDK lookup | `Shared/cmake/BarryOpenFXSDK.cmake` → `barry_find_openfx_sdk(<candidates…>)` | Sets `OFX_SDK_DIR`, fails with instructions if missing |
| Plugin target + bundle staging | `Shared/cmake/BarryPlugin.cmake` → `barry_add_plugin(<Name> VERSION … SOURCES …)` | 64-bit guard, static MSVC runtime, `<build>/bundle/<Name>.ofx.bundle/` with `Info.plist` + binary |
| Workspace build switch | Root `CMakeLists.txt` → `BARRY_ENABLED_PLUGINS` | Enable/disable plugins per build; defaults to `BarryShape` |
| Build + install everything | Root `build-install.bat` | Builds all enabled plugins, installs every staged bundle — no script edits per plugin |
| Build output staging | `build/bundle/<Name>.ofx.bundle/` | Per-plugin subfolders, no name collisions |
| Publishing | `Distribution/` | Staged zips/bundles for release (generated content git-ignored) |
| Future shared C++ | `Shared/include/`, `Shared/src/` (+ `BarryShared` INTERFACE target in root CMakeLists) | Empty today. When a 2nd plugin needs the *same* C++ (host plumbing, logging, param helpers), move it there once and link `BarryShared` — don't copy-paste it per plugin |

Copy-from-BarryShape (patterns, adapt contents): `Host.h/.cpp` suite
plumbing, Inspector `defineBool/defineDouble/…` helper style,
`resources/Info.plist.in`, tests layout, standalone `build-install.bat`.

## 3. Checklist: add a plugin

1. Create `Plugins/<Name>/` with the layout above (copy BarryShape's
   `CMakeLists.txt`, `resources/`, `build-install.bat`, `README.md` as the skeleton).
2. Delete/rename BarryShape-specific sources; write your own `src/`
   with a **unique plugin ID** in `Plugin.cpp` (`com.BarryOFXPlugin.<Name>`).
3. In `CMakeLists.txt`: prefix test targets `<Name>…Test`, keep the
   `barry_find_openfx_sdk(...)` candidates, and make the single call:

   ```cmake
   barry_add_plugin(<Name>
     VERSION 1.0.0
     SOURCES src/Plugin.cpp src/Host.cpp src/Inspector.cpp src/Render.cpp ...)
   ```
4. Enable it: build the workspace with
   `-DBARRY_ENABLED_PLUGINS="BarryShape;<Name>"`
   (or edit the default list in the root `CMakeLists.txt`).
5. Verify both ways: root build + `ctest`, and standalone
   (`cmake -S Plugins/<Name> -B <dir>`).
6. Ship it: root `build-install.bat` installs its bundle with the rest;
   stage releases under `Distribution/`.

## 4. Pitfalls seen in practice

- **Duplicate helpers**: a plugin that brings its own copies of the SDK
  lookup / bundle-staging CMake (e.g. own `OpenFXSDK.cmake`) will clash
  with the shared ones in a workspace build — delete the copies and call
  `Shared/cmake/` instead.
- **Same-named headers across plugins** (`Host.h`, `FrameParams.h`):
  safe only while include directories stay per-target private.
- **Large binaries** (AI models, runtime DLLs): staging must copy them
  into the plugin's own bundle `Contents/<platform>/` folder, and decide
  deliberately what is committed to Git vs fetched by a setup script.
- **Broken plugin blocks the workspace build**: root builds compile
  enabled plugins together; a failing one can be built standalone, or
  removed from `BARRY_ENABLED_PLUGINS`, without touching the others.
