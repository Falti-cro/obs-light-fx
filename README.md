# Light FX

A native OBS Studio video filter for virtual 2D spotlight lighting.

**Minimum supported OBS Studio version:** 28.1.2  
**Platform:** Windows x64  
**Language:** C++17

## 2D Lighting

Works with any OBS video source. The spotlight provides configurable position, radius, softness, intensity and colour. The light colour is selected with the native OBS colour picker.

## Build requirements

- Windows 10/11 x64
- Visual Studio 2022 C++ toolchain
- CMake 3.20+
- OBS Studio 28.1.2 source checkout and generated build SDK
- Inno Setup 6 for installer packaging

GitHub Actions builds the plugin and packages it without external inference runtimes or AI models.

## Packages

- OBS-Light-FX-vX.Y.Z.zip — portable OBS plugin package
- Light-FX-Setup-vX.Y.Z.exe — Windows installer

See the repository licence file for the plugin licence.
