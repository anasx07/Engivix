---
name: engivix-lua-gameplay
description: Author gameplay scripts in Scripts/*.lua using Engivix's Lua lifecycle, Input, Physics, Camera, ECS, Audio, Scene, and UI/HUD APIs.
---

# Engivix Lua Gameplay

## Script Lifecycle
Attach to an entity via `NativeScriptComponent` (`"ScriptName": "Scripts/MyScript.lua"`):
```lua
function OnCreate() end
function OnUpdate(dt) end
function OnFixedUpdate(fixedDt) end
function OnDestroy() end
function OnCollisionBegin(otherId) end
function OnTriggerEnter(otherId) end
```
- `require("MyModule")` searches `<Project>/`, `Scripts/`, `src/`, `Content/Scripts/`, and `Content/` (works inside Shipping `.pak`).

## Entity, Transform, Visuals & ECS
- Self: `Entity.id`, `GetSelfEntityID()`, `GetPosition()`, `SetPosition(x, y, z)`, `GetRotation()`, `SetRotation(rx, ry, rz)` (radians), `GetScale()`, `SetScale(sx, sy, sz)`.
- Other entities: `CreateEntity(name)`, `DuplicateEntity(id)`, `DestroyEntity(id)`, `FindEntityByTag(tag)`, `GetEntityTag(id)`, `SetActive(id, bool)`, `AttachScript(id, "Scripts/Foo.lua")`, `GetEntityForward(id)`, `GetEntityRight(id)`, `LookAt(id, x, y, z)`.
- Procedural visuals: `SetPrimitiveMesh(id, "Cube"|"Sphere"|"Cylinder")`, `SetMaterialColor(id, r, g, b, a, metallic, roughness)`.
- ECS inspection: `ECS.GetComponent(id, name)`, `ECS.AddComponent(id, name)`, `ECS.HasComponent(id, name)`, `ECS.Query(...)`.

## Input & Cursor
- Keys: `Input.IsKeyPressed(KeyCode.W)`, `Input.IsKeyJustPressed(KeyCode.Space)`, `Input.IsKeyReleased(KeyCode.W)` (`KeyCode.A..Z`, `D0..D9`, `Enter`, `Tab`, `Backspace`, `Delete`, `LeftShift`, `LeftControl`, `LeftAlt`, `F1..F8`).
- Mouse: `Input.IsMouseButtonPressed(MouseButton.Left)`, `Input.IsMouseButtonJustPressed(MouseButton.Right)`, `Input.IsMouseButtonReleased(...)`, `Input.GetMousePosition()`, `Input.GetMouseDelta()`.
- Cursor: `Input.SetCursorLocked(true/false)`, `Input.IsCursorLocked()`. Only use editor unlock shortcuts (`Shift+F1`) when `Scene.IsEditor()` is true.

## Physics (Jolt 3D / Box2D)
- Forces & velocities: `Physics.ApplyImpulse(id, ix, iy, iz)`, `Physics.AddForce(id, fx, fy, fz)`, `Physics.AddTorque(id, tx, ty, tz)`, `Physics.AddAngularImpulse(id, ax, ay, az)`, `Physics.SetLinearVelocity(id, vx, vy, vz)`, `Physics.GetLinearVelocity(id)`, `Physics.SetAngularVelocity(id, ax, ay, az)`, `Physics.GetAngularVelocity(id)`.
- Queries & Immediate Control: `Physics.Teleport(id, x, y, z [, zeroVelocity])` (immediately updates TransformComponent + Jolt `BodyInterface`/`CharacterVirtual`), `Physics.SetFriction(id, val)`, `Physics.GetFriction(id)`, `Physics.SetRestitution(id, val)`, `Physics.GetRestitution(id)`, `Physics.IsGrounded(id)`, `Physics.Raycast(ox, oy, oz, dx, dy, dz, maxDist)`, `Physics.RaycastIgnoring(ox, oy, oz, dx, dy, dz, maxDist, ignoreId)`, `Physics.OverlapSphere(x, y, z, radius)`, `Jump(speed)`.

## Camera, Lights, Particles, Scene, Audio & UI
- Camera: `Camera.GetMain()`, `Camera.SetMain(id)`, `Camera.SetFOV(id, deg)`, `Camera.Shake(intensity, duration)`, `Camera.SetSpringArmAngles(id, pitch, yaw)`, `Camera.GetSpringArmAngles(id)`, `Camera.GetForward()`, `Camera.GetRight()`.
- Lights: `Light.SetColor(id, r, g, b)`, `Light.SetIntensity(id, val)`, `Light.GetIntensity(id)`, `Light.SetRadius(id, r)`, `Light.CreatePoint(x, y, z [, r, g, b, intensity, radius])`.
- Particles: `Particle.Burst("Portal"|"Coin"|"Boost"|"Goal"|"Sparks"|"Smoke"|"Fire", x, y, z [, r, g, b, count, duration])`, `Particle.Spawn(type, x, y, z [, duration, count, speed, size, spread, r1, g1, b1, a1, r2, g2, b2, a2])`.
- Scene: `Scene.LoadLevel("Content/Levels/Next.exlvl")`, `Scene.Quit()`, `Scene.GetDeltaTime()`, `Scene.IsEditor()`, `Scene.SetPaused(bool)` (auto-pauses/resumes `AudioSourceComponent` playback), `Scene.IsPaused()`.
- Script Lifecycle: `Script.SetTickWhenPaused([entityId,] bool)` (mark pause/UI scripts to keep running `OnUpdate` during `Scene.SetPaused(true)` — or set `"TickWhenPaused": true` on `NativeScriptComponent`), `Script.IsTickWhenPaused([entityId])`, `Script.SetEnabled([entityId,] bool)`, `Script.IsEnabled([entityId])`.
- Audio: `Audio.Play("EngineContent/Sounds/Jump.wav", volume, loop)`, `Audio.PlayAt(path, x, y, z, volume)`, `Audio.Pause(id)`, `Audio.Resume(id)`, `Audio.Stop(id)`, `Audio.IsPlaying(id)`, `Audio.IsPaused(id)`, `Audio.PauseAll()`, `Audio.ResumeAll()`. Built-in SFX in `EngineContent/Sounds/`: `Jump.wav`, `Coin_Pickup.wav`, `Portal_Warp.wav`, `Speed_Boost.wav`, `Checkpoint.wav`, `Victory_Fanfare.wav`, `UI_Click.wav`, `Footstep*.wav`, `Impact*.wav`, `Engine_Loop.wav`.
- UI / HUD: `UI.SetBinding("Key", value)` (strings, numbers, or bools for `VisibilityBindPath`), `UI.SetVisible("PanelName", true/false)`, `UI.IsVisible("PanelName")`, `UI.SetText("TextName", str)`, `UI.OnClicked("BtnName", fn)`, `HUD.Message("Id", "Text", durationSec, r, g, b)`.
