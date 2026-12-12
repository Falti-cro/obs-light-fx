# Light FX

A native OBS Studio video filter for virtual 2D lighting and depth-aware lighting.

**Minimum supported OBS Studio version:** 28.1.2  
**Initial platform target:** Windows x64  
**Language:** C++17

## Lighting modes

### 2D Lighting

Works with any OBS video source and does not require a depth map. The spotlight provides configurable position, radius, softness, intensity and colour.

### Depth-aware Lighting

Uses a second OBS source as an externally supplied depth map. Light FX renders that source to an internal texture and estimates local surface normals from neighbouring depth samples. The estimated normals modulate the spotlight to create depth-sensitive illumination.

A depth map is an approximation, not real geometry or true surface normals. The source should provide a grayscale depth image/video aligned to the filtered camera image:
- Near/far convention can be selected with **Invert Depth Map**.
- **Depth Normal Strength** controls how strongly depth gradients affect the estimated normals.
- Disable **Enable Depth-Aware Lighting** to retain the original 2D spotlight.

To configure it, add Light FX to the camera/source filter, enter the exact name of a separate OBS source in **Depth Map Source Name**, and enable depth-aware lighting. The depth source is rendered independently by the filter and does not need to be visible in the final scene. Do not select the filtered source itself as the depth source.

Any OBS source that outputs a useful aligned grayscale depth map can be used. This makes the filter compatible with external depth-estimation pipelines without tying the plugin to a specific AI runtime.

## Development status

Current development version: **0.2.0**. The first depth-aware pipeline is implemented alongside the original 2D spotlight. Multiple lights, interactive preview handles, AI depth estimation and more advanced light types remain planned.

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
