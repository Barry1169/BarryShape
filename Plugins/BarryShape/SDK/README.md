# Paste the OpenFX SDK here

This single folder is the whole BarryShape plugin. To build it yourself
you only need the official OpenFX SDK in ONE place: this `SDK` folder.

1. Download OpenFX from https://github.com/AcademySoftwareFoundation/openfx
   (the green **Code** button -> Download ZIP, or
   `git clone https://github.com/AcademySoftwareFoundation/openfx.git`)
2. Copy the SDK contents into this `SDK` folder so that this file exists:

   ```
   BarryShape\SDK\include\ofxImageEffect.h
   ```

3. Double-click `..\build-install.bat`, then restart DaVinci Resolve.

(Advanced: instead of pasting, set the folder as the `OFX_SDK_DIR`
environment variable, or pass `-DOFX_SDK_DIR=<path>` to CMake.)
