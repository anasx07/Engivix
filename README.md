# Engivix Engine

[![Engivix CI](https://github.com/anasx07/Engivix/actions/workflows/ci.yml/badge.svg)](https://github.com/anasx07/Engivix/actions/workflows/ci.yml)
[![Download v1.2.0](https://img.shields.io/badge/Download-v1.2.0%20Win64%20(~50%20MB)-10b981?style=for-the-badge&logo=github)](https://github.com/anasx07/Engivix/releases/tag/v1.2.0)
[![License: MIT](https://img.shields.io/badge/License-MIT-f59e0b?style=for-the-badge)](./LICENSE)
[![Vertical Slices](https://img.shields.io/badge/Vertical%20Slices-View%20Roadmap%20%26%20Status-2563eb?style=for-the-badge)](./VERTICAL_SLICES.md)

## Quick Start (Zero-Setup Standalone)

Download **[Engivix-Release-Win64.zip](https://github.com/anasx07/Engivix/releases/latest/download/Engivix-Release-Win64.zip)** (`~50 MB`), extract it, and double-click `EngivixEditor.exe`.

- **No setup required** for Lua/Blueprint projects: no Visual Studio, CMake, Ninja, Vulkan SDK, Python, or VC++ Redistributable needed (`dxcompiler.dll`, `dxil.dll`, `python312.dll`, and VC++ runtime DLLs are bundled).
- **Requirements:** Windows 10/11 (64-bit) + GPU with DirectX 12 (or D3D11 / Vulkan) driver.
- *(Only C++ gameplay script projects require the Visual Studio C++ Desktop workload.)*

## Build from Source (100% Offline)

All third-party dependencies (`assimp`, `jolt`, `box2d`, `entt`, `freetype`, `glfw`, `glm`, `googletest`, `lunasvg`, `nlohmann_json`, `spdlog`, `stb`, `yogacore`) are vendored and stripped inside `ThirdParty/` (~88 MB total — over 1 GB of tests/docs/examples removed) for **100% offline zero-internet builds**:

```powershell
git clone https://github.com/anasx07/Engivix.git
cd Engivix
Build_Ninja_Release_Editor.bat
```

To package a clean standalone GitHub Release ZIP:
```powershell
scripts\Package_Release_Dist.bat
```

## Development Methodology: Vertical Slice Stress-Testing

We develop and harden Engivix using **Vertical Slice Stress-Test** games — compact, focused playable slices designed to push real engine and editor subsystems to their limits so bugs, performance bottlenecks, and DX/UX gaps are caught early and fixed at the engine level.

See **[VERTICAL_SLICES.md](./VERTICAL_SLICES.md)** for the full list of completed, active, and planned games and their subsystem checklists.

- **RollingSphereGame** *(completed)* — Physics, portals, HUD/UI, audio, post-processing (Bloom/TAA), asset pipeline, and packaging.
- **Arcade Night Street Racer (`Car Game`)** *(in progress)* — Vehicle physics, night lighting, Temporal Froxel volumetric fog, SSR, instancing/LODs, and AI.
- **Mini Third-Person Action Arena** *(planned)* — Skeletal animation, IK, NavMesh, Behavior Trees, GAS, and VFX.
- **Mini 5v5 Street Football / Stadium** *(planned)* — Crowd rendering, parallel animation, floodlights, and team AI.

