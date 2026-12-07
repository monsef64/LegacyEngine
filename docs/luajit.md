# LuaJIT scripting

LegacyEngine now embeds a statically linked LuaJIT 2.1 runtime instead of Luau.
The upstream revision and SHA256 are pinned in `cmake/LuaJIT.cmake`.
The engine no longer links the Luau VM, compiler, AST or bytecode libraries.

## Script compatibility

- New assets are `.lua`, using Lua 5.1 syntax with LuaJIT extensions.
- Existing `.lua`, `.ls` and `.luau` paths are still recognized, but **all** use
  LuaJIT's parser. Keeping a `.luau` suffix does not enable Luau syntax.
- Replace `x += y` with `x = x + y`; replace backtick interpolation with string
  concatenation or `string.format`. Remove type annotations, `type` declarations,
  `::` assertions and `continue`. Luau-specific library functions are not provided.
- LuaJIT's bit operations are under `bit`, not `bit32`. No `utf8` library is opened.
- The component and script component token are now `LuaScript` (update any
  `getComponent(LuauScript)` calls to `getComponent(LuaScript)`). Old serialized `LuauScript` components are
  accepted on load and written as `LuaScript` when saved. Back up old projects
  before resaving; script syntax is not automatically rewritten.
- Lifecycle functions, engine services, per-object state, cooperative `task`/`wait`
  and Inspector overrides retain their native bindings.

## Execution protection

Gameplay uses LuaJIT's **interpreter**, with its JIT engine explicitly disabled.
Compiled traces bypass instruction-count hooks, so enabling JIT without a different
interruption mechanism would weaken protection against runaway scripts.
The existing 100,000-instruction / 20 ms budget is checked every 1,000 interpreted
instructions. This does not preempt a long-running native engine/library call.
Hooks are global to a LuaJIT VM and cover its engine-managed coroutine threads.

The engine only opens base, table, string, math and bit libraries, then removes
runtime source loading, protected calls, user coroutines, environment mutation,
raw table writes and native module entry points. `ffi`, `jit`, `debug`, `package`,
`io` and `os` are not exposed. Memory allocations retain the engine allocator.
This restricted API is not a security boundary for hostile third-party code.

## Editor and Inspector

Syntax checking uses `luaL_loadbufferx(..., "t")` without executing source.
Inspector discovery no longer depends on Luau's AST: a conservative, bounded
scanner recognizes simple direct top-level assignments to literal numbers,
booleans, strings, nil, Vector3 constructors, asset constructors and component
lookups. Keep one assignment per statement; dynamic/ambiguous expressions are
not inferred. Comments and nested blocks are not evaluated.

For an initially nil typed slot, use an ordinary comment:

```lua
-- @export body RigidBody
body = nil
-- @export clip AnimationClip
clip = nil
```

Only known reference/component and asset types are valid hints; locals remain
private. An unhinted `target = nil` remains a GameObject slot.
The built-in editor keeps API and member completion using JSON metadata.
The Luau-specific VS Code companion, declaration files and publication workflows
have been removed rather than advertising incompatible language support.

## Building and SDKs

Normal source builds fetch the pinned source archive and invoke GNU Make to build
only its static archive. Install GNU Make in addition to the normal native
GCC/Clang or MinGW toolchain. This integration rejects MSVC and cross-compilation.
The release workflows already install Make on Linux and MSYS2.

`PRECOMPILED_LIBS=ON` requires dependency SDK **v5**, including LuaJIT's static
archive, generated header and matching public headers. It does not compile LuaJIT
from source. Older SDKs are rejected. The dependency publication workflow must
publish v5 before automatic downloads can succeed; until then use a locally
produced v5 SDK or the default source-dependency mode.

No executable-size reduction is claimed without measuring a matching release
build. Archive sizes alone do not measure linked executable contributions.

### SDK producer prerequisites

The SDK publication matrix installs GNU Make explicitly on both Windows MSYS2
and Linux. `tools/build_dependencies.sh` resolves that executable before starting
configuration and passes its absolute path to the LuaJIT producer (converted to a
native Windows path under MSYS2). Ninja remains the engine build tool. Prebuilt
consumers do not invoke Make or compile LuaJIT.

The automatic prebuilt command remains:

```sh
cmake -S . -B build-prebuilt -DCMAKE_BUILD_TYPE=Release -DPRECOMPILED_LIBS=ON
cmake --build build-prebuilt --parallel 2
```

All SDK matrix jobs must succeed before the workflow publishes `dependencies-v5`.
A failed Windows job blocks that release even when the Linux artifact succeeded;
repeating the consumer configuration cannot repair a missing release.
