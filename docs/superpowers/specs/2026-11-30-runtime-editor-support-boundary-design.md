# Runtime and Editor Support Boundary

## Goal

Keep project creation/packaging, content import/build stripping, and editor autosave code out of `Engine.dll` while preserving the existing Editor and CLI features.

## Design

- Create a separate shared library, `EngivixEditorSupport`, owned by the editor/tooling layer and linked by EditorCore, EngivixProjectTool, and tests that exercise these APIs.
- Move `AIProjectToolkit`, `SmartAssetPipeline`, `SmartBuildStripper`, and `AutoSaveManager` source files and public headers into the editor support tree.
- Give moved APIs an export macro owned by `EngivixEditorSupport`; do not mark their implementations as Engine exports.
- Keep runtime LOD generation in Engine as `MeshLODAutomation::GenerateAndAssign`. The editor import pipeline delegates to it, and `PerformanceDiagnosticsManager` calls it directly, so Engine has no dependency on the editor support DLL.

## Compatibility

- Preserve method behavior, defaults, asset paths, and package output.
- Update internal include paths to `Engivix/EditorSupport/...`.
- Preserve the one-way dependency: editor support depends on Engine; Engine does not depend on editor support.
