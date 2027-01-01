# Material Graph Shared IR Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make GLSL and HLSL material compilation share a typed, backend-neutral graph frontend.

**Architecture:** Extend `MaterialShaderIRNode` into an owned snapshot of a node's typed pins, links, and normalized operation. Populate it from `MaterialGraphCompiler::InferTypes`, run that frontend during GLSL compilation, and use inferred types for GLSL resolution and promotion. Keep target-specific source formatting and current compiler APIs unchanged.

**Tech Stack:** C++20, GLM, existing Engivix material graph compiler.

**Spec:** `docs/superpowers/specs/2026-11-30-material-graph-shared-ir-design.md`

## Global Constraints

- Do not alter generated shader text, cache keys, validation behavior, or public compiler entry points.
- Keep direct public node-emitter calls working when no graph inference has run.
- Store IDs and values in the IR; do not retain pointers into graph assets.
- Do not add tests in this increment.

## Review Focus

- GLSL must infer types for `AppendVector`, `ComponentMask`, and static-switch outputs through the same rules HLSL uses.
- Failed type inference must not change the current GLSL diagnostics or emitted-source behavior.
- Re-running inference for another graph must discard all prior IR nodes and inferred pin types.
- HLSL's existing `CompileHLSL` path must keep its current output and metadata.
- Direct `EmitNodeHLSL` calls without prior compilation must continue to use the existing fallback path.

---

### Task 1: Record typed graph snapshots

**Files:**
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/MaterialGraph.h`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraph.cpp`

- [x] Add an owned IR pin record containing pin ID/name, inferred `MaterialValueType`, default value, and optional source node/pin IDs.
- [x] Extend `MaterialShaderIRNode` with input/output pin records while preserving its existing fields.
- [x] Populate `m_IRNodes` after the shared inference pass; clear it together with inferred type maps.
- [x] Confirm no IR record stores a pointer into `Graph` or `GraphNode`.

### Task 2: Route GLSL typing through the shared frontend

**Files:**
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraph.cpp`

- [x] After GLSL graph validation and node collection, run `InferTypes` to populate the shared typed IR.
- [x] Prefer shared inferred types in GLSL input type resolution and promoted type selection, mapping `FloatN` to GLSL `vecN` at the backend boundary.
- [x] Preserve the existing recursive fallback for direct `EmitNodeGLSL` calls made before compilation.
- [x] Review changes to ensure target-specific literal formatting/casts remain unchanged.

### Task 3: Split shader backend translation units

**Files:**
- Create: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerInternal.h`
- Create: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerGLSL.cpp`
- Create: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerHLSL.cpp`
- Create: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerEXSH.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraph.cpp`
- Modify: `src/Runtime/Engine/CMakeLists.txt`

- [x] Move backend-specific public compile entry points and node emitters into their target files without changing their bodies.
- [x] Keep shared graph helpers and validation available through the internal compiler header.
- [x] Add each new source to the explicit Engine source list.
- [x] Confirm each compiler entry point has one definition and each shared helper has one definition.

### Task 4: Verify the increment

**Files:**
- Review: all changes from Tasks 1–3.

- [x] Run `git diff --check`.
- [ ] Build the Engine target if CMake regeneration and the MSVC toolchain complete successfully.
- [x] Record any environment/toolchain failure without treating it as a code pass.

Build attempt: CMake reconfiguration could not complete because the configured MSYS `pkg-config.exe` failed with `NtCreateDirectoryObject` access denied (`0xC0000022`, process exit `0xC0000142`). Repeating with `CMAKE_DISABLE_FIND_PACKAGE_PkgConfig=TRUE` produced the same probe failure and stalled before Engine compilation. No test suites were run.

### Task 5: Share common arithmetic and scalar math lowering

**Files:**
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/MaterialGraph.h`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraph.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerGLSL.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerHLSL.cpp`
- Create: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerCommonNodes.cpp`
- Modify: `src/Runtime/Engine/CMakeLists.txt`

- [x] Normalize arithmetic node names into backend-neutral `MaterialIROperation` values in the typed graph snapshot.
- [x] Emit arithmetic, interpolation, clamp/saturate, and common unary math nodes from one backend-aware lowering function.
- [x] Preserve the HLSL node library registration points so registered custom emitters can still replace builtin handlers.
- [x] Remove duplicate GLSL lowering branches and duplicate backend cast helpers for these operations.
- [ ] Build the Engine target if CMake regeneration and the MSVC toolchain complete successfully.

Build remains unverified because of the `pkg-config.exe` CMake probe failure recorded above. No tests were run.

### Task 6: Share common vector lowering

**Files:**
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/MaterialGraph.h`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraph.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerInternal.h`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerCommonNodes.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerGLSL.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerHLSL.cpp`

- [x] Add normalized IR operations for vector construction, append, component mask, dot, cross, and normalize.
- [x] Lower these vector nodes through one backend-aware emitter.
- [x] Use inferred component counts to choose vector result types and truncate `AppendVector` to four components.
- [x] Remove the duplicate GLSL/HLSL vector node implementations while retaining HLSL registration hooks.
- [ ] Build the Engine target if CMake regeneration and the MSVC toolchain complete successfully.

Build remains unverified because of the `pkg-config.exe` CMake probe failure recorded above. No tests were run.

### Task 7: Share texture node semantics and lowering

**Files:**
- Modify: `src/Runtime/Engine/include/Engivix/Renderer/MaterialGraph.h`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraph.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerInternal.h`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerCommonNodes.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerGLSL.cpp`
- Modify: `src/Runtime/Engine/src/Renderer/MaterialGraphCompilerHLSL.cpp`

- [x] Add IR operations for texture samples, normal samples, texture resources, and texture coordinates.
- [x] Share color/normal/data decoding and sample output channel lowering while keeping GLSL sampler syntax and HLSL resource syntax backend-specific.
- [x] Route `Texture2DParameter`, `TextureObject`, `TextureCoordinate`/`TexCoord`, `TextureSample`, and `NormalMapSample` through the common texture emitter.
- [ ] Build the Engine target if CMake regeneration and the MSVC toolchain complete successfully.

Build remains unverified because of the `pkg-config.exe` CMake probe failure recorded above. No tests were run.

## Follow-up

Migrate comparison nodes to consume shared IR operations directly. Compare generated GLSL/HLSL output before removing compatibility fallback paths or introducing new backend behavior.
