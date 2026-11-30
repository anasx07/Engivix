---
name: engivix-ui-hud
description: Author game HUDs and menus in Content/UI/*.exui using IGUISerializer widget types, anchors, offsets, InputGlyphs, and Lua UI.SetBinding data binding.
---

# Engivix UI / HUD (`.exui`)

## Supported Widget Types (`IGUISerializer`)
Root is typically `"CanvasPanel"` with a `"Children"` array containing:
- `"Text"` — `Text`, `FontSize`, `BindPath`, `Color` (`[r, g, b, a]`)
- `"Button"` — `Label`, `OnClickFuncName`, `FontSize`, `Color` (optional `HoverColor`, `PressColor`, `HoverScale` default `1.04`, `PressScale` default `0.95` — spring-animated hover/focus/press states!)
- `"ProgressBar"` — `Value` (`0..1`), `BindPath`, `Color`
- `"Slider"` — `Value`, `Min`, `Max` (optional `BindPath`, `OnValueChangedFuncName`)
- `"Image"` — `TexturePath`, `TintColor` (or `Color`)
- `"Box"` / `"StackPanel"` / `"VerticalBox"` / `"HorizontalBox"` — Auto-layout stack container supporting `Orientation` (`"Horizontal"` or `"Vertical"`), `Spacing` (float gap in px), `Padding` (float or `[left, top, right, bottom]` / `[horiz, vert]`), and `Children` (with optional child `HAlign`: `"Left"|"Center"|"Right"|"Fill"` and `VAlign`: `"Top"|"Center"|"Bottom"|"Fill"`).
- `"Border"` (or `"Panel"` / `"Modal"`) — `BackgroundColor`, `BorderColor`, `BorderThickness`, `CornerRadius`, `Padding`, `Children`
- `"InputGlyph"` — `ActionName` (`"Jump"`, `"Interact"`, `"Cancel"`, `"Fire"`, `"Aim"`, `"Sprint"`, `"Crouch"`, `"Pause"`), `Device` (`"Keyboard"`, `"Xbox"`, `"PlayStation"`, `"Nintendo"`), `ButtonGlyph` (`"A"|"B"|"X"|"Y"`), `GlyphSize`

Every widget accepts `Name`, `Anchor` (`"TopLeft"`, `"TopRight"`, `"BottomLeft"`, `"BottomRight"`, `"Center"`, `"TopCenter"`, `"BottomCenter"`, `"CenterLeft"`, `"CenterRight"`, `"Fill"`), `Pivot` (`[0.5, 0.5]` centers automatically without manual negative half-size offsets!), `Offset` (`[x, y]`), `Size` (`[w, h]`), `HAlign`, `VAlign`, `Visibility` (`"Visible"`, `"Hidden"`, `"Collapsed"`), `VisibilityBindPath` (edge-triggered bool/string binding key — syncs on change without fighting `UI.SetVisible`), and `AnimatePopup` (`true` for smooth scale+fade reveal AND exit fade-out/scale-down).

Lua UI Helpers:
- `UI.SetBinding(path, val)` (supports `string`, `number`, or `boolean`)
- `UI.SetVisible(entityOrNil, widgetName, visibleBool)` / `UI.IsVisible(entityOrNil, widgetName)`
- `UI.SetText(entityOrNil, widgetName, text)` / `UI.OnClicked(entityOrNil, buttonName, fnOrName)`
- `UI.SetFocus(widgetName)` / `UI.Navigate("Up"|"Down"|"Left"|"Right")` / `UI.Submit()` / `UI.GetFocused()` (focus navigation also works automatically via Arrow keys / Enter and Gamepad D-Pad / Left Stick / A when `Input.SetCursorLocked(false)`)

## Layout & Overlap Guidelines
- Wide keyboard keycaps (`SPACE`, `SHIFT`, `ENTER`) expand horizontally (`GlyphSize * AspectRatio`, e.g., `26 * 2.4 = ~62px` for `SPACE`): give `Size` at least `[68, 28]` and leave at least `+78px` from the keycap's `Offset.x` before placing companion `"Text"` labels so the keycap never overlaps adjacent text.
- Bind dynamic HUD values from Lua via `UI.SetBinding("Rolling.CoinsText", "COINS: 3 / 8")` or numeric `"Rolling.SpeedRatio"` matching `"BindPath"`.
- For buttons with `"OnClickFuncName": "OnPlayClicked"`, define `function OnPlayClicked() ... end` on the Lua script attached in the same scene.
