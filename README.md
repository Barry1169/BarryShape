# BarryShape

BarryShape is an OpenFX plugin for DaVinci Resolve. The Windows build produces
`build/bundle/BarryShape.ofx.bundle`.

## Download

Clone the BarryShape source repository:

```bat
cd /d D:\DavinciWorkspace
git clone https://github.com/Barry1169/BarryShape.git BarryShape
```

Download the [OpenFX SDK](https://github.com/AcademySoftwareFoundation/openfx)
separately and place it at `D:\DavinciWorkspace\openfx`. It is not included in
the BarryShape repository. The required file is
`D:\DavinciWorkspace\openfx\include\ofxImageEffect.h`.

## Install prerequisites

- Git
- CMake 3.15 or newer
- Visual Studio 2022 with **Desktop development with C++ (x64)**
- The OpenFX SDK at the location above

## Build and install

Open **x64 Native Tools Command Prompt for VS 2022**, then run:

```bat
cd /d D:\DavinciWorkspace\BarryShape
set "OFX_SDK_DIR=D:\DavinciWorkspace\openfx"
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
build-install.bat
```

The installer copies `BarryShape.ofx.bundle` to
`%CommonProgramFiles%\OFX\Plugins\BarryShape.ofx.bundle`.

## Run

Restart DaVinci Resolve, then open **Effects → OFX → BarryOFXPlugin**.

For more details, see `Plugins/BarryShape/README.md`.
