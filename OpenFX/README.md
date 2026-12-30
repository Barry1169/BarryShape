# OpenFX SDK

The OpenFX SDK is an **external checkout shared by all plugins**. It is not
stored in this repository, and there is no repository-local SDK copy or legacy
fallback folder.

On Windows, the default location is:

```text
D:\DavinciWorkspace\openfx
```

The required header must exist at:

```text
D:\DavinciWorkspace\openfx\include\ofxImageEffect.h
```

To use a different checkout, set `OFX_SDK_DIR` in the environment or pass it to
CMake:

```bat
set "OFX_SDK_DIR=D:\DavinciWorkspace\openfx"
```

```sh
cmake -S . -B build -DOFX_SDK_DIR=/path/to/openfx
```

Both the root and standalone plugin builds use the same lookup in
`Shared/cmake/BarryOpenFXSDK.cmake`.
