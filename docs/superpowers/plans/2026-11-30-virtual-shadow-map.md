# Virtual Shadow Map Implementation Plan

> **For agentic workers:** Use `superpowers:executing-plans` to implement this plan task-by-task.

**Goal:** Activate VSM page requests, dirty-page depth rendering, and deferred sampling while preserving cascaded-shadow fallback.

**Architecture:** Add a GPU receiver-page request pass with delayed readback, reuse the existing CPU page allocator, render dirty physical atlas tiles with a dedicated depth-only pass, and sample the atlas from deferred lighting. The renderer keeps CSM active as fallback for missing, delayed, or evicted pages.

**Tech Stack:** C++20, NVRHI, HLSL compute and graphics shaders, existing deferred renderer and CSM resources.

**Spec:** `docs/superpowers/specs/2026-11-30-virtual-shadow-map-runtime-design.md`

## Global Constraints

- Do not synchronously wait for GPU readback in the render loop.
- Preserve CSM output whenever VSM is disabled or a requested page is nonresident.
- CPU and HLSL page-table entries remain 4 bytes with the physical ID in the low 16 bits.
- Do not sample atlas pages before their dirty-page render has been scheduled.

## Review Focus

- First-use frames and readback latency: use CSM until pages are resident.
- Atlas exhaustion and LRU eviction: invalidate page entries before reusing a physical tile.
- Clipmap movement and light rotation: mark affected pages dirty and avoid stale cached shadows.
- Depth atlas sub-rect edges: clamp PCF taps to the owning physical page.
- Device shutdown or resize: release VSM sets before atlas and readback resources.

---

### Task 1: Correct VSM CPU/HLSL resource contract

**Files:**
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/NVRHI/VirtualShadowMap.h`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/VirtualShadowMap.cpp`
- Modify: `EngineContent/Shaders/NVRHI/VirtualShadowMap.hlsli`

- [ ] Validate page count, clipmap count, and physical page ID limits before allocation.
- [ ] Make page-table packing explicit and shared in documented C++/HLSL layout.
- [ ] Fix page-local PCF address clamping and page-entry invalidation behavior.

### Task 2: GPU receiver page requests and delayed readback

**Files:**
- Create: `EngineContent/Shaders/NVRHI/VSMPageRequests.hlsl`
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/NVRHI/VirtualShadowMap.h`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/VirtualShadowMap.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/NVRHISceneRenderer.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/NVRHISceneRenderer_Deferred.cpp`

- [ ] Add request bitset/list and compute resources sized for all virtual clipmap pages.
- [ ] Reconstruct receiver positions from depth and atomically mark their clipmap pages.
- [ ] Add a small readback ring; only consume completed slots and never block on the current frame.
- [ ] Feed consumed requests to `RequestPage`, and make eviction preserve valid reverse mappings.

### Task 3: Dirty-page depth rasterization

**Files:**
- Create: `EngineContent/Shaders/NVRHI/VSMShadowDepth.hlsl`
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/NVRHI/VirtualShadowMap.h`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/VirtualShadowMap.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/NVRHISceneRenderer.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/NVRHISceneRenderer_Deferred.cpp`

- [ ] Add a depth-only pipeline and framebuffer for the physical page atlas.
- [ ] For each dirty page, set its clipmap transform and physical tile viewport/scissor, then draw scene shadow casters.
- [ ] Transition atlas/page-table resources to shader-read state only after rendering and upload complete.

### Task 4: Deferred lighting integration and fallback

**Files:**
- Modify: `EngineContent/Shaders/NVRHI/DeferredShading.hlsl`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/NVRHISceneRenderer_Deferred.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/NVRHI/NVRHISceneRenderer.cpp`
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/NVRHI/NVRHISceneRenderer.h`

- [ ] Include VSM sampling code and bind its constants, page table, depth atlas, and comparison sampler.
- [ ] Use VSM for resident receiver pages and CSM for missing pages or disabled VSM.
- [ ] Update clipmaps, request pages, render dirty pages, and upload resources in a deterministic frame order.
- [ ] Keep VSM disabled by default until all resources and pipelines initialize successfully.

### Task 5: Static verification

**Files:** all files above.

- [ ] Check shader registers against NVRHI binding layouts and binding sets.
- [ ] Check the readback ring never maps an unsubmitted slot and that atlas writes precede deferred sampling.
- [ ] Check `git diff --check` and review the final diff. Do not claim GPU runtime validation without a build and runtime pass.
