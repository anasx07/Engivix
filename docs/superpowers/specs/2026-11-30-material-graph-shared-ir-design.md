# Material Graph Shared IR Design

## Intent

Reduce semantic duplication between the GLSL and HLSL material compilers. Both targets should share graph traversal, static-switch pruning, and type inference, then retain target-specific shader syntax in their emitters.

## Approaches

- Split `MaterialGraph.cpp` into more source files while leaving both graph evaluators intact. This improves navigation but keeps behavior duplicated.
- Introduce one typed, backend-neutral graph IR and make each shader backend consume it. This is the selected direction because it centralizes graph semantics and leaves syntax differences in the emitters.
- Replace the existing graph compiler and node APIs at once. This carries unnecessary migration and compatibility risk.

## First Increment

Use the existing `MaterialValueType` inference pass as the shared frontend. Record each reachable node's input and output pin IDs, inferred types, default values, and link source in `MaterialShaderIRNode`. Run this pass for GLSL as well as HLSL, and have GLSL type lookup and type promotion read the shared inferred results. Keep current emitted text, compile APIs, caching, and HLSL/GLSL-specific conversions unchanged.

The first increment establishes the shared typed frontend. The follow-up increment moves GLSL, HLSL, and EXSH compilation into separate translation units while keeping shared graph validation and type inference in `MaterialGraph.cpp`. Node emitters still use graph-node records; later work can migrate common node families to consume richer IR operations.

## Constraints

- Do not alter generated GLSL/HLSL text, graph cache keys, validation behavior, or public compiler entry points.
- Preserve a fallback for direct calls to the public `EmitNodeGLSL` and `EmitNodeHLSL` methods when no graph inference has run.
- Keep the IR as an owned snapshot with IDs and values; do not retain pointers into graph assets.
- Do not add tests as part of this increment; use existing build and source-level verification only.
