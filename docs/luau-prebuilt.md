# Scripting dependency migration

The separate Luau prebuilt SDK is no longer used. Its download manifest, build
scripts and publication workflow have been removed.

The engine now uses [LuaJIT](luajit.md). Normal builds compile its pinned static
archive with GNU Make; precompiled-dependency builds require the v5 dependency
SDK, which includes LuaJIT and matching headers. Old `LEGACY_LUAU_ROOT` and
`LEGACY_LUAU_PLATFORM` options no longer apply.

This page retains its historical URL for existing documentation links.
