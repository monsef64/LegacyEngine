# Projects
Use one project per directory:

```text
MyProject/
  MyProject.legacy                 # structured JSON; version 29 with Luau
  Assets/                         # scripts, audio and other imported assets
  Settings/
    ProjectSettings.json          # project/editor-camera settings
    Rendering.json                # VSync preference
    InputSettings.json            # three-slot named button mappings (v2)
  .cache/thumbnails/               # disposable texture previews; not source assets
```

Save As copies assets/settings to the destination, refusing conflicting asset
content. Untitled data lives in an isolated temporary project until saved.
Distribute the entire project directory, not just the `.legacy` file. Projects
in the same directory share Assets and Settings. Legacy text formats and old
asset-directory references remain readable; saving writes the current layout
without deleting old project data. Scene limits: 10,000 objects, 16 MiB project
JSON and 64 KiB per script source. Runtime state, logs and history are not serialized.

## Levels

Use **File > New Level...** to create an empty level. The current
level is saved first (initially as `Main`). **File > Save Level** saves the active
world and editor camera. **Project > Levels** only selects an existing level;
New/Save are not duplicated there.
Levels belong to the project: `Assets/Levels/<name>.level` contains the scene JSON,
and `Assets/Levels/levels.json` records creation order and the current level.
Project Save/Save As carries these assets with the project. Existing single-scene
projects remain readable; the first level save creates their Main level.

Luau level functions include `loadLevel`, `loadLevelAsync`, `unloadLevel` and
`restartLevel`; requests are applied through native level services. See
[gameplay services](gameplay-scripting.md). Outside Play use the editor menus.
Stop restores the edit-time scene, camera, selection and undo history.

Right-click the Hierarchy root and choose **Rename Level...** to rename the active
level. This updates its `.level` filename and registry entry; duplicate or invalid
names are rejected without changing the current level.

## Object activity in saved levels

Inspector **Active** and `self:setActive(enabled)` persist the local activity
flag with the GameObject. Missing flags in old files default to active. Effective
activity also depends on parents; a disabled parent does not overwrite its
children’s local flags. Activity participates in scene Undo/Redo and Play/Stop
restoration. Script VM state is not serialized; attachment modules restart when the level plays.

Files with a Luau Script component use JSON version 29. Earlier supported scene
formats remain readable. The old component wire slots are not repurposed, and
unsupported retired script records are discarded on load rather than converted.

### Windows x64 build artifact

The **Windows x64 build** GitHub Actions workflow runs on pull requests, pushes
to main, and manual dispatch. It builds Release using MinGW-w64 GCC in MSYS2's
64-bit UCRT64 environment, Ninja, and vendored SDL (not MSVC). It uploads
`LegacyEngine-Windows-x64` containing the executable, required MinGW runtime
DLLs, runtime data and license. It does not run automated tests.

Mesh collider migration: shape value 4 now means a static triangle-mesh collider,
not Convex. New saves use `meshDetail`; `convexDetail` is still read from older
JSON files. Project > Fix Project rewrites supported scene data with current
fields and drops retired component data, including legacy UI Designer records. It
creates no backup files; make a separate project backup first if you need one.
