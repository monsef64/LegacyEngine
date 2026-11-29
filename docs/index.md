# LegacyEngine documentation

[AngelScript API reference](scripting-reference.md)

LegacyEngine is a C++17 3D editor with AngelScript scripting, built on SDL3 and OpenGL.

![LegacyEngine editor](screenshot.png)

## Get started

1. [Build and run the engine](building.md), or download an engine release artifact.
2. Learn the [editor workflow](editor.md) and [project/asset layout](projects.md).
3. Start with [Learn AngelScript](learn-angelscript.md), then read the [integration guide](scripting.md) and [API reference](scripting-reference.md).
4. Create reusable [prefab assets](prefabs.md) or build a [first-person character](first-person.md).
5. Build a [native vehicle](vehicles.md) with suspension, steering and brakes.
6. Add [water surfaces and bone attachments](water-and-attachments.md).
7. Configure [lighting](lighting.md), [materials](materials.md), and [skyboxes](skybox.md).

## Learn AngelScript

[Learn AngelScript](learn-angelscript.md) teaches variables/types, lifecycle events,
conditions, functions, vectors, object handles, timers, loops and helper classes.
Its examples use current bindings rather than hypothetical engine APIs.

## Downloadable documentation

Release packages include the same offline HTML/CSS site in `docs/`. The workflow
also publishes **legacyengine-docs**; tagged releases attach `legacyengine-docs.zip`.
Open `index.html` directly without a server, JavaScript or network connection.
**Help > Documentation** and **Help > AngelScript Reference** open the packaged pages.

## Build this documentation

Requires Python 3.9 or newer. From the repository root:

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r docs/requirements.txt
.venv/bin/python docs/build.py --output build/docs
```

On Windows, use `.venv\Scripts\python.exe` instead. Source pages are Markdown
in `docs/`; `navigation.json` controls their order and titles. Presentation is in
`style.css`. Generated HTML is not committed. The builder rejects missing pages,
broken internal links, duplicate destinations, and output paths that could overwrite
the source tree. Repository-source links point to the revision used for the build.

## Editor and runtime workflows

- [Learn AngelScript](learn-angelscript.md): language basics and runnable lessons.
- [VS Code support](vscode.md) and [Zed support](zed.md): completion, snippets and native compiler diagnostics.
- [AngelScript integration](scripting.md): attach, run, save and export scripts.
- [AngelScript API reference](scripting-reference.md): base declarations.
- [Gameplay services](gameplay-scripting.md): callbacks, tasks, physics, prefabs, fields, levels and saves.
- [Component scripting API](components-scripting.md): all 33 Inspector types and native commands.
- [CharacterController FPS example](first-person.md): native physics movement and jump.
- [Named input and native audio](audio-input.md).
- [Gameplay UI availability](game-ui.md).
- [Camera recoil](recoil.md) and [Animator controllers](animator.md): native authoring.

The reference is maintained against `src/scripting/angel_runtime.cpp`. When a binding
changes, update its declaration, example and limitations together, then rebuild the
manual. The builder validates navigation and local links before publishing files.
