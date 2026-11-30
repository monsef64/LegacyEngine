# Prefab workflow

A `.prefab` asset stores a reusable object hierarchy, native component settings
and Luau attachment paths. It is an asset format, not a script constructor.

## Create and instantiate

1. Build an object hierarchy in the level.
2. Drag its root from Hierarchy onto the Asset Browser. The browser creates a
   uniquely named `.prefab` file in the current folder and links the original
   object to it. Linked roots and saved template members are blue in Hierarchy.
3. Drag a prefab asset onto Scene, or right-click it and choose **Instantiate in
   level**.

Asset/mesh references remain project-relative. References to objects outside the
saved subtree are cleared; a prefab does not capture the rest of the level.
Nested asset links are flattened when saving a prefab: this is not a prefab
variant/override system.

## Project-only attached children

Parenting an object beneath a prefab instance does **not** write the prefab asset
or make that object a template member. New children (including their subtrees)
retain normal Hierarchy text color. Save Project / Save Level stores their parent
structure and components in the scene; reopening preserves these scene additions
without replacing the instance from its template.

Use Inspector **Save to Prefab** explicitly to include those children in the
asset. After that save, they become blue template members. The isolated prefab
window's **Save Prefab** is also an explicit asset save. Ordinary project saves,
autosaves, parenting and Play do not apply changes to the prefab asset.

Membership is serialized separately from parenting (project JSON version 30).
Older scenes without membership metadata keep linked roots blue and conservatively
show unclassified children in normal color until an explicit prefab save. Opening
an older scene never modifies its prefab asset to infer membership.

## Isolated Prefab Window

Double-click a prefab asset, or choose **Edit Prefab** from its context menu.
The **Prefab Window** controls an isolated edit mode: Hierarchy and Scene now
contain only the prefab, not the level. The level, camera, selection and history
are kept separately. Newly created objects are parented under the prefab root.
Keep exactly one Transform root; saving rejects disconnected roots.

- **Save Prefab** / **Ctrl+S** writes the linked asset. It refreshes linked instances
  in the retained level and affected saved `.level` files in the project's Assets.
- **Exit Prefab Mode** restores normal level editing. Unsaved prefab edits are
  discarded; save first if you want to retain them.
- Play and project/level file actions are disabled during isolation.

Refreshing preserves each instance root's identity, parent and placement
(position/rotation/scale). Other component values and child trees are replaced
from the prefab; child entity identities and instance-specific edits are **not**
preserved. There is no override/Apply/Revert UI. Saving a prefab file is an asset
operation, not a reversible asset-file edit. Save the project/level normally to
persist the refreshed active scene. Missing/broken prefab files report errors.

## Luau attachments

Prefab cloning preserves each Luau component's `.luau`, `.lua`, or `.ls` path and enabled flag.
Each active instance gets its own module and owner handle during Play. Runtime VM
globals are not stored in prefab files. Attach scripts through Inspector before
saving a prefab; see [Luau integration](scripting.md).

Use the `spawn` prefab/object factory and `destroy(object, delay)` for runtime
instantiation and scheduled destruction; see the [reference](scripting-reference.md).

## Exported games

Project `.prefab` files remain export dependency roots, along with their discovered
assets and referenced `.luau` source files. Unrelated assets are filtered unless
explicitly included through Settings/ExportAssets.json. Re-export with the updated
editor/player to package changes. Paths are project-relative and case-sensitive
on Linux. Missing or invalid prefab files report their requested path in logs.
