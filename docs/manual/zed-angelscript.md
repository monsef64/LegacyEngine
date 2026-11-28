# Manual verification: Zed AngelScript

## Installation and editing

- Install current Zed, Node 22+ and Rust; use `zed: install dev extension` on
  extensions/zed-legacyengine-angelscript. Confirm the WASM adapter builds and the
  pinned grammar loads. Select AngelScript (LegacyEngine) for .as files.
- Check Spin.as highlighting, strings/comments, brackets, indentation and outline.
- Complete self., Input::, self.position. and explicitly typed Vector3 locals.
- Hover translate and request signature help inside its parameter list.
- Insert lifecycle completion snippets. Navigate current-document declarations.
- Verify onStart offers a rename quick fix and self.position.x assignment warns.

## Native diagnostics and safety

- Configure a trusted absolute compilerPath in user LSP initialization options;
  restart the language server. Check invalid types and unsaved syntax errors.
- Clear the errors: old diagnostics must disappear. Edit rapidly and close files:
  canceled jobs must not publish obsolete results.
- Remove compilerPath: server logs must clearly state only basic checking remains.
- Configure an invalid path/timeout: incomplete checks must not imply clean source.
- Confirm global initializer loops are compiled but never executed by the checker.
- Exercise CRLF and Unicode error columns. Check source beyond 64 KiB is rejected.
- Save with checkOnChange false: save diagnostics still work.
- Missing Node should report an actionable adapter error, not install unknown binaries.

## Verification performed in the coding environment

- Node syntax check passed; no npm runtime dependencies are needed.
- A manual stdio LSP session initialized the server, opened an invalid unsaved
  buffer, received real native type errors, requested self member completions and
  hover, applied callback quick-fix generation and shut down cleanly.
- Built the pinned Tree-sitter grammar locally; all shipped queries compiled.
  The bundled Spin.as parsed without grammar errors.
- Offline documentation builds with the new Zed page and valid local links.
- Rust/WASM compilation, desktop Zed and Windows/macOS interactions are unverified
  locally. The release workflow is configured to compile/package the WASM adapter.
- No automated project tests were added or run.
