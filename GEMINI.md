# Engivix Workspace Rules

## Core Design Philosophy: Progressive Complexity (Starter → Indie → AAA Studio + AI-First)

Engivix is built for **everyone** — from a complete beginner creating their first game with AI, to indie developers, to large AAA studios shipping complex titles (Forza Horizon, FC26, open-world action):

1. **Basic vs. Advanced (`Show Expert Settings`) Everywhere**:
   - Every core system and component must ship with **clean, safe defaults + 1-click Presets** in **Basic** mode (zero clutter for beginners), while exposing **full physically-based / studio-grade tuning** under **Advanced (`Show Expert Settings`)** (never lock out power users!).
2. **Data-Driven & Computed, Never Hardcoded (MANDATORY)**:
   - Never hardcode gameplay, physics, vehicle, camera, or rendering tuning constants inside C++ scripts when they should live on a **reflected `ENG_COMPONENT`** (visible & editable in Edit Mode and serialized in `.exlvl`) or a **reusable Data Asset** (e.g., per-car configs, character profiles, weapon/material presets).
   - **Compute Over Hardcode in UI (`EngivixUI` / `EXUI`)**:
     - **Text Metrics**: Never estimate text size (`length() * 8.0f`, `space = 4.0f`) or mix raw `IFontRenderer` metrics with 14px-normalized `TextUtils::drawText(...)`. Always compute via `TextUtils::measureTextWidth`, `TextUtils::getLineHeight`, `TextUtils::getAscent`, `TextUtils::getDescent`, and check `TextUtils::hasFontRenderer(...)` instead of comparing magic fallback floats (`height == 16.0f`).
     - **Optical Centering**: Never nudge baselines with magic offsets (`- 2.0f`, `+ 1.0f`, `ascent * 0.77f`, `ascent * 0.72f`, `- 5.0f`). Always use `TextUtils::getCenteredTextY(...)` / `TextUtils::getCenteredTextPos(...)` (built on `measureVisualBounds`).
     - **DPI & Zoom Scaling**: Always derive `scale = (rawScale > 0.0f) ? rawScale : 1.0f` from geometry and scale padding, corners, borders, strokes, shadows, hit-radii, and text (`extraScale`) inside `onPaint`, `onArrangeChildren`, and hit-testing.
     - **Single Source of Truth for Layout & Hit-Test**: Never duplicate button widths, compass offsets, tab metrics, or Bezier wire math between `onPaint` and input/hit-test — compute a shared layout struct/helper (e.g., `computeTransportLayout`, `computeCompassLayout`, `computeWireBezier`, `getTabMetrics`) and read actual widget dimensions (`getDesiredSize()`, `getAllottedGeometry().size()`, `m_scrollBar->getThickness()`).
     - **Framework Contracts**: Always use `{x, y, w, h}` for `drawRect` / `drawRoundedRect` (never `{x1, y1, x2, y2}`), radians for `drawRotatedRect`, RAII `FScopedClipRect` (never manual `pushClipRect`/`popClipRect`), and declarative `onCursorQuery()` (never manual `setCursor`/`requestCursor` mutations).
3. **AI-First Closed Loop**:
   - Every major subsystem should be inspectable, configurable, and testable via `EngivixProjectTool` / `EngivixMCP` and Lua/Blueprint APIs so even someone who has never built a game can build, iterate, and ship games with AI assistance.
4. **Engine-First, Real-User-First (We Build an Engine, Not Just One Game)**:
   - Never treat a game project workaround (manual Python scripts, hand-edited JSON, hidden naming conventions like `Wheel_FL`, or one-off `.exmesh` hacks) as "done."
   - Always ask: **"Can a real user do this easily inside the Editor (1-click button, dropdown/picker, smart import, clear status badge/error) without knowing engine internals?"**
   - Every time you fix or configure something inside a vertical slice game, **also** build the reusable Editor/Engine feature (smart default, Details Panel UI, `SmartAssetPipeline` automation, or `EngivixProjectTool` command) so every future user and game gets it automatically.
