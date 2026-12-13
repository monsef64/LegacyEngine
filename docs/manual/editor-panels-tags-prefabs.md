# Editor panels, tags and prefab fields — manual verification

No automated tests added or run. Native walkthrough passed registry save/load,
GameObject tag property/method assignment/read/compare, project disk roundtrip,
Prefab constructor discovery and spawn from a prefab-path global. Observed:
`Tags scripting/registry/disk and prefab-field spawn=1`.

Desktop checks still required:
- New default dock places Script Editor beside Console/Assets, without duplicate
  Integrated Editor tabs. Open/close from View and Settings; save/restart layout.
- Drag the script-folder pane width and source/diagnostics boundary at narrow and
  wide sizes. Folder and script icons appear; selection retains full paths.
- Trigger completion and scroll vertically/horizontally or drag the scrollbar.
  Suggestions must not escape the source area; test bottom/right edges and resizing.
- Right-click enabled/disabled component headers, Script and Camera. Toggle state,
  Undo/Redo and save/reopen; no header checkbox. Object Active/Static remain.
- Project has Engine Settings and Tags, not a Levels submenu. Engine Settings
  includes editor camera far distance; Backface checkbox is absent and old disabled
  settings cannot disable culling.
- Layer rows show no Remove button. Right-click/Delete opens confirmation; Cancel
  changes nothing. Confirm reassigns scene objects and clears query mask bits.
- Add/rename/delete tags, choose in Inspector, duplicate, save/reopen, prefab save/
  spawn and Play rollback. Registry edits affect current scene assignments only;
  existing level/prefab assets must not be silently rewritten.
- Attach PrefabField.luau, drop a prefab onto its automatically exposed field and run.
  Drop outside-root files/directories and wrong types on filtered pickers; reject.
  Strings remain path fields, not live GameObject references.
