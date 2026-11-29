# Manual verification: VS Code AngelScript

No automated test suite is required/run for this extension.

## Packaging and setup

- Build LegacyScriptCheck with the pinned SDK; package the VSIX using Node 22/npm.
- Install the VSIX in desktop VS Code; open a trusted game folder and select
  AngelScript (LegacyEngine). Verify conflicting `.as` associations can be changed.
- Configure a matching absolute checker path. Check the status bar reports compile OK
  for Spin.as. Remove/misconfigure the path: basic checks must not imply compile success.
- Repeat on Linux and Windows MinGW-w64 distributions, including directories with spaces.

## Editing

- Complete self., Input::, typed Vector3 locals and self.position.; verify no retired
  component/spawn/audio API is suggested. Exercise strings/comments and empty files.
- Hover and signature-help translate/rotate, Input actions, print and Vector3.
- Insert each lifecycle snippet. Navigate current-document functions/locals via Outline
  and definition. Check duplicate names are not mistaken for scope-perfect semantics.
- Enter onStart: verify the rename quick fix. Edit self.position.x: verify copy warning.

## Compiler and execution boundary

- Compile unsaved syntax errors, unknown methods, wrong parameter/return types and
  invalid lifecycle signatures. Verify Problems ranges, severities and clearing.
- Type/edit rapidly; obsolete compiler results must not replace new-buffer results.
- Close a buffer or disable the extension while compiling: child jobs are terminated.
- Check an infinite loop in a global initializer: compile returns without running it.
  Check a print global initializer: it must not emit game log output.
- Check non-ASCII text preceding an error, CRLF files, empty source and >64 KiB source.
- Set an unavailable checker/too-short timeout; status/output must report incomplete
  checks, not clean compilation. Check a process writing excessive output is terminated.
- In Restricted Mode no checker process starts. Grant trust, then verify checks resume.
- During engine Play, check runtime null/Transform failures still use Console/log;
  VS Code is not a runtime breakpoint debugger.

## Validation performed in the coding environment

- Built and linked the checker with the pinned AngelScript 2.38.0 SDK on Linux.
- Manually compiled Spin.as, invalid argument types and retired callback names.
- Compiled an infinite-loop global initializer without executing it.
- JavaScript syntax and VSIX packaging checked separately.
- Desktop VS Code and Windows interaction remain manual checks, not verified here.
