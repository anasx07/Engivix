---
name: engivix-project-workflow
description: Project structure, .exproj configuration, EngivixProjectTool CLI validation/playtest/packaging, and Shipping vs Development rules for Engivix projects.
---

# Engivix Project Workflow

## Project Layout
- `<Name>.exproj` — Project manifest (`Name`, `EngineVersion`, `Language`: `"Lua"` or `"C++"`, `Mode`: `"3D"` or `"2D"`, `StartupLevel`, optional `RHIBackend`, `TargetedRHIs`).
- `Scripts/*.lua` — Gameplay & menu scripts (Lua projects) or `src/` + `build.bat` (C++ projects).
- `Content/` — Levels (`Levels/*.exlvl`), Materials (`Materials/*.exmat`), UI (`UI/*.exui`), Blueprints (`Blueprints/*.exbp`), Prefabs (`Prefabs/*.exprefab`), Meshes, Textures.
- `Config/` — Input & engine settings.
- `build/Development/` and `build/Shipping/` — Default packaged output targets.
- `.agents/skills/` & `AGENTS.md` — Editor-only AI guidance at project root (never packaged into game builds).

## Mandatory Path Rules
- Always use portable relative paths (`Content/Levels/Default.exlvl`, `Content/Materials/M_Ground.exmat`, `Scripts/Player.lua`, `EngineContent/models/Sphere.glb`).
- Never hardcode drive letters (`C:/...`, `D:/...`) or user profile directories inside assets or scripts.
- All files referenced dynamically from Lua or `.exlvl`/`.exmat` should keep explicit `"Content/..."` or `"EngineContent/..."` paths so `SmartBuildStripper` retains them during Packaging.

## Verification & CLI (`EngivixProjectTool.exe`)
Verify every change without launching the full Editor UI:
```powershell
EngivixProjectTool.exe dump-schema --out schema.json
EngivixProjectTool.exe validate --project <Project.exproj>
EngivixProjectTool.exe playtest --project <Project.exproj> --frames 60 --inputs "Key:W:0-30;Key:Space:32-35"
EngivixProjectTool.exe package --project <Project.exproj> --config Development
EngivixProjectTool.exe package --project <Project.exproj> --config Shipping
EngivixProjectTool.exe install-skills --project <Project.exproj>
EngivixProjectTool.exe inspect-anim --anim <file.exanim|dir> [--bones]
EngivixProjectTool.exe organize-outliner --project <Project.exproj> [--level <path.exlvl>] [--clear]
```

## Animation Inspection & Dual-Format DDC Cache (AI-First)
- Source `.exanim` files remain **pure JSON** for AI agents, Git diffs, and hand-editing.
- Runtime & `package` automatically pre-cook every `.exanim` into binary `ENGANIM1` v1 blobs inside `.engivix_ddc/Animations/` (content-hash keyed). Editing a `.exanim` JSON file automatically invalidates and re-cooks its binary entry.
- **Never dump raw `.exanim` JSON files into context** (they can contain thousands of keyframes). Always use `EngivixProjectTool inspect-anim` or the MCP tool `inspect_anim` to get a compact JSON summary (`durationSec`, `fps`, `totalFrames`, `channelCount`, keyframe counts, `notifies`, `hasCookedBinaryCache`, and optional `--bones` / `include_bones`).

## Development vs Shipping Builds
- **Development**: Copies Debug binaries (`Validation=true`) with loose `Content/`, `Scripts/`, and stripped `EngineContent/`.
- **Shipping**: Uses Release binaries (`Validation=false`, no debug console), strips unused `Content/` and editor-only `EngineContent/` (such as `Templates/` and `models/AI/`), and packs assets into zlib-compressed, protected `.pak` archives (`Content.pak`, `Scripts.pak`, `EngineContent.pak`, `assets/shaders.pak`).
