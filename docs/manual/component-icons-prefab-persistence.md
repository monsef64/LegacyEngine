# Scene component icons and prefab persistence — manual desktop checks

No automated tests were added or run for this change.

Native desktop visual/runtime verification remains required. Saved scenes are now authoritative on load; explicit prefab saves propagate template changes.

## Current scripting scope

For current scripting checks, use [AngelScript verification](angelscript.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
