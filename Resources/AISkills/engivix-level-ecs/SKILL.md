---
name: engivix-level-ecs
description: Author and edit scenes in Content/Levels/*.exlvl and prefabs in Content/Prefabs/*.exprefab with Engivix ECS components, transforms, and physics colliders.
---

# Engivix Levels (`.exlvl`), Prefabs & ECS

## Coordinate & Physics Conventions
- World axes: **+Y Up**, **-Z Forward**, units in **meters**.
- `TransformComponent.Rotation` inside `.exlvl` is in **Euler radians** (`[rx, ry, rz]`), NOT degrees.
- Built-in primitive models (`Cube.glb`, `Sphere.glb`, `Cylinder.glb`, `Cone.glb`, `Plane.glb`, `Torus.glb`, `Capsule.glb`) span `[-0.5, +0.5]` unit bounds:
  - A `Cube.glb` scaled by `[10, 1, 10]` takes `BoxColliderComponent.Size: [0.5, 0.5, 0.5]` (half-extents in local unit space, scaled automatically by Transform scale).
  - A `Sphere.glb` takes `SphereColliderComponent.Radius: 0.5`.

## Example `.exlvl` Entity Definitions
```json
{
  "Version": 2,
  "type": "Level",
  "entities": [
    {
      "entity": 1,
      "TagComponent": { "Tag": "MainCamera" },
      "TransformComponent": { "Translation": [0.0, 3.0, 7.0], "Rotation": [-0.3, 0.0, 0.0] },
      "CameraComponent": { "Primary": true, "ProjectionType": 0, "PerspFOV": 1.15, "PerspNear": 0.1, "PerspFar": 1000.0, "AspectRatio": 1.7778 }
    },
    {
      "entity": 2,
      "TagComponent": { "Tag": "DirectionalLight" },
      "TransformComponent": { "Translation": [0.0, 15.0, 0.0], "Rotation": [-0.75, 0.55, 0.0] },
      "DirectionalLightComponent": { "Intensity": 1.4 }
    },
    {
      "entity": 3,
      "TagComponent": { "Tag": "Ground" },
      "TransformComponent": { "Translation": [0.0, -0.5, 0.0], "Scale": [40.0, 1.0, 40.0] },
      "MeshRendererComponent": {
        "MeshPath": "EngineContent/models/Cube.glb",
        "MaterialPath": "Content/Materials/M_Ground.exmat"
      },
      "BoxColliderComponent": { "Size": [0.5, 0.5, 0.5], "Friction": 0.9, "Restitution": 0.1 }
    },
    {
      "entity": 4,
      "TagComponent": { "Tag": "Player" },
      "TransformComponent": { "Translation": [0.0, 1.5, 0.0] },
      "MeshRendererComponent": {
        "MeshPath": "EngineContent/models/Sphere.glb",
        "MaterialPath": "EngineContent/materials/Default.exmat"
      },
      "SphereColliderComponent": { "Radius": 0.5, "Friction": 0.6, "Restitution": 0.2 },
      "RigidBodyComponent": { "Type": "Dynamic", "Mass": 1.0, "LinearDamping": 0.1 },
      "NativeScriptComponent": { "ScriptName": "Scripts/Player.lua" }
    }
  ]
}
```
- Attach HUD overlays using `"TagComponent": { "Tag": "HUD" }` + `"UIComponent": { "AssetPath": "Content/UI/HUD.exui" }`.
- Discover every reflected component field at any time via `EngivixProjectTool.exe dump-schema`.
