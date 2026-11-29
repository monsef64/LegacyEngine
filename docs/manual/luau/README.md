# Native Luau manual verification

`walkthrough.cpp` is a manual executable source, not a test target. Link it
against the production `legacy_scripting` dependencies and generated engine
version header. Run from a scratch checkout directory: it writes
`.cache/luau-assets/Example.luau`. No automated test integration is provided.

Observed on the sandbox's native Linux build:
- Two exported fields discovered; numeric override is 5.
- RigidBody Inspector reference resolves, and velocity.x becomes 1.
- Typed locals and interpolated strings compile and execute in native Luau.
- Event payload is `42 world`; level notification receives `Example`.
- Cooperative task resumes; update can access self and mouse delta.
- Destroy callback runs; serialization roundtrip yields two objects.

The editor and player translation units also pass C++17 syntax checks with
cached dependency headers. These checks do not prove production linking,
desktop input/rendering, API completeness, or MinGW-w64 compatibility.

Remaining manual checks: runaway-loop interruption/recovery, nested tasks,
all gameplay service families, editor Play rollback, screenshot/brightness,
standalone pacing, Code/Zed workflows, and full native platform builds.

## Precompiled SDK import

`prebuilt.cpp` is a standalone manual compiler/VM link walkthrough. Link it with
the imported `Luau.Compiler` and `Luau.VM` targets from `cmake/LuauPrebuilt.cmake`
and include the engine `src/` directory. A locally packaged GCC 12 SDK configured,
linked and executed `Prebuilt Luau: 42` without compiling upstream sources in the
consumer build. Public SDKs are built separately for the engine CI toolchains.
The package importer rejects platform/CRT, revision and GCC-major mismatches.
