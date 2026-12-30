# BarryShape

BarryShape is an OpenFX plugin for DaVinci Resolve. On Windows it builds as
`build/bundle/BarryShape.ofx.bundle`; it is not a standalone `.exe`.

## What to install

- Git
- CMake 3.15 or newer
- Visual Studio 2022 with **Desktop development with C++ (x64)**
- OpenFX SDK at `D:\DavinciWorkspace\openfx`, including
  `include\ofxImageEffect.h`

## Clone, build, and install

Open **x64 Native Tools Command Prompt for VS 2022**, then run:

```bat
cd /d D:\DavinciWorkspace
git clone https://github.com/Barry1169/BarryShape.git BarryShape
cd /d BarryShape

set "OFX_SDK_DIR=D:\DavinciWorkspace\openfx"
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
build-install.bat
```

If the repository is already cloned, skip the `git clone` line. The installer
copies `BarryShape.ofx.bundle` to
`%CommonProgramFiles%\OFX\Plugins\BarryShape.ofx.bundle`.

## Run

Restart DaVinci Resolve, then open **Effects → OFX → BarryOFXPlugin**.

For more details, see `Plugins/BarryShape/README.md`.
