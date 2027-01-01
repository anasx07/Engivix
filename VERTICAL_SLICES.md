# Vertical Slice Stress-Tests

Engivix is developed and hardened using **Vertical Slice Stress-Test** games — small, focused playable slices designed to exercise real engine and editor workflows end-to-end. Whenever a slice exposes a bug, performance bottleneck, or DX/UX gap, we fix the **root cause in the engine/editor** rather than working around it in the game project.

> **Status:** **Arcade Night Street Racer (`Car Game`)** — **✅ 100% (7/7) Completed & Packaged!** Ready to advance to Vertical Slice #3 (*Mini Third-Person Action Arena*).

---

## Roadmap & Status

| # | Vertical Slice | Status | Project | Subsystems Stress-Tested |
| :-: | :--- | :--- | :--- | :--- |
| 1 | **RollingSphereGame** | ✅ Completed / Baseline | `RollingSphereGame` | Basic physics, portals, HUD/UI, 2D audio, Bloom/TAA, asset paths, standalone packaging |
| 2 | **Arcade Night Street Racer** | ✅ Completed & Packaged | `Car Game` | Vehicle physics & suspension, raycast wheels, high-speed CCD, night lighting (headlights/streetlights), Clustered Lighting, Temporal Froxel volumetric fog, World-Space Hardware RT Reflections (multi-material per-submesh BLAS + GGX + bilateral denoiser + bindless textures + live hot-reload) + SSR, 1,860 ISM props & LODs, Frustum/Hi-Z occlusion culling, dynamic RPM/tire audio, drift VFX & skidmark decals, UE5-style `PlayerStartComponent`, 3-car AI/Race loop, `RaceHUD.exui`, EPAK v2 Shipping packaging |
| 3 | **Mini Third-Person Action Arena** (*Arena Vanguard*) | ⏳ Planned | TBD | Skeletal mesh, Animator & BlendSpace2D, AnimGraph Editor, CharacterMovement & Foot IK, NavMesh & Behavior Tree AI, combat/GAS, lock-on camera, hit-flash & camera shake, GPU particles, decals, 3D spatial audio, torch point lights + Froxel fog |
| 4 | **Mini 5v5 Street Football / Stadium** | ⏳ Planned | TBD | 10 skeletal players + crowd, parallel Animator & Foot IK, CrowdSimulation, GPU skinning, 5,000+ instanced seats/props, 4 stadium floodlights (Froxel fog + shadows), ball physics (dribble/pass/shoot), broadcast camera, scoreboard HUD, multi-agent team AI |

---

## Active Slice Checklist — Arcade Night Street Racer (`Car Game`)

- [x] **Vehicle Physics & Handling**: Suspension, acceleration/braking, steering, handbrake drift, high-speed CCD (no tunneling through barriers/ramps), upright angular velocity lock, world-space detached chase camera, and RPM-modulated engine audio.
  - *Engine bugs caught & fixed:* `VehicleRigScript` forward axis mismatch (`-Z` → `+Z`), `velocity.y = 0` gravity overwrite, `CameraSpringArmComponent` overwriting chase camera, `EngivixProjectTool` missing `Physics2D`/`Physics3D` in headless `playtest`, default pure-white `(1,1,1)` sky/IBL at night (`NVRHISceneRenderer.cpp`), `Entity::Unparent()` for zero camera roll.
- [x] **Track & World**: Compact night city/tunnel/ramp circuit with barriers, road markings, and checkpoints.
  - *Built in `Car Game` (`147` entities):* Closed 4-straight wet asphalt loop (`Road_Main/Back/North/South_Straight`, 24m wide), outer cyan & inner amber barrier walls with collision, Start/Finish gantry + checkered line, dashed lane markings, 4 trigger Checkpoint gates (`Checkpoint_1..4`), Neon Tunnel (`Tunnel_Roof`, ribs, interior lights) on Back Straight, Jump Ramp, amber streetlights, and 13 night city skyline towers with neon roof trims.
