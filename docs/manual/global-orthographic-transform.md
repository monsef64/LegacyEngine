# Manual verification: global fields and orthographic transform handles

No automated tests added or run. Verify Linux/OpenGL desktop and Windows MinGW-w64.

## Orthographic editor movement

- Select a cube, switch the Scene center cube to orthographic, and drag each
  visible axis arrow and plane handle. Small pointer motion must produce smooth,
  bounded movement instead of large positive/negative jumps.
- Repeat with objects far from the camera target, after pan/zoom, near the view
  edges, at several camera distances and in front/back/left/right/top/bottom views.
  Exactly view-aligned (screen-degenerate) axes should not cause runaway movement.
- Repeat World/Local, rotated/scaled/parented objects, origin/center pivot,
  Ctrl snapping, multi-selection, rigid bodies and camera/light objects. Confirm
  hierarchy undo/redo and restoring the rigid body after release/focus loss.
- Rotate/scale in orthographic and perspective views; projected handles must stay
  aligned with objects. Perspective dragging and collider face editing must retain
  existing behavior. Toggling projection must not alter scene Camera components.

## Current scripting scope

For current scripting checks, use [AngelScript verification](angelscript.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
