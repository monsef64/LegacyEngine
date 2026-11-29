# AngelScript example

Use the `.as` example in this folder with the corresponding existing native
component. Older source assets are retained on disk but are not executed by the
current engine. The API reference is in docs/components-scripting.md.

Attach WeaponCamera.as beside a Recoil component on your camera. Define Fire
in Project > Input Settings; each press queues a native recoil impulse. It does
not spawn bullets, move the Transform or implement hit detection.
