# Editor Support Layer Implementation Plan

> **For agentic workers:** Follow this plan task by task. The project owner selected native implementation.

**Goal:** Remove editor and project-tool workflows from `Engine.dll` while retaining runtime LOD generation in a small Engine-owned helper.

**Architecture:** Add a shared `EngivixEditorSupport` target that depends on Engine and owns project tooling, asset import, build stripping, and autosave. Move those public headers into the editor support include tree with a dedicated export macro. Extract only entity LOD generation into a compact runtime helper used by performance diagnostics and the editor import pipeline.

**Tech Stack:** C++20, CMake, MSVC shared libraries.

**Spec:** `docs/superpowers/specs/2026-11-30-runtime-editor-support-boundary-design.md`

## Global Constraints

- `Engine` must not link `AIProjectToolkit.cpp`, `SmartAssetPipeline.cpp`, `SmartBuildStripper.cpp`, or `AutoSaveManager.cpp`.
- `EngivixEditorSupport` may depend on Engine; Engine must not depend on `EngivixEditorSupport`.
- Runtime LOD generation remains callable without the editor support library.
- EPAK and asset import behavior remain unchanged.

## Review Focus

- Runtime player links Engine without editor support; the LOD helper remains defined in Engine.
- Editor code resolves moved support headers through the editor include root.
- Project tool, editor core, and tests link the support library where they use its API.
- Export/import annotations use the support DLL's own export macro.
- CMake source globbing does not compile support sources into both libraries.

---

### Task 1: Extract the runtime LOD helper

**Files:** Create `src/Runtime/Engine/include/Engivix/Renderer/MeshLODAutomation.h`, `src/Runtime/Engine/src/Renderer/MeshLODAutomation.cpp`; modify `PerformanceDiagnosticsManager.cpp`, `SmartAssetPipeline.cpp`, and Engine CMake.

- [x] Add `MeshLODAutomation::GenerateAndAssign(Entity, meshPath, ratios, distances)` to Engine.
- [x] Route performance diagnostics and the importer wrapper through it.
- [x] Remove the direct `SmartAssetPipeline` dependency from performance diagnostics.

### Task 2: Move the support API and implementations

**Files:** Move the four headers to `src/Editor/include/Engivix/EditorSupport/`; move their four sources to `src/Editor/Support/`; modify `Core.h` and includes in Editor, ProjectTool, and tests.

- [x] Add `ENG_EDITOR_SUPPORT_API` for the new DLL and apply it to moved public declarations.
- [x] Update support header includes and editor/CLI/test call sites.

### Task 3: Wire the CMake target graph

**Files:** Modify `src/Runtime/Engine/CMakeLists.txt`, `src/Editor/CMakeLists.txt`, `src/Programs/EngivixProjectTool/CMakeLists.txt`, and `Tests/CMakeLists.txt`.

- [x] Remove moved source files from `Engine`.
- [x] Add `EngivixEditorSupport`, linked against Engine.
- [x] Link EditorCore, ProjectTool, and editor support tests against the support target.

### Task 4: Inspect the final boundary

- [x] Confirm no old include paths or Engine CMake source entries remain.
- [x] Run `git diff --check` and inspect the resulting CMake dependency direction.
- [x] No build was run, so no successful build is claimed.
