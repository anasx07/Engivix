# Blueprint Audio Asset Picker Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox syntax for tracking.

**Goal:** Replace plain-text-only sound selection in Blueprint audio nodes with an asset picker while preserving manual path entry.

**Architecture:** Add a shared editor widget that lists audio assets in the Content Browser roots and accepts selection, `Use Selected`, and drag-drop paths. Expose it to Blueprint graph string pins through a generic `SGraphPanel` default-widget factory, and reuse it in the node Details panel.

**Tech Stack:** C++23, existing EngivixUI widgets, Content Browser, VFS virtual paths.

**Spec:** `docs/superpowers/specs/2026-11-30-blueprint-audio-picker-design.md`

## Global Constraints

- Keep serialized `SoundPath` pin type as String.
- Only accept `.wav`, `.mp3`, and `.ogg`.
- Store VFS virtual paths, not absolute machine paths.
- Do not couple generic graph UI code to Editor modules.
- Do not add or run tests unless requested.

## Review Focus

- A selected non-audio browser item cannot be assigned.
- A dropped non-audio file/directory is rejected without changing the current value.
- Choosing from either Project or Engine roots produces a runtime-resolvable virtual path.
- Undo/dirty notifications still fire after edits from either picker instance.
- Ordinary string pins retain their current text editor.

---

### Task 1: Shared audio path picker

**Files:**
- Create: `src/Editor/src/Editor/UI/Widgets/SAudioAssetPathPicker.h`
- Modify: `src/Editor/src/Editor/ContentBrowser/SContentBrowser.h`

**Interfaces:**
- `SAudioAssetPathPicker::path(std::string)` initializes the visible/current value.
- `SAudioAssetPathPicker::onPathChanged(std::function<void(const std::string&)>)` reports the normalized path.
- `SContentBrowser::getRoots()` exposes the roots already shown by Content Browser.

- [x] Build one editable path field with a searchable audio list, a `Use Selected` button, and audio-only drop handling.
- [x] Scan configured roots for `.wav`, `.mp3`, and `.ogg`; convert chosen physical paths with `VFS::ToVirtualPath`.
- [x] Read current Content Browser selection through `EditorUI::GetContentBrowser()->GetSelectedPaths()` and reject selections that are not audio files.

### Task 2: Graph pin widget extension

**Files:**
- Modify: `src/Runtime/Engine/src/EngivixUI/Editor/GraphNodes/Widgets/SGraphNode.h`
- Modify: `src/Runtime/Engine/src/EngivixUI/Editor/GraphNodes/Widgets/SGraphNode.cpp`
- Modify: `src/Runtime/Engine/src/EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h`
- Modify: `src/Runtime/Engine/src/EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.cpp`

**Interfaces:**
- `SGraphPanel::stringPinDefaultValueWidgetFactory(...)` supplies an optional editor widget for a String input pin.
- `SGraphNode` uses the custom widget only when the factory returns one; all other pins keep the current default editor.

- [x] Thread the optional factory from each graph panel to its node widgets without adding Editor includes or serialized state to graph types.
- [x] Invoke the factory for `SoundPath` input pins on the four audio play nodes and call the graph's existing changed callback when the pin value changes.

### Task 3: Blueprint integration and Details reuse

**Files:**
- Modify: `src/Editor/src/Editor/Panels/BlueprintEditorPanel/BlueprintEditorPanel.cpp`
- Modify: `src/Editor/src/Editor/Panels/BlueprintEditorPanel/BlueprintDetailsPanel.cpp`
- Add: `src/Editor/src/Editor/Panels/BlueprintEditorPanel/BlueprintPinCommands.h`

**Interfaces:**
- Blueprint graph factory creates `SAudioAssetPathPicker` bound to each audio `SoundPath` pin and editor state.
- Selected-node Details row creates the same picker and commits through `ChangePinDefaultValueCommand`.

- [x] Configure the picker with the current editor's Content Browser and preserve node dirty/undo notifications.
- [x] Keep manual editing available and re-render Details when the selected node's pin value changes.

### Verification

- [ ] Run `git diff --check` on changed files.
- [ ] Do not run build/tests unless requested; manually inspect factory registration, path normalization, drag validation, and Details/graph callbacks.
