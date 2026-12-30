# Shared

Code and CMake helpers shared by all plugins in this workspace.

```
Shared/
    include/   headers shared between plugins (currently empty)
    src/       sources shared between plugins (currently empty)
    cmake/     BarryOpenFXSDK.cmake — shared OpenFX SDK lookup
               BarryPlugin.cmake — barry_add_plugin(): the one shared
               plugin-target + .ofx.bundle staging definition every
               plugin's CMakeLists.txt calls (no per-plugin copies)
```

The `include/` and `src/` folders are intentionally empty for now: no
working BarryShape code was moved here just to fill the structure. When
a second plugin actually needs the same code (e.g. host plumbing, logging,
parameter helpers), move that code here, expose it via the `BarryShared`
INTERFACE target defined in the root `CMakeLists.txt`, and link it from
the plugins that need it — without breaking their standalone builds
(standalone plugins must still find the external SDK via `cmake/BarryOpenFXSDK.cmake`
in this workspace; the Windows default is `C:\OpenFX\SDK`, and the SDK is not
stored in this repository).