5. **Zero Tar9i3 — Root-Cause, Industry-Standard Fixes Only (MANDATORY)**:
   - **Never stop at a game-file / JSON / `.exmat` / `.exlvl` patch ("tar9i3")** when the bug originates in the Engine, Renderer, Shader, Serializer, Editor UI, or `SmartAssetPipeline`.
   - **Never solve architectural limits by bumping hardcoded caps** (e.g., changing `MAX_SHADOW_POINT_LIGHTS` from `4 → 8` or `maxVersions` from `16 → 64`) when the real fix is a scalable, industry-standard system (e.g., Dynamic 2D Shadow Atlas, Virtual Shadow Maps, per-slot GPU resource pool, ring-buffered CBs) matching **UE5 / Unity HDRP / Frostbite / Doom Eternal**.
   - **Shared Primitives Over Per-Widget / Per-System Duplication**: When fixing or adding a reusable capability (e.g., `SScrollBar`, drag handles, cursor queries, asset helpers), **extract or reuse a shared Engine/EXUI primitive** rather than embedding duplicated rendering/hit-test/drag logic inside one widget or file (e.g. `SCodeEditor`).
   - **Proactive Pushback (Challenge Non-Standard Requests)**: Whenever the user asks for an approach that is fragile, non-scalable, not robust, or below industry standard, **explicitly flag it before implementing** and propose the better, production-grade alternative(s) with concise trade-offs (performance, VRAM, complexity). Only implement a temporary workaround if the user explicitly confirms they want it.
   - Fix the **Engine root cause first** (matching UE5 / Unity / Frostbite standards), rebuild the affected target, and verify it — only repair existing game project files **after** (or alongside) the real Engine fix.
   - If you ever have to apply a temporary data repair, **never report the task as fixed/done** until the permanent Engine-level fix is implemented and verified.
   - Always verify that edits to `.exlvl` / `.exmat` / `.exmesh` preserve valid `IDComponent`, `RelationshipComponent` doubly-linked lists, and material blend modes (never hand-hack JSON without checking invariants).
6. **Zero Unhooked / Dead Code — End-to-End Wiring Required (MANDATORY)**:
   - **Never stop at creating standalone classes/modules** that are only compiled and unit-tested without being **wired into the actual runtime, Editor, or API** (e.g., `Scene`, `AnimatorComponent`, `Renderer`, `CombatSystem`, `DetailsPanel`, Lua/Blueprint bindings, or `EngivixProjectTool`).
   - A feature is **NOT done** until a real user or running game actually executes it end-to-end (runtime call site + serialization/component if applicable + Lua/Editor exposure where relevant + verification test).
   - If scope or dependencies truly prevent full wiring in one turn, **explicitly label it as "Core only — NOT wired yet"** and immediately list the exact remaining hookup steps. Never imply it is active in-game when it is not.
7. **Always Suggest Next Steps (MANDATORY)**:
   - At the end of every completed task or fix, always propose **2–4 concrete, prioritized Next Steps** (fixes needed, unhooked gaps, polish opportunities, or next roadmap items) so the user can immediately choose what to tackle next.
8. **Ship Production-Grade First — No "Basic v1" (MANDATORY)**:
   - **Never ship a "basic v1" that needs 3–4 follow-up polish PRs.** Build it right, complete, and visually/functionally crisp on the **first pass**.
   - Before declaring any widget, feature, or system done, check every dimension upfront:
     - **Computed & DPI-Safe**: Real metrics (`TextUtils`), optical centering, `scale()` propagation, and single-source-of-truth layout/hit-test — zero magic numbers.
     - **Complete Interaction & States**: Hover, pressed, focused, disabled, empty, loading, error, keyboard shortcuts (`Esc`/`Enter`/arrows), cursor (`onCursorQuery()`), and mouse-leave/capture-lost resets.
     - **Edge Cases & Safety**: Zero/negative sizes, long text clipping/ellipsis, high zoom (`200%`) & low zoom (`45%`), high-DPI, reentrancy, and RAII clip/layer guards (`FScopedClipRect`).
     - **Design & Visual Parity**: Clean hierarchy, consistent Theme/Style tokens, crisp typography, and pixel-accurate alignment matching UE5 / Unity HDRP / Frostbite quality bar — no "AI-generated template" look.
     - **Verified Before Commit**: Targeted build, filtered tests (adding one when a new invariant is introduced), and live visual check when UI/rendering changes.
   - If a requirement is genuinely too big for one pass, **explicitly agree on a scoped slice** up front — never silently leave half-baked stubs or visual rough edges as "done".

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
     - **Physics / Gameplay / RollingSphere**: `*GameplayPhysicsAutomations*:*CombatTests*:*ECS*`
     - **Scene / Assets / Serialization / Packaging**: `*SceneTests*:*AssetManager*:*Prefab*:*Phase4Package*`
   - Only broaden the filter (or run the full suite) when modifying core foundation/engine headers shared across many subsystems, or when explicitly requested.
   - Combine `--gtest_filter` patterns with `:` when a change touches two specific areas (e.g. `--gtest_filter="*LuaGameplayAPI*:*EngivixUITests*"`).

