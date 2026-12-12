# Light FX

A native OBS Studio video filter for virtual 2D lighting and AI depth-aware lighting.

**Minimum supported OBS Studio version:** 28.1.2  
**Platform:** Windows x64  
**Language:** C++17

## AI depth-aware lighting

Light FX analyses the filtered video image itself using **MiDaS v2.1 Small**. No separate depth-map source, image, video, or manual file is required.

- The camera/source image is sampled internally at 256 × 256.
- MiDaS estimates relative depth from each sampled frame.
- ONNX Runtime uses DirectML on a compatible GPU and falls back to CPU if DirectML cannot initialize.
- Depth inference runs on a worker thread at a configurable rate, independently of OBS rendering.
- Temporal blending reduces depth-map flicker.
- Estimated depth gradients are converted into approximate surface normals and modulate the spotlight.

Depth is relative rather than metric. The result is intended to give faces and foreground subjects more convincing directional illumination; it does not reconstruct true geometry. Performance depends on the camera resolution, GPU/CPU, and configured inference rate.

### Controls

- **Enable AI Depth Estimation** — enables/disables automatic depth inference.
- **Depth Normal Strength** — controls how strongly estimated depth gradients affect the light.
- **Depth Estimation Rate (FPS)** — inference sampling rate, separate from OBS output FPS.

### Model and runtime

The installer includes MiDaS Small ONNX and ONNX Runtime DirectML. MiDaS is from the Intel ISL MiDaS project; model inference is performed locally. No camera frames are sent to a cloud service.

## 2D Lighting

Works with any OBS video source. The spotlight provides configurable position, radius, softness, intensity and colour. Disable AI depth estimation to use the original flat 2D spotlight.

## Build requirements

- Windows 10/11 x64
- Visual Studio 2022 C++ toolchain
- CMake 3.20+
- OBS Studio 28.1.2 source checkout and generated build SDK
- ONNX Runtime DirectML 1.20.1
- MiDaS v2.1 Small ONNX model
- Inno Setup 6 for installer packaging

GitHub Actions downloads the pinned ONNX Runtime and MiDaS model during the Windows build and includes them in both packages.

## Packages

- OBS-Light-FX-vX.Y.Z.zip — portable OBS plugin package
- Light-FX-Setup-vX.Y.Z.exe — Windows installer

## Credits and licences

- MiDaS: Intel Intelligent Systems Lab, isl-org/MiDaS, MIT licence.
- ONNX Runtime: Microsoft, microsoft/onnxruntime, MIT licence.

See the repository licence file for the plugin licence.
