# Lua parity port and multi-object editing — work in progress

Historical comparison: `f7213f73e710be96b6f3b1009d1fa1e2f534a918`
(PR 127, last Lua snapshot). This is **not a claim of complete Lua API parity**.
The former UI Designer and Lua component/serialization system are not being
restored; screen-space UI uses asset-backed Canvas components. Runtime eval and
pre-quit blocking remain absent.

## Luau scripting

Use the [current reference](../scripting-reference.md) and [manual checklist](luau.md).
Native legacy `on…` callbacks, component references, tasks and events are restored.
The current VM walkthrough results are in [luau/README.md](luau/README.md); a full
binding audit and desktop/platform verification remain pending.

## Multi-object editing additions

- Ctrl+D/menu Duplicate and hierarchy context Duplicate duplicate the selected
  forest, including each descendant once, preserving root parents and world poses.
- Camera target, TPS target, Bone Attachment source and parent links between
  separately selected roots are remapped to the corresponding copies. External
  references remain external. Copies become the selected roots.
- The shared object copier also now includes Decal, CloudSystem, Fog and River,
  which were missing from the previous copy path.
- Move/Rotate/Scale use a common gizmo for the selected roots. Selecting both a
  parent and descendant does not apply the transform twice. Children follow via
  the native hierarchy update.
- Center pivot uses the mean of selected root origins; pivot mode uses the primary
  object's origin. Local orientation follows the primary rotation; world mode
  follows world axes. Group rotation/scale also reposition roots around the pivot.
- Capsule/cone selections use uniform group scaling. This is TRS editing, not a
  general shear operation for arbitrarily rotated/nonuniformly scaled objects.
- RigidBodies on selected roots and descendants are temporarily held during a
  group gesture and restored on completion, with velocities reset (same rest-on-
  release policy as single-object editing).
- Undo/redo snapshots retain the selected entity set as well as the primary.
  A released gizmo gesture is recorded as one scene edit, not one per object.
- Collider-face resizing remains a single-object operation, not a group operation.

## Remaining parity work

A subsequent pass added raw input, Inspector references, native component
mutation, random/quaternion/camera/material/skybox/audio/query/recoil helpers and
level callbacks. See [its exact inventory](../luau-services.md).
Platform Screen/Game/File services, event payloads/event waits, and a complete
implementation/field-handler audit remain unfinished. The former UI Designer's
event-authoring workflow is removed; runtime evaluation and pre-quit behavior
remain excluded.

## Manual verification

No automated tests are added or run. Validation so far: runtime/checker build,
manual compile-only stdin exercise of the added direction/velocity/navigation
callbacks, and Linux editor translation-unit syntax compilation. Desktop mouse
interaction, OpenGL rendering and Windows compilation have not been verified.

Pending desktop walkthrough:

1. Ctrl-select two unrelated parents, each with children; duplicate from Ctrl+D,
   menu, and a context menu opened on a selected row. Confirm both copies and
   children, remapped target/source links, retained external references and names.
2. Select parent and child together; duplicate once, then move/rotate/scale.
   Confirm the child is neither copied nor transformed twice.
3. Exercise local/world orientation, center/pivot, Ctrl snapping, capsule/cone
   constraints, nested selected roots and unselected parents.
4. Undo/redo each operation; verify primary and multi-selection, references,
   poses and component contents. Repeat with physics bodies on children.
5. Finish a drag by releasing outside Scene, disabling gizmos, changing selection
   and entering Play. Verify all held bodies are restored and no stale gesture.
6. Run a navigation script with all six callbacks; cause moving/arrived/stopped,
   blocked/unreachable, disable/re-enable the owner and remove/re-add its agent.
   Confirm status edges, callback order, signature diagnostics and no catch-up.
