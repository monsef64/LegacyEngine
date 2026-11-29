# Changelog

## 0.3.0 — AngelScript gameplay API preview

- Complete catalogs for 33 native component types and 390 reviewed properties.
- Typed `GetComponent(@handle)` output lookup; obsolete per-type getters removed.
- Physics, Scene, Levels, Tasks, Events and SaveData namespace assistance.
- RayHit members and native contact, mouse and playback callback completions.
- Callback snippets without an `on` prefix, including Awake.
- Better call insertion: quote required string arguments, preserve optional defaults,
  and insert `@` for output handles such as ray hits.
- Native compiler diagnostics use a separately installed, matching LegacyScriptCheck.

This is an extension-only prerelease, not a verified engine/player distribution.
The gameplay APIs require the corresponding AngelScript runtime; old Lua engine
builds do not acquire these APIs by installing an extension. No removed gameplay UI,
eval, internal code editor or pre-quit hooks are restored.

VS Code ships an installable VSIX. The Zed archive contains development-extension
sources: Zed/Rust must build the WASM adapter and fetch the pinned grammar. The
adapter and desktop editor integration have not been verified in this environment.
