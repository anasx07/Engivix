# Blueprint Audio Asset Picker Design

## Goal

Let Blueprint users assign sound files without hand-typing paths, whether editing the `SoundPath` pin on the graph or the selected node's Details panel.

## Approved Interaction

Use one shared audio path picker for audio Blueprint pins and their Details rows. It keeps a manually editable path, opens a searchable list of audio files from the Content Browser's Project and Engine roots, accepts files dragged from Content Browser tiles, and provides a `Use Selected` action that takes the selected audio file from Content Browser. The stored value is a VFS virtual path so it remains portable between editor locations.

Only `.wav`, `.mp3`, and `.ogg` files are selectable, matching the Content Browser's existing audio classification.

## Architecture

Add an editor-owned `SAudioAssetPathPicker` widget; it scans configured Content Browser roots, filters the visible sound list by query, validates dropped/selected extensions, and normalizes chosen paths with `VFS::ToVirtualPath`. Add a generic default-value widget factory hook to `SGraphPanel`/`SGraphNode`; the Blueprint editor supplies the picker for `SoundPath` inputs on `audio_play_2d`, `audio_play_at`, `audio_play_music`, and `audio_crossfade_music`. The Details panel uses the same picker and preserves undo/dirty behavior.

The generic graph UI receives only a widget factory callback and does not depend on Editor modules. Graph serialization and runtime pin types remain strings.

## Boundaries

- No changes to Blueprint runtime semantics or serialized pin types.
- Don't import or copy an asset when selecting it; store a virtual path reference.
- Non-audio assets and directory drops are rejected.
- Keep regular string fields unchanged on non-audio nodes.
