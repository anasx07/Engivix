# NVRHISceneRenderer Gradual Pass Extraction

## Goal

Reduce the size and cognitive load of `NVRHISceneRenderer::RenderScene()` without changing frame ordering, render output, resource ownership, or public renderer APIs.

## First extraction

Extract the shadow work from `RenderScene()` into a dedicated shadow-pass implementation unit. Group persistent shadow GPU resources, caches, settings, and VSM ownership into `NVRHIShadowSubsystem`, while keeping `NVRHISceneRenderer` as the frame orchestrator for this first subsystem step. Move the local shadow-caster representation, shadow frustum/batching helpers, VSM page scheduling, and directional/spot/point shadow execution behind a private renderer method declared in `NVRHISceneRenderer.h` and defined in `NVRHISceneRenderer_Shadows.cpp`.

Pass scene, command list, device, camera/light data, scene constant-buffer data, and shadow-light records explicitly to the private pass method. The subsystem owns persistent shadow state; later work may move initialization and pass methods behind it once this boundary is verified.

## Constraints

- Preserve the current order relative to TLAS/DDGI, G-Buffer, deferred lighting, and post-process work.
- Preserve CSM fallback and the VSM page-per-frame budget.
- Keep all public APIs unchanged; new helper types remain private implementation details.
- Avoid unrelated fixes or style-only edits.

## Follow-up sequence

After the shadow extraction is reviewed and verified, move shadow initialization/execution behind the subsystem API. Then extract G-Buffer/deferred lighting, post-process, and overlays as separate boundaries.

## Verification

Build the affected Engine target and compare the extracted block against its original ordering. Run the editor on D3D12 to confirm startup and viewport presentation, then inspect for shadow-pass validation errors. Do not claim runtime equivalence from compilation alone.
