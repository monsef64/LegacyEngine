# Prefab lighting, suspension and animation view modes

## Implemented in this change

- Prefab Scene view gets a render-only warm key, cool fill and ambient floor.
  No helper entities or components are added to the edited world.
- Anti-roll strength and its suspension load-transfer behavior are removed.
  Existing saved settings are tolerated as ignored JSON keys. Center-of-mass
  offsets and spring/damper suspension are retained.
- Dope Sheet / Curves controls align to the right of the Animation status row.

## Requested work not implemented in this change

The broader request remains incomplete. The following need further implementation,
not just UI labels or placeholders:

- Reversible import-time mesh combining, including compatible animated/skinned
  parts, preserving skeletons, material sections and original removable parts.
- Automatic import-time prewarming of both icon and hover previews for every
  supported asset type, using the default project cache and bounded scheduling.
- Named script component lookup, safe cross-script field/function access and
  animation events targeting a specific attached script component.
- File > Export with required game/company/version/start-scene/icon settings.
- Standalone Windows and Linux game players, Windows executable icon/version
  resource stamping, and authenticated encrypted chunk packaging/readback.
- Exported layout: GameName.exe (Windows) or GameName (Linux), with a sibling
  GameName_Data directory containing encrypted data chunks. Linux has no Windows
  EXE version-resource equivalent; platform metadata must be handled separately.

The export pipeline must use reviewed cryptography with authenticated chunks,
validated paths/manifest limits, bounded streaming, explicit key handling and
failure-safe output staging. Shipping players must be able to decrypt their data,
so encryption cannot guarantee protection against extraction. No exporter, player
or encryption functionality is claimed by this change.

## Current scripting scope

For current scripting checks, use [AngelScript verification](angelscript.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
