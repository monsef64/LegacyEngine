# Manual scripting scope verification

The engine embeds native Luau for gameplay and provides an integrated authoring
editor. See the [workflow](../scripting.md) and [runtime checklist](luau.md).

Screen-space UI is authored with the asset-backed Canvas component; the removed
UI Designer is not part of the workflow. Runtime source evaluation and pre-quit
interception remain absent. The Console displays diagnostics only. Opening/editing
source belongs to the editor, not the exported gameplay API. Do not restore removed
gameplay APIs while adding script-editor functionality.