3. **Packaging Safety**:
   - Before running `EngivixProjectTool.exe package`, verify that the target runtime executable (e.g., `RollingSphereGame.exe`) is not currently running so file copy/locking checks do not fail late.

4. **`EngivixUI` (`EXUI`) Submodule Rule (MANDATORY)**:
   - After any change inside `src/Runtime/Engine/src/EngivixUI/`:
     1. Build & run the filtered UI tests (`--gtest_filter="*EngivixUITests*:*SPopup*:*UIAnimationState*"`) — never push broken WIP to protected `main`.
     2. **Commit & push inside `EngivixUI` first** (`origin/main`).
     3. **Bump the submodule pointer in `Engivix`** and commit/push `origin/main`.
     4. **Sync the standalone mirror** (`git -C d:\DEV\Games\Cpp\EngivixUI pull --ff-only origin main`).
We have Pix CLI for Debug

## Vertical Slice Stress-Test Methodology

Engivix is validated and improved using **Vertical Slice Stress-Test** games — small, focused playable slices built specifically to exercise real engine/editor workflows and expose bugs, performance bottlenecks, and DX/UX gaps before scaling to larger titles:

- **`RollingSphereGame`** (completed baseline): Physics, portals, HUD/UI, audio, bloom/TAA, asset paths, and standalone packaging.
- **`Car Game` — Arcade Night Street Racer** (active current slice): Vehicle physics, night lighting, Temporal Froxel fog, SSR, and instancing.
- **Planned slices** (tracked in `VERTICAL_SLICES.md`):
  - **Mini Third-Person Action Arena**: Skeletal animation, IK, NavMesh, Behavior Trees, Gameplay Ability System (GAS), and VFX.
  - **Mini 5v5 Street Football / Stadium**: Crowd rendering, parallel animation, stadium floodlights, and team AI.

When issues or limitations surface while building a vertical slice, prioritize fixing the root cause in the engine/editor rather than working around it in the game project.

## Built-in AI & Project Tooling (`EngivixProjectTool` & `EngivixMCP`)

Engivix ships with closed-loop CLI/MCP tooling for game projects and built-in AI skills:

- **`EngivixProjectTool`** (`src/Programs/EngivixProjectTool/`): Headless CLI for project scaffolding (`create_project`), validation (`validate_project` — `.exproj`, `.lua`, `.exbp`, `.exlvl`), 60Hz headless playtesting (`run_playtest` with scripted inputs), schema/asset inspection, and standalone packaging (`package_game`).
  - Ninja binaries live under `build-ninja/bin/EngivixProjectTool.exe` (Release) and `build-ninja-debug/bin/EngivixProjectTool.exe` (Debug).
- **`EngivixMCP`** (`Tools/EngivixMCP/server.py`): Zero-dependency Python stdio MCP server wrapping `EngivixProjectTool` for Antigravity, Claude Code, Cursor, and other MCP hosts.
- **Built-in AI Skills** (`Resources/AISkills/`): `engivix-level-ecs`, `engivix-lua-gameplay`, `engivix-material-shaders`, `engivix-blueprint-graph`, `engivix-cpp-gameplay`, `engivix-project-workflow`, `engivix-ui-hud`.

