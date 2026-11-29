# Prebuilt Luau SDKs

Normal engine builds download **precompiled Luau libraries and matching headers**;
they do not clone or compile Luau source. The official native VM and compiler are
still used. Engine-specific bindings are compiled as part of `legacy_scripting`.

## Available packages

[Download the versioned SDKs](https://github.com/monsef64/LegacyEngine/releases/tag/luau-prebuilt-97b2f4bf-v1).

| Engine target | SDK archive |
| --- | --- |
| Linux x64 GNU, built on Ubuntu 24.04 | `luau-linux-x86_64-gnu.tar.gz` |
| Windows x64 MinGW-w64 UCRT64 | `luau-windows-x86_64-ucrt.tar.gz` |
| Experimental Windows 7 x64 MinGW-w64 MSVCRT | `luau-windows-x86_64-msvcrt.tar.gz` |

Each archive contains `include/`, `lib/`, `licenses/`, and `manifest.json`.
The libraries are `Luau.VM`, `Luau.Compiler`, `Luau.Ast`, `Luau.Bytecode`, and
`Luau.Common`. They are Release static libraries; no Luau runtime DLL is needed.
CLI tools, analysis/codegen libraries, web modules and tests are not included.

The upstream revision is `97b2f4bf9cd935bed666f3e643a3b749b4d22f38`.
CMake pins the release package version and per-platform SHA-256 values in
`cmake/luau-packages.json`. Downloads are reused through CMake's dependency cache.

## ABI compatibility

CMake verifies x86_64, platform/CRT, upstream revision, package version, C++17
and the default Luau vector/C-linkage settings. Linux accepts the SDK's GCC major
or newer (the published Linux SDK uses GCC 13, so GCC 16 is allowed). MinGW still
requires the SDK's exact GCC major and matching CRT. A configure-time compile/link
probe references the actual compiler and VM archives to detect incompatible
libstdc++ versions, ABI flags or libraries; it does not execute code or add tests.
MSVC, other architectures and arbitrary runtime combinations are not supported.
The Linux binary baseline is Ubuntu 24.04, matching engine CI; it is not a promise
of compatibility with older glibc distributions. Debug engine builds link the
Release SDK. Custom ABI-changing compiler flags are not supported.

## Offline or custom toolchains

Extract a matching SDK and configure:

```sh
cmake -S . -B build -DLEGACY_LUAU_ROOT=/absolute/path/to/extracted-sdk
```

The path must contain `manifest.json`, `include/`, `lib/` and `licenses/`.
This override trusts the supplied files rather than downloading/checksumming them,
but still validates the manifest and required headers/archives. It never falls
back to source compilation. Incompatible packages fail configuration clearly.

For cross-compilation, explicitly choose `LEGACY_LUAU_PLATFORM` if the MSYS2 CRT
cannot be inferred. Values are the three platform identifiers in the table's
archive names (without `luau-` and `.tar.gz`). Windows 7 always requires MSVCRT.

## Maintaining dependency packages

The separate **Luau prebuilt libraries** workflow compiles the pinned source for
all three targets and publishes a dependency release only after every target
succeeds. This is the only build path that clones/compiles upstream Luau.
It can be dispatched manually once the workflow is on the default branch.

For a new version, bump the package tag/version, build all targets, publish new
assets without overwriting the previous version, then update the engine's pinned
checksums and ABI expectations together. Changes to upstream headers, compiler,
vector ABI, linkage, or CRT require a matching binary rebuild. The release includes
`SHA256SUMS.txt` and upstream license notices. Third-party binaries stay in release
assets and build caches, not Git.

A local manual import/link walkthrough is preserved in
`docs/manual/luau/prebuilt.cpp`. It compiled and executed `Prebuilt Luau: 42` using
only imported archives/headers and the engine's compatibility header. Platform
SDK compilation succeeded in GitHub Actions for all three targets; that is not
full engine linking, desktop gameplay, or Windows 7 runtime validation.
