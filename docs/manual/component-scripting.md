# Manual component scripting verification

Use the [Luau checklist](luau.md) and [component reference](../components-scripting.md).
Compile and run the spinner, character and native reference-override probes.
Verify component lookup returns nil when absent, addition/removal invalidates
references safely, whole-vector writes apply, and Play/Stop rolls back changes.
Exercise each component family and its native commands, bounds, asset paths,
notifications and read-only state. Full family-by-family verification is pending.

`script-parity-native.cpp` and `luau/walkthrough.cpp` are preserved manual console
sources, not automated test or CMake targets. Link against the engine's scripting,
JSON, input and native dependency libraries using matching generated headers.
