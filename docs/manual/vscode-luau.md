# Manual external-editor verification: vscode

- Install the editor and make its launcher available on PATH.
- Choose it in the engine's script-editor preference; open a `.luau` asset.
- Confirm `.lua` and `.ls` assets also open and saving is reflected in the engine.
- Use an appropriate Luau language extension/file association if desired.
- Do not assume external diagnostics understand engine `global` declarations.
- Return to the integrated editor and verify unsaved-buffer protection.

No dedicated engine extension package is currently shipped. These checks remain
manual; installation and desktop launch are not verified in this sandbox.