- [x] **Night Lighting & Atmosphere**: SpotLight headlights (`Headlight_L/R` tuned, `SpotLightComponent` serialization bug fixed in `ComponentRegistry.h`), crimson taillights (`Taillight_L/R`), Clustered Lighting streetlights & tunnel lights, volumetric moonlight scattering (`1.2`), `Night_PostProcessVolume` (Bloom `0.95/0.35`, SSR `0.58/0.85/48 steps`, SSAO), and silky wet-road puddle maps (`BC5` Normal `strength=0.72`, `BC4` Roughness).
- [x] **Scale & Culling**: Added `generate-lods` (`MeshLODGenerator`) and `scatter-city` CLI commands in `EngivixProjectTool`; generated 3 LODs (`[25m, 65m]`) on `Golf_Body_Merged` and populated `Car Game` to **`1,959` entities** (`1,860` GPU-driven instanced skyscrapers, trims, boulevard trees, pylons, and 360 curved trackside neon bollards sharing 2 meshes + 4 materials for Frustum + Hi-Z occlusion culling & Bindless rendering).
- [x] **Audio & VFX**: Engine RPM pitch modulation (`Engine_Loop.wav`), seamless looping **`Tire_Screech.wav`** (synthesized in `EngineContent/Sounds/`) dynamically modulated in `VehicleRigScript.cpp` from real per-wheel slip ratio + handbrake drift + grounded state, `TireScreech_Audio` child on `PlayerCar`, and cooked **`T_Skidmark.dds`** (`BC7_UNORM_SRGB`) decal texture ready for drift skidmarks. *(Drift smoke/exhaust GPU particles queued for visual polish pass.)*
- [x] **AI & Race Loop**: `PlayerStartComponent` (UE5-style spawn/respawn + ground snap + viewport visualizer + picking + `WorldSettingsPanel` live sync + Lua `PlayerStart.*` API), `RaceHUD.exui` (speedometer, gear, RPM bar, lap counter, checkpoint, timer, best lap), `RaceManager.lua` (sequential checkpoint/3-lap loop, Kill-Z auto-respawn), and reusable `AIRacer.lua` waypoint driver.
- [x] **Packaging & Profiling**: Verified clean 180 FPS (`5.6 ms`, `1.9 ms` GPU) in Editor with 2,012 instances / 154–165 draw calls, `valid: true` (`0` errors), 300-frame headless playtest (`0` script errors), and standalone Shipping build packaged via `EngivixProjectTool.exe package` (`Car Game/dist/Car Game.exe`, `EngineContent.pak` + `Content.pak` EPAK v2, `120` prewarmed shaders, `469` files).

---

## Engine Tooling Roadmap — `EngivixProjectTool` & `EngivixMCP`

- [x] **Schema-Safe Scene Commands**: Added C++ commands backed by `SceneSerializer` & `AssetRegistry` (`add-entity`, `set-component`, `set-parent`, `delete-entity`) in `EngivixProjectTool` & `EngivixMCP` so AI agents never hand-edit UUIDs or `RelationshipComponent` linked lists.
- [x] **Material & Batch Spawn Commands**: Added `create-material` and `array-spawn` (up to 5,000 entities in one call) in `EngivixProjectTool` & `EngivixMCP`, and pointed `EngivixMCP/server.py` at `build-ninja/bin/EngivixProjectTool.exe`.
- [ ] **Closed-Loop Auto-Verify**: Single-flow `edit` → `validate_project` → headless 60Hz `run_playtest` (position/speed/collisions/HUD/Lua errors) → `package_game`.
- [x] **Live Editor Sync**: `SContentBrowser` `FileWatcher` now live-reloads `.exlvl` active levels (debounced, skips during Play Mode or unsaved changes) alongside `.exmat`, `.lua`, and `.hlsl` hot-reload when modified by `EngivixProjectTool` / `EngivixMCP`.
- [ ] **Update `Tools/EngivixMCP/README.md`**: Point example `ENGIVIX_TOOL_PATH` to `build-ninja/bin/EngivixProjectTool.exe` (instead of legacy `build/bin/Debug/...`).

