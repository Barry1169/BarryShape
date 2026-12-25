# BarryRemoveBg

Planned plugin — **not yet implemented or enabled**.

Intended home for the BarryRemoveBg OpenFX plugin (DaVinci Resolve), following
the same layout as `../BarryShape/`:

```
Plugins/BarryRemoveBg/
    src/            plugin sources
    resources/      Info.plist.in and any assets
    tests/          standalone maths tests (optional)
    CMakeLists.txt  must work standalone and via the workspace root
    README.md
```

To add it later: copy the structure of `Plugins/BarryShape/CMakeLists.txt`
(adjust target name, sources, bundle identifier), then enable it in the
workspace build, e.g.:

```
cmake -S . -B build -A x64 -DBARRY_ENABLED_PLUGINS="BarryShape;BarryRemoveBg"
```

See the root `README.md`, "Adding a new plugin".
