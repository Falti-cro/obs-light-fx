# Light FX

A native OBS Studio video filter for virtual 2D lighting and depth-aware lighting.

**Minimum supported OBS Studio version:** 28.1.2  
**Initial platform target:** Windows x64  
**Language:** C++17

## Project direction

Light FX is designed around two complementary lighting modes:

### 2D Lighting
Works with any OBS video source and does not require a depth map. The planned toolset includes independently configurable virtual lights, spotlights, directional illumination, soft falloff, light sweeps, colour, intensity and interactive positioning in the OBS filter preview.

### Depth-aware Lighting
Uses an externally supplied depth map to estimate surface shape and make illumination respond to apparent depth and orientation. Depth-derived normals and shadows are approximations; a depth map does not contain true surface normals or full 3D geometry.

## Planned light controls

- Multiple independently configurable lights
- Light type, position, direction and size
- Colour, intensity, softness and falloff
- Key, fill and rim-light presets
- Animated light sweeps
- Direct manipulation handles in the OBS filter preview

## Development status

This repository is the initial project scaffold. The first commit establishes the OBS filter module, build configuration, packaging workflow and project specification. The lighting engines and interactive preview controls are developed incrementally and will be documented as they become functional.

## Build requirements

- Windows 10/11 x64
- Visual Studio 2022 C++ toolchain
- CMake 3.20+
- OBS Studio 28.1.2 source checkout and generated build SDK
- Inno Setup 6 (installer packaging)

The GitHub Actions workflow builds against OBS Studio **28.1.2** to preserve the stated minimum version.

## Build locally

```powershell
cmake -S . -B build -A x64 -DOBS_SDK_ROOT="C:/path/to/obs-studio"
cmake --build build --config Release
```

## Packages

Tagged releases (`vX.Y.Z`) are intended to publish:

- `OBS-Light-FX-vX.Y.Z.zip` — portable OBS plugin package
- `Light-FX-Setup-vX.Y.Z.exe` — Windows installer

## License

See the repository license file.
