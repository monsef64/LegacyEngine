# Canvas UI assets

Create a screen-space UI with the **Canvas** component instead of the removed UI
Designer. Assign a `.rml` document and, optionally, a `.rcss` stylesheet from the
project's `Assets` folder. The component is saved with the scene, participates in
undo/redo, and can be disabled without removing its asset assignments.

The editor's **Game** view renders enabled Canvas documents as a live preview in
Edit mode and while playing. The same documents render over the active Game camera
in the exported player. The preview is screen-space; it does not appear in the
Scene camera. In Edit mode, pointer input over the Game image is routed to RmlUi,
and keyboard input is routed while the Game view is focused. This previews hover
and native form controls only: it does not start scripts or emit gameplay events.
Add the Canvas component from Inspector > **Add Component**.

## Author RML and RCSS

The integrated Script Editor can open `.rml` and `.rcss` assets. Double-click one
in Assets or use its context menu. New RML and RCSS files can also be created from
Assets > **Create**. These are text assets, not Luau scripts: the editor provides
syntax highlighting and save/undo, but does not run a script or add a Luau event
bridge to arbitrary RML elements.

A minimal document might look like:

```xml
<rml>
  <head>
    <title>HUD</title>
  </head>
  <body>
    <div id="hud">
      <h1>Mission Control</h1>
      <button>Continue</button>
    </div>
  </body>
</rml>
```

The optional component stylesheet is linked to the document after its existing
head styles, so matching RCSS rules can override those declarations:

```css
body {
  margin: 0;
  font-family: Roboto;
  color: #ffffff;
}

#hud {
  position: absolute;
  left: 32px;
  top: 28px;
  padding: 18px 24px;
  background-color: #18253dee;
}

button:hover {
  background-color: #367bb8;
}
```

## Asset paths and exports

Canvas document and stylesheet assignments are project-relative paths. Resource
URLs within an RML or RCSS file resolve relative to the file that declares them;
a leading `/` denotes the project `Assets` root. For example, an RML file in
`UI/Menu/` can link `../Shared/menu.rcss`, while `/Fonts/menu.ttf` refers to a
root-level asset. The assigned RCSS field is resolved from the asset root.

Export dependency collection follows RML/RCSS references such as linked stylesheets,
images and `url(...)` values, so referenced files are included with the scene. Keep
resources inside `Assets` and use ordinary project-relative paths.

Project > **Fix Project** removes the retired element-based UI Designer component
data from the current project and saved `.level`/`.prefab` assets. This legacy data
is not converted; recreate those screens with Canvas documents. Canvas and its RML/
RCSS assets are preserved by Fix Project.
