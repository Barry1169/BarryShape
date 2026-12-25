# Distribution

Staging area for packaged plugin bundles (`.ofx.bundle` folders) when
preparing a release/share build. Generated bundles are build outputs and
are git-ignored; only this README is committed.

Normal builds stage each bundle under the build tree instead:

```
build/bundle/BarryShape.ofx.bundle/
    Contents/Info.plist
    Contents/Win64/BarryShape.ofx
```

Copy from there (or from a plugin's standalone `build/bundle/`) into this
folder when distributing, and into the host's OFX Plugins folder to install
(`build-install.bat` does the install step on Windows).
