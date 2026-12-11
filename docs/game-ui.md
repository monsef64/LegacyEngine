# Gameplay UI Designer

LegacyEngine stores screen-space gameplay UI with each scene and renders it with
RmlUi in editor Play mode and exported games. Open **Windows → UI Designer**
to create a UI Canvas. Its **2D Mode** is the authoring view; **3D Mode** hides the
canvas in the editor without changing how the game renders it.

## Designing a canvas

Choose a reference width and height, or use **Match Game** / **Match Screen** to
size the canvas to the current game view or display. Drag Panel, Text, Button,
Checkbox, or Slider from the palette onto the canvas. Select an element in the
canvas or hierarchy to edit its name, text, type, anchor, position, size, colors,
font size, visibility, enabled/input-blocking state, value, and event names.
An optional background image path is relative to the project's `Assets` directory;
images are decoded by the engine and can also be embedded in an exported game package.

The nine anchors are left-top, left-middle, left-bottom, middle-top, center,
middle-bottom, right-top, right-middle, and right-bottom. Position is an offset
from the selected anchor in the canvas reference coordinates. Canvas elements are
saved with the scene and participate in editor undo/redo.

The canvas preview is visible in the editor only while its mode is 2D. It is not a
world-space canvas. Gameplay UI renders over the Game view while playing and in
the standalone exported player, regardless of the editor preview mode.

## Luau events

The UI Designer's event fields use LegacyEngine's queued `on` / `off` / `emit`
event system. A button's default click event is `ui.clicked`; checkboxes and
sliders also emit `ui.changed`. Interactive elements emit `ui.entered` on hover
and `ui.left` when the pointer leaves. Event names can be changed or cleared on
individual elements.

Each UI event callback receives the element's numeric ID and name. Change events
also receive the checkbox boolean or slider number; click events for checkboxes
and sliders receive the current value as a third argument. For example:

```lua
local clickToken

function onStart()
    clickToken = on("ui.clicked", function(elementId, elementName, value)
        print("UI clicked", elementId, elementName, value)
    end)

    on("ui.changed", function(elementId, elementName, value)
        print("UI changed", elementName, value)
    end)
end

function onDestroy()
    if clickToken then off(clickToken) end
end
```

Callbacks are queued and delivered through the normal Luau event pump; they do not
run inside the renderer. A UI element with **Blocks game input** enabled prevents
its pointer interaction from also triggering 3D mouse-picking callbacks. The
Debug Console remains a read-only diagnostics panel, not an interpreter.
