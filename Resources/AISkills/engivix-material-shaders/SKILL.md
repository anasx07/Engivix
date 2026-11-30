---
name: engivix-material-shaders
description: Author PBR materials in Content/Materials/*.exmat using Engivix MaterialSerializer parameters, blend modes, shading models, and EngineContent textures.
---

# Engivix Materials (`.exmat`) & Shaders

## `.exmat` JSON Schema
Materials live in `Content/Materials/<Name>.exmat`:
```json
{
  "Version": 1,
  "Handle": 15162433814098324276,
  "Name": "M_Ground",
  "Parameters": {
    "AlbedoColor": { "type": "Color", "value": [0.22, 0.26, 0.30, 1.0] },
    "AlbedoMap": { "type": "Texture", "value": "EngineContent/Textures/DefaultGrid.png" },
    "Metallic": { "type": "Scalar", "value": 0.05 },
    "Roughness": { "type": "Scalar", "value": 0.85 },
    "Opacity": { "type": "Scalar", "value": 1.0 }
  },
  "Properties": {
    "Domain": 0,
    "BlendMode": 0,
    "ShadingModel": 0,
    "TwoSided": false,
    "IsThinSurface": false,
    "CastRayTracedShadows": true,
    "OpacityMaskClipValue": 0.333
  },
  "ShaderPath": "assets/shaders/Renderer3D.exsh"
}
```

## Supported Types & Enum Values
- **Parameter Types**: `"Scalar"` (`float`), `"Vector2"` (`[x, y]`), `"Vector3"` (`[x, y, z]`), `"Color"` (`[r, g, b, a]`), `"Texture"` (path string).
- **Common PBR Parameter Names**: `AlbedoColor` / `BaseColor`, `AlbedoMap` / `BaseColorMap`, `NormalMap`, `Roughness`, `RoughnessMap`, `Metallic`, `MetallicMap`, `EmissiveColor`, `EmissiveMap`, `Opacity`, `OpacityMaskMap`, `AOMap`, `ORMMap`.
- **`Domain`**: `0` Surface, `1` DeferredDecal, `2` LightFunction, `3` PostProcess, `4` UserInterface.
- **`BlendMode`**: `0` Opaque, `1` Masked, `2` Translucent, `3` Additive, `4` Modulate.
- **`ShadingModel`**: `0` DefaultLit, `1` Unlit, `2` Subsurface, `3` ClearCoat, `4` TwoSidedFoliage.

## Built-in Engine Assets
- Default grid texture: `EngineContent/Textures/DefaultGrid.png`.
- Built-in material base: `EngineContent/materials/Default.exmat`.
- In Shipping builds, textures referenced in `.exmat` are staged into `.pak` archives and loaded via `VFS::ReadFile` automatically — always reference via `Content/...` or `EngineContent/...`.
