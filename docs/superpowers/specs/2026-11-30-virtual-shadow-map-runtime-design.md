# Virtual Shadow Map Runtime Design

## Goal

Turn the existing VSM allocator and clipmap code into an active NVRHI shadow path that requests pages from visible receivers, renders dirty pages into the physical depth atlas, and samples resident pages in deferred lighting.

## Current State

`VirtualShadowMap` owns CPU clipmap/page-table state and creates a physical depth atlas, but no pass requests pages, rasterizes them, or consumes the atlas. `VirtualShadowMap.hlsli` contains sampling code but is not included by a shader. The renderer's cascaded shadow maps already work and remain the fallback for nonresident VSM pages.

## Design

1. Add a compute page-request pass that reads scene depth, reconstructs world positions, projects receivers into clipmaps, and marks virtual page requests in a GPU buffer.
2. Copy request data into a small readback ring and consume completed frames without waiting for the current frame's GPU work. The CPU allocator converts requests to physical pages and records dirty pages.
3. Render each dirty page into its physical atlas tile using the page's clipmap matrix and the renderer's shadow-caster geometry. Update the GPU page table only after allocation and page rendering are scheduled.
4. Include the VSM sampling helper in deferred lighting. Resident pages use VSM; missing pages use the existing cascaded shadow result. The feature remains opt-in until its resources and passes are ready.

## Constraints

- Keep the feature on existing NVRHI D3D12/Vulkan-capable paths; retain cascaded shadows as fallback.
- Do not synchronously wait for GPU readback in the render loop.
- Keep CPU and HLSL page-table packing identical (4 bytes per entry).
- Treat atlas exhaustion and missing pages as fallback conditions, never as unshadowed certainty.
- Preserve existing CSM behavior when VSM is disabled or unavailable.

## Verification

Static checks will cover shader/register/layout agreement and resource lifetime. Build and runtime GPU validation are required before claiming the path is fully operational; neither will be run without an explicit test/build request.
