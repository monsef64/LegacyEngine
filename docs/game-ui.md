# Gameplay UI availability

AngelScript does not expose gameplay UI widgets, a GUI namespace, document Canvas
components or a per-frame UI callback. No replacement gameplay UI system is included
in this initial integration.

Dear ImGui remains in use for the editor, built-in picker and loading overlay.
These native interfaces are not gameplay script bindings. The Console is a
read-only diagnostics panel, not an interactive interpreter.

Use the [API reference](scripting-reference.md) for the complete available script
surface. Unsupported scene records from retired UI components are consumed and
discarded when loading older files; back up projects before resaving them.
