# Engivix Workspace Rules

## Build & Testing Efficiency

When verifying changes, scope builds and tests strictly to the module or area you modified so iteration stays fast:

1. **Targeted Builds Only**:
   - Build from `build/` using `--target <TargetName>` for only the targets needed (e.g., `EngivixRuntimeTests` for runtime/UI/physics/rendering changes so Editor DLLs are not rebuilt; `EngivixEditorTests` for Editor UI/graph/viewport changes; `Engine`, `Engivix.Renderer`, `EngivixPlayer`, `EngivixProjectTool` for Release runtime/packaging).
   - Avoid rebuilding unrelated targets or running clean builds unless headers/CMake changes require it.

2. **Filtered Test Execution (`--gtest_filter`)**:
   - Never run the entire `EngivixRuntimeTests.exe` or `EngivixEditorTests.exe` binary unconditionally after localized changes.
   - Always pass `--gtest_filter="<RelevantSuite>*"` targeting only the modified module/area in `Tests/src/`, for example:
     - **UI / EngivixUI**: `*EngivixUITests*:*SPopup*:*UIAnimationState*`
     - **Lua API / Audio / UI Bindings**: `*LuaGameplayAPI*`
     - **Input / Windowing**: `*InputMapping*:*WindowManager*`
     - **Rendering / Shaders / Materials**: `*NVRHI*:*MaterialSystem*:*RenderGraph*:*PostProcess*:*ShadowSystem*`
     - **Physics / Gameplay / RollingCube**: `*GameplayPhysicsAutomations*:*CombatTests*:*ECS*`
     - **Scene / Assets / Serialization / Packaging**: `*SceneTests*:*AssetManager*:*Prefab*:*Phase4Package*`
   - Only broaden the filter (or run the full suite) when modifying core foundation/engine headers shared across many subsystems, or when explicitly requested.
   - Combine `--gtest_filter` patterns with `:` when a change touches two specific areas (e.g. `--gtest_filter="*LuaGameplayAPI*:*EngivixUITests*"`).

3. **Packaging Safety**:
   - Before running `EngivixProjectTool.exe package`, verify that the target runtime executable (e.g., `RollingCubeGame.exe`) is not currently running so file copy/locking checks do not fail late.
