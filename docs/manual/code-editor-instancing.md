# Manual verification: code editors and default GPU instancing

No automated project tests were added or run. This checklist separates native
compile/authoring checks performed here from required desktop/GPU verification.

## Performed in the coding environment

- Generated the API/font headers through the actual new CMake statements.
- Built/linked the scripting runtime/checker with the worker-thread diagnostic helper.
- Compiled the new vendored text editor with the pinned ImGui headers and C++17.
- Native display-free ImGui walkthrough loaded the real embedded Roboto Mono font,
  built a 512×128 atlas, rendered script text (historical authoring probe; rerun for Luau) and produced two draw lists.
- A second native walkthrough opened the bundled FPS script through ScriptEditor,
  rendered 30 frames and joined its asynchronous checker before runtime shutdown;
  no buffer changes occurred (dirty=0).
- Linux syntax-only checks for editor/player/renderer translation units, using
  pinned dependency headers and the generated API/coding-font headers. Existing
  UI/icon/version declarations were placeholders in this reduced environment.
- Offline docs and whitespace validation checked separately.

These do not constitute full engine/player linkage, desktop input verification,
OpenGL shader compilation, screenshots, GPU performance measurements or Windows runs.

## Editor selection and settings

- With clean preferences, Integrated Editor must be selected. Old settings without
  a fifth line must keep grid/picker/theme/autosave values and default Integrated.
- Change each editor choice, restart and verify persistence. Undo/redo the setting.
- Double-click and context-edit `.luau` files, including names with spaces, quotes and
  Unicode. External launches must use argument arrays, not shell strings. Test a
  missing CLI, Linux Code/Zed, Windows Code.exe and Zed installations.
- Verify integrated panel show/hide, docking, Windows menu and layout reset. Hiding
  a dirty tab must not discard it; switching projects retains its original file path.

## Integrated authoring

- Syntax colors, clear fixed-width font, line numbers, fold/unfold, indent/unindent,
  paired brackets, word/line selection, clipboard and multiple cursors.
- Undo/redo through edits, deletes, paste, find/replace and completion.
- Complete `self`, catalogued globals and component members.
  Verify missing/unknown receivers do not show invented APIs. Compiler diagnostics
  check syntax only, not API/type correctness.
- Edit an unsaved syntax error, wait for debounce, inspect markers, click a
  diagnostic to jump. Fix it and verify stale worker results never reappear.
- Infinite/global print initializers must compile without execution. Oversized
  buffers must fail checking/saving, not silently truncate. Check multiple tabs.
- Ctrl+S/Save writes UTF-8; stop/restart Play to load it. File changes are authoring
  edits, not Play rollback. Play/runtime errors remain Console diagnostics.
- Close a dirty tab, hide panel, exit via menu/Alt+F4/window close. Exercise Save,
  Discard and Cancel alongside the existing project save dialog.
- Modify/delete a file externally, simulate write denial and recovery files. Save
  must report conflicts and retain the buffer. Do not overwrite a recovery backup.
- Close a tab/exit while a diagnostic job is running; verify orderly worker cleanup.

## Instancing correctness and defaults

- New/legacy projects enable instancing. Toggle/save/reopen/export and undo/redo.
- Repeated identical meshes/materials produce instanced draws; different textures,
  colors, normal strengths, shaders, checkerboards/layers/winding split batches.
- Compare nonuniform scales/rotations and negative scales against disabled mode.
- Preserve culling/LOD per object and static occlusion. Check >1024 instances.
- Transparent/lightmapped/animated/line/singleton draws must use ordinary paths.
- Check mixed layers with decals, shadows, particles, terrain/foliage/water, camera
  previews, detached Game, multiple views, project switch, Play/Stop and shutdown.
- Compare image correctness, GL error logs, CPU cost, actual draw calls and GPU
  timings on Linux and MinGW Windows. Instancing is not a guaranteed FPS increase.


The display-free ImGui walkthrough is preserved as `code-editor-native.cpp` beside
this checklist. Link it manually with the generated headers, native scripting/JSON
libraries, ImGui and `third_party/texteditor/TextEditor.cpp`, and run from the repo
root. It prints observations; it has no automated assertions or CI target.
