# NVRHI Shadow Pass Extraction Implementation Plan

> **For agentic workers:** Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Move shadow caster gathering and directional, spot, point, and VSM shadow work out of `NVRHISceneRenderer::RenderScene()`, then give persistent shadow state a dedicated owner while preserving runtime ordering and output.

**Architecture:** `NVRHISceneRenderer` remains the orchestration boundary for now. Its persistent shadow GPU resources, settings, caches, and VSM instance are grouped in `NVRHIShadowSubsystem`; the pass entry point remains a renderer method in `NVRHISceneRenderer_Shadows.cpp` for this first migration step. Pass frame-local scene, light, matrix, constant-buffer, and command-list inputs explicitly.

**Tech Stack:** C++20, NVRHI, GLM, explicit Engine CMake source list.

**Spec:** `docs/superpowers/specs/2026-11-30-renderer-pass-extraction-design.md`

## Global Constraints

- Preserve the order relative to TLAS/DDGI, G-Buffer, deferred lighting, and post-process.
- Preserve CSM fallback and the VSM page-per-frame budget.
- Keep public renderer APIs unchanged; move only internal ownership of shadow state.
- Do not introduce unrelated behavior changes.
- Do not add or run tests unless requested.

## Review Focus

- VSM disabled/uninitialized: CSM and local shadow passes still execute as before.
- Empty caster set: shadow pass retains its existing early-out behavior.
- Missing shadow array/framebuffer slots: existing guards remain intact.
- RenderScene state after extraction: `cbData.LightSpaceMatrix` and `Padding[1]` remain set for later passes.
- Multiple viewport renderers: each uses its own existing caches and VSM page budget.

---

### Task 1: Extract shadow pass implementation

**Files:**
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/NVRHI/NVRHISceneRenderer.h`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/NVRHISceneRenderer.cpp`
- Create: `src/Runtime/Engine/src/Renderer/NVRHI/NVRHISceneRenderer_Shadows.cpp`

**Private interface:**
- Keep `ShadowCasterItem` local to the new implementation file; promote `ShadowSpotLightInfo` and `ShadowPointLightInfo` to private nested records because `RenderScene()` also consumes them.
- Add `void RenderShadowPass(std::shared_ptr<Scene> scene, nvrhi::ICommandList* cl, nvrhi::IDevice* dev, const glm::vec3& camPos, const glm::vec3& sunDir, SceneConstantBufferData& cbData, const std::vector<ShadowSpotLightInfo>& spotLights, const std::vector<ShadowPointLightInfo>& pointLights);`
- The method gathers caster records, executes VSM/CSM/spot/point passes, and leaves `cbData` in the same state expected by the next pass.

- [x] Move the local shadow record definitions to private nested types without changing fields.
- [x] Move caster collection, shadow draw helper, and shadow pass block into the new `.cpp` method, preserving statement order.
- [x] Replace the old inline block with one call at the same location; keep shadow light collection earlier in `RenderScene()`.
- [x] Group persistent shadow resources, settings, caches, and the VSM instance in `NVRHIShadowSubsystem`; keep renderer accessors delegating to it.
- [ ] Run `git diff --check` and build `Engine`; compare the extracted section to ensure only ownership/signature changes occurred.

## Follow-up boundary

After this state-ownership step builds and runs, move shadow resource initialization and frame execution behind methods on `NVRHIShadowSubsystem`. Keep `NVRHISceneRenderer` responsible for invoking it at the existing frame position. Avoid moving more state until those lifecycle methods are verified.
