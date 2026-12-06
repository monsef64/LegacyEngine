# Reference assignment — manual verification

No automated tests or test targets added/run. `reference-picker.cpp` is a manual,
display-free ImGui walkthrough. It rendered the filtered hierarchy popup for three
frames and printed:

```
body child=1 parent=0 any object=1 mapped body payload=RigidBody timer payload=Timer
destroyed body accepted=0 popup rendered three frames
```

Build manually with src/.cache/SDL/GL/Luau AST include paths, the four core ImGui
sources and Luau.Ast/Luau.Common libraries. Editor/player syntax checks also passed.
This is not an interactive desktop verification of clicks or delivered drops.

Desktop follow-up:
1. Inspect ordinary script globals `target = nil` and
   `body = self:getComponent(RigidBody)`, check the automatically exposed drop-zone fields
   replace the old combo boxes. Drop Hierarchy objects and component headers.
2. Assign objects without Transform to GameObject slots. Reject mismatched header
   types and missing-component owners in typed slots. Try Timer/Recoil/Animator
   headers too: Inspector reorder IDs differ from scripting token IDs.
3. Click a field: searchable tree preserves parents and duplicate-name context.
   Nonmatching ancestors are dim and not selectable but can expand. Search finds
   matching owners with their ancestor context; None clears; Escape cancels.
4. Assign/clear Bone Attachment sources and TPS targets through drop and click.
   Reject invalid/nonanimated sources, self and descendants for TPS. Repeat with
   multiple selected owners and verify node/target initialization resets.
5. Undo/redo assignments, save/reopen, enter/exit Play, remove target components,
   destroy targets and switch projects with a popup open. No stale entity assignment
   or changes to the main Hierarchy selection; invalid drops leave values unchanged.
