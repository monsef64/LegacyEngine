# Scene component icons and prefab persistence — manual desktop checks

No automated tests were added or run for this change.

Native desktop visual/runtime verification remains required. Saved scenes are now authoritative on load; explicit prefab saves propagate template changes.

## Current scripting scope

For current scripting checks, use [Luau verification](luau.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.

## Project-only attached children

The native Luau walkthrough also manually exercises prefab persistence:
`Project-only prefab children/structure/explicit save=1`. It creates an instance,
parents a new object and grandchild under it, saves/reopens the project, validates
links, checks the prefab document is unchanged, verifies the parent chain and
absence of template membership, then explicitly saves the prefab and checks all
four objects are template members. Editor/player syntax checks passed.

Desktop follow-up: check original template children are blue, newly attached
children retain ordinary text color, Save Project/reopen preserves that distinction
and tree, and Save to Prefab turns the saved additions blue. Check Undo/Redo and
Play/Stop without writing the prefab asset. Inactive objects still use disabled
text color. Scenes predating membership metadata show unclassified children with
normal text until explicitly saved to prefab. No automated tests were added/run.
