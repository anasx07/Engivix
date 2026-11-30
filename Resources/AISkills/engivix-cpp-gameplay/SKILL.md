---
name: engivix-cpp-gameplay
description: Develop native C++ gameplay modules using ScriptableEntity, build.bat, Gameplay.dll hot-reload, and Release/Shipping packaging.
---

# Engivix C++ Gameplay

Only apply when `.exproj` sets `"Language": "C++"`. (Prefer Lua for Zero-C++ projects.)

## Architecture
- Custom gameplay logic subclasses `Engivix::ScriptableEntity` (`OnCreate()`, `OnUpdate(float dt)`, `OnFixedUpdate(float fixedDt)`, `OnDestroy()`).
- Use `Scene::IsEditor()` (or `Application::Get().IsEditor()`) when gating editor-only shortcuts like cursor unlock diagnostics (`Shift+F1`) so standalone packaged builds stay clean.
- Always keep asset paths relative (`"Content/..."`, `"EngineContent/..."`) so `SmartBuildStripper` tracks them cleanly.

## Building & Packaging
- Project root provides `build.bat`:
  - `build.bat Debug` builds `bin/Debug/<ProjectName>.exe` / `Gameplay.dll` for Editor hot-reload and Development packaging.
  - `build.bat Release` builds `bin/Release/<ProjectName>.exe` for Shipping packaging (`build/Shipping/` with `.pak` archives).
- Packaging from the Editor (`File -> Package Project`) invokes `build.bat` automatically for the selected configuration (`Development`, `Shipping`, or `Both`).
